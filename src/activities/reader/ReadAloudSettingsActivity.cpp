#include "ReadAloudSettingsActivity.h"

#if CROSSPOINT_TTS

#include <I18n.h>

#include <cstdio>
#include <vector>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
using namespace readaloud;

constexpr StrId VOICE_LABELS[] = {StrId::STR_TTS_VOICE_AUTO, StrId::STR_TTS_VOICE_ENGLISH,
                                  StrId::STR_TTS_VOICE_VIETNAMESE, StrId::STR_TTS_VOICE_VIETNAMESE_ENGLISH};
constexpr StrId SIZE_LABELS[] = {StrId::STR_TTS_SIZE_S, StrId::STR_TTS_SIZE_M};
constexpr StrId METHOD_LABELS[] = {StrId::STR_TTS_METHOD_NATIVE, StrId::STR_TTS_METHOD_SONIC,
                                   StrId::STR_TTS_METHOD_HYBRID};
// The highlight popup, lightest to darkest, then Off; the stored values are in another order.
constexpr HighlightStyle HIGHLIGHT_ORDER[] = {HighlightStyle::Underline, HighlightStyle::ShadeLight,
                                              HighlightStyle::ShadeMedium, HighlightStyle::ShadeDark,
                                              HighlightStyle::Off};
constexpr StrId HIGHLIGHT_LABELS[] = {StrId::STR_TTS_HIGHLIGHT_UNDERLINE, StrId::STR_TTS_HIGHLIGHT_SHADE_LIGHT,
                                      StrId::STR_TTS_HIGHLIGHT_SHADE_MEDIUM, StrId::STR_TTS_HIGHLIGHT_SHADE_DARK,
                                      StrId::STR_STATE_OFF};
static_assert(sizeof(VOICE_LABELS) / sizeof(VOICE_LABELS[0]) == VOICE_CHOICE_COUNT, "voice labels");
static_assert(sizeof(SIZE_LABELS) / sizeof(SIZE_LABELS[0]) == VOICE_SIZE_COUNT, "size labels");
static_assert(sizeof(METHOD_LABELS) / sizeof(METHOD_LABELS[0]) == METHOD_COUNT, "method labels");
static_assert(sizeof(HIGHLIGHT_LABELS) / sizeof(HIGHLIGHT_LABELS[0]) == HIGHLIGHT_STYLE_COUNT, "highlight labels");
static_assert(sizeof(HIGHLIGHT_ORDER) / sizeof(HIGHLIGHT_ORDER[0]) == HIGHLIGHT_STYLE_COUNT, "highlight order");

constexpr int highlightRow(const HighlightStyle style) {
  for (int row = 0; row < HIGHLIGHT_STYLE_COUNT; ++row) {
    if (HIGHLIGHT_ORDER[row] == style) return row;
  }
  return 0;
}
constexpr bool everyHighlightHasARow() {
  for (uint8_t value = 0; value < HIGHLIGHT_STYLE_COUNT; ++value) {
    if (HIGHLIGHT_ORDER[highlightRow(static_cast<HighlightStyle>(value))] != static_cast<HighlightStyle>(value)) {
      return false;
    }
  }
  return true;
}
static_assert(everyHighlightHasARow(), "HIGHLIGHT_ORDER lists every stored value once");

std::string speedText(const uint8_t index) {
  char text[16];
  snprintf(text, sizeof(text), "%gx", static_cast<double>(audiobook::playbackSpeed(index)));
  return text;
}
}  // namespace

void ReadAloudSettingsActivity::onExit() {
  popup.dismiss();
  SETTINGS.saveToFile();
  UiListActivity::onExit();
}

const char* ReadAloudSettingsActivity::headerTitle() const { return tr(STR_TTS_SETTINGS); }

