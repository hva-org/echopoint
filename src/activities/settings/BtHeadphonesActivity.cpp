#include "BtHeadphonesActivity.h"

#if CROSSPOINT_AUDIOBOOK

#include <BlePageTurner.h>
#include <HalAudio.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "I18nKeys.h"
#include "MappedInputManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "audio/AudioOutput.h"
#include "audio/AudioOwner.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
enum class MenuRow : int16_t { Output, Headphones, Headset, Pair, TestSound, ModuleLog };
enum class HeadsetRow : int16_t { ConnectNow, Forget };
#if ECHOPOINT_USB_DAC
enum class OutputRow : int16_t { Speaker, Headset, UsbDac };
#endif
constexpr int16_t SCAN_AGAIN = -1;
constexpr int16_t INFO_ROW = -2;
// The Module Log changes with every byte the module sends.
constexpr unsigned long LOG_REFRESH_MS = 1000;

static_assert(metalio_bt::SCAN_TIMEOUT_MS == 25000, "STR_AUDIOBOOK_SCAN_NO_END names 25 s");

// FNV-1a over the title and what the rows show, so the screen repaints only on a change.
uint32_t screenSignature(const char* title, const std::vector<fui::ListItem>& rows) {
  uint32_t hash = 2166136261u;
  const auto mix = [&hash](const char* text) {
    for (const char* c = text ? text : ""; *c != '\0'; ++c) {
      hash = (hash ^ static_cast<uint8_t>(*c)) * 16777619u;
    }
    hash = (hash ^ 0xFFu) * 16777619u;  // field separator
  };
  mix(title);
  for (const auto& row : rows) {
    mix(row.label);
    mix(row.value);
    mix(row.subtitle);
    const uint32_t flags = (row.enabled ? 1u : 2u) | (row.toggle ? 4u : 0u) | (row.toggleChecked ? 8u : 0u);
    hash = (hash ^ flags) * 16777619u;
  }
  return hash;
}

bool somethingPlays() { return audiobook::featurePlays(); }

// What the rows depend on, read once per refresh.
audiocore::ScreenFacts screenFacts(const bool busOpen) {
  const auto& link = OUTPUT_LINK;
  const bool pairingBusy = !link.canChoose();
  return audiocore::ScreenFacts{.busOpen = busOpen,
                                .chosen = link.chosen(),
                                .switchOn = link.headphonesOn(),
                                .haveHeadset = link.haveHeadset(),
                                .somethingPlays = somethingPlays(),
                                .pairingBusy = pairingBusy,
                                .linkBusy = link.busy(),
                                .canPair = link.canPair()};
}

// Shown under a disabled row. SpeakerChosen: the row's value already says "Not in use".
const char* blockText(const audiocore::RowBlock block) {
  switch (block) {
    case audiocore::RowBlock::NoBus:
      return tr(STR_AUDIOBOOK_START_FAILED);
    case audiocore::RowBlock::Busy:
      return tr(STR_AUDIOBOOK_OUT_BUSY_SHORT);
    case audiocore::RowBlock::HeadphonesOff:
      return tr(STR_AUDIOBOOK_NEEDS_ON);
    case audiocore::RowBlock::NoHeadset:
      return tr(STR_AUDIOBOOK_NEEDS_PAIR);
    case audiocore::RowBlock::Playing:
      return tr(STR_AUDIOBOOK_NEEDS_PAUSE);
    case audiocore::RowBlock::None:
    case audiocore::RowBlock::SpeakerChosen:
      break;
  }
  return nullptr;
}

// The saved headphones' state. onSaved: Bluetooth is chosen and the module's link is to the saved address.
const char* headsetState(const bool onSaved) {
  const auto& link = OUTPUT_LINK;
  if (link.chosen() != audiocore::OutputKind::Bluetooth) return tr(STR_AUDIOBOOK_NOT_IN_USE);
  if (onSaved && halAudio.headsetConnected()) return tr(STR_AUDIOBOOK_CONNECTED);
  if (link.state() == audiocore::LinkState::Connecting || (onSaved && halAudio.link() == HalAudio::Link::Connecting)) {
    return tr(STR_CONNECTING);
  }
  return tr(STR_AUDIOBOOK_NOT_CONNECTED);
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
  if (pickPending && !dialogOpen) checkPick();
  const bool logDue =
      view == View::Log && halAudio.logRevision() != shownLogRevision && millis() - lastLogRefreshMs >= LOG_REFRESH_MS;
  // Playback can start or pause without moving the revision, and it decides which rows can act.
  if (OUTPUT_LINK.revision() == shownRevision && !logDue && somethingPlays() == shownPlaying) return;
  if (refresh()) requestUpdate();
}

