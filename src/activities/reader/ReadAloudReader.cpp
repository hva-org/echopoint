#include "ReadAloudReader.h"

#if CROSSPOINT_TTS

#include <Arduino.h>
#include <ClipWalker.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <MediaOverlay.h>
#include <PcmPipeline.h>
#include <Txt.h>

#include <algorithm>
#include <cstdio>
#include <optional>

#include "CrossPointSettings.h"
#include "ReadAloudPageWords.h"
#include "audio/AudioOutput.h"
#include "audio/AudioOwner.h"
#include "components/UITheme.h"

namespace readaloud {
namespace {

constexpr size_t SAMPLE_BYTES = 3000;  // enough text to tell the language of a page
constexpr uint8_t MAX_FAILED_LOADS = 3;
constexpr unsigned long MISS_RETRY_MS = 1000;
constexpr unsigned long FEED_RETRY_MS = 250;

bool known(const uint32_t offset) { return offset != UNKNOWN_OFFSET; }

const char* voiceName(const Voice voice) { return voice == Voice::Vi ? "vi" : voice == Voice::En ? "en" : "unknown"; }

// The words of the page, up to SAMPLE_BYTES of text, for language detection.
std::string sampleText(const std::vector<Word>& words) {
  std::string text;
  for (const Word& word : words) {
    if (word.flags & SKIP) continue;
    if (text.size() >= SAMPLE_BYTES) break;
    text += word.text;
    text += ' ';
  }
  return text;
}

// The language to speak: the book's tag when it has a usable one, else the page text.
Voice chooseLanguage(const Epub& epub, const std::vector<Word>& sampleWords) {
  const Voice tag = voiceForTag(epub.getLanguage());
  const Voice text = detectFromText(sampleText(sampleWords));
  Voice chosen = tag;
  // TXT and Markdown books always carry the tag "en", and a book may be tagged wrongly.
  if (tag == Voice::Unknown || Txt::isTxtOrMd(epub.getPath())) {
    chosen = text == Voice::Unknown ? Voice::En : text;
  } else if (tag == Voice::En && text == Voice::Vi) {
    chosen = Voice::Vi;
  }
  LOG_INF("TTS", "Language: book tag '%s' (%s), page text %s, speaking %s", epub.getLanguage().c_str(), voiceName(tag),
          voiceName(text), voiceName(chosen));
  return chosen;
}

VoiceId pickVoice(const VoiceChoice choice, const VoiceSize size, const Voice language) {
  const bool small = size == VoiceSize::S;
  switch (choice) {
    case VoiceChoice::English:
      return small ? VoiceId::EnS : VoiceId::EnM;
    case VoiceChoice::Vietnamese:
      return small ? VoiceId::ViS : VoiceId::ViM;
    case VoiceChoice::VietnameseEnglish:
      return small ? VoiceId::ViEnS : VoiceId::ViEnM;
    case VoiceChoice::Auto:
      break;
  }
  if (language == Voice::Vi) return small ? VoiceId::ViS : VoiceId::ViM;
  return small ? VoiceId::EnS : VoiceId::EnM;
}

struct ImportPopup {
  GfxRenderer* renderer;
  uint8_t shown = 255;
};

void showImportProgress(const uint8_t percent, void* user) {
  auto* popup = static_cast<ImportPopup*>(user);
  // Each popup is a screen refresh; ten steps are enough for a 20 s wait.
  if (percent != 100 && percent != 0 && percent / 10 == popup->shown / 10) return;
  popup->shown = percent;
  char text[80];
  snprintf(text, sizeof(text), tr(STR_TTS_PREPARING_WORD_LIST), static_cast<unsigned>(percent));
  popup->renderer->clearScreen();
  GUI.drawPopup(*popup->renderer, text);
}

}  // namespace

HighlightStyle ReadAloudReader::highlightStyle() const { return highlightFor(SETTINGS.readAloud, feature()); }

Feature ReadAloudReader::chooseFeature(const Epub& epub) {
  return defaultFeature(started_, lastStarted_, narration_.inspect(epub).status == NarrationInfo::Status::Ready);
}

Error ReadAloudReader::prepare(const Epub& epub, const std::vector<Word>& sampleWords, const Feature feature) {
  const ReadAloudSettings& settings = SETTINGS.readAloud;
  narrated_ = feature == Feature::Narration;
  config_.speedIndex = speedFor(settings, feature);
  if (narrated_) {
    // Never the voice instead: the panel offers no Start for narration that cannot play.
    const NarrationInfo::Status status = narration_.inspect(epub).status;
    if (status != NarrationInfo::Status::Ready) {
      LOG_ERR("TTS", "The narration cannot play: status %u", static_cast<unsigned>(status));
      return status == NarrationInfo::Status::AudioUnsupported ? Error::NarrationAudioUnsupported
                                                               : Error::NarrationUnreadable;
    }
    READ_ALONG.prepareNarration();
    return Error::None;
  }
  const Voice language = settings.voiceChoice == VoiceChoice::Auto ? chooseLanguage(epub, sampleWords) : Voice::Unknown;
  voice_ = pickVoice(settings.voiceChoice, settings.size, language);
  config_.voice = voice_;
  config_.method = settings.method;
  config_.cores = settings.cores;
  const Error error = READ_ALOUD_VOICE.prepare(config_);
  if (error != Error::None) LOG_ERR("TTS", "Read aloud is not ready: error %u", static_cast<unsigned>(error));
  return error;
}

Error ReadAloudReader::importWordList(GfxRenderer& renderer) {
  // The copy refuses while audio streams, so the audiobook stops first (start() would stop it anyway).
  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAloud);
  ImportPopup popup{&renderer};
  showImportProgress(0, &popup);
  const Error error = READ_ALOUD_VOICE.importLexicon(showImportProgress, &popup);
  if (error != Error::None) LOG_ERR("TTS", "The word list was not imported: error %u", static_cast<unsigned>(error));
  // Not a session: start() claims the speaker again. A stuck task from the last session keeps it.
  if (!READ_ALOUD.tasksStuck()) AUDIO_OWNER.release(audiocore::AudioUser::ReadAloud);
  return error;
}

