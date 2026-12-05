#include <gtest/gtest.h>

#include "Klondike.h"

using games::GameRng;
using games::Klondike;
using Pile = Klondike::PileKind;

namespace {

constexpr uint8_t card(const int suit, const int rank) { return static_cast<uint8_t>(suit * 13 + rank - 1); }
constexpr int SPADES = 0, HEARTS = 1, CLUBS = 3;

void setColumn(Klondike& game, const int column, std::initializer_list<uint8_t> cards) {
  auto& s = game.raw();
  s.columnCount[column] = 0;
  for (const uint8_t c : cards) s.tableau[column][s.columnCount[column]++] = c;
}

void setWaste(Klondike& game, std::initializer_list<uint8_t> cards) {
  auto& s = game.raw();
  s.wasteCount = 0;
  for (const uint8_t c : cards) s.waste[s.wasteCount++] = c;
}

}  // namespace

TEST(KlondikeTest, DealLaysOutTheStandardTableau) {
  GameRng rng(11);
  Klondike game;
  game.deal(rng, false);
  ASSERT_TRUE(game.valid());
  for (int column = 0; column < Klondike::COLUMNS; ++column) {
    ASSERT_EQ(game.columnCount(column), column + 1);
    for (int i = 0; i < column; ++i) EXPECT_TRUE(game.columnCard(column, i) & Klondike::FACE_DOWN);
    EXPECT_FALSE(game.columnCard(column, column) & Klondike::FACE_DOWN);
  }
  EXPECT_EQ(game.stockCount(), 24);
  EXPECT_EQ(game.wasteCount(), 0);
}

TEST(KlondikeTest, DrawOneCyclesTheStockInOrder) {
  GameRng rng(2);
  Klondike game;
  game.deal(rng, false);
  const uint8_t firstDrawn = game.raw().stock[23];
  for (int i = 0; i < 24; ++i) ASSERT_TRUE(game.drawFromStock());
  EXPECT_EQ(game.stockCount(), 0);
  EXPECT_EQ(game.wasteCount(), 24);
  EXPECT_EQ(game.wasteCard(0), firstDrawn);

  ASSERT_TRUE(game.drawFromStock());  // turns the waste over
  EXPECT_EQ(game.stockCount(), 24);
  EXPECT_EQ(game.wasteCount(), 0);
  EXPECT_EQ(game.raw().stock[23], firstDrawn);
  EXPECT_TRUE(game.valid());
}

TEST(KlondikeTest, DrawThreeTakesThreeAtATime) {
  GameRng rng(2);
  Klondike game;
  game.deal(rng, true);
  ASSERT_TRUE(game.drawFromStock());
  EXPECT_EQ(game.wasteCount(), 3);
  for (int i = 0; i < 7; ++i) game.drawFromStock();
  EXPECT_EQ(game.stockCount(), 0);
  EXPECT_EQ(game.wasteCount(), 24);

  // Nothing left anywhere: no stock, no waste.
  game.raw().wasteCount = 0;
  EXPECT_FALSE(game.drawFromStock());
}

TEST(KlondikeTest, ColumnsTakeAlternatingColoursDescending) {
  Klondike game;
  setColumn(game, 0, {card(SPADES, 13)});
  setWaste(game, {card(SPADES, 12)});
  EXPECT_FALSE(game.moveToColumn(Pile::Waste, 0, 0, 0));  // same colour

  setWaste(game, {card(HEARTS, 11)});
  EXPECT_FALSE(game.moveToColumn(Pile::Waste, 0, 0, 0));  // wrong rank

  setWaste(game, {card(HEARTS, 12)});
  EXPECT_TRUE(game.moveToColumn(Pile::Waste, 0, 0, 0));
  EXPECT_EQ(game.columnCount(0), 2);
  EXPECT_EQ(game.wasteCount(), 0);
}

TEST(KlondikeTest, OnlyAKingGoesToAnEmptyColumn) {
  Klondike game;
  setWaste(game, {card(HEARTS, 12)});
  EXPECT_FALSE(game.moveToColumn(Pile::Waste, 0, 0, 3));
  setWaste(game, {card(HEARTS, 13)});
  EXPECT_TRUE(game.moveToColumn(Pile::Waste, 0, 0, 3));
}

