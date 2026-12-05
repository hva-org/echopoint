#include <gtest/gtest.h>

#include "Minesweeper.h"

using games::GameRng;
using games::Minesweeper;

TEST(MinesweeperTest, FirstRevealAndItsNeighboursAreNeverMines) {
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    GameRng rng(seed);
    Minesweeper game;
    game.newGame(9, 12, 22, 2);
    const int first = static_cast<int>(seed % 108);
    game.reveal(first, rng);
    ASSERT_TRUE(game.valid());
    EXPECT_NE(game.status(), Minesweeper::Status::Lost);
    const int r = first / 9, c = first % 9;
    for (int dr = -1; dr <= 1; ++dr) {
      for (int dc = -1; dc <= 1; ++dc) {
        const int rr = r + dr, cc = c + dc;
        if (rr >= 0 && rr < 12 && cc >= 0 && cc < 9) {
          EXPECT_FALSE(game.isMine(rr * 9 + cc));
        }
      }
    }
    int mines = 0;
    for (int cell = 0; cell < game.cellCount(); ++cell) mines += game.isMine(cell) ? 1 : 0;
    EXPECT_EQ(mines, 22);
  }
}

TEST(MinesweeperTest, FloodFillOpensTheZeroRegion) {
  GameRng rng(1);
  Minesweeper game;
  game.newGame(5, 5, 1, 0);
  const uint16_t mine[] = {24};  // bottom-right corner
  game.placeMinesForTest(mine, 1);

  ASSERT_TRUE(game.reveal(0, rng));
  // Every cell but the mine opens, so the game is won and the mine flagged.
  for (int cell = 0; cell < 24; ++cell) EXPECT_TRUE(game.isRevealed(cell)) << cell;
  EXPECT_EQ(game.status(), Minesweeper::Status::Won);
  EXPECT_TRUE(game.isFlagged(24));
  EXPECT_EQ(game.minesLeft(), 0);
}

TEST(MinesweeperTest, RevealingAMineLoses) {
  GameRng rng(1);
  Minesweeper game;
  game.newGame(5, 5, 2, 0);
  const uint16_t mines[] = {0, 24};
  game.placeMinesForTest(mines, 2);

  ASSERT_TRUE(game.reveal(0, rng));
  EXPECT_EQ(game.status(), Minesweeper::Status::Lost);
  EXPECT_TRUE(game.isRevealed(24));  // all mines are shown
  EXPECT_FALSE(game.reveal(12, rng));
}

TEST(MinesweeperTest, FlagsBlockRevealAndCountDown) {
  GameRng rng(1);
  Minesweeper game;
  game.newGame(5, 5, 2, 0);
  const uint16_t mines[] = {0, 24};
  game.placeMinesForTest(mines, 2);

  EXPECT_TRUE(game.toggleFlag(0));
  EXPECT_EQ(game.minesLeft(), 1);
  EXPECT_FALSE(game.reveal(0, rng));
  EXPECT_TRUE(game.toggleFlag(0));
  EXPECT_EQ(game.minesLeft(), 2);
}

TEST(MinesweeperTest, ChordOpensNeighboursOnlyWhenFlagsMatch) {
  GameRng rng(1);
  Minesweeper game;
  game.newGame(5, 5, 2, 0);
  // Mines at (0,0) and (0,2); cell (1,1) touches both.
  const uint16_t mines[] = {0, 2};
  game.placeMinesForTest(mines, 2);
  const int center = 6;
  ASSERT_TRUE(game.reveal(center, rng));
  ASSERT_EQ(game.adjacent(center), 2);
  EXPECT_FALSE(game.isRevealed(1));

  game.toggleFlag(0);
  EXPECT_FALSE(game.reveal(center, rng));  // one flag of two: no chord
  EXPECT_FALSE(game.isRevealed(1));

  game.toggleFlag(2);
  EXPECT_TRUE(game.reveal(center, rng));
  EXPECT_TRUE(game.isRevealed(1));
  EXPECT_NE(game.status(), Minesweeper::Status::Lost);
}

TEST(MinesweeperTest, ValidRejectsCorruptState) {
  GameRng rng(7);
  Minesweeper game;
  game.newGame(9, 12, 15, 1);
  ASSERT_TRUE(game.valid());
  game.reveal(40, rng);
  ASSERT_TRUE(game.valid());

  Minesweeper bad = game;
  bad.raw().cols = 30;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().status = 7;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().cells[200] = 1;  // beyond the 9x12 grid
  EXPECT_FALSE(bad.valid());

  bad = game;
  for (int cell = 0; cell < bad.cellCount(); ++cell) {
    if (!bad.isMine(cell)) {
      bad.raw().cells[cell] |= 0x01;  // an extra mine the counts don't know about
      break;
    }
  }
  EXPECT_FALSE(bad.valid());

  Minesweeper zeroed;
  EXPECT_FALSE(zeroed.valid());
}