void ReadAloudReader::takeSpeaker() {
  // The last prepare()'s feature: no session is open yet, so READ_ALOUD.feature() would give the voice.
  AUDIO_OWNER.claim(userOf(feature()));
  if (!OUTPUT_LINK.open()) LOG_ERR("TTS", "Audio bus did not open");  // start() reports it
}

Error ReadAloudReader::start(const std::shared_ptr<Epub>& epub, GfxRenderer& renderer, const Context& view,
                             const uint16_t spine, const uint32_t offset, const int minPage) {
  stop();
  Error error = Error::None;
  if (narrated_) {
    NarrationConfig narration;
    narration.bookPath = epub->getPath();
    narration.tracks = narration_.tracks();
    narration.speedIndex = config_.speedIndex;
    error = READ_ALONG.startNarration(narration);
  } else {
    error = READ_ALOUD_VOICE.start(config_);
  }
  if (error != Error::None) {
    LOG_ERR("TTS", "Read aloud did not start: error %u", static_cast<unsigned>(error));
    return error;
  }

  READ_ALOUD.setBookPath(epub->getPath());
  started_ = true;  // the control center's Play keeps this feature
  lastStarted_ = feature();
  epub_ = epub;
  renderer_ = &renderer;
  active_ = true;
  following_ = true;
  followPending_ = false;
  paused_ = false;
  jumped_ = true;
  endOfBook_ = false;
  generation_ = READ_ALOUD.generation();
  cursorSpine_ = spine;
  cursorOffset_ = offset;
  layout_ = readerRenderSpecSignature(view.spec);
  relayoutPending_ = false;
  setPageMin(std::max(0, minPage));
  missSpine_ = -1;
  failedLoads_ = 0;
  feedWaiting_ = false;
  ringCount_ = ringNext_ = 0;
  havePlaying_ = false;
  lastPlayingId_ = 0;
  highlight_ = {};
  movedTo_ = audiocore::NO_UNIT;
  settled_ = audiocore::NO_UNIT;
  shown_ = audiocore::NO_UNIT;  // unit ids start again with each session
  followSpine_ = view.spine;
  followPage_ = view.page;
  checkedSpine_ = checkedPage_ = -1;
  highlightRepaints_ = 0;
  loggedWaitSpine_ = -1;
  loggedFailedPage_ = -1;
  LOG_INF("TTS", "Reading starts at chapter %u offset %u, view chapter %d page %d%s",
          static_cast<unsigned>(cursorSpine_), static_cast<unsigned>(cursorOffset_), view.spine, view.page,
          narrated_ ? " (narration)" : "");
  if (narrated_ && !narrateFrom(spine, offset)) {
    stop();
    return Error::NarrationEnded;
  }
  return Error::None;
}

void ReadAloudReader::stop() {
  if (!active_) return;
  READ_ALOUD.stop();
  finish();
}

void ReadAloudReader::finish() {
  active_ = false;
  highlight_ = {};
  havePlaying_ = false;
  jumped_ = false;
  ringCount_ = ringNext_ = 0;
  endOfBook_ = false;
  epub_.reset();
  renderer_ = nullptr;
  std::vector<Word>().swap(words_);
  std::vector<Utterance>().swap(sentences_);
  held_.clear();
}

