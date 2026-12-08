#include "UsbDacHost.h"

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC

#include <Arduino.h>
#include <Logging.h>
#include <driver/usb_serial_jtag.h>
#include <esp_heap_caps.h>
#include <esp_intr_alloc.h>
#include <esp_log.h>
#include <freertos/idf_additions.h>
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

[[maybe_unused]] constexpr char TAG[] = "USBDAC";
constexpr uint32_t STREAM_RATE = 48000;
constexpr uint32_t SOURCE_RATE = 16000;
constexpr uint32_t UPSAMPLE = STREAM_RATE / SOURCE_RATE;
constexpr size_t TAPS_PER_PHASE = 12;
constexpr uint32_t FRAME_BYTES = 4;  // 16-bit stereo
// 42.7 ms of 48 kHz stereo; PSRAM, as the stream only copies out of it.
constexpr uint32_t RING_FRAMES = 2048;
constexpr uint32_t URB_MS = 4;
// The isochronous schedule holds 64 (micro)frames, 3 of them kept as margin.
constexpr uint32_t MAX_URB_UNITS = 61;
constexpr size_t CTRL_DATA_BYTES = 512;
constexpr uint32_t CTRL_TIMEOUT_MS = 1000;
// The e-ink feeder tasks run at configMAX_PRIORITIES - 1 on both cores for a
// whole refresh; any lower and the stream would starve through every refresh.
constexpr UBaseType_t USB_PRIORITY = configMAX_PRIORITIES - 1;
constexpr BaseType_t USB_CORE = 0;
// Both stacks are in PSRAM: neither task touches flash, the SD card or NVS.
constexpr uint32_t SESSION_STACK = 8192;
constexpr uint32_t LIB_STACK = 5120;
constexpr uint32_t STATS_MS = 5000;
constexpr uint32_t WATCH_MS = 1000;
constexpr uint8_t WATCH_STRIKES = 2;  // consecutive bad samples before the watch stops a session
// Teardown waits, each bounded so that all of them fit in stopNow()'s 3 s.
constexpr uint32_t PORT_OFF_MS = 200;
constexpr uint32_t TRANSFERS_MS = 300;
constexpr uint32_t LIB_EXIT_MS = 300;
constexpr uint32_t WRITER_EXIT_MS = 150;
constexpr uint32_t UNPLUG_SEEN_MS = 10;  // the host task's turn before the teardown order is chosen
constexpr uint32_t VBUS_GONE_MS = 200;
constexpr uint32_t WRITE_WAIT_MS = 100;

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

struct HeapFigures {
  size_t internalFree, internalLargest, dmaFree, dmaLargest;
};

HeapFigures heapFigures() {
  return {heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
          heap_caps_get_free_size(MALLOC_CAP_DMA), heap_caps_get_largest_free_block(MALLOC_CAP_DMA)};
}

[[maybe_unused]] const char* failName(const UsbDacHost::Fail cause) {
  switch (cause) {
    case UsbDacHost::Fail::None:
      return "none";
    case UsbDacHost::Fail::Unsupported:
      return "unsupported";
    case UsbDacHost::Fail::PortPowered:
      return "port powered";
    case UsbDacHost::Fail::RestartNeeded:
      return "restart needed";
    case UsbDacHost::Fail::NoMemory:
      return "no memory";
  }
  return "?";
}

// A host or client error is not the dongle's fault: only a restart clears it.
UsbDacHost::Fail failFor(const esp_err_t err) {
  return err == ESP_ERR_NO_MEM ? UsbDacHost::Fail::NoMemory : UsbDacHost::Fail::RestartNeeded;
}

// The tasks whose stacks may run the log hook; set by each task for its lifetime.
std::atomic<TaskHandle_t> g_sessionTask{nullptr};
std::atomic<TaskHandle_t> g_libTask{nullptr};

// While a session runs, ESP-IDF's log lines (errors only in this build) also
// go to the log: the host stack reports reset and enumeration failures there
// and nowhere else. The hook is global but only the session and host tasks (big
// stacks) format the line; any other task, such as the 2 KB ipc tasks, passes the
// message straight on. It also skips interrupt context and does not re-enter itself.
vprintf_like_t g_previousVprintf = nullptr;
bool g_hooked = false;
std::atomic<bool> g_inHook{false};

int captureIdfLog(const char* format, va_list args) {
  const TaskHandle_t self = xPortInIsrContext() ? nullptr : xTaskGetCurrentTaskHandle();
  const bool ours = self != nullptr && (self == g_sessionTask.load() || self == g_libTask.load());
  if (ours && !g_inHook.exchange(true)) {
    char text[112];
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
    if (*line != '\0') LOG_ERR("USBH", "%s", line);
    g_inHook = false;
  }
  return g_previousVprintf ? g_previousVprintf(format, args) : 0;
}

// Required, not only logging: the S31 sdkconfig enables the enumeration
// filter, and enum.c cancels every device that no filter accepts.
bool onEnumerate(const usb_device_desc_t*, uint8_t*) { return true; }

}  // namespace

// ---------------------------------------------------------------- main loop API

UsbDacHost::Stage UsbDacHost::stage() const {
  const Stage now = stage_.load();
  if (now == Stage::Off || now == Stage::Failed) return now;
  // A power-watch trip reads Failed at once; its cause is already published.
  if (tripped_.load()) return Stage::Failed;
  // Stopping or tearing down: not usable until the teardown has finished.
  if (stopRequested_.load() || tearingDown_.load()) return Stage::Starting;
  return now;
}

