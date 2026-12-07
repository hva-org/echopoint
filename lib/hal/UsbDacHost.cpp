#include "UsbDacHost.h"

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC_PROBE

#include <Arduino.h>
#include <Logging.h>
#include <esp_heap_caps.h>
#include <esp_intr_alloc.h>
#include <esp_log.h>
#include <soc/usb_dwc_struct.h>
#include <usb/usb_helpers.h>
#include <usb/usb_host.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

UsbDacHost usbDac;

// TinyUSB's device stack, which USB Drive starts and never stops, owns the
// same controller. Weak: builds without USB Drive do not link it.
extern "C" bool tud_inited(void) __attribute__((weak));

namespace {
namespace power = echopoint::metalio_plus_usb;

constexpr uint32_t STREAM_RATE = 48000;
constexpr uint32_t SOURCE_RATE = 16000;
constexpr uint32_t UPSAMPLE = STREAM_RATE / SOURCE_RATE;
constexpr size_t TAPS_PER_PHASE = 12;
// 170 ms of 48 kHz stereo; PSRAM, as the stream only copies out of it.
constexpr uint32_t RING_FRAMES = 8192;
constexpr uint32_t URB_MS = 4;
// The isochronous schedule holds 64 (micro)frames, 3 of them kept as margin.
constexpr uint32_t MAX_URB_UNITS = 61;
constexpr size_t CTRL_DATA_BYTES = 512;
constexpr uint32_t CTRL_TIMEOUT_MS = 1000;
// The e-ink feeder tasks run at configMAX_PRIORITIES - 1 on both cores for a
// whole refresh; any lower and the stream would starve through every refresh.
constexpr UBaseType_t USB_PRIORITY = configMAX_PRIORITIES - 1;
constexpr BaseType_t USB_CORE = 0;
constexpr uint32_t LIB_STACK = 4096;
constexpr uint32_t CLIENT_STACK = 6144;
constexpr uint32_t TONE_STACK = 4096;
constexpr UBaseType_t TONE_PRIORITY = 5;
constexpr uint32_t STATS_MS = 5000;
constexpr uint32_t TASK_EXIT_MS = 2000;
constexpr uint32_t WRITE_WAIT_MS = 500;
constexpr float TONE_AMPLITUDE = 1036.0f;  // -30 dBFS
constexpr uint32_t LOGGED_FEEDBACK = 8;

// USB Audio Device Class 2.0 codes.
constexpr uint8_t CLASS_AUDIO = 0x01;
constexpr uint8_t SUBCLASS_CONTROL = 0x01;
constexpr uint8_t SUBCLASS_STREAMING = 0x02;
constexpr uint8_t PROTOCOL_UAC2 = 0x20;
constexpr uint8_t DESC_INTERFACE = 0x04;
constexpr uint8_t DESC_ENDPOINT = 0x05;
constexpr uint8_t DESC_CS_INTERFACE = 0x24;
constexpr uint8_t AC_INPUT_TERMINAL = 0x02;
constexpr uint8_t AC_CLOCK_SOURCE = 0x0A;
constexpr uint8_t AC_CLOCK_SELECTOR = 0x0B;
constexpr uint8_t AC_CLOCK_MULTIPLIER = 0x0C;
constexpr uint8_t AS_GENERAL = 0x01;
constexpr uint8_t AS_FORMAT_TYPE = 0x02;
constexpr uint8_t REQUEST_CUR = 0x01;
constexpr uint8_t REQUEST_RANGE = 0x02;
constexpr uint16_t SAMPLING_FREQ_CONTROL = 0x0100;
constexpr uint8_t CLASS_INTERFACE_IN = 0xA1;
constexpr uint8_t CLASS_INTERFACE_OUT = 0x21;
constexpr uint8_t STANDARD_INTERFACE_OUT = 0x01;
constexpr uint8_t REQUEST_SET_INTERFACE = 0x0B;

float g_taps[UPSAMPLE * TAPS_PER_PHASE];
bool g_tapsReady = false;

// Hann-windowed sinc low-pass at 7.6 kHz for 48 kHz, gain 3 for zero stuffing.
void makeTaps() {
  constexpr size_t N = UPSAMPLE * TAPS_PER_PHASE;
  const float fc = 7600.0f / STREAM_RATE;
  const float mid = (N - 1) / 2.0f;
  for (size_t n = 0; n < N; n++) {
    const float x = n - mid;
    const float sinc = 2.0f * fc * (x == 0.0f ? 1.0f : sinf(2.0f * PI * fc * x) / (2.0f * PI * fc * x));
    const float window = 0.5f - 0.5f * cosf(2.0f * PI * (n + 1) / (N + 1));
    g_taps[n] = UPSAMPLE * sinc * window;
  }
  g_tapsReady = true;
}

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }

void ascii(const usb_str_desc_t* desc, char* out, const size_t capacity) {
  size_t n = 0;
  if (desc && desc->bLength > 2) {
    const size_t chars = (desc->bLength - 2) / 2;
    for (; n < chars && n + 1 < capacity; n++) {
      const uint16_t c = desc->wData[n];
      out[n] = c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
  }
  out[n] = '\0';
}

// While a session runs, ESP-IDF's log lines (errors only in this build) also
// go to the probe log: the host stack reports reset and enumeration failures
// there and nowhere else.
vprintf_like_t g_previousVprintf = nullptr;

int captureIdfLog(const char* format, va_list args) {
  char text[UsbDacHost::LOG_TEXT - 16];
  va_list copy;
  va_copy(copy, args);
  vsnprintf(text, sizeof(text), format, copy);
  va_end(copy);
  size_t n = strlen(text);
  while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r')) text[--n] = '\0';
  // Drop the colour codes around the line.
  const char* line = text;
  if (line[0] == '\x1b') {
    const char* m = strchr(line, 'm');
    if (m) line = m + 1;
  }
  char* reset = strstr(text, "\x1b[0m");
  if (reset) *reset = '\0';
  if (*line != '\0') usbDac.note("idf %s", line);
  return g_previousVprintf ? g_previousVprintf(format, args) : 0;
}

// Required, not only logging: the S31 sdkconfig enables the enumeration
// filter, and enum.c cancels every device that no filter accepts.
bool onEnumerate(const usb_device_desc_t* desc, uint8_t* bConfigurationValue) {
  usbDac.note("enumerating %04x:%04x class %02x, config %u", desc->idVendor, desc->idProduct, desc->bDeviceClass,
              *bConfigurationValue);
  return true;
}

const char* stageName(const UsbDacHost::Stage stage) {
  switch (stage) {
    case UsbDacHost::Stage::Off:
      return "off";
    case UsbDacHost::Stage::WaitingForDevice:
      return "waiting for device";
    case UsbDacHost::Stage::Configuring:
      return "configuring";
    case UsbDacHost::Stage::Streaming:
      return "streaming";
    case UsbDacHost::Stage::Unsupported:
      return "unsupported device";
    case UsbDacHost::Stage::Failed:
      return "failed";
  }
  return "?";
}

}  // namespace

