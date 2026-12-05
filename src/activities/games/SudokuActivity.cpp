#include "SudokuActivity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

using games::Sudoku;

namespace {
constexpr StrId DIFFICULTY[] = {StrId::STR_GAMES_EASY, StrId::STR_GAMES_MEDIUM, StrId::STR_GAMES_HARD};
constexpr int KEY_GAP = 6;
constexpr int ERASE_KEY = 9;
}  // namespace

const char* SudokuActivity::title() const { return tr(STR_GAMES_SUDOKU); }

void SudokuActivity::subtitle(char* out, const size_t size) const {
  snprintf(out, size, "%s", optionLabel(currentOption()));
}

const char* SudokuActivity::optionLabel(const int option) const {
  return I18N.get(DIFFICULTY[std::clamp(option, 0, 2)]);
}

void SudokuActivity::newGame(const int option) {
  game.generate(static_cast<Sudoku::Difficulty>(std::clamp(option, 0, 2)), rng);
  selected = -1;
}

const char* SudokuActivity::endMessage() const { return game.isSolved() ? tr(STR_GAMES_SOLVED) : nullptr; }

int SudokuActivity::controlsExtent(const bool landscape, const Rect& area) const {
  if (landscape) return area.width / 3;  // a 3x4 keypad beside the board
  // Two rows of five keys under the board.
  const int keyHeight = std::clamp(area.width / 9, 40, 56);
  return 2 * keyHeight + KEY_GAP;
}

Rect SudokuActivity::boardRect(const GameLayout& layout) const {
  const int cell = std::min(layout.board.width, layout.board.height) / Sudoku::SIZE;
  const int size = cell * Sudoku::SIZE;
  return Rect(layout.board.x + (layout.board.width - size) / 2, layout.board.y + (layout.board.height - size) / 2, size,
              size);
}

Rect SudokuActivity::keyRect(const GameLayout& layout, const int key) const {
  const Rect& area = layout.controls;
  if (!layout.landscape) {
    const int width = (area.width - 4 * KEY_GAP) / 5;
    const int height = (area.height - KEY_GAP) / 2;
    return Rect(area.x + (key % 5) * (width + KEY_GAP), area.y + (key / 5) * (height + KEY_GAP), width, height);
  }
  const int width = (area.width - 2 * KEY_GAP) / 3;
  const int height = std::min((area.height - 3 * KEY_GAP) / 4, width);
  if (key == ERASE_KEY) return Rect(area.x, area.y + 3 * (height + KEY_GAP), area.width, height);
  return Rect(area.x + (key % 3) * (width + KEY_GAP), area.y + (key / 3) * (height + KEY_GAP), width, height);
}

const char* SudokuActivity::actionLabel(const int action) const {
  return action == 0 ? tr(STR_GAMES_NEW) : tr(STR_GAMES_NOTES);
}

GameActivity::Change SudokuActivity::onAction(const int action) {
  if (action == 0) {
    promptNewGame();
  } else {
    notesMode = !notesMode;
  }
  return Change::Redraw;
}

GameActivity::Change SudokuActivity::onTap(const int x, const int y, const GameLayout& layout) {
  const Rect board = boardRect(layout);
  if (contains(board, x, y)) {
    const int cell = board.width / Sudoku::SIZE;
    selected = ((y - board.y) / cell) * Sudoku::SIZE + (x - board.x) / cell;
    return Change::Redraw;
  }
  for (int key = 0; key < KEY_COUNT; ++key) {
    if (!contains(keyRect(layout, key), x, y)) continue;
    if (selected < 0 || game.isGiven(selected) || game.isSolved()) return Change::None;
    bool changed = false;
    if (key == ERASE_KEY) {
      changed = game.erase(selected);
    } else {
      const auto digit = static_cast<uint8_t>(key + 1);
      if (notesMode) {
        changed = game.toggleNote(selected, digit);
      } else if (game.value(selected) == digit) {
        changed = game.erase(selected);  // tapping the same digit again clears it
      } else {
        changed = game.setValue(selected, digit);
      }
    }
    return changed ? Change::State : Change::None;
  }
  return Change::None;
}

void SudokuActivity::drawCell(const Rect& cell, const int index) const {
  if (index == selected) renderer.fillRectDither(cell.x, cell.y, cell.width, cell.height, Color::LightGray);
  const uint8_t value = game.value(index);
  if (value != 0) {
    const char text[2] = {static_cast<char>('0' + value), '\0'};
    drawCenteredText(GAME_LARGE_FONT_ID, cell, text, true, game.isGiven(index));
    if (game.hasConflict(index)) {
      const int width = cell.width / 2;
      renderer.fillRect(cell.x + (cell.width - width) / 2, cell.y + cell.height - cell.height / 6, width, 3);
    }
    return;
  }
  const uint16_t notes = game.notes(index);
  if (notes == 0) return;
  const int sub = cell.width / 3;
  for (int digit = 1; digit <= 9; ++digit) {
    if (!(notes & (1u << digit))) continue;
    const char text[2] = {static_cast<char>('0' + digit), '\0'};
    const Rect spot(cell.x + ((digit - 1) % 3) * sub, cell.y + ((digit - 1) / 3) * sub, sub, sub);
    drawCenteredText(SMALL_FONT_ID, spot, text);
  }
}

void SudokuActivity::drawGame(const GameLayout& layout) {
  const Rect board = boardRect(layout);
  const int cell = board.width / Sudoku::SIZE;
  for (int index = 0; index < Sudoku::CELLS; ++index) {
    drawCell(Rect(board.x + (index % Sudoku::SIZE) * cell, board.y + (index / Sudoku::SIZE) * cell, cell, cell), index);
  }
  // Thick lines around the 3x3 boxes, thin lines between cells.
  for (int line = 0; line <= Sudoku::SIZE; ++line) {
    const int width = line % 3 == 0 ? 3 : 1;
    const int offset = std::min(line * cell - width / 2, board.width - width);
    renderer.fillRect(board.x + offset, board.y, width, board.height);
    renderer.fillRect(board.x, board.y + offset, board.width, width);
  }

  char label[2] = {'\0', '\0'};
  for (int key = 0; key < KEY_COUNT; ++key) {
    label[0] = static_cast<char>('1' + key);
    drawButton(keyRect(layout, key), key == ERASE_KEY ? tr(STR_GAMES_ERASE) : label, false);
  }
}

#endif
