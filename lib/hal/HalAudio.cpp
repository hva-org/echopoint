#include "HalAudio.h"

#if CROSSPOINT_AUDIOBOOK

#include <Logging.h>

#include <cmath>
#include <cstring>

#if HAL_AUDIO_USB_DAC
#include "UsbDacHost.h"
#endif

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
#include "MetalioPlusAudio.h"

static_assert(!FREEINK_CAP_AUDIO, "The SDK now drives the 4 Plus audio module: replace MetalioPlusAudio.h with it");
#else
#include <MetalioAudio.h>

static_assert(FREEINK_DEVICE_METALIO_EINK4 && FREEINK_CAP_AUDIO,
              "CROSSPOINT_AUDIOBOOK drives a Metalio E-Ink 4 or 4 Plus Bluetooth audio module");
#endif

namespace btmod = metalio_bt;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
namespace metalio = echopoint::metalio_plus_audio;
#else
namespace metalio = freeink::metalio;
#endif

HalAudio halAudio;

namespace {
constexpr uint32_t WRITE_TIMEOUT_MS = 100;
constexpr size_t WRITE_FRAMES = HalAudio::WRITE_FRAMES;
constexpr uint32_t MODULE_UART_BAUD = 115200;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
// The Plus profile has no audio pins (the SDK does not drive this module).
constexpr int MODULE_UART_RX_PIN = metalio::MODULE_UART_RX_PIN;
constexpr int MODULE_UART_TX_PIN = metalio::MODULE_UART_TX_PIN;
constexpr int i2sBclk() { return metalio::I2S_BCLK_PIN; }
constexpr int i2sWs() { return metalio::I2S_WS_PIN; }
constexpr int i2sDout() { return metalio::I2S_DOUT_PIN; }
#else
// UART2 to the module, as in the SDK's acquireAudio().
constexpr int MODULE_UART_RX_PIN = 47;
constexpr int MODULE_UART_TX_PIN = 48;
int i2sBclk() { return BoardConfig::ACTIVE.audio.bclk; }
int i2sWs() { return BoardConfig::ACTIVE.audio.lrclk; }
int i2sDout() { return BoardConfig::ACTIVE.audio.dout; }
#endif

#if HAL_AUDIO_USB_DAC
// Fixed gain on the DAC path, on top of the volume curve: line-level DAC dongles are far louder than the
// module's speaker output. -14 dB as Q15 (32768 * 10^(-14/20)); the other firmware's setting, to be tuned on this
// device.
constexpr int32_t USB_GAIN_Q15 = 6538;
static_assert(static_cast<int>(UsbDacHost::Stage::Off) == static_cast<int>(HalAudio::UsbStage::Off) &&
                  static_cast<int>(UsbDacHost::Stage::Starting) == static_cast<int>(HalAudio::UsbStage::Starting) &&
                  static_cast<int>(UsbDacHost::Stage::Waiting) == static_cast<int>(HalAudio::UsbStage::Waiting) &&
                  static_cast<int>(UsbDacHost::Stage::Streaming) == static_cast<int>(HalAudio::UsbStage::Streaming) &&
                  static_cast<int>(UsbDacHost::Stage::Failed) == static_cast<int>(HalAudio::UsbStage::Failed),
              "HalAudio's USB stages mirror UsbDacHost's");
static_assert(static_cast<int>(UsbDacHost::Fail::None) == static_cast<int>(HalAudio::UsbFail::None) &&
                  static_cast<int>(UsbDacHost::Fail::Unsupported) == static_cast<int>(HalAudio::UsbFail::Unsupported) &&
                  static_cast<int>(UsbDacHost::Fail::PortPowered) == static_cast<int>(HalAudio::UsbFail::PortPowered) &&
                  static_cast<int>(UsbDacHost::Fail::RestartNeeded) ==
                      static_cast<int>(HalAudio::UsbFail::RestartNeeded) &&
                  static_cast<int>(UsbDacHost::Fail::NoMemory) == static_cast<int>(HalAudio::UsbFail::NoMemory),
              "HalAudio's USB failures mirror UsbDacHost's");
constexpr uint32_t USB_DRAIN_MS = 100;

// The volume curve's 32-bit slot value as a 16-bit sample, with the USB gain.
int16_t usbSample(const int16_t sample, const uint8_t volume) {
  const int32_t scaled = metalio::outputSample(sample, volume) / 65536;
  return static_cast<int16_t>(static_cast<int64_t>(scaled) * USB_GAIN_Q15 / 32768);
}
#endif

// The amplifier is switched by an I2C write, which can fail.
bool switchAmplifier(const bool on) {
  if (metalio::setAmplifier(on)) return true;
  LOG_ERR("AUD", "Amplifier %s failed", on ? "on" : "off");
  return false;
}
}  // namespace

