#pragma once

#if CROSSPOINT_AUDIOBOOK

#include <GfxRenderer.h>
#include <OutputRules.h>

#include <string>
#include <vector>

#include "activities/UiListActivity.h"

class MappedInputManager;

// The Audio Output screen: where sound plays, the Bluetooth Headphones switch, the saved headphones
// (connect or forget), pairing new headphones, a test sound and a log of the module's replies. The only
// screen that changes the output, the switch or the saved headphones: every module command goes through
// OUTPUT_LINK with a UserChoice. Changes that pause playback or end a choice ask first.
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
  bool handleButtons() override;
  void onBackButton() override;

  enum class View {
    Menu,
#if ECHOPOINT_USB_DAC
    Output,  // where the sound plays: speaker, the saved headphones or USB-C
#endif
    Headset,
    Scan,
    Log
  };
  void showView(View target);
  // Rebuilds the rows; true when they differ from the ones last drawn.
  bool refresh();
  void activateMenu(int code);
  void activateHeadset(int code);
#if ECHOPOINT_USB_DAC
  void activateOutput(int code);
#endif
  // Asks the action's question, if any, then acts on the answer in finishAct().
  void startAct(audiocore::ScreenAction action);
  void finishAct(audiocore::ScreenAction action, bool yes);
  // After a pick: asks "Use it now?" or ends the search once the pick has connected.
  void checkPick();

  View view = View::Menu;
  bool audioOpen = false;
  bool pickPending = false;  // a pick was made here and has not been settled by checkPick()
  bool dialogOpen = false;   // a confirmation is pushed and not answered yet
  // Confirm was held when "Use it now?" became due: its release is dropped, not given to a row.
  bool dropConfirmRelease = false;
  bool shownPlaying = false;
  uint32_t shownRevision = 0;
  uint32_t shownLogRevision = 0;
  uint32_t shownSignature = 0;
  unsigned long lastLogRefreshMs = 0;

  // Written on the main loop under the render lock, read by buildScreen and headerTitle.
  std::vector<freeink::ui::ListItem> rows;
  std::vector<std::string> labels;
  std::vector<std::string> values;  // Log view times, parallel to labels
  std::string status;
  std::string outputValue;
  std::string headsetTitle;
  std::string pageTurnerNote;
#if ECHOPOINT_USB_DAC
  std::string usbText;  // the USB-C row's subtitle
#endif
};

#endif
