// The saved output choice: defaults, the "btOn" migration, the Audio Output edits and the rule that
// Bluetooth output needs the switch On, through edits and settings.json round trips.
#include <ArduinoJson.h>
#include <AudioSettings.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <sstream>
#include <string>

namespace {

using audiobook::AudioSettings;
using audiobook::ChoiceChange;
using audiobook::ChoiceEdit;

constexpr uint8_t SPEAKER = AudioSettings::OUTPUT_SPEAKER;
constexpr uint8_t BLUETOOTH = AudioSettings::OUTPUT_HEADPHONES;
constexpr uint8_t USB_DAC = AudioSettings::OUTPUT_USB_DAC;
constexpr char ADDRESS[] = "AABBCCDDEEFF";
constexpr char NAME[] = "Buds";
constexpr bool BOTH[] = {false, true};

// Fixed-seed 32-bit xorshift: every run sees the same sequence.
class XorShift {
 public:
  explicit XorShift(const uint32_t seed) : state(seed) {}
  uint32_t next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }
  uint32_t below(const uint32_t n) { return next() % n; }
  bool percent(const uint32_t p) { return below(100) < p; }

 private:
  uint32_t state;
};

// Speed and volume differ from the defaults so a round trip has to carry them.
AudioSettings settings(const bool on, const uint8_t output, const bool headset) {
  AudioSettings s;
  s.btOn = on;
  s.output = output;
  s.speedIndex = audiobook::PLAYBACK_SPEED_COUNT - 1;
  s.volume = 30;
  if (headset) {
    std::memcpy(s.headsetAddress, ADDRESS, sizeof(ADDRESS));
    std::memcpy(s.headsetName, NAME, sizeof(NAME));
  }
  return s;
}

std::string describe(const AudioSettings& s) {
  std::ostringstream out;
  out << "{" << (s.btOn ? "On" : "Off") << ", output " << static_cast<unsigned>(s.output) << ", speed "
      << static_cast<unsigned>(s.speedIndex) << ", volume " << static_cast<unsigned>(s.volume) << ", headset \""
      << s.headsetAddress << "\" \"" << s.headsetName << "\"}";
  return out.str();
}

bool equal(const AudioSettings& a, const AudioSettings& b) {
  return a.output == b.output && a.btOn == b.btOn && a.speedIndex == b.speedIndex && a.volume == b.volume &&
         std::strcmp(a.headsetAddress, b.headsetAddress) == 0 && std::strcmp(a.headsetName, b.headsetName) == 0;
}

::testing::AssertionResult same(const AudioSettings& actual, const AudioSettings& expected) {
  if (equal(actual, expected)) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << describe(actual) << ", expected " << describe(expected);
}

bool valid(const AudioSettings& s) { return s.output != BLUETOOTH || s.btOn; }

AudioSettings load(const char* json, AudioSettings s = {}) {
  JsonDocument doc;
  const DeserializationError error = deserializeJson(doc, json);
  EXPECT_FALSE(error) << json << ": " << error.c_str();
  audiobook::readJson(s, doc);
  return s;
}

// writeJson, then serialize, parse and readJson into fresh settings, as a save and a boot do.
AudioSettings roundTrip(const AudioSettings& s) {
  JsonDocument written;
  audiobook::writeJson(s, written);
  std::string text;
  serializeJson(written, text);
  return load(text.c_str());
}

TEST(AudioSettingsJsonTest, FreshSettingsAreOffAndSpeaker) {
  const AudioSettings s{};
  EXPECT_FALSE(s.btOn);
  EXPECT_EQ(s.output, SPEAKER);
}

TEST(AudioSettingsJsonTest, NoAudioObjectKeepsLoadedValues) {
  const AudioSettings loaded = settings(true, BLUETOOTH, true);
  EXPECT_TRUE(same(load(R"({"language":"EN"})", loaded), loaded));
}

