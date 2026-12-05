#include <gtest/gtest.h>

#include "Nonogram.h"

using games::GameRng;
using games::Nonogram;

TEST(NonogramTest, LineSolverFindsForcedCells) {
  // A 4-block in a line of 5 must cover the middle three cells.
  const uint8_t clue[] = {4};
  int8_t cells[5] = {-1, -1, -1, -1, -1};
  ASSERT_TRUE(Nonogram::solveLine(clue, 1, cells, 5));
  const int8_t expected[5] = {-1, 1, 1, 1, -1};
  for (int i = 0; i < 5; ++i) EXPECT_EQ(cells[i], expected[i]) << i;

  // Two blocks 2,2 in 5 cells: one arrangement only.
  const uint8_t twoTwo[] = {2, 2};
  int8_t full[5] = {-1, -1, -1, -1, -1};
  ASSERT_TRUE(Nonogram::solveLine(twoTwo, 2, full, 5));
  const int8_t exact[5] = {1, 1, 0, 1, 1};
  for (int i = 0; i < 5; ++i) EXPECT_EQ(full[i], exact[i]) << i;

  // An empty line clears every cell.
  int8_t blank[5] = {-1, -1, -1, -1, -1};
  ASSERT_TRUE(Nonogram::solveLine(nullptr, 0, blank, 5));
  for (const int8_t cell : blank) EXPECT_EQ(cell, 0);
}

TEST(NonogramTest, LineSolverUsesKnownCellsAndSpotsContradictions) {
  const uint8_t clue[] = {1};
  int8_t cells[5] = {-1, -1, 1, -1, -1};
  ASSERT_TRUE(Nonogram::solveLine(clue, 1, cells, 5));
  const int8_t expected[5] = {0, 0, 1, 0, 0};
  for (int i = 0; i < 5; ++i) EXPECT_EQ(cells[i], expected[i]) << i;

  int8_t clash[5] = {1, -1, 1, -1, -1};  // two separate filled cells, one block of 1
  EXPECT_FALSE(Nonogram::solveLine(clue, 1, clash, 5));
}

TEST(NonogramTest, CluesDescribeTheSolution) {
  Nonogram game;
  auto& s = game.raw();
  s.size = 5;
  const uint8_t row0[] = {1, 1, 0, 1, 0};
  for (int i = 0; i < 5; ++i) s.solution[i] = row0[i];
  uint8_t clues[Nonogram::MAX_CLUES];
  ASSERT_EQ(game.rowClues(0, clues), 2);
  EXPECT_EQ(clues[0], 2);
  EXPECT_EQ(clues[1], 1);
  EXPECT_EQ(game.rowClues(1, clues), 0);
  ASSERT_EQ(game.columnClues(0, clues), 1);
  EXPECT_EQ(clues[0], 1);
}

TEST(NonogramTest, GeneratedPuzzlesAreLineSolvableWithFewAttempts) {
  int worst = 0;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    for (const int size : {5, 10}) {
      GameRng rng(seed * 2654435761u);
      Nonogram game;
      const int attempts = game.generate(size, rng);
      ASSERT_TRUE(game.valid());
      ASSERT_LT(attempts, Nonogram::MAX_ATTEMPTS) << "seed " << seed << " size " << size;
      EXPECT_TRUE(Nonogram::solvableByLines(game.raw().solution, size));
      if (attempts > worst) worst = attempts;
    }
  }
  // Far below the cap, so the fallback (keeping an unchecked grid) stays theoretical.
  EXPECT_LT(worst, Nonogram::MAX_ATTEMPTS / 2);
}

TEST(NonogramTest, SolvedWhenFilledMarksMatchTheClues) {
  GameRng rng(17);
  Nonogram game;
  game.generate(5, rng);
  int pictureCells = 0;
  for (int cell = 0; cell < 25; ++cell) pictureCells += game.raw().solution[cell];
  ASSERT_GT(pictureCells, 0);
  EXPECT_FALSE(game.isSolved());

  for (int cell = 0; cell < 25; ++cell) {
    if (game.raw().solution[cell]) game.toggle(cell, true);
  }
  EXPECT_TRUE(game.isSolved());

  // Crosses do not count as filled.
  int filled = 0;
  while (!game.raw().solution[filled]) ++filled;
  game.toggle(filled, false);
  EXPECT_EQ(game.mark(filled), Nonogram::CROSSED);
  EXPECT_FALSE(game.isSolved());
}

TEST(NonogramTest, ToggleCyclesBetweenMarkAndEmpty) {
  GameRng rng(4);
  Nonogram game;
  game.generate(5, rng);
  ASSERT_TRUE(game.toggle(3, true));
  EXPECT_EQ(game.mark(3), Nonogram::FILLED);
  ASSERT_TRUE(game.toggle(3, false));
  EXPECT_EQ(game.mark(3), Nonogram::CROSSED);
  ASSERT_TRUE(game.toggle(3, false));
  EXPECT_EQ(game.mark(3), Nonogram::EMPTY);
  EXPECT_FALSE(game.toggle(25, true));  // outside the 5x5 board
}

TEST(NonogramTest, ValidRejectsCorruptState) {
  GameRng rng(6);
  Nonogram game;
  game.generate(10, rng);
  ASSERT_TRUE(game.valid());

  Nonogram bad = game;
  bad.raw().size = 12;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().marks[4] = 3;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().solution[7] = 2;
  EXPECT_FALSE(bad.valid());

  Nonogram small;
  small.generate(5, rng);
  small.raw().marks[60] = 1;  // outside the 5x5 board
  EXPECT_FALSE(small.valid());
}