std::string ReadAloudSettingsActivity::valueText(const int row) const {
  const ReadAloudSettings& s = SETTINGS.readAloud;
  switch (row) {
    case RowVoice:
      return I18N.get(VOICE_LABELS[static_cast<uint8_t>(s.voiceChoice)]);
    case RowSize:
      return I18N.get(SIZE_LABELS[static_cast<uint8_t>(s.size)]);
    case RowMethod:
      return I18N.get(METHOD_LABELS[static_cast<uint8_t>(s.method)]);
    case RowSpeed:
      return speedText(s.speedIndex);
    case RowCores:
      return std::to_string(s.cores);
    case RowHighlight:
      return I18N.get(HIGHLIGHT_LABELS[highlightRow(s.highlight)]);
    default:
      return {};
  }
}

void ReadAloudSettingsActivity::activateIndex(const int index) {
  if (popup.isActive() || index < 0 || index >= ROW_COUNT) return;
  app.clearTapFlash();
  nav.selected = index;
  ReadAloudSettings& s = SETTINGS.readAloud;
  switch (index) {
    case RowEnabled:
      s.enabled = !s.enabled;
      break;
    case RowVoice:
      popup.show(StrId::STR_TTS_VOICE, VOICE_LABELS, VOICE_CHOICE_COUNT, static_cast<int>(s.voiceChoice),
                 [this](int i) {
                   SETTINGS.readAloud.voiceChoice = static_cast<VoiceChoice>(i);
                   requestUpdate();
                 });
      break;
    case RowSize:
      popup.show(StrId::STR_TTS_SIZE, SIZE_LABELS, VOICE_SIZE_COUNT, static_cast<int>(s.size), [this](int i) {
        SETTINGS.readAloud.size = static_cast<VoiceSize>(i);
        requestUpdate();
      });
      break;
    case RowMethod:
      popup.show(StrId::STR_TTS_METHOD, METHOD_LABELS, METHOD_COUNT, static_cast<int>(s.method), [this](int i) {
        SETTINGS.readAloud.method = static_cast<Method>(i);
        requestUpdate();
      });
      break;
    case RowSpeed: {
      std::vector<std::string> speeds;
      for (uint8_t i = 0; i < audiobook::PLAYBACK_SPEED_COUNT; ++i) speeds.push_back(speedText(i));
      popup.show(StrId::STR_TTS_SPEED, speeds, s.speedIndex, [this](int i) {
        SETTINGS.readAloud.speedIndex = static_cast<uint8_t>(i);
        requestUpdate();
      });
      break;
    }
    case RowCores:
      popup.show(StrId::STR_TTS_CORES, std::vector<std::string>{"1", "2"}, s.cores == 1 ? 0 : 1, [this](int i) {
        SETTINGS.readAloud.cores = static_cast<uint8_t>(i + 1);
        requestUpdate();
      });
      break;
    case RowHighlight:
      popup.show(StrId::STR_TTS_HIGHLIGHT, HIGHLIGHT_LABELS, HIGHLIGHT_STYLE_COUNT, highlightRow(s.highlight),
                 [this](int i) {
                   SETTINGS.readAloud.highlight = HIGHLIGHT_ORDER[i];
                   requestUpdate();
                 });
      break;
    default:
      return;
  }
  requestUpdate();
}

bool ReadAloudSettingsActivity::handleCustomInput() {
  return popup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void ReadAloudSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  static constexpr StrId NAMES[ROW_COUNT] = {StrId::STR_TTS_ENABLE,   StrId::STR_TTS_VOICE, StrId::STR_TTS_SIZE,
                                             StrId::STR_TTS_METHOD,   StrId::STR_TTS_SPEED, StrId::STR_TTS_CORES,
                                             StrId::STR_TTS_HIGHLIGHT};
  for (int i = 0; i < ROW_COUNT; ++i) {
    values[i] = valueText(i);
    fui::ListItem item;
    item.label = I18N.get(NAMES[i]);
    item.value = values[i].c_str();
    item.actionValue = static_cast<int16_t>(i);
    rows[i] = item;
  }
  GUI.setCheckboxRow(rows[RowEnabled], SETTINGS.readAloud.enabled);

  fui::ListProps props;
  props.items = rows;
  props.count = ROW_COUNT;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}

void ReadAloudSettingsActivity::render(RenderLock&& lock) {
  if (popup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

#endif