// The I2S part of the SDK's metalio::acquireAudio() (freeink-sdk
// MetalioAudio.h): a slave channel clocked by the module. Keep in step with it,
// except that only the transmit half is made: nothing here reads the module,
// and the receive half's DMA buffers (about 11.5 KB of internal RAM) would sit unused.
bool HalAudio::openI2s() {
  auto& bus = metalio::audioBus();
  if (bus.tx) return true;
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_SLAVE);
  chan.auto_clear = true;
  if (i2s_new_channel(&chan, &bus.tx, nullptr) != ESP_OK) {
    bus.tx = nullptr;
    return false;
  }
  i2s_std_config_t cfg = {};
  cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(metalio::AUDIO_RATE);
  cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  cfg.gpio_cfg.bclk = static_cast<gpio_num_t>(i2sBclk());
  cfg.gpio_cfg.ws = static_cast<gpio_num_t>(i2sWs());
  cfg.gpio_cfg.dout = static_cast<gpio_num_t>(i2sDout());
  cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(bus.tx, &cfg) != ESP_OK) {
    deleteI2s();
    return false;
  }
  return true;
}

bool HalAudio::renewI2s() {
  deleteI2s();
  return openI2s();
}

void HalAudio::closeI2s() {
  if (channelHeld_) {
    metalio::stopAudio(this, false);
  } else {
    deleteI2s();
  }
}

// Deletes the I2S channel but keeps the UART and the bus ownership.
void HalAudio::deleteI2s() {
  auto& bus = metalio::audioBus();
  if (bus.microphone) return;  // shared with a microphone owner; not used in this build
  // A writer stuck past stopStream()'s wait still holds the TX handle; keep
  // the channels until it leaves write().
  if (writing_.load()) return;
  if (bus.txEnabled) i2s_channel_disable(bus.tx);
  if (bus.rxEnabled) i2s_channel_disable(bus.rx);
  bus.txEnabled = bus.rxEnabled = false;
  if (bus.tx) i2s_del_channel(bus.tx);
  if (bus.rx) i2s_del_channel(bus.rx);
  bus.tx = bus.rx = nullptr;
}

// Opens the UART and the I2S bus the way the SDK's acquireAudio() does, minus
// its fixed speaker commands, which would drop a headset link and reach the
// module just before our own mode commands. acquireAudio() then only takes
// ownership of the open bus.
bool HalAudio::openBus() {
  auto& bus = metalio::audioBus();
  if (bus.tx) return true;  // already open for another owner
  if (!metalio::ensureBooted() || !metalio::setAmplifier(false)) return false;
  bus.uart.begin(MODULE_UART_BAUD, SERIAL_8N1, MODULE_UART_RX_PIN, MODULE_UART_TX_PIN);
  if (!openI2s()) {
    metalio::destroyAudioBus();
    return false;
  }
  return true;
}

bool HalAudio::begin() {
  // Its own flag, not bus.tx: the channel is deleted between streams unless a session holds it.
  if (open_) return true;
  // With the bus open, acquireAudio() only takes ownership; it would
  // otherwise send the speaker commands and block for 700 ms.
  if (!openBus() || !metalio::acquireAudio(this, false)) {
    LOG_ERR("AUD", "Audio bus unavailable");
    if (!metalio::audioBus().speaker && !metalio::audioBus().microphone) metalio::destroyAudioBus();
    return false;
  }
  // No channel until a stream, a clock check or a read-aloud session needs one.
  deleteI2s();
  open_ = true;
  link_ = Link::None;
  clearQueue();
  deviceCount_ = 0;
  forgetClock();
  revision_++;
  return true;
}

bool HalAudio::modeKnown() const {
  const ModuleMode wanted = output_ == Output::Headphones ? ModuleMode::Headset : ModuleMode::Speaker;
  return moduleMode_ == wanted && queuedMode_ == wanted;
}

#if HAL_AUDIO_USB_DAC
bool HalAudio::channelUp() const { return metalio::audioBus().tx != nullptr; }
HalAudio::UsbStage HalAudio::usbStage() const { return static_cast<UsbStage>(usbDac.stage()); }
HalAudio::UsbFail HalAudio::usbFail() const { return static_cast<UsbFail>(usbDac.cause()); }
uint32_t HalAudio::usbDetaches() const { return usbDac.detaches(); }
const char* HalAudio::usbDeviceName() const { return usbDac.deviceName(); }
bool HalAudio::stopUsbNow() { return usbDac.stopNow(); }
bool HalAudio::usbReleased() const { return usbDac.released(); }
void HalAudio::stopUsbAsync() { usbDac.stopAsync(); }

