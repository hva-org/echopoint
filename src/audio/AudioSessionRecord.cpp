#include "AudioSessionRecord.h"

#if CROSSPOINT_AUDIOBOOK

#include <Arduino.h>
#include <BlePageTurner.h>
#include <HalGPIO.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <I18n.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "audio/AudioOwner.h"

#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
#include <BoardConfig.h>
#include <HalDisplay.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#if CROSSPOINT_SD_LOG
#include "util/SdDebugLog.h"
#endif
#endif

static_assert(ESP_RST_UNKNOWN == 0 && ESP_RST_POWERON == 1 && ESP_RST_EXT == 2 && ESP_RST_SW == 3 &&
                  ESP_RST_PANIC == 4 && ESP_RST_INT_WDT == 5 && ESP_RST_TASK_WDT == 6 && ESP_RST_WDT == 7 &&
                  ESP_RST_DEEPSLEEP == 8 && ESP_RST_BROWNOUT == 9 && ESP_RST_SDIO == 10 && ESP_RST_USB == 11 &&
                  ESP_RST_JTAG == 12 && ESP_RST_EFUSE == 13 && ESP_RST_PWR_GLITCH == 14 && ESP_RST_CPU_LOCKUP == 15,
              "resetKindFromIdf() and idfResetName() number the reset reasons this way");

// Outlives restarts, panics and watchdogs; a power cut leaves garbage, which the CRC rejects.
RTC_NOINIT_ATTR uint8_t audioSessionRtc[audiocore::SESSION_RECORD_BYTES];

namespace audiobook {
namespace {

using audiocore::AudioUser;
using audiocore::SessionRecorder;

constexpr char SESSION_FILE[] = "/.crosspoint/audio_session.bin";
constexpr char CRASH_REPORT[] = "/crash_report.txt";
// A gauge read goes over I2C on the main loop; the record needs no fresher figure.
constexpr uint32_t BATTERY_READ_MS = 60000;

SessionRecorder recorder;
int bootReason = audiocore::SESSION_NO_RESET;
bool rtcValid = false;
audiocore::SessionRecord rtcAtReset;
// The RTC log lines of a reset that was not a panic, kept from HalSystem::begin() until the boot report.
HalMemory::PsramBuffer lastLogs;
size_t lastLogsBytes = 0;
audiocore::BootFinding finding;
audiocore::ReportScreen screen;
uint8_t battery = 0xFF;  // 0xFF: not read yet
uint32_t batteryAtMs = 0;
uint16_t cardWrites = 0;  // this session
uint16_t samples = 0;     // this session
uint32_t cardLongestMs = 0;
uint32_t sampleLongestUs = 0;
bool reportSaved = false;  // this boot's block reached crash_report.txt

uint32_t epochNow() {
  const int64_t now = trustedtime::trustedNow();
  return now > 0 && now <= static_cast<int64_t>(UINT32_MAX) ? static_cast<uint32_t>(now) : 0;
}

uint8_t batteryNow(const uint32_t nowMs) {
  if (battery == 0xFF || nowMs - batteryAtMs >= BATTERY_READ_MS) {
    battery = static_cast<uint8_t>(std::min<uint16_t>(powerManager.getBatteryPercentage(), 100));
    batteryAtMs = nowMs;
  }
  return battery;
}

audiocore::MemorySample takeSample(const uint32_t nowMs, const bool full) {
  audiocore::MemorySample sample;
  sample.uptimeMs = nowMs;
  sample.epoch = epochNow();
  sample.battery = batteryNow(nowMs);
  // Only the heap reads are timed. Free and lowest sizes walk nothing; each largest block walks its heap
  // with that heap's lock held.
  const int64_t startUs = esp_timer_get_time();
  sample.internalFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  sample.internalLowest = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  sample.dmaFree = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  sample.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  sample.internalLargest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  if (full) {
    sample.dmaLargest = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    sample.psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  }
  const uint32_t tookUs = static_cast<uint32_t>(esp_timer_get_time() - startUs);
  samples++;
  if (tookUs > sampleLongestUs) {
    sampleLongestUs = tookUs;
    LOG_INF("ASR", "Sample took %lu us, the longest this boot", static_cast<unsigned long>(tookUs));
  }
  return sample;
}

void storeRtc(const audiocore::SessionRecord& record) {
  uint8_t bytes[audiocore::SESSION_RECORD_BYTES];
  audiocore::encodeSession(record, bytes);
  // The checksum goes last: a reset part-way leaves a copy that fails it.
  memcpy(audioSessionRtc, bytes, audiocore::SESSION_CRC_OFFSET);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  memcpy(audioSessionRtc + audiocore::SESSION_CRC_OFFSET, bytes + audiocore::SESSION_CRC_OFFSET,
         audiocore::SESSION_RECORD_BYTES - audiocore::SESSION_CRC_OFFSET);
}

bool storeCard(const audiocore::SessionRecord& record) {
  uint8_t bytes[audiocore::SESSION_RECORD_BYTES];
  audiocore::encodeSession(record, bytes);
  // In place: after the first write the file keeps its cluster and its directory entry.
  HalFile file = Storage.open(SESSION_FILE, O_RDWR | O_CREAT);
  bool ok = static_cast<bool>(file);
  if (ok && file.fileSize() > sizeof(bytes)) ok = file.truncate(sizeof(bytes));
  ok = ok && file.seekSet(0) && file.write(bytes, sizeof(bytes)) == sizeof(bytes);
  if (file) ok = file.close() && ok;
  if (!ok) LOG_ERR("ASR", "Card copy not written");
  return ok;
}

bool readCard(audiocore::SessionRecord& out) {
  HalFile file = Storage.open(SESSION_FILE, O_RDONLY);
  if (!file) return false;  // no session since the card was formatted
  uint8_t bytes[audiocore::SESSION_RECORD_BYTES];
  const int read = file.read(bytes, sizeof(bytes));
  file.close();
  return read == static_cast<int>(sizeof(bytes)) && audiocore::decodeSession(bytes, sizeof(bytes), out);
}

// The page-turner radio beside each sample. Starting and stopping are named apart: the stack holds memory
// then while `running` is false. status() reads the internal heap's largest block once while the radio runs;
// only debug builds call it, since LOG_DBG drops its arguments.
[[maybe_unused]] const char* radioWord() {
  const bleturner::Status radio = bleturner::status();
  if (radio.starting) return "starting";
  if (radio.stopping) return "stopping";
  return radio.connected ? "linked" : radio.running ? "up" : "down";
}

// Lowest free sizes since boot; called only inside LOG_DBG arguments, so release builds skip them.
[[maybe_unused]] size_t dmaLow() { return heap_caps_get_minimum_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL); }
[[maybe_unused]] size_t psramLow() { return heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM); }