bool UsbDacHost::released() const {
  const Stage now = stage_.load();
  return (now == Stage::Off || now == Stage::Failed) && !hostInstalled_.load() && !libRunning_.load();
}

void UsbDacHost::startAsync() {
  const Stage now = stage_.load();
  if (now != Stage::Off && now != Stage::Failed) return;
  cause_ = Fail::None;
  stopRequested_ = false;
  tearingDown_ = false;
  tripped_ = false;
  watchTrip_ = false;
  stage_ = Stage::Starting;
  if (xTaskCreatePinnedToCoreWithCaps(sessionEntry, "dac_cls", SESSION_STACK, this, USB_PRIORITY, nullptr, USB_CORE,
                                      MALLOC_CAP_SPIRAM) != pdPASS) {
    LOG_ERR(TAG, "no PSRAM for the session task");
    cause_ = Fail::NoMemory;
    stage_ = Stage::Failed;
  }
}

void UsbDacHost::stopAsync() { stopRequested_ = true; }

bool UsbDacHost::stopNow(const uint32_t budgetMs) {
  const auto idle = [this] {
    const Stage now = stage_.load();
    return now == Stage::Off || now == Stage::Failed;
  };
  if (idle()) return true;
  stopRequested_ = true;
  const uint32_t start = millis();
  while (!idle() && millis() - start < budgetMs) delay(5);
  if (idle()) return true;
  // The session task is stuck: still end the boost and give the port back.
  LOG_ERR(TAG, "stop timed out after %u ms", static_cast<unsigned>(budgetMs));
  restartNeeded_ = true;
  releasePower();
  return false;
}

const char* UsbDacHost::deviceName() const {
  const int index = nameIndex_.load();
  return index < 0 ? "" : names_[index];
}

void UsbDacHost::publishName(const char* name) {
  if (!name) {
    nameIndex_ = -1;
    return;
  }
  const int index = static_cast<int>(nameWrites_++ & 1);
  strncpy(names_[index], name, NAME_CAPACITY - 1);
  names_[index][NAME_CAPACITY - 1] = '\0';
  nameIndex_ = index;
}

// ---------------------------------------------------------------- session

void UsbDacHost::sessionEntry(void* arg) {
  static_cast<UsbDacHost*>(arg)->session();
  // The stack is freed by the idle task; nothing here touches the object any more.
  vTaskDeleteWithCaps(nullptr);
}

void UsbDacHost::session() {
  g_sessionTask = xTaskGetCurrentTaskHandle();
  LOG_INF(TAG, "start");
  Fail cause = beginSession();
  End end = End::Failed;
  if (cause == Fail::None) end = runSession(cause);
  endSession(end);
  switch (end) {
    case End::Stopped:
      LOG_INF(TAG, "stop: requested");
      break;
    case End::Detached:
      LOG_INF(TAG, "stop: device detached");
      break;
    case End::Failed:
      LOG_INF(TAG, "stop: failed, %s", failName(cause));
      break;
  }
  if (end == End::Failed) {
    cause_ = cause;
    stage_ = Stage::Failed;
  } else {
    stage_ = Stage::Off;
  }
}