void HalAudio::leaveUsb() {
  // A stream still open on USB-C ends with the session.
  if (streaming_.exchange(false)) LOG_ERR("AUD", "Left USB-C with a stream open");
  // The session's transfers hold the DMA RAM the I2S channel needs.
  if (!usbDac.stopNow()) LOG_ERR("AUD", "The USB-C session did not stop in time");
  if (channelHeld_ && !renewI2s()) LOG_ERR("AUD", "The I2S channel could not be re-created after USB-C");
}
#endif

bool HalAudio::awaitsLateConnect() const {
  return lateConnectWatch_ && static_cast<int32_t>(millis() - lateConnectUntilMs_) < 0;
}

bool HalAudio::modeSettled() const { return modeKnown() && static_cast<int32_t>(millis() - settledAtMs_) >= 0; }

bool HalAudio::headsetReady() const {
  return headsetConnected_ && musicSentMs_ != 0 && stepCount_ == 0 &&
         static_cast<int32_t>(millis() - musicSentMs_) >= static_cast<int32_t>(MUSIC_SETTLE_MS);
}

void HalAudio::sendNow(const char* text) {
  auto& uart = metalio::audioBus().uart;
  uart.print(text);
  uart.flush();  // delays count from when the command has left
  commandsSent_++;
  LOG_DBG("AUD", "-> %.*s", static_cast<int>(strcspn(text, "\r\n")), text);
  addLog('>', text);
}

void HalAudio::addLog(const char direction, const char* text) {
  // Debug builds: notes ('!', '~') also reach the serial and SD logs; commands and replies are logged in
  // sendNow() and receiveLine().
  if (direction != '>' && direction != '<') LOG_DBG("AUD", "%c %s", direction, text);
  LogEntry& entry = log_[logHead_];
  entry.ms = millis();
  entry.direction = direction;
  size_t n = 0;
  for (; text[n] != '\0' && text[n] != '\r' && text[n] != '\n' && n < sizeof(entry.text) - 1; n++) {
    // Printable ASCII only: a wrong baud rate shows up as '?' rather than as
    // bytes the font cannot draw.
    const auto c = static_cast<unsigned char>(text[n]);
    entry.text[n] = c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
  }
  entry.text[n] = '\0';
  logHead_ = (logHead_ + 1) % LOG_SIZE;
  if (logCount_ < LOG_SIZE) logCount_++;
  logRevision_++;
}

void HalAudio::receiveLine(const char* line) {
  LOG_DBG("AUD", "<- %s", line);
  rxLines_++;
  addLog('<', line);
  handle(btmod::parseLine(line));
}

bool HalAudio::queue(const char* text, const uint16_t delayAfterMs, const Action action) {
  if (!hasRoom(1)) {
    LOG_ERR("AUD", "Module command queue full");
    return false;
  }
  Step& step = steps_[(stepHead_ + stepCount_) % MAX_STEPS];
  strncpy(step.text, text, sizeof(step.text) - 1);
  step.text[sizeof(step.text) - 1] = '\0';
  step.delayAfterMs = delayAfterMs;
  step.action = action;
  stepCount_++;
  return true;
}

void HalAudio::clearQueue() {
  if (stepCount_ > 0) {
    // A mode command at the head means its role command already went out: the
    // module is now between modes, so the next request sends both again.
    const Action head = steps_[stepHead_].action;
    if (head == Action::SpeakerMode || head == Action::HeadsetMode || head == Action::HeadsetModeForScan) {
      moduleMode_ = ModuleMode::Unknown;
      loseHeadset();
    }
  }
  stepCount_ = 0;
  queuedMode_ = moduleMode_;
  scanWaitsForMode_ = false;
  connectPending_ = false;
}

void HalAudio::holdForModeGap() {
  if (stepCount_ > 0 || lastModeSentMs_ == 0) return;  // queued steps already keep their order
  const uint32_t earliest = lastModeSentMs_ + btmod::MODE_GAP_MS;
  if (static_cast<int32_t>(earliest - nextStepMs_) > 0) nextStepMs_ = earliest;
}

void HalAudio::queueSpeakerMode() {
  holdForModeGap();
  queue(btmod::CMD_SPEAKER_ROLE, btmod::ROLE_TO_MODE_DELAY_MS, Action::Role);
  queue(btmod::CMD_SPEAKER_MODE, 0, Action::SpeakerMode);
  queuedMode_ = ModuleMode::Speaker;
}

