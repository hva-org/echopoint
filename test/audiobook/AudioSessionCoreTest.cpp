// The audio session record: its byte layout, the boot classification and settle, the restart screen,
// the crash-report block, and when the recorder samples memory and writes each copy.
#include <AudioSessionCore.h>
#include <CredentialIntegrity.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace audiocore {

namespace {
template <size_t N>
void printName(const unsigned value, const char* const (&names)[N], std::ostream* os) {
  *os << (value < N ? names[value] : "?");
}
}  // namespace

// Readable values in failure messages.
void PrintTo(const AudioUser v, std::ostream* os) {
  constexpr const char* NAMES[] = {"None", "Audiobook", "ReadAloud", "ReadAlong"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const SessionState v, std::ostream* os) {
  constexpr const char* NAMES[] = {"Ended", "Active", "Slept"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const ResetKind v, std::ostream* os) {
  constexpr const char* NAMES[] = {"PowerOn",  "Software",  "Panic", "Watchdog",
                                   "Brownout", "DeepSleep", "Flash", "Other"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const Ending v, std::ostream* os) {
  constexpr const char* NAMES[] = {"NoSession", "Clean", "Idle", "CutOff"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const SessionRecorder::Sample v, std::ostream* os) {
  constexpr const char* NAMES[] = {"None", "Light", "Full"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const ReportTitle v, std::ostream* os) {
  constexpr const char* NAMES[] = {"SystemCrash", "AudioStopped"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const ReportSentence v, std::ostream* os) {
  constexpr const char* NAMES[] = {"RestartWithRam", "Restart", "PowerLost"};
  printName(static_cast<unsigned>(v), NAMES, os);
}
void PrintTo(const ResetWord v, std::ostream* os) {
  constexpr const char* NAMES[] = {"Crash", "Watchdog", "LowVoltage", "Firmware", "Unknown"};
  printName(static_cast<unsigned>(v), NAMES, os);
}

namespace {

using Sample = SessionRecorder::Sample;
using Work = SessionRecorder::Work;

// esp_reset_reason() values.
constexpr int UNKNOWN = 0;
constexpr int POWERON = 1;
constexpr int EXT = 2;
constexpr int SW = 3;
constexpr int PANIC = 4;
constexpr int INT_WDT = 5;
constexpr int TASK_WDT = 6;
constexpr int WDT = 7;
constexpr int DEEPSLEEP = 8;
constexpr int BROWNOUT = 9;
constexpr int SDIO = 10;
constexpr int USB = 11;
constexpr int JTAG = 12;
constexpr int EFUSE = 13;
constexpr int PWR_GLITCH = 14;
constexpr int CPU_LOCKUP = 15;

constexpr uint32_t START_EPOCH = 1796549400;   // 2026-12-06 09:30:00 UTC
constexpr uint32_t SAMPLE_EPOCH = 1796553062;  // 2026-12-06 10:31:02 UTC
constexpr const char* VERSION = "2.3.0-echo.1";

struct Bytes {
  uint8_t b[SESSION_RECORD_BYTES];
};

Bytes encode(const SessionRecord& r) {
  Bytes out{};
  encodeSession(r, out.b);
  return out;
}

bool decodes(const Bytes& bytes) {
  SessionRecord out;
  return decodeSession(bytes.b, sizeof(bytes.b), out);
}

// Stores a CRC computed here, so only the changed field can make the copy invalid.
void reseal(Bytes& bytes) {
  const uint32_t crc =
      credential_integrity::crc32(std::string_view(reinterpret_cast<const char*>(bytes.b), SESSION_CRC_OFFSET));
  for (size_t i = 0; i < 4; ++i) bytes.b[SESSION_CRC_OFFSET + i] = static_cast<uint8_t>(crc >> (8 * i));
}

// Every multi-byte field holds different bytes, so a swapped, shifted or reordered field shows.
SessionRecord distinctRecord() {
  SessionRecord r;
  r.state = SessionState::Active;
  r.user = AudioUser::ReadAloud;
  r.turnerRestartRefused = true;
  r.sequence = 0x0A0B0C0Du;
  r.startUptimeMs = 0x11121314u;
  r.startEpoch = 0x21222324u;
  r.last.uptimeMs = 0x31323334u;
  r.last.epoch = 0x41424344u;
  r.last.internalFree = 0x51525354u;
  r.last.internalLargest = 0x61626364u;
  r.last.internalLowest = 0x71727374u;
  r.last.dmaFree = 0x81828384u;
  r.last.dmaLargest = 0x91929394u;
  r.last.psramFree = 0xA1A2A3A4u;
  r.last.psramLargest = 0xB1B2B3B4u;
  r.last.battery = 0xC5;
  r.resetReason = 0x06;
  r.last.fullAgeS = 0xD7D8;
  r.last.sound = true;
  return r;
}

SessionRecord maximumRecord() {
  SessionRecord r = distinctRecord();
  r.sequence = UINT32_MAX;
  r.startUptimeMs = UINT32_MAX;
  r.startEpoch = UINT32_MAX;
  r.last.uptimeMs = UINT32_MAX;
  r.last.epoch = UINT32_MAX;
  r.last.internalFree = UINT32_MAX;
  r.last.internalLargest = UINT32_MAX;
  r.last.internalLowest = UINT32_MAX;
  r.last.dmaFree = UINT32_MAX;
  r.last.dmaLargest = UINT32_MAX;
  r.last.psramFree = UINT32_MAX;
  r.last.psramLargest = UINT32_MAX;
  r.last.battery = 0xFF;
  r.resetReason = 0xFF;
  r.last.fullAgeS = 0xFFFF;
  return r;
}

// An open record as the recorder leaves it some time into a session.
SessionRecord openRecord(const AudioUser user, const bool sound, const uint32_t sequence = 9) {
  SessionRecord r;
  r.state = SessionState::Active;
  r.user = user;
  r.sequence = sequence;
  r.startUptimeMs = 61500;
  r.startEpoch = START_EPOCH;
  r.last.uptimeMs = 3723000;
  r.last.epoch = SAMPLE_EPOCH;
  r.last.internalFree = 19999;
  r.last.internalLargest = 8180;
  r.last.internalLowest = 15000;
  r.last.dmaFree = 30000;
  r.last.dmaLargest = 8192;
  r.last.psramFree = 4000000;
  r.last.psramLargest = 3900000;
  r.last.fullAgeS = 840;
  r.last.battery = 54;
  r.last.sound = sound;
  return r;
}

SessionRecord withState(SessionRecord r, const SessionState state) {
  r.state = state;
  return r;
}

void expectSameRecord(const SessionRecord& actual, const SessionRecord& expected) {
  EXPECT_EQ(actual.state, expected.state);
  EXPECT_EQ(actual.user, expected.user);
  EXPECT_EQ(actual.turnerRestartRefused, expected.turnerRestartRefused);
  EXPECT_EQ(actual.sequence, expected.sequence);
  EXPECT_EQ(actual.startUptimeMs, expected.startUptimeMs);
  EXPECT_EQ(actual.startEpoch, expected.startEpoch);
  EXPECT_EQ(actual.last.uptimeMs, expected.last.uptimeMs);
  EXPECT_EQ(actual.last.epoch, expected.last.epoch);
  EXPECT_EQ(actual.last.internalFree, expected.last.internalFree);
  EXPECT_EQ(actual.last.internalLargest, expected.last.internalLargest);
  EXPECT_EQ(actual.last.internalLowest, expected.last.internalLowest);
  EXPECT_EQ(actual.last.dmaFree, expected.last.dmaFree);
  EXPECT_EQ(actual.last.dmaLargest, expected.last.dmaLargest);
  EXPECT_EQ(actual.last.psramFree, expected.last.psramFree);
  EXPECT_EQ(actual.last.psramLargest, expected.last.psramLargest);
  EXPECT_EQ(actual.last.fullAgeS, expected.last.fullAgeS);
  EXPECT_EQ(static_cast<unsigned>(actual.last.battery), static_cast<unsigned>(expected.last.battery));
  EXPECT_EQ(actual.last.sound, expected.last.sound);
  EXPECT_EQ(static_cast<unsigned>(actual.resetReason), static_cast<unsigned>(expected.resetReason));
}

BootSettle settle(const SessionRecord* rtc, const SessionRecord* card, const int reason = TASK_WDT) {
  return settleAtBoot(rtc, card, classifyBoot(rtc, card, reason, false));
}

std::string block(const BootFinding& finding) {
  char out[SESSION_BLOCK_BYTES];
  const size_t length = formatSessionBlock(finding, VERSION, out, sizeof(out));
  return std::string(out, length);
}

bool has(const std::string& text, const std::string_view line) { return text.find(line) != std::string::npos; }

const std::string GOLDEN_BLOCK =
    "\n--- Audio session ---\n"
    "CrossPoint version: 2.3.0-echo.1\n"
    "Reset reason: TASK_WDT\n"
    "Result: cut off, reported at boot\n"
    "Feature: Read Aloud, session 9, sound playing at the last sample\n"
    "Started: 61 s after boot (2026-12-06 09:30:00 UTC)\n"
    "Last sample: 3723 s after boot (2026-12-06 10:31:02 UTC), RTC copy\n"
    "Internal RAM: free 19999 B, largest 8180 B, lowest since boot 15000 B\n"
    "DMA RAM: free 30000 B, largest 8192 B read 840 s before the last sample\n"
    "PSRAM: free 4000000 B, largest 3900000 B read 840 s before the last sample\n"
    "Battery: 54%\n"
    "Page turner restart refused: no\n";

// A sample as the firmware takes it: memory figures only. A light sample still carries largest-block values;
// the recorder must ignore them.
MemorySample memoryAt(const uint32_t uptimeMs, const uint32_t dmaLargest = 8192,
                      const uint32_t psramLargest = 3900000) {
  MemorySample m;
  m.uptimeMs = uptimeMs;
  m.epoch = START_EPOCH + uptimeMs / 1000;
  m.internalFree = 20000;
  m.internalLargest = 9000;
  m.internalLowest = 15000;
  m.dmaFree = 30000;
  m.dmaLargest = dmaLargest;
  m.psramFree = 4000000;
  m.psramLargest = psramLargest;
  m.battery = 54;
  return m;
}

// A claim at nowMs whose full sample and both copies are stored.
void begin(SessionRecorder& rec, const AudioUser user, const uint32_t nowMs) {
  EXPECT_EQ(rec.holderChanged(user, nowMs, START_EPOCH).sample, Sample::Full);
  const Work stored = rec.sampled(memoryAt(nowMs), true);
  EXPECT_TRUE(stored.writeRtc);
  EXPECT_TRUE(stored.writeCard);
  rec.cardWritten(true, nowMs);
}

// Sound stops at fromMs; the pause is recorded once that held a second.
Work pauseAt(SessionRecorder& rec, const uint32_t fromMs) {
  EXPECT_EQ(rec.tick(fromMs, true, false).sample, Sample::None);
  EXPECT_EQ(rec.tick(fromMs + SESSION_EDGE_MS, true, false).sample, Sample::Light);
  return rec.sampled(memoryAt(fromMs + SESSION_EDGE_MS), false);
}

// --- Record codec ---

TEST(AudioSessionCoreCodec, RoundTripKeepsEveryField) {
  for (const SessionRecord& base : {distinctRecord(), maximumRecord()}) {
    for (const SessionState state : {SessionState::Ended, SessionState::Active, SessionState::Slept}) {
      for (const AudioUser user : {AudioUser::None, AudioUser::Audiobook, AudioUser::ReadAloud, AudioUser::ReadAlong}) {
        // An open state without a feature is invalid by design.
        if (state != SessionState::Ended && user == AudioUser::None) continue;
        for (const bool sound : {false, true}) {
          for (const bool refused : {false, true}) {
            SessionRecord r = base;
            r.state = state;
            r.user = user;
            r.last.sound = sound;
            r.turnerRestartRefused = refused;
            SCOPED_TRACE(::testing::Message()
                         << "state " << static_cast<int>(state) << " user " << static_cast<int>(user) << " sound "
                         << sound << " refused " << refused << " base sequence " << base.sequence);
            const Bytes bytes = encode(r);
            SessionRecord decoded;
            ASSERT_TRUE(decodeSession(bytes.b, sizeof(bytes.b), decoded));
            expectSameRecord(decoded, r);
          }
        }
      }
    }
  }
}

TEST(AudioSessionCoreCodec, GoldenBytesPinTheLayout) {
  // Computed with Python's struct.pack and zlib.crc32, not by the encoder.
  constexpr uint8_t GOLDEN[SESSION_RECORD_BYTES] = {
      0x41, 0x53, 0x52, 0x31, 0x01, 0x01, 0x02, 0x03,  // magic "ASR1", version, Active, ReadAloud, both flags
      0x0D, 0x0C, 0x0B, 0x0A, 0x14, 0x13, 0x12, 0x11,  // sequence, start uptime
      0x24, 0x23, 0x22, 0x21, 0x34, 0x33, 0x32, 0x31,  // start epoch, sample uptime
      0x44, 0x43, 0x42, 0x41, 0x54, 0x53, 0x52, 0x51,  // sample epoch, internal free
      0x64, 0x63, 0x62, 0x61, 0x74, 0x73, 0x72, 0x71,  // internal largest, internal lowest
      0x84, 0x83, 0x82, 0x81, 0x94, 0x93, 0x92, 0x91,  // DMA free, DMA largest
      0xA4, 0xA3, 0xA2, 0xA1, 0xB4, 0xB3, 0xB2, 0xB1,  // PSRAM free, PSRAM largest
      0xC5, 0x06, 0xD8, 0xD7, 0xA2, 0x24, 0x4A, 0x3A,  // battery, reset reason, full age, CRC-32
  };
  const Bytes bytes = encode(distinctRecord());
  for (size_t i = 0; i < SESSION_RECORD_BYTES; ++i) {
    EXPECT_EQ(static_cast<unsigned>(bytes.b[i]), static_cast<unsigned>(GOLDEN[i])) << "byte " << i;
  }
  SessionRecord decoded;
  ASSERT_TRUE(decodeSession(GOLDEN, sizeof(GOLDEN), decoded));
  expectSameRecord(decoded, distinctRecord());
}

TEST(AudioSessionCoreCodec, AnyFlippedBitIsRejected) {
  const Bytes valid = encode(distinctRecord());
  ASSERT_TRUE(decodes(valid));
  for (size_t bit = 0; bit < SESSION_RECORD_BYTES * 8; ++bit) {
    Bytes flipped = valid;
    flipped.b[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
    EXPECT_FALSE(decodes(flipped)) << "bit " << bit;
  }
}

TEST(AudioSessionCoreCodec, WrongMagicWithValidCrcIsRejected) {
  Bytes control = encode(distinctRecord());
  reseal(control);
  ASSERT_TRUE(decodes(control));
  for (size_t i = 0; i < 4; ++i) {
    Bytes bytes = encode(distinctRecord());
    bytes.b[i] ^= 0x01;
    reseal(bytes);
    EXPECT_FALSE(decodes(bytes)) << "magic byte " << i;
  }
}

TEST(AudioSessionCoreCodec, OtherVersionWithValidCrcIsRejected) {
  Bytes control = encode(distinctRecord());
  reseal(control);
  ASSERT_TRUE(decodes(control));
  for (const unsigned version : {0u, 2u, 255u}) {
    Bytes bytes = encode(distinctRecord());
    bytes.b[4] = static_cast<uint8_t>(version);
    reseal(bytes);
    EXPECT_FALSE(decodes(bytes)) << "version " << version;
  }
}

TEST(AudioSessionCoreCodec, ShortLengthIsRejected) {
  const Bytes bytes = encode(distinctRecord());
  SessionRecord out;
  EXPECT_FALSE(decodeSession(bytes.b, SESSION_RECORD_BYTES - 1, out));
  EXPECT_FALSE(decodeSession(nullptr, SESSION_RECORD_BYTES, out));
  EXPECT_TRUE(decodeSession(bytes.b, SESSION_RECORD_BYTES, out));
}

TEST(AudioSessionCoreCodec, OutOfRangeValuesAreRejected) {
  Bytes control = encode(distinctRecord());
  reseal(control);
  ASSERT_TRUE(decodes(control));
  {
    Bytes bytes = encode(distinctRecord());
    bytes.b[5] = 3;
    reseal(bytes);
    EXPECT_FALSE(decodes(bytes)) << "state 3";
  }
  {
    Bytes bytes = encode(distinctRecord());
    bytes.b[6] = 4;
    reseal(bytes);
    EXPECT_FALSE(decodes(bytes)) << "user 4";
  }
  for (unsigned bit = 2; bit < 8; ++bit) {
    Bytes bytes = encode(distinctRecord());
    bytes.b[7] = static_cast<uint8_t>(bytes.b[7] | (1u << bit));
    reseal(bytes);
    EXPECT_FALSE(decodes(bytes)) << "flag bit " << bit;
  }
}

TEST(AudioSessionCoreCodec, OpenStateNeedsAFeature) {
  SessionRecord r = distinctRecord();
  r.user = AudioUser::None;
  r.state = SessionState::Ended;
  EXPECT_TRUE(decodes(encode(r)));
  r.state = SessionState::Active;
  EXPECT_FALSE(decodes(encode(r)));
  r.state = SessionState::Slept;
  EXPECT_FALSE(decodes(encode(r)));
}

// --- Reset reasons ---

TEST(AudioSessionCoreReset, IdfReasonsMapAsDesigned) {
  struct Row {
    int reason;
    ResetKind withoutUsb;
    ResetKind withUsb;
  };
  const Row rows[] = {
      {UNKNOWN, ResetKind::Other, ResetKind::Flash},
      {POWERON, ResetKind::PowerOn, ResetKind::PowerOn},
      {EXT, ResetKind::Other, ResetKind::Other},
      {SW, ResetKind::Software, ResetKind::Software},
      {PANIC, ResetKind::Panic, ResetKind::Panic},
      {INT_WDT, ResetKind::Watchdog, ResetKind::Watchdog},
      {TASK_WDT, ResetKind::Watchdog, ResetKind::Watchdog},
      {WDT, ResetKind::Watchdog, ResetKind::Watchdog},
      {DEEPSLEEP, ResetKind::DeepSleep, ResetKind::DeepSleep},
      {BROWNOUT, ResetKind::Brownout, ResetKind::Brownout},
      {SDIO, ResetKind::Other, ResetKind::Other},
      {USB, ResetKind::Flash, ResetKind::Flash},
      {JTAG, ResetKind::Flash, ResetKind::Flash},
      {EFUSE, ResetKind::Other, ResetKind::Other},
      {PWR_GLITCH, ResetKind::Brownout, ResetKind::Brownout},
      {CPU_LOCKUP, ResetKind::Panic, ResetKind::Panic},
      {16, ResetKind::Other, ResetKind::Other},
      {255, ResetKind::Other, ResetKind::Other},
  };
  for (const Row& row : rows) {
    EXPECT_EQ(resetKindFromIdf(row.reason, false), row.withoutUsb) << "reason " << row.reason << " without USB";
    EXPECT_EQ(resetKindFromIdf(row.reason, true), row.withUsb) << "reason " << row.reason << " with USB";
  }
}

TEST(AudioSessionCoreReset, IdfResetNamesFollowTheEnum) {
  const char* const EXPECTED[] = {"UNKNOWN",  "POWERON", "EXT",        "SW",        "PANIC", "INT_WDT",
                                  "TASK_WDT", "WDT",     "DEEPSLEEP",  "BROWNOUT",  "SDIO",  "USB",
                                  "JTAG",     "EFUSE",   "PWR_GLITCH", "CPU_LOCKUP"};
  for (int reason = 0; reason < 16; ++reason) EXPECT_STREQ(idfResetName(reason), EXPECTED[reason]) << reason;
  EXPECT_STREQ(idfResetName(16), "OTHER");
  EXPECT_STREQ(idfResetName(255), "OTHER");
  EXPECT_STREQ(idfResetName(-1), "OTHER");
}

// --- Boot classification ---

TEST(AudioSessionCoreBoot, NoCopyIsNoSession) {
  for (const int reason : {UNKNOWN, POWERON, SW, PANIC, TASK_WDT, DEEPSLEEP, BROWNOUT}) {
    for (const bool usb : {false, true}) {
      EXPECT_EQ(classifyBoot(nullptr, nullptr, reason, usb).ending, Ending::NoSession)
          << "reason " << reason << " usb " << usb;
    }
  }
}

TEST(AudioSessionCoreBoot, EndedCopyIsNoSession) {
  // An end leaves the feature and the last sound flag in place; only the state says Ended.
  const SessionRecord ended = withState(openRecord(AudioUser::Audiobook, true, 7), SessionState::Ended);
  const SessionRecord active = openRecord(AudioUser::Audiobook, true, 9);
  EXPECT_EQ(classifyBoot(&ended, &active, PANIC, false).ending, Ending::NoSession);
  EXPECT_EQ(classifyBoot(nullptr, &ended, PANIC, false).ending, Ending::NoSession);
}

TEST(AudioSessionCoreBoot, RunningSessionIsCutOffByEveryOtherReset) {
  struct Row {
    int reason;
    bool usb;
    ResetKind kind;
  };
  const Row rows[] = {
      {PANIC, false, ResetKind::Panic},        {CPU_LOCKUP, false, ResetKind::Panic},
      {INT_WDT, false, ResetKind::Watchdog},   {TASK_WDT, false, ResetKind::Watchdog},
      {WDT, false, ResetKind::Watchdog},       {SW, false, ResetKind::Software},
      {BROWNOUT, false, ResetKind::Brownout},  {PWR_GLITCH, false, ResetKind::Brownout},
      {POWERON, false, ResetKind::PowerOn},    {DEEPSLEEP, false, ResetKind::DeepSleep},
      {DEEPSLEEP, true, ResetKind::DeepSleep}, {EXT, false, ResetKind::Other},
      {SDIO, false, ResetKind::Other},         {EFUSE, false, ResetKind::Other},
      {UNKNOWN, false, ResetKind::Other},
  };
  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  for (const Row& row : rows) {
    const BootFinding finding = classifyBoot(&rtc, nullptr, row.reason, row.usb);
    EXPECT_EQ(finding.ending, Ending::CutOff) << "reason " << row.reason << " usb " << row.usb;
    EXPECT_EQ(finding.reset, row.kind) << "reason " << row.reason;
    EXPECT_EQ(static_cast<int>(finding.reason), row.reason);
    EXPECT_FALSE(finding.fromCard);
  }
}

TEST(AudioSessionCoreBoot, FlashIsClean) {
  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  const std::pair<int, bool> flashes[] = {{UNKNOWN, true}, {USB, false}, {USB, true}, {JTAG, false}, {JTAG, true}};
  for (const auto& [reason, usb] : flashes) {
    const BootFinding finding = classifyBoot(&rtc, nullptr, reason, usb);
    EXPECT_EQ(finding.ending, Ending::Clean) << "reason " << reason << " usb " << usb;
    EXPECT_EQ(finding.reset, ResetKind::Flash) << "reason " << reason << " usb " << usb;
    EXPECT_EQ(classifyBoot(nullptr, &rtc, reason, usb).ending, Ending::Clean) << "card copy, reason " << reason;
  }
}

TEST(AudioSessionCoreBoot, SleptIsCleanWhateverTheReset) {
  const SessionRecord slept = withState(openRecord(AudioUser::Audiobook, true), SessionState::Slept);
  for (const int reason : {POWERON, DEEPSLEEP, PANIC}) {
    EXPECT_EQ(classifyBoot(&slept, nullptr, reason, false).ending, Ending::Clean) << "RTC copy, reason " << reason;
    EXPECT_EQ(classifyBoot(nullptr, &slept, reason, false).ending, Ending::Clean) << "card copy, reason " << reason;
  }
}

TEST(AudioSessionCoreBoot, PausedSessionIsIdle) {
  for (const AudioUser user : {AudioUser::Audiobook, AudioUser::ReadAloud, AudioUser::ReadAlong}) {
    const SessionRecord paused = openRecord(user, false);
    const SessionRecord playing = openRecord(user, true);
    EXPECT_EQ(classifyBoot(&paused, nullptr, PANIC, false).ending, Ending::Idle) << static_cast<int>(user);
    EXPECT_EQ(classifyBoot(&playing, nullptr, PANIC, false).ending, Ending::CutOff) << static_cast<int>(user);
  }
}

TEST(AudioSessionCoreBoot, CardServesWhenRtcIsLost) {
  const SessionRecord card = openRecord(AudioUser::ReadAlong, true, 4);
  const BootFinding finding = classifyBoot(nullptr, &card, POWERON, false);
  EXPECT_EQ(finding.ending, Ending::CutOff);
  EXPECT_EQ(finding.reset, ResetKind::PowerOn);
  EXPECT_TRUE(finding.fromCard);
  expectSameRecord(finding.record, card);
}

TEST(AudioSessionCoreBoot, ValidRtcWinsOverCard) {
  const SessionRecord ended7 = withState(openRecord(AudioUser::Audiobook, true, 7), SessionState::Ended);
  const SessionRecord active9 = openRecord(AudioUser::Audiobook, true, 9);
  EXPECT_EQ(classifyBoot(&ended7, &active9, TASK_WDT, false).ending, Ending::NoSession);

  const SessionRecord ended8 = withState(openRecord(AudioUser::Audiobook, true, 8), SessionState::Ended);
  const BootFinding finding = classifyBoot(&active9, &ended8, TASK_WDT, false);
  EXPECT_EQ(finding.ending, Ending::CutOff);
  EXPECT_EQ(finding.reset, ResetKind::Watchdog);
  EXPECT_FALSE(finding.fromCard);
  EXPECT_EQ(finding.record.sequence, 9u);

  const SessionRecord ended9 = withState(openRecord(AudioUser::Audiobook, true, 9), SessionState::Ended);
  EXPECT_EQ(classifyBoot(&ended9, &active9, TASK_WDT, false).ending, Ending::NoSession);
}

TEST(AudioSessionCoreBoot, StampedReasonWins) {
  SessionRecord stamped = openRecord(AudioUser::Audiobook, true);
  stamped.resetReason = TASK_WDT;
  const BootFinding fromStamp = classifyBoot(&stamped, nullptr, SW, false);
  EXPECT_EQ(fromStamp.ending, Ending::CutOff);
  EXPECT_EQ(fromStamp.reset, ResetKind::Watchdog);
  EXPECT_EQ(static_cast<int>(fromStamp.reason), TASK_WDT);

  const SessionRecord unstamped = openRecord(AudioUser::Audiobook, true);
  const BootFinding fromBoot = classifyBoot(&unstamped, nullptr, SW, false);
  EXPECT_EQ(fromBoot.reset, ResetKind::Software);
  EXPECT_EQ(static_cast<int>(fromBoot.reason), SW);

  // A settled record keeps an earlier boot's reason; it does not apply to this boot.
  const SessionRecord settled = withState(stamped, SessionState::Ended);
  const BootFinding later = classifyBoot(&settled, nullptr, SW, false);
  EXPECT_EQ(later.reset, ResetKind::Software);
  EXPECT_EQ(static_cast<int>(later.reason), SW);
}

// --- Boot settle ---

TEST(AudioSessionCoreSettle, SettleEndsTheChosenCopy) {
  for (const SessionState state : {SessionState::Active, SessionState::Slept}) {
    const SessionRecord rtc = withState(openRecord(AudioUser::ReadAloud, true, 9), state);
    const BootSettle settled = settle(&rtc, nullptr, TASK_WDT);
    SessionRecord expected = rtc;
    expected.state = SessionState::Ended;
    expected.resetReason = TASK_WDT;
    SCOPED_TRACE(::testing::Message() << "RTC state " << static_cast<int>(state));
    expectSameRecord(settled.record, expected);
  }
  const SessionRecord card = openRecord(AudioUser::Audiobook, true, 4);
  const BootSettle settled = settle(nullptr, &card, POWERON);
  SessionRecord expected = card;
  expected.state = SessionState::Ended;
  expected.resetReason = POWERON;
  SCOPED_TRACE("card copy");
  expectSameRecord(settled.record, expected);
}

TEST(AudioSessionCoreSettle, SettleRewritesCardOnlyWhenOpen) {
  const SessionRecord activeRtc = openRecord(AudioUser::ReadAloud, true, 9);
  const SessionRecord endedRtc = withState(openRecord(AudioUser::ReadAloud, true, 9), SessionState::Ended);
  const SessionRecord endedCard = withState(openRecord(AudioUser::ReadAloud, true, 8), SessionState::Ended);
  const SessionRecord activeCard = openRecord(AudioUser::ReadAloud, true, 9);
  const SessionRecord sleptCard = withState(openRecord(AudioUser::ReadAloud, true, 9), SessionState::Slept);
  EXPECT_FALSE(settle(&activeRtc, &endedCard).writeCard);
  EXPECT_TRUE(settle(&endedRtc, &activeCard).writeCard);
  EXPECT_TRUE(settle(nullptr, &sleptCard).writeCard);
  EXPECT_TRUE(settle(&endedRtc, &sleptCard).writeCard);
  EXPECT_FALSE(settle(&activeRtc, nullptr).writeCard);
}

TEST(AudioSessionCoreSettle, SettleKeepsTheLargerSequence) {
  const SessionRecord rtc7 = openRecord(AudioUser::Audiobook, true, 7);
  const SessionRecord card9 = withState(openRecord(AudioUser::Audiobook, true, 9), SessionState::Ended);
  EXPECT_EQ(settle(&rtc7, &card9).record.sequence, 9u);
  const SessionRecord rtc9 = openRecord(AudioUser::Audiobook, true, 9);
  const SessionRecord card7 = openRecord(AudioUser::Audiobook, true, 7);
  EXPECT_EQ(settle(&rtc9, &card7).record.sequence, 9u);
  const SessionRecord only4 = openRecord(AudioUser::Audiobook, true, 4);
  EXPECT_EQ(settle(&only4, nullptr).record.sequence, 4u);
  EXPECT_EQ(settle(nullptr, &only4).record.sequence, 4u);
}

// --- Restart screen ---

TEST(AudioSessionCoreScreen, NoScreenUnlessCutOff) {
  BootFinding finding;
  finding.reset = ResetKind::Panic;
  finding.reason = PANIC;
  finding.record = openRecord(AudioUser::Audiobook, true);
  for (const Ending ending : {Ending::Clean, Ending::Idle, Ending::NoSession}) {
    finding.ending = ending;
    EXPECT_FALSE(reportScreen(finding, false).show) << static_cast<int>(ending);
    EXPECT_FALSE(reportScreen(finding, true).show) << static_cast<int>(ending) << " after a panic";
  }
  finding.ending = Ending::CutOff;
  EXPECT_TRUE(reportScreen(finding, false).show);
  EXPECT_TRUE(reportScreen(finding, true).show);
}

TEST(AudioSessionCoreScreen, PanicBootKeepsCrashTitleAndReason) {
  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  const ReportScreen panic = reportScreen(classifyBoot(&rtc, nullptr, PANIC, false), true);
  EXPECT_EQ(panic.title, ReportTitle::SystemCrash);
  EXPECT_TRUE(panic.panicReason);
  // A watchdog reset with the panic hook's marker also boots as a panic.
  const BootFinding watchdog = classifyBoot(&rtc, nullptr, TASK_WDT, false);
  const ReportScreen marked = reportScreen(watchdog, true);
  EXPECT_EQ(marked.title, ReportTitle::SystemCrash);
  EXPECT_TRUE(marked.panicReason);
  const ReportScreen plain = reportScreen(watchdog, false);
  EXPECT_EQ(plain.title, ReportTitle::AudioStopped);
  EXPECT_FALSE(plain.panicReason);
}

TEST(AudioSessionCoreScreen, PowerLossShowsNoFigureAndNoBugRequest) {
  const SessionRecord copy = openRecord(AudioUser::ReadAloud, true);  // 19,999 B free
  for (const bool fromCard : {false, true}) {
    const BootFinding finding =
        fromCard ? classifyBoot(nullptr, &copy, POWERON, false) : classifyBoot(&copy, nullptr, POWERON, false);
    const ReportScreen screen = reportScreen(finding, false);
    EXPECT_TRUE(screen.show) << "from card " << fromCard;
    EXPECT_EQ(screen.sentence, ReportSentence::PowerLost) << "from card " << fromCard;
    EXPECT_EQ(screen.freeKb, 0u) << "from card " << fromCard;
    EXPECT_FALSE(screen.bugReport) << "from card " << fromCard;
  }
  EXPECT_TRUE(reportScreen(classifyBoot(&copy, nullptr, TASK_WDT, false), false).bugReport);
}

TEST(AudioSessionCoreScreen, CardCopyShowsNoFigure) {
  const SessionRecord card = openRecord(AudioUser::ReadAloud, true);  // 19,999 B free
  const ReportScreen screen = reportScreen(classifyBoot(nullptr, &card, TASK_WDT, false), false);
  EXPECT_TRUE(screen.show);
  EXPECT_EQ(screen.sentence, ReportSentence::Restart);
  EXPECT_EQ(screen.freeKb, 0u);
  EXPECT_TRUE(screen.bugReport);
}

TEST(AudioSessionCoreScreen, RtcCopyShowsWholeKilobytes) {
  const std::pair<uint32_t, uint32_t> rows[] = {{19999, 19}, {1023, 0}, {1024, 1}};
  for (const auto& [freeBytes, kilobytes] : rows) {
    SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
    rtc.last.internalFree = freeBytes;
    const ReportScreen screen = reportScreen(classifyBoot(&rtc, nullptr, TASK_WDT, false), false);
    EXPECT_EQ(screen.sentence, ReportSentence::RestartWithRam) << freeBytes;
    EXPECT_EQ(screen.freeKb, kilobytes) << freeBytes;
  }
}

TEST(AudioSessionCoreScreen, ResetWordsPerKind) {
  const std::pair<ResetKind, ResetWord> words[] = {
      {ResetKind::Panic, ResetWord::Crash},         {ResetKind::Watchdog, ResetWord::Watchdog},
      {ResetKind::Brownout, ResetWord::LowVoltage}, {ResetKind::Software, ResetWord::Firmware},
      {ResetKind::PowerOn, ResetWord::Unknown},     {ResetKind::DeepSleep, ResetWord::Unknown},
      {ResetKind::Flash, ResetWord::Unknown},       {ResetKind::Other, ResetWord::Unknown},
  };
  for (const auto& [kind, word] : words) EXPECT_EQ(resetWord(kind), word) << static_cast<int>(kind);

  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  const std::pair<int, ResetWord> screens[] = {{PANIC, ResetWord::Crash},
                                               {TASK_WDT, ResetWord::Watchdog},
                                               {BROWNOUT, ResetWord::LowVoltage},
                                               {SW, ResetWord::Firmware},
                                               {EXT, ResetWord::Unknown}};
  for (const auto& [reason, word] : screens) {
    EXPECT_EQ(reportScreen(classifyBoot(&rtc, nullptr, reason, false), false).word, word) << "reason " << reason;
  }
}

// --- Crash-report block ---

TEST(AudioSessionCoreBlock, BlockGoldenText) {
  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  const BootFinding finding = classifyBoot(&rtc, nullptr, TASK_WDT, false);
  char out[SESSION_BLOCK_BYTES];
  const size_t length = formatSessionBlock(finding, VERSION, out, sizeof(out));
  EXPECT_EQ(length, GOLDEN_BLOCK.size());
  EXPECT_EQ(std::string(out, length), GOLDEN_BLOCK);
}

TEST(AudioSessionCoreBlock, DateTextAtTheEndsOfTheEpochRange) {
  // Pads month, day, hour, minute and second to two digits, and covers the last 32-bit second.
  const std::pair<uint32_t, const char*> cases[] = {
      {1, "1970-01-01 00:00:01 UTC"}, {1767230705, "2026-01-01 01:25:05 UTC"}, {UINT32_MAX, "2106-02-07 06:28:15 UTC"}};
  for (const auto& [epoch, text] : cases) {
    char out[32];
    audiocore::session_detail::utcText(epoch, out);
    EXPECT_STREQ(out, text) << "epoch " << epoch;
  }
}

TEST(AudioSessionCoreBlock, BlockVariants) {
  {
    SCOPED_TRACE("clock not set");
    SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
    rtc.startEpoch = 0;
    rtc.last.epoch = 0;
    const std::string text = block(classifyBoot(&rtc, nullptr, TASK_WDT, false));
    EXPECT_TRUE(has(text, "Started: 61 s after boot (clock not set)\n")) << text;
    EXPECT_TRUE(has(text, "Last sample: 3723 s after boot (clock not set), RTC copy\n")) << text;
  }
  {
    SCOPED_TRACE("battery unknown");
    SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
    rtc.last.battery = 0xFF;
    const std::string text = block(classifyBoot(&rtc, nullptr, TASK_WDT, false));
    EXPECT_TRUE(has(text, "Battery: unknown\n")) << text;
    EXPECT_FALSE(has(text, "Battery: 255")) << text;
  }
  {
    SCOPED_TRACE("card copy");
    const SessionRecord card = openRecord(AudioUser::ReadAloud, true);
    const std::string text = block(classifyBoot(nullptr, &card, TASK_WDT, false));
    EXPECT_TRUE(has(text, "Last sample: 3723 s after boot (2026-12-06 10:31:02 UTC), card copy\n")) << text;
  }
  {
    SCOPED_TRACE("paused, beside a panic");
    const SessionRecord paused = openRecord(AudioUser::Audiobook, false);
    const BootFinding finding = classifyBoot(&paused, nullptr, PANIC, false);
    ASSERT_EQ(finding.ending, Ending::Idle);
    const std::string text = block(finding);
    EXPECT_TRUE(has(text, "Reset reason: PANIC\n")) << text;
    EXPECT_TRUE(has(text, "Result: paused, not reported\n")) << text;
    EXPECT_TRUE(has(text, "Feature: Audiobook, session 9, paused at the last sample\n")) << text;
  }
  {
    SCOPED_TRACE("page turner refused");
    SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
    rtc.turnerRestartRefused = true;
    const std::string text = block(classifyBoot(&rtc, nullptr, TASK_WDT, false));
    EXPECT_TRUE(has(text, "Page turner restart refused: yes\n")) << text;
  }
  {
    SCOPED_TRACE("book narration");
    const SessionRecord rtc = openRecord(AudioUser::ReadAlong, true);
    const std::string text = block(classifyBoot(&rtc, nullptr, TASK_WDT, false));
    EXPECT_TRUE(has(text, "Feature: Book narration, session 9, sound playing at the last sample\n")) << text;
  }
}

TEST(AudioSessionCoreBlock, BlockThatDoesNotFitGivesZero) {
  const SessionRecord rtc = openRecord(AudioUser::ReadAloud, true);
  const BootFinding finding = classifyBoot(&rtc, nullptr, TASK_WDT, false);
  const size_t length = GOLDEN_BLOCK.size();
  ASSERT_LT(length, SESSION_BLOCK_BYTES);
  char out[SESSION_BLOCK_BYTES + 1];
  // Every cap up to the text's own length leaves no room for the terminator.
  for (size_t cap = 0; cap <= length; ++cap) {
    std::memset(out, '#', sizeof(out));
    ASSERT_EQ(formatSessionBlock(finding, VERSION, out, cap), 0u) << "cap " << cap;
    ASSERT_EQ(out[cap], '#') << "cap " << cap;
  }
  std::memset(out, '#', sizeof(out));
  EXPECT_EQ(formatSessionBlock(finding, VERSION, out, length + 1), length);
  EXPECT_EQ(std::string(out, length), GOLDEN_BLOCK);
  EXPECT_EQ(out[length + 1], '#');
}

TEST(AudioSessionCoreBlock, BlockForCutOffAndForPausedOnlyBesideAPanic) {
  BootFinding finding;
  finding.ending = Ending::CutOff;
  EXPECT_TRUE(writesBlock(finding, false));
  EXPECT_TRUE(writesBlock(finding, true));
  finding.ending = Ending::Idle;
  EXPECT_FALSE(writesBlock(finding, false));
  EXPECT_TRUE(writesBlock(finding, true));
  for (const Ending ending : {Ending::Clean, Ending::NoSession}) {
    finding.ending = ending;
    EXPECT_FALSE(writesBlock(finding, false)) << static_cast<int>(ending);
    EXPECT_FALSE(writesBlock(finding, true)) << static_cast<int>(ending);
  }
}

TEST(AudioSessionCoreBlock, CrashFileStartsAgainOnlyAboveTheLimit) {
  EXPECT_FALSE(crashFileStartsAgain(0));
  EXPECT_FALSE(crashFileStartsAgain(65536));
  EXPECT_TRUE(crashFileStartsAgain(65537));
}

// --- Recorder ---

TEST(AudioSessionCoreRecorder, BeginTakesFullSampleThenWritesBothCopies) {
  SessionRecorder rec;
  // 500 ms after boot: inside the 2 s gap from the never-written card.
  const Work claim = rec.holderChanged(AudioUser::Audiobook, 500, START_EPOCH);
  EXPECT_EQ(claim.sample, Sample::Full);
  EXPECT_FALSE(claim.writeRtc);
  EXPECT_FALSE(claim.writeCard);
  EXPECT_EQ(rec.record().state, SessionState::Active);
  EXPECT_EQ(rec.record().user, AudioUser::Audiobook);
  EXPECT_EQ(rec.record().sequence, 1u);
  EXPECT_EQ(rec.record().startUptimeMs, 500u);
  EXPECT_EQ(rec.record().startEpoch, START_EPOCH);
  Work stored = rec.sampled(memoryAt(500), true);
  EXPECT_TRUE(stored.writeRtc);
  EXPECT_TRUE(stored.writeCard);
  rec.cardWritten(true, 500);

  // A switch 0 ms after that card write still stores both copies at once.
  EXPECT_EQ(rec.holderChanged(AudioUser::ReadAloud, 500, START_EPOCH).sample, Sample::Full);
  stored = rec.sampled(memoryAt(500), true);
  EXPECT_TRUE(stored.writeRtc);
  EXPECT_TRUE(stored.writeCard);
}

TEST(AudioSessionCoreRecorder, ClaimCountsAsAStart) {
  SessionRecorder rec;
  rec.holderChanged(AudioUser::Audiobook, 1000, START_EPOCH);
  EXPECT_TRUE(rec.record().last.sound);
  rec.sampled(memoryAt(1000), true);
  EXPECT_TRUE(rec.record().last.sound);
  // Reset before any tick: the RTC copy reads as a running session.
  const Bytes rtc = encode(rec.record());
  SessionRecord stored;
  ASSERT_TRUE(decodeSession(rtc.b, sizeof(rtc.b), stored));
  EXPECT_EQ(classifyBoot(&stored, nullptr, PANIC, false).ending, Ending::CutOff);
  // A start point's sample before the feature plays keeps the claim's sound.
  rec.sampled(memoryAt(1500), true);
  EXPECT_TRUE(rec.record().last.sound);
}

TEST(AudioSessionCoreRecorder, HeldPauseEndsTheClaimsSound) {
  SessionRecorder rec;
  rec.holderChanged(AudioUser::Audiobook, 1000, START_EPOCH);
  rec.sampled(memoryAt(1000), true);
  ASSERT_EQ(rec.requestSample().sample, Sample::Full);  // a start point
  rec.sampled(memoryAt(1200), true);
  ASSERT_TRUE(rec.record().last.sound);
  // The book stays paused: the pause holds a second, then the tick records it and asks for the sample.
  EXPECT_EQ(rec.tick(2000, true, false).sample, Sample::None);
  EXPECT_TRUE(rec.record().last.sound);
  EXPECT_EQ(rec.tick(3000, true, false).sample, Sample::Light);
  EXPECT_FALSE(rec.record().last.sound);
  EXPECT_TRUE(rec.sampled(memoryAt(3000), false).writeRtc);
  EXPECT_FALSE(rec.record().last.sound);
}

TEST(AudioSessionCoreRecorder, SamplesNeverChangeTheSoundFlag) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  MemorySample silent = memoryAt(2000);
  silent.sound = false;
  rec.sampled(silent, true);
  EXPECT_TRUE(rec.record().last.sound);

  pauseAt(rec, 5000);
  ASSERT_FALSE(rec.record().last.sound);
  MemorySample loud = memoryAt(7000);
  loud.sound = true;
  rec.sampled(loud, true);
  EXPECT_FALSE(rec.record().last.sound);
  rec.sampled(loud, false);
  EXPECT_FALSE(rec.record().last.sound);
}

TEST(AudioSessionCoreRecorder, BeginWithCardBusyWritesOnFirstFreeTick) {
  SessionRecorder rec;
  rec.tick(500, false, false);
  rec.holderChanged(AudioUser::Audiobook, 1000, START_EPOCH);
  const Work stored = rec.sampled(memoryAt(1000), true);
  EXPECT_TRUE(stored.writeRtc);
  EXPECT_FALSE(stored.writeCard);
  EXPECT_FALSE(rec.tick(1100, false, true).writeCard);
  EXPECT_TRUE(rec.tick(1200, true, true).writeCard);
  rec.cardWritten(true, 1200);
  EXPECT_FALSE(rec.tick(1300, true, true).writeCard);
}

TEST(AudioSessionCoreRecorder, LightSampleEveryTenSecondsWhileSoundPlays) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  Work work = rec.tick(1000 + 9999, true, true);
  EXPECT_EQ(work.sample, Sample::None);
  EXPECT_FALSE(work.writeCard);
  EXPECT_EQ(rec.tick(1000 + 10000, true, true).sample, Sample::Light);
  work = rec.sampled(memoryAt(11000), false);
  EXPECT_TRUE(work.writeRtc);
  EXPECT_FALSE(work.writeCard);
  EXPECT_EQ(rec.tick(11000 + 9999, true, true).sample, Sample::None);
  EXPECT_EQ(rec.tick(11000 + 10000, true, true).sample, Sample::Light);
}

TEST(AudioSessionCoreRecorder, NoPeriodicSampleWhilePaused) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  const Work edge = pauseAt(rec, 5000);
  EXPECT_TRUE(edge.writeRtc);
  ASSERT_TRUE(edge.writeCard);
  rec.cardWritten(true, 6000);
  for (uint32_t t = 6100; t <= 6000 + 600000; t += 100) {
    const Work work = rec.tick(t, true, false);
    ASSERT_EQ(work.sample, Sample::None) << "at " << t;
    ASSERT_FALSE(work.writeCard) << "at " << t;
  }
}

TEST(AudioSessionCoreRecorder, PauseRecordedOnceItHeldASecond) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  EXPECT_EQ(rec.tick(5000, true, false).sample, Sample::None);
  // A start point's sample inside the second does not start the hold again.
  ASSERT_EQ(rec.requestSample().sample, Sample::Full);
  rec.sampled(memoryAt(5500), true);
  EXPECT_EQ(rec.tick(5000 + 999, true, false).sample, Sample::None);
  EXPECT_TRUE(rec.record().last.sound);
  EXPECT_EQ(rec.tick(5000 + 1000, true, false).sample, Sample::Light);
  EXPECT_FALSE(rec.record().last.sound);
  rec.sampled(memoryAt(6000), false);

  // Play on the next pass, then a pause: it holds a full second again.
  EXPECT_EQ(rec.tick(6010, true, true).sample, Sample::Light);
  rec.sampled(memoryAt(6010), false);
  EXPECT_EQ(rec.tick(7000, true, false).sample, Sample::None);
  EXPECT_EQ(rec.tick(7000 + 999, true, false).sample, Sample::None);
  EXPECT_EQ(rec.tick(7000 + 1000, true, false).sample, Sample::Light);
}

TEST(AudioSessionCoreRecorder, GapUnderASecondWritesNothing) {
  SessionRecorder rec;
  begin(rec, AudioUser::ReadAloud, 1000);
  EXPECT_EQ(rec.tick(5000, true, false).sample, Sample::None);
  Work work = rec.tick(5600, true, true);
  EXPECT_EQ(work.sample, Sample::None);
  EXPECT_FALSE(work.writeRtc);
  EXPECT_FALSE(work.writeCard);
  EXPECT_TRUE(rec.record().last.sound);
  // The next pause holds a full second again.
  EXPECT_EQ(rec.tick(6000, true, false).sample, Sample::None);
  EXPECT_EQ(rec.tick(6000 + 999, true, false).sample, Sample::None);
  EXPECT_EQ(rec.tick(6000 + 1000, true, false).sample, Sample::Light);
}

TEST(AudioSessionCoreRecorder, PausedSessionPlayThenResetIsCutOff) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  ASSERT_TRUE(pauseAt(rec, 5000).writeRtc);
  Bytes rtc = encode(rec.record());
  SessionRecord stored;
  ASSERT_TRUE(decodeSession(rtc.b, sizeof(rtc.b), stored));
  EXPECT_EQ(classifyBoot(&stored, nullptr, TASK_WDT, false).ending, Ending::Idle);

  // Play on the session that holds the speaker: no claim, so the first tick after it records the sound.
  const Work play = rec.tick(20000, true, true);
  EXPECT_EQ(play.sample, Sample::Light);
  EXPECT_TRUE(rec.record().last.sound);
  EXPECT_TRUE(rec.sampled(memoryAt(20000), false).writeRtc);
  // A reset 10 ms later finds the RTC copy that pass wrote.
  rtc = encode(rec.record());
  ASSERT_TRUE(decodeSession(rtc.b, sizeof(rtc.b), stored));
  EXPECT_EQ(classifyBoot(&stored, nullptr, TASK_WDT, false).ending, Ending::CutOff);
  EXPECT_EQ(classifyBoot(&stored, nullptr, BROWNOUT, false).ending, Ending::CutOff);
}

TEST(AudioSessionCoreRecorder, EdgeCardWritesAreTwoSecondsApart) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  // Pause edge sampled 1 s after the claim's card write: the card waits for the 2 s gap.
  Work edge = pauseAt(rec, 1000);
  EXPECT_TRUE(edge.writeRtc);
  EXPECT_FALSE(edge.writeCard);
  EXPECT_FALSE(rec.tick(2999, true, false).writeCard);
  EXPECT_TRUE(rec.tick(3000, true, false).writeCard);
  rec.cardWritten(true, 3000);

  // Play edge, recorded at once: the card waits for the same gap.
  EXPECT_EQ(rec.tick(3500, true, true).sample, Sample::Light);
  edge = rec.sampled(memoryAt(3500), false);
  EXPECT_TRUE(edge.writeRtc);
  EXPECT_FALSE(edge.writeCard);
  EXPECT_FALSE(rec.tick(4999, true, true).writeCard);
  EXPECT_TRUE(rec.tick(5000, true, true).writeCard);
}

TEST(AudioSessionCoreRecorder, CardEveryMinuteOnlyWhileSoundPlays) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  for (uint32_t t = 11000; t <= 61000; t += 10000) {
    ASSERT_EQ(rec.tick(t, true, true).sample, Sample::Light) << "at " << t;
    const Work work = rec.sampled(memoryAt(t), false);
    EXPECT_TRUE(work.writeRtc) << "at " << t;
    EXPECT_EQ(work.writeCard, t == 61000) << "at " << t;
  }
  rec.cardWritten(true, 61000);

  const Work edge = pauseAt(rec, 62000);
  ASSERT_TRUE(edge.writeCard);
  rec.cardWritten(true, 63000);
  for (uint32_t t = 63500; t <= 183000; t += 500) ASSERT_FALSE(rec.tick(t, true, false).writeCard) << "at " << t;
  // A start point's full sample two minutes after the last card write, while paused: RTC only.
  ASSERT_EQ(rec.requestSample().sample, Sample::Full);
  const Work paused = rec.sampled(memoryAt(183000), true);
  EXPECT_TRUE(paused.writeRtc);
  EXPECT_FALSE(paused.writeCard);
}

TEST(AudioSessionCoreRecorder, LightSampleKeepsFullLargestAndAge) {
  SessionRecorder rec;
  rec.holderChanged(AudioUser::Audiobook, 1000, START_EPOCH);
  rec.sampled(memoryAt(1000, 8192, 777777), true);
  EXPECT_EQ(rec.record().last.fullAgeS, 0u);

  ASSERT_EQ(rec.tick(1000 + 840000, true, true).sample, Sample::Light);
  MemorySample light = memoryAt(1000 + 840000, 1, 2);
  light.dmaFree = 12345;
  rec.sampled(light, false);
  EXPECT_EQ(rec.record().last.dmaLargest, 8192u);
  EXPECT_EQ(rec.record().last.psramLargest, 777777u);
  EXPECT_EQ(rec.record().last.dmaFree, 12345u);
  EXPECT_EQ(rec.record().last.fullAgeS, 840u);

  // 65,536 s after the full sample: the age caps.
  ASSERT_EQ(rec.tick(1000 + 65536000, true, true).sample, Sample::Light);
  rec.sampled(memoryAt(1000 + 65536000, 1, 2), false);
  EXPECT_EQ(rec.record().last.fullAgeS, 0xFFFFu);
  EXPECT_EQ(rec.record().last.dmaLargest, 8192u);

  ASSERT_EQ(rec.requestSample().sample, Sample::Full);
  rec.sampled(memoryAt(1000 + 65537000, 4096, 5000), true);
  EXPECT_EQ(rec.record().last.fullAgeS, 0u);
  EXPECT_EQ(rec.record().last.dmaLargest, 4096u);
  EXPECT_EQ(rec.record().last.psramLargest, 5000u);
}

TEST(AudioSessionCoreRecorder, EndWritesCardOnlyWhenItMayHoldOpen) {
  {
    SCOPED_TRACE("claim written to the card");
    SessionRecorder rec;
    begin(rec, AudioUser::Audiobook, 1000);
    const Work end = rec.holderChanged(AudioUser::None, 5000, START_EPOCH);
    EXPECT_EQ(rec.record().state, SessionState::Ended);
    EXPECT_TRUE(end.writeRtc);
    EXPECT_TRUE(end.writeCard);
  }
  {
    SCOPED_TRACE("claim never written");
    SessionRecorder rec;
    rec.tick(500, false, false);
    rec.holderChanged(AudioUser::Audiobook, 1000, START_EPOCH);
    EXPECT_FALSE(rec.sampled(memoryAt(1000), true).writeCard);
    const Work end = rec.holderChanged(AudioUser::None, 1500, START_EPOCH);
    EXPECT_EQ(rec.record().state, SessionState::Ended);
    EXPECT_TRUE(end.writeRtc);
    EXPECT_FALSE(end.writeCard);
    for (uint32_t t = 2000; t <= 70000; t += 500) ASSERT_FALSE(rec.tick(t, true, false).writeCard) << "at " << t;
  }
}

TEST(AudioSessionCoreRecorder, SkippedEndIsWrittenOnFirstFreeTick) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  rec.tick(2000, false, true);
  const Work end = rec.holderChanged(AudioUser::None, 2500, START_EPOCH);
  EXPECT_TRUE(end.writeRtc);
  EXPECT_FALSE(end.writeCard);
  EXPECT_FALSE(rec.tick(3000, false, false).writeCard);
  EXPECT_TRUE(rec.tick(3100, true, false).writeCard);
  rec.cardWritten(true, 3100);
  EXPECT_FALSE(rec.tick(3200, true, false).writeCard);
}

