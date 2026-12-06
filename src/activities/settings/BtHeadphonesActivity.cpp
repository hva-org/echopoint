#include "BtHeadphonesActivity.h"

#if CROSSPOINT_AUDIOBOOK

#include <HalAudio.h>
#include <I18n.h>

#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "I18nKeys.h"
#include "MappedInputManager.h"
#include "audio/AudioOutput.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
enum class MenuRow : int16_t { Output, Saved, Forget, Scan, TestSound, ModuleLog };
constexpr int16_t SCAN_AGAIN = -1;
constexpr int16_t INFO_ROW = -2;
// The Module Log changes with every byte the module sends.
constexpr unsigned long LOG_REFRESH_MS = 1000;

bool headphonesSelected() { return OUTPUT_LINK.chosen() == audiocore::OutputKind::Bluetooth; }

// FNV-1a over what the rows show, so the screen repaints only on a change.
uint32_t rowSignature(const std::vector<fui::ListItem>& rows) {
  uint32_t hash = 2166136261u;
  const auto mix = [&hash](const char* text) {
    for (const char* c = text ? text : ""; *c != '\0'; ++c) {
      hash = (hash ^ static_cast<uint8_t>(*c)) * 16777619u;
    }
    hash = (hash ^ 0xFFu) * 16777619u;  // field separator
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

void BtHeadphonesActivity::onEnter() {
  UiListActivity::onEnter();
  audioOpen = OUTPUT_LINK.open();
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::onExit() {
  // Any way out of the screen ends a search or pick; with Speaker chosen the module returns to it.
  OUTPUT_LINK.leaveScreen(audiobook::UserChoice{});
  UiListActivity::onExit();
}

void BtHeadphonesActivity::loop() {
  UiListActivity::loop();
  const bool logDue =
      view == View::Log && halAudio.logRevision() != shownLogRevision && millis() - lastLogRefreshMs >= LOG_REFRESH_MS;
  if (OUTPUT_LINK.revision() == shownRevision && !logDue) return;
  if (refresh()) requestUpdate();
}

const char* BtHeadphonesActivity::headerTitle() const {
  switch (view) {
    case View::Scan:
      return tr(STR_AUDIOBOOK_SCAN);
    case View::Log:
      return tr(STR_AUDIOBOOK_MODULE_LOG);
    case View::Menu:
      break;
  }
  return tr(STR_AUDIOBOOK_HEADPHONES_SETTINGS);
}

void BtHeadphonesActivity::onBackButton() {
  if (view != View::Menu) {
    if (view == View::Scan) OUTPUT_LINK.endPairing(audiobook::UserChoice{});
    showView(View::Menu);
    return;
  }
  finish();
}

void BtHeadphonesActivity::showView(const View target) {
  {
    RenderLock lock(*this);
    view = target;
    nav.reset();
  }
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::startScan() {
  // The rows can be older than the module's state.
  if (!OUTPUT_LINK.canPair()) return;
  OUTPUT_LINK.scan(audiobook::UserChoice{});
  showView(View::Scan);
}

bool BtHeadphonesActivity::refresh() {
  RenderLock lock(*this);
  const auto& link = OUTPUT_LINK;
  shownRevision = link.revision();
  shownLogRevision = halAudio.logRevision();
  lastLogRefreshMs = millis();
  const auto& saved = SETTINGS.audio;
  const bool haveSaved = link.haveHeadset();
  const bool onSaved =
      haveSaved && headphonesSelected() && strcmp(halAudio.connectedAddress(), saved.headsetAddress) == 0;

  if (audioOpen) {
    char text[64];
    audiobook::outputStatus(text, sizeof(text));
    status = text;
  } else {
    status = tr(STR_AUDIOBOOK_START_FAILED);
  }

  // Labels first: the rows point into them.
  labels.clear();
  const size_t found = view == View::Scan ? halAudio.deviceCount() : 0;
  for (size_t i = 0; i < found; i++) {
    const auto& d = halAudio.device(i);
    labels.emplace_back(d.name[0] != '\0' ? d.name : d.address);
  }
  if (view == View::Menu && haveSaved)
    labels.emplace_back(saved.headsetName[0] ? saved.headsetName : saved.headsetAddress);
  values.clear();
  if (view == View::Log) {
    // The last check by a write of silence (Test Sound or playback start).
    const auto clock = halAudio.lastClock();
    labels.emplace_back(clock == HalAudio::Clock::Running   ? tr(STR_AUDIOBOOK_CLOCK_RUNNING)
                        : clock == HalAudio::Clock::Missing ? tr(STR_AUDIOBOOK_CLOCK_STOPPED)
                                                            : tr(STR_AUDIOBOOK_CLOCK_UNCHECKED));
    values.emplace_back();
    char text[64];
    snprintf(text, sizeof(text), tr(STR_AUDIOBOOK_MODULE_RX), static_cast<unsigned>(halAudio.rxBytes()),
             static_cast<unsigned>(halAudio.rxLines()));
    labels.emplace_back(text);
    values.emplace_back();
    for (size_t i = 0; i < halAudio.logCount(); i++) {
      const auto& entry = halAudio.logEntry(i);
      snprintf(text, sizeof(text), "%c %s", entry.direction, entry.text);
      labels.emplace_back(text);
      snprintf(text, sizeof(text), "%u.%us", static_cast<unsigned>(entry.ms / 1000),
               static_cast<unsigned>(entry.ms % 1000 / 100));
      values.emplace_back(text);
    }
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
  // Each row that sends a command is enabled exactly when its action would act.
  switch (view) {
    case View::Menu: {
      auto& output =
          add(tr(STR_AUDIOBOOK_OUTPUT), static_cast<int16_t>(MenuRow::Output), audioOpen && link.canChoose());
      output.value = headphonesSelected() ? tr(STR_AUDIOBOOK_HEADPHONES) : tr(STR_AUDIOBOOK_SPEAKER);
      output.subtitle = status.empty() ? nullptr : status.c_str();
      // Connects the saved headphones while Headphones is chosen; it never chooses them.
      auto& savedRow = add(haveSaved ? labels.back().c_str() : tr(STR_AUDIOBOOK_SAVED_HEADPHONES),
                           static_cast<int16_t>(MenuRow::Saved), audioOpen && link.canConnectNow());
      if (!haveSaved) {
        savedRow.value = tr(STR_NOT_SET);
      } else if (!headphonesSelected()) {
        savedRow.value = tr(STR_AUDIOBOOK_NOT_IN_USE);
      } else if (onSaved && halAudio.headsetConnected()) {
        savedRow.value = tr(STR_AUDIOBOOK_CONNECTED);
      } else if (link.state() == audiocore::LinkState::Connecting ||
                 (onSaved && halAudio.link() == HalAudio::Link::Connecting)) {
        savedRow.value = tr(STR_CONNECTING);
      } else {
        savedRow.value = tr(STR_CONNECT);
      }
      if (haveSaved) {
        auto& forget = add(tr(STR_AUDIOBOOK_FORGET_HEADPHONES), static_cast<int16_t>(MenuRow::Forget),
                           audioOpen && link.canForget());
        if (headphonesSelected()) forget.value = tr(STR_AUDIOBOOK_FORGET_NEEDS_SPEAKER);
      }
      add(tr(STR_AUDIOBOOK_SCAN), static_cast<int16_t>(MenuRow::Scan), audioOpen && link.canPair());
      add(tr(STR_AUDIOBOOK_TEST_SOUND), static_cast<int16_t>(MenuRow::TestSound), audioOpen && link.canTestTone());
      add(tr(STR_AUDIOBOOK_MODULE_LOG), static_cast<int16_t>(MenuRow::ModuleLog), audioOpen);
      break;
    }
    case View::Log:
      // Newest first, under the received-bytes summary. Rows do nothing.
      for (size_t i = 0; i < labels.size(); i++) {
        auto& row = add(labels[i].c_str(), INFO_ROW);
        if (!values[i].empty()) row.value = values[i].c_str();
      }
      break;
    case View::Scan: {
      add(tr(STR_AUDIOBOOK_SCAN), SCAN_AGAIN, audioOpen && link.canPair());
      for (size_t i = 0; i < found; i++) add(labels[i].c_str(), static_cast<int16_t>(i), link.canPick());
      if (found == 0) {
        const bool scanning = link.pairPhase() == audiocore::PairPhase::Scanning;
        add(scanning ? tr(STR_SCANNING) : tr(STR_AUDIOBOOK_NO_HEADPHONES), INFO_ROW, false);
      }
      break;
    }
  }
  if (nav.selected >= static_cast<int>(rows.size())) nav.selected = static_cast<int>(rows.size()) - 1;
  const uint32_t signature = rowSignature(rows);
  const bool changed = signature != shownSignature;
  shownSignature = signature;
  return changed;
}

void BtHeadphonesActivity::activateMenu(const int code) {
  // Each action checks its own predicate: the rows can be older than the module's state.
  auto& link = OUTPUT_LINK;
  switch (static_cast<MenuRow>(code)) {
    case MenuRow::Output:
      if (headphonesSelected()) {
        link.chooseOutput(audiobook::UserChoice{}, audiocore::OutputKind::Speaker);
      } else if (!link.haveHeadset()) {
        startScan();  // nothing to connect to yet
        return;
      } else {
        link.chooseOutput(audiobook::UserChoice{}, audiocore::OutputKind::Bluetooth);
      }
      break;
    case MenuRow::Saved:
      link.connectNow(audiobook::UserChoice{});
      break;
    case MenuRow::Forget:
      link.forget(audiobook::UserChoice{});
      break;
    case MenuRow::Scan:
      startScan();
      return;
    case MenuRow::TestSound:
      // OUTPUT_LINK's tick sets up the output, checks it and plays the tone.
      link.testTone(audiobook::UserChoice{});
      break;
    case MenuRow::ModuleLog:
      showView(View::Log);
      return;
  }
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::activateIndex(const int index) {
  if (index < 0 || index >= static_cast<int>(rows.size()) || !rows[index].enabled) return;
  nav.selected = index;
  app.clearTapFlash();
  const int16_t code = rows[index].actionValue;
  if (view == View::Menu) {
    activateMenu(code);
    return;
  }
  if (view == View::Log) return;
  if (code == SCAN_AGAIN) {
    OUTPUT_LINK.scan(audiobook::UserChoice{});
  } else if (code >= 0 && static_cast<size_t>(code) < halAudio.deviceCount() && OUTPUT_LINK.canPick()) {
    // Saved once it connects; Audio Output then uses it.
    OUTPUT_LINK.pick(audiobook::UserChoice{}, halAudio.device(code).address);
    showView(View::Menu);
    return;
  }
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.rowProvider = [](void* ctx, const uint16_t index, fui::ListItem& item) {
    item = static_cast<BtHeadphonesActivity*>(ctx)->rows[index];
    // UiListActivity dispatches row indices; the row codes stay in rows.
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
