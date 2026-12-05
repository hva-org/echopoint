#pragma once

#include <cstdint>
#include <type_traits>

#include "GameRng.h"

namespace games {

class Game2048 {
 public:
  static constexpr int SIZE = 4;
  static constexpr int CELLS = SIZE * SIZE;
  static constexpr uint8_t WIN_EXPONENT = 11;  // 2^11 = 2048
  static constexpr uint8_t MAX_EXPONENT = 17;  // the largest tile a 4x4 board can make
  enum class Direction : uint8_t { Left, Right, Up, Down };

  // Saved to the SD card as raw bytes; valid() guards every field on load.
  struct State {
    uint32_t score;
    uint32_t best;
    uint8_t tiles[CELLS];  // 0 = empty, else the tile is 2^value
    uint8_t reachedWin;    // 2048 was made at least once
    uint8_t over;
    uint8_t reserved[2];
  };
  static_assert(std::is_trivially_copyable_v<State>);

  // Keeps the best score.
  void newGame(GameRng& rng);
  // Returns true if any tile moved; then one new tile appears.
  bool move(Direction direction, GameRng& rng);

  uint8_t tile(int cell) const { return state.tiles[cell]; }
  uint32_t score() const { return state.score; }
  uint32_t best() const { return state.best; }
  bool isOver() const { return state.over != 0; }
  bool reachedWin() const { return state.reachedWin != 0; }

  bool valid() const;
  State& raw() { return state; }
  const State& raw() const { return state; }

 private:
  void spawnTile(GameRng& rng);
  bool canMove() const;

  State state{};
};

}  // namespace games