// ---------------------------------------------------------------- log

void UsbDacHost::ensureLog() {
  if (log_) return;
  logMutex_ = xSemaphoreCreateMutexStatic(&logMutexStorage_);
  // 16 KB in PSRAM, kept until reboot so the screen can save it after a stop.
  log_ = static_cast<char(*)[LOG_TEXT]>(heap_caps_calloc(LOG_LINES, LOG_TEXT, MALLOC_CAP_SPIRAM));
}

// The first line comes from the main loop, before start() creates any task.
void UsbDacHost::note(const char* format, ...) {
  ensureLog();
  char text[LOG_TEXT];
  const unsigned long ms = millis();
  const int prefix = snprintf(text, sizeof(text), "%lu.%03lu ", ms / 1000, ms % 1000);
  va_list args;
  va_start(args, format);
  vsnprintf(text + prefix, sizeof(text) - prefix, format, args);
  va_end(args);
  LOG_INF("USBDAC", "%s", text + prefix);
  if (!log_ || !logMutex_) return;
  xSemaphoreTake(logMutex_, portMAX_DELAY);
  const uint32_t index = logCount_.load();
  memcpy(log_[index % LOG_LINES], text, sizeof(text));
  logCount_.store(index + 1);
  xSemaphoreGive(logMutex_);
}

bool UsbDacHost::logLine(const uint32_t index, char* out, const size_t capacity) const {
  if (!log_ || capacity == 0) return false;
  xSemaphoreTake(logMutex_, portMAX_DELAY);
  const uint32_t count = logCount_.load();
  const bool kept = index < count && count - index <= LOG_LINES;
  if (kept) {
    strncpy(out, log_[index % LOG_LINES], capacity - 1);
    out[capacity - 1] = '\0';
  }
  xSemaphoreGive(logMutex_);
  return kept;
}

void UsbDacHost::logHeap(const char* when) {
  note("heap %s: internal %u (largest %u), dma %u (largest %u), psram %u", when,
       static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
       static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
       static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
       static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)),
       static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

// ---------------------------------------------------------------- start / stop

void UsbDacHost::logStatus(const char* when) {
  uint8_t ctrl1 = 0, ctrl3 = 0, status1 = 0, fault = 0;
  if (power::readStatus(ctrl1, ctrl3, status1, fault)) {
    note("charger %s: 16=%02x 18=%02x 1e=%02x (vbus %u%s) 1f=%02x", when, ctrl1, ctrl3, status1, status1 & 0x07,
         (status1 & 0x07) == 7 ? " OTG" : "", fault);
  } else {
    note("charger %s: no answer", when);
  }
  // Battery current rises by what the DAC draws from the boost.
  int16_t mv = 0, ma = 0;
  if (power::readGauge(0x08, mv) && power::readGauge(0x0C, ma)) {
    note("battery %s: %d mV, %d mA", when, mv, ma);
  }
  uint8_t flags[4] = {};
  if (power::readReg(0x1D, flags[0]) && power::readReg(0x20, flags[1]) && power::readReg(0x21, flags[2]) &&
      power::readReg(0x22, flags[3])) {
    note("charger flags %s: 1d=%02x 20=%02x 21=%02x 22=%02x", when, flags[0], flags[1], flags[2], flags[3]);
  }
  // Only while the controller is clocked.
  if (!hostInstalled_) return;
  usb_dwc_hprt_reg_t hprt;
  hprt.val = USB_OTGHS.hprt_reg.val;
  usb_dwc_gotgctl_reg_t gotgctl;
  gotgctl.val = USB_OTGHS.gotgctl_reg.val;
  usb_dwc_gintsts_reg_t gintsts;
  gintsts.val = USB_OTGHS.gintsts_reg.val;
  note("port %s: conn %u ena %u pwr %u line %u spd %u (hprt %08lx)", when, hprt.prtconnsts, hprt.prtena, hprt.prtpwr,
       hprt.prtlnsts, hprt.prtspd, static_cast<unsigned long>(hprt.val));
  note("otg %s: host %u id %u asess %u bsess %u (gotgctl %08lx)", when, gintsts.curmod, gotgctl.conidsts,
       gotgctl.asesvld, gotgctl.bsesvld, static_cast<unsigned long>(gotgctl.val));
}

void UsbDacHost::dumpCharger(const char* when) {
  note("charger registers %s:", when);
  for (uint8_t base = 0x00; base < 0x30; base += 0x10) {
    char hex[16 * 3 + 1] = {};
    for (uint8_t i = 0; i < 16; i++) {
      uint8_t v = 0;
      if (power::readReg(base + i, v)) {
        snprintf(hex + 3 * i, 4, " %02x", v);
      } else {
        snprintf(hex + 3 * i, 4, " --");
      }
    }
    note("chg %02x:%s", base, hex);
  }
  uint8_t part = 0;
  if (power::readReg(0x38, part)) note("chg 38: %02x (part)", part);
}

void UsbDacHost::logPortChange() {
  usb_dwc_hprt_reg_t hprt;
  hprt.val = USB_OTGHS.hprt_reg.val;
  const uint32_t state = hprt.prtconnsts | hprt.prtena << 1 | hprt.prtovrcurract << 2 | hprt.prtlnsts << 3 |
                         hprt.prtpwr << 5 | hprt.prtspd << 6 | hprt.prtrst << 8;
  if (state == portState_) return;
  portState_ = state;
  // A device that keeps failing would flood the log.
  if (++portChanges_ > 100) return;
  note("port change: conn %u ena %u line %u pwr %u spd %u reset %u overcurrent %u", hprt.prtconnsts, hprt.prtena,
       hprt.prtlnsts, hprt.prtpwr, hprt.prtspd, hprt.prtrst, hprt.prtovrcurract);
}

