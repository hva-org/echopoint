#pragma once

#include <cstdint>
#include <type_traits>

#include "GameRng.h"

namespace games {

class Sudoku {
 public:
  static constexpr int SIZE = 9;
  static constexpr int CELLS = SIZE * SIZE;
  enum class Difficulty : uint8_t { Easy, Medium, Hard, Count };

  // Saved to the SD card as raw bytes; valid() guards every field on load.
  struct State {
    uint8_t solution[CELLS];  // 1..9
    uint8_t value[CELLS];     // 0 = empty, else 1..9; givens hold their digit
    uint8_t given[CELLS];     // 0 or 1
    uint16_t notes[CELLS];    // bit d set = pencil mark d (1..9)
    uint8_t difficulty;
  };
  static_assert(std::is_trivially_copyable_v<State>);

  void generate(Difficulty difficulty, GameRng& rng);

  bool isGiven(int cell) const { return state.given[cell] != 0; }
  uint8_t value(int cell) const { return state.value[cell]; }
  uint16_t notes(int cell) const { return state.notes[cell]; }
  Difficulty difficulty() const { return static_cast<Difficulty>(state.difficulty); }
  int clueCount() const;

  // Each returns false when nothing changed (givens never change).
  bool setValue(int cell, uint8_t digit);
  bool toggleNote(int cell, uint8_t digit);
  bool erase(int cell);

  // True when another cell in the same row, column or box holds this cell's digit.
  bool hasConflict(int cell) const;
  bool isSolved() const;

  bool valid() const;
  State& raw() { return state; }
  const State& raw() const { return state; }

  // Counts solutions of grid (0 = empty cell), stopping at limit. grid is restored.
  static int countSolutions(uint8_t* grid, int limit);

 private:
  State state{};
};

}  // namespace games
