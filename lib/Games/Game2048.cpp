#include "Game2048.h"

namespace games {

namespace {

// Cell index of step k along line i, where step 0 is the edge tiles slide towards.
int lineCell(const Game2048::Direction direction, const int line, const int step) {
  constexpr int LAST = Game2048::SIZE - 1;
  switch (direction) {
    case Game2048::Direction::Left:
      return line * Game2048::SIZE + step;
    case Game2048::Direction::Right:
      return line * Game2048::SIZE + (LAST - step);
    case Game2048::Direction::Up:
      return step * Game2048::SIZE + line;
    case Game2048::Direction::Down:
      break;
  }
  return (LAST - step) * Game2048::SIZE + line;
}

}  // namespace

void Game2048::newGame(GameRng& rng) {
  const uint32_t best = state.best;
  state = State{};
  state.best = best;
  spawnTile(rng);
  spawnTile(rng);
}

void Game2048::spawnTile(GameRng& rng) {
  int empty = 0;
  for (int cell = 0; cell < CELLS; ++cell) empty += state.tiles[cell] == 0 ? 1 : 0;
  if (empty == 0) return;
  int pick = static_cast<int>(rng.below(static_cast<uint32_t>(empty)));
  for (int cell = 0; cell < CELLS; ++cell) {
    if (state.tiles[cell] != 0) continue;
    if (pick-- == 0) {
      state.tiles[cell] = rng.below(10) == 0 ? 2 : 1;
      return;
    }
  }
}

bool Game2048::canMove() const {
  for (int cell = 0; cell < CELLS; ++cell) {
    const uint8_t value = state.tiles[cell];
    if (value == 0) return true;
    if (cell % SIZE < SIZE - 1 && state.tiles[cell + 1] == value) return true;
    if (cell + SIZE < CELLS && state.tiles[cell + SIZE] == value) return true;
  }
  return false;
}

bool Game2048::move(const Direction direction, GameRng& rng) {
  if (state.over) return false;
  bool moved = false;
  for (int line = 0; line < SIZE; ++line) {
    uint8_t out[SIZE] = {};
    int count = 0;
    bool canMerge = false;  // a tile merges at most once per move
    for (int step = 0; step < SIZE; ++step) {
      const uint8_t value = state.tiles[lineCell(direction, line, step)];
      if (value == 0) continue;
      if (canMerge && out[count - 1] == value && value < MAX_EXPONENT) {
        ++out[count - 1];
        state.score += 1u << out[count - 1];
        if (out[count - 1] >= WIN_EXPONENT) state.reachedWin = 1;
        canMerge = false;
      } else {
        out[count++] = value;
        canMerge = true;
      }
    }
    for (int step = 0; step < SIZE; ++step) {
      uint8_t& cell = state.tiles[lineCell(direction, line, step)];
      if (cell != out[step]) {
        cell = out[step];
        moved = true;
      }
    }
  }
  if (!moved) return false;
  if (state.score > state.best) state.best = state.score;
  spawnTile(rng);
  state.over = canMove() ? 0 : 1;
  return true;
}

bool Game2048::valid() const {
  if (state.reachedWin > 1 || state.over > 1 || state.score > state.best) return false;
  for (int cell = 0; cell < CELLS; ++cell) {
    if (state.tiles[cell] > MAX_EXPONENT) return false;
  }
  return true;
}

}  // namespace games
