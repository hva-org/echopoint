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
//
// A book with its own narration (EPUB 3 Media Overlays) plays that instead of a voice: a narration
// session has no voice to load. Its reader task walks the clips of whole chapters and reads their
// audio from the EPUB; its decoder task decodes it and feeds the same output task, utterance by
// utterance, one clip each. The reader hands it a chapter's clips and, when asked, the next one.

#if CROSSPOINT_TTS

#if !CROSSPOINT_AUDIOBOOK
#error "CROSSPOINT_TTS needs CROSSPOINT_AUDIOBOOK (read-aloud shares the audio output)"
#endif

#include <AudioOwnerCore.h>
#include <HalStorage.h>
#include <NarrationMemory.h>
#include <OutputPolicy.h>
#include <ReadAloudSpeed.h>
#include <freertos/FreeRTOS.h>
#include <freertos/message_buffer.h>
#include <freertos/semphr.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ReadAloudSettings.h"

namespace audiobook {
class PcmPipeline;
}
namespace mediaoverlay {
struct Clip;
}

namespace readaloud {

enum class VoiceId : uint8_t { EnS, EnM, ViS, ViM, ViEnS, ViEnM };
inline constexpr uint8_t VOICE_COUNT = 6;
// The larger voice of each language: Voice size M.
inline constexpr bool isVoiceSizeM(const VoiceId voice) {
  return voice == VoiceId::EnM || voice == VoiceId::ViM || voice == VoiceId::ViEnM;
}

// The speaker user a feature plays as.
constexpr audiocore::AudioUser userOf(const Feature feature) {
  return feature == Feature::Narration ? audiocore::AudioUser::ReadAlong : audiocore::AudioUser::ReadAloud;
}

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
  OutputFailed,  // paused, or refused at start, for an output cause (outputCause())
  NarrationNoMemory,
  NarrationUnreadable,        // the narration's audio or clips could not be read
  NarrationAudioUnsupported,  // a codec the player has no decoder for
  NarrationEnded,             // no narration from the reading position on
  LowMemory,                  // paused: the reader could not follow the speech for lack of memory
  ShadingStalled,             // paused: the page did not show the highlight of the unit read, or of a start's first
};

// The reason a session paused, not why it failed: it keeps the session, and resume() or stop() clears it.
inline bool isPauseReason(const Error error) {
  return error == Error::OutputFailed || error == Error::LowMemory || error == Error::ShadingStalled;
}

// A chapter's narration clips, in SMIL order, in PSRAM. Shared by the reader and the narration
// tasks, so a chapter stays loaded while either still uses it.
struct NarrationSpine {
  uint16_t spine = 0;
  uint32_t count = 0;
  mediaoverlay::Clip* clips = nullptr;  // PSRAM, owned
  // A copy of `count` clips in PSRAM; null without the memory.
  static std::shared_ptr<const NarrationSpine> copyOf(uint16_t spine, const mediaoverlay::Clip* clips, uint32_t count);
  NarrationSpine() = default;
  NarrationSpine(const NarrationSpine&) = delete;
  NarrationSpine& operator=(const NarrationSpine&) = delete;
  ~NarrationSpine();
};
using NarrationSpinePtr = std::shared_ptr<const NarrationSpine>;

// One audio file of the narration: a stored entry of the EPUB, read in place.
struct NarrationTrack {
  uint32_t offset = 0;  // of its data in the EPUB file
  uint32_t size = 0;
  bool mp4 = false;  // MP4 (AAC); otherwise MP3
};

struct NarrationConfig {
  std::string bookPath;  // the EPUB file
  std::vector<NarrationTrack> tracks;
  uint8_t speedIndex = 1;  // into audiobook::PLAYBACK_SPEEDS; 1x is the narrator's own pace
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

  // Opens a session: closes an open audiobook, takes the audio channel, allocates, and waits in
  // state Loading for the output; the model is read once it is up, in tick(). Returns None when the
  // session opened. An output that cannot work (no bus, no headphones paired) refuses with
  // OutputFailed before the audiobook is closed. Later problems show in state() (back to Idle) and
  // lastError(). Needs prepare() to have passed without needsImport().
  Error start(const Config& config);
  // Stops the tasks and the stream and frees everything. Safe in any state. Blocks up to about 3 s.
  // Gives the speaker back once the tasks have stopped: a task that would not stop keeps it, so the
  // next claim by another feature tries the stop again.
  void stop();
  // A task did not stop and still holds the session's buffers and audio channel.
  bool tasksStuck() const { return tasksStuck_; }

