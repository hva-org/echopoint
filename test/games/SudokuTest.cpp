#include <gtest/gtest.h>

#include <cstring>

#include "Sudoku.h"

using games::GameRng;
using games::Sudoku;

namespace {

void puzzleGrid(const Sudoku& sudoku, uint8_t* grid) {
  for (int cell = 0; cell < Sudoku::CELLS; ++cell) grid[cell] = sudoku.isGiven(cell) ? sudoku.value(cell) : 0;
}

}  // namespace

TEST(SudokuTest, GeneratedPuzzlesHaveOneSolutionMatchingTheGivens) {
  constexpr int TARGET[] = {40, 32, 26};
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    for (int level = 0; level < 3; ++level) {
      GameRng rng(seed * 7919u);
      Sudoku sudoku;
      sudoku.generate(static_cast<Sudoku::Difficulty>(level), rng);
      ASSERT_TRUE(sudoku.valid());

      uint8_t grid[Sudoku::CELLS];
      puzzleGrid(sudoku, grid);
      EXPECT_EQ(Sudoku::countSolutions(grid, 2), 1) << "seed " << seed << " level " << level;
      for (int cell = 0; cell < Sudoku::CELLS; ++cell) {
        if (sudoku.isGiven(cell)) {
          EXPECT_EQ(sudoku.value(cell), sudoku.raw().solution[cell]);
        }
      }
      if (level < 2) {
        EXPECT_EQ(sudoku.clueCount(), TARGET[level]);
      } else {
        EXPECT_GE(sudoku.clueCount(), TARGET[level]);
        EXPECT_LT(sudoku.clueCount(), TARGET[1]);
      }
    }
  }
}

TEST(SudokuTest, CountSolutionsStopsAtTheLimit) {
  uint8_t empty[Sudoku::CELLS] = {};
  EXPECT_EQ(Sudoku::countSolutions(empty, 2), 2);
  for (const uint8_t value : empty) EXPECT_EQ(value, 0);  // grid restored

  uint8_t clash[Sudoku::CELLS] = {};
  clash[0] = 5;
  clash[1] = 5;
  EXPECT_EQ(Sudoku::countSolutions(clash, 2), 0);
}

TEST(SudokuTest, GivensCannotChangeAndEntriesDetectConflicts) {
  GameRng rng(42);
  Sudoku sudoku;
  sudoku.generate(Sudoku::Difficulty::Medium, rng);

  int given = -1;
  int open = -1;
  for (int cell = 0; cell < Sudoku::CELLS; ++cell) {
    if (sudoku.isGiven(cell) && given < 0) given = cell;
    if (!sudoku.isGiven(cell) && open < 0) open = cell;
  }
  ASSERT_GE(given, 0);
  ASSERT_GE(open, 0);
  EXPECT_FALSE(sudoku.setValue(given, 1));
  EXPECT_FALSE(sudoku.erase(given));

  // A digit already given in the open cell's row is a conflict for both cells.
  const int row = open / 9;
  int rowGiven = -1;
  for (int c = 0; c < 9; ++c) {
    if (sudoku.isGiven(row * 9 + c)) rowGiven = row * 9 + c;
  }
  ASSERT_GE(rowGiven, 0);
  ASSERT_TRUE(sudoku.setValue(open, sudoku.value(rowGiven)));
  EXPECT_TRUE(sudoku.hasConflict(open));
  EXPECT_TRUE(sudoku.hasConflict(rowGiven));
  ASSERT_TRUE(sudoku.erase(open));
  EXPECT_FALSE(sudoku.hasConflict(rowGiven));
}

TEST(SudokuTest, NotesOnlyOnEmptyCellsAndClearedByAValue) {
  GameRng rng(3);
  Sudoku sudoku;
  sudoku.generate(Sudoku::Difficulty::Easy, rng);
  int open = 0;
  while (sudoku.isGiven(open)) ++open;

  EXPECT_TRUE(sudoku.toggleNote(open, 4));
  EXPECT_TRUE(sudoku.toggleNote(open, 7));
  EXPECT_EQ(sudoku.notes(open), (1u << 4) | (1u << 7));
  EXPECT_TRUE(sudoku.toggleNote(open, 4));
  EXPECT_EQ(sudoku.notes(open), 1u << 7);

  ASSERT_TRUE(sudoku.setValue(open, 2));
  EXPECT_EQ(sudoku.notes(open), 0);
  EXPECT_FALSE(sudoku.toggleNote(open, 3));
}

TEST(SudokuTest, SolvedOnlyWhenFullAndConsistent) {
  GameRng rng(9);
  Sudoku sudoku;
  sudoku.generate(Sudoku::Difficulty::Easy, rng);
  EXPECT_FALSE(sudoku.isSolved());

  int last = -1;
  for (int cell = 0; cell < Sudoku::CELLS; ++cell) {
    if (sudoku.isGiven(cell)) continue;
    sudoku.setValue(cell, sudoku.raw().solution[cell]);
    last = cell;
  }
  EXPECT_TRUE(sudoku.isSolved());

  const uint8_t right = sudoku.value(last);
  sudoku.setValue(last, right == 9 ? 1 : right + 1);
  EXPECT_FALSE(sudoku.isSolved());
}

TEST(SudokuTest, ValidRejectsCorruptState) {
  GameRng rng(5);
  Sudoku sudoku;
  sudoku.generate(Sudoku::Difficulty::Hard, rng);
  ASSERT_TRUE(sudoku.valid());

  Sudoku bad = sudoku;
  bad.raw().value[10] = 10;
  EXPECT_FALSE(bad.valid());

  bad = sudoku;
  bad.raw().difficulty = 3;
  EXPECT_FALSE(bad.valid());

  bad = sudoku;
  bad.raw().notes[0] = 1;  // bit 0 is not a digit
  EXPECT_FALSE(bad.valid());

  bad = sudoku;
  bad.raw().solution[0] = bad.raw().solution[1];  // repeated digit in a row
  EXPECT_FALSE(bad.valid());

  Sudoku zeroed;
  EXPECT_FALSE(zeroed.valid());
}
