#pragma once

// Saved audiobook player choices (Metalio only), stored as the "audio" object
// in settings.json. Missing or invalid values keep the defaults.

#include <ArduinoJson.h>
#include <BtModuleProtocol.h>
#include <PcmPipeline.h>
#include <UsbDacBuild.h>

#include <cstdint>
#include <cstring>

namespace audiobook {

struct AudioSettings {
  static constexpr uint8_t OUTPUT_SPEAKER = 0;
  static constexpr uint8_t OUTPUT_HEADPHONES = 1;
  static constexpr uint8_t OUTPUT_USB_DAC = 2;  // kept only in builds with the USB-C output
  static constexpr uint8_t DEFAULT_VOLUME = 60;
  static constexpr uint8_t VOLUME_STEP = 10;

  uint8_t output = OUTPUT_SPEAKER;
  // The "Bluetooth Headphones" switch. Off: no headset command is sent and the output is the speaker.
  bool btOn = false;
  uint8_t speedIndex = DEFAULT_SPEED_INDEX;
  uint8_t volume = DEFAULT_VOLUME;  // 0-100
  char headsetAddress[metalio_bt::ADDRESS_LENGTH + 1] = {};
  char headsetName[metalio_bt::NAME_CAPACITY] = {};
};

// Audio Output actions on the saved choice.
enum class ChoiceEdit : uint8_t { ChooseSpeaker, ChooseBluetooth, ChooseUsbDac, HeadphonesOn, HeadphonesOff, Forget };

struct ChoiceChange {
  bool saved = false;          // a field changed: write the file
  bool outputChanged = false;  // the output changed: pause the holder and switch the module
};

// A saved output value: the speaker and Bluetooth are always kept; USB-C only in a build that has it.
inline uint8_t clampOutput(const uint8_t value, const bool hasUsbDac) {
  if (value == AudioSettings::OUTPUT_HEADPHONES) return value;
  if (value == AudioSettings::OUTPUT_USB_DAC && hasUsbDac) return value;
  return AudioSettings::OUTPUT_SPEAKER;
}

// Bluetooth output requires the switch On; a choice that breaks this becomes the speaker. USB-C does not.
inline void keepChoiceValid(AudioSettings& s) {
  if (!s.btOn && s.output == AudioSettings::OUTPUT_HEADPHONES) s.output = AudioSettings::OUTPUT_SPEAKER;
}

// One Audio Output action. Choosing Bluetooth needs the switch On and a saved headset. Turning the switch
// Off, or forgetting the headset, moves a Bluetooth output to the speaker.
inline ChoiceChange applyChoiceEdit(AudioSettings& s, const ChoiceEdit edit) {
  const uint8_t output = s.output;
  const bool on = s.btOn;
  const bool hadHeadset = s.headsetAddress[0] != '\0';
  switch (edit) {
    case ChoiceEdit::ChooseSpeaker:
      s.output = AudioSettings::OUTPUT_SPEAKER;
      break;
    case ChoiceEdit::ChooseBluetooth:
      if (s.btOn && hadHeadset) s.output = AudioSettings::OUTPUT_HEADPHONES;
      break;
    case ChoiceEdit::ChooseUsbDac:
      if constexpr (audiocore::HAS_USB_DAC) s.output = AudioSettings::OUTPUT_USB_DAC;
      break;
    case ChoiceEdit::HeadphonesOn:
      s.btOn = true;
      break;
    case ChoiceEdit::HeadphonesOff:
      s.btOn = false;
      break;
    case ChoiceEdit::Forget:
      s.headsetAddress[0] = '\0';
      s.headsetName[0] = '\0';
      if (s.output == AudioSettings::OUTPUT_HEADPHONES) s.output = AudioSettings::OUTPUT_SPEAKER;
      break;
  }
  keepChoiceValid(s);
  ChoiceChange change;
  change.outputChanged = s.output != output;
  change.saved = change.outputChanged || s.btOn != on || hadHeadset != (s.headsetAddress[0] != '\0');
  return change;
}

inline void writeJson(const AudioSettings& s, JsonDocument& doc) {
  JsonObject audio = doc["audio"].to<JsonObject>();
  audio["output"] = s.output;
  audio["btOn"] = s.btOn;
  audio["speed"] = s.speedIndex;
  audio["volume"] = s.volume;
  audio["headsetAddr"] = s.headsetAddress;
  audio["headsetName"] = s.headsetName;
}

inline void readJson(AudioSettings& s, JsonVariantConst doc) {
  const JsonVariantConst audio = doc["audio"];
  if (audio.isNull()) return;
  const uint8_t output = audio["output"] | s.output;
  s.output = clampOutput(output, audiocore::HAS_USB_DAC);
  const uint8_t speed = audio["speed"] | s.speedIndex;
  if (speed < PLAYBACK_SPEED_COUNT) s.speedIndex = speed;
  const uint8_t volume = audio["volume"] | s.volume;
  if (volume <= 100) s.volume = volume;
  // A missing or malformed address clears the saved headphones entirely.
  const char* address = audio["headsetAddr"] | "";
  if (metalio_bt::isValidAddress(address)) {
    memcpy(s.headsetAddress, address, sizeof(s.headsetAddress));
    strncpy(s.headsetName, audio["headsetName"] | "", sizeof(s.headsetName) - 1);
    s.headsetName[sizeof(s.headsetName) - 1] = '\0';
  } else {
    s.headsetAddress[0] = '\0';
    s.headsetName[0] = '\0';
  }
  // No btOn key: On when headphones were in use.
  const JsonVariantConst on = audio["btOn"];
  s.btOn = on.is<bool>() ? on.as<bool>() : s.headsetAddress[0] != '\0' || s.output == AudioSettings::OUTPUT_HEADPHONES;
  keepChoiceValid(s);
}

}  // namespace audiobook
