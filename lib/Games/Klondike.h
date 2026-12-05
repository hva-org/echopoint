#pragma once

#include <cstdint>
#include <type_traits>

#include "GameRng.h"

namespace games {

// Cards are 0..51: suit = card / 13 (spades, hearts, diamonds, clubs), rank = card % 13 + 1.
class Klondike {
 public:
  static constexpr int DECK = 52;
  static constexpr int COLUMNS = 7;
  static constexpr int SUITS = 4;
  static constexpr int MAX_COLUMN = 19;  // 6 face-down cards under a full King-to-Ace run
  static constexpr int MAX_STOCK = 24;
  static constexpr uint8_t FACE_DOWN = 0x80;
  enum class PileKind : uint8_t { Stock, Waste, Foundation, Tableau };

  // Saved to the SD card as raw bytes; valid() guards every field on load.
  struct State {
    uint8_t stock[MAX_STOCK];  // last entry is the top
    uint8_t waste[MAX_STOCK];
    uint8_t tableau[COLUMNS][MAX_COLUMN];  // FACE_DOWN marks hidden cards
    uint8_t columnCount[COLUMNS];
    uint8_t foundation[SUITS];  // highest rank placed per suit, 0 = empty
    uint8_t stockCount;
    uint8_t wasteCount;
    uint8_t drawThree;
    uint8_t reserved;
  };
  static_assert(std::is_trivially_copyable_v<State>);

  static int suit(uint8_t card) { return (card & ~FACE_DOWN) / 13; }
  static int rank(uint8_t card) { return (card & ~FACE_DOWN) % 13 + 1; }
  static bool isRed(uint8_t card) { return suit(card) == 1 || suit(card) == 2; }

  void deal(GameRng& rng, bool drawThree);

  // Draws one or three cards, or turns the waste back over when the stock is empty.
  bool drawFromStock();
  // Moves the top card of the waste or of a column to its suit's foundation.
  bool moveToFoundation(PileKind from, int column);
  // Moves the top waste card, the top card of a foundation (index = suit), or the
  // column run starting at fromIndex onto column toColumn.
  bool moveToColumn(PileKind from, int fromPile, int fromIndex, int toColumn);

  bool isWon() const;
  bool drawThree() const { return state.drawThree != 0; }
  int columnCount(int column) const { return state.columnCount[column]; }
  uint8_t columnCard(int column, int index) const { return state.tableau[column][index]; }
  int stockCount() const { return state.stockCount; }
  int wasteCount() const { return state.wasteCount; }
  uint8_t wasteCard(int index) const { return state.waste[index]; }
  int foundationRank(int suit) const { return state.foundation[suit]; }

  bool valid() const;
  State& raw() { return state; }
  const State& raw() const { return state; }

 private:
  bool canStackOnColumn(uint8_t card, int column) const;
  void revealTop(int column);

  State state{};
};

}  // namespace games
