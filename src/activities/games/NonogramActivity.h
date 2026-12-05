#pragma once

#if CROSSPOINT_GAMES

#include <Nonogram.h>

#include "GameActivity.h"

class NonogramActivity final : public GameActivity {
 public:
  explicit NonogramActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : GameActivity("GameNonogram", "nonogram.sav", renderer, mappedInput) {}

 private:
  // Clue margins and grid placement for the current board rect.
  struct Geometry {
    int cell = 0;
    int gridX = 0;
    int gridY = 0;
    int clueWidth = 0;   // one row-clue number
    int clueHeight = 0;  // one column-clue number
  };

  const char* title() const override;
  void subtitle(char* out, size_t size) const override;
  void* stateData() override { return &game.raw(); }
  size_t stateSize() const override { return sizeof(games::Nonogram::State); }
  bool stateValid() const override { return game.valid(); }
  int optionCount() const override { return 2; }
  const char* optionLabel(int option) const override;
  int currentOption() const override { return game.size() == games::Nonogram::MAX_SIZE ? 1 : 0; }
  void newGame(int option) override;
  const char* endMessage() const override;

  void drawGame(const GameLayout& layout) override;
  int actionCount() const override { return 3; }
  const char* actionLabel(int action) const override;
  bool actionSelected(int action) const override { return action == (fillMode ? 1 : 2); }
  Change onAction(int action) override;
  Change onTap(int x, int y, const GameLayout& layout) override;

  Geometry geometry(const GameLayout& layout) const;

  games::Nonogram game;
  bool fillMode = true;
};

#endif
