#pragma once

#if CROSSPOINT_GAMES

#include <Sudoku.h>

#include "GameActivity.h"

class SudokuActivity final : public GameActivity {
 public:
  explicit SudokuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : GameActivity("GameSudoku", "sudoku.sav", renderer, mappedInput) {}

 private:
  static constexpr int KEY_COUNT = 10;  // digits 1-9, then Erase

  const char* title() const override;
  void subtitle(char* out, size_t size) const override;
  void* stateData() override { return &game.raw(); }
  size_t stateSize() const override { return sizeof(games::Sudoku::State); }
  bool stateValid() const override { return game.valid(); }
  int optionCount() const override { return static_cast<int>(games::Sudoku::Difficulty::Count); }
  const char* optionLabel(int option) const override;
  int currentOption() const override { return static_cast<int>(game.difficulty()); }
  void newGame(int option) override;
  const char* endMessage() const override;

  int controlsExtent(bool landscape, const Rect& area) const override;
  void drawGame(const GameLayout& layout) override;
  int actionCount() const override { return 2; }
  const char* actionLabel(int action) const override;
  bool actionSelected(int action) const override { return action == 1 && notesMode; }
  Change onAction(int action) override;
  Change onTap(int x, int y, const GameLayout& layout) override;

  Rect boardRect(const GameLayout& layout) const;
  Rect keyRect(const GameLayout& layout, int key) const;
  void drawCell(const Rect& cell, int index) const;

  games::Sudoku game;
  int selected = -1;
  bool notesMode = false;
};

#endif
