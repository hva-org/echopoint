#pragma once

// The reader side of read-aloud (CROSSPOINT_TTS): where reading stands and which sentences are
// queued. How the view follows the sentence being spoken is in PageFollower.h.
//
// The reading position is {chapter, offset} and does not depend on the page on screen. Page turns
// only move the view. A session starts at the displayed page, feeds whole sentences to the
// service from the chapter cache, and turns the page when the next sentence starts on another
// page. A view that leaves the spoken sentence stops following until it lands there again or the
// user asks to go back. Reading goes on while another screen covers the page; the view catches up
// when the page is shown again.
//
// A book with its own narration plays that instead (ReadAloudNarration.h): the service walks the
// clips of whole chapters, and the reader maps the clip playing to its sentence and hands over the
// next chapter's clips when asked.
//
// Everything runs on the main loop, under the render lock the caller holds.

#if CROSSPOINT_TTS

#include <Epub.h>
#include <Epub/ReaderRenderSpec.h>
#include <Epub/Section.h>
#include <ReadAloudText.h>

#include <memory>
#include <string>
#include <vector>

#include "PageFollower.h"
#include "ReadAloudNarration.h"
#include "audio/ReadAlongService.h"
#include "audio/ReadAloudService.h"
#include "audio/ReadAloudSettings.h"

class GfxRenderer;

namespace readaloud {

class ReadAloudReader : public PageFollower {
 public:
  // The last prepare() was for the book's narration, not the voice.
  bool narrated() const { return narrated_; }
  Feature feature() const { return narrated_ ? Feature::Narration : Feature::Voice; }
  // The feature a start that names none uses (the control center's Play): readaloud::defaultFeature() for
  // this book. Reads the package once per book.
  Feature chooseFeature(const Epub& epub);
  // The highlight style of the last prepare()'s feature.
  HighlightStyle highlightStyle() const;
  // The narration of `epub`, read once per book.
  const NarrationInfo& narrationInfo(const Epub& epub) { return narration_.inspect(epub); }
  VoiceId voice() const { return voice_; }
  // The session's speed, into audiobook::PLAYBACK_SPEEDS. Like voice(), it stays after the session ends.
  uint8_t speedIndex() const { return config_.speedIndex; }

  // Readies `feature`: the book's narration, which must play, or the voice for `epub` and the saved
  // choices, whose files it checks. `sampleWords` are the words of the displayed page, for choosing the
  // language of an untagged book. Then needsImport() may ask for importWordList() before start().
  Error prepare(const Epub& epub, const std::vector<Word>& sampleWords, Feature feature);
  bool needsImport() const { return !narrated_ && READ_ALOUD_VOICE.needsImport(); }
  // Copies the English word list into flash with a progress popup drawn straight onto the frame. It
  // blocks the loop for about 20 s: the caller holds the render lock for it.
  Error importWordList(GfxRenderer& renderer);
  // Claims the speaker for the last prepare()'s feature (a playing audiobook stops) and opens the audio
  // bus. Called without the render lock, before start().
  void takeSpeaker();
  // Opens a session with the voice of the last prepare(). It reads from `offset` in chapter
  // `spine`, not before page `minPage` of it. The view is what is on screen now.
  Error start(const std::shared_ptr<Epub>& epub, GfxRenderer& renderer, const Context& view, uint16_t spine,
              uint32_t offset, int minPage);
  // Ends the session. The service stops too.
  void stop();

  // One loop pass: the external stop, the view check, the sentence now speaking, the feeder.
  Action tick(const Context& view);

  // The reading position: the sentence being spoken, or the next one queued.
  bool readingPosition(uint16_t& spine, uint32_t& offset) const;
  // Reading goes on at the start of this paragraph or the one before (back), or the next one. The
  // voice stays loaded and a paused session stays paused. False when there is nowhere to go.
  bool skipParagraph(const Context& view, bool forward);