TEST(AudioSessionCoreRecorder, FailedCardWriteRetriesAfterAMinute) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  ASSERT_TRUE(rec.holderChanged(AudioUser::None, 2000, START_EPOCH).writeCard);
  rec.cardWritten(false, 2000);
  for (uint32_t t = 2000; t < 62000; t += 500) ASSERT_FALSE(rec.tick(t, true, false).writeCard) << "at " << t;
  EXPECT_FALSE(rec.tick(2000 + 59999, true, false).writeCard);
  EXPECT_TRUE(rec.tick(2000 + 60000, true, false).writeCard);
  rec.cardWritten(true, 62000);
  EXPECT_FALSE(rec.tick(62500, true, false).writeCard);
}

TEST(AudioSessionCoreRecorder, ResumeWithOpenCardWritesOnFirstFreeTick) {
  SessionRecorder rec;
  rec.resume(7, true);
  // Uptimes past the 2 s gap that applies from boot.
  EXPECT_FALSE(rec.tick(3000, false, false).writeCard);
  const Work work = rec.tick(3100, true, false);
  EXPECT_TRUE(work.writeCard);
  EXPECT_EQ(work.sample, Sample::None);
  EXPECT_EQ(rec.record().state, SessionState::Ended);
  EXPECT_EQ(rec.record().sequence, 7u);
  rec.cardWritten(true, 3100);
  EXPECT_FALSE(rec.tick(3200, true, false).writeCard);
}

