#pragma once

#if CROSSPOINT_GAMES

#include <Klondike.h>

#include "GameActivity.h"

// Klondike: tap a card or run to pick it up, then tap where it goes. Tapping
// the picked card again sends it to its foundation.
class SolitaireActivity final : public GameActivity {
 public:
  explicit SolitaireActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : GameActivity("GameSolitaire", "solitaire.sav", renderer, mappedInput) {}

 private:
  using PileKind = games::Klondike::PileKind;

  struct Pick {
    PileKind kind = PileKind::Stock;  // Stock means nothing picked
    int pile = 0;
    int index = -1;  // tableau card index; -1 = the column itself (empty space)
  };

  // Card sizes and positions for the current board rect.
  struct Geometry {
    int cardWidth = 0;
    int cardHeight = 0;
    int gap = 0;
    int originX = 0;
    int topY = 0;
    int tableauY = 0;
    int bottom = 0;
    int columnX(int column) const { return originX + column * (cardWidth + gap); }
  };

  const char* title() const override;
  void subtitle(char* out, size_t size) const override;
  void* stateData() override { return &game.raw(); }
  size_t stateSize() const override { return sizeof(games::Klondike::State); }
  bool stateValid() const override { return game.valid(); }
  int optionCount() const override { return 2; }
  const char* optionLabel(int option) const override;
  int currentOption() const override { return game.drawThree() ? 1 : 0; }
  void newGame(int option) override;
  const char* endMessage() const override;

  bool sideColumnInLandscape() const override { return false; }
  void drawGame(const GameLayout& layout) override;
  int actionCount() const override { return 1; }
  const char* actionLabel(int action) const override;
  Change onAction(int action) override;
  Change onTap(int x, int y, const GameLayout& layout) override;

  Geometry geometry(const GameLayout& layout) const;
  void columnSteps(const Geometry& g, int column, int& downStep, int& upStep) const;
  int cardY(const Geometry& g, int column, int index) const;
  Rect wasteTopRect(const Geometry& g) const;
  bool hitTest(const GameLayout& layout, int x, int y, Pick& hit) const;
  Change moveSelection(const Pick& target);
  bool isPicked(PileKind kind, int pile, int index) const;

  void drawCard(const Geometry& g, int x, int y, uint8_t card, bool fullFace, bool picked) const;
  void drawCardBack(const Geometry& g, int x, int y) const;
  void drawSlot(const Geometry& g, int x, int y) const;

  games::Klondike game;
  Pick picked;
};

#endif