TEST(AudioSettingsJsonTest, MigrationOnWithSavedHeadset) {
  const AudioSettings s = load(R"({"audio":{"output":0,"headsetAddr":"AABBCCDDEEFF"}})");
  EXPECT_TRUE(s.btOn);
  EXPECT_EQ(s.output, SPEAKER);
  EXPECT_STREQ(s.headsetAddress, ADDRESS);
}

TEST(AudioSettingsJsonTest, MigrationOnWithBluetoothChosen) {
  const AudioSettings s = load(R"({"audio":{"output":1}})");
  EXPECT_TRUE(s.btOn);
  EXPECT_EQ(s.output, BLUETOOTH);
  EXPECT_STREQ(s.headsetAddress, "");
}

TEST(AudioSettingsJsonTest, MigrationOffOtherwise) {
  // With no key the stored switch is ignored: fresh settings and settings loaded On both end Off.
  for (const bool before : BOTH) {
    AudioSettings start;
    start.btOn = before;
    const AudioSettings s = load(R"({"audio":{"output":0}})", start);
    EXPECT_FALSE(s.btOn) << "before " << before;
    EXPECT_EQ(s.output, SPEAKER) << "before " << before;
  }
}

TEST(AudioSettingsJsonTest, MigrationIgnoresInvalidAddress) {
  // From fresh settings, and from settings that held a headset the file no longer has.
  for (const bool savedBefore : BOTH) {
    const AudioSettings start = savedBefore ? settings(true, SPEAKER, true) : AudioSettings{};
    const AudioSettings s = load(R"({"audio":{"output":0,"headsetAddr":"XYZ","headsetName":"Buds"}})", start);
    EXPECT_STREQ(s.headsetAddress, "") << "saved before " << savedBefore;
    EXPECT_STREQ(s.headsetName, "") << "saved before " << savedBefore;
    EXPECT_FALSE(s.btOn) << "saved before " << savedBefore;
    EXPECT_EQ(s.output, SPEAKER) << "saved before " << savedBefore;
  }
}

TEST(AudioSettingsJsonTest, ExplicitBtOnWins) {
  const AudioSettings off = load(R"({"audio":{"btOn":false,"output":0,"headsetAddr":"AABBCCDDEEFF"}})");
  EXPECT_FALSE(off.btOn);
  EXPECT_EQ(off.output, SPEAKER);
  EXPECT_STREQ(off.headsetAddress, ADDRESS);

  const AudioSettings on = load(R"({"audio":{"btOn":true,"output":0}})");
  EXPECT_TRUE(on.btOn);
  EXPECT_EQ(on.output, SPEAKER);
}

TEST(AudioSettingsJsonTest, OffAndBluetoothRepairsToSpeaker) {
  const AudioSettings none = load(R"({"audio":{"btOn":false,"output":1}})");
  EXPECT_FALSE(none.btOn);
  EXPECT_EQ(none.output, SPEAKER);

  const AudioSettings saved = load(R"({"audio":{"btOn":false,"output":1,"headsetAddr":"AABBCCDDEEFF"}})");
  EXPECT_FALSE(saved.btOn);
  EXPECT_EQ(saved.output, SPEAKER);
  EXPECT_STREQ(saved.headsetAddress, ADDRESS);
}

TEST(AudioSettingsJsonTest, NonBoolBtOnFallsBackToMigration) {
  for (const char* json : {R"({"audio":{"btOn":0,"output":0,"headsetAddr":"AABBCCDDEEFF"}})",
                           R"({"audio":{"btOn":"false","output":0,"headsetAddr":"AABBCCDDEEFF"}})"}) {
    const AudioSettings s = load(json);
    EXPECT_TRUE(s.btOn) << json;
    EXPECT_EQ(s.output, SPEAKER) << json;
  }
}

TEST(AudioSettingsJsonTest, WriteEmitsBtOn) {
  for (const bool on : BOTH) {
    AudioSettings s;
    s.btOn = on;
    JsonDocument doc;
    audiobook::writeJson(s, doc);
    const JsonVariantConst btOn = doc["audio"]["btOn"];
    ASSERT_TRUE(btOn.is<bool>()) << "on " << on;
    EXPECT_EQ(btOn.as<bool>(), on);
  }
}