UsbDacHost::Fail UsbDacHost::beginSession() {
  if (restartNeeded_) {
    LOG_ERR(TAG, "refused: an earlier stop did not finish, restart the device");
    return Fail::RestartNeeded;
  }
  if (tud_inited && tud_inited()) {
    LOG_ERR(TAG, "refused: USB Drive ran since boot and holds the controller");
    return Fail::RestartNeeded;
  }
  uint8_t ctrl1 = 0, ctrl3 = 0, status1 = 0, fault = 0, part = 0;
  if (!power::readStatus(ctrl1, ctrl3, status1, fault) || !power::readReg(power::REG_PART, part)) {
    LOG_ERR(TAG, "refused: charger 0x6B did not answer");
    return Fail::RestartNeeded;
  }
  if (part != power::PART_CODE) {
    LOG_ERR(TAG, "refused: charger part 0x%02x not 0x%02x", part, power::PART_CODE);
    return Fail::RestartNeeded;
  }
  // Before the VBUS check: with the boost on, 0x1F reads "present" by itself.
  if (ctrl3 & power::EN_OTG) {
    LOG_ERR(TAG, "refused: boost already on (18=%02x), restart the device", ctrl3);
    return Fail::RestartNeeded;
  }
  if ((fault & 0x80) == 0) {
    LOG_ERR(TAG, "refused: external VBUS present (1f=%02x)", fault);
    return Fail::PortPowered;
  }
  if (usb_serial_jtag_is_connected()) {
    LOG_ERR(TAG, "refused: a PC is on the serial link");
    return Fail::PortPowered;
  }
  int16_t ma = 0;
  if (power::gaugeCharging(ma)) {
    LOG_ERR(TAG, "refused: gauge shows charge current, %d mA", static_cast<int>(ma));
    return Fail::PortPowered;
  }

  if (!g_tapsReady) makeTaps();
  if (!ring_) ring_ = static_cast<uint32_t*>(heap_caps_malloc(RING_FRAMES * sizeof(uint32_t), MALLOC_CAP_SPIRAM));
  if (!ring_) {
    LOG_ERR(TAG, "no PSRAM for the %u-byte ring", static_cast<unsigned>(RING_FRAMES * sizeof(uint32_t)));
    return Fail::NoMemory;
  }

  boosted_ = true;
  if (!power::boostOn(charger_)) {
    LOG_ERR(TAG, "boost on failed");
    if (!charger_.saved) boosted_ = false;  // no register was written
    return Fail::RestartNeeded;
  }
  // The vendor reads VBUS_STAT 7 while the boost runs.
  if (!power::waitOtg(power::OTG_CONFIRM_MS)) {
    uint8_t status = 0;
    power::readReg(power::REG_STATUS1, status);
    LOG_ERR(TAG, "boost did not reach OTG, VBUS_STAT %u", status & 0x07);
    return Fail::RestartNeeded;
  }
  power::routeToOtg();
  routed_ = true;

  if (!g_hooked) {
    g_previousVprintf = esp_log_set_vprintf(captureIdfLog);
    g_hooked = true;
  }
  const HeapFigures before = heapFigures();
  costInternal_ = before.internalFree;
  costDma_ = before.dmaFree;
  usb_host_config_t config = {};
  // Levels 1-3: the vendor firmware found no free level-1 slot on its busy core.
  config.intr_flags = ESP_INTR_FLAG_LOWMED;
  config.fsls_only = false;
  config.enum_filter_cb = onEnumerate;
  esp_err_t err = usb_host_install(&config);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "usb_host_install: %s", esp_err_to_name(err));
    return failFor(err);
  }
  hostInstalled_ = true;

  stopLib_ = false;
  libRunning_ = true;
  if (xTaskCreatePinnedToCoreWithCaps(libEntry, "dac_lib", LIB_STACK, this, USB_PRIORITY, nullptr, USB_CORE,
                                      MALLOC_CAP_SPIRAM) != pdPASS) {
    libRunning_ = false;
    LOG_ERR(TAG, "no PSRAM for the host task");
    return Fail::NoMemory;
  }

  usb_host_client_config_t clientConfig = {};
  clientConfig.is_synchronous = false;
  clientConfig.max_num_event_msg = 5;
  clientConfig.async.client_event_callback = [](const usb_host_client_event_msg_t* msg, void* arg) {
    auto* self = static_cast<UsbDacHost*>(arg);
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
      self->newDevice_ = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
      self->deviceGone_ = true;
    }
  };
  clientConfig.async.callback_arg = this;
  usb_host_client_handle_t client = nullptr;
  err = usb_host_client_register(&clientConfig, &client);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "usb_host_client_register: %s", esp_err_to_name(err));
    return failFor(err);
  }
  client_ = client;
  newDevice_ = 0;
  deviceGone_ = false;
  // A DAC already in the port can finish enumerating before this client exists.
  uint8_t present[4] = {};
  int presentCount = 0;
  if (usb_host_device_addr_list_fill(4, present, &presentCount) == ESP_OK && presentCount > 0) {
    newDevice_ = present[0];
  }
  usb_transfer_t* ctrl = nullptr;
  err = usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + CTRL_DATA_BYTES, 0, &ctrl);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "control transfer alloc: %s", esp_err_to_name(err));
    return Fail::NoMemory;
  }
  ctrl_ = ctrl;
  ctrlAbandoned_ = false;

  watchTrip_ = false;
  watchBad_ = 0;
  lastWatchMs_ = millis();
  watching_ = true;
  stage_ = Stage::Waiting;
  return Fail::None;
}

UsbDacHost::End UsbDacHost::runSession(Fail& cause) {
  uint32_t lastStats = millis();
  for (;;) {
    if (stopRequested_) return End::Stopped;
    usb_host_client_handle_events(client_, pdMS_TO_TICKS(50));
    if (watchTrip_) {
      // The cause goes out before the detach counter moves.
      cause = Fail::PortPowered;
      cause_ = cause;
      tripped_ = true;
      detaches_++;
      return End::Failed;
    }
    if (deviceGone_.exchange(false)) {
      detaches_++;
      return End::Detached;
    }
    const uint8_t address = newDevice_.exchange(0);
    if (address != 0) {
      if (device_) {
        LOG_INF(TAG, "device at address %u ignored: one device at a time", address);
      } else {
        openDevice(address, cause);
        if (cause != Fail::None) return End::Failed;
      }
    }
    if (streaming_ && outInFlight_ <= 0) {
      LOG_ERR(TAG, "the stream stopped");
      cause = Fail::RestartNeeded;
      return End::Failed;
    }
    if (streaming_ && millis() - lastStats >= STATS_MS) {
      logStats();
      lastStats = millis();
    }
  }
}

