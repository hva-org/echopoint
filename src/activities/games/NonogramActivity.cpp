#include "NonogramActivity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

using games::Nonogram;

namespace {
constexpr StrId SIZE_OPTIONS[] = {StrId::STR_GAMES_SIZE_SMALL, StrId::STR_GAMES_SIZE_LARGE};
constexpr int SIZES[] = {5, 10};
constexpr int CLUE_FONT_ID = UI_10_FONT_ID;
}  // namespace

const char* NonogramActivity::title() const { return tr(STR_GAMES_NONOGRAM); }

void NonogramActivity::subtitle(char* out, const size_t size) const {
  snprintf(out, size, "%s", optionLabel(currentOption()));
}

const char* NonogramActivity::optionLabel(const int option) const {
  return I18N.get(SIZE_OPTIONS[std::clamp(option, 0, 1)]);
}

void NonogramActivity::newGame(const int option) { game.generate(SIZES[std::clamp(option, 0, 1)], rng); }

const char* NonogramActivity::endMessage() const { return game.isSolved() ? tr(STR_GAMES_SOLVED) : nullptr; }

const char* NonogramActivity::actionLabel(const int action) const {
  if (action == 0) return tr(STR_GAMES_NEW);
  return action == 1 ? tr(STR_GAMES_FILL) : tr(STR_GAMES_CROSS);
}

GameActivity::Change NonogramActivity::onAction(const int action) {
  if (action == 0) {
    promptNewGame();
  } else {
    fillMode = action == 1;
  }
  return Change::Redraw;
}

NonogramActivity::Geometry NonogramActivity::geometry(const GameLayout& layout) const {
  Geometry g;
  const int size = game.size();
  uint8_t clues[Nonogram::MAX_CLUES];
  int rowClues = 1;
  int columnClues = 1;
  for (int i = 0; i < size; ++i) {
    rowClues = std::max(rowClues, game.rowClues(i, clues));
    columnClues = std::max(columnClues, game.columnClues(i, clues));
  }
  g.clueWidth = renderer.getTextWidth(CLUE_FONT_ID, "10") + 6;
  g.clueHeight = renderer.getLineHeight(CLUE_FONT_ID);
  const int left = rowClues * g.clueWidth + 4;
  const int top = columnClues * g.clueHeight + 4;
  const Rect& board = layout.board;
  g.cell = std::max(1, std::min((board.width - left) / size, (board.height - top) / size));
  g.gridX = board.x + (board.width - left - g.cell * size) / 2 + left;
  g.gridY = board.y + (board.height - top - g.cell * size) / 2 + top;
  return g;
}

GameActivity::Change NonogramActivity::onTap(const int x, const int y, const GameLayout& layout) {
  if (game.isSolved()) return Change::None;
  const Geometry g = geometry(layout);
  const int span = g.cell * game.size();
  if (x < g.gridX || y < g.gridY || x >= g.gridX + span || y >= g.gridY + span) return Change::None;
  const int cell = ((y - g.gridY) / g.cell) * game.size() + (x - g.gridX) / g.cell;
  return game.toggle(cell, fillMode) ? Change::State : Change::None;
}

void NonogramActivity::drawGame(const GameLayout& layout) {
  const Geometry g = geometry(layout);
  const int size = game.size();
  const int span = g.cell * size;
  uint8_t clues[Nonogram::MAX_CLUES];
  char text[4];

  // Row clues end just left of the grid; column clues sit just above it.
  for (int row = 0; row < size; ++row) {
    int count = game.rowClues(row, clues);
    if (count == 0) clues[count++] = 0;
    for (int i = 0; i < count; ++i) {
      snprintf(text, sizeof(text), "%u", clues[i]);
      const Rect spot(g.gridX - 4 - (count - i) * g.clueWidth, g.gridY + row * g.cell, g.clueWidth, g.cell);
      drawCenteredText(CLUE_FONT_ID, spot, text);
    }
  }
  for (int column = 0; column < size; ++column) {
    int count = game.columnClues(column, clues);
    if (count == 0) clues[count++] = 0;
    for (int i = 0; i < count; ++i) {
      snprintf(text, sizeof(text), "%u", clues[i]);
      const Rect spot(g.gridX + column * g.cell, g.gridY - 4 - (count - i) * g.clueHeight, g.cell, g.clueHeight);
      drawCenteredText(CLUE_FONT_ID, spot, text);
    }
  }

  const int inset = std::max(2, g.cell / 10);
  for (int cell = 0; cell < size * size; ++cell) {
    const int x = g.gridX + (cell % size) * g.cell;
    const int y = g.gridY + (cell / size) * g.cell;
    const uint8_t mark = game.mark(cell);
    if (mark == Nonogram::FILLED) {
      renderer.fillRect(x + inset, y + inset, g.cell - 2 * inset, g.cell - 2 * inset);
    } else if (mark == Nonogram::CROSSED) {
      const int a = inset * 2;
      renderer.drawLine(x + a, y + a, x + g.cell - a, y + g.cell - a, 2, true);
      renderer.drawLine(x + g.cell - a, y + a, x + a, y + g.cell - a, 2, true);
    }
  }
  // Every fifth line is heavier, as on printed puzzles.
  for (int line = 0; line <= size; ++line) {
    const int width = line % 5 == 0 ? 2 : 1;
    const int offset = std::min(line * g.cell, span - width);
    renderer.fillRect(g.gridX + offset, g.gridY, width, span);
    renderer.fillRect(g.gridX, g.gridY + offset, span, width);
  }
}

#endif
