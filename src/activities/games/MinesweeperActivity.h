#pragma once

#if CROSSPOINT_GAMES

#include <Minesweeper.h>

#include "GameActivity.h"

class MinesweeperActivity final : public GameActivity {
 public:
  explicit MinesweeperActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : GameActivity("GameMinesweeper", "minesweeper.sav", renderer, mappedInput) {}

 private:
  const char* title() const override;
  void subtitle(char* out, size_t size) const override;
  void* stateData() override { return &game.raw(); }
  size_t stateSize() const override { return sizeof(games::Minesweeper::State); }
  bool stateValid() const override { return game.valid(); }
  int optionCount() const override { return 3; }
  const char* optionLabel(int option) const override;
  int currentOption() const override { return game.difficulty(); }
  void newGame(int option) override;
  const char* endMessage() const override;

  bool sideColumnInLandscape() const override { return false; }
  void drawGame(const GameLayout& layout) override;
  int actionCount() const override { return 2; }
  const char* actionLabel(int action) const override;
  bool actionSelected(int action) const override { return action == 1 && flagMode; }
  Change onAction(int action) override;
  Change onTap(int x, int y, const GameLayout& layout) override;
  bool wantsLongPress() const override { return true; }
  Change onLongPress(int x, int y, const GameLayout& layout) override;

  // Grid placement for the current board size; -1 when (x, y) is off the grid.
  Rect gridRect(const GameLayout& layout, int& cell) const;
  int cellAt(const GameLayout& layout, int x, int y) const;

  games::Minesweeper game;
  bool flagMode = false;
};

#endif