TEST(AudioSettingsJsonTest, RoundTrip) {
  int checked = 0;
  for (const bool on : BOTH) {
    for (const uint8_t output : {SPEAKER, BLUETOOTH}) {
      for (const bool headset : BOTH) {
        const AudioSettings written = settings(on, output, headset);
        if (!valid(written)) continue;
        EXPECT_TRUE(same(roundTrip(written), written));
        checked++;
      }
    }
  }
  EXPECT_EQ(checked, 6);
}

TEST(AudioSettingsJsonTest, OffAtBluetoothWritesSpeaker) {
  AudioSettings s = settings(true, BLUETOOTH, true);
  const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::HeadphonesOff);
  EXPECT_FALSE(s.btOn);
  EXPECT_EQ(s.output, SPEAKER);
  EXPECT_STREQ(s.headsetAddress, ADDRESS);
  EXPECT_TRUE(change.outputChanged);
  EXPECT_TRUE(change.saved);
}

TEST(AudioSettingsJsonTest, ForgetAtBluetoothWritesSpeaker) {
  AudioSettings s = settings(true, BLUETOOTH, true);
  const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::Forget);
  EXPECT_STREQ(s.headsetAddress, "");
  EXPECT_STREQ(s.headsetName, "");
  EXPECT_EQ(s.output, SPEAKER);
  EXPECT_TRUE(s.btOn);
  EXPECT_TRUE(change.outputChanged);
  EXPECT_TRUE(change.saved);
}

TEST(AudioSettingsJsonTest, ForgetAtSpeakerKeepsOutput) {
  for (const bool on : BOTH) {
    AudioSettings s = settings(on, SPEAKER, true);
    const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::Forget);
    EXPECT_STREQ(s.headsetAddress, "") << "on " << on;
    EXPECT_EQ(s.output, SPEAKER) << "on " << on;
    EXPECT_EQ(s.btOn, on);
    EXPECT_TRUE(change.saved) << "on " << on;
    EXPECT_FALSE(change.outputChanged) << "on " << on;
  }
}

TEST(AudioSettingsJsonTest, ChooseBluetoothRefused) {
  for (const AudioSettings& before : {settings(false, SPEAKER, true), settings(true, SPEAKER, false)}) {
    AudioSettings s = before;
    const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::ChooseBluetooth);
    EXPECT_TRUE(same(s, before));
    EXPECT_FALSE(change.saved) << describe(before);
    EXPECT_FALSE(change.outputChanged) << describe(before);
  }
  // On with a headset: the same edit acts.
  AudioSettings s = settings(true, SPEAKER, true);
  const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::ChooseBluetooth);
  EXPECT_EQ(s.output, BLUETOOTH);
  EXPECT_TRUE(change.outputChanged);
  EXPECT_TRUE(change.saved);
}

TEST(AudioSettingsJsonTest, NoOpEditsSaveNothing) {
  struct Case {
    AudioSettings before;
    ChoiceEdit edit;
  };
  const Case cases[] = {
      {settings(true, SPEAKER, true), ChoiceEdit::HeadphonesOn},
      {settings(true, BLUETOOTH, true), ChoiceEdit::HeadphonesOn},
      {settings(false, SPEAKER, false), ChoiceEdit::ChooseSpeaker},
      {settings(true, SPEAKER, true), ChoiceEdit::ChooseSpeaker},
      {settings(false, SPEAKER, true), ChoiceEdit::HeadphonesOff},
      {settings(true, BLUETOOTH, true), ChoiceEdit::ChooseBluetooth},
      {settings(true, SPEAKER, false), ChoiceEdit::Forget},
  };
  for (const Case& c : cases) {
    AudioSettings s = c.before;
    const ChoiceChange change = audiobook::applyChoiceEdit(s, c.edit);
    const auto edit = static_cast<unsigned>(c.edit);
    EXPECT_TRUE(same(s, c.before)) << "edit " << edit;
    EXPECT_FALSE(change.saved) << "edit " << edit << " on " << describe(c.before);
    EXPECT_FALSE(change.outputChanged) << "edit " << edit << " on " << describe(c.before);
  }
}

