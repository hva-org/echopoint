#pragma once

// Read-aloud (CROSSPOINT_TTS, Metalio only): speaks sentences with the vtts engine through the
// same audio output as audiobooks. The two never play together.
//
// Ownership: the main loop calls every method except the status getters, which any task may call.
// While a session is open two FreeRTOS tasks run. The synthesis task takes queued utterances,
// turns text into speech, runs it through the speed pipeline and puts 16 kHz PCM in a message
// buffer. The output task takes it out and writes it to HalAudio.
//
// The caller (the reader) owns the text and the position. It keeps a few utterances queued and
// reads playing() to follow the sentence being spoken, also while another screen is on top. After
// a jump it calls flush() and queues the new text; ids from an older generation are stale.

#if CROSSPOINT_TTS

#if !CROSSPOINT_AUDIOBOOK
#error "CROSSPOINT_TTS needs CROSSPOINT_AUDIOBOOK (read-aloud shares the audio output)"
#endif

#include <HalStorage.h>
#include <ReadAloudSpeed.h>
#include <freertos/FreeRTOS.h>
#include <freertos/message_buffer.h>
#include <freertos/semphr.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace audiobook {
class PcmPipeline;
}

namespace readaloud {

enum class VoiceId : uint8_t { EnS, EnM, ViS, ViM, ViEnS, ViEnM };
inline constexpr uint8_t VOICE_COUNT = 6;

struct Config {
  VoiceId voice = VoiceId::EnS;
  Method method = Method::Sonic;
  uint8_t speedIndex = 1;  // into audiobook::PLAYBACK_SPEEDS
  uint8_t cores = 2;       // 1 or 2
};

enum class Error : uint8_t {
  None,
  VoiceFileMissing,
  LexiconFileMissing,
  LexiconImportFailed,
  NotEnoughMemory,
  EngineInitFailed,
  OutputFailed,
};

// Loading: the model is read from the card across tick() calls. Active: the tasks run.
enum class State : uint8_t { Idle, Loading, Active };

struct SpeechItem {
  uint32_t id = 0;
  const char* text = "";   // UTF-8; copied by enqueue()
  uint16_t silenceMs = 0;  // with empty text: this much silence (a page with nothing to read)
};

struct Playing {
  uint32_t gen = 0;
  uint32_t id = 0;
  bool valid = false;
};

using ImportProgress = void (*)(uint8_t percent, void* user);

class ReadAloudService {
 public:
  static ReadAloudService& instance();

  // Logs which engine kernels are linked. Once, at boot.
  static void logBoot();
  // The file `voice` needs in the /voices/ folder of the card, without the folder. For messages.
  static const char* voiceFileName(VoiceId voice);

  // Checks the voice file and the word list. Sets needsImport() when the flash copy is missing
  // or differs from /voices/lex_en.bin. Reads up to 64 KB of the card.
  Error prepare(const Config& config);
  bool needsImport() const { return needsImport_; }
  // Copies /voices/lex_en.bin into flash. Blocks the main loop for about 20 s, so show progress.
  // Refused while audio streams or a session is open.
  Error importLexicon(ImportProgress progress, void* user);

  // Opens a session: closes an open audiobook, allocates, and starts reading the model (state
  // Loading); the rest follows in tick(). Returns None when loading began. Later problems show in
  // state() (back to Idle) and lastError(). Needs prepare() to have passed without needsImport().
  Error start(const Config& config);
  // Stops the tasks and the stream and frees everything. Safe in any state. Blocks up to about 3 s.
  void stop();

  // A session paused while loading stays silent until resume().
  void pause();
  void resume();
  void toggle();

  // What other screens (the control center) ask of the open reader, which acts on it in its next
  // tick. The latest request wins.
  enum class ReaderRequest : uint8_t { None, Start, Back, Forward };
  // A reader that can read aloud is open, also under another screen. Clears the request.
  void setReaderOpen(bool open);
  bool readerOpen() const { return readerOpen_; }
  void request(ReaderRequest r) { request_ = r; }
  ReaderRequest pendingRequest() const { return request_; }
  ReaderRequest takeRequest() {
    const ReaderRequest r = request_;
    request_ = ReaderRequest::None;
    return r;
  }

