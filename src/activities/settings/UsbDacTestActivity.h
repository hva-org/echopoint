#pragma once

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC_PROBE

#include <GfxRenderer.h>

#include <string>
#include <vector>

#include "activities/UiListActivity.h"

class MappedInputManager;

// Test build only: starts and stops UsbDacHost, plays its test tone and shows
// its log, newest first. The log is also appended to /usbdac-probe.log on the
// SD card. Leaving the screen stops the test. English only: not shipped.
class UsbDacTestActivity final : public UiListActivity {
 public:
  explicit UsbDacTestActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("UsbDacTest", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void prepareForSleep() override;
  bool preventAutoSleep() override;

 private:
  int listCount() const override { return static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "USB-C DAC test"; }

  // Rebuilds the rows; true when they differ from the ones last drawn.
  bool refresh();
  // Appends the log lines not yet on the SD card.
  void saveLog();
  void stopTest(const char* why);

  uint32_t savedLines = 0;
  uint32_t shownLines = 0;
  uint32_t shownSignature = 0;
  unsigned long lastRefreshMs = 0;
  unsigned long waitingSinceMs = 0;
  unsigned long lastChargerLogMs = 0;
  unsigned long startedMs = 0;
  bool sawDevice = false;

  // Written on the main loop under the render lock, read by buildScreen.
  std::vector<freeink::ui::ListItem> rows;
  std::vector<std::string> labels;
  std::string status;
};

#endif