// Teardown order matters: the reference firmware crashed in proc_req_callback
// when the host was uninstalled with the root port still powered. An unplugged
// device is closed before the root port goes off: esp-usb recycles its port when
// it is freed, and aborts if the port is no longer in recovery by then.
void UsbDacHost::endSession(const End end) {
  tearingDown_ = true;
  watching_ = false;
  const bool hadBoost = boosted_.load();
  // A charger or PC fights the boost for VBUS: end the boost before anything else.
  if (watchTrip_.load()) releaseBoost();
  streamOpen_ = false;
  for (uint32_t waited = 0; writers_.load() > 0 && waited < WRITER_EXIT_MS; waited += 2) delay(2);
  streaming_ = false;

  // A control transfer that timed out comes back once the device is gone.
  const auto awaitControl = [this] {
    for (const uint32_t start = millis();
         ctrl_ && ctrlAbandoned_ && !ctrlDone_ && client_ && millis() - start < TRANSFERS_MS;) {
      usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
    }
  };
  // An unplug the session loop has not seen yet. The host task (same priority, same core) turns its port event
  // into DEV_GONE during the delay; handling client events alone would not let it run.
  if (client_) {
    delay(UNPLUG_SEEN_MS);
    usb_host_client_handle_events(client_, 0);
  }
  bool portOffSafe = true;
  if (device_ && (end == End::Detached || deviceGone_.load())) {
    allFree_ = false;
    awaitControl();
    closeDevice();
    // The host task sees ALL_FREE only after the port's recycle has run.
    for (const uint32_t start = millis(); !device_ && !allFree_ && millis() - start < TRANSFERS_MS;) {
      usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
    }
    if (!allFree_) {
      LOG_ERR(TAG, "the unplugged device was not freed");
      restartNeeded_ = true;
      portOffSafe = false;  // a recycle still to come would abort with the port off
    }
  }

  if (hostInstalled_ && portOffSafe) {
    const esp_err_t err = usb_host_lib_set_root_port_power(false);
    if (err != ESP_OK) LOG_ERR(TAG, "root port power off: %s", esp_err_to_name(err));
  }
  // The completions of the stopped transfers and the device's removal arrive
  // as client events.
  for (const uint32_t start = millis(); hostInstalled_ && millis() - start < PORT_OFF_MS;) {
    if (client_) {
      usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
    } else {
      delay(10);
    }
  }
  deviceGone_ = false;
  newDevice_ = 0;
  awaitControl();
  if (device_) closeDevice();
  if (ctrl_) {
    if (!ctrlAbandoned_ || ctrlDone_) {
      usb_host_transfer_free(ctrl_);
      ctrl_ = nullptr;
    } else {
      LOG_ERR(TAG, "a control transfer did not return");
      restartNeeded_ = true;
    }
  }
  if (client_) {
    const esp_err_t err = usb_host_client_deregister(client_);
    if (err == ESP_OK) {
      client_ = nullptr;
    } else {
      LOG_ERR(TAG, "usb_host_client_deregister: %s", esp_err_to_name(err));
      restartNeeded_ = true;
    }
  }

  if (libRunning_) {
    stopLib_ = true;
    usb_host_lib_unblock();
    for (uint32_t waited = 0; libRunning_ && waited < LIB_EXIT_MS; waited += 10) delay(10);
    if (libRunning_) {
      LOG_ERR(TAG, "host task did not stop");
      restartNeeded_ = true;
    }
  }
  if (hostInstalled_ && !libRunning_ && !client_ && portOffSafe) {
    const esp_err_t err = usb_host_uninstall();
    if (err == ESP_OK) {
      hostInstalled_ = false;
    } else {
      LOG_ERR(TAG, "usb_host_uninstall: %s", esp_err_to_name(err));
      restartNeeded_ = true;
    }
  } else if (hostInstalled_) {
    restartNeeded_ = true;
  }

  releasePower();
  if (hadBoost) logBoostOff();
  if (g_hooked) {
    esp_log_set_vprintf(g_previousVprintf);
    g_previousVprintf = nullptr;
    g_hooked = false;
  }
  g_sessionTask = nullptr;
  publishName(nullptr);
  // A producer still inside write() keeps the ring for the next session.
  if (ring_ && writers_.load() == 0) {
    heap_caps_free(ring_);
    ring_ = nullptr;
  }
  if (restartNeeded_) LOG_ERR(TAG, "restart the device before the next session");
}

// Boost off first, then the port back to USB Serial/JTAG. Safe from either
// side: each part runs once.
void UsbDacHost::releasePower() {
  releaseBoost();
  if (routed_.exchange(false)) power::releaseRoute();
}

// After the boost has ended: whether VBUS left the port (0x1F bit 7), the
// boost bit (0x18) and the battery current.
void UsbDacHost::logBoostOff() {
  uint8_t ctrl1 = 0, ctrl3 = 0, status1 = 0, fault = 0;
  uint32_t waited = 0;
  bool read = power::readStatus(ctrl1, ctrl3, status1, fault);
  for (; read && (fault & 0x80) == 0 && waited < VBUS_GONE_MS; waited += 10) {
    delay(10);
    read = power::readStatus(ctrl1, ctrl3, status1, fault);
  }
  int16_t ma = 0;
  if (!read || !power::readGauge(power::GAUGE_CURRENT, ma)) {
    LOG_ERR(TAG, "boost off: charger or gauge did not answer");
    return;
  }
  LOG_INF(TAG, "boost off: VBUS %s after %u ms, 18=%02x 1f=%02x, battery %d mA", (fault & 0x80) ? "gone" : "present",
          static_cast<unsigned>(waited), ctrl3, fault, static_cast<int>(ma));
}

void UsbDacHost::releaseBoost() {
  if (boosted_.exchange(false)) {
    if (!power::boostOff(charger_)) LOG_ERR(TAG, "a charger write failed ending the boost");
    charger_ = {};
  }
}

// ---------------------------------------------------------------- host task

void UsbDacHost::libEntry(void* arg) {
  auto* self = static_cast<UsbDacHost*>(arg);
  g_libTask = xTaskGetCurrentTaskHandle();
  self->libLoop();
  g_libTask = nullptr;
  self->libRunning_ = false;
  vTaskDeleteWithCaps(nullptr);
}