TEST(AudioSessionCoreRecorder, ResumeKeepsASessionBegunEarlier) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  rec.resume(9, true);
  EXPECT_EQ(rec.record().state, SessionState::Active);
  EXPECT_EQ(rec.record().user, AudioUser::Audiobook);
  EXPECT_EQ(rec.record().sequence, 1u);
  EXPECT_EQ(rec.record().startUptimeMs, 1000u);

  // A recorder with no session takes the larger sequence for its next one.
  SessionRecorder fresh;
  fresh.resume(9, false);
  EXPECT_EQ(fresh.record().sequence, 9u);
  fresh.resume(3, false);
  EXPECT_EQ(fresh.record().sequence, 9u);
  fresh.holderChanged(AudioUser::ReadAloud, 2000, START_EPOCH);
  EXPECT_EQ(fresh.record().sequence, 10u);
}

TEST(AudioSessionCoreRecorder, SwitchStartsNextSequence) {
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, 1000);
  const Work claim = rec.holderChanged(AudioUser::ReadAloud, 5000, START_EPOCH + 4);
  EXPECT_EQ(claim.sample, Sample::Full);
  EXPECT_EQ(rec.record().state, SessionState::Active);
  EXPECT_EQ(rec.record().user, AudioUser::ReadAloud);
  EXPECT_EQ(rec.record().sequence, 2u);
  EXPECT_EQ(rec.record().startUptimeMs, 5000u);
  EXPECT_EQ(rec.record().startEpoch, START_EPOCH + 4);
  const Work stored = rec.sampled(memoryAt(5000), true);
  EXPECT_TRUE(stored.writeRtc);
  EXPECT_TRUE(stored.writeCard);
}

