#pragma once

// The reader side of read-aloud (CROSSPOINT_TTS): where reading stands, which sentences are
// queued, and how the view follows the sentence being spoken.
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
#include <ShadeOwed.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "ReadAloudNarration.h"
#include "audio/ReadAlongService.h"
#include "audio/ReadAloudService.h"
#include "audio/ReadAloudSettings.h"

class GfxRenderer;

namespace readaloud {

class ReadAloudReader {
 public:
  // What the reader shows while a tick runs.
  struct Context {
    Section* section = nullptr;  // the displayed chapter, if it is loaded
    int spine = 0;               // the displayed chapter's index
    int page = -1;               // section->currentPage, or -1 without a section
    ReaderRenderSpec spec;       // the layout of the displayed chapter, for a chapter that is not shown
    bool covered = false;        // another screen or the toolbar is over the page: the view must not move
  };

  // The sentence being spoken, in chapter offsets. Words that overlap [start, end) are marked.
  struct Highlight {
    bool valid = false;
    uint16_t spine = 0;
    uint32_t start = 0;
    uint32_t end = 0;
    uint64_t unit = audiocore::NO_UNIT;  // the sentence or clip it marks (audiocore::unitKey)
  };

  // What the reader must do after a tick; it holds the render lock.
  struct Action {
    enum class Show : uint8_t { Keep, Page, Spine };
    Show show = Show::Keep;         // follow the speech: another page of this chapter, or another chapter
    int page = 0;                   // Show::Page
    uint16_t spine = 0;             // Show::Spine
    uint32_t offset = 0;            // Show::Spine
    bool repaintHighlight = false;  // the highlight moved on the displayed page
    bool jumped = false;            // a start or a skip moved it: show it at once
    bool extendBuild = false;       // the displayed chapter is a partial cache that must grow
    bool stopped = false;           // the session ended: clear the highlight and repaint
    bool clean = false;             // the speech went quiet after highlight repaints: clean the panel
    Error error = Error::None;      // why, when it was not on purpose
  };

  bool active() const { return active_; }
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
  bool following() const { return following_; }
  // The view stays where the user put it (a restart after a settings change while browsing).
  void stopFollowing() { following_ = false; }
  const Highlight& highlight() const { return highlight_; }
  // The unit whose highlight the page owes (audiocore::shadeTarget), or audiocore::NO_UNIT.
  uint64_t shadeTarget() const;
  // The target was not the highlight of the last page paint, and is not a unit that needs none.
  bool shadeOwed() const { return audiocore::shadeOwed(shadeTarget(), shown_.load(), settled_); }
  // The unit the reader moved to last needs no highlight: the readiness wait, a picture page or the style Off.
  void settleShade() {
    if (movedTo_ != audiocore::NO_UNIT) settled_ = movedTo_;
  }
  // Render task, under the render lock: a page paint drew with `unit` as the highlight. Whether its words were
  // on that page or not, the page now shows what there is to show of it.
  void noteShown(const uint64_t unit) const { shown_ = unit; }
  // The highlight of the last page paint, for the log.
  uint64_t shownUnit() const { return shown_.load(); }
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
  // The view moves to the reading position and following starts again. The caller shows it.
  void resumeFollowing(int spine, int page);
  // Reading goes on at the start of this paragraph or the one before (back), or the next one. The
  // voice stays loaded and a paused session stays paused. False when there is nowhere to go.
  bool skipParagraph(const Context& view, bool forward);

  // The text of a popup for a failed start or an unexpected stop.
  static std::string errorText(Error error, VoiceId voice);
  // The note that the voice could not keep up at the session's speed, so some sentences were not highlighted.
  std::string voiceNoteText() const;
  // The sentence highlight is repainted this many times on one page; read and cleared at a turn.
  uint16_t takeHighlightRepaints();
  void countHighlightRepaint() { ++highlightRepaints_; }
  // A highlight move the screen did not show: the page owes the clean a pause or stop gives it,
  // without counting toward the cleanup after many repaints.
  void oweHighlightClean() {
    if (highlightRepaints_ == 0) highlightRepaints_ = 1;
  }
  // A restart on the same page keeps the count the page has taken.
  void addHighlightRepaints(const uint16_t count) { highlightRepaints_ += count; }

 private:
  struct Meta {
    uint32_t id = 0;
    uint16_t spine = 0;
    uint32_t start = 0;
    uint32_t end = 0;
    int pageHint = -1;  // layout at queue time; only for a silent page
    bool silence = false;
  };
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
  int pageOf(const Meta& meta, const Context& view) const;
  bool touchesPage(uint16_t spine, uint32_t start, uint32_t end, const Context& view) const;
  void followTo(const Meta& meta, const Context& view, Action& action);
  void showPlaying(const Meta& meta, const Context& view, Action& action);
  void resumeIfShowing(const Context& view);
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
  bool active_ = false;
  bool following_ = true;
  // A turn is owed: the chapter was not loaded, or the page was covered, when the sentence began.
  bool followPending_ = false;
  bool paused_ = false;  // the service was paused at the last tick
  // After a start or a skip the first sentence queued stands in as playing, so the highlight shows
  // it while the voice loads or the session is paused.
  bool jumped_ = false;
  bool endOfBook_ = false;
  uint32_t generation_ = 0;
  uint32_t nextId_ = 1;

  // Where the next words come from.
  uint16_t cursorSpine_ = 0;
  uint32_t cursorOffset_ = 0;
  int cursorPageMin_ = 0;          // never read pages before this one in the cursor chapter
  uint32_t cursorPageLayout_ = 0;  // the layout cursorPageMin_ counts pages in; another layout drops it
  uint32_t layout_ = 0;            // the displayed layout's signature, set each tick
  bool relayoutPending_ = false;   // the layout changed; the follower adopts the rebuilt page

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
  Meta playing_;
  bool havePlaying_ = false;
  uint32_t lastPlayingId_ = 0;
  Highlight highlight_;
  uint64_t movedTo_ = audiocore::NO_UNIT;                    // the unit of generation_ the reader moved to last
  uint64_t settled_ = audiocore::NO_UNIT;                    // the last unit that needs no highlight
  mutable std::atomic<uint64_t> shown_{audiocore::NO_UNIT};  // render task writes (noteShown), loop task reads

  // The last page the follower showed, and the last view checked for a way back to the speech.
  int followSpine_ = -1;
  int followPage_ = -1;
  int checkedSpine_ = -1;
  int checkedPage_ = -1;
  uint16_t highlightRepaints_ = 0;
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