std::string ReadAloudReader::errorText(const Error error, const VoiceId voice) {
  char text[200];
  switch (error) {
    case Error::None:
      return {};
    case Error::VoiceFileMissing:
      snprintf(text, sizeof(text), tr(STR_TTS_ERR_VOICE_MISSING), ReadAloudService::voiceFileName(voice));
      return text;
    case Error::LexiconFileMissing:
      return tr(STR_TTS_ERR_WORD_LIST_MISSING);
    case Error::LexiconImportFailed:
      return tr(STR_TTS_ERR_WORD_LIST_IMPORT);
    case Error::NotEnoughMemory:
      return tr(STR_TTS_ERR_MEMORY);
    case Error::NarrationNoMemory: {
      // A refused start says by how much; a failure while playing has no such figure.
      const audiocore::Shortfall shortfall = READ_ALONG.narrationShortfall();
      if (shortfall.which == audiocore::MemoryShort::None) return tr(STR_TTS_ERR_NARRATION_MEMORY);
      snprintf(text, sizeof(text),
               shortfall.largestBlock() ? tr(STR_TTS_ERR_NARRATION_BLOCK_KB) : tr(STR_TTS_ERR_NARRATION_MEMORY_KB),
               static_cast<unsigned>(shortfall.haveKb), static_cast<unsigned>(shortfall.needKb));
      return text;
    }
    case Error::EngineInitFailed:
      return tr(STR_TTS_ERR_ENGINE);
    case Error::NarrationUnreadable:
      return tr(STR_TTS_ERR_NARRATION_UNREADABLE);
    case Error::NarrationAudioUnsupported:
      return tr(STR_TTS_ERR_NARRATION_AUDIO);
    case Error::LowMemory: {
      const auto held = READ_ALOUD.lowMemoryFigures();
      snprintf(text, sizeof(text), tr(STR_TTS_ERR_LOW_MEMORY), static_cast<unsigned>(held.freeKb),
               static_cast<unsigned>(held.largestKb));
      return text;
    }
    case Error::NarrationEnded:
      return tr(STR_TTS_ERR_NARRATION_ENDED);
    case Error::ShadingStalled:
      return tr(STR_TTS_ERR_SHADING_STALLED);
    case Error::OutputFailed:
      break;
  }
  // The output's own reason, in full.
  text[0] = '\0';
  OUTPUT_LINK.causeText(READ_ALOUD.outputCause(), audiobook::TextForm::Long, text, sizeof(text));
  return text;
}

std::string ReadAloudReader::voiceNoteText() const {
  char text[200];
  snprintf(text, sizeof(text), isVoiceSizeM(voice_) ? tr(STR_TTS_NOTE_VOICE_M) : tr(STR_TTS_NOTE_VOICE_S),
           static_cast<double>(audiobook::playbackSpeed(config_.speedIndex)));
  return text;
}

uint64_t ReadAloudReader::shadeTarget() const {
  if (!active_) return audiocore::NO_UNIT;
  const Playing playing = READ_ALOUD.playing();
  return audiocore::shadeTarget({playing.valid, playing.gen, playing.id, generation_, movedTo_});
}

uint16_t ReadAloudReader::takeHighlightRepaints() {
  const uint16_t count = highlightRepaints_;
  highlightRepaints_ = 0;
  return count;
}

// ---------------------------------------------------------------------------
// Reading position

bool ReadAloudReader::readingPosition(uint16_t& spine, uint32_t& offset) const {
  if (!active_) return false;
  if (havePlaying_) {
    spine = playing_.spine;
    offset = playing_.start;
    return known(offset);
  }
  if (ringCount_ > 0) {
    const Meta& oldest = ring_[(ringNext_ + META_RING - ringCount_) % META_RING];
    spine = oldest.spine;
    offset = oldest.start;
    return known(offset);
  }
  spine = cursorSpine_;
  offset = cursorOffset_;
  return true;
}

void ReadAloudReader::resumeFollowing(const int spine, const int page) {
  following_ = true;
  followSpine_ = spine;
  followPage_ = page;
  checkedSpine_ = checkedPage_ = -1;
}

const ReadAloudReader::Meta* ReadAloudReader::find(const uint32_t id) const {
  for (size_t i = 0; i < ringCount_; ++i) {
    const Meta& meta = ring_[i];
    if (meta.id == id) return &meta;
  }
  return nullptr;
}

void ReadAloudReader::remember(const Meta& meta) {
  ring_[ringNext_] = meta;
  ringNext_ = (ringNext_ + 1) % META_RING;
  ringCount_ = std::min(ringCount_ + 1, META_RING);
}

// ---------------------------------------------------------------------------
// View helpers

int ReadAloudReader::pageOf(const Meta& meta, const Context& view) const {
  if (meta.silence && meta.pageHint >= 0) return meta.pageHint;
  if (!view.section || !known(meta.start)) return -1;
  const auto page = view.section->getPageForVisibleTextOffset(meta.start);
  return page ? static_cast<int>(*page) : -1;
}

bool ReadAloudReader::touchesPage(const uint16_t spine, const uint32_t start, const uint32_t end,
                                  const Context& view) const {
  if (!view.section || view.page < 0 || spine != view.spine || !known(start) || !known(end)) return false;
  const uint32_t pageStart = view.section->getVisibleTextOffsetForPage(static_cast<uint16_t>(view.page)).value_or(0);
  const uint32_t pageEnd =
      view.section->getVisibleTextOffsetForPage(static_cast<uint16_t>(view.page + 1)).value_or(UINT32_MAX);
  return start < pageEnd && end > pageStart;
}