// A settings.json "audio" object with random values, some invalid; sometimes no "audio" object at all.
void randomFile(JsonDocument& doc, XorShift& rng, int& offAtBluetoothLoads) {
  if (rng.percent(10)) {
    doc["language"] = "EN";
    return;
  }
  JsonObject audio = doc["audio"].to<JsonObject>();
  const uint32_t output = rng.below(5);  // 3 is out of range, 4 leaves the key out
  if (output < 4) audio["output"] = output == 3 ? 7 : output;
  const uint32_t btOn = rng.below(5);
  switch (btOn) {
    case 0:
      audio["btOn"] = false;
      break;
    case 1:
      audio["btOn"] = true;
      break;
    case 2:
      audio["btOn"] = 0;
      break;
    case 3:
      audio["btOn"] = "false";
      break;
    default:
      break;
  }
  switch (rng.below(3)) {
    case 0:
      audio["headsetAddr"] = ADDRESS;
      audio["headsetName"] = NAME;
      break;
    case 1:
      audio["headsetAddr"] = "XYZ";
      audio["headsetName"] = NAME;
      break;
    default:
      break;
  }
  if (btOn == 0 && output == BLUETOOTH) offAtBluetoothLoads++;
}

TEST(AudioSettingsJsonTest, InvariantUnderAnyEdits) {
  constexpr ChoiceEdit EDITS[] = {ChoiceEdit::ChooseSpeaker, ChoiceEdit::ChooseBluetooth, ChoiceEdit::ChooseUsbDac,
                                  ChoiceEdit::HeadphonesOn,  ChoiceEdit::HeadphonesOff,   ChoiceEdit::Forget};
  XorShift rng(0x9E3779B9u);
  AudioSettings s;
  // Both counts must be well above zero, or the two repairs were never exercised.
  int offAtBluetoothEdits = 0;
  int offAtBluetoothLoads = 0;
  int bluetoothSteps = 0;
  int usbSteps = 0;
  for (int i = 0; i < 20000; i++) {
    switch (rng.below(3)) {
      case 0: {
        const AudioSettings before = s;
        const ChoiceEdit edit = EDITS[rng.below(6)];
        if (edit == ChoiceEdit::HeadphonesOff && s.output == BLUETOOTH) offAtBluetoothEdits++;
        const ChoiceChange change = audiobook::applyChoiceEdit(s, edit);
        EXPECT_EQ(change.outputChanged, s.output != before.output) << "step " << i;
        EXPECT_EQ(change.saved, !equal(s, before)) << "step " << i;
        break;
      }
      case 1: {
        const AudioSettings read = roundTrip(s);
        EXPECT_TRUE(same(read, s)) << "step " << i;
        s = read;
        break;
      }
      default: {
        JsonDocument doc;
        randomFile(doc, rng, offAtBluetoothLoads);
        audiobook::readJson(s, doc);
        break;
      }
    }
    ASSERT_TRUE(valid(s)) << "step " << i << ": " << describe(s);
    if (s.output == BLUETOOTH) bluetoothSteps++;
    if (s.output == USB_DAC) usbSteps++;
  }
  EXPECT_GT(usbSteps, 1000);
  EXPECT_GT(offAtBluetoothEdits, 50);
  EXPECT_GT(offAtBluetoothLoads, 50);
  EXPECT_GT(bluetoothSteps, 1000);
}

