#include "AudioRestartActivity.h"

#if CROSSPOINT_AUDIOBOOK

#include <GfxRenderer.h>
#include <HalSystem.h>
#include <I18n.h>

#include "audio/AudioSessionRecord.h"
#include "components/UITheme.h"
#include "fontIds.h"

void AudioRestartActivity::onEnter() {
  Activity::onEnter();
  audiobook::sessionReportSentence(sentence, sizeof(sentence));
  if (audiobook::sessionReportScreen().panicReason) {
    panicReason = HalSystem::getPanicInfo(false);
    if (panicReason.empty()) panicReason = tr(STR_CRASH_NO_REASON);
  }
  requestUpdateAndWait();
}

void AudioRestartActivity::loop() {
  int x = 0;
  int y = 0;
  if (mappedInput.wasPressed(MappedInputManager::Button::Back) || mappedInput.wasScreenTapped(x, y)) finish();
}

void AudioRestartActivity::render(RenderLock&&) {
  const audiocore::ReportScreen& screen = audiobook::sessionReportScreen();
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto contentWidth = pageWidth - 2 * metrics.contentSidePadding;
  const auto x = metrics.contentSidePadding;
  const auto lineHeight = renderer.getLineHeight(UI_10_FONT_ID);

  const char* title =
      screen.title == audiocore::ReportTitle::SystemCrash ? tr(STR_CRASH_TITLE) : tr(STR_AUDIOBOOK_RESTART_TITLE);
  // Opened in place of the boot route, as the crash screen is: no back button.
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, title, nullptr, false);

  int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const auto drawWrapped = [&](const char* text, const int maxLines) {
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, text, contentWidth, maxLines)) {
      renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
      y += lineHeight;
    }
  };

  drawWrapped(sentence, 4);
  if (screen.panicReason) {
    y += metrics.verticalSpacing * 2;
    renderer.drawText(UI_10_FONT_ID, x, y, tr(STR_CRASH_REASON));
    y += lineHeight + metrics.verticalSpacing;
    drawWrapped(panicReason.c_str(), 5);
  }
  // Both sentences name crash_report.txt: after a panic the crash report is in it; otherwise only once the
  // session block is.
  if (screen.panicReason || audiobook::sessionReportSaved()) {
    y += metrics.verticalSpacing * 2;
    drawWrapped(screen.bugReport ? tr(STR_CRASH_DESCRIPTION) : tr(STR_AUDIOBOOK_REPORT_ADDED), 10);
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}

#endif