bool UsbDacHost::start() {
  if (active_) return true;
  note("--- start ---");
  if (needsRestart_) {
    note("an earlier stop did not finish: restart the device first");
    return false;
  }
  if (tud_inited && tud_inited()) {
    note("USB Drive ran since boot and holds the controller: restart first");
    return false;
  }
  if (!g_tapsReady) makeTaps();

  uint8_t ctrl1 = 0, ctrl3 = 0, status1 = 0, fault = 0;
  if (!power::readStatus(ctrl1, ctrl3, status1, fault)) {
    note("charger 0x6B did not answer");
    return false;
  }
  note("charger before: 16=%02x 18=%02x 1e=%02x 1f=%02x", ctrl1, ctrl3, status1, fault);
  if ((fault & 0x80) == 0) {
    note("a cable powers the port (1f bit 7 clear): unplug it first");
    return false;
  }
  logHeap("before");
  logStatus("before");
  dumpCharger("before");

  // Marked first so that powerDown() undoes a half-done boostOn().
  boosted_ = true;
  if (!power::boostOn(charger_)) {
    note("boost on failed; restoring the charger");
    powerDown();
    return false;
  }
  // The vendor reads VBUS_STAT 7 while the boost runs. Changes over 2 s.
  if (power::readStatus(ctrl1, ctrl3, status1, fault)) {
    note("charger boost: 16=%02x 18=%02x 1e=%02x (vbus %u) 1f=%02x", ctrl1, ctrl3, status1, status1 & 0x07, fault);
    for (int ms = 100; ms <= 2000; ms += 100) {
      delay(100);
      uint8_t c1 = 0, c3 = 0, s1 = 0, f = 0;
      if (!power::readStatus(c1, c3, s1, f)) continue;
      if (c1 == ctrl1 && c3 == ctrl3 && s1 == status1 && f == fault) continue;
      ctrl1 = c1, ctrl3 = c3, status1 = s1, fault = f;
      note("charger +%d ms: 16=%02x 18=%02x 1e=%02x (vbus %u) 1f=%02x", ms, ctrl1, ctrl3, status1, status1 & 0x07,
           fault);
    }
  }
  dumpCharger("boost on");
  power::routeToOtg(true);
  routed_ = true;
  note("port routed to USB-OTG (GPIO36 low)");

  g_previousVprintf = esp_log_set_vprintf(captureIdfLog);
  usb_host_config_t config = {};
  // Levels 1-3: the vendor firmware found no free level-1 slot on its busy core.
  config.intr_flags = ESP_INTR_FLAG_LOWMED;
  config.enum_filter_cb = onEnumerate;
  const esp_err_t err = usb_host_install(&config);
  if (err != ESP_OK) {
    note("usb_host_install: %s", esp_err_to_name(err));
    powerDown();
    return false;
  }
  hostInstalled_ = true;
  note("USB host installed");
  note("controller: gusbcfg %08lx hcfg %08lx gintsts %08lx", static_cast<unsigned long>(USB_OTGHS.gusbcfg_reg.val),
       static_cast<unsigned long>(USB_OTGHS.hcfg_reg.val), static_cast<unsigned long>(USB_OTGHS.gintsts_reg.val));
  portState_ = 0xFFFFFFFF;
  portChanges_ = 0;
  logPortChange();
  logStatus("host up");

  stopLib_ = false;
  stopClient_ = false;
  libExited_ = false;
  clientExited_ = false;
  stage_ = Stage::WaitingForDevice;
  // Internal stacks: these tasks run the host stack and its callbacks.
  if (xTaskCreatePinnedToCore(libTaskEntry, "dac_lib", LIB_STACK, this, USB_PRIORITY, &libTask_, USB_CORE) != pdPASS) {
    note("no memory for the host task");
    libTask_ = nullptr;
    usb_host_uninstall();
    hostInstalled_ = false;
    powerDown();
    stage_ = Stage::Failed;
    return false;
  }
  if (xTaskCreatePinnedToCore(clientTaskEntry, "dac_cls", CLIENT_STACK, this, USB_PRIORITY, &clientTask_, USB_CORE) !=
      pdPASS) {
    note("no memory for the class driver task");
    clientTask_ = nullptr;
    clientExited_ = true;
    active_ = true;
    stop();
    stage_ = Stage::Failed;
    return false;
  }
  active_ = true;
  logHeap("host up");
  note("waiting for a device");
  return true;
}

void UsbDacHost::powerDown() {
  if (routed_) {
    power::routeToOtg(false);
    routed_ = false;
    note("port routed back to USB Serial/JTAG");
  }
  if (boosted_) {
    const bool ok = power::boostOff(charger_);
    boosted_ = false;
    charger_ = {};
    uint8_t ctrl1 = 0, ctrl3 = 0, status1 = 0, fault = 0;
    if (power::readStatus(ctrl1, ctrl3, status1, fault)) {
      note("charger after%s: 16=%02x 18=%02x 1e=%02x 1f=%02x", ok ? "" : " (a write failed)", ctrl1, ctrl3, status1,
           fault);
    } else {
      note("charger did not answer after the boost");
    }
  }
  if (g_previousVprintf) {
    esp_log_set_vprintf(g_previousVprintf);
    g_previousVprintf = nullptr;
  }
}

void UsbDacHost::stop() {
  if (!active_) return;
  note("--- stop ---");
  stopTone_ = true;
  for (uint32_t waited = 0; toneTask_.load() && waited < TASK_EXIT_MS; waited += 10) delay(10);
  stopClient_ = true;
  for (uint32_t waited = 0; !clientExited_ && waited < TASK_EXIT_MS; waited += 10) delay(10);
  if (!clientExited_) note("class driver did not stop");
  stopLib_ = true;
  if (hostInstalled_) usb_host_lib_unblock();
  for (uint32_t waited = 0; !libExited_ && waited < TASK_EXIT_MS; waited += 10) delay(10);
  if (!libExited_) note("host task did not stop");
  if (clientExited_ && libExited_ && hostInstalled_) {
    const esp_err_t err = usb_host_uninstall();
    if (err == ESP_OK) {
      hostInstalled_ = false;
      note("USB host uninstalled");
    } else {
      note("usb_host_uninstall: %s", esp_err_to_name(err));
    }
  }
  if (hostInstalled_ || !clientExited_ || !libExited_ || toneTask_.load()) needsRestart_ = true;
  powerDown();
  libTask_ = nullptr;
  clientTask_ = nullptr;
  active_ = false;
  stage_ = Stage::Off;
  logHeap("after stop");
  if (needsRestart_) note("restart the device before the next test");
}

// ---------------------------------------------------------------- tasks

void UsbDacHost::libTaskEntry(void* arg) {
  auto* self = static_cast<UsbDacHost*>(arg);
  self->libLoop();
  self->libExited_ = true;
  vTaskDelete(nullptr);
}

void UsbDacHost::libLoop() {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(pdMS_TO_TICKS(50), &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    if (!stopLib_) continue;
    if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) return;
    usb_host_lib_info_t info = {};
    if (usb_host_lib_info(&info) == ESP_OK && info.num_clients == 0) {
      if (info.num_devices == 0) return;
      usb_host_device_free_all();
    }
  }
}

