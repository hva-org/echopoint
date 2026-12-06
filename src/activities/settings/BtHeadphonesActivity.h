#pragma once

#if CROSSPOINT_AUDIOBOOK

#include <GfxRenderer.h>

#include <string>
#include <vector>

#include "activities/UiListActivity.h"

class MappedInputManager;

// Audio output: speaker or Bluetooth headphones, connecting the saved
// headphones, scanning, picking and forgetting headphones, a test sound and a
// log of the module's replies. The only screen that changes the output or the
// saved headphones: every module command goes through OUTPUT_LINK with a
// UserChoice.
class BtHeadphonesActivity final : public UiListActivity {
 public:
  explicit BtHeadphonesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("BtHeadphones", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;

 private:
  int listCount() const override { return static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;
  void onBackButton() override;

  enum class View { Menu, Scan, Log };
  void showView(View target);
  void startScan();
  // Rebuilds the rows; true when they differ from the ones last drawn.
  bool refresh();
  void activateMenu(int code);

  View view = View::Menu;
  bool audioOpen = false;
  uint32_t shownRevision = 0;
  uint32_t shownLogRevision = 0;
  uint32_t shownSignature = 0;
  unsigned long lastLogRefreshMs = 0;

  // Written on the main loop under the render lock, read by buildScreen.
  std::vector<freeink::ui::ListItem> rows;
  std::vector<std::string> labels;
  std::vector<std::string> values;  // Log view times, parallel to labels
  std::string status;
};

#endif
