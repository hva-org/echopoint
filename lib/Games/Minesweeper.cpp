#include "Minesweeper.h"

#include <algorithm>
#include <cstdlib>

namespace games {

namespace {
constexpr int MIN_SIDE = 4;  // keeps room for mines outside the 3x3 safe start
constexpr int SAFE_START_CELLS = 9;
}  // namespace

void Minesweeper::newGame(const int cols, const int rows, const int mines, const uint8_t difficulty) {
  state = State{};
  state.cols = static_cast<uint8_t>(std::clamp(cols, MIN_SIDE, MAX_COLS));
  state.rows = static_cast<uint8_t>(std::clamp(rows, MIN_SIDE, MAX_ROWS));
  state.mineCount = static_cast<uint16_t>(std::clamp(mines, 1, cellCount() - SAFE_START_CELLS));
  state.difficulty = difficulty;
}

bool Minesweeper::neighbours(const int a, const int b) const {
  return std::abs(a / state.cols - b / state.cols) <= 1 && std::abs(a % state.cols - b % state.cols) <= 1;
}

void Minesweeper::placeMines(const int safeCell, GameRng& rng) {
  // newGame() leaves at least SAFE_START_CELLS free cells, so this ends.
  int placed = 0;
  while (placed < state.mineCount) {
    const int cell = static_cast<int>(rng.below(static_cast<uint32_t>(cellCount())));
    if (isMine(cell) || neighbours(cell, safeCell)) continue;
    state.cells[cell] |= CELL_MINE;
    ++placed;
  }
  state.minesPlaced = 1;
  computeCounts();
}

void Minesweeper::placeMinesForTest(const uint16_t* cells, const int count) {
  for (int i = 0; i < cellCount(); ++i) state.cells[i] &= static_cast<uint8_t>(~CELL_MINE);
  for (int i = 0; i < count; ++i) state.cells[cells[i]] |= CELL_MINE;
  state.mineCount = static_cast<uint16_t>(count);
  state.minesPlaced = 1;
  computeCounts();
}

int Minesweeper::countAround(const int cell) const {
  int count = 0;
  const int r = cell / state.cols, c = cell % state.cols;
  for (int dr = -1; dr <= 1; ++dr) {
    for (int dc = -1; dc <= 1; ++dc) {
      const int rr = r + dr, cc = c + dc;
      if ((dr || dc) && rr >= 0 && rr < state.rows && cc >= 0 && cc < state.cols && isMine(rr * state.cols + cc)) {
        ++count;
      }
    }
  }
  return count;
}

void Minesweeper::computeCounts() {
  for (int cell = 0; cell < cellCount(); ++cell) {
    state.cells[cell] = static_cast<uint8_t>((state.cells[cell] & CELL_FLAGS_MASK) | (countAround(cell) << 4));
  }
}

bool Minesweeper::open(const int cell) {
  if (isRevealed(cell) || isFlagged(cell)) return false;
  state.cells[cell] |= CELL_REVEALED;
  if (!isMine(cell)) return true;
  state.status = static_cast<uint8_t>(Status::Lost);
  for (int i = 0; i < cellCount(); ++i) {
    if (isMine(i)) state.cells[i] |= CELL_REVEALED;
  }
  return true;
}

// Repeated sweeps instead of a stack: no scratch memory, and the grid is tiny.
void Minesweeper::floodOpen() {
  if (status() != Status::Playing) return;
  bool changed = true;
  while (changed) {
    changed = false;
    for (int cell = 0; cell < cellCount(); ++cell) {
      if (!isRevealed(cell) || isMine(cell) || adjacent(cell) != 0) continue;
      const int r = cell / state.cols, c = cell % state.cols;
      for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
          const int rr = r + dr, cc = c + dc;
          if (rr < 0 || rr >= state.rows || cc < 0 || cc >= state.cols) continue;
          const int other = rr * state.cols + cc;
          if (!isRevealed(other) && !isFlagged(other)) {
            state.cells[other] |= CELL_REVEALED;
            changed = true;
          }
        }
      }
    }
  }
}

void Minesweeper::finishIfWon() {
  if (status() != Status::Playing) return;
  int opened = 0;
  for (int cell = 0; cell < cellCount(); ++cell) opened += isRevealed(cell) ? 1 : 0;
  if (opened != cellCount() - state.mineCount) return;
  state.status = static_cast<uint8_t>(Status::Won);
  for (int cell = 0; cell < cellCount(); ++cell) {
    if (isMine(cell)) state.cells[cell] |= CELL_FLAG;
  }
}

bool Minesweeper::reveal(const int cell, GameRng& rng) {
  if (status() != Status::Playing || cell < 0 || cell >= cellCount() || isFlagged(cell)) return false;
  if (!state.minesPlaced) placeMines(cell, rng);

  bool changed = false;
  if (!isRevealed(cell)) {
    changed = open(cell);
  } else if (adjacent(cell) > 0) {
    // Chord: an opened number whose flags all sit opens its other neighbours.
    const int r = cell / state.cols, c = cell % state.cols;
    int flags = 0;
    for (int dr = -1; dr <= 1; ++dr) {
      for (int dc = -1; dc <= 1; ++dc) {
        const int rr = r + dr, cc = c + dc;
        if (rr >= 0 && rr < state.rows && cc >= 0 && cc < state.cols && isFlagged(rr * state.cols + cc)) ++flags;
      }
    }
    if (flags != adjacent(cell)) return false;
    for (int dr = -1; dr <= 1; ++dr) {
      for (int dc = -1; dc <= 1; ++dc) {
        const int rr = r + dr, cc = c + dc;
        if (rr >= 0 && rr < state.rows && cc >= 0 && cc < state.cols && status() == Status::Playing) {
          changed |= open(rr * state.cols + cc);
        }
      }
    }
  }
  floodOpen();
  finishIfWon();
  return changed;
}

bool Minesweeper::toggleFlag(const int cell) {
  if (status() != Status::Playing || cell < 0 || cell >= cellCount() || isRevealed(cell)) return false;
  state.cells[cell] ^= CELL_FLAG;
  return true;
}

int Minesweeper::minesLeft() const {
  int flags = 0;
  for (int cell = 0; cell < cellCount(); ++cell) flags += isFlagged(cell) ? 1 : 0;
  return state.mineCount - flags;
}

bool Minesweeper::valid() const {
  if (state.cols < MIN_SIDE || state.cols > MAX_COLS || state.rows < MIN_SIDE || state.rows > MAX_ROWS) return false;
  const int n = cellCount();
  if (state.mineCount < 1 || state.mineCount > n - SAFE_START_CELLS) return false;
  if (state.status > static_cast<uint8_t>(Status::Lost) || state.minesPlaced > 1) return false;
  int mines = 0;
  for (int cell = 0; cell < MAX_CELLS; ++cell) {
    const uint8_t bits = state.cells[cell];
    if (cell >= n) {
      if (bits != 0) return false;
      continue;
    }
    if ((bits & 0x08) != 0 || (bits >> 4) > 8) return false;
    if (!state.minesPlaced && (bits & (CELL_MINE | CELL_REVEALED))) return false;
    mines += (bits & CELL_MINE) ? 1 : 0;
  }
  if (!state.minesPlaced) return true;
  if (mines != state.mineCount) return false;
  // Stored neighbour counts must match the mines, or the board would lie.
  for (int cell = 0; cell < n; ++cell) {
    if (countAround(cell) != adjacent(cell)) return false;
  }
  return true;
}

}  // namespace games