TEST(AudioSessionCoreRecorder, TurnerFlagOnlyWhileActiveAndClearedByTheNextSession) {
  SessionRecorder rec;
  EXPECT_FALSE(rec.turnerRestartRefused().writeRtc);
  EXPECT_FALSE(rec.record().turnerRestartRefused);

  begin(rec, AudioUser::Audiobook, 1000);
  const Work refused = rec.turnerRestartRefused();
  EXPECT_TRUE(refused.writeRtc);
  EXPECT_FALSE(refused.writeCard);
  EXPECT_TRUE(rec.record().turnerRestartRefused);

  rec.holderChanged(AudioUser::None, 2000, START_EPOCH);
  EXPECT_FALSE(rec.turnerRestartRefused().writeRtc);
  rec.holderChanged(AudioUser::ReadAloud, 3000, START_EPOCH);
  EXPECT_FALSE(rec.record().turnerRestartRefused);
}

TEST(AudioSessionCoreRecorder, BeforeSleepMarksSleptWhenAHolderRemains) {
  {
    SCOPED_TRACE("holder remains");
    SessionRecorder rec;
    begin(rec, AudioUser::ReadAloud, 1000);
    const Work sleep = rec.beforeSleep(AudioUser::ReadAloud);
    EXPECT_EQ(rec.record().state, SessionState::Slept);
    EXPECT_TRUE(sleep.writeRtc);
    EXPECT_TRUE(sleep.writeCard);
    // The power-on after a battery sleep reads it as clean.
    const Bytes card = encode(rec.record());
    SessionRecord stored;
    ASSERT_TRUE(decodeSession(card.b, sizeof(card.b), stored));
    EXPECT_EQ(classifyBoot(nullptr, &stored, POWERON, false).ending, Ending::Clean);
  }
  {
    SCOPED_TRACE("no holder");
    SessionRecorder rec;
    begin(rec, AudioUser::Audiobook, 1000);
    const Work sleep = rec.beforeSleep(AudioUser::None);
    EXPECT_EQ(rec.record().state, SessionState::Ended);
    EXPECT_TRUE(sleep.writeRtc);
    EXPECT_TRUE(sleep.writeCard);
  }
}