const char* BtHeadphonesActivity::headerTitle() const {
  switch (view) {
#if ECHOPOINT_USB_DAC
    case View::Output:
      return tr(STR_AUDIOBOOK_SOUND_ON);
#endif
    case View::Headset:
      return headsetTitle.c_str();
    case View::Scan:
      return tr(STR_AUDIOBOOK_PAIR_NEW);
    case View::Log:
      return tr(STR_AUDIOBOOK_MODULE_LOG);
    case View::Menu:
      break;
  }
  return tr(STR_AUDIOBOOK_HEADPHONES_SETTINGS);
}

bool BtHeadphonesActivity::handleButtons() {
  if (dropConfirmRelease) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      dropConfirmRelease = false;
      return true;
    }
    // Released while another screen owned the input.
    if (!mappedInput.isPressed(MappedInputManager::Button::Confirm)) dropConfirmRelease = false;
  }
  return UiListActivity::handleButtons();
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

bool BtHeadphonesActivity::refresh() {
  using audiocore::RowBlock;
  using audiocore::ScreenRow;
  RenderLock lock(*this);
  const auto& link = OUTPUT_LINK;
  shownRevision = link.revision();
  shownLogRevision = halAudio.logRevision();
  lastLogRefreshMs = millis();
  const auto& saved = SETTINGS.audio;
  const bool haveSaved = link.haveHeadset();
  const bool onSaved = haveSaved && link.chosen() == audiocore::OutputKind::Bluetooth &&
                       strcmp(halAudio.connectedAddress(), saved.headsetAddress) == 0;
  const audiocore::ScreenFacts facts = screenFacts(audioOpen);
  shownPlaying = facts.somethingPlays;

  // Copies: a pick rewrites the saved name on the main loop while the render task reads the rows.
  if (audioOpen) {
    char text[64];
    audiobook::outputStatus(text, sizeof(text));
    status = text;
  } else {
    status = tr(STR_AUDIOBOOK_START_FAILED);
  }
  {
    char name[metalio_bt::NAME_CAPACITY];
    link.outputShortName(name, sizeof(name));
    outputValue = name;
  }
  if (haveSaved) {
    headsetTitle = saved.headsetName[0] != '\0' ? saved.headsetName : saved.headsetAddress;
  } else {
    headsetTitle.clear();
  }
#if ECHOPOINT_USB_DAC
  {
    char text[64];
    link.usbRowText(text, sizeof(text));
    usbText = text;
  }
#endif
  if (bleturner::status().compiledIn) {
    char note[96];
    snprintf(note, sizeof(note), tr(STR_AUDIOBOOK_PAGE_TURNER_NOTE), tr(STR_SETTINGS_NETWORK));
    pageTurnerNote = note;
  } else {
    pageTurnerNote.clear();
  }

  // Labels first: the rows point into them.
  labels.clear();
  const size_t found = view == View::Scan ? halAudio.deviceCount() : 0;
  for (size_t i = 0; i < found; i++) {
    const auto& d = halAudio.device(i);
    labels.emplace_back(d.name[0] != '\0' ? d.name : d.address);
  }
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
  // A row that acts exactly when its rule allows it, with the reason under it when it cannot.
  const auto addRuled = [&add, &facts](const char* label, const int16_t code, const ScreenRow rule) -> fui::ListItem& {
    const RowBlock block = audiocore::rowBlock(rule, facts);
    auto& row = add(label, code, block == RowBlock::None);
    row.subtitle = blockText(block);
    return row;
  };
  switch (view) {
    case View::Menu: {
      auto& output = addRuled(tr(STR_AUDIOBOOK_SOUND_ON), static_cast<int16_t>(MenuRow::Output), ScreenRow::Output);
      output.value = outputValue.c_str();
      // The status line replaces the reason, unless it only repeats the value.
      if (!status.empty() && status != outputValue) output.subtitle = status.c_str();
      auto& headphones = add(tr(STR_AUDIOBOOK_BT_HEADPHONES), static_cast<int16_t>(MenuRow::Headphones),
                             audiocore::rowBlock(ScreenRow::Headphones, facts) == RowBlock::None);
      headphones.toggle = true;
      headphones.toggleChecked = facts.switchOn;
      if (!facts.switchOn) {
        headphones.subtitle = tr(STR_AUDIOBOOK_BT_OFF_NOTE);
      } else if (facts.chosen == audiocore::OutputKind::Speaker) {
        headphones.subtitle = tr(STR_AUDIOBOOK_NOT_IN_USE_SPEAKER);
#if ECHOPOINT_USB_DAC
      } else if (facts.chosen == audiocore::OutputKind::UsbDac) {
        headphones.subtitle = tr(STR_AUDIOBOOK_NOT_IN_USE);
#endif
      }
      if (haveSaved) {
        auto& headset = add(headsetTitle.c_str(), static_cast<int16_t>(MenuRow::Headset));
        headset.value = headsetState(onSaved);
      }
      addRuled(tr(STR_AUDIOBOOK_PAIR_NEW), static_cast<int16_t>(MenuRow::Pair), ScreenRow::Pair);
      auto& test =
          addRuled(tr(STR_AUDIOBOOK_TEST_SOUND), static_cast<int16_t>(MenuRow::TestSound), ScreenRow::TestSound);
      test.value = outputValue.c_str();
      add(tr(STR_AUDIOBOOK_MODULE_LOG), static_cast<int16_t>(MenuRow::ModuleLog), audioOpen);
      if (!pageTurnerNote.empty()) {
        auto& turner = add(tr(STR_BT_PAGE_TURNER), INFO_ROW, false);
        turner.subtitle = pageTurnerNote.c_str();
      }
      break;
    }
#if ECHOPOINT_USB_DAC
    case View::Output: {
      const auto chosen = facts.chosen;
      const auto mark = [chosen](fui::ListItem& row, const audiocore::OutputKind kind) {
        if (chosen == kind) row.value = tr(STR_SELECTED);
      };
      mark(add(tr(STR_AUDIOBOOK_SPEAKER), static_cast<int16_t>(OutputRow::Speaker)), audiocore::OutputKind::Speaker);
      if (haveSaved && facts.switchOn) {
        mark(add(headsetTitle.c_str(), static_cast<int16_t>(OutputRow::Headset)), audiocore::OutputKind::Bluetooth);
      }
      auto& usb = add(tr(STR_USB_DAC_NAME), static_cast<int16_t>(OutputRow::UsbDac));
      mark(usb, audiocore::OutputKind::UsbDac);
      if (!usbText.empty()) usb.subtitle = usbText.c_str();
      break;
    }
#endif
    case View::Headset: {
      auto& connect =
          addRuled(tr(STR_AUDIOBOOK_CONNECT_NOW), static_cast<int16_t>(HeadsetRow::ConnectNow), ScreenRow::ConnectNow);
      connect.value = headsetState(onSaved);
      addRuled(tr(STR_AUDIOBOOK_FORGET_HEADPHONES), static_cast<int16_t>(HeadsetRow::Forget), ScreenRow::Forget);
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
      auto& again = add(tr(STR_AUDIOBOOK_SEARCH_AGAIN), SCAN_AGAIN,
                        audiocore::rowBlock(ScreenRow::Pair, facts) == RowBlock::None);
      if (link.pairPhase() == audiocore::PairPhase::ScanDone && halAudio.scanTimedOut()) {
        again.subtitle = tr(STR_AUDIOBOOK_SCAN_NO_END);
      }
      for (size_t i = 0; i < found; i++) add(labels[i].c_str(), static_cast<int16_t>(i), link.canPick());
      if (found == 0) {
        const bool scanning = link.pairPhase() == audiocore::PairPhase::Scanning;
        add(scanning ? tr(STR_SCANNING) : tr(STR_AUDIOBOOK_NO_HEADPHONES), INFO_ROW, false);
      }
      break;
    }
  }
  if (nav.selected >= static_cast<int>(rows.size())) nav.selected = static_cast<int>(rows.size()) - 1;
  const uint32_t signature = screenSignature(headerTitle(), rows);
  const bool changed = signature != shownSignature;
  shownSignature = signature;
  return changed;
}

