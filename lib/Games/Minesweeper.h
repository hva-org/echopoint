#pragma once

#include <cstdint>
#include <type_traits>

#include "GameRng.h"

namespace games {

class Minesweeper {
 public:
  static constexpr int MAX_COLS = 16;
  static constexpr int MAX_ROWS = 24;
  static constexpr int MAX_CELLS = MAX_COLS * MAX_ROWS;
  enum class Status : uint8_t { Playing, Won, Lost };

  // Saved to the SD card as raw bytes; valid() guards every field on load.
  struct State {
    uint8_t cols;
    uint8_t rows;
    uint16_t mineCount;
    uint8_t status;
    uint8_t minesPlaced;  // mines are laid on the first reveal
    uint8_t difficulty;
    uint8_t reserved;
    uint8_t cells[MAX_CELLS];  // CELL_* flags plus the neighbour count in the high nibble
  };
  static_assert(std::is_trivially_copyable_v<State>);

  void newGame(int cols, int rows, int mines, uint8_t difficulty);

  // Opens a cell (or chords an opened number). Returns true if anything changed.
  bool reveal(int cell, GameRng& rng);
  bool toggleFlag(int cell);

  int cols() const { return state.cols; }
  int rows() const { return state.rows; }
  int cellCount() const { return state.cols * state.rows; }
  Status status() const { return static_cast<Status>(state.status); }
  uint8_t difficulty() const { return state.difficulty; }
  int minesLeft() const;
  bool isMine(int cell) const { return state.cells[cell] & CELL_MINE; }
  bool isRevealed(int cell) const { return state.cells[cell] & CELL_REVEALED; }
  bool isFlagged(int cell) const { return state.cells[cell] & CELL_FLAG; }
  int adjacent(int cell) const { return state.cells[cell] >> 4; }

  bool valid() const;
  State& raw() { return state; }
  const State& raw() const { return state; }

  // For tests: lays mines at fixed cells instead of on the first reveal.
  void placeMinesForTest(const uint16_t* cells, int count);

 private:
  static constexpr uint8_t CELL_MINE = 0x01;
  static constexpr uint8_t CELL_REVEALED = 0x02;
  static constexpr uint8_t CELL_FLAG = 0x04;
  static constexpr uint8_t CELL_FLAGS_MASK = 0x07;

  bool neighbours(int a, int b) const;
  void placeMines(int safeCell, GameRng& rng);
  int countAround(int cell) const;
  void computeCounts();
  bool open(int cell);
  void floodOpen();
  void finishIfWon();

  State state{};
};

}  // namespace games
