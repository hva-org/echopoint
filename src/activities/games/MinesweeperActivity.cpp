#include "MinesweeperActivity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "components/icons/gamesIcons.h"

using games::Minesweeper;

namespace {
constexpr StrId DIFFICULTY[] = {StrId::STR_GAMES_EASY, StrId::STR_GAMES_MEDIUM, StrId::STR_GAMES_HARD};
constexpr int MINE_PERCENT[] = {12, 16, 20};
constexpr int MIN_CELL = 48;  // logical px; about a fingertip on both boards
constexpr int ICON_SIZE = 24;
}  // namespace

const char* MinesweeperActivity::title() const { return tr(STR_GAMES_MINESWEEPER); }

void MinesweeperActivity::subtitle(char* out, const size_t size) const {
  snprintf(out, size, "%s %d", tr(STR_GAMES_MINES), game.minesLeft());
}

const char* MinesweeperActivity::optionLabel(const int option) const {
  return I18N.get(DIFFICULTY[std::clamp(option, 0, 2)]);
}

void MinesweeperActivity::newGame(const int option) {
  const int difficulty = std::clamp(option, 0, 2);
  // The grid fills the board area of the current orientation.
  const Rect board = layout().board;
  const int cols = std::clamp(board.width / MIN_CELL, 4, Minesweeper::MAX_COLS);
  const int rows = std::clamp(board.height / MIN_CELL, 4, Minesweeper::MAX_ROWS);
  game.newGame(cols, rows, cols * rows * MINE_PERCENT[difficulty] / 100, static_cast<uint8_t>(difficulty));
  flagMode = false;
}

const char* MinesweeperActivity::endMessage() const {
  switch (game.status()) {
    case Minesweeper::Status::Won:
      return tr(STR_GAMES_WON);
    case Minesweeper::Status::Lost:
      return tr(STR_GAMES_LOST);
    case Minesweeper::Status::Playing:
      break;
  }
  return nullptr;
}

const char* MinesweeperActivity::actionLabel(const int action) const {
  return action == 0 ? tr(STR_GAMES_NEW) : tr(STR_GAMES_FLAG);
}

GameActivity::Change MinesweeperActivity::onAction(const int action) {
  if (action == 0) {
    promptNewGame();
  } else {
    flagMode = !flagMode;
  }
  return Change::Redraw;
}

Rect MinesweeperActivity::gridRect(const GameLayout& layout, int& cell) const {
  cell = std::min(layout.board.width / game.cols(), layout.board.height / game.rows());
  const int width = cell * game.cols();
  const int height = cell * game.rows();
  return Rect(layout.board.x + (layout.board.width - width) / 2, layout.board.y + (layout.board.height - height) / 2,
              width, height);
}

int MinesweeperActivity::cellAt(const GameLayout& layout, const int x, const int y) const {
  int cell = 0;
  const Rect grid = gridRect(layout, cell);
  if (cell <= 0 || !contains(grid, x, y)) return -1;
  return ((y - grid.y) / cell) * game.cols() + (x - grid.x) / cell;
}

GameActivity::Change MinesweeperActivity::onTap(const int x, const int y, const GameLayout& layout) {
  const int cell = cellAt(layout, x, y);
  if (cell < 0) return Change::None;
  const bool changed = flagMode && !game.isRevealed(cell) ? game.toggleFlag(cell) : game.reveal(cell, rng);
  return changed ? Change::State : Change::None;
}

GameActivity::Change MinesweeperActivity::onLongPress(const int x, const int y, const GameLayout& layout) {
  const int cell = cellAt(layout, x, y);
  return cell >= 0 && game.toggleFlag(cell) ? Change::State : Change::None;
}

void MinesweeperActivity::drawGame(const GameLayout& layout) {
  int cell = 0;
  const Rect grid = gridRect(layout, cell);
  if (cell <= 0) return;
  char text[2] = {'\0', '\0'};
  for (int index = 0; index < game.cellCount(); ++index) {
    const Rect spot(grid.x + (index % game.cols()) * cell, grid.y + (index / game.cols()) * cell, cell, cell);
    const int iconX = spot.x + (cell - ICON_SIZE) / 2;
    const int iconY = spot.y + (cell - ICON_SIZE) / 2;
    if (!game.isRevealed(index)) {
      renderer.fillRectDither(spot.x, spot.y, spot.width, spot.height, Color::LightGray);
      if (game.isFlagged(index)) renderer.drawIcon(GameFlagIcon, iconX, iconY, ICON_SIZE);
    } else if (game.isMine(index)) {
      renderer.drawIcon(GameBombIcon, iconX, iconY, ICON_SIZE);
    } else if (game.adjacent(index) > 0) {
      text[0] = static_cast<char>('0' + game.adjacent(index));
      drawCenteredText(GAME_LARGE_FONT_ID, spot, text, true, true);
    }
  }
  for (int col = 0; col <= game.cols(); ++col) {
    renderer.fillRect(grid.x + std::min(col * cell, grid.width - 1), grid.y, 1, grid.height);
  }
  for (int row = 0; row <= game.rows(); ++row) {
    renderer.fillRect(grid.x, grid.y + std::min(row * cell, grid.height - 1), grid.width, 1);
  }
}

#endif