void HalAudio::queueHeadsetMode(const bool forScan) {
  holdForModeGap();
  queue(btmod::CMD_HEADSET_ROLE, btmod::ROLE_TO_MODE_DELAY_MS, Action::Role);
  queue(btmod::CMD_HEADSET_MODE, forScan ? btmod::SCAN_MODE_WAIT_MS : btmod::HEADSET_MODE_SETTLE_MS,
        forScan ? Action::HeadsetModeForScan : Action::HeadsetMode);
  queuedMode_ = ModuleMode::Headset;
}

HalAudio::Cmd HalAudio::selectOutput(const Output output) {
  if (!open_) return Cmd::Refused;
#if HAL_AUDIO_USB_DAC
  if (output == Output::UsbDac && output_ == Output::UsbDac) {
    usbDac.startAsync();  // does nothing while a session runs
    return Cmd::Queued;
  }
  // A USB stream belongs to its holder, which the output change paused first.
  if (output == Output::UsbDac && streaming_.load()) return Cmd::Refused;
  if (output_ == Output::UsbDac) leaveUsb();
#endif
  if (output == output_) {
    // Clearing the queue here could drop a queued AT+PP=1 or a mode switch.
    if (output == Output::Speaker && queuedMode_ == ModuleMode::Speaker) return Cmd::NotNeeded;
    // Linked, connecting (ours or the module's own retry), or scanning.
    if (output == Output::Headphones && (headsetConnected_ || isBusy() || link_ == Link::Connecting)) {
      return Cmd::NotNeeded;
    }
  }
  // A connect that has gone out may answer after the switch to the speaker; one still queued is dropped below.
  bool connectQueued = false;
  for (size_t i = 0; i < stepCount_; i++) {
    if (steps_[(stepHead_ + i) % MAX_STEPS].action == Action::Connect) connectQueued = true;
  }
  const bool connectRunning = (connectPending_ || link_ == Link::Connecting) && !connectQueued;
  clearQueue();
  // Headset mode is queued by the connect or scan that follows.
  // USB-C parks the module in speaker mode too; its amplifier stays off.
  const bool speakerMode = output != Output::Headphones && moduleMode_ != ModuleMode::Speaker;
  if (speakerMode && !hasRoom(2)) return Cmd::Refused;
  output_ = output;
  forgetClock();
  lateConnectWatch_ = output != Output::Headphones && connectRunning;
  lateConnectUntilMs_ = millis() + btmod::CONNECT_TIMEOUT_MS;
  if (output != Output::Headphones) {
    setLink(Link::None);
    if (speakerMode) {
      queueSpeakerMode();
    } else if (output == Output::Speaker && streaming_.load()) {
      switchAmplifier(true);
    }
  } else {
    if (streaming_.load()) switchAmplifier(false);
    setLink(moduleMode_ == ModuleMode::Headset && headsetConnected_ ? Link::Connected : Link::None);
  }
#if HAL_AUDIO_USB_DAC
  if (output == Output::UsbDac) {
    deleteI2s();  // keeps the module UART; the USB transfers take this memory
    usbDac.startAsync();
    revision_++;
    return Cmd::Queued;
  }
#endif
  revision_++;
  return speakerMode ? Cmd::Queued : Cmd::NotNeeded;
}

HalAudio::Cmd HalAudio::renewSpeakerMode() {
  if (!open_ || output_ == Output::Headphones) return Cmd::Refused;
  // A switch to the speaker still queued sends these commands anyway.
  if (queuedMode_ == ModuleMode::Speaker && moduleMode_ != ModuleMode::Speaker) return Cmd::NotNeeded;
  clearQueue();
  if (!hasRoom(2)) return Cmd::Refused;
  moduleMode_ = ModuleMode::Unknown;
  queuedMode_ = ModuleMode::Unknown;
  forgetClock();
  queueSpeakerMode();
  revision_++;
  return Cmd::Queued;
}

HalAudio::Cmd HalAudio::startScan() {
  scanTimedOut_ = false;
  // One scan or connect at a time, as in the reference firmware.
  if (!open_ || output_ != Output::Headphones || isBusy()) return Cmd::Refused;
  clearQueue();
  if (!hasRoom(3)) return Cmd::Refused;
  deviceCount_ = 0;
  // Every scan re-enters headset mode first, as the reference firmware does.
  queueHeadsetMode(true);
  queue(btmod::CMD_SCAN, 0, Action::Scan);
  setLink(Link::Scanning);
  revision_++;
  return Cmd::Queued;
}