void UsbDacHost::clientTaskEntry(void* arg) {
  auto* self = static_cast<UsbDacHost*>(arg);
  self->clientLoop();
  self->clientExited_ = true;
  vTaskDelete(nullptr);
}

void UsbDacHost::clientLoop() {
  usb_host_client_config_t config = {};
  config.is_synchronous = false;
  config.max_num_event_msg = 5;
  config.async.client_event_callback = [](const usb_host_client_event_msg_t* msg, void* arg) {
    auto* self = static_cast<UsbDacHost*>(arg);
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
      self->newDevice_ = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
      self->deviceGone_ = true;
    }
  };
  config.async.callback_arg = this;
  usb_host_client_handle_t client = nullptr;
  esp_err_t err = usb_host_client_register(&config, &client);
  if (err != ESP_OK) {
    note("usb_host_client_register: %s", esp_err_to_name(err));
    stage_ = Stage::Failed;
    return;
  }
  client_ = client;
  // A DAC already in the port can finish enumerating before this client exists.
  uint8_t present[4] = {};
  int presentCount = 0;
  if (usb_host_device_addr_list_fill(4, present, &presentCount) == ESP_OK && presentCount > 0) {
    newDevice_ = present[0];
  }
  usb_transfer_t* ctrl = nullptr;
  err = usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + CTRL_DATA_BYTES, 0, &ctrl);
  if (err != ESP_OK) {
    note("control transfer alloc: %s", esp_err_to_name(err));
    stage_ = Stage::Failed;
  }
  ctrl_ = ctrl;

  uint32_t lastStats = millis();
  while (!stopClient_) {
    usb_host_client_handle_events(client_, pdMS_TO_TICKS(50));
    // Line state changes with every packet once streaming.
    if (!streaming_) logPortChange();
    if (deviceGone_.exchange(false)) {
      note("device detached");
      closeDevice(true);
      if (!stopClient_) stage_ = Stage::WaitingForDevice;
    }
    const uint8_t address = newDevice_.exchange(0);
    if (address != 0 && ctrl_) {
      if (device_) {
        note("device at address %u ignored: one device at a time", address);
      } else {
        openDevice(address);
      }
    }
    if (streaming_ && millis() - lastStats >= STATS_MS) {
      logStats();
      lastStats = millis();
    }
  }
  if (device_) closeDevice(false);
  if (ctrl_) {
    usb_host_transfer_free(ctrl_);
    ctrl_ = nullptr;
  }
  err = usb_host_client_deregister(client_);
  if (err != ESP_OK) note("usb_host_client_deregister: %s", esp_err_to_name(err));
  client_ = nullptr;
}

// ---------------------------------------------------------------- control transfers

void UsbDacHost::controlDone(usb_transfer_t* transfer) {
  static_cast<UsbDacHost*>(transfer->context)->ctrlDone_ = true;
}

// Class driver task only. Waits by running the client's events, so the
// completion callback can run.
bool UsbDacHost::control(const uint8_t requestType, const uint8_t request, const uint16_t value,
                         const uint16_t index, uint8_t* data, const uint16_t length, uint16_t* received) {
  if (!ctrl_ || !device_ || length > CTRL_DATA_BYTES) return false;
  auto* setup = reinterpret_cast<usb_setup_packet_t*>(ctrl_->data_buffer);
  setup->bmRequestType = requestType;
  setup->bRequest = request;
  setup->wValue = value;
  setup->wIndex = index;
  setup->wLength = length;
  const bool in = (requestType & 0x80) != 0;
  if (!in && length > 0) memcpy(ctrl_->data_buffer + sizeof(usb_setup_packet_t), data, length);
  ctrl_->num_bytes = sizeof(usb_setup_packet_t) + (in ? usb_round_up_to_mps(length, ep0Mps_) : length);
  ctrl_->device_handle = device_;
  ctrl_->bEndpointAddress = 0;
  ctrl_->callback = controlDone;
  ctrl_->context = this;
  ctrl_->timeout_ms = CTRL_TIMEOUT_MS;
  ctrlDone_ = false;
  const esp_err_t err = usb_host_transfer_submit_control(client_, ctrl_);
  if (err != ESP_OK) {
    note("control %02x/%02x submit: %s", requestType, request, esp_err_to_name(err));
    return false;
  }
  const unsigned long start = millis();
  while (!ctrlDone_ && millis() - start < CTRL_TIMEOUT_MS) {
    usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
  }
  if (!ctrlDone_) {
    // The transfer stays owned by the stack; no more control requests.
    note("control %02x/%02x timed out", requestType, request);
    ctrl_ = nullptr;
    return false;
  }
  if (ctrl_->status != USB_TRANSFER_STATUS_COMPLETED) {
    note("control %02x/%02x v%04x i%04x: status %d", requestType, request, value, index,
         static_cast<int>(ctrl_->status));
    return false;
  }
  const int got = ctrl_->actual_num_bytes - static_cast<int>(sizeof(usb_setup_packet_t));
  if (in && data && got > 0) memcpy(data, ctrl_->data_buffer + sizeof(usb_setup_packet_t), std::min<int>(got, length));
  if (received) *received = got > 0 ? static_cast<uint16_t>(got) : 0;
  return true;
}

// ---------------------------------------------------------------- device setup

void UsbDacHost::openDevice(const uint8_t address) {
  stage_ = Stage::Configuring;
  usb_device_handle_t device = nullptr;
  esp_err_t err = usb_host_device_open(client_, address, &device);
  if (err != ESP_OK) {
    note("usb_host_device_open(%u): %s", address, esp_err_to_name(err));
    stage_ = Stage::Failed;
    return;
  }
  device_ = device;

  usb_device_info_t info = {};
  if (usb_host_device_info(device, &info) == ESP_OK) {
    highSpeed_ = info.speed == USB_SPEED_HIGH;
    ep0Mps_ = info.bMaxPacketSize0;
    char manufacturer[32], product[40];
    ascii(info.str_desc_manufacturer, manufacturer, sizeof(manufacturer));
    ascii(info.str_desc_product, product, sizeof(product));
    note("device %u: %s speed, \"%s\" \"%s\", config %u", address,
         info.speed == USB_SPEED_HIGH   ? "high"
         : info.speed == USB_SPEED_FULL ? "full"
                                        : "low",
         manufacturer, product, info.bConfigurationValue);
  }
  const usb_device_desc_t* dd = nullptr;
  if (usb_host_get_device_descriptor(device, &dd) == ESP_OK && dd) {
    note("id %04x:%04x bcdUSB %04x class %02x/%02x/%02x bcdDevice %04x", dd->idVendor, dd->idProduct, dd->bcdUSB,
         dd->bDeviceClass, dd->bDeviceSubClass, dd->bDeviceProtocol, dd->bcdDevice);
  }
  const usb_config_desc_t* cd = nullptr;
  if (usb_host_get_active_config_descriptor(device, &cd) != ESP_OK || !cd) {
    note("no configuration descriptor");
    stage_ = Stage::Unsupported;
    return;
  }
  const auto* raw = reinterpret_cast<const uint8_t*>(cd);
  const size_t length = cd->wTotalLength;
  note("configuration: %u bytes, %u interfaces", static_cast<unsigned>(length), cd->bNumInterfaces);
  for (size_t at = 0; at < length; at += 32) {
    char hex[65];
    const size_t n = std::min<size_t>(32, length - at);
    for (size_t i = 0; i < n; i++) snprintf(hex + 2 * i, 3, "%02x", raw[at + i]);
    note("cfg %03x %s", static_cast<unsigned>(at), hex);
  }
  logHeap("device open");

  if (!parseUac2(raw, length)) {
    stage_ = Stage::Unsupported;
    return;
  }
  if (!configureStream() || !startStream()) {
    stage_ = Stage::Failed;
    return;
  }
  stage_ = Stage::Streaming;
}