  // --- narration ---
  // For a narrated book instead of prepare(): no voice or word list is needed.
  void prepareNarration() { needsImport_ = false; }
  // Opens a narration session (closes an open audiobook, takes the audio channel), with start()'s
  // output refusal. It is Active at once; the reader task reads nothing before the output is up, and
  // nothing plays before narrate().
  Error startNarration(const NarrationConfig& config);
  bool narrating() const { return mode_ == Mode::Narration; }
  // The feature of the open session; the voice while none is open.
  Feature feature() const { return narrating() ? Feature::Narration : Feature::Voice; }
  // Plays from clip `clip` of `spine`, dropping what was playing; null stops. Returns the new
  // generation.
  uint32_t narrate(const NarrationSpinePtr& spine, uint32_t clip);
  // The chapter whose successor the narration needs next, or -1. Main loop.
  int32_t narrationWantsNextAfter() const { return narrWantAfter_.load(); }
  // The chapter that follows chapter `after` (as asked), or null when `after` is the last one with
  // narration. Ignored when the generation or the request has moved on.
  void queueNextSpine(uint32_t generation, int32_t after, const NarrationSpinePtr& next);

  // A session paused while loading stays silent until resume().
  void pause();
  void resume();
  void toggle();
  // Pauses for `cause` (a search, an output change) with OutputFailed, so the reason shows until
  // resume(). A session already paused for an output reason takes the newer one; an Idle session, or
  // one the user paused, is left alone.
  void pauseFor(audiocore::OutputCause cause);
  // The reader could not follow the speech for lack of memory: pauses with LowMemory and the figures for its
  // message. A session that is idle or already paused is left alone. Main loop; may wait for the stream to stop.
  void pauseForMemory(size_t internalFree, size_t internalLargest);
  // The page did not show the highlight of the unit read, or of a held start's first unit: pauses with
  // ShadingStalled. Same rules as pauseForMemory().
  void pauseForShading();
  // A start keeps its sound, once ready, until the reader lets it go: the page has shown the first unit's
  // highlight, or owes none. A resume clears the hold; the session's own stream restarts never wait. Main loop.
  bool waitsForShade() const { return heldForShade_; }
  void releaseFirstSound();
  // Idle only: keeps why a start was refused (OutputFailed with `cause`) for the control center.
  void noteRefusedStart(audiocore::OutputCause cause);
  // Gives the speaker back unless a session is open or a task that would not stop still holds its
  // buffers and audio channel.
  void releaseSpeakerIfStopped();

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

  // Queues text to speak. False when the queue is full or no voice session is open. Copies the text.
  bool enqueue(const SpeechItem& utterance);
  // Drops everything queued and buffered (with narration: stops the run). Returns the new generation.
  uint32_t flush();

  // Logs the hash of one fixed sentence at one and at two cores. Runs between utterances.
  void selfTestRequest();

  // What a start or a resume waits for until its first audio plays: the output, the voice's model
  // or the narration's track. None without a session, while paused, and once the audio plays. Main
  // loop.
  enum class Step : uint8_t { None, Output, Voice, Narration };
  Step step() const;
  // The step as the status popup and the control center say it; Output is the output's progress
  // with its seconds left. Returns the length written.
  static size_t stepText(Step step, char* out, size_t cap);
  // A session waits for its first audio (the voice loads, the output comes up) and is not paused: the panels
  // offer no start then. A session paused while loading is paused, not starting. Main loop.
  bool isStarting() const { return isActive() && !isPaused() && (state() == State::Loading || step() != Step::None); }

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
  // Queued, being synthesized, or buffered utterances; with narration, also while clips remain.
  int outstanding() const { return pending_.load() + (mode_ == Mode::Narration && synthWorking_.load() ? 1 : 0); }
  // Writing PCM, or synthesizing; false while paused with a full buffer.
  bool isSynthesizingOrPlaying() const;
  // Synthesis is working or has sentences queued, and less than `ms` of speech is ready to play.
  // False while synthesis waits for the reader to queue more (at its queue limit).
  bool speechBufferBelow(uint32_t ms) const;
  Error lastError() const { return static_cast<Error>(lastError_.load()); }
  // Why the output failed or refused, for the text of an OutputFailed error. A
  // start, resume() and stop() clear it.
  audiocore::OutputCause outputCause() const { return outputCause_.load(); }
  // Which memory figure stopped the last narration start, and by how much, for its message. Its `which`
  // is None when no floor was short: a PSRAM shortage, or a failure while playing. Main loop.
  audiocore::Shortfall narrationShortfall() const { return narrationShortfall_; }
  // Internal RAM when the reader paused the session for memory (LowMemory), in KB. Main loop.
  struct LowMemoryFigures {
    uint16_t freeKb = 0;
    uint16_t largestKb = 0;
  };
  LowMemoryFigures lowMemoryFigures() const { return lowMemory_; }
  // Percent of the model read while Loading.
  uint8_t loadPercent() const;
  // Changes on every observable change.
  uint32_t revision() const { return revision_.load(); }