// Debug builds: every sample, for memory budgeting. "boot low" is the lowest free size since boot, summed per
// heap region, so it can include the book open. A light sample keeps the DMA and PSRAM largest blocks of the
// last full one, so they are printed on full samples only.
void logSample(const bool full) {
  [[maybe_unused]] const audiocore::MemorySample& m = recorder.record().last;
  if (full) {
    LOG_DBG("ASR",
            "Mem %s full, radio %s: int free %lu largest %lu boot low %lu; DMA free %lu largest %lu boot low %u; "
            "PSRAM free %lu largest %lu boot low %u B",
            audiocore::featureName(recorder.record().user), radioWord(), static_cast<unsigned long>(m.internalFree),
            static_cast<unsigned long>(m.internalLargest), static_cast<unsigned long>(m.internalLowest),
            static_cast<unsigned long>(m.dmaFree), static_cast<unsigned long>(m.dmaLargest),
            static_cast<unsigned>(dmaLow()), static_cast<unsigned long>(m.psramFree),
            static_cast<unsigned long>(m.psramLargest), static_cast<unsigned>(psramLow()));
    return;
  }
  LOG_DBG("ASR",
          "Mem %s light, radio %s: int free %lu largest %lu boot low %lu; DMA free %lu boot low %u; PSRAM free %lu "
          "boot low %u B",
          audiocore::featureName(recorder.record().user), radioWord(), static_cast<unsigned long>(m.internalFree),
          static_cast<unsigned long>(m.internalLargest), static_cast<unsigned long>(m.internalLowest),
          static_cast<unsigned long>(m.dmaFree), static_cast<unsigned>(dmaLow()),
          static_cast<unsigned long>(m.psramFree), static_cast<unsigned>(psramLow()));
}