const UsbDacHost::Entity* UsbDacHost::entity(const uint8_t id) const {
  for (size_t i = 0; i < entityCount_; i++) {
    if (entities_[i].id == id) return &entities_[i];
  }
  return nullptr;
}

bool UsbDacHost::parseUac2(const uint8_t* config, const size_t length) {
  altCount_ = 0;
  entityCount_ = 0;
  haveAc_ = false;
  Alt* alt = nullptr;
  bool inControl = false;
  for (size_t at = 0; at + 2 <= length;) {
    const uint8_t* d = config + at;
    const uint8_t len = d[0];
    if (len < 2 || at + len > length) break;
    const uint8_t type = d[1];
    if (type == DESC_INTERFACE && len >= 9) {
      alt = nullptr;
      inControl = d[5] == CLASS_AUDIO && d[6] == SUBCLASS_CONTROL;
      if (inControl && !haveAc_) {
        haveAc_ = true;
        acIface_ = d[2];
        acProtocol_ = d[7];
      }
      if (d[5] == CLASS_AUDIO && d[6] == SUBCLASS_STREAMING && d[3] != 0 && altCount_ < MAX_ALTS) {
        alt = &alts_[altCount_++];
        *alt = Alt{};
        alt->iface = d[2];
        alt->alt = d[3];
      }
    } else if (type == DESC_CS_INTERFACE && len >= 3 && inControl && entityCount_ < MAX_ENTITIES) {
      Entity e;
      e.subtype = d[2];
      if (e.subtype == AC_INPUT_TERMINAL && len >= 8) {
        e.id = d[3];
        e.terminalType = d[4] | d[5] << 8;
        e.clock = d[7];
      } else if (e.subtype == AC_CLOCK_SOURCE && len >= 6) {
        e.id = d[3];
      } else if (e.subtype == AC_CLOCK_SELECTOR && len >= 5) {
        e.id = d[3];
        e.inputs = std::min<uint8_t>(d[4], 4);
        for (uint8_t i = 0; i < e.inputs && 5u + i < len; i++) e.input[i] = d[5 + i];
      } else if (e.subtype == AC_CLOCK_MULTIPLIER && len >= 5) {
        e.id = d[3];
        e.inputs = 1;
        e.input[0] = d[4];
      }
      if (e.id != 0) {
        entities_[entityCount_++] = e;
        note("AC entity %u: subtype %02x type %04x clock %u in %u", e.id, e.subtype, e.terminalType, e.clock,
             e.inputs ? e.input[0] : 0);
      }
    } else if (type == DESC_CS_INTERFACE && len >= 3 && alt) {
      if (d[2] == AS_GENERAL && len >= 11) {
        alt->terminal = d[3];
        alt->formatType = d[5];
        alt->formats = le32(d + 6);
        alt->channels = d[10];
      } else if (d[2] == AS_FORMAT_TYPE && len >= 6) {
        alt->subslot = d[4];
        alt->bits = d[5];
      }
    } else if (type == DESC_ENDPOINT && len >= 7 && alt) {
      const uint8_t address = d[2];
      const uint8_t attributes = d[3];
      const uint16_t mps = (d[4] | d[5] << 8) & 0x7FF;
      if ((attributes & 0x03) == 0x01) {
        if ((address & 0x80) == 0) {
          alt->outEp = address;
          alt->outMps = mps;
          alt->outInterval = d[6];
          alt->syncType = (attributes >> 2) & 0x03;
        } else if (((attributes >> 4) & 0x03) == 0x01) {
          alt->fbEp = address;
          alt->fbMps = mps;
          alt->fbInterval = d[6];
        }
      }
    }
    at += len;
  }

  if (!haveAc_) {
    note("no audio control interface: not a USB audio device");
    return false;
  }
  note("audio control interface %u, protocol %02x (%s)", acIface_, acProtocol_,
       acProtocol_ == PROTOCOL_UAC2 ? "UAC2" : "UAC1");
  for (size_t i = 0; i < altCount_; i++) {
    const Alt& a = alts_[i];
    note("as %u/%u: term %u fmt %u formats %08lx ch %u slot %u bits %u", a.iface, a.alt, a.terminal, a.formatType,
         static_cast<unsigned long>(a.formats), a.channels, a.subslot, a.bits);
    note("as %u/%u: out %02x mps %u int %u sync %u fb %02x mps %u int %u", a.iface, a.alt, a.outEp, a.outMps,
         a.outInterval, a.syncType, a.fbEp, a.fbMps, a.fbInterval);
  }
  if (acProtocol_ != PROTOCOL_UAC2) {
    note("only UAC2 devices are handled by this test");
    return false;
  }

  // Stereo PCM playback; 16-bit slots first, then 32, then 24.
  const Alt* best = nullptr;
  int bestScore = 0;
  for (size_t i = 0; i < altCount_; i++) {
    const Alt& a = alts_[i];
    if (a.outEp == 0 || a.formatType != 1 || (a.formats & 0x01) == 0 || a.channels != 2) continue;
    const int score = a.subslot == 2 ? 3 : a.subslot == 4 ? 2 : a.subslot == 3 ? 1 : 0;
    if (score > bestScore) {
      best = &a;
      bestScore = score;
    }
  }
  if (!best) {
    note("no stereo PCM playback setting");
    return false;
  }
  alt_ = *best;

  // Input terminal, then any selector or multiplier, to the clock source.
  const Entity* terminal = entity(alt_.terminal);
  if (!terminal || terminal->subtype != AC_INPUT_TERMINAL) {
    note("terminal %u not found", alt_.terminal);
    return false;
  }
  uint8_t clock = terminal->clock;
  for (int hop = 0; hop < 4; hop++) {
    const Entity* e = entity(clock);
    if (!e) break;
    if (e->subtype == AC_CLOCK_SOURCE) {
      clockId_ = clock;
      note("chose as %u/%u (%u-byte slots), clock %u", alt_.iface, alt_.alt, alt_.subslot, clockId_);
      if (alt_.syncType == 1 && alt_.fbEp == 0) note("asynchronous without a feedback endpoint: nominal rate");
      return true;
    }
    if (e->subtype != AC_CLOCK_SELECTOR && e->subtype != AC_CLOCK_MULTIPLIER) break;
    clock = e->input[0];
  }
  note("no clock source behind terminal %u", alt_.terminal);
  return false;
}