TEST(KlondikeTest, RunsMoveTogetherAndRevealTheCardBelow) {
  Klondike game;
  const uint8_t hidden = static_cast<uint8_t>(card(HEARTS, 5) | Klondike::FACE_DOWN);
  setColumn(game, 0, {hidden, card(SPADES, 13), card(HEARTS, 12), card(CLUBS, 11)});
  setColumn(game, 1, {});

  EXPECT_FALSE(game.moveToColumn(Pile::Tableau, 0, 0, 1));  // face-down card
  ASSERT_TRUE(game.moveToColumn(Pile::Tableau, 0, 1, 1));
  EXPECT_EQ(game.columnCount(1), 3);
  EXPECT_EQ(game.columnCard(1, 2), card(CLUBS, 11));
  ASSERT_EQ(game.columnCount(0), 1);
  EXPECT_EQ(game.columnCard(0, 0), card(HEARTS, 5));  // now face up
}

TEST(KlondikeTest, FoundationsBuildBySuitFromTheAce) {
  Klondike game;
  setWaste(game, {card(SPADES, 2), card(SPADES, 1)});
  EXPECT_TRUE(game.moveToFoundation(Pile::Waste, 0));
  EXPECT_EQ(game.foundationRank(SPADES), 1);
  EXPECT_TRUE(game.moveToFoundation(Pile::Waste, 0));
  EXPECT_EQ(game.foundationRank(SPADES), 2);

  setColumn(game, 2, {card(HEARTS, 3)});
  EXPECT_FALSE(game.moveToFoundation(Pile::Tableau, 2));

  // A foundation card may come back down onto a column.
  EXPECT_TRUE(game.moveToColumn(Pile::Foundation, SPADES, 0, 2));
  EXPECT_EQ(game.foundationRank(SPADES), 1);
  EXPECT_EQ(game.columnCard(2, 1), card(SPADES, 2));
}

TEST(KlondikeTest, WonWhenEveryFoundationHasItsKing) {
  Klondike game;
  for (int s = 0; s < Klondike::SUITS; ++s) game.raw().foundation[s] = 13;
  EXPECT_TRUE(game.isWon());
  EXPECT_TRUE(game.valid());
  game.raw().foundation[2] = 12;
  EXPECT_FALSE(game.isWon());
}

TEST(KlondikeTest, ValidRejectsStockAndWasteOverflow) {
  // Every card once and a face-up top on each used column, but 48 cards in
  // stock and waste: a draw would write past waste[] into the tableau.
  Klondike game;
  auto& s = game.raw();
  s = Klondike::State{};
  for (int i = 0; i < Klondike::MAX_STOCK; ++i) {
    s.stock[i] = static_cast<uint8_t>(i);
    s.waste[i] = static_cast<uint8_t>(Klondike::MAX_STOCK + i);
  }
  s.stockCount = Klondike::MAX_STOCK;
  s.wasteCount = Klondike::MAX_STOCK;
  for (int column = 0; column < 4; ++column) {
    s.tableau[column][0] = static_cast<uint8_t>(2 * Klondike::MAX_STOCK + column);
    s.columnCount[column] = 1;
  }
  EXPECT_FALSE(game.valid());
}

TEST(KlondikeTest, ValidRejectsCorruptState) {
  GameRng rng(8);
  Klondike game;
  game.deal(rng, false);
  ASSERT_TRUE(game.valid());

  Klondike bad = game;
  bad.raw().stock[0] = bad.raw().stock[1];  // duplicate card
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().tableau[3][3] |= Klondike::FACE_DOWN;  // hidden top card
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().stock[5] = 60;
  EXPECT_FALSE(bad.valid());

  bad = game;
  bad.raw().columnCount[6] = 30;
  EXPECT_FALSE(bad.valid());

  bad = game;
  --bad.raw().stockCount;  // a card went missing
  EXPECT_FALSE(bad.valid());
}