void perform(SessionRecorder::Work work, const uint32_t nowMs) {
  if (work.sample != SessionRecorder::Sample::None) {
    const bool full = work.sample == SessionRecorder::Sample::Full;
    work = recorder.sampled(takeSample(nowMs, full), full);
    logSample(full);
  }
  if (work.writeRtc) storeRtc(recorder.record());
  if (!work.writeCard) return;
  const uint32_t startMs = millis();
  const bool ok = storeCard(recorder.record());
  const uint32_t endMs = millis();
  cardWrites++;
  if (endMs - startMs > cardLongestMs) {
    cardLongestMs = endMs - startMs;
    LOG_INF("ASR", "Card write took %lu ms, the longest this boot", static_cast<unsigned long>(cardLongestMs));
  }
  recorder.cardWritten(ok, endMs);
}

const char* featureLabel(const AudioUser user) {
  switch (user) {
    case AudioUser::Audiobook:
      return tr(STR_AUDIOBOOK_NAME_AUDIOBOOK);
    case AudioUser::ReadAloud:
      return tr(STR_AUDIOBOOK_NAME_READ_ALOUD);
    case AudioUser::ReadAlong:
      return tr(STR_AUDIOBOOK_NAME_NARRATION);
    case AudioUser::None:
      break;
  }
  return "";
}

const char* resetLabel(const audiocore::ResetWord word) {
  switch (word) {
    case audiocore::ResetWord::Crash:
      return tr(STR_AUDIOBOOK_RESET_CRASH);
    case audiocore::ResetWord::Watchdog:
      return tr(STR_AUDIOBOOK_RESET_WATCHDOG);
    case audiocore::ResetWord::LowVoltage:
      return tr(STR_AUDIOBOOK_RESET_LOW_VOLTAGE);
    case audiocore::ResetWord::Firmware:
      return tr(STR_AUDIOBOOK_RESET_FIRMWARE);
    case audiocore::ResetWord::Unknown:
      break;
  }
  return tr(STR_AUDIOBOOK_RESET_UNKNOWN);
}

const char* endingName(const audiocore::Ending ending) {
  switch (ending) {
    case audiocore::Ending::NoSession:
      return "no session";
    case audiocore::Ending::Clean:
      return "clean";
    case audiocore::Ending::Idle:
      return "paused";
    case audiocore::Ending::CutOff:
      return "cut off";
  }
  return "unknown";
}

// The copy is the one the finding read: the RTC copy when it survived, else the card copy.
void logBootFinding(const bool cardValid) {
  const char* ending = endingName(finding.ending);
  const char* reset = audiocore::idfResetName(finding.reason);
  const char* copy = rtcValid ? "RTC" : cardValid ? "card" : "no";
  const audiocore::SessionRecord& r = finding.record;
  if (finding.ending == audiocore::Ending::Clean || finding.ending == audiocore::Ending::Idle) {
    LOG_INF("ASR", "Boot: %s, reset %s, %s copy, %s%s", ending, reset, copy, audiocore::featureName(r.user),
            r.state == audiocore::SessionState::Slept ? " still held the speaker as sleep began" : "");
  } else {
    LOG_INF("ASR", "Boot: %s, reset %s, %s copy", ending, reset, copy);
  }
  if (finding.ending != audiocore::Ending::CutOff) return;
  const audiocore::MemorySample& m = r.last;
  LOG_ERR("ASR", "%s cut off: internal free %lu largest %lu lowest %lu, DMA %lu/%lu, PSRAM %lu/%lu",
          audiocore::featureName(r.user), static_cast<unsigned long>(m.internalFree),
          static_cast<unsigned long>(m.internalLargest), static_cast<unsigned long>(m.internalLowest),
          static_cast<unsigned long>(m.dmaFree), static_cast<unsigned long>(m.dmaLargest),
          static_cast<unsigned long>(m.psramFree), static_cast<unsigned long>(m.psramLargest));
}