void UsbDacHost::libLoop() {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(pdMS_TO_TICKS(50), &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) allFree_ = true;
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    watchPower();
    if (!stopLib_) continue;
    if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) return;
    usb_host_lib_info_t info = {};
    if (usb_host_lib_info(&info) == ESP_OK && info.num_clients == 0) {
      if (info.num_devices == 0) return;
      usb_host_device_free_all();
    }
  }
}

// Runs here, not on the session task, so that a busy I2C bus never delays a
// transfer refill. A charger or a PC in the port takes VBUS over from the
// boost; the gauge catches it when VBUS_STAT is not trusted.
void UsbDacHost::watchPower() {
  if (!watching_.load() || millis() - lastWatchMs_ < WATCH_MS) return;
  lastWatchMs_ = millis();
  uint8_t status = 0;
  int16_t ma = 0;
  bool bad = false;
  if (power::readReg(power::REG_STATUS1, status) && (status & 0x07) != 7) {
    LOG_ERR(TAG, "power watch: VBUS_STAT %u left OTG", status & 0x07);
    bad = true;
  }
  uint8_t fault = 0;
  if (power::readReg(power::REG_FAULT, fault)) faultReg_ = fault;
  if (power::readGauge(power::GAUGE_CURRENT, ma)) {
    batteryMa_ = ma;
    if (ma > power::CHARGING_MA) {
      LOG_ERR(TAG, "power watch: gauge shows charge current, %d mA", static_cast<int>(ma));
      bad = true;
    }
  }
  if (!bad) {
    watchBad_ = 0;
  } else if (++watchBad_ >= WATCH_STRIKES) {
    watchTrip_ = true;
  }
}

// ---------------------------------------------------------------- control transfers

void UsbDacHost::controlDone(usb_transfer_t* transfer) {
  static_cast<UsbDacHost*>(transfer->context)->ctrlDone_ = true;
}

// Session task only. Waits by running the client's events, so the completion
// callback can run.
bool UsbDacHost::control(const uint8_t requestType, const uint8_t request, const uint16_t value, const uint16_t index,
                         uint8_t* data, const uint16_t length, uint16_t* received) {
  if (!ctrl_ || ctrlAbandoned_ || !device_ || length > CTRL_DATA_BYTES) return false;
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
    LOG_ERR(TAG, "control %02x/%02x submit: %s", requestType, request, esp_err_to_name(err));
    return false;
  }
  const unsigned long start = millis();
  while (!ctrlDone_ && millis() - start < CTRL_TIMEOUT_MS) {
    usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
  }
  if (!ctrlDone_) {
    // The stack still owns the transfer: no more control requests, and
    // endSession() frees it once the stack has handed it back.
    LOG_ERR(TAG, "control %02x/%02x timed out", requestType, request);
    ctrlAbandoned_ = true;
    return false;
  }
  if (ctrl_->status != USB_TRANSFER_STATUS_COMPLETED) {
    LOG_ERR(TAG, "control %02x/%02x v%04x i%04x: status %d", requestType, request, value, index,
            static_cast<int>(ctrl_->status));
    return false;
  }
  const int got = ctrl_->actual_num_bytes - static_cast<int>(sizeof(usb_setup_packet_t));
  if (in && data && got > 0) memcpy(data, ctrl_->data_buffer + sizeof(usb_setup_packet_t), std::min<int>(got, length));
  if (received) *received = got > 0 ? static_cast<uint16_t>(got) : 0;
  return true;
}

// ---------------------------------------------------------------- device setup

void UsbDacHost::openDevice(const uint8_t address, Fail& cause) {
  cause = Fail::Unsupported;
  usb_device_handle_t device = nullptr;
  esp_err_t err = usb_host_device_open(client_, address, &device);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "usb_host_device_open(%u): %s", address, esp_err_to_name(err));
    return;
  }
  device_ = device;

  usb_device_info_t info = {};
  if (usb_host_device_info(device, &info) != ESP_OK) {
    LOG_ERR(TAG, "no device info");
    return;
  }
  highSpeed_ = info.speed == USB_SPEED_HIGH;
  ep0Mps_ = info.bMaxPacketSize0;
  char product[NAME_CAPACITY];
  ascii(info.str_desc_product, product, sizeof(product));
  const usb_device_desc_t* dd = nullptr;
  const bool haveDescriptor = usb_host_get_device_descriptor(device, &dd) == ESP_OK && dd;
  const unsigned vendor = haveDescriptor ? dd->idVendor : 0;
  const unsigned productId = haveDescriptor ? dd->idProduct : 0;
  if (product[0] == '\0') snprintf(product, sizeof(product), "%04x:%04x", vendor, productId);
  publishName(product);
  LOG_INF(TAG, "device %04x:%04x \"%s\", %s speed", vendor, productId, product,
          info.speed == USB_SPEED_HIGH   ? "high"
          : info.speed == USB_SPEED_FULL ? "full"
                                         : "low");
  if (!highSpeed_) {
    LOG_ERR(TAG, "unsupported: not a high speed device");
    return;
  }
  const usb_config_desc_t* cd = nullptr;
  if (usb_host_get_active_config_descriptor(device, &cd) != ESP_OK || !cd) {
    LOG_ERR(TAG, "no configuration descriptor");
    return;
  }
  if (!parseUac2(reinterpret_cast<const uint8_t*>(cd), cd->wTotalLength) || !configureStream()) return;
  cause = startStream();
  if (cause != Fail::None) return;
  streamOpen_ = true;
  stage_ = Stage::Streaming;
  logSessionCost();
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
      if (e.id != 0) entities_[entityCount_++] = e;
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
    LOG_ERR(TAG, "unsupported: no audio control interface");
    return false;
  }
  if (acProtocol_ != PROTOCOL_UAC2) {
    LOG_ERR(TAG, "unsupported: audio protocol %02x is not UAC2", acProtocol_);
    return false;
  }

  // Stereo PCM playback in 16-bit slots.
  const Alt* best = nullptr;
  for (size_t i = 0; i < altCount_ && !best; i++) {
    const Alt& a = alts_[i];
    if (a.outEp != 0 && a.formatType == 1 && (a.formats & 0x01) != 0 && a.channels == 2 && a.subslot == 2 &&
        a.bits == 16) {
      best = &a;
    }
  }
  if (!best) {
    LOG_ERR(TAG, "unsupported: no 16-bit stereo playback setting");
    return false;
  }
  alt_ = *best;

  // Input terminal, then any selector or multiplier, to the clock source.
  const Entity* terminal = entity(alt_.terminal);
  if (!terminal || terminal->subtype != AC_INPUT_TERMINAL) {
    LOG_ERR(TAG, "unsupported: terminal %u not found", alt_.terminal);
    return false;
  }
  uint8_t clock = terminal->clock;
  for (int hop = 0; hop < 4; hop++) {
    const Entity* e = entity(clock);
    if (!e) break;
    if (e->subtype == AC_CLOCK_SOURCE) {
      clockId_ = clock;
      return true;
    }
    if (e->subtype != AC_CLOCK_SELECTOR && e->subtype != AC_CLOCK_MULTIPLIER) break;
    clock = e->input[0];
  }
  LOG_ERR(TAG, "unsupported: no clock source behind terminal %u", alt_.terminal);
  return false;
}