TEST(AudioSessionCoreRecorder, BeforeSleepWritesAPendingCardDespiteBusyAndDelay) {
  {
    SCOPED_TRACE("open session");
    SessionRecorder rec;
    rec.holderChanged(AudioUser::ReadAloud, 1000, START_EPOCH);
    ASSERT_TRUE(rec.sampled(memoryAt(1000), true).writeCard);
    rec.cardWritten(false, 1000);
    rec.tick(1500, false, true);
    const Work sleep = rec.beforeSleep(AudioUser::ReadAloud);
    EXPECT_TRUE(sleep.writeRtc);
    EXPECT_TRUE(sleep.writeCard);
  }
  {
    SCOPED_TRACE("ended session");
    SessionRecorder rec;
    begin(rec, AudioUser::Audiobook, 1000);
    ASSERT_TRUE(rec.holderChanged(AudioUser::None, 2000, START_EPOCH).writeCard);
    rec.cardWritten(false, 2000);
    rec.tick(2500, false, false);
    const Work sleep = rec.beforeSleep(AudioUser::None);
    EXPECT_FALSE(sleep.writeRtc);
    EXPECT_TRUE(sleep.writeCard);
  }
}

TEST(AudioSessionCoreRecorder, IdleDoesNothing) {
  {
    SCOPED_TRACE("no session since boot");
    SessionRecorder rec;
    rec.resume(5, false);
    for (uint32_t t = 0; t <= 600000; t += 250) {
      const Work work = rec.tick(t, true, (t / 250) % 2 == 0);
      ASSERT_EQ(work.sample, Sample::None) << "at " << t;
      ASSERT_FALSE(work.writeRtc) << "at " << t;
      ASSERT_FALSE(work.writeCard) << "at " << t;
    }
    EXPECT_EQ(rec.requestSample().sample, Sample::None);
    const Work sleep = rec.beforeSleep(AudioUser::None);
    EXPECT_FALSE(sleep.writeRtc);
    EXPECT_FALSE(sleep.writeCard);
  }
  {
    SCOPED_TRACE("after a session whose end reached the card");
    SessionRecorder rec;
    begin(rec, AudioUser::Audiobook, 1000);
    ASSERT_TRUE(rec.holderChanged(AudioUser::None, 2000, START_EPOCH).writeCard);
    rec.cardWritten(true, 2000);
    for (uint32_t t = 2000; t <= 600000; t += 250) {
      const Work work = rec.tick(t, true, false);
      ASSERT_EQ(work.sample, Sample::None) << "at " << t;
      ASSERT_FALSE(work.writeRtc) << "at " << t;
      ASSERT_FALSE(work.writeCard) << "at " << t;
    }
  }
}