 private:
  Error startTts(const Config& config);
  Error startNarrationSession(const NarrationConfig& config);
  ReadAloudService() = default;

  enum class Mode : uint8_t { Tts, Narration };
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
  // The output task's copy of one message.
  static size_t receiveBytes();

  // --- main loop ---
  bool allocateSession();
  void freeSession();
  void resetSessionCounters();
  void loadStep();
  void finishLoading();
  bool startTasks();
  bool joinTasks();
  void releaseEngine();
  void fail(Error error);
  // The feature this session plays as: ReadAlong for a narration, else ReadAloud.
  audiocore::AudioUser user() const;
  // Before the speaker claim: opens the bus and checks the settings. OutputFailed with the cause.
  Error checkOutput();
  // After the claim, before the session's buffers: takes the audio channel.
  Error holdOutput();
  void tickOutput();
  void pauseForOutput(audiocore::OutputCause cause);
  void stopStream();
  void setError(Error error);
  void logSessionEnd();

  static void synthEntry(void* self);
  static void outputEntry(void* self);
  void synthLoop();
  void outputLoop();

  // --- narration (ReadAloudNarrationPlayer.cpp) ---
  struct NarrationShared;
  bool allocateNarration();
  void freeNarration();
  bool startNarrationTasks();
  void logNarrationEnd();
  static void narrationReaderEntry(void* self);
  static void narrationDecoderEntry(void* self);
  void narrationReaderLoop();
  void narrationDecoderLoop();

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
  Mode mode_ = Mode::Tts;  // set before the tasks start
  Config config_;
  bool needsImport_ = false;
  bool tasksStuck_ = false;
  bool waiting_ = false;        // bringing the output up
  bool awaitingAudio_ = false;  // a start or resume whose first audio has not played yet
  // The next output request: Start for a new session, Play after a resume, Continue for the
  // session's own stream restarts.
  audiocore::RequestKind nextKind_ = audiocore::RequestKind::Start;
  bool holdForShade_ = false;  // a start's sound waits for its first highlight (releaseFirstSound())
  bool heldForShade_ = false;  // the sound is ready and waits only for that
  unsigned long drainedSinceMs_ = 0;
  unsigned long shadeHeldSinceMs_ = 0;
  uint32_t endsAtStreamOff_ = 0;  // sentEnds_ when the stream last stopped
  unsigned long sessionStartedMs_ = 0;
  unsigned long loadStartedMs_ = 0;
  unsigned long loadChunkMaxMs_ = 0;  // the slowest voice chunk of this load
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
  std::atomic<audiocore::OutputCause> outputCause_{audiocore::OutputCause::None};
  audiocore::Shortfall narrationShortfall_;  // main loop
  LowMemoryFigures lowMemory_;               // main loop
  std::atomic<uint32_t> revision_{0};
  std::atomic<bool> quit_{false};
  std::atomic<bool> streamOn_{false};
  // The output came up in this session. Until then nothing loads: the voice model waits, and the
  // narration reader task reads nothing.
  std::atomic<bool> outputUp_{false};
  std::atomic<bool> outBusy_{false};
  std::atomic<bool> synthAlive_{false};  // the synthesis task, or the narration decoder
  std::atomic<bool> outAlive_{false};
  std::atomic<bool> narrReaderAlive_{false};
  // Holds a slot; with narration, clips remain in this generation (narrate() sets it, the decoder
  // clears it after the last clip, under slotMutex_).
  std::atomic<bool> synthWorking_{false};
  std::atomic<bool> synthBlocked_{false};  // waiting for room in the message buffer
  std::atomic<bool> selfTest_{false};
  std::atomic<int32_t> bufferedSamples_{0};  // 16 kHz samples sent and not yet written or dropped
  std::atomic<int32_t> lowWaterSamples_{INT32_MAX};
  std::atomic<uint32_t> underruns_{0};
  std::atomic<uint32_t> sentEnds_{0};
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
  uint8_t* receive_ = nullptr;  // output task
  uint8_t* runtime_ = nullptr;
  uint8_t* fast_ = nullptr;
  uint8_t* stage_ = nullptr;
  Slot* slots_ = nullptr;
  StaticMessageBuffer_t messageControl_{};
  MessageBufferHandle_t messages_ = nullptr;
  void* slotMutex_ = nullptr;  // SemaphoreHandle_t
  TaskHandle_t synthTask_ = nullptr;
  TaskHandle_t outTask_ = nullptr;

  // Narration: what narrate() and queueNextSpine() hand the reader task, under slotMutex_.
  NarrationShared* narr_ = nullptr;
  std::atomic<int32_t> narrWantAfter_{-1};
  TaskHandle_t narrReaderTask_ = nullptr;
};

}  // namespace readaloud

#define READ_ALOUD readaloud::ReadAloudService::instance()

#endif