// Following: the view goes to the page of the sentence that starts now.
void ReadAloudReader::followTo(const Meta& meta, const Context& view, Action& action) {
  followPending_ = false;
  if (meta.spine != view.spine) {
    action.show = Action::Show::Spine;
    action.spine = meta.spine;
    action.offset = known(meta.start) ? meta.start : 0;
    followSpine_ = meta.spine;
    followPage_ = -1;
  } else if (!view.section) {
    // The chapter is being loaded again: turn when it is there. Until then whatever page it shows
    // is the follower's page, not a move by the user.
    followPending_ = true;
    followSpine_ = view.spine;
    followPage_ = -1;
  } else {
    const int page = pageOf(meta, view);
    if (page >= 0 && page != view.page) {
      action.show = Action::Show::Page;
      action.page = page;
      followPage_ = page;
    }
  }
}

// Not following: the view may have come to the page of the sentence being spoken.
void ReadAloudReader::resumeIfShowing(const Context& view) {
  if (following_ || !havePlaying_ || !view.section) return;
  if (view.spine == checkedSpine_ && view.page == checkedPage_) return;
  checkedSpine_ = view.spine;
  checkedPage_ = view.page;
  // A sentence that runs over the page end is visible on both pages.
  const bool showing = playing_.spine == view.spine &&
                       (pageOf(playing_, view) == view.page ||
                        (!playing_.silence && touchesPage(playing_.spine, playing_.start, playing_.end, view)));
  if (showing) {
    LOG_INF("TTS", "The view is on the spoken sentence again: following");
    resumeFollowing(view.spine, view.page);
  }
}

// ---------------------------------------------------------------------------
// Tick

ReadAloudReader::Action ReadAloudReader::tick(const Context& view) {
  Action action;
  if (!active_) return action;
  if (view.spec.viewportWidth > 0) {
    const uint32_t layout = readerRenderSpecSignature(view.spec);
    if (layout != layout_) relayoutPending_ = true;
    layout_ = layout;
  }
  // A new layout (font, margins, orientation) renumbers the pages; the reader keeps the place,
  // so the page it shows once rebuilt is the follower's page, not the user browsing away.
  if (relayoutPending_ && view.section) {
    relayoutPending_ = false;
    if (following_) {
      followSpine_ = view.spine;
      followPage_ = view.page;
    }
  }

  // The service ended the session: an audiobook started, the control center closed it, or something
  // failed. A lost output only pauses a session, so it is not why one ended.
  if (!READ_ALOUD.isActive()) {
    action.stopped = true;
    action.clean = takeHighlightRepaints() > 0;
    action.error = isPauseReason(READ_ALOUD.lastError()) ? Error::None : READ_ALOUD.lastError();
    if (narrated_ && action.error == Error::NarrationAudioUnsupported) narration_.markAudioUnsupported();
    LOG_INF("TTS", "The session ended outside the reader (error %u)", static_cast<unsigned>(action.error));
    finish();
    return action;
  }
  // Paused from anywhere (the power button, the control center, the unattended limit): the page
  // that took the highlight repaints rests now, so it gets cleaned.
  const bool paused = READ_ALOUD.isPaused();
  if (paused && !paused_) action.clean = takeHighlightRepaints() > 0;
  paused_ = paused;

  // The user moved the view away from the speech: reading goes on, the view stays.
  if (following_ && view.section) {
    if (followSpine_ == view.spine && followPage_ < 0) {
      followPage_ = view.page;  // after a jump to another chapter: the page it landed on
    } else if (followSpine_ != view.spine || followPage_ != view.page) {
      following_ = false;
      LOG_INF("TTS", "The view moved to chapter %d page %d: not following", view.spine, view.page);
    }
  }
  resumeIfShowing(view);

  // A turn that waited for the chapter to be loaded again, or for the page to be shown again.
  if (followPending_ && following_ && havePlaying_ && view.section && !view.covered) followTo(playing_, view, action);
  if (narrated_) {
    narrationTick(view, action);
    return action;
  }

  // The sentence that is being spoken now.
  const Playing playing = READ_ALOUD.playing();
  if (playing.valid && playing.gen == generation_ && playing.id != lastPlayingId_) {
    lastPlayingId_ = playing.id;
    if (const Meta* meta = find(playing.id)) showPlaying(*meta, view, action);
  }

  // The sentences after it.
  if (endOfBook_) {
    if (READ_ALOUD.outstanding() == 0) {
      LOG_INF("TTS", "End of the book");
      READ_ALOUD.stop();
      action.stopped = true;
      action.clean = takeHighlightRepaints() > 0;
      finish();
    }
    return action;
  }
  // A feed that had to wait (page not built, sentence runs on) loads pages from the card: not
  // again every frame.
  if (feedWaiting_ && millis() - feedWaitMs_ < FEED_RETRY_MS) return action;
  feedWaiting_ = false;
  for (int pass = 0; pass < 4 && action.show != Action::Show::Spine; ++pass) {
    const int room = MAX_QUEUED - READ_ALOUD.outstanding();
    if (room <= 0) break;
    const Feed fed = feedOnce(view, action, room);
    if (fed == Feed::Queued) continue;
    if (fed == Feed::ChapterDone && advanceChapter(view, action)) continue;
    // Waiting for a page, a build or the next chapter's cache: back off.
    if (!endOfBook_) {
      feedWaiting_ = true;
      feedWaitMs_ = millis();
    }
    break;
  }
  // After a start or a skip the highlight and the view move at once, also while paused.
  if (jumped_ && ringCount_ > 0) {
    jumped_ = false;
    const Meta first = ring_[(ringNext_ + META_RING - ringCount_) % META_RING];
    lastPlayingId_ = first.id;
    action.jumped = true;
    showPlaying(first, view, action);
  }
  return action;
}

