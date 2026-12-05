#pragma once

#if CROSSPOINT_GAMES

#include <Game2048.h>

#include "GameActivity.h"

class Game2048Activity final : public GameActivity {
 public:
  explicit Game2048Activity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : GameActivity("Game2048", "2048.sav", renderer, mappedInput) {}

 private:
  const char* title() const override;
  void* stateData() override { return &game.raw(); }
  size_t stateSize() const override { return sizeof(games::Game2048::State); }
  bool stateValid() const override { return game.valid(); }
  void newGame(int) override { game.newGame(rng); }
  const char* endMessage() const override;

  // The score band also keeps the board clear of the top-edge control-centre swipe.
  int bandHeight() const override;
  void drawGame(const GameLayout& layout) override;
  int actionCount() const override { return 1; }
  const char* actionLabel(int action) const override;
  Change onAction(int action) override;
  Change onTap(int, int, const GameLayout&) override { return Change::None; }
  bool wantsSwipes() const override { return true; }
  Change onSwipe(MappedInputManager::SwipeDir direction) override;

  games::Game2048 game;
};

#endif
