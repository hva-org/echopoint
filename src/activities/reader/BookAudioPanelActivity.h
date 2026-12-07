#pragma once

#if CROSSPOINT_TTS

#include <GfxRenderer.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "ReadAloudNarration.h"
#include "activities/UiListActivity.h"
#include "audio/ReadAloudSettings.h"
#include "components/OptionPopup.h"

class MappedInputManager;

// The panel of one way to read the open book aloud: Read Aloud (the voice) or Book narration. Its rows:
// the feature's state, Start (or Pause / Resume), Stop, the output, then the feature's settings; for the
// narration, what the book says about it first. Opened from the reader menu.
//
// Start, Pause, Resume and Stop close the panel with that action as its result (MenuResult::action): the
// reader runs it on the page, which shows a start's steps and its first highlight. A start that would stop
// another feature asks first. The settings are saved when the panel closes.
class BookAudioPanelActivity final : public UiListActivity {
 public:
  enum class Action : uint8_t { None, Start, PauseResume, Stop };

  BookAudioPanelActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, readaloud::Feature feature,
                         readaloud::NarrationInfo narration);

  void onExit() override;
  void render(RenderLock&&) override;

 private:
  enum Row : uint8_t {
    RowState,
    RowPlay,
    RowStop,
    RowOutput,
    RowNarration,
    RowNarrator,
    RowLength,
    RowAudio,
    RowNarrated,
    RowVoice,
    RowSize,
    RowMethod,
    RowSpeed,
    RowCores,
    RowHighlight,
    ROW_COUNT
  };
  // What the state, play and stop rows depend on.
  enum class Shown : uint8_t { Idle, Starting, Playing, Paused, OtherStarting };

  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  Shown currentShown() const;
  void layoutRows(Shown now);
  void finishWith(Action action);
  void askThenStart();
  std::string valueText(Row row) const;
  std::string narrationText(Row row) const;
  std::string stateText() const;
  void refreshLines();
  const char* playLabel() const;

  const readaloud::Feature feature;
  readaloud::NarrationInfo narration;
  // Main loop; changed under the render lock, which the render task holds while it reads them.
  Shown shown = Shown::Idle;
  uint32_t shownRevision = 0;  // READ_ALOUD's and OUTPUT_LINK's revisions, summed
  std::string stateLine;
  std::string outputLine;
  Row rowOrder[ROW_COUNT]{};  // the rows on screen, in order
  int rowCount = 0;
  OptionPopup popup;
  // Written by the render task in buildScreen(); the rows point into them.
  std::string values[ROW_COUNT];
  freeink::ui::ListItem rows[ROW_COUNT]{};
};

#endif
