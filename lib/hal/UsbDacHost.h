#pragma once

// USB-C DAC output for the Metalio E-Ink 4 Plus (ECHOPOINT_USB_DAC): 5 V
// on the USB-C port, USB host mode, and playback to a USB audio class 2 (UAC2)
// DAC such as the Moondrop FreeDSP Mini at high speed, 16-bit stereo, 48 kHz.
//
// A session runs on two tasks, both with PSRAM stacks. The session task checks
// the port, turns the boost on, installs the host, sets the DAC up, follows the
// stream's transfers and ends everything, so the main loop only starts and
// stops it and reads atomics. The host task runs the USB Host Library's events
// and the 1 s power watch. write() belongs to one producer task: it takes the
// firmware's 16 kHz mono and upsamples it into a ring that the transfers empty.
// An empty ring sends silence.
//
// With a DAC in the port there is no USB serial: diagnostics go to the SD log.

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC

#include <freertos/FreeRTOS.h>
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
  enum class Stage : uint8_t { Off, Starting, Waiting, Streaming, Failed };
  enum class Fail : uint8_t { None, Unsupported, PortPowered, RestartNeeded, NoMemory };

  // Main loop. From Off or Failed only, else a no-op. The stage is Starting
  // when it returns; the checks, the boost and the host start run on the
  // session task. Waiting for a device has no time limit here; OutputLink stops a
  // session that no request is waiting for.
  void startAsync();
  // Main loop. The session ends on its own task; the stage becomes Off.
  void stopAsync();
  // Main loop; blocks at most about `budgetMs`. True when the session is fully
  // off. On a timeout the port is still routed back and the boost ended, a
  // later startAsync() fails with RestartNeeded, and it returns false.
  bool stopNow(uint32_t budgetMs = 3000);

  // The view the main loop sees. Off or Failed is published last, after the
  // host, the boost and the port are released. Until then a session that is
  // being stopped or torn down reads Starting ("not usable"), and a power-watch
  // trip reads Failed at once, with cause() already PortPowered.
  Stage stage() const;
  // True once both tasks are gone and the host is uninstalled: nothing of
  // esp-usb owns the controller. False while any of that is up, also after a
  // teardown that could not finish.
  bool released() const;
  // True while this driver has the charger's OTG boost on.
  bool boostOurs() const { return boosted_.load(); }
  Fail cause() const { return cause_.load(); }  // valid while stage() is Failed
  // Counts a device detach during a session and a power-watch stop; it moves
  // as soon as the break is seen, before the teardown ends.
  uint32_t detaches() const { return detaches_.load(); }
  // The product string, else "vvvv:pppp"; "" when no device is open.
  const char* deviceName() const;

  // One producer task. `mono16k` is 16 kHz mono, already scaled to 16 bits.
  // Waits at most 100 ms for ring space; returns the samples taken, fewer on
  // a timeout or when no stream is running.
  size_t write(const int16_t* mono16k, size_t count);
  // True once the ring is empty, false after `timeoutMs`.
  bool drain(uint32_t timeoutMs);

  // What one session takes from internal RAM, for features that must leave room before it starts. Sources:
  // the host install measured about 14 KB; the 8 OUT transfers hold 1024 B of DMA data each plus about
  // 3.7 KB of headers and packet descriptors; 2 feedback transfers add little. DMA-capable RAM is internal
  // RAM, so the DMA parts are in both figures: SESSION_INTERNAL_BYTES is the total, SESSION_DMA_BYTES its
  // DMA-capable part. Each session logs its measured "session cost" to tune these.
  static constexpr uint32_t HOST_INTERNAL_BYTES = 14 * 1024;
  // Internal DMA RAM besides the transfer buffers: the isochronous pipes' descriptor lists (2 x 2 x 64 x 8 =
  // 2048 B), the control transfer (~520 B) and the enumeration transfer (~1032 B).
  static constexpr uint32_t HOST_DMA_BYTES = 3600;
  static constexpr uint32_t TRANSFER_DATA_BYTES = 8 * 1024;
  static constexpr uint32_t TRANSFER_HEADER_BYTES = 3800;
  static constexpr uint32_t FEEDBACK_BYTES = 512;
  static constexpr uint32_t SESSION_INTERNAL_BYTES =
      HOST_INTERNAL_BYTES + HOST_DMA_BYTES + TRANSFER_DATA_BYTES + TRANSFER_HEADER_BYTES + FEEDBACK_BYTES;
  static constexpr uint32_t SESSION_DMA_BYTES = HOST_DMA_BYTES + TRANSFER_DATA_BYTES;

 private:
  enum class End : uint8_t { Stopped, Detached, Failed };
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
  static constexpr size_t NAME_CAPACITY = 40;

  static void sessionEntry(void* arg);
  static void libEntry(void* arg);
  static void controlDone(usb_transfer_s* transfer);
  static void outDone(usb_transfer_s* transfer);
  static void feedbackDone(usb_transfer_s* transfer);

  // Session task.
  void session();
  Fail beginSession();
  End runSession(Fail& cause);
  void endSession();
  void releasePower();
  void releaseBoost();
  void openDevice(uint8_t address, Fail& cause);
  bool parseUac2(const uint8_t* config, size_t length);
  bool configureStream();
  Fail startStream();
  void closeDevice();
  void logStats();
  void logSessionCost();
  bool control(uint8_t requestType, uint8_t request, uint16_t value, uint16_t index, uint8_t* data, uint16_t length,
               uint16_t* received);
  void fillOut(usb_transfer_s* transfer);
  void applyFeedback(uint32_t raw);
  void publishName(const char* name);
  const Entity* entity(uint8_t id) const;

  // Host task.
  void libLoop();
  void watchPower();

  // Written last by the session task; read by the main loop.
  std::atomic<Stage> stage_{Stage::Off};
  std::atomic<Fail> cause_{Fail::None};
  std::atomic<uint32_t> detaches_{0};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> tearingDown_{false};
  std::atomic<bool> tripped_{false};  // the power watch ended the session
  std::atomic<bool> restartNeeded_{false};
  // The charger and the port switch; released once, by whichever side comes first.
  std::atomic<bool> boosted_{false};
  std::atomic<bool> routed_{false};
  echopoint::metalio_plus_usb::ChargerState charger_;
  std::atomic<bool> hostInstalled_{false};

  // Host task and its power watch.
  std::atomic<bool> libRunning_{false};
  std::atomic<bool> stopLib_{false};
  std::atomic<bool> watching_{false};
  std::atomic<bool> watchTrip_{false};
  std::atomic<int16_t> batteryMa_{0};
  std::atomic<uint8_t> faultReg_{0};  // charger 0x1F, for the stats line
  uint32_t lastWatchMs_ = 0;
  uint8_t watchBad_ = 0;

  // Session task only, apart from the atomics.
  usb_host_client_handle_s* client_ = nullptr;
  usb_device_handle_s* device_ = nullptr;
  std::atomic<uint8_t> newDevice_{0};
  std::atomic<bool> deviceGone_{false};
  usb_transfer_s* ctrl_ = nullptr;
  volatile bool ctrlDone_ = false;
  bool ctrlAbandoned_ = false;  // timed out; the stack still owns ctrl_
  uint8_t ep0Mps_ = 64;
  bool highSpeed_ = false;
  bool claimed_ = false;
  bool streaming_ = false;
  usb_transfer_s* out_[URB_COUNT] = {};
  usb_transfer_s* fb_[FB_URB_COUNT] = {};
  int inFlight_ = 0;
  int outInFlight_ = 0;
  Alt alts_[MAX_ALTS];
  size_t altCount_ = 0;
  Entity entities_[MAX_ENTITIES];
  size_t entityCount_ = 0;
  uint8_t acIface_ = 0;
  uint8_t acProtocol_ = 0;
  bool haveAc_ = false;
  Alt alt_;
  uint8_t clockId_ = 0;
  uint32_t maxFrames_ = 0;
  uint32_t packetsPerUrb_ = 0;
  uint32_t intervalUnits_ = 1;  // (micro)frames per packet
  uint32_t nominalQ16_ = 0;     // frames per packet, 16.16
  uint32_t perPacketQ16_ = 0;
  uint32_t accumQ16_ = 0;
  int fbShift_ = 99;  // feedback format shift, 99 until found

  // Counters for the 5 s line.
  uint32_t packetsSkipped_ = 0, packetsBad_ = 0, underrunFrames_ = 0, statusLogged_ = 0;
  uint32_t minFillFrames_ = 0, fbMin_ = 0, fbMax_ = 0;
  // Heap before usb_host_install(), for the session cost line.
  size_t costInternal_ = 0, costDma_ = 0;

  // Device name: two buffers, so the main loop never reads one being written.
  char names_[2][NAME_CAPACITY] = {};
  std::atomic<int> nameIndex_{-1};
  uint32_t nameWrites_ = 0;

  // 48 kHz stereo frames (L | R << 16): write() fills, outDone() empties. Only
  // a session owns it; the producer is inside write() while writers_ > 0.
  uint32_t* ring_ = nullptr;
  std::atomic<uint32_t> ringHead_{0};
  std::atomic<uint32_t> ringTail_{0};
  std::atomic<bool> streamOpen_{false};
  std::atomic<int> writers_{0};
  std::atomic<uint32_t> lastWriteMs_{0};
  float history_[12] = {};
};

extern UsbDacHost usbDac;

#endif