  // The text of a popup for a failed start or an unexpected stop.
  static std::string errorText(Error error, VoiceId voice);
  // The note that the voice could not keep up at the session's speed, so some sentences were not highlighted.
  std::string voiceNoteText() const;

 private:
  enum class Feed : uint8_t { Queued, Wait, ChapterDone, Failed };

  Feed feedOnce(const Context& view, Action& action, int room);
  Feed feedFrom(Section& section, bool complete, bool displayed, int room, Action& action);
  // Opens the cache of `spine` in the displayed layout, remembering a miss for a while.
  bool openCached(Section& section, int spine, const ReaderRenderSpec& spec);
  void setPageMin(int page);
  bool advanceChapter(const Context& view, Action& action);
  bool enqueueSentence(const Utterance& sentence, int page);
  bool enqueueSilence(uint32_t offset, int page);
  void remember(const Meta& meta);
  const Meta* find(uint32_t id) const;
  bool jumpTo(uint16_t spine, uint32_t offset, int minPage);
  void finish();

  // --- narration ---
  void narrationTick(const Context& view, Action& action);
  // A new run from the clip at `offset` of `spine`, or from the next narrated chapter. False when
  // no narration is left.
  bool narrateFrom(uint16_t spine, uint32_t offset);
  NarrationSpinePtr heldSpine(int spine) const;
  static Meta clipMeta(const NarrationSpine& spine, uint32_t clip);

  static constexpr size_t META_RING = 16;
  static constexpr int MAX_QUEUED = 3;
  static constexpr int MAX_FEED_PAGES = 4;
  static constexpr int MAX_SKIP_PAGES = 4;  // pages searched for a paragraph start
  static constexpr uint16_t MAX_CODEPOINTS = 400;
  static constexpr uint16_t SILENT_PAGE_MS = 1500;

  std::shared_ptr<Epub> epub_;
  GfxRenderer* renderer_ = nullptr;
  VoiceId voice_ = VoiceId::EnS;
  Config config_;
  // After a start or a skip the first sentence queued stands in as playing, so the highlight shows
  // it while the voice loads or the session is paused.
  bool jumped_ = false;
  bool endOfBook_ = false;
  uint32_t nextId_ = 1;

  // Where the next words come from.
  uint16_t cursorSpine_ = 0;
  uint32_t cursorOffset_ = 0;
  int cursorPageMin_ = 0;          // never read pages before this one in the cursor chapter
  uint32_t cursorPageLayout_ = 0;  // the layout cursorPageMin_ counts pages in; another layout drops it

  // A chapter cache that was not there: not opened again for MISS_RETRY_MS in the same layout.
  int missSpine_ = -1;
  uint32_t missLayout_ = 0;
  unsigned long missMs_ = 0;
  uint8_t failedLoads_ = 0;   // consecutive failed loads of one page
  bool feedWaiting_ = false;  // the last feed had to wait; retried after FEED_RETRY_MS
  unsigned long feedWaitMs_ = 0;

  Meta ring_[META_RING];
  size_t ringCount_ = 0;
  size_t ringNext_ = 0;
  uint32_t lastPlayingId_ = 0;

  int loggedWaitSpine_ = -1;
  int loggedFailedSpine_ = -1;
  int loggedFailedPage_ = -1;

  std::vector<Word> words_;
  std::vector<Utterance> sentences_;

  NarrationBook narration_;
  bool narrated_ = false;
  bool started_ = false;  // a session started in this book: chooseFeature() keeps its feature
  Feature lastStarted_ = Feature::Voice;
  // The chapters the narration may still play: the one playing up to the last one queued.
  std::vector<NarrationSpinePtr> held_;
  int32_t answeredAfter_ = -1;  // the service's last request for a next chapter, answered
  int32_t nextSearch_ = -1;     // the chapter to try next for that request; -1 when none is open
  Meta jumpMeta_;               // the first clip of a start or a skip
};

}  // namespace readaloud

#endif