bool UsbDacHost::configureStream() {
  esp_err_t err = usb_host_interface_claim(client_, device_, alt_.iface, alt_.alt);
  if (err != ESP_OK) {
    LOG_ERR(TAG, "usb_host_interface_claim(%u, %u): %s", alt_.iface, alt_.alt, esp_err_to_name(err));
    return false;
  }
  claimed_ = true;
  if (!control(STANDARD_INTERFACE_OUT, REQUEST_SET_INTERFACE, alt_.alt, alt_.iface, nullptr, 0, nullptr)) {
    LOG_ERR(TAG, "SET_INTERFACE %u/%u failed", alt_.iface, alt_.alt);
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
        if (STREAM_RATE >= lo && STREAM_RATE <= hi && (step == 0 || (STREAM_RATE - lo) % step == 0)) offered = true;
      }
    }
  }
  if (!offered) {
    LOG_ERR(TAG, "unsupported: 48 kHz not offered");
    return false;
  }
  uint8_t rate[4] = {static_cast<uint8_t>(STREAM_RATE), static_cast<uint8_t>(STREAM_RATE >> 8),
                     static_cast<uint8_t>(STREAM_RATE >> 16), 0};
  if (!control(CLASS_INTERFACE_OUT, REQUEST_CUR, SAMPLING_FREQ_CONTROL, index, rate, 4, nullptr)) {
    LOG_ERR(TAG, "setting 48 kHz failed");
  }
  uint32_t clockRate = STREAM_RATE;
  if (control(CLASS_INTERFACE_IN, REQUEST_CUR, SAMPLING_FREQ_CONTROL, index, buffer, 4, &got) && got >= 4) {
    clockRate = le32(buffer);
  }
  if (clockRate != STREAM_RATE) {
    LOG_ERR(TAG, "unsupported: clock stays at %lu Hz", static_cast<unsigned long>(clockRate));
    return false;
  }

  const uint8_t interval = alt_.outInterval == 0 ? 1 : std::min<uint8_t>(alt_.outInterval, 16);
  intervalUnits_ = 1u << (interval - 1);
  const uint32_t unitsPerSecond = highSpeed_ ? 8000 : 1000;
  const uint32_t packetsPerSecond = std::max<uint32_t>(1, unitsPerSecond / intervalUnits_);
  nominalQ16_ = static_cast<uint32_t>((static_cast<uint64_t>(STREAM_RATE) << 16) / packetsPerSecond);
  perPacketQ16_ = nominalQ16_;
  maxFrames_ = std::min<uint32_t>(alt_.outMps / FRAME_BYTES, (nominalQ16_ >> 16) + 2);
  packetsPerUrb_ = std::max<uint32_t>(1, packetsPerSecond * URB_MS / 1000);
  packetsPerUrb_ = std::min<uint32_t>(packetsPerUrb_, std::max<uint32_t>(1, MAX_URB_UNITS / intervalUnits_));
  LOG_INF(TAG, "format as %u/%u, 16-bit stereo %lu Hz, %lu packets/s of %lu.%03lu frames, %lu per transfer", alt_.iface,
          alt_.alt, static_cast<unsigned long>(STREAM_RATE), static_cast<unsigned long>(packetsPerSecond),
          static_cast<unsigned long>(nominalQ16_ >> 16),
          static_cast<unsigned long>((nominalQ16_ & 0xFFFF) * 1000 >> 16), static_cast<unsigned long>(packetsPerUrb_));
  if (maxFrames_ == 0) {
    LOG_ERR(TAG, "unsupported: endpoint too small for one frame");
    return false;
  }
  return true;
}

