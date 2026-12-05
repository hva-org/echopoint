#include "Nonogram.h"

#include <algorithm>
#include <cstring>

namespace games {

namespace {

constexpr int MIN_SIZE = 5;
constexpr uint32_t FILL_PERCENT = 55;

int lineRuns(const uint8_t* cells, const int start, const int stride, const int length, const uint8_t value,
             uint8_t* out) {
  int count = 0;
  int run = 0;
  for (int i = 0; i <= length; ++i) {
    if (i < length && cells[start + i * stride] == value) {
      ++run;
    } else if (run > 0) {
      out[count++] = static_cast<uint8_t>(run);
      run = 0;
    }
  }
  return count;
}

// Enumerates every placement of the clue blocks that agrees with the known cells,
// recording which cells can be filled and which can be empty.
struct LineSolver {
  const uint8_t* clues;
  int clueCount;
  const int8_t* known;
  int length;
  int remaining[Nonogram::MAX_CLUES + 1];  // cells needed by blocks i.. incl. gaps
  int8_t current[Nonogram::MAX_SIZE];
  uint8_t canFill[Nonogram::MAX_SIZE];
  uint8_t canEmpty[Nonogram::MAX_SIZE];
  bool any;

  void place(const int block, const int pos) {
    if (block == clueCount) {
      for (int i = pos; i < length; ++i) {
        if (known[i] == 1) return;
        current[i] = 0;
      }
      for (int i = 0; i < length; ++i) (current[i] ? canFill : canEmpty)[i] = 1;
      any = true;
      return;
    }
    const int blockLength = clues[block];
    for (int start = pos; start + remaining[block] <= length; ++start) {
      // The cell before this start would be a gap; a known filled cell there ends the search.
      if (start > pos && known[start - 1] == 1) break;
      bool fits = true;
      for (int i = start; i < start + blockLength && fits; ++i) fits = known[i] != 0;
      const int end = start + blockLength;
      if (end < length && known[end] == 1) fits = false;
      if (!fits) continue;
      for (int i = pos; i < start; ++i) current[i] = 0;
      for (int i = start; i < end; ++i) current[i] = 1;
      if (end < length) current[end] = 0;
      place(block + 1, end < length ? end + 1 : end);
    }
  }
};

}  // namespace

bool Nonogram::solveLine(const uint8_t* clues, const int clueCount, int8_t* cells, const int length) {
  LineSolver solver{};
  solver.clues = clues;
  solver.clueCount = clueCount;
  solver.known = cells;
  solver.length = length;
  solver.remaining[clueCount] = 0;
  for (int i = clueCount - 1; i >= 0; --i) {
    solver.remaining[i] = clues[i] + solver.remaining[i + 1] + (i + 1 < clueCount ? 1 : 0);
  }
  solver.place(0, 0);
  if (!solver.any) return false;
  for (int i = 0; i < length; ++i) {
    if (solver.canFill[i] && !solver.canEmpty[i]) cells[i] = 1;
    if (solver.canEmpty[i] && !solver.canFill[i]) cells[i] = 0;
  }
  return true;
}

bool Nonogram::solvableByLines(const uint8_t* solution, const int size) {
  int8_t grid[MAX_CELLS];
  memset(grid, -1, sizeof(grid));
  uint8_t clues[MAX_CLUES];
  int8_t line[MAX_SIZE];
  bool changed = true;
  while (changed) {
    changed = false;
    for (int pass = 0; pass < 2; ++pass) {
      const bool rows = pass == 0;
      const int stride = rows ? 1 : size;
      for (int index = 0; index < size; ++index) {
        const int start = rows ? index * size : index;
        const int clueCount = lineRuns(solution, start, stride, size, 1, clues);
        for (int i = 0; i < size; ++i) line[i] = grid[start + i * stride];
        if (!solveLine(clues, clueCount, line, size)) return false;
        for (int i = 0; i < size; ++i) {
          if (grid[start + i * stride] != line[i]) {
            grid[start + i * stride] = line[i];
            changed = true;
          }
        }
      }
    }
  }
  for (int cell = 0; cell < size * size; ++cell) {
    if (grid[cell] < 0) return false;
  }
  return true;
}

int Nonogram::generate(const int size, GameRng& rng) {
  state = State{};
  state.size = static_cast<uint8_t>(std::clamp(size, MIN_SIZE, MAX_SIZE));
  const int cells = state.size * state.size;
  for (int attempt = 1; attempt <= MAX_ATTEMPTS; ++attempt) {
    for (int cell = 0; cell < cells; ++cell) state.solution[cell] = rng.below(100) < FILL_PERCENT ? 1 : 0;
    if (solvableByLines(state.solution, state.size)) return attempt;
  }
  // Keep the last picture: isSolved() accepts any grid that matches the clues.
  return MAX_ATTEMPTS;
}

bool Nonogram::toggle(const int cell, const bool fill) {
  if (cell < 0 || cell >= state.size * state.size) return false;
  const Mark target = fill ? FILLED : CROSSED;
  state.marks[cell] = state.marks[cell] == target ? EMPTY : target;
  return true;
}

int Nonogram::runs(const uint8_t* cells, const int start, const int stride, const int length, const uint8_t value,
                   uint8_t* out) const {
  return lineRuns(cells, start, stride, length, value, out);
}

int Nonogram::rowClues(const int row, uint8_t* out) const {
  return runs(state.solution, row * state.size, 1, state.size, 1, out);
}

int Nonogram::columnClues(const int column, uint8_t* out) const {
  return runs(state.solution, column, state.size, state.size, 1, out);
}

bool Nonogram::isSolved() const {
  uint8_t expected[MAX_CLUES];
  uint8_t actual[MAX_CLUES];
  for (int pass = 0; pass < 2; ++pass) {
    const bool rows = pass == 0;
    const int stride = rows ? 1 : state.size;
    for (int index = 0; index < state.size; ++index) {
      const int start = rows ? index * state.size : index;
      const int expectedCount = runs(state.solution, start, stride, state.size, 1, expected);
      const int actualCount = runs(state.marks, start, stride, state.size, FILLED, actual);
      if (expectedCount != actualCount || memcmp(expected, actual, static_cast<size_t>(expectedCount)) != 0) {
        return false;
      }
    }
  }
  return true;
}

bool Nonogram::valid() const {
  if (state.size < MIN_SIZE || state.size > MAX_SIZE) return false;
  const int cells = state.size * state.size;
  for (int cell = 0; cell < MAX_CELLS; ++cell) {
    if (cell >= cells) {
      if (state.solution[cell] != 0 || state.marks[cell] != 0) return false;
    } else if (state.solution[cell] > 1 || state.marks[cell] > CROSSED) {
      return false;
    }
  }
  return true;
}

}  // namespace games
