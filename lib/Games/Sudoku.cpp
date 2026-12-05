#include "Sudoku.h"

#include <cstring>

namespace games {

namespace {

constexpr uint16_t ALL_DIGITS = 0x3FE;  // bits 1..9
constexpr int CLUE_TARGET[] = {40, 32, 26};

int boxOf(const int cell) { return (cell / 27) * 3 + (cell % 9) / 3; }

int bitCount(uint16_t bits) {
  int count = 0;
  for (; bits != 0; bits &= bits - 1) ++count;
  return count;
}

// Digit masks already used per row, column and box.
struct Masks {
  uint16_t row[9];
  uint16_t col[9];
  uint16_t box[9];

  bool load(const uint8_t* grid) {
    memset(this, 0, sizeof(*this));
    for (int cell = 0; cell < Sudoku::CELLS; ++cell) {
      if (grid[cell] == 0) continue;
      const uint16_t bit = static_cast<uint16_t>(1u << grid[cell]);
      const int r = cell / 9, c = cell % 9, b = boxOf(cell);
      if ((row[r] | col[c] | box[b]) & bit) return false;
      row[r] |= bit;
      col[c] |= bit;
      box[b] |= bit;
    }
    return true;
  }
  uint16_t candidates(const int cell) const {
    return static_cast<uint16_t>(ALL_DIGITS & ~(row[cell / 9] | col[cell % 9] | box[boxOf(cell)]));
  }
  void toggle(const int cell, const uint8_t digit) {
    const uint16_t bit = static_cast<uint16_t>(1u << digit);
    row[cell / 9] ^= bit;
    col[cell % 9] ^= bit;
    box[boxOf(cell)] ^= bit;
  }
};

// Empty cell with the fewest candidates; -1 when the grid is full.
int pickCell(const uint8_t* grid, const Masks& masks, uint16_t& candidates) {
  int best = -1;
  int bestCount = 10;
  for (int cell = 0; cell < Sudoku::CELLS; ++cell) {
    if (grid[cell] != 0) continue;
    const uint16_t cand = masks.candidates(cell);
    const int count = bitCount(cand);
    if (count < bestCount) {
      best = cell;
      bestCount = count;
      candidates = cand;
      if (count <= 1) break;
    }
  }
  return best;
}

// Recursion depth is bounded by the 81 cells.
int countFrom(uint8_t* grid, Masks& masks, const int limit) {
  uint16_t cand = 0;
  const int cell = pickCell(grid, masks, cand);
  if (cell < 0) return 1;
  int found = 0;
  for (uint8_t digit = 1; digit <= 9 && found < limit; ++digit) {
    if (!(cand & (1u << digit))) continue;
    grid[cell] = digit;
    masks.toggle(cell, digit);
    found += countFrom(grid, masks, limit - found);
    masks.toggle(cell, digit);
    grid[cell] = 0;
  }
  return found;
}

// Fills every empty cell with a random valid completion; false if none exists.
bool fillRandom(uint8_t* grid, Masks& masks, GameRng& rng) {
  uint16_t cand = 0;
  const int cell = pickCell(grid, masks, cand);
  if (cell < 0) return true;
  uint8_t digits[9];
  int count = 0;
  for (uint8_t digit = 1; digit <= 9; ++digit) {
    if (cand & (1u << digit)) digits[count++] = digit;
  }
  rng.shuffle(digits, count);
  for (int i = 0; i < count; ++i) {
    grid[cell] = digits[i];
    masks.toggle(cell, digits[i]);
    if (fillRandom(grid, masks, rng)) return true;
    masks.toggle(cell, digits[i]);
    grid[cell] = 0;
  }
  return false;
}

}  // namespace

int Sudoku::countSolutions(uint8_t* grid, const int limit) {
  Masks masks;
  if (!masks.load(grid)) return 0;
  return countFrom(grid, masks, limit);
}

void Sudoku::generate(const Difficulty level, GameRng& rng) {
  state = State{};
  state.difficulty = static_cast<uint8_t>(level);

  Masks masks;
  masks.load(state.solution);
  fillRandom(state.solution, masks, rng);

  uint8_t puzzle[CELLS];
  memcpy(puzzle, state.solution, CELLS);
  uint8_t order[CELLS];
  for (int i = 0; i < CELLS; ++i) order[i] = static_cast<uint8_t>(i);
  rng.shuffle(order, CELLS);

  const int target = CLUE_TARGET[static_cast<int>(level)];
  int clues = CELLS;
  uint8_t scratch[CELLS];
  for (int i = 0; i < CELLS && clues > target; ++i) {
    const int cell = order[i];
    const uint8_t saved = puzzle[cell];
    puzzle[cell] = 0;
    memcpy(scratch, puzzle, CELLS);
    if (countSolutions(scratch, 2) == 1) {
      --clues;
    } else {
      puzzle[cell] = saved;
    }
  }

  for (int cell = 0; cell < CELLS; ++cell) {
    state.value[cell] = puzzle[cell];
    state.given[cell] = puzzle[cell] != 0 ? 1 : 0;
  }
}

int Sudoku::clueCount() const {
  int count = 0;
  for (int cell = 0; cell < CELLS; ++cell) count += state.given[cell];
  return count;
}

bool Sudoku::setValue(const int cell, const uint8_t digit) {
  if (cell < 0 || cell >= CELLS || digit < 1 || digit > 9 || isGiven(cell)) return false;
  if (state.value[cell] == digit && state.notes[cell] == 0) return false;
  state.value[cell] = digit;
  state.notes[cell] = 0;
  return true;
}

bool Sudoku::toggleNote(const int cell, const uint8_t digit) {
  if (cell < 0 || cell >= CELLS || digit < 1 || digit > 9 || isGiven(cell) || state.value[cell] != 0) return false;
  state.notes[cell] ^= static_cast<uint16_t>(1u << digit);
  return true;
}

bool Sudoku::erase(const int cell) {
  if (cell < 0 || cell >= CELLS || isGiven(cell)) return false;
  if (state.value[cell] == 0 && state.notes[cell] == 0) return false;
  state.value[cell] = 0;
  state.notes[cell] = 0;
  return true;
}

bool Sudoku::hasConflict(const int cell) const {
  const uint8_t digit = state.value[cell];
  if (digit == 0) return false;
  const int r = cell / 9, c = cell % 9, b = boxOf(cell);
  for (int other = 0; other < CELLS; ++other) {
    if (other == cell || state.value[other] != digit) continue;
    if (other / 9 == r || other % 9 == c || boxOf(other) == b) return true;
  }
  return false;
}

bool Sudoku::isSolved() const {
  for (int cell = 0; cell < CELLS; ++cell) {
    if (state.value[cell] == 0) return false;
  }
  Masks masks;
  return masks.load(state.value);
}

bool Sudoku::valid() const {
  if (state.difficulty >= static_cast<uint8_t>(Difficulty::Count)) return false;
  Masks masks;
  for (int cell = 0; cell < CELLS; ++cell) {
    const uint8_t solution = state.solution[cell];
    const uint8_t value = state.value[cell];
    if (solution < 1 || solution > 9 || value > 9 || state.given[cell] > 1) return false;
    if (state.given[cell] && value != solution) return false;
    if ((state.notes[cell] & ~ALL_DIGITS) != 0) return false;
  }
  return masks.load(state.solution);
}

}  // namespace games
