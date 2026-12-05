#include "GamesMenuActivity.h"

#if CROSSPOINT_GAMES

#include <I18n.h>

#include <memory>

#include "Game2048Activity.h"
#include "MinesweeperActivity.h"
#include "NonogramActivity.h"
#include "SolitaireActivity.h"
#include "SudokuActivity.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr StrId GAME_NAMES[] = {StrId::STR_GAMES_SUDOKU, StrId::STR_GAMES_MINESWEEPER, StrId::STR_GAMES_2048,
                                StrId::STR_GAMES_SOLITAIRE, StrId::STR_GAMES_NONOGRAM};
}  // namespace

GamesMenuActivity::GamesMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Games", renderer, mappedInput) {}

void GamesMenuActivity::onEnter() {
  for (int i = 0; i < GAME_COUNT; ++i) {
    rowItems[i].label = I18N.get(GAME_NAMES[i]);
    rowItems[i].actionValue = static_cast<int16_t>(i);
  }
  UiListActivity::onEnter();
}

const char* GamesMenuActivity::headerTitle() const { return tr(STR_GAMES_TITLE); }

void GamesMenuActivity::onBackButton() { onGoHome(HomeMenuItem::GAMES); }

void GamesMenuActivity::activateIndex(const int index) {
  std::unique_ptr<Activity> game;
  switch (index) {
    case 0:
      game = std::make_unique<SudokuActivity>(renderer, mappedInput);
      break;
    case 1:
      game = std::make_unique<MinesweeperActivity>(renderer, mappedInput);
      break;
    case 2:
      game = std::make_unique<Game2048Activity>(renderer, mappedInput);
      break;
    case 3:
      game = std::make_unique<SolitaireActivity>(renderer, mappedInput);
      break;
    case 4:
      game = std::make_unique<NonogramActivity>(renderer, mappedInput);
      break;
    default:
      return;
  }
  app.clearTapFlash();
  startActivityForResult(std::move(game), [](const ActivityResult&) {});
}

void GamesMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems.data();
  props.count = static_cast<uint16_t>(GAME_COUNT);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}

#endif