HalAudio::Cmd HalAudio::connect(const char* address) {
  char command[32];
  if (!open_ || output_ != Output::Headphones || isBusy() ||
      btmod::formatConnect(address, command, sizeof(command)) == 0)
    return Cmd::Refused;
  if ((headsetConnected_ || link_ == Link::Connecting) && strcmp(connected_.address, address) == 0) {
    return Cmd::NotNeeded;
  }
  const bool headsetMode = queuedMode_ != ModuleMode::Headset;
  if (!hasRoom(headsetMode ? 3 : 1)) return Cmd::Refused;
  if (headsetMode) queueHeadsetMode(false);
  loseHeadset();
  musicSentMs_ = 0;
  forgetClock();
  connected_ = Device{};
  for (size_t i = 0; i < deviceCount_; i++) {
    if (strcmp(devices_[i].address, address) == 0) connected_ = devices_[i];
  }
  strncpy(connected_.address, address, sizeof(connected_.address) - 1);
  queue(command, 0, Action::Connect);
  connectPending_ = true;
  setLink(Link::Connecting);
  revision_++;
  return Cmd::Queued;
}

HalAudio::Cmd HalAudio::relink(const char* address) {
  // connect() would refuse these too, but only after the link was dropped below.
  if (!open_ || output_ != Output::Headphones || link_ == Link::Scanning || !btmod::isValidAddress(address)) {
    return Cmd::Refused;
  }
  // The caller may pass connected_.address, which connect() clears before copying.
  char copy[sizeof(connected_.address)];
  strncpy(copy, address, sizeof(copy) - 1);
  copy[sizeof(copy) - 1] = '\0';
  clearQueue();
  moduleMode_ = ModuleMode::Unknown;
  queuedMode_ = ModuleMode::Unknown;
  dropHeadsetLink();
  return connect(copy);
}

void HalAudio::dropHeadsetLink() {
  loseHeadset();
  musicSentMs_ = 0;
  forgetClock();
  if (link_ == Link::Connected) setLink(Link::None);
  revision_++;
}

void HalAudio::loseHeadset() {
  if (headsetConnected_) linkDrops_++;
  headsetConnected_ = false;
}

void HalAudio::setLink(const Link link) {
  link_ = link;
  linkSinceMs_ = millis();
  if (link != Link::Failed) linkEnd_ = LinkEnd::None;
}

void HalAudio::sendStep() {
  const Step step = steps_[stepHead_];
  stepHead_ = (stepHead_ + 1) % MAX_STEPS;
  stepCount_--;
  sendNow(step.text);
  const uint32_t now = millis();
  nextStepMs_ = now + step.delayAfterMs;
  switch (step.action) {
    case Action::SpeakerMode:
      lastModeSentMs_ = now;
      moduleMode_ = ModuleMode::Speaker;
      loseHeadset();
      settledAtMs_ = now + btmod::SPEAKER_MODE_SETTLE_MS;
      settleShown_ = false;
      forgetClock();
      if (output_ == Output::Speaker && streaming_.load()) switchAmplifier(true);
      break;
    case Action::HeadsetMode:
    case Action::HeadsetModeForScan:
      // A mode switch drops any headset link.
      lastModeSentMs_ = now;
      moduleMode_ = ModuleMode::Headset;
      loseHeadset();
      musicSentMs_ = 0;
      settledAtMs_ = nextStepMs_;
      forgetClock();
      scanWaitsForMode_ = step.action == Action::HeadsetModeForScan;
      break;
    case Action::Scan:
    case Action::Connect:
      setLink(step.action == Action::Scan ? Link::Scanning : Link::Connecting);  // deadline from now
      break;
    case Action::Role:
      lastModeSentMs_ = now;  // a cancelled switch still counts for the gap
      break;
    case Action::MusicStart:
      musicSentMs_ = now == 0 ? 1 : now;
      break;
    case Action::None:
    case Action::MusicProfile:
      break;
  }
  revision_++;
}