TEST(AudioSessionCoreRecorder, MillisWrapStillSamples) {
  constexpr uint32_t START = UINT32_MAX - 5000;
  SessionRecorder rec;
  begin(rec, AudioUser::Audiobook, START);
  EXPECT_EQ(rec.tick(START + 1000u, true, true).sample, Sample::None);  // before the wrap
  EXPECT_EQ(rec.tick(START + 9999u, true, true).sample, Sample::None);  // after it
  ASSERT_EQ(rec.tick(START + 10000u, true, true).sample, Sample::Light);
  Work work = rec.sampled(memoryAt(START + 10000u), false);
  EXPECT_TRUE(work.writeRtc);
  EXPECT_FALSE(work.writeCard);
  EXPECT_EQ(rec.record().last.fullAgeS, 10u);
  // The card refresh a minute after the claim's write, across the wrap.
  for (uint32_t s = 20000; s <= 60000; s += 10000) {
    ASSERT_EQ(rec.tick(START + s, true, true).sample, Sample::Light) << s;
    work = rec.sampled(memoryAt(START + s), false);
    EXPECT_EQ(work.writeCard, s == 60000) << s;
  }
}

// --- What counts as running ---

TEST(AudioSessionCoreRuns, SessionRunsTable) {
  EXPECT_FALSE(sessionRuns(AudioUser::None, false));
  EXPECT_FALSE(sessionRuns(AudioUser::None, true));
  for (const AudioUser user : {AudioUser::Audiobook, AudioUser::ReadAloud, AudioUser::ReadAlong}) {
    EXPECT_TRUE(sessionRuns(user, true)) << static_cast<int>(user);
    EXPECT_FALSE(sessionRuns(user, false)) << static_cast<int>(user);
  }
}

}  // namespace

}  // namespace audiocore