UsbDacHost::Fail UsbDacHost::startStream() {
  ringHead_ = 0;
  ringTail_ = 0;
  accumQ16_ = 0;
  fbShift_ = 99;
  packetsSkipped_ = packetsBad_ = underrunFrames_ = statusLogged_ = 0;
  minFillFrames_ = RING_FRAMES;
  fbMin_ = UINT32_MAX;
  fbMax_ = 0;
  inFlight_ = 0;
  outInFlight_ = 0;
  memset(history_, 0, sizeof(history_));

  // usb_host_transfer_alloc() takes the data buffer from DMA-capable RAM, in
  // PSRAM or internal depending on the esp-usb build; the transfer header and
  // packet descriptors come from the default heap. Freed in closeDevice().
  const size_t bytes = packetsPerUrb_ * maxFrames_ * FRAME_BYTES;
  for (auto*& t : out_) {
    if (usb_host_transfer_alloc(bytes, packetsPerUrb_, &t) != ESP_OK) {
      LOG_ERR(TAG, "no memory for %u-byte transfers", static_cast<unsigned>(bytes));
      return Fail::NoMemory;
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
        LOG_ERR(TAG, "no memory for feedback transfers");
        return Fail::NoMemory;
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
      LOG_ERR(TAG, "feedback submit: %s", esp_err_to_name(err));
    }
  }
  for (auto* t : out_) {
    fillOut(t);
    const esp_err_t err = usb_host_transfer_submit(t);
    if (err != ESP_OK) {
      LOG_ERR(TAG, "stream submit: %s", esp_err_to_name(err));
      streaming_ = false;
      return Fail::Unsupported;
    }
    inFlight_++;
    outInFlight_++;
  }
  return Fail::None;
}

// The device is already gone (unplugged, or the root port is off): no request
// goes to it. Halting and flushing the endpoints returns the transfers in
// flight; then everything is freed.
void UsbDacHost::closeDevice() {
  streaming_ = false;
  if (inFlight_ > 0) {
    for (const uint8_t ep : {alt_.outEp, alt_.fbEp}) {
      if (ep == 0) continue;
      usb_host_endpoint_halt(device_, ep);
      usb_host_endpoint_flush(device_, ep);
    }
  }
  for (const uint32_t start = millis(); inFlight_ > 0 && millis() - start < TRANSFERS_MS;) {
    usb_host_client_handle_events(client_, pdMS_TO_TICKS(10));
  }
  if (inFlight_ > 0) {
    // The stack still owns them; the device stays open and the host cannot be removed.
    LOG_ERR(TAG, "%d transfers did not return", inFlight_);
    restartNeeded_ = true;
    return;
  }
  for (auto*& t : out_) {
    if (t) usb_host_transfer_free(t);
    t = nullptr;
  }
  for (auto*& t : fb_) {
    if (t) usb_host_transfer_free(t);
    t = nullptr;
  }
  if (claimed_) {
    const esp_err_t err = usb_host_interface_release(client_, device_, alt_.iface);
    if (err != ESP_OK) LOG_ERR(TAG, "usb_host_interface_release: %s", esp_err_to_name(err));
  }
  claimed_ = false;
  const esp_err_t err = usb_host_device_close(client_, device_);
  if (err != ESP_OK) LOG_ERR(TAG, "usb_host_device_close: %s", esp_err_to_name(err));
  device_ = nullptr;
}

// ---------------------------------------------------------------- stream

// Session task only: the transfer callbacks run inside the client's events.
void UsbDacHost::fillOut(usb_transfer_t* transfer) {
  uint8_t* out = transfer->data_buffer;
  uint32_t tail = ringTail_.load(std::memory_order_relaxed);
  const uint32_t head = ringHead_.load(std::memory_order_acquire);
  minFillFrames_ = std::min(minFillFrames_, head - tail);
  // A producer that wrote in the last 100 ms is mid-stream: running dry is an underrun.
  const bool producing = millis() - lastWriteMs_.load() < 100;
  int total = 0;
  for (int p = 0; p < transfer->num_isoc_packets; p++) {
    accumQ16_ += perPacketQ16_;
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
      memcpy(out, &frame, FRAME_BYTES);
      out += FRAME_BYTES;
    }
    transfer->isoc_packet_desc[p].num_bytes = static_cast<int>(frames * FRAME_BYTES);
    total += static_cast<int>(frames * FRAME_BYTES);
  }
  transfer->num_bytes = total;
  ringTail_.store(tail, std::memory_order_release);
}

void UsbDacHost::outDone(usb_transfer_t* transfer) {
  auto* self = static_cast<UsbDacHost*>(transfer->context);
  for (int p = 0; p < transfer->num_isoc_packets; p++) {
    const auto status = transfer->isoc_packet_desc[p].status;
    if (status == USB_TRANSFER_STATUS_SKIPPED) {
      self->packetsSkipped_++;
    } else if (status != USB_TRANSFER_STATUS_COMPLETED) {
      self->packetsBad_++;
    }
  }
  const auto status = transfer->status;
  const bool ended = status == USB_TRANSFER_STATUS_NO_DEVICE || status == USB_TRANSFER_STATUS_CANCELED;
  // A removed device may report here before its own event.
  if (status == USB_TRANSFER_STATUS_NO_DEVICE) self->deviceGone_ = true;
  if (!ended && status != USB_TRANSFER_STATUS_COMPLETED && self->statusLogged_++ < 4) {
    LOG_ERR(TAG, "stream transfer status %d", static_cast<int>(status));
  }
  if (!ended && self->streaming_) {
    self->fillOut(transfer);
    if (usb_host_transfer_submit(transfer) == ESP_OK) return;
    LOG_ERR(TAG, "stream resubmit failed");
  }
  self->inFlight_--;
  self->outInFlight_--;
}