void ReadAloudReader::showPlaying(const Meta& meta, const Context& view, Action& action) {
  playing_ = meta;
  havePlaying_ = true;
  const Highlight before = highlight_;
  const uint64_t unit = audiocore::unitKey(generation_, meta.id);
  movedTo_ = unit;
  if (meta.silence || !known(meta.start) || !known(meta.end)) {
    highlight_ = Highlight{};
    settled_ = unit;
  } else {
    highlight_ = Highlight{true, meta.spine, meta.start, meta.end, unit};
  }
  if (following_) {
    if (view.covered) {
      followPending_ = true;  // the page turns once it is shown again
    } else {
      followTo(playing_, view, action);
    }
  } else {
    checkedSpine_ = checkedPage_ = -1;
    resumeIfShowing(view);
  }
  if (action.show == Action::Show::Keep) {
    action.repaintHighlight =
        action.repaintHighlight || (before.valid && touchesPage(before.spine, before.start, before.end, view)) ||
        (highlight_.valid && touchesPage(highlight_.spine, highlight_.start, highlight_.end, view));
  }
}

// ---------------------------------------------------------------------------
// Paragraph skip

bool ReadAloudReader::skipParagraph(const Context& view, const bool forward) {
  uint16_t spine = 0;
  uint32_t from = 0;
  if (!active_ || !readingPosition(spine, from)) return false;
  std::optional<Section> other;
  Section* section = view.section && view.spine == spine ? view.section : nullptr;
  if (!section) {
    // A zero viewport means the layout is not known: the cache would be taken for stale.
    other.emplace(epub_, spine, *renderer_);
    if (view.spec.viewportWidth == 0 || !openCached(*other, spine, view.spec)) {
      LOG_INF("TTS", "Skip: chapter %u is not built", static_cast<unsigned>(spine));
      return false;
    }
    section = &*other;
  }
  const int pageCount = section->pageCount;
  if (pageCount <= 0) return false;
  const auto holder = section->getPageForVisibleTextOffset(from);
  const int at = holder ? static_cast<int>(*holder) : pageCount - 1;
  const int first = forward ? at : std::max(0, at - (MAX_SKIP_PAGES - 1));
  const int last = forward ? std::min(pageCount - 1, at + (MAX_SKIP_PAGES - 1)) : at;
  words_.clear();
  for (int page = first; page <= last; ++page) {
    const auto loaded = section->loadPage(page);
    if (!loaded) {
      LOG_ERR("TTS", "Skip: could not load chapter %u page %d", static_cast<unsigned>(spine), page);
      return false;
    }
    collectPageWords(*loaded, words_);
  }
  sentences_.clear();
  uint32_t ids = 0;  // the sentences are only looked at
  splitUtterances(words_.data(), words_.size(), /*inputEndsChapter=*/true, MAX_CODEPOINTS, spine, ids, sentences_);
  uint32_t target = paragraphSkipTarget(sentences_, from, forward);
  int minPage = 0;
  if (!known(target)) {
    if (forward && last + 1 >= pageCount && !section->isBuilding() && !section->isPartial()) {
      // The chapter's last paragraph: past its last page, so the feeder goes on to the next chapter.
      if (spine + 1 >= epub_->getSpineItemsCount()) return false;
      target = from;
      for (const Word& word : words_) {
        if (known(word.end)) target = std::max(target, word.end);
      }
      minPage = pageCount;
    } else {
      // No paragraph start in reach: the first page looked at (back) or the last one (forward).
      target = section->getVisibleTextOffsetForPage(static_cast<uint16_t>(forward ? last : first)).value_or(0);
      if (forward && target <= from) return false;
    }
  }
  LOG_INF("TTS", "Skip %s: chapter %u offset %u -> %u", forward ? "forward" : "back", static_cast<unsigned>(spine),
          static_cast<unsigned>(from), static_cast<unsigned>(target));
  return jumpTo(spine, target, minPage);
}