void HalAudio::handle(const btmod::Event& event) {
  switch (event.type) {
    case btmod::EventType::ModeSet:
      // Only the scan waits for this, and only up to SCAN_MODE_WAIT_MS.
      if (event.mode == 2 && scanWaitsForMode_) {
        scanWaitsForMode_ = false;
        nextStepMs_ = millis();
        settledAtMs_ = nextStepMs_;
      }
      break;
    case btmod::EventType::ScanStarted:
      break;
    case btmod::EventType::DeviceFound: {
      bool known = false;
      for (size_t i = 0; i < deviceCount_; i++) {
        if (strcmp(devices_[i].address, event.address) == 0) known = true;
      }
      if (!known && deviceCount_ < MAX_DEVICES) {
        Device& d = devices_[deviceCount_++];
        memcpy(d.address, event.address, sizeof(d.address));
        memcpy(d.name, event.name, sizeof(d.name));
      }
      break;
    }
    case btmod::EventType::ScanDone:
      if (link_ == Link::Scanning) setLink(headsetConnected_ ? Link::Connected : Link::None);
      break;
    case btmod::EventType::Connecting:
    case btmod::EventType::Reconnect:
      // Also seen when the module retries a link it lost: nothing is heard
      // until it succeeds. Repeats do not restart the deadline. With the
      // speaker chosen no connect runs, so none can time out.
      loseHeadset();
      musicSentMs_ = 0;
      forgetClock();
      if (output_ == Output::Headphones && link_ != Link::Scanning && link_ != Link::Connecting) {
        setLink(Link::Connecting);
      }
      break;
    case btmod::EventType::Connected:
      connectPending_ = false;
      if (headsetConnected_) break;  // AT+PP=1 toggles: one per link, or it pauses
      if (output_ != Output::Headphones) {
        // A connect sent before the user chose the speaker. A speaker switch
        // still queued drops this link; one already sent may not have, so the
        // module could be sending audio to the headset: switch again, once.
        // Other links in speaker mode do not repeat the switch.
        const bool expected = lateConnectWatch_ && static_cast<int32_t>(millis() - lateConnectUntilMs_) < 0;
        lateConnectWatch_ = false;
        if (expected && moduleMode_ == ModuleMode::Speaker) {
          addLog('!', "late connect: speaker again");
          renewSpeakerMode();
        } else {
          addLog('!', "late connect ignored");
        }
        break;
      }
      // A late reply to an earlier connect does not end a running scan.
      if (link_ != Link::Scanning) setLink(Link::Connected);
      headsetConnected_ = true;
      musicSentMs_ = 0;
      forgetClock();
      if (hasRoom(2)) {
        queue(btmod::CMD_MUSIC_PROFILE, btmod::MUSIC_STEP_DELAY_MS, Action::MusicProfile);
        queue(btmod::CMD_MUSIC_START, 0, Action::MusicStart);
      } else {
        addLog('!', "music start dropped: queue full");
        LOG_ERR("AUD", "Music start dropped: command queue full");
      }
      break;
    case btmod::EventType::Disconnected:
      loseHeadset();
      musicSentMs_ = 0;
      forgetClock();
      if (link_ == Link::Connected) setLink(Link::None);
      break;
    case btmod::EventType::ConnectTimeout:
      lateConnectWatch_ = false;  // that connect will not answer now
      if (link_ != Link::Scanning) {
        setLink(Link::Failed);
        linkEnd_ = LinkEnd::Timeout;
      }
      loseHeadset();
      connectPending_ = false;
      forgetClock();
      break;
    case btmod::EventType::None:
      return;
  }
  revision_++;
}

void HalAudio::poll() {
  if (!open_) return;
  auto& uart = metalio::audioBus().uart;
  const uint32_t now = millis();
  const uint32_t bytesBefore = rxBytes_;
  while (uart.available() > 0) {
    rxBytes_++;
    lastRxMs_ = now;
    if (reader_.feed(static_cast<char>(uart.read()))) receiveLine(reader_.line());
  }
  if (reader_.hasPartial() && now - lastRxMs_ > PARTIAL_LINE_MS && reader_.flush()) receiveLine(reader_.line());
  if (rxBytes_ != bytesBefore) logRevision_++;  // the Module Log counts bytes, even of dropped lines

  if (stepCount_ > 0 && static_cast<int32_t>(now - nextStepMs_) >= 0) sendStep();
  if (!settleShown_ && static_cast<int32_t>(now - settledAtMs_) >= 0) {
    settleShown_ = true;
    revision_++;  // screens showing "Switching" redraw
  }

  // Signed: setLink() during this poll may have read a later millis() than `now`.
  const int32_t linkAgeMs = static_cast<int32_t>(now - linkSinceMs_);
  if (link_ == Link::Scanning && linkAgeMs > static_cast<int32_t>(btmod::SCAN_TIMEOUT_MS)) {
    LOG_ERR("AUD", "Scan got no INQ COMPLETE");
    scanTimedOut_ = true;
    addLog('!', "search: no end in time");
    setLink(headsetConnected_ ? Link::Connected : Link::None);
    revision_++;
  } else if (link_ == Link::Connecting && linkAgeMs > static_cast<int32_t>(btmod::CONNECT_TIMEOUT_MS)) {
    LOG_ERR("AUD", "Connect got no reply");
    setLink(Link::Failed);
    linkEnd_ = LinkEnd::NoReply;
    loseHeadset();
    connectPending_ = false;
    revision_++;
  }
}