TEST(AudioSettingsJsonTest, ClampOutputKeepsUsbOnlyWhenTheBuildHasIt) {
  using audiobook::clampOutput;
  for (const bool hasUsb : BOTH) {
    EXPECT_EQ(clampOutput(SPEAKER, hasUsb), SPEAKER) << "usb " << hasUsb;
    EXPECT_EQ(clampOutput(BLUETOOTH, hasUsb), BLUETOOTH) << "usb " << hasUsb;
    EXPECT_EQ(clampOutput(3, hasUsb), SPEAKER) << "usb " << hasUsb;
    EXPECT_EQ(clampOutput(255, hasUsb), SPEAKER) << "usb " << hasUsb;
  }
  EXPECT_EQ(clampOutput(USB_DAC, true), USB_DAC);
  EXPECT_EQ(clampOutput(USB_DAC, false), SPEAKER);
}

TEST(AudioSettingsJsonTest, ReadJsonKeepsUsbWhenTheBuildHasIt) {
  // The host build defines ECHOPOINT_USB_DAC.
  ASSERT_TRUE(audiocore::HAS_USB_DAC);
  EXPECT_EQ(load(R"({"audio":{"output":2}})").output, USB_DAC);
  EXPECT_EQ(load(R"({"audio":{"output":3}})", settings(true, BLUETOOTH, true)).output, SPEAKER);
  EXPECT_EQ(load(R"({"audio":{"speed":1}})", settings(false, USB_DAC, false)).output, USB_DAC);
}

TEST(AudioSettingsJsonTest, UsbNeedsNoSwitchOrHeadset) {
  // Off with USB-C: kept, unlike Bluetooth.
  const AudioSettings s = load(R"({"audio":{"btOn":false,"output":2}})");
  EXPECT_FALSE(s.btOn);
  EXPECT_EQ(s.output, USB_DAC);

  AudioSettings kept = settings(false, USB_DAC, false);
  audiobook::keepChoiceValid(kept);
  EXPECT_EQ(kept.output, USB_DAC);
  AudioSettings bluetooth = settings(false, BLUETOOTH, false);
  audiobook::keepChoiceValid(bluetooth);
  EXPECT_EQ(bluetooth.output, SPEAKER);

  EXPECT_TRUE(same(roundTrip(settings(false, USB_DAC, false)), settings(false, USB_DAC, false)));
}

TEST(AudioSettingsJsonTest, ChooseUsbDac) {
  for (const AudioSettings& before : {settings(false, SPEAKER, false), settings(true, BLUETOOTH, true)}) {
    AudioSettings s = before;
    const ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::ChooseUsbDac);
    EXPECT_EQ(s.output, USB_DAC) << describe(before);
    EXPECT_TRUE(change.outputChanged) << describe(before);
    EXPECT_TRUE(change.saved) << describe(before);
    EXPECT_EQ(s.btOn, before.btOn);
  }
  AudioSettings s = settings(false, USB_DAC, false);
  const ChoiceChange again = audiobook::applyChoiceEdit(s, ChoiceEdit::ChooseUsbDac);
  EXPECT_FALSE(again.saved);
  EXPECT_FALSE(again.outputChanged);
}

TEST(AudioSettingsJsonTest, UsbSurvivesSwitchAndForgetEdits) {
  AudioSettings s = settings(true, USB_DAC, true);
  ChoiceChange change = audiobook::applyChoiceEdit(s, ChoiceEdit::HeadphonesOff);
  EXPECT_EQ(s.output, USB_DAC);
  EXPECT_FALSE(s.btOn);
  EXPECT_TRUE(change.saved);
  EXPECT_FALSE(change.outputChanged);

  change = audiobook::applyChoiceEdit(s, ChoiceEdit::Forget);
  EXPECT_EQ(s.output, USB_DAC);
  EXPECT_STREQ(s.headsetAddress, "");
  EXPECT_TRUE(change.saved);
  EXPECT_FALSE(change.outputChanged);

  // Leaving USB-C for the speaker is a normal change.
  change = audiobook::applyChoiceEdit(s, ChoiceEdit::ChooseSpeaker);
  EXPECT_EQ(s.output, SPEAKER);
  EXPECT_TRUE(change.outputChanged);
}

}  // namespace