bool ReadAloudReader::jumpTo(const uint16_t spine, const uint32_t offset, const int minPage) {
  if (narrated_) return narrateFrom(spine, offset);
  generation_ = READ_ALOUD_VOICE.flush();
  movedTo_ = audiocore::NO_UNIT;  // until the first sentence of the new generation
  cursorSpine_ = spine;
  cursorOffset_ = offset;
  setPageMin(minPage);
  endOfBook_ = false;
  feedWaiting_ = false;
  failedLoads_ = 0;
  missSpine_ = -1;
  ringCount_ = ringNext_ = 0;
  // The highlight stays until the first new sentence replaces it, so its repaint clears it.
  jumped_ = true;
  return true;
}

// ---------------------------------------------------------------------------
// Feeder

bool ReadAloudReader::enqueueSentence(const Utterance& sentence, const int page) {
  SpeechItem item;
  item.id = sentence.id;
  item.text = sentence.text.c_str();
  if (!READ_ALOUD_VOICE.enqueue(item)) return false;
  Meta meta;
  meta.id = sentence.id;
  meta.spine = sentence.spine;
  meta.start = sentence.start;
  meta.end = sentence.end;
  meta.pageHint = page;
  remember(meta);
  return true;
}

bool ReadAloudReader::enqueueSilence(const uint32_t offset, const int page) {
  SpeechItem item;
  item.id = nextId_;
  item.silenceMs = SILENT_PAGE_MS;
  if (!READ_ALOUD_VOICE.enqueue(item)) return false;
  Meta meta;
  meta.id = nextId_++;
  meta.spine = cursorSpine_;
  meta.start = meta.end = offset;
  meta.pageHint = page;
  meta.silence = true;
  remember(meta);
  return true;
}

ReadAloudReader::Feed ReadAloudReader::feedOnce(const Context& view, Action& action, const int room) {
  if (cursorSpine_ >= epub_->getSpineItemsCount()) {
    endOfBook_ = true;
    return Feed::Wait;
  }
  if (view.section && view.spine == cursorSpine_) {
    const bool complete = !view.section->isBuilding() && !view.section->isPartial();
    return feedFrom(*view.section, complete, /*displayed=*/true, room, action);
  }
  // Not the chapter on screen: read its cache without building it. A zero viewport means the
  // layout is not known yet, and a section file would be taken for stale and deleted.
  if (view.spec.viewportWidth == 0) return Feed::Wait;
  Section other(epub_, cursorSpine_, *renderer_);
  if (!openCached(other, cursorSpine_, view.spec)) {
    if (loggedWaitSpine_ != cursorSpine_) {
      loggedWaitSpine_ = cursorSpine_;
      LOG_INF("TTS", "Waiting: chapter %u is not built and is not on screen", static_cast<unsigned>(cursorSpine_));
    }
    return Feed::Wait;
  }
  return feedFrom(other, !other.isPartial(), /*displayed=*/false, room, action);
}

