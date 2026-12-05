#include "Klondike.h"

namespace games {

void Klondike::deal(GameRng& rng, const bool drawThreeCards) {
  state = State{};
  state.drawThree = drawThreeCards ? 1 : 0;
  uint8_t deck[DECK];
  for (int i = 0; i < DECK; ++i) deck[i] = static_cast<uint8_t>(i);
  rng.shuffle(deck, DECK);

  int next = 0;
  for (int column = 0; column < COLUMNS; ++column) {
    for (int i = 0; i <= column; ++i) {
      const uint8_t card = deck[next++];
      state.tableau[column][i] = i == column ? card : static_cast<uint8_t>(card | FACE_DOWN);
    }
    state.columnCount[column] = static_cast<uint8_t>(column + 1);
  }
  while (next < DECK) state.stock[state.stockCount++] = deck[next++];
}

bool Klondike::drawFromStock() {
  if (state.stockCount == 0) {
    if (state.wasteCount == 0) return false;
    for (int i = 0; i < state.wasteCount; ++i) state.stock[i] = state.waste[state.wasteCount - 1 - i];
    state.stockCount = state.wasteCount;
    state.wasteCount = 0;
    return true;
  }
  const int draw = state.drawThree ? 3 : 1;
  for (int i = 0; i < draw && state.stockCount > 0; ++i) {
    state.waste[state.wasteCount++] = state.stock[--state.stockCount];
  }
  return true;
}

bool Klondike::canStackOnColumn(const uint8_t card, const int column) const {
  const int count = state.columnCount[column];
  if (count == 0) return rank(card) == 13;
  const uint8_t top = state.tableau[column][count - 1];
  if (top & FACE_DOWN) return false;
  return isRed(top) != isRed(card) && rank(top) == rank(card) + 1;
}

void Klondike::revealTop(const int column) {
  const int count = state.columnCount[column];
  if (count > 0) state.tableau[column][count - 1] &= static_cast<uint8_t>(~FACE_DOWN);
}

bool Klondike::moveToFoundation(const PileKind from, const int column) {
  uint8_t card = 0;
  if (from == PileKind::Waste) {
    if (state.wasteCount == 0) return false;
    card = state.waste[state.wasteCount - 1];
  } else if (from == PileKind::Tableau) {
    if (column < 0 || column >= COLUMNS || state.columnCount[column] == 0) return false;
    card = state.tableau[column][state.columnCount[column] - 1];
    if (card & FACE_DOWN) return false;
  } else {
    return false;
  }
  if (state.foundation[suit(card)] != rank(card) - 1) return false;
  state.foundation[suit(card)] = static_cast<uint8_t>(rank(card));
  if (from == PileKind::Waste) {
    --state.wasteCount;
  } else {
    --state.columnCount[column];
    revealTop(column);
  }
  return true;
}

bool Klondike::moveToColumn(const PileKind from, const int fromPile, const int fromIndex, const int toColumn) {
  if (toColumn < 0 || toColumn >= COLUMNS) return false;
  uint8_t* target = state.tableau[toColumn];
  uint8_t& targetCount = state.columnCount[toColumn];

  if (from == PileKind::Waste) {
    if (state.wasteCount == 0) return false;
    const uint8_t card = state.waste[state.wasteCount - 1];
    if (targetCount >= MAX_COLUMN || !canStackOnColumn(card, toColumn)) return false;
    target[targetCount++] = card;
    --state.wasteCount;
    return true;
  }

  if (from == PileKind::Foundation) {
    if (fromPile < 0 || fromPile >= SUITS || state.foundation[fromPile] == 0) return false;
    const auto card = static_cast<uint8_t>(fromPile * 13 + state.foundation[fromPile] - 1);
    if (targetCount >= MAX_COLUMN || !canStackOnColumn(card, toColumn)) return false;
    target[targetCount++] = card;
    --state.foundation[fromPile];
    return true;
  }

  if (from != PileKind::Tableau || fromPile < 0 || fromPile >= COLUMNS || fromPile == toColumn) return false;
  const int sourceCount = state.columnCount[fromPile];
  if (fromIndex < 0 || fromIndex >= sourceCount) return false;
  const uint8_t card = state.tableau[fromPile][fromIndex];
  const int run = sourceCount - fromIndex;
  if ((card & FACE_DOWN) || targetCount + run > MAX_COLUMN || !canStackOnColumn(card, toColumn)) return false;
  for (int i = 0; i < run; ++i) target[targetCount++] = state.tableau[fromPile][fromIndex + i];
  state.columnCount[fromPile] = static_cast<uint8_t>(fromIndex);
  revealTop(fromPile);
  return true;
}

bool Klondike::isWon() const {
  for (int s = 0; s < SUITS; ++s) {
    if (state.foundation[s] != 13) return false;
  }
  return true;
}

bool Klondike::valid() const {
  // Stock and waste share 24 cards: drawFromStock moves stock cards into waste[].
  if (state.stockCount + state.wasteCount > MAX_STOCK || state.drawThree > 1) return false;
  uint8_t seen[DECK] = {};
  int total = 0;
  const auto see = [&](const uint8_t card) {
    const int index = card & ~FACE_DOWN;
    if (index >= DECK || seen[index]) return false;
    seen[index] = 1;
    ++total;
    return true;
  };
  for (int i = 0; i < state.stockCount; ++i) {
    if ((state.stock[i] & FACE_DOWN) || !see(state.stock[i])) return false;
  }
  for (int i = 0; i < state.wasteCount; ++i) {
    if ((state.waste[i] & FACE_DOWN) || !see(state.waste[i])) return false;
  }
  for (int column = 0; column < COLUMNS; ++column) {
    const int count = state.columnCount[column];
    if (count > MAX_COLUMN) return false;
    bool faceUpSeen = false;
    for (int i = 0; i < count; ++i) {
      const uint8_t card = state.tableau[column][i];
      // Hidden cards only sit under the face-up run, and the top card is always shown.
      if (card & FACE_DOWN) {
        if (faceUpSeen || i == count - 1) return false;
      } else {
        faceUpSeen = true;
      }
      if (!see(card)) return false;
    }
  }
  for (int s = 0; s < SUITS; ++s) {
    if (state.foundation[s] > 13) return false;
    for (int r = 1; r <= state.foundation[s]; ++r) {
      if (!see(static_cast<uint8_t>(s * 13 + r - 1))) return false;
    }
  }
  return total == DECK;
}

}  // namespace games
