#include <gtest/gtest.h>

#include <cstring>

#include "Game2048.h"

using games::Game2048;
using games::GameRng;
using Dir = Game2048::Direction;

namespace {

// Rows top to bottom as exponents (1 = tile 2).
void setBoard(Game2048& game, const uint8_t (&tiles)[16]) { memcpy(game.raw().tiles, tiles, sizeof(tiles)); }

int tileCount(const Game2048& game) {
  int count = 0;
  for (int cell = 0; cell < Game2048::CELLS; ++cell) count += game.tile(cell) != 0 ? 1 : 0;
  return count;
}

}  // namespace

TEST(Game2048Test, NewGameHasTwoTilesAndKeepsBest) {
  GameRng rng(1);
  Game2048 game;
  game.raw().best = 512;
  game.raw().score = 300;
  game.newGame(rng);
  EXPECT_EQ(tileCount(game), 2);
  EXPECT_EQ(game.score(), 0u);
  EXPECT_EQ(game.best(), 512u);
  EXPECT_TRUE(game.valid());
}

TEST(Game2048Test, EachTileMergesOncePerMove) {
  GameRng rng(1);
  Game2048 game;
  setBoard(game, {1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  ASSERT_TRUE(game.move(Dir::Left, rng));
  EXPECT_EQ(game.tile(0), 2);
  EXPECT_EQ(game.tile(1), 2);
  EXPECT_EQ(game.score(), 8u);
  EXPECT_EQ(tileCount(game), 3);  // two merged tiles plus the new one

  setBoard(game, {1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  ASSERT_TRUE(game.move(Dir::Left, rng));
  EXPECT_EQ(game.tile(0), 2);
  EXPECT_EQ(game.tile(1), 2);  // the new 4 does not merge with the old 4
}

TEST(Game2048Test, MovesFollowTheirDirection) {
  GameRng rng(1);
  Game2048 game;
  setBoard(game, {0, 0, 0, 0, 0, 3, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0});
  ASSERT_TRUE(game.move(Dir::Right, rng));
  EXPECT_EQ(game.tile(7), 4);

  setBoard(game, {0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0});
  ASSERT_TRUE(game.move(Dir::Up, rng));
  EXPECT_EQ(game.tile(1), 3);

  setBoard(game, {0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0});
  ASSERT_TRUE(game.move(Dir::Down, rng));
  EXPECT_EQ(game.tile(13), 3);
}

TEST(Game2048Test, AMoveThatChangesNothingAddsNoTile) {
  GameRng rng(1);
  Game2048 game;
  setBoard(game, {1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  EXPECT_FALSE(game.move(Dir::Left, rng));
  EXPECT_EQ(tileCount(game), 2);
  EXPECT_EQ(game.score(), 0u);
}

TEST(Game2048Test, DetectsGameOverAndTheWinningTile) {
  GameRng rng(1);
  Game2048 game;
  // The only move merges the two 2s in the bottom row, leaving cell 12 for the new tile.
  setBoard(game, {1, 2, 1, 2, 2, 1, 2, 1, 1, 2, 1, 3, 3, 4, 1, 1});
  ASSERT_TRUE(game.move(Dir::Right, rng));
  EXPECT_EQ(game.tile(15), 2);
  // Only a new 2 (exponent 1) can still merge, with the 2 above it in cell 8.
  EXPECT_EQ(game.isOver(), game.tile(12) != 1);

  setBoard(game, {10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  game.raw().over = 0;
  ASSERT_TRUE(game.move(Dir::Left, rng));
  EXPECT_EQ(game.tile(0), 11);
  EXPECT_TRUE(game.reachedWin());
}

TEST(Game2048Test, ValidRejectsCorruptState) {
  GameRng rng(4);
  Game2048 game;
  game.newGame(rng);
  ASSERT_TRUE(game.valid());

  Game2048 bad = game;
  bad.raw().tiles[3] = 30;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().score = bad.raw().best + 1;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().over = 2;
  EXPECT_FALSE(bad.valid());
}