ReadAloudReader::Feed ReadAloudReader::feedFrom(Section& section, const bool complete, const bool displayed,
                                                const int room, Action& action) {
  const int pageCount = section.pageCount;
  if (pageCount <= 0) return complete ? Feed::ChapterDone : Feed::Wait;
  // Page numbers from another layout (a font or orientation change) mean nothing here.
  if (cursorPageLayout_ != layout_) cursorPageMin_ = 0;

  // The page that holds the cursor. An offset past the built pages starts at the last built one.
  const auto holder = section.getPageForVisibleTextOffset(cursorOffset_);
  int page = std::max(cursorPageMin_, holder ? static_cast<int>(*holder) : pageCount - 1);

  words_.clear();
  bool anyLeft = false;
  int examined = 0;
  for (; page < pageCount && examined < MAX_FEED_PAGES; ++page, ++examined) {
    const auto loaded = section.loadPage(page);
    if (!loaded) {
      if (loggedFailedSpine_ != cursorSpine_ || loggedFailedPage_ != page) {
        loggedFailedSpine_ = cursorSpine_;
        loggedFailedPage_ = page;
        LOG_ERR("TTS", "Could not load chapter %u page %d", static_cast<unsigned>(cursorSpine_), page);
      }
      if (++failedLoads_ >= MAX_FAILED_LOADS) {
        failedLoads_ = 0;
        LOG_ERR("TTS", "Skipping chapter %u page %d", static_cast<unsigned>(cursorSpine_), page);
        setPageMin(page + 1);
      }
      return Feed::Failed;
    }
    failedLoads_ = 0;
    const size_t first = words_.size();
    collectPageWords(*loaded, words_);
    // Words before the cursor were read already.
    bool spoken = false;
    size_t kept = first;
    for (size_t i = first; i < words_.size(); ++i) {
      const bool speakable = (words_[i].flags & SKIP) == 0;
      spoken = spoken || speakable;
      if (known(words_[i].end) && words_[i].end <= cursorOffset_) continue;
      anyLeft = anyLeft || speakable;
      if (kept != i) words_[kept] = std::move(words_[i]);
      ++kept;
    }
    words_.resize(kept);

    if (!spoken && !anyLeft) {
      // A page with nothing to read (a picture, an empty page): a short silence keeps the view
      // moving with the speech.
      if (!enqueueSilence(loaded->visibleTextOffset, page)) return Feed::Wait;
      setPageMin(page + 1);
      return Feed::Queued;
    }
    if (!anyLeft) continue;

    const bool chapterEnds = page + 1 >= pageCount && complete;
    const bool giveUpWaiting = examined + 1 >= MAX_FEED_PAGES;
    sentences_.clear();
    uint32_t id = nextId_;
    splitUtterances(words_.data(), words_.size(), chapterEnds || giveUpWaiting, MAX_CODEPOINTS, cursorSpine_, id,
                    sentences_);
    if (sentences_.empty()) continue;  // the sentence goes on over the page end

    size_t queued = 0;
    while (queued < sentences_.size() && static_cast<int>(queued) < room && enqueueSentence(sentences_[queued], -1)) {
      ++queued;
    }
    if (queued == 0) return Feed::Wait;
    nextId_ += static_cast<uint32_t>(queued);
    const Utterance& last = sentences_[queued - 1];
    cursorOffset_ = known(last.end) ? last.end : known(last.start) ? last.start + 1 : cursorOffset_ + 1;
    cursorPageMin_ = 0;  // the offset moved on, so it finds the page again in any layout
    return Feed::Queued;
  }
  // A partial cache that ends mid-sentence must grow too, even far from the page on screen.
  if (page >= pageCount && !complete) action.extendBuild = action.extendBuild || displayed;
  if (anyLeft) return Feed::Wait;
  if (page < pageCount) {
    setPageMin(page);  // every page looked at was read already
    return Feed::Wait;
  }
  if (complete) return Feed::ChapterDone;
  // The chapter is a partial cache that ends here: the reader grows it, far from its own page too.
  action.extendBuild = action.extendBuild || displayed;
  return Feed::Wait;
}

// The cursor chapter is read to its end: go on in the next one, building it first if it has no cache.
bool ReadAloudReader::advanceChapter(const Context& view, Action& action) {
  const int next = cursorSpine_ + 1;
  if (next >= epub_->getSpineItemsCount()) {
    endOfBook_ = true;
    return false;
  }
  bool ready = view.section && view.spine == next;
  if (!ready && view.spec.viewportWidth > 0) {
    Section other(epub_, next, *renderer_);
    ready = openCached(other, next, view.spec);
  }
  if (!ready) {
    // The reader builds a chapter only for the page it shows. Following, the page goes to the
    // chapter once what was queued is read (the pause is the build); otherwise it waits. A covered
    // page cannot be shown: it waits too.
    if (following_ && !view.covered && view.section && view.spine == cursorSpine_ && READ_ALOUD.outstanding() == 0) {
      LOG_INF("TTS", "Chapter %d is not built: showing it so it builds", next);
      action.show = Action::Show::Spine;
      action.spine = static_cast<uint16_t>(next);
      action.offset = 0;
      followSpine_ = next;
      followPage_ = -1;
    } else {
      if (loggedWaitSpine_ != next) {
        loggedWaitSpine_ = next;
        LOG_INF("TTS", "Waiting: chapter %d is not built", next);
      }
      return false;
    }
  }
  cursorSpine_ = static_cast<uint16_t>(next);
  cursorOffset_ = 0;
  cursorPageMin_ = 0;
  return true;
}

bool ReadAloudReader::openCached(Section& section, const int spine, const ReaderRenderSpec& spec) {
  // A failed open takes the storage lock and logs: do not repeat it every frame.
  if (missSpine_ == spine && missLayout_ == layout_ && millis() - missMs_ < MISS_RETRY_MS) return false;
  if (section.loadSectionFile(spec)) {
    if (missSpine_ == spine) missSpine_ = -1;
    return true;
  }
  missSpine_ = spine;
  missLayout_ = layout_;
  missMs_ = millis();
  return false;
}

void ReadAloudReader::setPageMin(const int page) {
  cursorPageMin_ = page;
  cursorPageLayout_ = layout_;
}

// ---------------------------------------------------------------------------
// Narration

ReadAloudReader::Meta ReadAloudReader::clipMeta(const NarrationSpine& spine, const uint32_t clip) {
  const mediaoverlay::Clip& c = spine.clips[clip];
  Meta meta;
  meta.id = mediaoverlay::clipId(spine.spine, clip);
  meta.spine = spine.spine;
  meta.start = c.start;
  meta.end = c.end;
  // Audio that matched no sentence: a position to follow, never a highlight.
  meta.silence = (c.flags & mediaoverlay::CLIP_FOUND) == 0;
  return meta;
}