// Appends the finding's block to crash_report.txt; a report already there stays. False when it was not written.
bool appendBlock(const bool panicBoot) {
  // PSRAM for the time of the write: the block is up to SESSION_BLOCK_BYTES.
  const HalMemory::PsramBuffer text = HalMemory::allocatePsram(audiocore::SESSION_BLOCK_BYTES);
  if (!text) {
    LOG_ERR("ASR", "OOM: crash report block (%u B)", static_cast<unsigned>(audiocore::SESSION_BLOCK_BYTES));
    return false;
  }
  char* block = reinterpret_cast<char*>(text.get());
  const size_t length =
      audiocore::formatSessionBlock(finding, CROSSPOINT_VERSION, block, audiocore::SESSION_BLOCK_BYTES);
  if (length == 0) {
    LOG_ERR("ASR", "Crash report block does not fit");
    return false;
  }
  HalFile file = Storage.open(CRASH_REPORT, O_RDWR | O_CREAT);
  bool ok = static_cast<bool>(file);
  if (ok) {
    const size_t existing = file.fileSize();
    ok = audiocore::crashFileStartsAgain(existing) ? file.truncate(0) && file.seekSet(0) : file.seekSet(existing);
  }
  ok = ok && file.write(block, length) == length;
  // The RTC copy says the session ran at a reset that was not a panic: captureSessionAtReset() kept the lines.
  // An empty section means that capture failed.
  if (ok && !panicBoot && finding.ending == audiocore::Ending::CutOff && !finding.fromCard) {
    constexpr char HEADING[] = "Last logs:\n";
    ok = file.write(HEADING, sizeof(HEADING) - 1) == sizeof(HEADING) - 1;
    if (ok && lastLogsBytes > 0) ok = file.write(lastLogs.get(), lastLogsBytes) == lastLogsBytes;
  }
  if (file) ok = file.close() && ok;
  if (ok) {
    LOG_INF("ASR", "Session block added to %s", CRASH_REPORT);
  } else {
    LOG_ERR("ASR", "Session block not written to %s", CRASH_REPORT);
  }
  return ok;
}

}  // namespace

void sessionHolderChanged(const AudioUser holder) {
  const audiocore::SessionRecord& record = recorder.record();
  if (record.state == audiocore::SessionState::Active) {
    LOG_INF("ASR", "Session %lu end: %u card writes, %u samples; lowest since boot: internal %u, DMA %u, PSRAM %u B",
            static_cast<unsigned long>(record.sequence), static_cast<unsigned>(cardWrites),
            static_cast<unsigned>(samples), static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)));
  }
  cardWrites = 0;
  samples = 0;
  const uint32_t now = millis();
  perform(recorder.holderChanged(holder, now, epochNow()), now);
}

void tickSessionRecord(const bool storageFree) {
  const uint32_t now = millis();
  perform(recorder.tick(now, storageFree, featurePlays()), now);
}

void sampleSessionNow() { perform(recorder.requestSample(), millis()); }

void sessionBeforeSleep() {
  const AudioUser holder = AUDIO_OWNER.holder();
  const SessionRecorder::Work work = recorder.beforeSleep(holder);
  if (work.writeRtc) storeRtc(recorder.record());
  if (work.writeCard) {
    // No main-loop pass follows: one retry now.
    const bool ok = storeCard(recorder.record()) || storeCard(recorder.record());
    recorder.cardWritten(ok, millis());
  }
  if (recorder.record().state == audiocore::SessionState::Slept) {
    LOG_ERR("ASR", "%s still holds the speaker as sleep begins", audiocore::featureName(holder));
  }
}

bool declineRestartForSession() {
  const AudioUser holder = AUDIO_OWNER.holder();
  if (!audiocore::sessionRuns(holder, featurePlays())) return false;
  LOG_INF("ASR",
          "Page turner restart refused: %s is playing or starting; the page turner stays off until its radio next "
          "starts",
          audiocore::featureName(holder));
  perform(recorder.turnerRestartRefused(), millis());
  return true;
}

void captureSessionAtReset() {
  bootReason = static_cast<int>(esp_reset_reason());
  rtcValid = audiocore::decodeSession(audioSessionRtc, sizeof(audioSessionRtc), rtcAtReset);
  if (!rtcValid || rtcAtReset.state != audiocore::SessionState::Active) return;
  if (rtcAtReset.resetReason == audiocore::SESSION_NO_RESET) {
    // A reset later in setup() keeps this cause.
    rtcAtReset.resetReason = static_cast<uint8_t>(bootReason);
    storeRtc(rtcAtReset);
  }
  // A panic boot keeps the last log lines for checkPanic(); any other boot loses them in HalSystem::begin().
  if (HalSystem::isRebootFromPanic()) return;
  // Up to 4 KB of internal RAM, freed on return before setup() allocates anything else.
  const std::string logs = getLastLogs();
  if (logs.empty()) return;
  lastLogs = HalMemory::allocatePsram(logs.size());
  if (!lastLogs) {
    LOG_ERR("ASR", "OOM: last logs (%u B)", static_cast<unsigned>(logs.size()));
    return;
  }
  memcpy(lastLogs.get(), logs.data(), logs.size());
  lastLogsBytes = logs.size();
}