  // Loading, output bring-up, prebuffering, stream start and stop. Main loop, every pass.
  void tick();

  // Queues text to speak. False when the queue is full or no session is open. Copies the text.
  bool enqueue(const SpeechItem& utterance);
  // Drops everything queued and buffered. Returns the new generation.
  uint32_t flush();

  // Logs the hash of one fixed sentence at one and at two cores. Runs between utterances.
  void selfTestRequest();

  // --- status, readable from any task ---
  State state() const { return state_.load(); }
  // A session exists: loading, playing or paused.
  bool isActive() const { return state_.load() != State::Idle; }
  // The book being read, so a change to another book leaves the session alone. Main loop only.
  void setBookPath(const std::string& path) { bookPath_ = path; }
  // True when changing `path` (a file or folder) changes the book being read.
  bool isAffectedBy(const std::string& path) const;
  bool isPaused() const { return userPaused_.load(); }
  uint32_t generation() const { return generation_.load(); }
  // The utterance whose audio started last. Valid only for the current generation.
  Playing playing() const;
  // The id of the utterance that was played to its end last.
  uint32_t finishedId() const { return finishedId_.load(); }
  // Queued, being synthesized, or buffered utterances.
  int outstanding() const { return pending_.load(); }
  // Writing PCM, or synthesizing; false while paused with a full buffer.
  bool isSynthesizingOrPlaying() const;
  // Synthesis is working or has sentences queued, and less than `ms` of speech is ready to play.
  // False while synthesis waits for the reader to queue more (at its queue limit).
  bool speechBufferBelow(uint32_t ms) const;
  Error lastError() const { return static_cast<Error>(lastError_.load()); }
  // Percent of the model read while Loading.
  uint8_t loadPercent() const;
  // Changes on every observable change.
  uint32_t revision() const { return revision_.load(); }

 private:
  ReadAloudService() = default;

  enum class MessageType : uint8_t { Marker, Pcm, End };
  struct MessageHeader {
    MessageType type;
    uint8_t reserved;
    uint16_t samples;  // Pcm: 16-bit samples that follow
    uint32_t generation;
    uint32_t id;
  };
  struct Slot;
  struct Engine;
  struct UtteranceRun;

  // --- main loop ---
  bool allocateSession();
  void freeSession();
  void loadStep();
  void finishLoading();
  bool startTasks();
  bool joinTasks();
  void releaseEngine();
  void fail(Error error);
  void tickOutput();
  void stopStream();
  void setError(Error error);
  void logSessionEnd();

  static void synthEntry(void* self);
  static void outputEntry(void* self);
  void synthLoop();
  void outputLoop();

  // --- synthesis task ---
  bool takeSlot(Slot*& slot);
  void releaseSlot();
  bool stale(uint32_t generation) const;
  bool sendMessage(MessageType type, uint32_t generation, uint32_t id, const int16_t* samples, size_t count,
                   UtteranceRun* run);
  bool sendSamples(const int16_t* samples, size_t count, UtteranceRun& run);
  bool feedEngine(const float* pcm, size_t count, UtteranceRun& run);
  bool feedSilence(uint32_t engineSamples, UtteranceRun& run);
  bool drainPipeline(UtteranceRun& run);
  bool speakText(const Slot& slot, UtteranceRun& run);
  void speakUtterance(const Slot& slot, audiobook::PcmPipeline& pipeline);
  void logUtterance(const UtteranceRun& run, bool completed, const Slot& slot);
  void runSelfTest();
  static int onIds(const int32_t* ids, int count, void* user);
  static int onPcm(const float* pcm, long count, void* user);

