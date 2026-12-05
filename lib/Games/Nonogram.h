#pragma once

#include <cstdint>
#include <type_traits>

#include "GameRng.h"

namespace games {

class Nonogram {
 public:
  static constexpr int MAX_SIZE = 10;
  static constexpr int MAX_CELLS = MAX_SIZE * MAX_SIZE;
  static constexpr int MAX_CLUES = (MAX_SIZE + 1) / 2;
  static constexpr int MAX_ATTEMPTS = 64;
  enum Mark : uint8_t { EMPTY = 0, FILLED = 1, CROSSED = 2 };

  // Saved to the SD card as raw bytes; valid() guards every field on load.
  struct State {
    uint8_t size;
    uint8_t reserved[3];
    uint8_t solution[MAX_CELLS];  // 0 or 1, row-major over size x size
    uint8_t marks[MAX_CELLS];     // Mark
  };
  static_assert(std::is_trivially_copyable_v<State>);

  // Makes a random picture that the line solver can finish without guessing.
  // Returns the number of attempts used (MAX_ATTEMPTS = gave up and kept the last).
  int generate(int size, GameRng& rng);

  // Fill mode toggles FILLED, otherwise CROSSED; returns false if nothing changed.
  bool toggle(int cell, bool fill);
  uint8_t mark(int cell) const { return state.marks[cell]; }
  int size() const { return state.size; }

  // Clue runs of the solution; count is 0 for an empty line.
  int rowClues(int row, uint8_t* out) const;
  int columnClues(int column, uint8_t* out) const;
  // Solved when the filled marks give the same clues as the solution.
  bool isSolved() const;

  bool valid() const;
  State& raw() { return state; }
  const State& raw() const { return state; }

  // Line solver over a whole puzzle; true when every cell is decided.
  static bool solvableByLines(const uint8_t* solution, int size);
  // One line: cells are -1 unknown, 0 empty, 1 filled; false on contradiction.
  static bool solveLine(const uint8_t* clues, int clueCount, int8_t* cells, int length);

 private:
  int runs(const uint8_t* cells, int start, int stride, int length, uint8_t value, uint8_t* out) const;

  State state{};
};

}  // namespace games