bool UsbDacHost::configureStream() {
  esp_err_t err = usb_host_interface_claim(client_, device_, alt_.iface, alt_.alt);
  if (err != ESP_OK) {
    note("usb_host_interface_claim(%u, %u): %s", alt_.iface, alt_.alt, esp_err_to_name(err));
    return false;
  }
  claimed_ = true;
  if (!control(STANDARD_INTERFACE_OUT, REQUEST_SET_INTERFACE, alt_.alt, alt_.iface, nullptr, 0, nullptr)) {
    note("SET_INTERFACE %u/%u failed", alt_.iface, alt_.alt);
    return false;
  }

  // The clock's rates, then 48 kHz (as Linux does it: after SET_INTERFACE).
  const uint16_t index = static_cast<uint16_t>(clockId_) << 8 | acIface_;
  uint8_t buffer[2 + 12 * 16];
  uint16_t got = 0;
  bool offered = true;  // unknown when RANGE fails; the rate is tried anyway
  if (control(CLASS_INTERFACE_IN, REQUEST_RANGE, SAMPLING_FREQ_CONTROL, index, buffer, 2, &got) && got >= 2) {
    const uint16_t ranges = std::min<uint16_t>(buffer[0] | buffer[1] << 8, 16);
    if (control(CLASS_INTERFACE_IN, REQUEST_RANGE, SAMPLING_FREQ_CONTROL, index, buffer, 2 + 12 * ranges, &got)) {
      offered = false;
      for (uint16_t i = 0; i < ranges && 2u + 12u * (i + 1) <= got; i++) {
        const uint32_t lo = le32(buffer + 2 + 12 * i);
        const uint32_t hi = le32(buffer + 6 + 12 * i);
        const uint32_t step = le32(buffer + 10 + 12 * i);
        note("rate %lu-%lu step %lu", static_cast<unsigned long>(lo), static_cast<unsigned long>(hi),
             static_cast<unsigned long>(step));
        if (STREAM_RATE >= lo && STREAM_RATE <= hi && (step == 0 || (STREAM_RATE - lo) % step == 0)) offered = true;
      }
    }
  }
  if (!offered) {
    note("48 kHz not offered");
    return false;
  }
  uint8_t rate[4] = {static_cast<uint8_t>(STREAM_RATE), static_cast<uint8_t>(STREAM_RATE >> 8),
                     static_cast<uint8_t>(STREAM_RATE >> 16), 0};
  if (!control(CLASS_INTERFACE_OUT, REQUEST_CUR, SAMPLING_FREQ_CONTROL, index, rate, 4, nullptr)) {
    note("setting 48 kHz failed");
  }
  if (control(CLASS_INTERFACE_IN, REQUEST_CUR, SAMPLING_FREQ_CONTROL, index, buffer, 4, &got) && got >= 4) {
    note("clock %u now %lu Hz", clockId_, static_cast<unsigned long>(le32(buffer)));
  }

  frameBytes_ = alt_.subslot * 2u;
  const uint8_t interval = alt_.outInterval == 0 ? 1 : std::min<uint8_t>(alt_.outInterval, 16);
  intervalUnits_ = 1u << (interval - 1);
  const uint32_t unitsPerSecond = highSpeed_ ? 8000 : 1000;
  const uint32_t packetsPerSecond = std::max<uint32_t>(1, unitsPerSecond / intervalUnits_);
  nominalQ16_ = static_cast<uint32_t>((static_cast<uint64_t>(STREAM_RATE) << 16) / packetsPerSecond);
  perPacketQ16_ = nominalQ16_;
  maxFrames_ = std::min<uint32_t>(alt_.outMps / frameBytes_, (nominalQ16_ >> 16) + 2);
  packetsPerUrb_ = std::max<uint32_t>(1, packetsPerSecond * URB_MS / 1000);
  packetsPerUrb_ = std::min<uint32_t>(packetsPerUrb_, std::max<uint32_t>(1, MAX_URB_UNITS / intervalUnits_));
  note("stream: %lu-byte frames, %lu packets/s, %lu.%03lu frames each, max %lu, %lu packets per transfer",
       static_cast<unsigned long>(frameBytes_), static_cast<unsigned long>(packetsPerSecond),
       static_cast<unsigned long>(nominalQ16_ >> 16), static_cast<unsigned long>((nominalQ16_ & 0xFFFF) * 1000 >> 16),
       static_cast<unsigned long>(maxFrames_), static_cast<unsigned long>(packetsPerUrb_));
  if (maxFrames_ == 0) {
    note("endpoint too small for one frame");
    return false;
  }
  return true;
}

bool UsbDacHost::startStream() {
  if (!ring_) {
    ring_ = static_cast<uint32_t*>(heap_caps_malloc(RING_FRAMES * sizeof(uint32_t), MALLOC_CAP_SPIRAM));
    if (!ring_) {
      note("no PSRAM for the stream buffer");
      return false;
    }
  }
  ringHead_ = 0;
  ringTail_ = 0;
  accumQ16_ = 0;
  fbShift_ = 99;
  fbLogged_ = 0;
  urbsDone_ = packetsOk_ = packetsSkipped_ = packetsBad_ = underrunFrames_ = fbCount_ = 0;
  memset(history_, 0, sizeof(history_));

  // Internal DMA-capable RAM (esp-usb allocates it): 8 transfers of 4 ms.
  const size_t bytes = packetsPerUrb_ * maxFrames_ * frameBytes_;
  for (auto*& t : out_) {
    if (usb_host_transfer_alloc(bytes, packetsPerUrb_, &t) != ESP_OK) {
      note("no DMA memory for %u-byte transfers", static_cast<unsigned>(bytes));
      return false;
    }
    t->device_handle = device_;
    t->bEndpointAddress = alt_.outEp;
    t->callback = outDone;
    t->context = this;
  }
  if (alt_.fbEp != 0) {
    const uint16_t fbBytes = std::max<uint16_t>(alt_.fbMps, 4);
    for (auto*& t : fb_) {
      if (usb_host_transfer_alloc(fbBytes, 1, &t) != ESP_OK) {
        note("no DMA memory for feedback transfers");
        return false;
      }
      t->device_handle = device_;
      t->bEndpointAddress = alt_.fbEp;
      t->callback = feedbackDone;
      t->context = this;
      t->num_bytes = fbBytes;
      t->isoc_packet_desc[0].num_bytes = fbBytes;
    }
  }

  streaming_ = true;
  for (auto* t : fb_) {
    if (!t) continue;
    const esp_err_t err = usb_host_transfer_submit(t);
    if (err == ESP_OK) {
      inFlight_++;
    } else {
      note("feedback submit: %s", esp_err_to_name(err));
    }
  }
  for (auto* t : out_) {
    fillOut(t);
    const esp_err_t err = usb_host_transfer_submit(t);
    if (err != ESP_OK) {
      note("stream submit: %s", esp_err_to_name(err));
      streaming_ = false;
      return false;
    }
    inFlight_++;
  }
  note("streaming silence: %u transfers of %lu packets", static_cast<unsigned>(URB_COUNT),
       static_cast<unsigned long>(packetsPerUrb_));
  logHeap("streaming");
  return true;
}