HalAudio::Probe HalAudio::probeClock() {
  if (!open_ || streaming_.load()) return Probe::NoClock;
  // A writer still inside write() holds the channel, which renewI2s() would then reuse.
  if (writing_.load()) return Probe::WriterBusy;
  if (!renewI2s() || !metalio::startAudio(this, false)) {
    closeI2s();
    return Probe::NoChannel;
  }
  static const int32_t silence[WRITE_FRAMES * 2] = {};
  auto tx = metalio::audioBus().tx;
  size_t frames = 0;
  while (frames < PROBE_FRAMES) {
    size_t written = 0;
    i2s_channel_write(tx, silence, sizeof(silence), &written, WRITE_TIMEOUT_MS);
    frames += written / (2 * sizeof(int32_t));
    if (written < sizeof(silence)) break;
  }
  closeI2s();
  clockConfirmed_ = frames >= PROBE_FRAMES;
  lastClock_ = clockConfirmed_ ? Clock::Running : Clock::Missing;
  revision_++;
  return clockConfirmed_ ? Probe::Ok : Probe::NoClock;
}

HalAudio::StreamStart HalAudio::startStream() {
  if (!open_) {
    LOG_ERR("AUD", "Stream start without the audio bus");
    return StreamStart::NoDmaMemory;
  }
  if (streaming_.load()) return StreamStart::Ok;
  // A writer still inside write() holds the channel, which renewI2s() would then reuse.
  if (writing_.load()) return StreamStart::WriterBusy;
#if HAL_AUDIO_USB_DAC
  if (output_ == Output::UsbDac) {
    const auto stage = usbDac.stage();
    if (stage != UsbDacHost::Stage::Streaming) {
      LOG_ERR("AUD", "USB-C stream start: session stage %u", static_cast<unsigned>(stage));
      return StreamStart::UsbNotReady;
    }
    stallMs_.store(0);
    streaming_.store(true);
    revision_++;
    return StreamStart::Ok;
  }
#endif
  // A fresh channel for every stream, created while the module clocks in its
  // current mode.
  if (!renewI2s() || !metalio::startAudio(this, false)) {
    LOG_ERR("AUD", "I2S start failed");
    closeI2s();
    return StreamStart::NoDmaMemory;
  }
  // Prime silence before the amplifier comes up: enabling it on an idle line pops.
  static const int32_t silence[WRITE_FRAMES * 2] = {};
  size_t written = 0;
  i2s_channel_write(metalio::audioBus().tx, silence, sizeof(silence), &written, WRITE_TIMEOUT_MS);
  addLog('~', written == sizeof(silence) ? "stream start: primed" : "stream start: no clock");
  // Before speaker mode is set, sendStep() turns it on.
  const bool speakerReady = output_ == Output::Speaker && moduleMode_ == ModuleMode::Speaker;
  if (speakerReady && !switchAmplifier(true)) {
    metalio::stopAudio(this, false);
    closeI2s();
    return StreamStart::AmpFailed;
  }
  stallMs_.store(0);
  streaming_.store(true);
  revision_++;
  return StreamStart::Ok;
}

bool HalAudio::holdChannel() {
  if (!open_) return false;
#if HAL_AUDIO_USB_DAC
  // USB-C has no channel; leaving USB-C creates it for a holder that still has it.
  if (output_ == Output::UsbDac) {
    channelHeld_ = true;
    return true;
  }
#endif
  if (!openI2s()) {
    LOG_ERR("AUD", "The I2S channel could not be created");
    return false;
  }
  channelHeld_ = true;
  return true;
}

void HalAudio::releaseChannel() {
  if (!channelHeld_) return;
  channelHeld_ = false;
  if (!streaming_.load()) deleteI2s();
}

void HalAudio::stopStream() {
  if (!streaming_.exchange(false)) return;
#if HAL_AUDIO_USB_DAC
  if (output_ == Output::UsbDac) {
    // The session stays up and sends silence; the idle rule ends it.
    const uint32_t waitStart = millis();
    while (writing_.load() && millis() - waitStart < 3 * WRITE_TIMEOUT_MS) delay(1);
    usbDac.drain(USB_DRAIN_MS);
    stallMs_.store(0);  // after the writer's last count
    revision_++;
    return;
  }
#endif
  switchAmplifier(false);
  // A write ends within one 100 ms block once streaming_ is false.
  const uint32_t start = millis();
  while (writing_.load() && millis() - start < 3 * WRITE_TIMEOUT_MS) delay(1);
  stallMs_.store(0);  // after the writer's last count
  metalio::stopAudio(this, false);
  if (writing_.load()) {
    LOG_ERR("AUD", "Writer still busy; I2S channels kept");  // deleted at the next stream start
  } else {
    closeI2s();
  }
  forgetClock();  // the module may stop clocking while idle; the next stream checks again
  revision_++;
}