void reportSessionAtBoot(const bool panicBoot) {
  audiocore::SessionRecord cardRecord;
  const bool cardValid = readCard(cardRecord);
  const audiocore::SessionRecord* rtc = rtcValid ? &rtcAtReset : nullptr;
  const audiocore::SessionRecord* card = cardValid ? &cardRecord : nullptr;
  finding = audiocore::classifyBoot(rtc, card, bootReason, gpio.isUsbConnected());
  screen = audiocore::reportScreen(finding, panicBoot);
  logBootFinding(cardValid);
  reportSaved = audiocore::writesBlock(finding, panicBoot) && appendBlock(panicBoot);
  lastLogs.reset();
  lastLogsBytes = 0;

  // Both copies are settled before the screen draws, so the finding shows at this boot only.
  const audiocore::BootSettle settle = audiocore::settleAtBoot(rtc, card, finding);
  bool cardOk = false;
  if (recorder.record().state == audiocore::SessionState::Active) {
    LOG_ERR("ASR", "A session began before the boot report; its copies are kept");
  } else {
    storeRtc(settle.record);
    cardOk = settle.writeCard && storeCard(settle.record);
  }
  recorder.resume(settle.record.sequence, settle.writeCard && !cardOk);
}

bool sessionReportPending() { return screen.show; }

const audiocore::ReportScreen& sessionReportScreen() { return screen; }

bool sessionReportSaved() { return reportSaved; }

size_t sessionReportSentence(char* out, const size_t cap) {
  if (!screen.show || out == nullptr || cap == 0) return 0;
  const char* name = featureLabel(finding.record.user);
  int written = 0;
  switch (screen.sentence) {
    case audiocore::ReportSentence::PowerLost:
      written = snprintf(out, cap, tr(STR_AUDIOBOOK_POWER_LOST), name);
      break;
    case audiocore::ReportSentence::Restart:
      written = snprintf(out, cap, tr(STR_AUDIOBOOK_CUT_OFF), name, resetLabel(screen.word));
      break;
    case audiocore::ReportSentence::RestartWithRam:
      written = snprintf(out, cap, tr(STR_AUDIOBOOK_CUT_OFF_RAM), name, resetLabel(screen.word),
                         static_cast<unsigned>(screen.freeKb));
      break;
  }
  if (written < 0) {
    out[0] = '\0';
    return 0;
  }
  return std::min(static_cast<size_t>(written), cap - 1);
}

#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
bool isSessionFault(const char* kind) {
  return strcmp(kind, "panic") == 0 || strcmp(kind, "wdt") == 0 || strcmp(kind, "restart") == 0 ||
         strcmp(kind, "poweroff") == 0;
}

void injectSessionFault(const char* kind) {
  if (strcmp(kind, "panic") == 0) {
    // A store to an unmapped address: a hardware exception, as most real crashes are.
    *reinterpret_cast<volatile uint32_t*>(static_cast<uintptr_t>(0x4)) = 0;
  } else if (strcmp(kind, "wdt") == 0) {
    // Core 0's idle task is the one the task watchdog watches; starving it resets the chip after 5 s.
    xTaskCreatePinnedToCore(
        [](void*) {
          volatile uint32_t spin = 0;
          for (;;) spin = spin + 1;
        },
        "asr_wdt", 2048, nullptr, configMAX_PRIORITIES - 1, nullptr, 0);
    return;
  } else if (strcmp(kind, "poweroff") == 0) {
#if FREEINK_DEVICE_METALIO_EINK4
    // USB holds the power up: wait up to 30 s for the cable to go.
    LOG_INF("ASR", "Fault hook: unplug USB within 30 s");
    for (uint32_t waited = 0; gpio.isUsbConnected() && waited < 30000; waited += 100) delay(100);
#endif
#if CROSSPOINT_SD_LOG
    sdlog::flush();
#endif
    // As both power-off helpers require; both copies still say the session runs.
    display.deepSleep();
    Storage.prepareForDeepSleep();
#if FREEINK_DEVICE_METALIO_EINK4
    freeink::metalio::powerOff();
#elif FREEINK_DEVICE_METALIO_EINK4_PLUS
    freeink::metalioplus::powerOff();
#endif
    LOG_ERR("ASR", "Fault hook: the power stayed on");
  }
  esp_restart();  // restart, and the fallback of the kinds above
}
#endif

}  // namespace audiobook

#endif
