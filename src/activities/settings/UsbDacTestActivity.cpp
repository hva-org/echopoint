#include "UsbDacTestActivity.h"

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && ECHOPOINT_USB_DAC_PROBE

#include <HalStorage.h>
#include <UsbDacHost.h>

#include <cstdio>
#include <cstring>

#include "MappedInputManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
enum class Row : int16_t { Start, Stop, Tone };
constexpr int16_t INFO_ROW = -1;
constexpr const char* LOG_PATH = "/usbdac-probe.log";
constexpr unsigned long REFRESH_MS = 1000;
// With no device in the port, the boost is ended after this long.
constexpr unsigned long NO_DEVICE_MS = 120000;
constexpr uint32_t SHOWN_LOG_LINES = 60;
constexpr unsigned long STATUS_LOG_MS = 5000;
// Start blocks for about 2 s and Stop then takes its row: a second tap made
// while it blocked would stop the session it started.
constexpr unsigned long STOP_GUARD_MS = 3000;

const char* stageText(const UsbDacHost::Stage stage) {
  switch (stage) {
    case UsbDacHost::Stage::Off:
      return "Off";
    case UsbDacHost::Stage::WaitingForDevice:
      return "Waiting for DAC";
    case UsbDacHost::Stage::Configuring:
      return "Setting up";
    case UsbDacHost::Stage::Streaming:
      return "Streaming";
    case UsbDacHost::Stage::Unsupported:
      return "Not supported";
    case UsbDacHost::Stage::Failed:
      return "Failed";
  }
  return "?";
}

// FNV-1a over what the rows show, so the screen repaints only on a change.
uint32_t rowSignature(const std::vector<fui::ListItem>& rows) {
  uint32_t hash = 2166136261u;
  const auto mix = [&hash](const char* text) {
    for (const char* c = text ? text : ""; *c != '\0'; ++c) hash = (hash ^ static_cast<uint8_t>(*c)) * 16777619u;
    hash = (hash ^ 0xFFu) * 16777619u;
  };
  for (const auto& row : rows) {
    mix(row.label);
    mix(row.value);
    mix(row.subtitle);
    hash = (hash ^ (row.enabled ? 1u : 2u)) * 16777619u;
  }
  return hash;
}
}  // namespace

void UsbDacTestActivity::onEnter() {
  UiListActivity::onEnter();
  usbDac.note("=== USB-C DAC test screen, %s, built %s %s ===", CROSSPOINT_VERSION, __DATE__, __TIME__);
  // Lines from an earlier visit are already on the card.
  const uint32_t count = usbDac.logCount();
  savedLines = count > 0 ? count - 1 : 0;
  saveLog();
  refresh();
  requestUpdate();
}

void UsbDacTestActivity::onExit() {
  stopTest("screen closed");
  UiListActivity::onExit();
}

void UsbDacTestActivity::prepareForSleep() { stopTest("going to sleep"); }

bool UsbDacTestActivity::preventAutoSleep() { return usbDac.active(); }

void UsbDacTestActivity::stopTest(const char* why) {
  if (usbDac.active()) {
    usbDac.note("stopping: %s", why);
    usbDac.stop();
  }
  saveLog();
}

void UsbDacTestActivity::saveLog() {
  const uint32_t count = usbDac.logCount();
  if (count == savedLines) return;
  HalFile file = Storage.open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND);
  if (!file) return;
  char line[UsbDacHost::LOG_TEXT + 2];
  if (count - savedLines > UsbDacHost::LOG_LINES) {
    const int n = snprintf(line, sizeof(line), "... %lu lines lost\n",
                           static_cast<unsigned long>(count - savedLines - UsbDacHost::LOG_LINES));
    file.write(line, static_cast<size_t>(n));
    savedLines = count - UsbDacHost::LOG_LINES;
  }
  for (; savedLines < count; savedLines++) {
    if (!usbDac.logLine(savedLines, line, sizeof(line) - 1)) continue;
    const size_t n = strlen(line);
    line[n] = '\n';
    file.write(line, n + 1);
  }
  file.close();
}

