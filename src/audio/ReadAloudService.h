#pragma once

// Read-aloud (CROSSPOINT_TTS, Metalio only): speaks sentences with the vtts engine through the
// same audio output as audiobooks. The two never play together.
//
// The session (ReadAloudSession.h, READ_ALOUD) holds the state, the transport and the output; this
// engine (READ_ALOUD_VOICE) starts it and produces its audio. While a session is open two FreeRTOS
// tasks run. The synthesis task takes queued utterances, turns text into speech, runs it through the
// speed pipeline and puts 16 kHz PCM in a message buffer. The output task takes it out and writes it
// to HalAudio.
//
// The caller (the reader) owns the text and the position. It keeps a few utterances queued and
// reads playing() to follow the sentence being spoken, also while another screen is on top. After
// a jump it calls flush() and queues the new text; ids from an older generation are stale.
//
// A book with its own narration (EPUB 3 Media Overlays) plays that instead of a voice (READ_ALONG):
// a narration session has no voice to load. Its reader task walks the clips of whole chapters and
// reads their audio from the EPUB; its decoder task decodes it and feeds the same output task,
// utterance by utterance, one clip each. The reader hands it a chapter's clips and, when asked, the
// next one.
//
// Ownership: the main loop calls every method, except the SessionEngine status ones (ReadAloudSession.h).

#if CROSSPOINT_TTS

#include <HalStorage.h>
#include <NarrationMemory.h>
#include <ReadAloudSpeed.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "MarkedPcmOutput.h"
#include "ReadAloudSession.h"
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

struct Config {
  VoiceId voice = VoiceId::EnS;
  Method method = Method::Sonic;
  uint8_t speedIndex = 1;  // into audiobook::PLAYBACK_SPEEDS
  uint8_t cores = 2;       // 1 or 2
};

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

struct SpeechItem {
  uint32_t id = 0;
  const char* text = "";   // UTF-8; copied by enqueue()
  uint16_t silenceMs = 0;  // with empty text: this much silence (a page with nothing to read)
};

using ImportProgress = void (*)(uint8_t percent, void* user);

class ReadAloudService final : public SessionEngine {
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

  // --- narration ---
  // For a narrated book instead of prepare(): no voice or word list is needed.
  void prepareNarration() { needsImport_ = false; }
  // Opens a narration session (closes an open audiobook, takes the audio channel), with start()'s
  // output refusal. It is Active at once; the reader task reads nothing before the output is up, and
  // nothing plays before narrate().
  Error startNarration(const NarrationConfig& config);
  // Plays from clip `clip` of `spine`, dropping what was playing; null stops. Returns the new
  // generation.
  uint32_t narrate(const NarrationSpinePtr& spine, uint32_t clip);
  // The chapter whose successor the narration needs next, or -1. Main loop.
  int32_t narrationWantsNextAfter() const { return narrWantAfter_.load(); }
  // The chapter that follows chapter `after` (as asked), or null when `after` is the last one with
  // narration. Ignored when the generation or the request has moved on.
  void queueNextSpine(uint32_t generation, int32_t after, const NarrationSpinePtr& next);
  // Which memory figure stopped the last narration start, and by how much, for its message. Its `which`
  // is None when no floor was short: a PSRAM shortage, or a failure while playing. Main loop.
  audiocore::Shortfall narrationShortfall() const { return narrationShortfall_; }

  // Queues text to speak. False when the queue is full or no voice session is open. Copies the text.
  bool enqueue(const SpeechItem& utterance);
  // Drops everything queued and buffered (with narration: stops the run). Returns the new generation.
  uint32_t flush();

  // Logs the hash of one fixed sentence at one and at two cores. Runs between utterances.
  void selfTestRequest();

  // Percent of the model read while Loading.
  uint8_t loadPercent() const;

  // --- SessionEngine ---
  Feature feature() const override { return mode_ == Mode::Narration ? Feature::Narration : Feature::Voice; }
  bool tasksAlive() const override { return synthAlive_.load() || narrReaderAlive_.load(); }
  void forgetTasks() override;
  void loadStep() override;
  void release() override;
  void logEnd() override;
  bool working() const override { return synthWorking_.load(); }
  bool moreComing() const override { return synthWorking_.load() || slotQueued_.load() > 0; }
  int held() const override { return mode_ == Mode::Narration && synthWorking_.load() ? 1 : 0; }
  void onOutputUp() override;
  Step waitStep() const override;

 private:
  Error startTts(const Config& config);
  Error startNarrationSession(const NarrationConfig& config);
  ReadAloudService();

  enum class Mode : uint8_t { Tts, Narration };
  using MessageType = MarkedPcmOutput::MessageType;
  struct Slot;
  struct Engine;
  struct UtteranceRun;

  // --- main loop ---
  bool allocateSession();
  void freeSession();
  void resetSessionCounters();
  void finishLoading();
  bool startTasks();
  void fail(Error error);

  static void synthEntry(void* self);
  void synthLoop();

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

  // The session's, shared with this engine's tasks.
  MarkedPcmOutput& out_;
  std::atomic<bool>& quit_;
  std::atomic<uint32_t>& revision_;
  const std::atomic<bool>& outputUp_;

  // --- main loop state ---
  Mode mode_ = Mode::Tts;  // set before the tasks start
  Config config_;
  bool needsImport_ = false;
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
  uint8_t silentFailures_ = 0;               // synth task only: utterances in a row that failed with no sound
  audiocore::Shortfall narrationShortfall_;  // main loop
  std::atomic<bool> synthAlive_{false};      // the synthesis task, or the narration decoder
  std::atomic<bool> narrReaderAlive_{false};
  // Holds a slot; with narration, clips remain in this generation (narrate() sets it, the decoder
  // clears it after the last clip, under slotMutex_).
  std::atomic<bool> synthWorking_{false};
  std::atomic<bool> selfTest_{false};
  std::atomic<uint32_t> totalUtterances_{0};
  std::atomic<uint32_t> totalEngineMs_{0};
  std::atomic<uint32_t> totalSynthMs_{0};
  std::atomic<uint32_t> synthStackFree_{0};
  uint32_t loggedUnderruns_ = 0;  // synthesis task only

  // Slot ring, under slotMutex_.
  uint8_t slotRead_ = 0;
  uint8_t slotWrite_ = 0;
  std::atomic<int> slotQueued_{0};
  int8_t slotTaken_ = -1;

  Engine* engine_ = nullptr;
  uint8_t* model_ = nullptr;
  uint8_t* arena_ = nullptr;
  uint8_t* runtime_ = nullptr;
  uint8_t* fast_ = nullptr;
  uint8_t* stage_ = nullptr;
  Slot* slots_ = nullptr;
  void* slotMutex_ = nullptr;  // SemaphoreHandle_t
  TaskHandle_t synthTask_ = nullptr;

  // Narration: what narrate() and queueNextSpine() hand the reader task, under slotMutex_.
  NarrationShared* narr_ = nullptr;
  std::atomic<int32_t> narrWantAfter_{-1};
  TaskHandle_t narrReaderTask_ = nullptr;
};

}  // namespace readaloud

#define READ_ALOUD_VOICE readaloud::ReadAloudService::instance()
// The narration's engine. The same object until the narration moves to its own engine.
#define READ_ALONG readaloud::ReadAloudService::instance()

#endif