  // --- main loop state ---
  Config config_;
  bool needsImport_ = false;
  bool tasksStuck_ = false;
  bool waiting_ = false;  // bringing the output up
  unsigned long waitStartedMs_ = 0;
  bool waitHeadphones_ = false;
  unsigned long drainedSinceMs_ = 0;
  uint32_t endsAtStreamOff_ = 0;  // sentEnds_ when the stream last stopped
  unsigned long sessionStartedMs_ = 0;
  unsigned long loadStartedMs_ = 0;
  HalFile modelFile_;
  uint8_t* loadBuffer_ = nullptr;  // internal-RAM bounce buffer for the card reads, while loading
  size_t modelBytes_ = 0;
  size_t modelLoaded_ = 0;
  size_t arenaBytes_ = 0;
  size_t arenaReserve_ = 0;
  size_t runtimeBytes_ = 0;
  size_t lexBytes_ = 0;
  float lengthScale_ = 1.0f;
  float pipelineSpeed_ = 1.0f;
  float gain_ = 1.0f;
  bool parOk_ = false;
  bool outStage_ = false;
  bool fastScratch_ = false;
  uint8_t batteryAtStart_ = 0;

  // --- shared with the tasks ---
  std::atomic<State> state_{State::Idle};
  std::atomic<bool> userPaused_{false};
  std::string bookPath_;                         // main loop only
  bool readerOpen_ = false;                      // main loop only
  ReaderRequest request_ = ReaderRequest::None;  // main loop only
  uint8_t silentFailures_ = 0;                   // synth task only: utterances in a row that failed with no sound
  std::atomic<uint32_t> generation_{0};
  // Utterances queued, being synthesized, or buffered. Each enqueue is retired exactly once: by
  // flush() (still queued), by the synthesis task (stale or stopped), or by the output task
  // (its End message, of any generation).
  std::atomic<int32_t> pending_{0};
  std::atomic<uint64_t> playing_{UINT64_MAX};  // generation << 32 | id
  std::atomic<uint32_t> finishedId_{0};
  std::atomic<uint8_t> lastError_{static_cast<uint8_t>(Error::None)};
  std::atomic<uint32_t> revision_{0};
  std::atomic<bool> quit_{false};
  std::atomic<bool> streamOn_{false};
  std::atomic<bool> outBusy_{false};
  std::atomic<bool> synthAlive_{false};
  std::atomic<bool> outAlive_{false};
  std::atomic<bool> synthWorking_{false};  // holds a slot
  std::atomic<bool> synthBlocked_{false};  // waiting for room in the message buffer
  std::atomic<bool> selfTest_{false};
  std::atomic<int32_t> bufferedSamples_{0};  // 16 kHz samples sent and not yet written or dropped
  std::atomic<int32_t> lowWaterSamples_{INT32_MAX};
  std::atomic<uint32_t> underruns_{0};
  std::atomic<uint32_t> sentEnds_{0};
  std::atomic<uint32_t> stalledMs_{0};
  std::atomic<uint32_t> totalUtterances_{0};
  std::atomic<uint32_t> totalEngineMs_{0};
  std::atomic<uint32_t> totalSynthMs_{0};
  std::atomic<uint32_t> synthStackFree_{0};
  std::atomic<uint32_t> outStackFree_{0};
  uint32_t loggedUnderruns_ = 0;  // synthesis task only

  // Slot ring, under slotMutex_.
  uint8_t slotRead_ = 0;
  uint8_t slotWrite_ = 0;
  std::atomic<int> slotQueued_{0};
  int8_t slotTaken_ = -1;

  Engine* engine_ = nullptr;
  uint8_t* model_ = nullptr;
  uint8_t* arena_ = nullptr;
  uint8_t* messageStorage_ = nullptr;
  uint8_t* runtime_ = nullptr;
  uint8_t* fast_ = nullptr;
  uint8_t* stage_ = nullptr;
  Slot* slots_ = nullptr;
  StaticMessageBuffer_t messageControl_{};
  MessageBufferHandle_t messages_ = nullptr;
  void* slotMutex_ = nullptr;  // SemaphoreHandle_t
  TaskHandle_t synthTask_ = nullptr;
  TaskHandle_t outTask_ = nullptr;
};

}  // namespace readaloud

#define READ_ALOUD readaloud::ReadAloudService::instance()

#endif