void UsbDacTestActivity::loop() {
  UiListActivity::loop();
  const auto stage = usbDac.stage();
  if (usbDac.active()) {
    // A charger or computer plugged into the port while the boost drives it
    // would fight the boost, so a session ends with its device.
    if (stage != UsbDacHost::Stage::WaitingForDevice) {
      sawDevice = true;
      waitingSinceMs = millis();
    } else if (sawDevice) {
      stopTest("DAC unplugged");
    } else if (millis() - waitingSinceMs >= NO_DEVICE_MS) {
      stopTest("no device for 2 minutes");
    } else if (millis() - lastChargerLogMs >= STATUS_LOG_MS) {
      lastChargerLogMs = millis();
      usbDac.logStatus("waiting");
    }
  }
  if (millis() - lastRefreshMs < REFRESH_MS) return;
  lastRefreshMs = millis();
  saveLog();
  if (refresh()) requestUpdate();
}

bool UsbDacTestActivity::refresh() {
  RenderLock lock(*this);
  const bool active = usbDac.active();
  const auto stage = usbDac.stage();
  const bool streaming = stage == UsbDacHost::Stage::Streaming;
  if (usbDac.needsRestart()) {
    status = "A stop did not finish. Restart the device.";
  } else if (active) {
    status = "5 V on the port. Not charging.";
  } else {
    status = "Unplug the charging cable, then plug in the DAC.";
  }

  // Labels first: the rows point into them.
  labels.clear();
  const uint32_t count = usbDac.logCount();
  shownLines = count;
  char text[UsbDacHost::LOG_TEXT];
  for (uint32_t i = 0; i < SHOWN_LOG_LINES && i < count; i++) {
    if (!usbDac.logLine(count - 1 - i, text, sizeof(text))) break;
    labels.emplace_back(text);
  }

  rows.clear();
  const auto add = [this](const char* label, const int16_t code, const bool enabled = true) -> fui::ListItem& {
    fui::ListItem row;
    row.label = label;
    row.actionValue = code;
    row.enabled = enabled;
    rows.push_back(row);
    return rows.back();
  };
  auto& statusRow = add("Status", INFO_ROW);
  statusRow.value = active ? stageText(stage) : "Off";
  statusRow.subtitle = status.c_str();
  if (active) {
    add("Stop", static_cast<int16_t>(Row::Stop));
    add(usbDac.tonePlaying() ? "Playing tone..." : "Play test tone", static_cast<int16_t>(Row::Tone),
        streaming && !usbDac.tonePlaying());
  } else {
    add("Start", static_cast<int16_t>(Row::Start), !usbDac.needsRestart());
  }
  for (const auto& label : labels) add(label.c_str(), INFO_ROW);

  if (nav.selected >= static_cast<int>(rows.size())) nav.selected = static_cast<int>(rows.size()) - 1;
  const uint32_t signature = rowSignature(rows);
  const bool changed = signature != shownSignature;
  shownSignature = signature;
  return changed;
}

void UsbDacTestActivity::activateIndex(const int index) {
  if (index < 0 || index >= static_cast<int>(rows.size()) || !rows[index].enabled) return;
  nav.selected = index;
  app.clearTapFlash();
  switch (rows[index].actionValue) {
    case static_cast<int16_t>(Row::Start):
      if (!usbDac.active()) {
        sawDevice = false;
        usbDac.start();
        // After start(): its 2 s charger check is not waiting time.
        startedMs = millis();
        waitingSinceMs = millis();
        lastChargerLogMs = millis();
      }
      break;
    case static_cast<int16_t>(Row::Stop):
      if (millis() - startedMs < STOP_GUARD_MS) return;
      stopTest("Stop pressed");
      break;
    case static_cast<int16_t>(Row::Tone):
      usbDac.playTestTone();
      break;
    default:
      return;
  }
  saveLog();
  refresh();
  requestUpdate();
}

void UsbDacTestActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.rowProvider = [](void* ctx, const uint16_t index, fui::ListItem& item) {
    item = static_cast<UsbDacTestActivity*>(ctx)->rows[index];
    item.actionValue = static_cast<int16_t>(index);
  };
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(rows.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

#endif