void UsbDacHost::feedbackDone(usb_transfer_t* transfer) {
  auto* self = static_cast<UsbDacHost*>(transfer->context);
  const auto& packet = transfer->isoc_packet_desc[0];
  if (transfer->status == USB_TRANSFER_STATUS_COMPLETED && packet.status == USB_TRANSFER_STATUS_COMPLETED &&
      packet.actual_num_bytes >= 3) {
    const uint8_t* d = transfer->data_buffer;
    const uint32_t raw = d[0] | d[1] << 8 | d[2] << 16 | (packet.actual_num_bytes >= 4 ? d[3] << 24 : 0);
    self->applyFeedback(raw);
  }
  const auto status = transfer->status;
  const bool ended = status == USB_TRANSFER_STATUS_NO_DEVICE || status == USB_TRANSFER_STATUS_CANCELED;
  if (!ended && self->streaming_) {
    if (usb_host_transfer_submit(transfer) == ESP_OK) return;
    LOG_ERR(TAG, "feedback resubmit failed");
  }
  self->inFlight_--;
}

// The device's rate in frames per (micro)frame, 16.16 on high speed and 10.14
// on full speed; some devices send other shifts, so the first value near the
// nominal rate picks the shift, as Linux does.
void UsbDacHost::applyFeedback(const uint32_t raw) {
  fbMin_ = std::min(fbMin_, raw);
  fbMax_ = std::max(fbMax_, raw);
  const uint32_t nominal = nominalQ16_ / intervalUnits_;
  const auto near = [nominal](const uint64_t v) { return v + nominal / 8 >= nominal && v <= nominal + nominal / 8; };
  const auto shifted = [raw](const int shift) -> uint64_t {
    return shift >= 0 ? static_cast<uint64_t>(raw) << shift : raw >> -shift;
  };
  if (fbShift_ == 99) {
    for (const int shift : {0, 2, -2, 1, -1, 3, 4}) {
      if (near(shifted(shift))) {
        fbShift_ = shift;
        LOG_INF(TAG, "feedback %08lx: shift %d", static_cast<unsigned long>(raw), shift);
        break;
      }
    }
  }
  if (fbShift_ == 99) return;
  const uint64_t value = shifted(fbShift_);
  if (near(value)) perPacketQ16_ = static_cast<uint32_t>(value * intervalUnits_);
}

void UsbDacHost::logStats() {
  const HeapFigures heap = heapFigures();
  // Least stack ever left, in bytes (ESP-IDF counts the mark in bytes), and the charger's 0x1F.
  const TaskHandle_t lib = g_libTask.load();
  const unsigned sessionStackFree = uxTaskGetStackHighWaterMark(nullptr);
  const unsigned libStackFree = lib ? uxTaskGetStackHighWaterMark(lib) : 0;
  LOG_INF(TAG,
          "stream: under %lu frames, min fill %lu, skip %lu bad %lu, feedback %08lx-%08lx, internal %u/%u, dma %u/%u, "
          "battery %d mA, stack free dac_cls %u dac_lib %u, 1f=%02x",
          static_cast<unsigned long>(underrunFrames_), static_cast<unsigned long>(minFillFrames_),
          static_cast<unsigned long>(packetsSkipped_), static_cast<unsigned long>(packetsBad_),
          static_cast<unsigned long>(fbMax_ == 0 ? 0 : fbMin_), static_cast<unsigned long>(fbMax_),
          static_cast<unsigned>(heap.internalFree), static_cast<unsigned>(heap.internalLargest),
          static_cast<unsigned>(heap.dmaFree), static_cast<unsigned>(heap.dmaLargest),
          static_cast<int>(batteryMa_.load()), sessionStackFree, libStackFree, faultReg_.load());
  minFillFrames_ = RING_FRAMES;
  fbMin_ = UINT32_MAX;
  fbMax_ = 0;
}

// What a session holds in internal RAM: the host, its task and the transfers.
void UsbDacHost::logSessionCost() {
  const HeapFigures now = heapFigures();
  LOG_INF(TAG, "session cost: internal %u -> %u (%d), dma %u -> %u (%d)", static_cast<unsigned>(costInternal_),
          static_cast<unsigned>(now.internalFree), static_cast<int>(costInternal_) - static_cast<int>(now.internalFree),
          static_cast<unsigned>(costDma_), static_cast<unsigned>(now.dmaFree),
          static_cast<int>(costDma_) - static_cast<int>(now.dmaFree));
}

// ---------------------------------------------------------------- producer

size_t UsbDacHost::write(const int16_t* mono16k, const size_t count) {
  writers_++;
  size_t taken = 0;
  uint32_t waited = 0;
  while (taken < count && streamOpen_.load()) {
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
      history_[0] = mono16k[taken + i];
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
  writers_--;
  return taken;
}

bool UsbDacHost::drain(const uint32_t timeoutMs) {
  const uint32_t start = millis();
  while (streamOpen_.load()) {
    if (ringHead_.load() == ringTail_.load()) return true;
    if (millis() - start >= timeoutMs) return false;
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return true;
}

#endif
