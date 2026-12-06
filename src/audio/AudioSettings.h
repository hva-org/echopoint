#pragma once

// Saved audiobook player choices (Metalio only), stored as the "audio" object
// in settings.json. Missing or invalid values keep the defaults.

#include <ArduinoJson.h>
#include <BtModuleProtocol.h>
#include <PcmPipeline.h>

#include <cstdint>
#include <cstring>

namespace audiobook {

struct AudioSettings {
  static constexpr uint8_t OUTPUT_SPEAKER = 0;
  static constexpr uint8_t OUTPUT_HEADPHONES = 1;
  static constexpr uint8_t DEFAULT_VOLUME = 60;
  static constexpr uint8_t VOLUME_STEP = 10;

  uint8_t output = OUTPUT_SPEAKER;
  // The "Bluetooth Headphones" switch. Off: no headset command is sent and the output is the speaker.
  bool headphonesOn = false;
  uint8_t speedIndex = DEFAULT_SPEED_INDEX;
  uint8_t volume = DEFAULT_VOLUME;  // 0-100
  char headsetAddress[metalio_bt::ADDRESS_LENGTH + 1] = {};
  char headsetName[metalio_bt::NAME_CAPACITY] = {};
};

// Audio Output actions on the saved choice.
enum class ChoiceEdit : uint8_t { ChooseSpeaker, ChooseBluetooth, HeadphonesOn, HeadphonesOff, Forget };

struct ChoiceChange {
  bool saved = false;          // a field changed: write the file
  bool outputChanged = false;  // the output changed: pause the holder and switch the module
};

// Bluetooth output requires the switch On; a choice that breaks this becomes the speaker.
inline void keepChoiceValid(AudioSettings& s) {
  if (!s.headphonesOn) s.output = AudioSettings::OUTPUT_SPEAKER;
}

// One Audio Output action. Choosing Bluetooth needs the switch On and a saved headset. Turning the switch
// Off, or forgetting the headset, moves the output to the speaker.
inline ChoiceChange applyChoiceEdit(AudioSettings& s, const ChoiceEdit edit) {
  const uint8_t output = s.output;
  const bool on = s.headphonesOn;
  const bool hadHeadset = s.headsetAddress[0] != '\0';
  switch (edit) {
    case ChoiceEdit::ChooseSpeaker:
      s.output = AudioSettings::OUTPUT_SPEAKER;
      break;
    case ChoiceEdit::ChooseBluetooth:
      if (s.headphonesOn && hadHeadset) s.output = AudioSettings::OUTPUT_HEADPHONES;
      break;
    case ChoiceEdit::HeadphonesOn:
      s.headphonesOn = true;
      break;
    case ChoiceEdit::HeadphonesOff:
      s.headphonesOn = false;
      break;
    case ChoiceEdit::Forget:
      s.headsetAddress[0] = '\0';
      s.headsetName[0] = '\0';
      s.output = AudioSettings::OUTPUT_SPEAKER;
      break;
  }
  keepChoiceValid(s);
  ChoiceChange change;
  change.outputChanged = s.output != output;
  change.saved = change.outputChanged || s.headphonesOn != on || hadHeadset != (s.headsetAddress[0] != '\0');
  return change;
}

inline void writeJson(const AudioSettings& s, JsonDocument& doc) {
  JsonObject audio = doc["audio"].to<JsonObject>();
  audio["output"] = s.output;
  audio["btOn"] = s.headphonesOn;
  audio["speed"] = s.speedIndex;
  audio["volume"] = s.volume;
  audio["headsetAddr"] = s.headsetAddress;
  audio["headsetName"] = s.headsetName;
}

inline void readJson(AudioSettings& s, JsonVariantConst doc) {
  const JsonVariantConst audio = doc["audio"];
  if (audio.isNull()) return;
  const uint8_t output = audio["output"] | s.output;
  if (output <= AudioSettings::OUTPUT_HEADPHONES) s.output = output;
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
  s.headphonesOn =
      on.is<bool>() ? on.as<bool>() : s.headsetAddress[0] != '\0' || s.output == AudioSettings::OUTPUT_HEADPHONES;
  keepChoiceValid(s);
}

}  // namespace audiobook
