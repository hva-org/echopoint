#pragma once

#if CROSSPOINT_TTS

#include <GfxRenderer.h>

#include <string>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

class MappedInputManager;

// Whether read-aloud is enabled, then its voice, voice size, speed method, speed, CPU cores and
// highlight. The first row is a switch; each other row opens an option picker. The choices are
// saved when the screen closes. Opened from the reader menu only.
class ReadAloudSettingsActivity final : public UiListActivity {
 public:
  explicit ReadAloudSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReadAloudSettings", renderer, mappedInput) {}

  void onExit() override;
  void render(RenderLock&&) override;

 private:
  enum Row : int { RowEnabled, RowVoice, RowSize, RowMethod, RowSpeed, RowCores, RowHighlight, ROW_COUNT };

  int listCount() const override { return ROW_COUNT; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  std::string valueText(int row) const;

  OptionPopup popup;
  // Written by the render task in buildScreen(); the rows point into them.
  std::string values[ROW_COUNT];
  freeink::ui::ListItem rows[ROW_COUNT]{};
};

#endif