void UsbDacHost::closeDevice(const bool gone) {
  const bool wasStreaming = streaming_;
  streaming_ = false;
  stopTone_ = true;
  if (!gone && device_) {
    for (const uint8_t ep : {alt_.outEp, alt_.fbEp}) {
      if (ep == 0 || !wasStreaming) continue;
      usb_host_endpoint_halt(device_, ep);
      usb_host_endpoint_flush(device_, ep);
    }
  }
  const unsigned long start = millis();
  while (inFlight_.load() > 0 && millis() - start < 1000) usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
  const bool returned = inFlight_.load() <= 0;
  if (!returned) {
    note("%d transfers did not return", inFlight_.load());
    needsRestart_ = true;
  }
  if (!gone && device_ && wasStreaming) {
    for (const uint8_t ep : {alt_.outEp, alt_.fbEp}) {
      if (ep != 0) usb_host_endpoint_clear(device_, ep);
    }
  }
  if (!gone && device_ && claimed_) control(STANDARD_INTERFACE_OUT, REQUEST_SET_INTERFACE, 0, alt_.iface, nullptr, 0,
                                             nullptr);
  if (returned) {
    for (auto*& t : out_) {
      if (t) usb_host_transfer_free(t);
      t = nullptr;
    }
    for (auto*& t : fb_) {
      if (t) usb_host_transfer_free(t);
      t = nullptr;
    }
  }
  inFlight_ = 0;
  if (claimed_ && device_) {
    const esp_err_t err = usb_host_interface_release(client_, device_, alt_.iface);
    if (err != ESP_OK) note("usb_host_interface_release: %s", esp_err_to_name(err));
  }
  claimed_ = false;
  if (device_) {
    const esp_err_t err = usb_host_device_close(client_, device_);
    if (err != ESP_OK) note("usb_host_device_close: %s", esp_err_to_name(err));
  }
  device_ = nullptr;
  if (wasStreaming) logStats();
}

// ---------------------------------------------------------------- stream

void UsbDacHost::fillOut(usb_transfer_t* transfer) {
  uint8_t* out = transfer->data_buffer;
  uint32_t tail = ringTail_.load(std::memory_order_relaxed);
  const uint32_t head = ringHead_.load(std::memory_order_acquire);
  const uint32_t step = perPacketQ16_.load(std::memory_order_relaxed);
  // A producer that wrote in the last 100 ms is mid-stream: running dry is an underrun.
  const bool producing = millis() - lastWriteMs_.load() < 100;
  int total = 0;
  for (int p = 0; p < transfer->num_isoc_packets; p++) {
    accumQ16_ += step;
    uint32_t frames = accumQ16_ >> 16;
    accumQ16_ &= 0xFFFF;
    frames = std::min(frames, maxFrames_);
    for (uint32_t f = 0; f < frames; f++) {
      uint32_t frame = 0;
      if (tail != head) {
        frame = ring_[tail++ & (RING_FRAMES - 1)];
      } else if (producing) {
        underrunFrames_++;
      }
      const int32_t left = static_cast<int16_t>(frame & 0xFFFF);
      const int32_t right = static_cast<int16_t>(frame >> 16);
      if (alt_.subslot == 2) {
        memcpy(out, &frame, 4);
      } else if (alt_.subslot == 4) {
        const int32_t pair[2] = {left * 65536, right * 65536};
        memcpy(out, pair, 8);
      } else {
        const int32_t l = left * 256, r = right * 256;
        const uint8_t bytes[6] = {static_cast<uint8_t>(l),       static_cast<uint8_t>(l >> 8),
                                  static_cast<uint8_t>(l >> 16), static_cast<uint8_t>(r),
                                  static_cast<uint8_t>(r >> 8),  static_cast<uint8_t>(r >> 16)};
        memcpy(out, bytes, 6);
      }
      out += frameBytes_;
    }
    transfer->isoc_packet_desc[p].num_bytes = static_cast<int>(frames * frameBytes_);
    total += static_cast<int>(frames * frameBytes_);
  }
  transfer->num_bytes = total;
  ringTail_.store(tail, std::memory_order_release);
}

void UsbDacHost::outDone(usb_transfer_t* transfer) {
  auto* self = static_cast<UsbDacHost*>(transfer->context);
  self->urbsDone_++;
  for (int p = 0; p < transfer->num_isoc_packets; p++) {
    const auto status = transfer->isoc_packet_desc[p].status;
    if (status == USB_TRANSFER_STATUS_COMPLETED) {
      self->packetsOk_++;
    } else if (status == USB_TRANSFER_STATUS_SKIPPED) {
      self->packetsSkipped_++;
    } else {
      self->packetsBad_++;
    }
  }
  const auto status = transfer->status;
  const bool ended = status == USB_TRANSFER_STATUS_NO_DEVICE || status == USB_TRANSFER_STATUS_CANCELED;
  if (status != USB_TRANSFER_STATUS_COMPLETED && self->packetsBad_.load() < 4) {
    self->note("stream transfer status %d", static_cast<int>(status));
  }
  if (!ended && self->streaming_ && !self->stopClient_) {
    self->fillOut(transfer);
    if (usb_host_transfer_submit(transfer) == ESP_OK) return;
    self->note("stream resubmit failed");
  }
  self->inFlight_--;
}

