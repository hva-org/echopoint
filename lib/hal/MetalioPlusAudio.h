#pragma once

// The Metalio E-Ink 4 Plus audio bus: the board's Bluetooth audio module
// (BH1098G) on UART1 and a 16 kHz I2S bus that the module clocks. Same calls as
// the SDK's freeink::metalio audio bus for the E-Ink 4 (MetalioAudio.h), with
// the Plus wiring from the vendor's firmware (CloudZao/Metalio-E-INK4-Plus,
// MIT): pins and expander bits from main/boards/metalio-e-ink4-plus/config.h,
// the UART port from metalio_e_ink4_plus_board.cc in the same folder, the baud
// rate and the I2S port and slave role from bluetooth_audio.cc and
// bt_audio_codec.cc in main/boards/common/audio/bluetooth/.
// - UART1, TX GPIO39, RX GPIO38, 115200 8N1;
// - I2S0 slave: BCLK GPIO42, WS GPIO43, DOUT GPIO44 (to the speaker), DIN GPIO45;
// - amplifier enable on expander P0.4. There is no output route switch. P1.4
//   powers the module, the amplifier and the 4G modem; the SDK keeps it on, as
//   the TPS65185 stops answering without it (MetalioEInk4PlusBoard.h).
//
// HalAudio opens the bus itself and only then takes ownership, so
// acquireAudio() never opens it here.

#include <BoardConfig.h>

#if FREEINK_DEVICE_METALIO_EINK4_PLUS

#include <HardwareSerial.h>
#include <detail/MetalioPcm.h>
#include <driver/i2s_std.h>

namespace echopoint {
namespace metalio_plus_audio {
constexpr uint32_t AUDIO_RATE = 16000;
constexpr int MODULE_UART_RX_PIN = 38;
constexpr int MODULE_UART_TX_PIN = 39;
constexpr int I2S_BCLK_PIN = 42;
constexpr int I2S_WS_PIN = 43;
constexpr int I2S_DOUT_PIN = 44;
constexpr int I2S_DIN_PIN = 45;

using freeink::metalio::outputSample;

struct AudioBus {
  i2s_chan_handle_t tx = nullptr;
  i2s_chan_handle_t rx = nullptr;
  const void* speaker = nullptr;
  const void* microphone = nullptr;
  bool txEnabled = false;
  bool rxEnabled = false;
  HardwareSerial uart{1};
};

inline AudioBus& audioBus() {
  static AudioBus bus;
  return bus;
}

inline void destroyAudioBus() {
  auto& b = audioBus();
  if (b.txEnabled) i2s_channel_disable(b.tx);
  if (b.rxEnabled) i2s_channel_disable(b.rx);
  b.txEnabled = b.rxEnabled = false;
  if (b.tx) i2s_del_channel(b.tx);
  if (b.rx) i2s_del_channel(b.rx);
  b.tx = b.rx = nullptr;
  b.uart.end();
}

inline bool ensureBooted() { return freeink::metalioplus::ensureBooted(); }

inline bool setAmplifier(bool on) { return freeink::metalioplus::setOutput(freeink::metalioplus::PIN_AMP_ENABLE, on); }

inline bool acquireAudio(const void* owner, bool input) {
  auto& b = audioBus();
  const void*& slot = input ? b.microphone : b.speaker;
  if (slot) return slot == owner;
  if (!b.tx) return false;
  slot = owner;
  return true;
}

inline bool startAudio(const void* owner, bool input) {
  auto& b = audioBus();
  if ((input ? b.microphone : b.speaker) != owner) return false;
  bool& enabled = input ? b.rxEnabled : b.txEnabled;
  if (enabled) return true;
  if (i2s_channel_enable(input ? b.rx : b.tx) != ESP_OK) return false;
  enabled = true;
  return true;
}

inline void stopAudio(const void* owner, bool input) {
  auto& b = audioBus();
  if ((input ? b.microphone : b.speaker) != owner) return;
  bool& enabled = input ? b.rxEnabled : b.txEnabled;
  if (enabled) i2s_channel_disable(input ? b.rx : b.tx);
  enabled = false;
}
}  // namespace metalio_plus_audio
}  // namespace echopoint

#endif
