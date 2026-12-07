#pragma once

// USB-C DAC test for the Metalio E-Ink 4 Plus (ECHOPOINT_USB_DAC_PROBE): 5 V
// on the USB-C port, USB host mode, and playback to a USB audio class 2 (UAC2)
// DAC such as the Moondrop FreeDSP Mini. Built to answer whether this works on
// the Plus, so every step goes to a log that the test screen saves to the SD
// card (with a DAC in the port there is no USB serial).
//
// Two tasks own the USB host: one runs the USB Host Library's events, one is
// the class driver (device setup, the playback stream and its feedback). The
// main loop calls start(), stop() and playTestTone(); write() belongs to one
// producer task. The stream runs at 48 kHz stereo; write() takes the
// firmware's 16 kHz mono and upsamples it.

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC_PROBE

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "MetalioPlusUsbPower.h"

struct usb_transfer_s;
struct usb_host_client_handle_s;
struct usb_device_handle_s;

class UsbDacHost {
 public:
  enum class Stage : uint8_t { Off, WaitingForDevice, Configuring, Streaming, Unsupported, Failed };
  static constexpr size_t LOG_LINES = 160;
  static constexpr size_t LOG_TEXT = 104;

  // Turns the boost on, routes the port to the OTG controller, installs the
  // USB host and starts the tasks. Refuses while a cable powers the port.
  // False with the reason logged.
  bool start();
  // Stops the stream and the host, routes the port back and ends the boost.
  // The port and the boost are restored even when a step times out.
  void stop();
  bool active() const { return active_; }
  Stage stage() const { return stage_.load(); }
  // A teardown step timed out: restart before the next start().
  bool needsRestart() const { return needsRestart_; }

  // About 4 s of tones at -30 dBFS, through write() like any producer.
  bool playTestTone();
  bool tonePlaying() const { return toneTask_.load() != nullptr; }

  // 16 kHz mono samples, scaled by `volume` (0-100), upsampled into the
  // stream. Blocks while the buffer is full; returns the samples taken, fewer
  // when the stream stops.
  size_t write(const int16_t* samples, size_t count, uint8_t volume);

  // Log lines are numbered from 0 since boot; the newest is logCount() - 1.
  uint32_t logCount() const { return logCount_.load(); }
  // False when line `index` is not kept any more.
  bool logLine(uint32_t index, char* out, size_t capacity) const;
  void note(const char* format, ...) __attribute__((format(printf, 2, 3)));
  // Charger status, battery voltage and current and, while the host is
  // installed, the USB port's connect, line and session state.
  void logStatus(const char* when);

 private:
  struct Alt {
    uint8_t iface = 0, alt = 0, terminal = 0, formatType = 0, channels = 0, subslot = 0, bits = 0;
    uint32_t formats = 0;
    uint8_t outEp = 0, outInterval = 0, syncType = 0, fbEp = 0, fbInterval = 0;
    uint16_t outMps = 0, fbMps = 0;
  };
  struct Entity {
    uint8_t id = 0, subtype = 0, clock = 0, inputs = 0;
    uint8_t input[4] = {};
    uint16_t terminalType = 0;
  };
  static constexpr size_t MAX_ALTS = 8;
  static constexpr size_t MAX_ENTITIES = 24;
  static constexpr size_t URB_COUNT = 8;
  static constexpr size_t FB_URB_COUNT = 2;

  static void libTaskEntry(void* arg);
  static void clientTaskEntry(void* arg);
  static void toneTaskEntry(void* arg);
  static void controlDone(usb_transfer_s* transfer);
  static void outDone(usb_transfer_s* transfer);
  static void feedbackDone(usb_transfer_s* transfer);

  void libLoop();
  void clientLoop();
  void openDevice(uint8_t address);
  bool parseUac2(const uint8_t* config, size_t length);
  bool configureStream();
  bool startStream();
  void closeDevice(bool gone);
  void logStats();
  void logHeap(const char* when);
  bool control(uint8_t requestType, uint8_t request, uint16_t value, uint16_t index, uint8_t* data,
               uint16_t length, uint16_t* received);
  void fillOut(usb_transfer_s* transfer);
  void applyFeedback(uint32_t raw);
  void ensureLog();
  void powerDown();
  void dumpCharger(const char* when);
  void logPortChange();
  const Entity* entity(uint8_t id) const;

  std::atomic<Stage> stage_{Stage::Off};
  bool active_ = false;
  bool needsRestart_ = false;
  bool hostInstalled_ = false;
  bool routed_ = false;
  bool boosted_ = false;
  echopoint::metalio_plus_usb::ChargerState charger_;

  TaskHandle_t libTask_ = nullptr;
  TaskHandle_t clientTask_ = nullptr;
  std::atomic<TaskHandle_t> toneTask_{nullptr};
  std::atomic<bool> stopTone_{false};
  std::atomic<bool> stopLib_{false};
  std::atomic<bool> stopClient_{false};
  std::atomic<bool> libExited_{false};
  std::atomic<bool> clientExited_{false};

  // Class driver state; the client task only, apart from the atomics.
  usb_host_client_handle_s* client_ = nullptr;
  usb_device_handle_s* device_ = nullptr;
  std::atomic<uint8_t> newDevice_{0};
  std::atomic<bool> deviceGone_{false};
  usb_transfer_s* ctrl_ = nullptr;
  volatile bool ctrlDone_ = false;
  uint8_t ep0Mps_ = 64;
  bool highSpeed_ = false;
  bool claimed_ = false;
  bool streaming_ = false;
  usb_transfer_s* out_[URB_COUNT] = {};
  usb_transfer_s* fb_[FB_URB_COUNT] = {};
  std::atomic<int> inFlight_{0};
  Alt alts_[MAX_ALTS];
  size_t altCount_ = 0;
  Entity entities_[MAX_ENTITIES];
  size_t entityCount_ = 0;
  uint8_t acIface_ = 0;
  uint8_t acProtocol_ = 0;
  bool haveAc_ = false;
  Alt alt_;
  uint8_t clockId_ = 0;
  uint32_t frameBytes_ = 4;
  uint32_t maxFrames_ = 0;
  uint32_t packetsPerUrb_ = 0;
  uint32_t intervalUnits_ = 1;  // (micro)frames per packet
  uint32_t nominalQ16_ = 0;     // frames per packet, 16.16
  std::atomic<uint32_t> perPacketQ16_{0};
  uint32_t accumQ16_ = 0;
  int fbShift_ = 99;  // feedback format shift, 99 until found
  uint32_t fbLogged_ = 0;

  // Counters for the periodic stats line.
  std::atomic<uint32_t> urbsDone_{0}, packetsOk_{0}, packetsSkipped_{0}, packetsBad_{0}, underrunFrames_{0};
  std::atomic<uint32_t> fbCount_{0}, fbRaw_{0};
  std::atomic<uint32_t> lastWriteMs_{0};
  uint32_t portState_ = 0xFFFFFFFF;
  uint32_t portChanges_ = 0;

  // 48 kHz stereo frames (L | R << 16): write() fills, outDone() empties.
  uint32_t* ring_ = nullptr;
  std::atomic<uint32_t> ringHead_{0};
  std::atomic<uint32_t> ringTail_{0};
  float history_[12] = {};

  char (*log_)[LOG_TEXT] = nullptr;
  std::atomic<uint32_t> logCount_{0};
  SemaphoreHandle_t logMutex_ = nullptr;
  StaticSemaphore_t logMutexStorage_;
};

extern UsbDacHost usbDac;

#endif