void UsbDacHost::feedbackDone(usb_transfer_t* transfer) {
  auto* self = static_cast<UsbDacHost*>(transfer->context);
  const auto& packet = transfer->isoc_packet_desc[0];
  if (transfer->status == USB_TRANSFER_STATUS_COMPLETED && packet.status == USB_TRANSFER_STATUS_COMPLETED &&
      packet.actual_num_bytes >= 3) {
    const uint8_t* d = transfer->data_buffer;
    const uint32_t raw = d[0] | d[1] << 8 | d[2] << 16 | (packet.actual_num_bytes >= 4 ? d[3] << 24 : 0);
    self->fbRaw_ = raw;
    self->fbCount_++;
    self->applyFeedback(raw);
  }
  const auto status = transfer->status;
  const bool ended = status == USB_TRANSFER_STATUS_NO_DEVICE || status == USB_TRANSFER_STATUS_CANCELED;
  if (!ended && self->streaming_ && !self->stopClient_) {
    if (usb_host_transfer_submit(transfer) == ESP_OK) return;
    self->note("feedback resubmit failed");
  }
  self->inFlight_--;
}

// The device's rate in frames per (micro)frame, 16.16 on high speed and 10.14
// on full speed; some devices send other shifts, so the first value near the
// nominal rate picks the shift, as Linux does.
void UsbDacHost::applyFeedback(const uint32_t raw) {
  const uint32_t nominal = nominalQ16_ / intervalUnits_;
  const auto near = [nominal](const uint64_t v) { return v + nominal / 8 >= nominal && v <= nominal + nominal / 8; };
  const auto shifted = [raw](const int shift) -> uint64_t {
    return shift >= 0 ? static_cast<uint64_t>(raw) << shift : raw >> -shift;
  };
  if (fbShift_ == 99) {
    for (const int shift : {0, 2, -2, 1, -1, 3, 4}) {
      if (near(shifted(shift))) {
        fbShift_ = shift;
        note("feedback %08lx: shift %d", static_cast<unsigned long>(raw), shift);
        break;
      }
    }
  }
  if (fbLogged_ < LOGGED_FEEDBACK) {
    fbLogged_++;
    note("feedback raw %08lx (nominal %08lx)", static_cast<unsigned long>(raw), static_cast<unsigned long>(nominal));
  }
  if (fbShift_ == 99) return;
  const uint64_t value = shifted(fbShift_);
  if (near(value)) perPacketQ16_ = static_cast<uint32_t>(value * intervalUnits_);
}

void UsbDacHost::logStats() {
  const uint32_t used = ringHead_.load() - ringTail_.load();
  const uint32_t perPacket = perPacketQ16_.load();
  note("xfer %lu ok %lu skip %lu bad %lu under %lu buf %lu fb %lu %lu.%03lu",
       static_cast<unsigned long>(urbsDone_.load()), static_cast<unsigned long>(packetsOk_.load()),
       static_cast<unsigned long>(packetsSkipped_.load()), static_cast<unsigned long>(packetsBad_.load()),
       static_cast<unsigned long>(underrunFrames_.load()), static_cast<unsigned long>(used),
       static_cast<unsigned long>(fbCount_.load()), static_cast<unsigned long>(perPacket >> 16),
       static_cast<unsigned long>((perPacket & 0xFFFF) * 1000 >> 16));
  logHeap("now");
}

// ---------------------------------------------------------------- producers

size_t UsbDacHost::write(const int16_t* samples, const size_t count, const uint8_t volume) {
  if (!ring_ || !g_tapsReady) return 0;
  const float gain = std::min<uint8_t>(volume, 100) / 100.0f;
  size_t taken = 0;
  uint32_t waited = 0;
  while (taken < count && stage_.load() == Stage::Streaming) {
    const uint32_t head = ringHead_.load(std::memory_order_relaxed);
    const uint32_t space = RING_FRAMES - (head - ringTail_.load(std::memory_order_acquire));
    if (space < UPSAMPLE) {
      if (waited >= WRITE_WAIT_MS) break;
      vTaskDelay(pdMS_TO_TICKS(2));
      waited += 2;
      continue;
    }
    waited = 0;
    const size_t n = std::min<size_t>(count - taken, space / UPSAMPLE);
    uint32_t at = head;
    for (size_t i = 0; i < n; i++) {
      memmove(history_ + 1, history_, sizeof(history_) - sizeof(history_[0]));
      history_[0] = samples[taken + i] * gain;
      for (uint32_t phase = 0; phase < UPSAMPLE; phase++) {
        float sum = 0.0f;
        for (size_t k = 0; k < TAPS_PER_PHASE; k++) sum += g_taps[k * UPSAMPLE + phase] * history_[k];
        const long v = std::clamp(lrintf(sum), -32768L, 32767L);
        const uint32_t s = static_cast<uint16_t>(static_cast<int16_t>(v));
        ring_[at++ & (RING_FRAMES - 1)] = s | s << 16;
      }
    }
    ringHead_.store(at, std::memory_order_release);
    lastWriteMs_ = millis();
    taken += n;
  }
  return taken;
}

bool UsbDacHost::playTestTone() {
  if (stage_.load() != Stage::Streaming || toneTask_.load()) return false;
  stopTone_ = false;
  TaskHandle_t task = nullptr;
  toneTask_ = reinterpret_cast<TaskHandle_t>(1);  // busy until the task sets its handle
  if (xTaskCreatePinnedToCore(toneTaskEntry, "dac_tone", TONE_STACK, this, TONE_PRIORITY, &task, 1) != pdPASS) {
    toneTask_ = nullptr;
    note("no memory for the tone task");
    return false;
  }
  return true;
}

void UsbDacHost::toneTaskEntry(void* arg) {
  auto* self = static_cast<UsbDacHost*>(arg);
  self->note("tone: 440, 660, 880 Hz, 1 s each, -30 dBFS");
  constexpr size_t BLOCK = SOURCE_RATE / 100;  // 10 ms
  int16_t block[BLOCK];
  for (const float frequency : {0.0f, 440.0f, 660.0f, 880.0f, 0.0f}) {
    const float step = 2.0f * PI * frequency / SOURCE_RATE;
    float phase = 0.0f;
    const int blocks = frequency == 0.0f ? 30 : 100;
    for (int b = 0; b < blocks && !self->stopTone_; b++) {
      for (size_t i = 0; i < BLOCK; i++) {
        block[i] = static_cast<int16_t>(TONE_AMPLITUDE * sinf(phase));
        phase += step;
        if (phase > 2.0f * PI) phase -= 2.0f * PI;
      }
      if (self->write(block, BLOCK, 100) < BLOCK) self->stopTone_ = true;
    }
  }
  self->note(self->stopTone_ ? "tone stopped" : "tone done");
  self->toneTask_ = nullptr;
  vTaskDelete(nullptr);
}

#endif