NarrationSpinePtr ReadAloudReader::heldSpine(const int spine) const {
  for (const auto& held : held_) {
    if (held->spine == spine) return held;
  }
  return nullptr;
}

bool ReadAloudReader::narrateFrom(const uint16_t spine, const uint32_t offset) {
  for (int s = narration_.narratedFrom(spine); s >= 0; s = narration_.narratedFrom(s + 1)) {
    NarrationSpinePtr clips = heldSpine(s);
    if (!clips) clips = narration_.loadSpine(*epub_, s);
    if (!clips) continue;  // a chapter whose narration cannot be read is skipped
    const uint32_t clip = s == spine ? mediaoverlay::clipAtOffset(clips->clips, clips->count, offset) : 0;
    if (clip >= clips->count) continue;  // past the chapter's last clip
    // Only this chapter and the next narrated one are kept: a skip within the chapter keeps both.
    const int next = narration_.narratedFrom(s + 1);
    held_.erase(std::remove_if(held_.begin(), held_.end(),
                               [s, next](const NarrationSpinePtr& h) { return h->spine != s && h->spine != next; }),
                held_.end());
    if (!heldSpine(s)) held_.insert(held_.begin(), clips);
    answeredAfter_ = -1;
    nextSearch_ = -1;
    generation_ = READ_ALONG.narrate(clips, clip);
    movedTo_ = audiocore::NO_UNIT;  // until the first clip of the new generation
    jumpMeta_ = clipMeta(*clips, clip);
    cursorSpine_ = jumpMeta_.spine;
    cursorOffset_ = jumpMeta_.start;
    jumped_ = true;
    LOG_INF("TTS", "Narration from chapter %d clip %u (offset %u)", s, static_cast<unsigned>(clip),
            static_cast<unsigned>(jumpMeta_.start));
    return true;
  }
  LOG_INF("TTS", "No narration from chapter %u offset %u on", static_cast<unsigned>(spine),
          static_cast<unsigned>(offset));
  return false;
}

void ReadAloudReader::narrationTick(const Context& view, Action& action) {
  // After a start or a skip the highlight and the view move at once, also while paused.
  if (jumped_) {
    jumped_ = false;
    lastPlayingId_ = jumpMeta_.id;
    action.jumped = true;
    showPlaying(jumpMeta_, view, action);
  }

  const Playing playing = READ_ALOUD.playing();
  if (playing.valid && playing.gen == generation_ && playing.id != lastPlayingId_) {
    lastPlayingId_ = playing.id;
    const uint16_t spine = mediaoverlay::clipIdSpine(playing.id);
    const uint32_t clip = mediaoverlay::clipIdIndex(playing.id);
    // The chapters before the one playing are done.
    held_.erase(
        std::remove_if(held_.begin(), held_.end(), [spine](const NarrationSpinePtr& s) { return s->spine < spine; }),
        held_.end());
    const NarrationSpinePtr held = heldSpine(spine);
    if (held && clip < held->count) {
      const Meta meta = clipMeta(*held, clip);
      if (meta.silence) {
        // The highlight stays on the sentence before; the position moves on.
        playing_ = meta;
        havePlaying_ = true;
        movedTo_ = settled_ = audiocore::unitKey(generation_, meta.id);
      } else {
        showPlaying(meta, view, action);
      }
    }
  }

  // The service asks for the chapter after the one it started: built now, minutes ahead. One
  // chapter is parsed per tick, so chapters that fail to load do not hold up the main loop.
  const int32_t after = READ_ALONG.narrationWantsNextAfter();
  if (after >= 0 && after != answeredAfter_) {
    if (nextSearch_ <= after) nextSearch_ = after + 1;
    const int s = narration_.narratedFrom(nextSearch_);
    NarrationSpinePtr next = s >= 0 ? heldSpine(s) : nullptr;
    if (s >= 0 && !next) next = narration_.loadSpine(*epub_, s);
    if (next || s < 0) {
      answeredAfter_ = after;
      nextSearch_ = -1;
      if (next && !heldSpine(next->spine)) held_.push_back(next);
      READ_ALONG.queueNextSpine(generation_, after, next);
    } else {
      nextSearch_ = s + 1;  // that chapter is skipped
    }
  }

  // The last clip of the last chapter was heard, or the narration failed (its error is shown).
  if (READ_ALOUD.outstanding() == 0) {
    const Error error = READ_ALOUD.lastError();
    if (error != Error::None && !isPauseReason(error)) {
      action.error = error;
      if (error == Error::NarrationAudioUnsupported) narration_.markAudioUnsupported();
    }
    LOG_INF("TTS", "End of the narration (error %u)", static_cast<unsigned>(action.error));
    READ_ALOUD.stop();
    action.stopped = true;
    action.clean = takeHighlightRepaints() > 0;
    finish();
  }
}

}  // namespace readaloud

#endif