void BtHeadphonesActivity::activateMenu(const int code) {
  using audiocore::ScreenAction;
  auto& link = OUTPUT_LINK;
  switch (static_cast<MenuRow>(code)) {
    case MenuRow::Output:
#if ECHOPOINT_USB_DAC
      showView(View::Output);
      return;
#else
      startAct(link.chosen() == audiocore::OutputKind::Speaker ? ScreenAction::ChooseBluetooth
                                                               : ScreenAction::ChooseSpeaker);
      return;
#endif
    case MenuRow::Headphones:
      startAct(link.headphonesOn() ? ScreenAction::HeadphonesOff : ScreenAction::HeadphonesOn);
      return;
    case MenuRow::Headset:
      showView(View::Headset);
      return;
    case MenuRow::Pair:
      startAct(ScreenAction::Search);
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

#if ECHOPOINT_USB_DAC
void BtHeadphonesActivity::activateOutput(const int code) {
  using audiocore::OutputKind;
  using audiocore::ScreenAction;
  ScreenAction action = ScreenAction::ChooseSpeaker;
  OutputKind kind = OutputKind::Speaker;
  switch (static_cast<OutputRow>(code)) {
    case OutputRow::Speaker:
      break;
    case OutputRow::Headset:
      action = ScreenAction::ChooseBluetooth;
      kind = OutputKind::Bluetooth;
      break;
    case OutputRow::UsbDac:
      action = ScreenAction::ChooseUsbDac;
      kind = OutputKind::UsbDac;
      break;
  }
  const bool change = OUTPUT_LINK.chosen() != kind;
  showView(View::Menu);
  if (change) startAct(action);
}
#endif

void BtHeadphonesActivity::activateHeadset(const int code) {
  switch (static_cast<HeadsetRow>(code)) {
    case HeadsetRow::ConnectNow:
      OUTPUT_LINK.connectNow(audiobook::UserChoice{});
      break;
    case HeadsetRow::Forget:
      startAct(audiocore::ScreenAction::Forget);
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
  switch (view) {
    case View::Menu:
      activateMenu(code);
      return;
#if ECHOPOINT_USB_DAC
    case View::Output:
      activateOutput(code);
      return;
#endif
    case View::Headset:
      activateHeadset(code);
      return;
    case View::Log:
      return;
    case View::Scan:
      break;
  }
  if (code == SCAN_AGAIN) {
    startAct(audiocore::ScreenAction::Search);
    return;
  }
  if (code >= 0 && static_cast<size_t>(code) < halAudio.deviceCount() && OUTPUT_LINK.canPick()) {
    // Saved once it connects; checkPick() then settles the output.
    pickPending = true;
    OUTPUT_LINK.pick(audiobook::UserChoice{}, halAudio.device(code).address);
    showView(View::Menu);
    return;
  }
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::startAct(const audiocore::ScreenAction action) {
  using audiocore::Ask;
  using audiocore::ScreenAction;
  const bool playing = somethingPlays();
  const Ask ask = audiocore::askBefore(action, OUTPUT_LINK.chosen(), playing);
  if (ask == Ask::Nothing) {
    finishAct(action, true);
    return;
  }
  // The main loop is the only writer of the saved name (savePick), so it is read here without a lock.
  const auto& saved = SETTINGS.audio;
  const char* name = saved.headsetName[0] != '\0' ? saved.headsetName : saved.headsetAddress;
  char heading[96] = {};
  const char* body = "";
  const char* no = "";   // empty: STR_CANCEL
  const char* yes = "";  // empty: STR_CONFIRM
  switch (ask) {
    case Ask::SpeakerTakesOver:
    case Ask::ForgetOnly:
      if (action == ScreenAction::Forget) {
        snprintf(heading, sizeof(heading), tr(STR_AUDIOBOOK_ASK_FORGET), name);
        yes = tr(STR_FORGET_BUTTON);
      } else {
        snprintf(heading, sizeof(heading), "%s", tr(STR_AUDIOBOOK_ASK_OFF));
      }
      if (ask == Ask::SpeakerTakesOver) {
        body = playing ? tr(STR_AUDIOBOOK_ASK_TO_SPEAKER_PAUSED) : tr(STR_AUDIOBOOK_ASK_TO_SPEAKER);
      }
      break;
    case Ask::PlaybackPauses:
      snprintf(heading, sizeof(heading), "%s", tr(STR_AUDIOBOOK_ASK_OUTPUT));
      body = tr(STR_AUDIOBOOK_ASK_PAUSES);
      break;
    case Ask::SearchPauses:
      snprintf(heading, sizeof(heading), "%s", tr(STR_AUDIOBOOK_ASK_SEARCH));
      body = tr(STR_AUDIOBOOK_ASK_SEARCH_PAUSES);
      break;
    case Ask::UseNow:
      snprintf(heading, sizeof(heading), tr(STR_AUDIOBOOK_ASK_USE), name);
      body = tr(STR_AUDIOBOOK_ASK_USE_BODY);
#if ECHOPOINT_USB_DAC
      no =
          OUTPUT_LINK.chosen() == audiocore::OutputKind::UsbDac ? tr(STR_USB_DAC_KEEP) : tr(STR_AUDIOBOOK_KEEP_SPEAKER);
#else
      no = tr(STR_AUDIOBOOK_KEEP_SPEAKER);
#endif
      yes = tr(STR_AUDIOBOOK_USE_HEADPHONES);
      break;
    case Ask::Nothing:
      return;
  }
  auto dialog = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, heading, body, no, yes);
  if (!dialog) {
    LOG_ERR("BTH", "OOM: Audio Output confirmation (%u B)", static_cast<unsigned>(sizeof(ConfirmationActivity)));
    // Nothing changes without a yes; an unanswered "Use it now?" keeps the speaker.
    if (action == ScreenAction::UsePick) finishAct(action, false);
    return;
  }
  app.clearTapFlash();
  dialogOpen = true;
  startActivityForResult(std::move(dialog), [this, action](const ActivityResult& result) {
    dialogOpen = false;
    finishAct(action, !result.isCancelled);
  });
}

void BtHeadphonesActivity::finishAct(const audiocore::ScreenAction action, const bool yes) {
  using audiocore::ScreenStep;
  // Each OUTPUT_LINK action checks its own predicate again: the module kept running under the dialog.
  auto& link = OUTPUT_LINK;
  switch (audiocore::stepFor(action, yes)) {
    case ScreenStep::None:
      break;
    case ScreenStep::ChooseSpeaker:
      link.chooseOutput(audiobook::UserChoice{}, audiocore::OutputKind::Speaker);
      break;
    case ScreenStep::ChooseBluetooth:
      link.chooseOutput(audiobook::UserChoice{}, audiocore::OutputKind::Bluetooth);
      break;
#if ECHOPOINT_USB_DAC
    case ScreenStep::ChooseUsbDac:
      link.chooseOutput(audiobook::UserChoice{}, audiocore::OutputKind::UsbDac);
      break;
#else
    case ScreenStep::ChooseUsbDac:  // no action issues it without USB-C
      break;
#endif
    case ScreenStep::HeadphonesOn:
      link.setHeadphonesOn(audiobook::UserChoice{}, true);
      break;
    case ScreenStep::HeadphonesOff:
      link.setHeadphonesOn(audiobook::UserChoice{}, false);
      break;
    case ScreenStep::Forget:
      link.forget(audiobook::UserChoice{});
      if (view == View::Headset && !link.haveHeadset()) {
        showView(View::Menu);
        return;
      }
      break;
    case ScreenStep::Search:
      if (!link.canPair()) break;
      link.scan(audiobook::UserChoice{});
      showView(View::Scan);
      return;
    case ScreenStep::EndPairing:
      link.endPairing(audiobook::UserChoice{});
      break;
  }
  refresh();
  requestUpdate();
}

void BtHeadphonesActivity::checkPick() {
  auto& link = OUTPUT_LINK;
  switch (
      audiocore::afterPick(link.state(), link.pairPhase(), link.chosen(), link.headphonesOn(), link.haveHeadset())) {
    case audiocore::AfterPick::Wait:
      return;
    case audiocore::AfterPick::AskUse: {
      // A button or finger still down would answer the question as it opens, and a held Confirm's release
      // would act on a row: handleButtons() drops it. A release in this pass already went to the list, and may
      // have left the screen. Ask in a later pass.
      using Button = MappedInputManager::Button;
      if (mappedInput.isPressed(Button::Confirm)) dropConfirmRelease = true;
      int x = 0;
      int y = 0;
      if (dropConfirmRelease || mappedInput.isPressed(Button::Back) || mappedInput.isScreenTouchHeld(x, y) ||
          mappedInput.wasReleased(Button::Confirm) || mappedInput.wasReleased(Button::Back)) {
        return;
      }
      pickPending = false;
      startAct(audiocore::ScreenAction::UsePick);
      return;
    }
    case audiocore::AfterPick::EndPairing:
      pickPending = false;
      link.endPairing(audiobook::UserChoice{});
      return;
    case audiocore::AfterPick::Done:
      pickPending = false;
      return;
  }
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
  props.subtitleText = screen.theme().smallText;
  props.subtitleText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

#endif
