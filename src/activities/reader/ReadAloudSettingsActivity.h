#pragma once

#if CROSSPOINT_TTS

#include <GfxRenderer.h>

#include <string>

#include "ReadAloudNarration.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

class MappedInputManager;

// Whether read-aloud is enabled, then its voice, voice size, speed method, speed, CPU cores and
// highlight. The first row is a switch; each other row opens an option picker. The choices are
// saved when the screen closes. Opened from the reader menu only.
//
// For a book with its own narration, rows about it replace the voice rows: who reads, the narrator,
// the length, the audio and how many chapters are narrated. They only inform. When the narration
// cannot play, "Read by" says why and the voice rows stay.
class ReadAloudSettingsActivity final : public UiListActivity {
 public:
  ReadAloudSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, readaloud::NarrationInfo narration);

  void onExit() override;
  void render(RenderLock&&) override;

 private:
  enum Row : uint8_t {
    RowEnabled,
    RowReadBy,
    RowFormat,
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

  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  std::string valueText(Row row) const;
  std::string narrationText(Row row) const;

  readaloud::NarrationInfo narration;
  Row shown[ROW_COUNT]{};  // the rows on screen, in order
  int rowCount = 0;
  OptionPopup popup;
  // Written by the render task in buildScreen(); the rows point into them.
  std::string values[ROW_COUNT];
  freeink::ui::ListItem rows[ROW_COUNT]{};
};

#endif
