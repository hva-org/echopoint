#include "ReadAloudService.h"

#if CROSSPOINT_TTS

#include <BookModel.h>
#include <HalAudio.h>
#include <HalDataPartition.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <PcmPipeline.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <vtts.h>
#include <vtts_lex.h>
#include <vtts_par.h>
#include <vtts_runtime.h>
#include <vtts_text.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "audio/AudioOutput.h"
#include "audio/AudioOwner.h"
#include "audio/AudioSessionRecord.h"
#include "audio/AudiobookService.h"
#include "audio/ReadAloudSessionConfig.h"
#include "util/TaskWatchdog.h"

namespace readaloud {
namespace {

// --- voices (the files are copied to /voices/ on the card) ---
constexpr const char* LEXICON_FILE = "/voices/lex_en.bin";

enum class TextMode : uint8_t { En, Vi, Auto };

struct VoiceInfo {
  const char* file;
  float calibration;  // engine length scale that sounds like normal speed
  float gainDb;       // makeup gain: the voices differ in loudness
  TextMode mode;
};

constexpr VoiceInfo VOICES[VOICE_COUNT] = {
    {"/voices/vtts-en-nuen-s-v0.11.q8.vtts", 1.49f, 12.5f, TextMode::En},
    {"/voices/vtts-en-nuen-m-v0.11.q8.vtts", 1.47f, 11.0f, TextMode::En},
    {"/voices/vtts-vien-nu10-s-v0.11.q8.vtts", 1.00f, 4.8f, TextMode::Vi},
    {"/voices/vtts-vien-nu10-m-v0.11.q8.vtts", 1.00f, 4.0f, TextMode::Vi},
    {"/voices/vtts-vien-nuen-s-v0.13.q8.vtts", 1.00f, -4.0f, TextMode::Auto},
    {"/voices/vtts-vien-nuen-m-v0.13.q8.vtts", 1.00f, -4.0f, TextMode::Auto},
};

const char* textModeName(const TextMode mode) {
  switch (mode) {
    case TextMode::En:
      return "en";
    case TextMode::Vi:
      return "vi";
    case TextMode::Auto:
      break;
  }
  return "auto";
}

// --- word list in the flash data partition ---
// A 64-byte header at offset 0, written last, and the file at LEX_DATA_OFFSET (a flash MMU page,
// so the mapping is aligned).
constexpr uint32_t LEX_MAGIC = 'V' | ('L' << 8) | ('X' << 16) | ('1' << 24);
constexpr size_t LEX_DATA_OFFSET = 0x10000;
constexpr size_t LEX_CRC_PREFIX_BYTES = 64 * 1024;
constexpr size_t LEX_IO_BYTES = 4096;

struct LexHeader {
  uint32_t magic;
  uint32_t size;
  uint32_t crcAll;
  uint32_t crcPrefix;  // of the first LEX_CRC_PREFIX_BYTES of the file
  uint8_t reserved[48];
};
static_assert(sizeof(LexHeader) == 64, "partition header layout");

// --- engine ---
constexpr int STREAM_IDS = VTTS_TEXT_MAX_IDS;
constexpr int CHUNK_FRAMES = 128;
constexpr int FIRST_CHUNK_FRAMES = 12;  // a short first chunk starts the sound sooner
constexpr uint32_t ENGINE_GAP_MS = VTTS_CHUNK_GAP_MS;
constexpr size_t SLOT_COUNT = 8;
constexpr size_t SLOT_BYTES = 1700;
// Utterance text is cut at this many bytes, on a code point boundary.
constexpr size_t SLOT_TEXT_BYTES = SLOT_BYTES - 16;
constexpr size_t PREBUFFER_SAMPLES = HalAudio::SAMPLE_RATE;  // 1 s
// The audio buffer measured in the DMA ring: a gap longer than this is heard.
constexpr int64_t UNDERRUN_GAP_US = 100 * 1000;
constexpr int64_t UNDERRUN_GAP_MAX_US = 2000 * 1000;
// Size of the arena vtts_stream_arena_bytes() asks for, per model size, reserved before the model
// is read; the exact value is known only once the model is parsed.
constexpr size_t ARENA_RESERVE_S = 1300 * 1024;
constexpr size_t ARENA_RESERVE_M = 1700 * 1024;
constexpr size_t MODEL_M_THRESHOLD = 2 * 1024 * 1024;

// --- memory gates ---
constexpr size_t FAST_SCRATCH_BYTES = 40 * 1024;
// Output staging (vtts.h) was upstream's v0.7 work-around for wrong two-core sums on the S3. The
// cause was the loopnez kernel loop; v0.13 kernels use branch loops and upstream dropped staging
// (docs/reports/performance.md). Off: CMD:TTS_SELFTEST compares one and two cores instead.
constexpr size_t OUT_STAGE_BYTES = 32 * 1024;
constexpr bool USE_OUT_STAGE = false;

// --- tasks and timing ---
constexpr uint32_t SYNTH_STACK = 20 * 1024;  // in PSRAM: it must not write flash or NVS
constexpr uint8_t MAX_SILENT_FAILURES = 3;
constexpr UBaseType_t SYNTH_PRIORITY = 5;
constexpr uint32_t DRAIN_STOP_MS = 2000;
// A start's sound waits for the page to show its first highlight; false starts it as soon as it is ready. The
// reader's highlight watch ends a wait that lasts: it counts a held start as owed (EpubReaderActivity).
constexpr bool SOUND_AFTER_FIRST_SHADE = true;
constexpr uint32_t STOP_WAIT_MS = 3000;
constexpr uint32_t PAUSE_WAIT_MS = 500;
constexpr size_t LOAD_CHUNK_BYTES = 64 * 1024;
constexpr size_t LOAD_IO_BYTES = 8 * 1024;

uint8_t* allocatePsram(const size_t bytes) {
  return static_cast<uint8_t*>(heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

uint8_t* allocateInternal(const size_t bytes) {
  return static_cast<uint8_t*>(heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

uint32_t crc32(const uint32_t crc, const uint8_t* data, const size_t length) {
  return esp_rom_crc32_le(crc, data, static_cast<uint32_t>(length));
}

size_t utf8Boundary(const char* text, size_t limit) {
  // Cuts at most `limit` bytes without splitting a code point.
  size_t length = strnlen(text, limit + 1);
  if (length <= limit) return length;
  while (limit > 0 && (static_cast<uint8_t>(text[limit]) & 0xC0) == 0x80) limit--;
  return limit;
}

uint32_t codepoints(const char* text) {
  uint32_t count = 0;
  for (; *text; text++) {
    if ((static_cast<uint8_t>(*text) & 0xC0) != 0x80) count++;
  }
  return count;
}

int64_t nowUs() { return esp_timer_get_time(); }

// Reads the word list header from flash; false when there is none.
bool readLexHeader(LexHeader& header, const size_t partitionSize) {
  if (!halDataPartition.read(0, &header, sizeof(header))) return false;
  return header.magic == LEX_MAGIC && header.size > 0 && header.size <= partitionSize - LEX_DATA_OFFSET;
}

struct LexFile {
  bool exists = false;
  uint32_t size = 0;
  uint32_t crcPrefix = 0;
};

LexFile inspectLexFile() {
  LexFile info;
  HalFile file;
  if (!Storage.openFileForRead("TTS", LEXICON_FILE, file)) return info;
  info.exists = true;
  info.size = static_cast<uint32_t>(file.fileSize64());
  auto buffer = makeUniqueNoThrow<uint8_t[]>(LEX_IO_BYTES);
  if (!buffer) return info;
  uint32_t crc = 0;
  for (size_t done = 0; done < std::min<size_t>(info.size, LEX_CRC_PREFIX_BYTES);) {
    const size_t want = std::min(LEX_IO_BYTES, std::min<size_t>(info.size, LEX_CRC_PREFIX_BYTES) - done);
    const int n = file.read(buffer.get(), want);
    if (n <= 0) return LexFile{true, 0, 0};
    crc = crc32(crc, buffer.get(), static_cast<size_t>(n));
    done += static_cast<size_t>(n);
  }
  info.crcPrefix = crc;
  return info;
}

}  // namespace

// One queued utterance. The text is read in place by the synthesis task while the slot is taken.
struct ReadAloudService::Slot {
  uint32_t generation;
  uint32_t id;
  uint16_t silenceMs;
  uint16_t textLength;
  char text[SLOT_BYTES - 12];
};

// Engine state in one PSRAM block, so the C structs never sit in internal RAM.
struct ReadAloudService::Engine {
  vtts_model model;
  vtts_lex lex;
  vtts_text_opts options;
  vtts_text_ws* workspace;
};

size_t ReadAloudService::receiveBytes() { return sizeof(MessageHeader) + SAMPLES_PER_MESSAGE * sizeof(int16_t); }

// What the synthesis task tracks for one utterance, for the log and for aborting.
struct ReadAloudService::UtteranceRun {
  ReadAloudService* service;
  audiobook::PcmPipeline* pipeline;
  uint32_t generation;
  uint32_t id;
  bool aborted;  // stale or quit: stop without an End message
  bool failed;   // the engine returned an error
  int engineError;
  int chunks;
  int idCount;
  uint32_t engineSamples;
  uint32_t outSamples;
  int64_t startUs;
  int64_t blockedUs;
  int64_t firstOutUs;
  int16_t pcm[1024];
  int16_t out[SAMPLES_PER_MESSAGE];
};

ReadAloudService& ReadAloudService::instance() {
  static ReadAloudService service;
  return service;
}

void ReadAloudService::logBoot() {
  LOG_INF("TTS", "Read-aloud build: kernels %s, parallel runner %s", vtts_port_name(), vtts_par_name());
}

const char* ReadAloudService::voiceFileName(const VoiceId voice) {
  constexpr size_t FOLDER_BYTES = sizeof("/voices/") - 1;
  const uint8_t index = static_cast<uint8_t>(voice);
  return VOICES[index < VOICE_COUNT ? index : 0].file + FOLDER_BYTES;
}

// ---------------------------------------------------------------------------
// Voice and word list checks

Error ReadAloudService::prepare(const Config& config) {
  needsImport_ = false;
  if (static_cast<uint8_t>(config.voice) >= VOICE_COUNT) return Error::VoiceFileMissing;
  if (!Storage.exists(VOICES[static_cast<uint8_t>(config.voice)].file)) return Error::VoiceFileMissing;
  if (!halDataPartition.open()) return Error::LexiconImportFailed;

  LexHeader header{};
  const bool flashValid = readLexHeader(header, halDataPartition.size());
  [[maybe_unused]] const unsigned long checkStartMs = millis();
  const LexFile file = inspectLexFile();
  LOG_DBG("TTS", "Word list check: file %u B, %lu ms", static_cast<unsigned>(file.size), millis() - checkStartMs);
  if (!file.exists) {
    if (!flashValid) return Error::LexiconFileMissing;
    lexBytes_ = header.size;
    return Error::None;
  }
  if (file.size == 0 || file.size > halDataPartition.size() - LEX_DATA_OFFSET) return Error::LexiconImportFailed;
  if (flashValid && header.size == file.size && header.crcPrefix == file.crcPrefix) {
    lexBytes_ = header.size;
  } else {
    needsImport_ = true;
    LOG_INF("TTS", "Word list in flash %s, import needed", flashValid ? "differs from the card" : "missing");
  }
  return Error::None;
}

Error ReadAloudService::importLexicon(const ImportProgress progress, void* user) {
  if (halAudio.isStreaming() || halDataPartition.isMapped() || state_.load() != State::Idle) {
    LOG_ERR("TTS", "Word list import refused: audio or a session is open");
    return Error::LexiconImportFailed;
  }
  if (!halDataPartition.open()) return Error::LexiconImportFailed;
  HalFile file;
  if (!Storage.openFileForRead("TTS", LEXICON_FILE, file)) return Error::LexiconFileMissing;
  const size_t size = static_cast<size_t>(file.fileSize64());
  if (size == 0 || size > halDataPartition.size() - LEX_DATA_OFFSET) return Error::LexiconImportFailed;
  auto buffer = makeUniqueNoThrow<uint8_t[]>(LEX_IO_BYTES);
  if (!buffer) return Error::NotEnoughMemory;

  uint8_t lastPercent = 255;
  const auto report = [&](const size_t done, const size_t total) {
    const uint8_t percent = static_cast<uint8_t>(done * 100 / total);
    if (progress && percent != lastPercent) progress(percent, user);
    lastPercent = percent;
  };

  // Erasing from offset 0 up removes the header first, so a power cut leaves no valid list.
  const size_t eraseEnd = (LEX_DATA_OFFSET + size + LEX_IO_BYTES - 1) / LEX_IO_BYTES * LEX_IO_BYTES;
  constexpr size_t ERASE_STEP = 64 * 1024;
  const size_t total = eraseEnd + size;  // erase and write count the same
  const unsigned long startMs = millis();
  for (size_t at = 0; at < eraseEnd; at += ERASE_STEP) {
    const size_t length = std::min(ERASE_STEP, eraseEnd - at);
    if (!halDataPartition.eraseRange(at, length)) return Error::LexiconImportFailed;
    resetTaskWatchdogIfSubscribed();
    report(at + length, total);
  }

  uint32_t crcAll = 0, crcPrefix = 0;
  for (size_t done = 0; done < size;) {
    const size_t want = std::min(LEX_IO_BYTES, size - done);
    const int n = file.read(buffer.get(), want);
    if (n <= 0) {
      LOG_ERR("TTS", "Word list read failed at %u", static_cast<unsigned>(done));
      return Error::LexiconImportFailed;
    }
    if (!halDataPartition.write(LEX_DATA_OFFSET + done, buffer.get(), static_cast<size_t>(n))) {
      return Error::LexiconImportFailed;
    }
    crcAll = crc32(crcAll, buffer.get(), static_cast<size_t>(n));
    if (done < LEX_CRC_PREFIX_BYTES) {
      crcPrefix = crc32(crcPrefix, buffer.get(), std::min<size_t>(n, LEX_CRC_PREFIX_BYTES - done));
    }
    done += static_cast<size_t>(n);
    resetTaskWatchdogIfSubscribed();
    report(eraseEnd + done, total);
  }

  // Read it back before the header makes it valid.
  uint32_t check = 0;
  for (size_t done = 0; done < size;) {
    const size_t want = std::min(LEX_IO_BYTES, size - done);
    if (!halDataPartition.read(LEX_DATA_OFFSET + done, buffer.get(), want)) return Error::LexiconImportFailed;
    check = crc32(check, buffer.get(), want);
    done += want;
    resetTaskWatchdogIfSubscribed();
  }
  if (check != crcAll) {
    LOG_ERR("TTS", "Word list verify failed: flash %08x, file %08x", static_cast<unsigned>(check),
            static_cast<unsigned>(crcAll));
    return Error::LexiconImportFailed;
  }
  LexHeader header{};
  header.magic = LEX_MAGIC;
  header.size = static_cast<uint32_t>(size);
  header.crcAll = crcAll;
  header.crcPrefix = crcPrefix;
  if (!halDataPartition.write(0, &header, sizeof(header))) return Error::LexiconImportFailed;
  lexBytes_ = size;
  needsImport_ = false;
  report(total, total);
  LOG_INF("TTS", "Word list imported: %u bytes, crc %08x, %lu ms", static_cast<unsigned>(size),
          static_cast<unsigned>(crcAll), millis() - startMs);
  return Error::None;
}

// ---------------------------------------------------------------------------
// Session: start, load, stop

void ReadAloudService::setError(const Error error) {
  lastError_ = static_cast<uint8_t>(error);
  revision_++;
}

bool ReadAloudService::allocateSession() {
  static_assert(sizeof(Slot) == SLOT_BYTES, "slot layout");
  const bool large = modelBytes_ > MODEL_M_THRESHOLD;
  arenaReserve_ = large ? ARENA_RESERVE_M : ARENA_RESERVE_S;
  runtimeBytes_ = vtts_runtime_bytes();

  const auto internal = HalMemory::getInternalHeap();
  const auto psram = HalMemory::getPsramHeap();
  const size_t psramNeeded = modelBytes_ + arenaReserve_ + MESSAGE_BYTES + receiveBytes() + sizeof(vtts_text_ws) +
                             runtimeBytes_ + SLOT_COUNT * SLOT_BYTES + sizeof(Engine) + SYNTH_STACK;
  LOG_INF("TTS", "Memory before: PSRAM free %u largest %u need %u; internal free %u largest %u",
          static_cast<unsigned>(psram.freeBytes), static_cast<unsigned>(psram.largestBlockBytes),
          static_cast<unsigned>(psramNeeded), static_cast<unsigned>(internal.freeBytes),
          static_cast<unsigned>(internal.largestBlockBytes));
  const auto dma = HalMemory::getDmaHeap();
  LOG_INF("TTS", "DMA RAM with the audio channel held: free %u largest %u", static_cast<unsigned>(dma.freeBytes),
          static_cast<unsigned>(dma.largestBlockBytes));
#if ECHOPOINT_USB_DAC
  // USB-C: the session that starts after this gate takes its memory too.
  const audiocore::MemoryReserve reserve = OUTPUT_LINK.readAloudReserve();
  const size_t internalFloor = MIN_INTERNAL_FREE + reserve.internalBytes;
  const size_t dmaFloor = MIN_DMA_FREE + reserve.dmaBytes;
  LOG_INF("TTS",
          "Gate: internal free %u largest %u, DMA free %u largest %u; floors internal %u largest %u, DMA %u largest "
          "%u; USB-C reserve internal %u DMA %u",
          static_cast<unsigned>(internal.freeBytes), static_cast<unsigned>(internal.largestBlockBytes),
          static_cast<unsigned>(dma.freeBytes), static_cast<unsigned>(dma.largestBlockBytes),
          static_cast<unsigned>(internalFloor), static_cast<unsigned>(MIN_INTERNAL_LARGEST),
          static_cast<unsigned>(dmaFloor), static_cast<unsigned>(MIN_DMA_LARGEST),
          static_cast<unsigned>(reserve.internalBytes), static_cast<unsigned>(reserve.dmaBytes));
#else
  constexpr size_t internalFloor = MIN_INTERNAL_FREE;
  constexpr size_t dmaFloor = MIN_DMA_FREE;
#endif
  if (psram.largestBlockBytes < std::max(modelBytes_, arenaReserve_) || psram.freeBytes < psramNeeded + PSRAM_MARGIN ||
      internal.freeBytes < internalFloor || internal.largestBlockBytes < MIN_INTERNAL_LARGEST ||
      dma.freeBytes < dmaFloor || dma.largestBlockBytes < MIN_DMA_LARGEST) {
    LOG_ERR("TTS", "Not enough memory for this voice");
    return false;
  }

  // Largest first, so a fragmented heap fails early.
  model_ = allocatePsram(modelBytes_);
  if (model_ && (reinterpret_cast<uintptr_t>(model_) & 15) != 0) {
    LOG_ERR("TTS", "Model block is not 16-byte aligned: %p", static_cast<void*>(model_));
    return false;
  }
  arena_ = allocatePsram(arenaReserve_);
  messageStorage_ = allocatePsram(MESSAGE_BYTES + 1);  // the buffer API needs one spare byte
  receive_ = allocatePsram(receiveBytes());
  engine_ = reinterpret_cast<Engine*>(allocatePsram(sizeof(Engine)));
  slots_ = reinterpret_cast<Slot*>(allocatePsram(SLOT_COUNT * SLOT_BYTES));
  runtime_ = allocatePsram(runtimeBytes_);
  if (engine_) memset(engine_, 0, sizeof(Engine));
  if (slots_) memset(slots_, 0, SLOT_COUNT * SLOT_BYTES);
  if (engine_) engine_->workspace = reinterpret_cast<vtts_text_ws*>(allocatePsram(sizeof(vtts_text_ws)));
  slotMutex_ = xSemaphoreCreateMutex();
  if (!model_ || !arena_ || !messageStorage_ || !receive_ || !engine_ || !slots_ || !runtime_ || !engine_->workspace ||
      !slotMutex_) {
    LOG_ERR("TTS", "OOM: session buffers");
    return false;
  }
  messages_ = xMessageBufferCreateStatic(MESSAGE_BYTES, messageStorage_, &messageControl_);
  if (!messages_) return false;
  LOG_INF("TTS", "Alloc: model %p %u B, arena %p %u B, runtime %u B, workspace %u B", static_cast<void*>(model_),
          static_cast<unsigned>(modelBytes_), static_cast<void*>(arena_), static_cast<unsigned>(arenaReserve_),
          static_cast<unsigned>(runtimeBytes_), static_cast<unsigned>(sizeof(vtts_text_ws)));
  return true;
}

void ReadAloudService::freeSession() {
  // Reverse of the allocation order.
  halDataPartition.munmap();
  if (stage_) heap_caps_free(stage_);
  if (fast_) heap_caps_free(fast_);
  stage_ = nullptr;
  fast_ = nullptr;
  if (slotMutex_) vSemaphoreDelete(static_cast<SemaphoreHandle_t>(slotMutex_));
  slotMutex_ = nullptr;
  if (messages_) vMessageBufferDelete(messages_);
  messages_ = nullptr;
  if (engine_ && engine_->workspace) heap_caps_free(engine_->workspace);
  if (runtime_) heap_caps_free(runtime_);
  if (slots_) heap_caps_free(slots_);
  if (engine_) heap_caps_free(engine_);
  if (receive_) heap_caps_free(receive_);
  if (messageStorage_) heap_caps_free(messageStorage_);
  if (arena_) heap_caps_free(arena_);
  if (model_) heap_caps_free(model_);
  runtime_ = nullptr;
  slots_ = nullptr;
  engine_ = nullptr;
  receive_ = nullptr;
  messageStorage_ = nullptr;
  arena_ = nullptr;
  model_ = nullptr;
  // A narration session never opens the model file, and close() asserts on a file never opened.
  if (modelFile_) modelFile_.close();
  if (loadBuffer_) heap_caps_free(loadBuffer_);
  loadBuffer_ = nullptr;
  OUTPUT_LINK.releaseChannel(user());  // also after a failed start; the session's tasks have stopped
}

audiocore::AudioUser ReadAloudService::user() const { return userOf(feature()); }

Error ReadAloudService::checkOutput() {
  const audiocore::OutputCause cause = OUTPUT_LINK.open() ? OUTPUT_LINK.refusalAtOnce() : audiocore::OutputCause::NoBus;
  if (cause == audiocore::OutputCause::None) return Error::None;
  LOG_ERR("TTS", "Start refused: output cause %u", static_cast<unsigned>(cause));
  noteRefusedStart(cause);
  return Error::OutputFailed;
}

Error ReadAloudService::holdOutput() {
  // Before the session's own buffers: the channel's DMA buffers need internal RAM that those take.
  const audiocore::OutputCause cause = OUTPUT_LINK.holdChannel(user());
  if (cause != audiocore::OutputCause::None) {
    LOG_ERR("TTS", "Audio channel not held: output cause %u", static_cast<unsigned>(cause));
    noteRefusedStart(cause);  // still Idle: the card says why
    return Error::OutputFailed;
  }
  nextKind_ = audiocore::RequestKind::Start;
  return Error::None;
}

Error ReadAloudService::start(const Config& requested) {
  const Error error = startTts(requested);
  // A session that did not open gives the speaker back.
  if (error != Error::None) releaseSpeakerIfStopped();
  return error;
}

Error ReadAloudService::startTts(const Config& requested) {
  if (state_.load() != State::Idle) stop();
  if (tasksStuck_) {
    if (!joinTasks()) return Error::EngineInitFailed;
    releaseEngine();
  }
  Config config = requested;
  if (static_cast<uint8_t>(config.voice) >= VOICE_COUNT) config.voice = VoiceId::EnS;
  if (static_cast<uint8_t>(config.method) >= METHOD_COUNT) config.method = Method::Sonic;
  if (config.speedIndex >= audiobook::PLAYBACK_SPEED_COUNT) config.speedIndex = audiobook::DEFAULT_SPEED_INDEX;
  if (config.cores != 1) config.cores = 2;

  setError(Error::None);
  outputCause_ = audiocore::OutputCause::None;
  silentFailures_ = 0;  // no synth task runs yet
  Error error = prepare(config);
  if (error != Error::None) return error;
  if (needsImport_) return Error::LexiconImportFailed;
  // A start that cannot work leaves the audiobook playing.
  error = checkOutput();
  if (error != Error::None) return error;

  // The audiobook stops first: the two never play together.
  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAloud);
  mode_ = Mode::Tts;

  const VoiceInfo& voice = VOICES[static_cast<uint8_t>(config.voice)];
  if (!Storage.openFileForRead("TTS", voice.file, modelFile_)) return Error::VoiceFileMissing;
  modelBytes_ = static_cast<size_t>(modelFile_.fileSize64());
  modelLoaded_ = 0;
  if (modelBytes_ == 0) {
    modelFile_.close();
    return Error::VoiceFileMissing;
  }
  config_ = config;
  batteryAtStart_ = static_cast<uint8_t>(powerManager.getBatteryPercentage());

  const Error output = holdOutput();
  if (output != Error::None) {
    freeSession();
    return output;
  }
  if (!allocateSession()) {
    freeSession();
    return Error::NotEnoughMemory;
  }
  // After the memory check, which it would count against. SD reads go through internal RAM; freed
  // after loading.
  loadBuffer_ = allocateInternal(LOAD_IO_BYTES);
  if (!loadBuffer_) {
    freeSession();
    return Error::NotEnoughMemory;
  }
  const uint8_t* lexData = halDataPartition.mmap(LEX_DATA_OFFSET, lexBytes_);
  if (!lexData || vtts_lex_init(&engine_->lex, lexData, lexBytes_) != 0) {
    LOG_ERR("TTS", "Word list in flash is not usable");
    freeSession();
    return Error::LexiconImportFailed;
  }

  const float label = audiobook::playbackSpeed(config.speedIndex);
  speedPlan(config.method, effectiveSpeed(label), voice.calibration, lengthScale_, pipelineSpeed_);
  gain_ = gainFromDb(voice.gainDb);
  resetSessionCounters();
  loadStartedMs_ = sessionStartedMs_;
  state_ = State::Loading;
  revision_++;
  LOG_INF("TTS",
          "Start: voice %u (%s) method %u speed %.2f (%.3f) cores %u, length scale %.3f, pipeline speed %.3f, "
          "battery %u%%",
          static_cast<unsigned>(config.voice), voice.file, static_cast<unsigned>(config.method), label,
          effectiveSpeed(label), static_cast<unsigned>(config.cores), lengthScale_, pipelineSpeed_,
          static_cast<unsigned>(batteryAtStart_));
  return Error::None;
}

// Before the tasks of a new session start.
void ReadAloudService::resetSessionCounters() {
  loadChunkMaxMs_ = 0;
  quit_ = false;
  userPaused_ = false;
  streamOn_ = false;
  outBusy_ = false;
  synthWorking_ = false;
  synthBlocked_ = false;
  selfTest_ = false;
  generation_ = 0;
  pending_ = 0;
  playing_ = UINT64_MAX;
  finishedId_ = 0;
  bufferedSamples_ = 0;
  lowWaterSamples_ = INT32_MAX;
  underruns_ = 0;
  loggedUnderruns_ = 0;
  sentEnds_ = 0;
  totalUtterances_ = 0;
  totalEngineMs_ = 0;
  totalSynthMs_ = 0;
  synthStackFree_ = 0;
  outStackFree_ = 0;
  slotRead_ = slotWrite_ = 0;
  slotQueued_ = 0;
  slotTaken_ = -1;
  endsAtStreamOff_ = 0;
  waiting_ = false;
  outputUp_ = false;
  awaitingAudio_ = true;
  holdForShade_ = SOUND_AFTER_FIRST_SHADE;
  heldForShade_ = false;
  drainedSinceMs_ = 0;
  sessionStartedMs_ = millis();
}

void ReadAloudService::loadStep() {
  const unsigned long chunkStartMs = millis();
  const size_t chunk = std::min(LOAD_CHUNK_BYTES, modelBytes_ - modelLoaded_);
  size_t done = 0;
  while (done < chunk) {
    const size_t want = std::min(LOAD_IO_BYTES, chunk - done);
    const int n = modelFile_.read(loadBuffer_, want);
    if (n <= 0) {
      LOG_ERR("TTS", "Voice file read failed at %u of %u", static_cast<unsigned>(modelLoaded_ + done),
              static_cast<unsigned>(modelBytes_));
      fail(Error::VoiceFileMissing);
      return;
    }
    memcpy(model_ + modelLoaded_ + done, loadBuffer_, static_cast<size_t>(n));
    done += static_cast<size_t>(n);
  }
  loadChunkMaxMs_ = std::max(loadChunkMaxMs_, millis() - chunkStartMs);
  modelLoaded_ += done;
  revision_++;
  if (modelLoaded_ >= modelBytes_) finishLoading();
}

uint8_t ReadAloudService::loadPercent() const {
  if (state_.load() != State::Loading || modelBytes_ == 0) return state_.load() == State::Active ? 100 : 0;
  return static_cast<uint8_t>(modelLoaded_ * 100 / modelBytes_);
}

void ReadAloudService::fail(const Error error) {
  setError(error);
  stop();
}

void ReadAloudService::finishLoading() {
  modelFile_.close();
  heap_caps_free(loadBuffer_);
  loadBuffer_ = nullptr;
  Engine& e = *engine_;
  const VoiceInfo& voice = VOICES[static_cast<uint8_t>(config_.voice)];
  const unsigned long loadMs = millis() - loadStartedMs_;

  if (vtts_init(&e.model, model_, modelBytes_) != 0 || e.model.sample_rate <= 0) {
    LOG_ERR("TTS", "Voice file is not a valid model");
    fail(Error::EngineInitFailed);
    return;
  }
  // The runtime block first: the arena dry run uses it.
  if (vtts_runtime_bind(runtime_, runtimeBytes_) != 0) {
    LOG_ERR("TTS", "Runtime block rejected");
    fail(Error::EngineInitFailed);
    return;
  }
  vtts_lang lang;
  if (vtts_text_lang_for(vtts_token_set(&e.model), textModeName(voice.mode), &lang) != 0) {
    LOG_ERR("TTS", "Voice does not support text mode %s", textModeName(voice.mode));
    fail(Error::EngineInitFailed);
    return;
  }
  e.options.lang = lang;
  e.options.lex = &e.lex;
  const size_t arenaNeeded = vtts_stream_arena_bytes(&e.model, STREAM_IDS, CHUNK_FRAMES);
  if (arenaNeeded == 0) {
    LOG_ERR("TTS", "Arena size unavailable");
    fail(Error::EngineInitFailed);
    return;
  }
  if (arenaNeeded > arenaReserve_) {
    heap_caps_free(arena_);
    arena_ = allocatePsram(arenaNeeded);
    if (!arena_) {
      LOG_ERR("TTS", "OOM: arena %u B", static_cast<unsigned>(arenaNeeded));
      fail(Error::NotEnoughMemory);
      return;
    }
  }
  arenaBytes_ = arenaNeeded;

  // Second core and fast scratch, only while internal RAM keeps its reserve.
  parOk_ = vtts_par_init() == 0;
  if (!parOk_) LOG_ERR("TTS", "Second core worker did not start; using one core");
  const bool twoCores = config_.cores == 2 && parOk_;
  vtts_par_enable(twoCores ? 1 : 0);
  size_t largest = HalMemory::getInternalHeap().largestBlockBytes;
  fastScratch_ = largest >= FAST_SCRATCH_BYTES + MIN_INTERNAL_FREE;
  if (fastScratch_) fast_ = allocateInternal(FAST_SCRATCH_BYTES);
  fastScratch_ = fast_ != nullptr;
  vtts_set_fast_scratch(fast_, fast_ ? FAST_SCRATCH_BYTES : 0);
  largest = HalMemory::getInternalHeap().largestBlockBytes;
  outStage_ = USE_OUT_STAGE && twoCores && largest >= OUT_STAGE_BYTES + MIN_INTERNAL_FREE;
  if (outStage_) stage_ = allocateInternal(OUT_STAGE_BYTES);
  outStage_ = stage_ != nullptr;
  vtts_set_out_stage(stage_, stage_ ? OUT_STAGE_BYTES : 0);

  if (!startTasks()) {
    fail(Error::EngineInitFailed);
    return;
  }
  state_ = State::Active;
  revision_++;
  const auto internal = HalMemory::getInternalHeap();
  const auto psram = HalMemory::getPsramHeap();
  LOG_INF("TTS",
          "Ready: load %lu ms (slowest %u KB chunk %lu ms), model %u B, arena %u B, runtime %u B, cores %u (par %s), "
          "fast scratch %s, out stage %s, lexicon mmap %u B, kernels %s",
          loadMs, static_cast<unsigned>(LOAD_CHUNK_BYTES / 1024), loadChunkMaxMs_, static_cast<unsigned>(modelBytes_),
          static_cast<unsigned>(arenaBytes_), static_cast<unsigned>(runtimeBytes_), twoCores ? 2u : 1u,
          parOk_ ? "ok" : "failed", fastScratch_ ? "on" : "off", outStage_ ? "on" : "off",
          static_cast<unsigned>(lexBytes_), vtts_port_name());
  LOG_INF("TTS", "Memory after: PSRAM free %u largest %u; internal free %u largest %u",
          static_cast<unsigned>(psram.freeBytes), static_cast<unsigned>(psram.largestBlockBytes),
          static_cast<unsigned>(internal.freeBytes), static_cast<unsigned>(internal.largestBlockBytes));
  audiobook::sampleSessionNow();
}

bool ReadAloudService::startTasks() {
  synthAlive_ = true;
  outAlive_ = true;
  if (xTaskCreatePinnedToCoreWithCaps(outputEntry, "tts_out", OUT_STACK, this, OUT_PRIORITY, &outTask_, AUDIO_CORE,
                                      MALLOC_CAP_SPIRAM) != pdPASS) {
    outAlive_ = false;
    synthAlive_ = false;
  } else if (xTaskCreatePinnedToCoreWithCaps(synthEntry, "tts_syn", SYNTH_STACK, this, SYNTH_PRIORITY, &synthTask_,
                                             AUDIO_CORE, MALLOC_CAP_SPIRAM) != pdPASS) {
    synthAlive_ = false;
  }
  if (!synthAlive_ || !outAlive_) {
    LOG_ERR("TTS", "Could not start the tasks");
    return false;
  }
  return true;
}

bool ReadAloudService::joinTasks() {
  // No notify: the synth task may have deleted itself already, and it wakes every WAIT_TICKS.
  quit_ = true;
  const unsigned long start = millis();
  const auto alive = [this] { return synthAlive_.load() || outAlive_.load() || narrReaderAlive_.load(); };
  while (alive() && millis() - start < STOP_WAIT_MS) vTaskDelay(pdMS_TO_TICKS(10));
  if (alive()) {
    LOG_ERR("TTS", "A task did not stop; keeping its buffers");
    tasksStuck_ = true;
    return false;
  }
  tasksStuck_ = false;
  synthTask_ = nullptr;
  outTask_ = nullptr;
  narrReaderTask_ = nullptr;
  return true;
}

void ReadAloudService::stop() {
  // A stopped session keeps no pause reason: a paused one ends with no error.
  outputCause_ = audiocore::OutputCause::None;
  if (isPauseReason(lastError())) lastError_ = static_cast<uint8_t>(Error::None);
  if (state_.load() == State::Idle && !tasksStuck_) {
    releaseSpeakerIfStopped();
    return;
  }
  const bool wasActive = state_.load() == State::Active;
  quit_ = true;
  userPaused_ = true;  // nothing else starts while stopping
  holdForShade_ = false;
  heldForShade_ = false;
  OUTPUT_LINK.cancel(user());
  waiting_ = false;
  stopStream();
  const bool joined = joinTasks();
  state_ = State::Idle;
  revision_++;
  if (!joined) return;  // a stuck task still uses the buffers; start() or the next claim retries the join
  if (wasActive) logSessionEnd();
  releaseEngine();
  releaseSpeakerIfStopped();
}

void ReadAloudService::releaseSpeakerIfStopped() {
  // A task that would not stop still holds the session's buffers and audio channel.
  if (state_.load() != State::Idle || tasksStuck_) return;
  AUDIO_OWNER.release(audiocore::AudioUser::ReadAloud);
  AUDIO_OWNER.release(audiocore::AudioUser::ReadAlong);
}

void ReadAloudService::releaseEngine() {
  if (mode_ == Mode::Narration) {
    freeNarration();
  } else {
    vtts_set_fast_scratch(nullptr, 0);
    vtts_set_out_stage(nullptr, 0);
    if (parOk_) vtts_par_deinit();
    parOk_ = false;
    vtts_runtime_bind(nullptr, 0);
  }
  freeSession();
  playing_ = UINT64_MAX;
  mode_ = Mode::Tts;
}

void ReadAloudService::logSessionEnd() {
  if (mode_ == Mode::Narration) {
    logNarrationEnd();
    return;
  }
  LOG_INF("TTS",
          "Stop: %lu s, %u utterances, engine %u ms, synth %u ms, underruns %u, stack free min synth %u out %u B, "
          "battery %u%% (start %u%%)",
          (millis() - sessionStartedMs_) / 1000, static_cast<unsigned>(totalUtterances_.load()),
          static_cast<unsigned>(totalEngineMs_.load()), static_cast<unsigned>(totalSynthMs_.load()),
          static_cast<unsigned>(underruns_.load()), static_cast<unsigned>(synthStackFree_.load()),
          static_cast<unsigned>(outStackFree_.load()), static_cast<unsigned>(powerManager.getBatteryPercentage()),
          static_cast<unsigned>(batteryAtStart_));
}

// ---------------------------------------------------------------------------
// Transport

void ReadAloudService::pause() {
  if (state_.load() == State::Idle) return;
  userPaused_ = true;
  OUTPUT_LINK.cancel(user());  // a request would go on behind other screens
  waiting_ = false;
  stopStream();
  revision_++;
}

void ReadAloudService::resume() {
  if (state_.load() == State::Idle) return;
  userPaused_ = false;
  holdForShade_ = false;  // only a start waits for the highlight
  heldForShade_ = false;
  if (isPauseReason(lastError())) lastError_ = static_cast<uint8_t>(Error::None);
  outputCause_ = audiocore::OutputCause::None;
  // A press may connect and re-link; before the output first came up, the speaker is set up again.
  nextKind_ = outputUp_.load() ? audiocore::RequestKind::Play : audiocore::RequestKind::Start;
  awaitingAudio_ = true;
  revision_++;
}

void ReadAloudService::pauseFor(const audiocore::OutputCause cause) {
  if (state_.load() == State::Idle) return;
  if (userPaused_.load()) {
    // Already paused for an output reason: the newer one replaces it. A user's own pause stays as it is.
    if (outputCause_.load() != audiocore::OutputCause::None) {
      outputCause_ = cause;
      revision_++;
    }
    return;
  }
  // A session in a drain gap is still paused.
  LOG_INF("TTS", "Paused for output cause %u", static_cast<unsigned>(cause));
  pause();
  outputCause_ = cause;
  setError(Error::OutputFailed);
}

void ReadAloudService::pauseForMemory(const size_t internalFree, const size_t internalLargest) {
  if (state_.load() == State::Idle || userPaused_.load()) return;
  LOG_INF("TTS", "Paused for low memory: internal free %u largest %u", static_cast<unsigned>(internalFree),
          static_cast<unsigned>(internalLargest));
  pause();
  lowMemory_ = {static_cast<uint16_t>(internalFree / 1024), static_cast<uint16_t>(internalLargest / 1024)};
  setError(Error::LowMemory);
}

void ReadAloudService::releaseFirstSound() {
  if (!holdForShade_) return;
  holdForShade_ = false;
  if (heldForShade_) {
    LOG_INF("TTS", "Sound released after %lu ms waiting for the first highlight",
            static_cast<unsigned long>(millis() - shadeHeldSinceMs_));
  }
  heldForShade_ = false;
}

void ReadAloudService::pauseForShading() {
  if (state_.load() == State::Idle || userPaused_.load()) return;
  LOG_INF("TTS", "Paused: the highlight stopped following the speech");
  pause();
  setError(Error::ShadingStalled);
}

void ReadAloudService::noteRefusedStart(const audiocore::OutputCause cause) {
  if (state_.load() != State::Idle) return;
  outputCause_ = cause;
  setError(Error::OutputFailed);
}

void ReadAloudService::toggle() {
  if (userPaused_.load()) {
    resume();
  } else {
    pause();
  }
}

ReadAloudService::Step ReadAloudService::step() const {
  if (state_.load() == State::Idle || userPaused_.load() || !awaitingAudio_) return Step::None;
  if (!outputUp_.load() || waiting_) return Step::Output;
  // Held for the first highlight, the sound waits only for the page: the step popup goes, and the page paint that
  // removes it draws the highlight. The reader's watch counts this wait because no step is shown.
  if (heldForShade_) return Step::None;
  if (mode_ == Mode::Narration) return Step::Narration;  // a track opens, and may seek
  // The model loads once; later the voice waits only for its next sentence.
  return state_.load() == State::Loading ? Step::Voice : Step::None;
}

size_t ReadAloudService::stepText(const Step step, char* out, const size_t cap) {
  if (!out || cap == 0) return 0;
  out[0] = '\0';
  const char* text = "";
  switch (step) {
    case Step::None:
      break;
    case Step::Output:
      return OUTPUT_LINK.progressText(out, cap);
    case Step::Voice:
      text = tr(STR_TTS_LOADING);
      break;
    case Step::Narration:
      text = tr(STR_TTS_STEP_NARRATION);
      break;
  }
  const int written = snprintf(out, cap, "%s", text);
  if (written <= 0) return 0;
  return std::min(static_cast<size_t>(written), cap - 1);
}

void ReadAloudService::setReaderOpen(const bool open) {
  readerOpen_ = open;
  request_ = ReaderRequest::None;
}

bool ReadAloudService::isAffectedBy(const std::string& path) const {
  // No book recorded: any change may be to it.
  return isActive() && (bookPath_.empty() || audiobook::affectsPath(path, bookPath_));
}

Playing ReadAloudService::playing() const {
  const uint64_t packed = playing_.load();
  if (packed == UINT64_MAX) return {};
  return {static_cast<uint32_t>(packed >> 32), static_cast<uint32_t>(packed & 0xFFFFFFFFu), true};
}

bool ReadAloudService::isSynthesizingOrPlaying() const {
  const State s = state_.load();
  if (s == State::Idle) return false;
  // Paused before the output came up: nothing runs until the user resumes.
  if (isPaused() && !outputUp_.load()) return false;
  if (s == State::Loading) return true;
  return streamOn_.load() || (synthWorking_.load() && !synthBlocked_.load()) || (waiting_ && !isPaused());
}

bool ReadAloudService::speechBufferBelow(const uint32_t ms) const {
  const bool moreComing = synthWorking_.load() || slotQueued_.load() > 0;
  return moreComing && bufferedSamples_.load() < static_cast<int32_t>(ms * (HalAudio::SAMPLE_RATE / 1000));
}

// ---------------------------------------------------------------------------
// Queue

bool ReadAloudService::enqueue(const SpeechItem& utterance) {
  if (state_.load() == State::Idle || !slotMutex_ || mode_ == Mode::Narration) return false;
  const char* text = utterance.text ? utterance.text : "";
  bool queued = false;
  const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
  xSemaphoreTake(mutex, portMAX_DELAY);
  // After a flush the write index can catch up with the slot the synth task still reads in place.
  const bool full = slotQueued_.load() + (slotTaken_ >= 0 ? 1 : 0) >= static_cast<int>(SLOT_COUNT) ||
                    (slotTaken_ >= 0 && slotWrite_ == static_cast<uint8_t>(slotTaken_));
  if (!full) {
    Slot& slot = slots_[slotWrite_];
    const size_t length = utf8Boundary(text, SLOT_TEXT_BYTES - 1);
    slot.generation = generation_.load();
    slot.id = utterance.id;
    slot.silenceMs = utterance.silenceMs;
    slot.textLength = static_cast<uint16_t>(length);
    memcpy(slot.text, text, length);
    slot.text[length] = '\0';
    slotWrite_ = static_cast<uint8_t>((slotWrite_ + 1) % SLOT_COUNT);
    slotQueued_++;
    pending_++;
    queued = true;
  }
  // Under the mutex: the synth task clears synthAlive_ under it before deleting itself.
  if (queued && synthAlive_.load() && synthTask_) xTaskNotifyGive(synthTask_);
  xSemaphoreGive(mutex);
  return queued;
}

uint32_t ReadAloudService::flush() {
  if (mode_ == Mode::Narration) return narrate(nullptr, 0);
  if (!slotMutex_) return generation_.load();
  const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
  xSemaphoreTake(mutex, portMAX_DELAY);
  // Bumping the generation makes the running synthesis abort and the output task drop what is
  // buffered. The message buffer is not reset: a task may be blocked on it.
  const uint32_t generation = ++generation_;
  pending_ -= slotQueued_.load();
  slotRead_ = slotWrite_;
  slotQueued_ = 0;
  xSemaphoreGive(mutex);
  revision_++;
  return generation;
}

bool ReadAloudService::takeSlot(Slot*& slot) {
  bool found = false;
  const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
  xSemaphoreTake(mutex, portMAX_DELAY);
  while (slotQueued_.load() > 0) {
    const uint8_t index = slotRead_;
    slotRead_ = static_cast<uint8_t>((slotRead_ + 1) % SLOT_COUNT);
    slotQueued_--;
    if (slots_[index].generation != generation_.load()) {
      pending_--;
      continue;
    }
    slotTaken_ = static_cast<int8_t>(index);
    synthWorking_ = true;  // under the mutex, so the queue never looks empty and idle at once
    slot = &slots_[index];
    found = true;
    break;
  }
  xSemaphoreGive(mutex);
  return found;
}

void ReadAloudService::releaseSlot() {
  const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
  xSemaphoreTake(mutex, portMAX_DELAY);
  slotTaken_ = -1;
  synthWorking_ = false;
  xSemaphoreGive(mutex);
}

// ---------------------------------------------------------------------------
// Output state machine (main loop)

void ReadAloudService::stopStream() {
  if (!streamOn_.load()) return;
  // The output task finishes its current write first; the stream must not stop under it.
  streamOn_ = false;
  const unsigned long start = millis();
  while (outBusy_.load() && millis() - start < PAUSE_WAIT_MS) vTaskDelay(pdMS_TO_TICKS(5));
  OUTPUT_LINK.stopStream(user());
  endsAtStreamOff_ = sentEnds_.load();
  revision_++;
}

void ReadAloudService::tick() {
  const State s = state_.load();
  if (s == State::Idle) {
    // A task that did not stop in time has gone since: free what it was using. No blocking join
    // here, so a task that never exits cannot stall every loop.
    if (tasksStuck_ && !synthAlive_.load() && !outAlive_.load() && !narrReaderAlive_.load()) {
      tasksStuck_ = false;
      synthTask_ = nullptr;
      outTask_ = nullptr;
      narrReaderTask_ = nullptr;
      releaseEngine();
      releaseSpeakerIfStopped();
    }
    return;
  }
  if (s == State::Loading) {
    // The output comes up before the voice loads.
    if (!outputUp_.load()) {
      tickOutput();
      return;
    }
    loadStep();
    return;
  }

  const Error error = lastError();
  if (error != Error::None && !isPauseReason(error)) {
    stop();  // the engine failed in a task
    return;
  }
  tickOutput();
}

void ReadAloudService::tickOutput() {
  using audiocore::Verdict;
  const unsigned long now = millis();
  if (isPaused()) {
    OUTPUT_LINK.cancel(user());
    waiting_ = false;
    stopStream();
    drainedSinceMs_ = 0;
    return;
  }

  if (streamOn_.load()) {
    const audiocore::OutputPoll p = OUTPUT_LINK.poll(user());
    if (p.verdict == Verdict::Refused) {
      pauseForOutput(p.cause);
    } else if (p.verdict == Verdict::None) {
      LOG_ERR("TTS", "Output lease dropped while streaming");
      pauseForOutput(audiocore::OutputCause::ModuleBusy);
    } else if (pending_.load() <= 0 && bufferedSamples_.load() <= 0) {
      // Nothing left to say: close the stream after a while so the amplifier turns off. The next
      // stream asks to continue on the same link.
      if (drainedSinceMs_ == 0) drainedSinceMs_ = now;
      if (now - drainedSinceMs_ > DRAIN_STOP_MS) {
        stopStream();
        nextKind_ = audiocore::RequestKind::Continue;
      }
    } else {
      drainedSinceMs_ = 0;
    }
    return;
  }

  drainedSinceMs_ = 0;
  // A session brings its output up first, before anything is queued. With nothing to say it holds
  // no request; a request that failed meanwhile still pauses it.
  if (outputUp_.load() && pending_.load() <= 0 && bufferedSamples_.load() <= 0) {
    const audiocore::OutputPoll p = OUTPUT_LINK.poll(user());
    if (p.verdict == Verdict::Refused) {
      pauseForOutput(p.cause);
      return;
    }
    OUTPUT_LINK.cancel(user());
    waiting_ = false;
    return;
  }

  audiocore::OutputPoll p = OUTPUT_LINK.poll(user());
  if (p.verdict == Verdict::None) {
    p = OUTPUT_LINK.request(user(), nextKind_);
    if (p.verdict == Verdict::Refused) {
      pauseForOutput(p.cause);
      return;
    }
    waiting_ = true;
    awaitingAudio_ = true;  // the reader says what it waits for, also after the output dropped
    revision_++;
    return;
  }
  if (p.verdict == Verdict::Working) return;
  if (p.verdict == Verdict::Refused) {
    // Before the output first came up, the session stays open and paused; resume() asks again.
    pauseForOutput(p.cause);
    return;
  }

  // Ready: this session holds the output.
  if (waiting_) revision_++;  // the step shown moves on
  waiting_ = false;
  if (!outputUp_.exchange(true)) {
    LOG_INF("TTS", "Output up after %lu ms", static_cast<unsigned long>(now - sessionStartedMs_));
    revision_++;
    if (narrReaderAlive_.load() && narrReaderTask_) xTaskNotifyGive(narrReaderTask_);  // it may read now
  }
  nextKind_ = audiocore::RequestKind::Continue;

  // Start with about a second buffered, or when the first utterance is complete, or when nothing
  // more is coming.
  const bool moreComing = synthWorking_.load() || slotQueued_.load() > 0;
  const bool prebuffered = bufferedSamples_.load() >= static_cast<int32_t>(PREBUFFER_SAMPLES) ||
                           sentEnds_.load() != endsAtStreamOff_ || !moreComing;
  if (!prebuffered || bufferedSamples_.load() <= 0) return;
  if (holdForShade_) {
    if (!heldForShade_) {
      heldForShade_ = true;
      shadeHeldSinceMs_ = now;
      LOG_INF("TTS", "Sound ready after %lu ms: waits for the first highlight",
              static_cast<unsigned long>(now - sessionStartedMs_));
      revision_++;
    }
    return;
  }
  const audiocore::OutputCause cause = OUTPUT_LINK.startStream(user());
  if (cause != audiocore::OutputCause::None) {
    pauseForOutput(cause);
    return;
  }
  streamOn_ = true;
  awaitingAudio_ = false;
  revision_++;
}

// The reason shows until resume(), which asks for the output again; nothing resumes by itself.
void ReadAloudService::pauseForOutput(const audiocore::OutputCause cause) {
  userPaused_ = true;
  outputCause_ = cause;
  setError(Error::OutputFailed);
  waiting_ = false;
  OUTPUT_LINK.cancel(user());
  stopStream();
  LOG_ERR("TTS", "Paused: output cause %u", static_cast<unsigned>(cause));
  revision_++;
}

// ---------------------------------------------------------------------------
// Synthesis task

void ReadAloudService::synthEntry(void* self) { static_cast<ReadAloudService*>(self)->synthLoop(); }

bool ReadAloudService::stale(const uint32_t generation) const {
  return quit_.load() || generation != generation_.load();
}

bool ReadAloudService::sendMessage(const MessageType type, const uint32_t generation, const uint32_t id,
                                   const int16_t* samples, const size_t count, UtteranceRun* run) {
  alignas(4) uint8_t buffer[sizeof(MessageHeader) + SAMPLES_PER_MESSAGE * sizeof(int16_t)];
  const MessageHeader header{type, 0, static_cast<uint16_t>(count), generation, id};
  memcpy(buffer, &header, sizeof(header));
  if (count) memcpy(buffer + sizeof(header), samples, count * sizeof(int16_t));
  const size_t length = sizeof(header) + count * sizeof(int16_t);
  int64_t blockedAt = 0;
  for (;;) {
    if (stale(generation)) {
      synthBlocked_ = false;
      if (blockedAt && run) run->blockedUs += nowUs() - blockedAt;
      return false;
    }
    if (xMessageBufferSend(messages_, buffer, length, WAIT_TICKS) == length) break;
    if (!blockedAt) {
      blockedAt = nowUs();
      synthBlocked_ = true;  // the buffer is full: not working until the output task takes some
    }
  }
  const int64_t now = nowUs();
  if (blockedAt) {
    synthBlocked_ = false;
    if (run) run->blockedUs += now - blockedAt;
  }
  if (type == MessageType::Pcm) {
    bufferedSamples_ += static_cast<int32_t>(count);
    if (run) {
      run->outSamples += static_cast<uint32_t>(count);
      if (run->firstOutUs == 0) run->firstOutUs = now;
    }
  }
  return true;
}

bool ReadAloudService::sendSamples(const int16_t* samples, size_t count, UtteranceRun& run) {
  while (count > 0) {
    const size_t n = std::min(count, SAMPLES_PER_MESSAGE);
    if (!sendMessage(MessageType::Pcm, run.generation, run.id, samples, n, &run)) return false;
    samples += n;
    count -= n;
  }
  return true;
}

bool ReadAloudService::drainPipeline(UtteranceRun& run) {
  for (;;) {
    const size_t n = run.pipeline->read(run.out, SAMPLES_PER_MESSAGE);
    if (n == 0) return true;
    if (!sendSamples(run.out, n, run)) return false;
  }
}

bool ReadAloudService::feedEngine(const float* pcm, size_t count, UtteranceRun& run) {
  while (count > 0) {
    const size_t n = std::min<size_t>(count, sizeof(run.pcm) / sizeof(run.pcm[0]));
    toPcm16(pcm, run.pcm, n, gain_);
    run.pipeline->write(run.pcm, n, 1);
    if (!drainPipeline(run)) return false;
    pcm += n;
    count -= n;
  }
  return true;
}

bool ReadAloudService::feedSilence(uint32_t engineSamples, UtteranceRun& run) {
  while (engineSamples > 0) {
    const size_t n = std::min<size_t>(engineSamples, sizeof(run.pcm) / sizeof(run.pcm[0]));
    memset(run.pcm, 0, n * sizeof(run.pcm[0]));  // write() filters in place
    run.pipeline->write(run.pcm, n, 1);
    if (!drainPipeline(run)) return false;
    engineSamples -= static_cast<uint32_t>(n);
  }
  return true;
}

int ReadAloudService::onPcm(const float* pcm, const long count, void* user) {
  auto* run = static_cast<UtteranceRun*>(user);
  ReadAloudService& self = *run->service;
  if (self.stale(run->generation)) {
    run->aborted = true;
    return 1;
  }
  run->engineSamples += static_cast<uint32_t>(count);
  if (!self.feedEngine(pcm, static_cast<size_t>(count), *run)) {
    run->aborted = true;
    return 1;
  }
  vTaskDelay(1);  // keeps core 0's idle task running when synthesis is slower than real time
  return 0;
}

int ReadAloudService::onIds(const int32_t* ids, const int count, void* user) {
  auto* run = static_cast<UtteranceRun*>(user);
  ReadAloudService& self = *run->service;
  if (self.stale(run->generation)) {
    run->aborted = true;
    return 1;
  }
  const uint32_t rate = static_cast<uint32_t>(self.engine_->model.sample_rate);
  if (run->chunks++ > 0 && !self.feedSilence(ENGINE_GAP_MS * rate / 1000, *run)) {
    run->aborted = true;
    return 1;
  }
  run->idCount += count;
  // A short first chunk starts the sound sooner, but only when nothing is buffered to cover it.
  const int first = self.bufferedSamples_.load() <= 0 ? FIRST_CHUNK_FRAMES : CHUNK_FRAMES;
  const long result = vtts_synthesize_stream_ex(&self.engine_->model, ids, count, self.lengthScale_, first,
                                                CHUNK_FRAMES, onPcm, run, self.arena_, self.arenaBytes_);
  if (result < 0 && !run->aborted) {
    run->failed = true;
    run->engineError = static_cast<int>(result);
    return 1;
  }
  return run->aborted ? 1 : 0;
}

bool ReadAloudService::speakText(const Slot& slot, UtteranceRun& run) {
  const int chunks = vtts_text_to_ids_ex(slot.text, engine_->workspace, &engine_->options, onIds, &run);
  if (chunks < 0 && !run.aborted && !run.failed) {
    run.failed = true;
    run.engineError = chunks;
  }
  // An engine that keeps failing without a sound would race the highlight through the book in
  // silence: end the session so the reader shows why. One odd sentence is only skipped.
  if (run.failed && run.engineSamples == 0) {
    if (++silentFailures_ >= MAX_SILENT_FAILURES) setError(Error::EngineInitFailed);
  } else if (!run.aborted) {
    silentFailures_ = 0;
  }
  return !run.aborted;
}

void ReadAloudService::speakUtterance(const Slot& slot, audiobook::PcmPipeline& pipeline) {
  UtteranceRun run{};
  run.service = this;
  run.pipeline = &pipeline;
  run.generation = slot.generation;
  run.id = slot.id;
  run.startUs = nowUs();
  if (stale(run.generation)) {
    pending_--;
    return;
  }
  if (!sendMessage(MessageType::Marker, run.generation, run.id, nullptr, 0, &run)) {
    pending_--;
    return;
  }

  bool completed = false;
  if (slot.textLength == 0) {
    // A page with nothing to read: silence, so the reader's position keeps moving.
    memset(run.out, 0, sizeof(run.out));
    // At least a few samples, so the utterance still reaches the output and retires.
    constexpr uint16_t MIN_SILENCE_MS = 20;
    uint32_t remaining =
        static_cast<uint32_t>(std::max(slot.silenceMs, MIN_SILENCE_MS)) * (HalAudio::SAMPLE_RATE / 1000);
    completed = true;
    while (remaining > 0 && completed) {
      const size_t n = std::min<size_t>(remaining, SAMPLES_PER_MESSAGE);
      completed = sendMessage(MessageType::Pcm, run.generation, run.id, run.out, n, &run);
      remaining -= static_cast<uint32_t>(n);
    }
  } else if (speakText(slot, run)) {
    // vtts joins its text chunks with a gap; the same gap ends the utterance.
    const uint32_t rate = static_cast<uint32_t>(engine_->model.sample_rate);
    completed = feedSilence(ENGINE_GAP_MS * rate / 1000, run);
    if (completed) {
      pipeline.finish();
      completed = drainPipeline(run);
    }
  }
  if (completed && sendMessage(MessageType::End, run.generation, run.id, nullptr, 0, &run)) {
    sentEnds_++;
  } else {
    completed = false;
    pipeline.reset();  // audio of a stale or stopped utterance must not leak into the next
    pending_--;
  }
  logUtterance(run, completed, slot);
}

void ReadAloudService::logUtterance(const UtteranceRun& run, const bool completed, const Slot& slot) {
  const int64_t endUs = nowUs();
  const uint32_t rate = static_cast<uint32_t>(engine_->model.sample_rate);
  const uint32_t engineMs = static_cast<uint32_t>(static_cast<uint64_t>(run.engineSamples) * 1000 / rate);
  const uint32_t outMs = run.outSamples / (HalAudio::SAMPLE_RATE / 1000);
  // Time spent waiting for room in the message buffer is not synthesis time.
  const int64_t synthUs = std::max<int64_t>(endUs - run.startUs - run.blockedUs, 0);
  const uint32_t synthMs = static_cast<uint32_t>(synthUs / 1000);
  const float rtf = engineMs > 0 ? static_cast<float>(synthMs) / static_cast<float>(engineMs) : 0.0f;
  const uint32_t firstMs = run.firstOutUs ? static_cast<uint32_t>((run.firstOutUs - run.startUs) / 1000) : 0;
  const int32_t low = lowWaterSamples_.exchange(INT32_MAX);
  const int lowMs = low == INT32_MAX ? -1 : low / static_cast<int32_t>(HalAudio::SAMPLE_RATE / 1000);
  const uint32_t underruns = underruns_.load();
  const uint32_t newUnderruns = underruns - loggedUnderruns_;
  loggedUnderruns_ = underruns;
  vtts_par_stats_t par{};
  vtts_par_get_stats(&par, 1);
  totalUtterances_++;
  totalEngineMs_ += engineMs;
  totalSynthMs_ += synthMs;
  LOG_INF("TTS",
          "u%u %s cp=%u ids=%d eng=%ums out=%ums syn=%ums rtf=%.2f req=%.2f first=%ums low=%dms und=%u wait=%ums",
          static_cast<unsigned>(run.id),
          run.failed  ? "err"
          : completed ? "ok"
                      : "abort",
          codepoints(slot.text), run.idCount, static_cast<unsigned>(engineMs), static_cast<unsigned>(outMs),
          static_cast<unsigned>(synthMs), rtf, rtf * pipelineSpeed_, static_cast<unsigned>(firstMs), lowMs,
          static_cast<unsigned>(newUnderruns), static_cast<unsigned>(par.wait_us / 1000));
  if (run.failed) LOG_ERR("TTS", "u%u engine error %d", static_cast<unsigned>(run.id), run.engineError);
}

void ReadAloudService::runSelfTest() {
  constexpr const char* TEXT =
      "The quick brown fox jumps over the lazy dog. Reading aloud turns every sentence into speech.";
  struct Run {
    ReadAloudService* service;
    uint32_t hash;
    uint32_t samples;
    bool failed;
    int16_t pcm[1024];
  };
  static_assert(sizeof(Run) < 4096, "self-test state is on the task stack");
  Run run{this, FNV1A_SEED, 0, false, {}};
  uint32_t hashes[2] = {}, counts[2] = {}, millisUsed[2] = {};
  for (int pass = 0; pass < 2; pass++) {
    vtts_par_enable(pass == 1 && parOk_ ? 1 : 0);
    run.hash = FNV1A_SEED;
    run.samples = 0;
    run.failed = false;
    const int64_t startUs = nowUs();
    vtts_text_to_ids_ex(
        TEXT, engine_->workspace, &engine_->options,
        [](const int32_t* ids, const int count, void* user) -> int {
          auto* r = static_cast<Run*>(user);
          ReadAloudService& self = *r->service;
          const long result = vtts_synthesize_stream_ex(
              &self.engine_->model, ids, count, self.lengthScale_, FIRST_CHUNK_FRAMES, CHUNK_FRAMES,
              [](const float* pcm, const long n, void* u) -> int {
                auto* rr = static_cast<Run*>(u);
                for (long done = 0; done < n;) {
                  const size_t k =
                      std::min<size_t>(static_cast<size_t>(n - done), sizeof(rr->pcm) / sizeof(rr->pcm[0]));
                  toPcm16(pcm + done, rr->pcm, k, rr->service->gain_);
                  rr->hash = fnv1a(rr->hash, rr->pcm, k);
                  rr->samples += static_cast<uint32_t>(k);
                  done += static_cast<long>(k);
                }
                vTaskDelay(1);
                return rr->service->quit_.load() ? 1 : 0;
              },
              r, self.arena_, self.arenaBytes_);
          if (result < 0) r->failed = true;
          return result < 0 ? 1 : 0;
        },
        &run);
    hashes[pass] = run.hash;
    counts[pass] = run.samples;
    millisUsed[pass] = static_cast<uint32_t>((nowUs() - startUs) / 1000);
    if (run.failed) LOG_ERR("TTS", "Selftest: synthesis failed on pass %d", pass + 1);
  }
  vtts_par_enable(config_.cores == 2 && parOk_ ? 1 : 0);
  const float seconds = static_cast<float>(counts[1]) / static_cast<float>(engine_->model.sample_rate);
  LOG_INF("TTS", "Selftest: 1 core hash %08x %u samples %u ms; 2 cores hash %08x %u samples %u ms (rtf %.2f); %s%s",
          static_cast<unsigned>(hashes[0]), static_cast<unsigned>(counts[0]), static_cast<unsigned>(millisUsed[0]),
          static_cast<unsigned>(hashes[1]), static_cast<unsigned>(counts[1]), static_cast<unsigned>(millisUsed[1]),
          seconds > 0 ? millisUsed[1] / 1000.0f / seconds : 0.0f,
          hashes[0] == hashes[1] && counts[0] == counts[1] ? "MATCH" : "MISMATCH",
          parOk_ ? "" : " (second core unavailable)");
}

void ReadAloudService::selfTestRequest() {
  if (state_.load() != State::Active || mode_ == Mode::Narration) {
    LOG_INF("TTS", "Selftest: start read-aloud first");
    return;
  }
  selfTest_ = true;
  const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
  xSemaphoreTake(mutex, portMAX_DELAY);
  if (synthAlive_.load() && synthTask_) xTaskNotifyGive(synthTask_);
  xSemaphoreGive(mutex);
}

void ReadAloudService::synthLoop() {
  {
    // Scoped so the destructor runs before vTaskDeleteWithCaps, which never returns.
    audiobook::PcmPipeline pipeline;
    if (!pipeline.configure(static_cast<uint32_t>(engine_->model.sample_rate), pipelineSpeed_)) {
      LOG_ERR("TTS", "OOM: speed pipeline");
      setError(Error::NotEnoughMemory);  // tick() stops the session
    } else {
      while (!quit_.load()) {
        if (selfTest_.exchange(false)) {
          runSelfTest();
          continue;
        }
        Slot* slot = nullptr;
        if (!takeSlot(slot)) {
          ulTaskNotifyTake(pdTRUE, WAIT_TICKS);
          continue;
        }
        speakUtterance(*slot, pipeline);
        releaseSlot();
      }
    }
    synthStackFree_ = uxTaskGetStackHighWaterMark(nullptr);
  }
  synthBlocked_ = false;
  {
    // Under the slot mutex, so a notify from the main loop never reaches a deleted task.
    const SemaphoreHandle_t mutex = static_cast<SemaphoreHandle_t>(slotMutex_);
    xSemaphoreTake(mutex, portMAX_DELAY);
    synthAlive_ = false;
    xSemaphoreGive(mutex);
  }
  // A short-lived ESP-IDF helper task deletes this one and frees its stack.
  vTaskDeleteWithCaps(nullptr);
}

// ---------------------------------------------------------------------------
// Output task: message buffer -> HalAudio

void ReadAloudService::outputEntry(void* self) { static_cast<ReadAloudService*>(self)->outputLoop(); }

// Never logs: its stack is small. It only updates counters.
void ReadAloudService::outputLoop() {
  uint8_t* const receive = receive_;
  MessageHeader header{};
  bool havePending = false;
  size_t offset = 0;  // samples of the pending Pcm message already written
  int64_t lastWriteUs = 0;
  while (!quit_.load()) {
    if (!havePending) {
      outBusy_ = false;
      const size_t n = xMessageBufferReceive(messages_, receive, receiveBytes(), WAIT_TICKS);
      if (n < sizeof(MessageHeader)) continue;
      memcpy(&header, receive, sizeof(header));
      havePending = true;
      offset = 0;
    }
    if (header.generation != generation_.load()) {
      // Left over from before a flush. An End still retires its utterance.
      // Only the unwritten part: the written part was subtracted as it went out.
      if (header.type == MessageType::Pcm) bufferedSamples_ -= static_cast<int32_t>(header.samples - offset);
      if (header.type == MessageType::End) pending_--;
      havePending = false;
      continue;
    }
    if (header.type == MessageType::End) {
      finishedId_ = header.id;
      pending_--;
      revision_++;
      havePending = false;
      continue;
    }

    // Marker and Pcm wait for the stream. Busy is raised before streamOn_ is read, and
    // stopStream() clears streamOn_ before reading busy, so one of them always sees the other.
    outBusy_ = true;
    if (!streamOn_.load()) {
      outBusy_ = false;
      lastWriteUs = 0;
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    if (header.type == MessageType::Marker) {
      playing_ = (static_cast<uint64_t>(header.generation) << 32) | header.id;
      revision_++;
      havePending = false;
      continue;
    }

    if (offset == 0) {
      const int64_t gap = lastWriteUs ? nowUs() - lastWriteUs : 0;
      if (gap > UNDERRUN_GAP_US && gap < UNDERRUN_GAP_MAX_US) underruns_++;
      const int32_t left = bufferedSamples_.load() - header.samples;
      if (left < lowWaterSamples_.load()) lowWaterSamples_ = left;
    }
    const int16_t* samples = reinterpret_cast<const int16_t*>(receive + sizeof(MessageHeader)) + offset;
    // The control center changes the volume live.
    const size_t wrote = halAudio.write(samples, header.samples - offset, SETTINGS.audio.volume);
    lastWriteUs = nowUs();
    offset += wrote;
    bufferedSamples_ -= static_cast<int32_t>(wrote);
    // A short write means the module stopped clocking: the rest is retried, and the output counts
    // the stall.
    if (offset >= header.samples) havePending = false;
  }
  outBusy_ = false;
  outStackFree_ = uxTaskGetStackHighWaterMark(nullptr);
  outAlive_ = false;
  vTaskDeleteWithCaps(nullptr);
}

}  // namespace readaloud

#endif