size_t HalAudio::write(const int16_t* samples, const size_t count, const uint8_t volume) {
  // Set before checking streaming_: stopStream() clears that, then waits for
  // this to clear before it deletes the channel.
  writing_.store(true);
  if (!streaming_.load()) {
    writing_.store(false);
    return 0;
  }
#if HAL_AUDIO_USB_DAC
  if (output_ == Output::UsbDac) {
    const size_t taken = writeUsb(samples, count, volume);
    noteWrite(taken, count);
    writing_.store(false);
    return taken;
  }
#endif
  auto tx = metalio::audioBus().tx;
  int32_t* slots = slots_;
  size_t done = 0;
  while (done < count && streaming_.load()) {
    const size_t frames = count - done < WRITE_FRAMES ? count - done : WRITE_FRAMES;
    for (size_t i = 0; i < frames; i++) {
      const int32_t v = metalio::outputSample(samples[done + i], volume);
      slots[i * 2] = v;
      slots[i * 2 + 1] = v;
    }
    size_t written = 0;
    // ESP-IDF takes milliseconds here. A missing module clock times out
    // instead of hanging the audio task.
    const esp_err_t err = i2s_channel_write(tx, slots, frames * 2 * sizeof(int32_t), &written, WRITE_TIMEOUT_MS);
    done += written / (2 * sizeof(int32_t));
    if (err != ESP_OK || written < frames * 2 * sizeof(int32_t)) break;
  }
  noteWrite(done, count);
  writing_.store(false);
  return done;
}

void HalAudio::noteWrite(const size_t done, const size_t count) {
  // A short write after stopStream() is not a stall.
  if (done == count) {
    stallMs_.store(0);
  } else if (streaming_.load()) {
    stallMs_.fetch_add(WRITE_TIMEOUT_MS);
  }
}

#if HAL_AUDIO_USB_DAC
size_t HalAudio::writeUsb(const int16_t* samples, const size_t count, const uint8_t volume) {
  int16_t block[WRITE_FRAMES];
  size_t done = 0;
  while (done < count && streaming_.load()) {
    const size_t frames = count - done < WRITE_FRAMES ? count - done : WRITE_FRAMES;
    for (size_t i = 0; i < frames; i++) block[i] = usbSample(samples[done + i], volume);
    // Waits up to 100 ms for ring space, as the I2S write does for the DMA.
    const uint32_t start = millis();
    const size_t taken = usbDac.write(block, frames);
    done += taken;
    if (taken == 0) {
      // A closed stream returns at once: wait as a timed-out I2S write does, so the writer does not spin.
      const uint32_t waited = millis() - start;
      if (waited < WRITE_TIMEOUT_MS) delay(WRITE_TIMEOUT_MS - waited);
    }
    if (taken < frames) break;
  }
  return done;
}
#endif

HalAudio::Tone HalAudio::playTestTone(const uint32_t durationMs, const uint8_t volume) {
  if (!open_ || streaming_.load()) return Tone::WriterBusy;
  switch (startStream()) {
    case StreamStart::Ok:
      break;
    case StreamStart::NoDmaMemory:
      addLog('!', "test tone: no channel");
      return Tone::NoDmaMemory;
    case StreamStart::AmpFailed:
      addLog('!', "test tone: amplifier failed");
      return Tone::AmpFailed;
    case StreamStart::WriterBusy:
      addLog('!', "test tone: writer busy");
      return Tone::WriterBusy;
    case StreamStart::UsbNotReady:
#if HAL_AUDIO_USB_DAC
      addLog('!', "test tone: USB-C not ready");
      return Tone::UsbNotReady;
#else
      return Tone::WriterBusy;  // never started without USB-C
#endif
  }
  constexpr float TONE_HZ = 1000.0f;
  int16_t block[WRITE_FRAMES];
  const uint32_t total = SAMPLE_RATE * durationMs / 1000;
  uint32_t n = 0;
  bool ok = true;
  while (ok && n < total) {
    for (size_t i = 0; i < WRITE_FRAMES; i++, n++) {
      block[i] = static_cast<int16_t>(12000.0f * sinf(2.0f * 3.14159265f * TONE_HZ * n / SAMPLE_RATE));
    }
    ok = write(block, WRITE_FRAMES, volume) == WRITE_FRAMES;
  }
  stopStream();
#if HAL_AUDIO_USB_DAC
  if (!ok && output_ == Output::UsbDac) {
    addLog('!', "test tone: USB-C stopped");
    return Tone::UsbNotReady;
  }
#endif
  addLog('~', ok ? "test tone played" : "test tone: no clock");
  return ok ? Tone::Played : Tone::NoClock;
}

#endif  // CROSSPOINT_AUDIOBOOK
