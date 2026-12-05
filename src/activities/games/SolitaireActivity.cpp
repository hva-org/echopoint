#include "SolitaireActivity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

using games::Klondike;

namespace {

constexpr int CARD_RADIUS = 5;
constexpr int CARD_GAP = 4;
constexpr const char* RANKS[] = {"", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
constexpr StrId DRAW_OPTIONS[] = {StrId::STR_GAMES_DRAW_ONE, StrId::STR_GAMES_DRAW_THREE};

void fillDisc(const GfxRenderer& renderer, const int cx, const int cy, const int radius, const bool state) {
  for (int dy = -radius; dy <= radius; ++dy) {
    int half = 0;
    while ((half + 1) * (half + 1) + dy * dy <= radius * radius) ++half;
    renderer.fillRect(cx - half, cy + dy, 2 * half + 1, 1, state);
  }
}

// Suit shapes laid out in a 100-unit box centred on (cx, cy), scaled to size px.
// The UI fonts have no suit glyphs, and shapes stay crisp at any card size.
void fillSuit(const GfxRenderer& renderer, const int suit, const int cx, const int cy, const int size,
              const bool state) {
  const auto px = [&](const int v) { return cx + v * size / 100; };
  const auto py = [&](const int v) { return cy + v * size / 100; };
  const auto radius = [&](const int v) { return std::max(1, v * size / 100); };
  const int stemX[] = {px(0), px(-16), px(16)};
  const int stemY[] = {py(12), py(48), py(48)};
  switch (suit) {
    case 0: {  // spade: an upside-down heart on a stem
      const int xs[] = {px(-47), px(47), px(0)};
      const int ys[] = {py(4), py(4), py(-48)};
      renderer.fillPolygon(xs, ys, 3, state);
      fillDisc(renderer, px(-24), py(12), radius(24), state);
      fillDisc(renderer, px(24), py(12), radius(24), state);
      renderer.fillPolygon(stemX, stemY, 3, state);
      break;
    }
    case 1: {  // heart
      fillDisc(renderer, px(-24), py(-18), radius(26), state);
      fillDisc(renderer, px(24), py(-18), radius(26), state);
      const int xs[] = {px(-49), px(49), px(0)};
      const int ys[] = {py(-8), py(-8), py(46)};
      renderer.fillPolygon(xs, ys, 3, state);
      break;
    }
    case 2: {  // diamond
      const int xs[] = {px(0), px(38), px(0), px(-38)};
      const int ys[] = {py(-50), py(0), py(50), py(0)};
      renderer.fillPolygon(xs, ys, 4, state);
      break;
    }
    default: {  // club: three leaves on a stem
      fillDisc(renderer, px(0), py(-24), radius(22), state);
      fillDisc(renderer, px(-25), py(10), radius(22), state);
      fillDisc(renderer, px(25), py(10), radius(22), state);
      fillDisc(renderer, px(0), py(4), radius(14), state);
      renderer.fillPolygon(stemX, stemY, 3, state);
      break;
    }
  }
}

// Black suits are solid and red suits outlined: e-ink's stand-in for colour.
void drawSuit(const GfxRenderer& renderer, const int suit, const int cx, const int cy, const int size,
              const bool outline) {
  fillSuit(renderer, suit, cx, cy, size, true);
  if (outline) fillSuit(renderer, suit, cx, cy, size - std::max(4, size / 4), false);
}

}  // namespace

const char* SolitaireActivity::title() const { return tr(STR_GAMES_SOLITAIRE); }

void SolitaireActivity::subtitle(char* out, const size_t size) const {
  snprintf(out, size, "%s", optionLabel(currentOption()));
}

const char* SolitaireActivity::optionLabel(const int option) const {
  return I18N.get(DRAW_OPTIONS[std::clamp(option, 0, 1)]);
}

void SolitaireActivity::newGame(const int option) {
  game.deal(rng, option == 1);
  picked = Pick{};
}

const char* SolitaireActivity::endMessage() const { return game.isWon() ? tr(STR_GAMES_WON) : nullptr; }

const char* SolitaireActivity::actionLabel(int) const { return tr(STR_GAMES_NEW); }

GameActivity::Change SolitaireActivity::onAction(int) {
  picked = Pick{};
  promptNewGame();
  return Change::Redraw;
}

SolitaireActivity::Geometry SolitaireActivity::geometry(const GameLayout& layout) const {
  Geometry g;
  const Rect& board = layout.board;
  g.gap = CARD_GAP;
  g.cardWidth = (board.width - (Klondike::COLUMNS - 1) * g.gap) / Klondike::COLUMNS;
  g.cardHeight = std::min(g.cardWidth * 7 / 5, board.height / 4);
  g.cardWidth = std::min(g.cardWidth, g.cardHeight * 5 / 7);
  const int total = Klondike::COLUMNS * g.cardWidth + (Klondike::COLUMNS - 1) * g.gap;
  g.originX = board.x + (board.width - total) / 2;
  g.topY = board.y;
  g.tableauY = board.y + g.cardHeight + 3 * g.gap;
  g.bottom = board.y + board.height;
  return g;
}

// Overlap steps for one column, squeezed so its last card stays on screen.
void SolitaireActivity::columnSteps(const Geometry& g, const int column, int& downStep, int& upStep) const {
  const int count = game.columnCount(column);
  int down = 0;
  while (down < count && (game.columnCard(column, down) & Klondike::FACE_DOWN)) ++down;
  const int up = std::max(0, count - down - 1);
  downStep = std::max(6, g.cardHeight / 8);
  upStep = renderer.getLineHeight(UI_12_FONT_ID) + 8;
  const int space = g.bottom - g.tableauY - g.cardHeight;
  if (down * downStep + up * upStep <= space) return;
  if (up > 0) upStep = std::max(12, (space - down * downStep) / up);
  if (down > 0 && down * downStep + up * upStep > space) downStep = std::max(2, (space - up * upStep) / down);
}

int SolitaireActivity::cardY(const Geometry& g, const int column, const int index) const {
  int downStep = 0;
  int upStep = 0;
  columnSteps(g, column, downStep, upStep);
  int y = g.tableauY;
  for (int i = 0; i < index; ++i) y += (game.columnCard(column, i) & Klondike::FACE_DOWN) ? downStep : upStep;
  return y;
}

Rect SolitaireActivity::wasteTopRect(const Geometry& g) const {
  const int shown = std::min(game.wasteCount(), game.drawThree() ? 3 : 1);
  const int x = g.columnX(1) + std::max(0, shown - 1) * (g.cardWidth / 3);
  return Rect(x, g.topY, g.cardWidth, g.cardHeight);
}

bool SolitaireActivity::hitTest(const GameLayout& layout, const int x, const int y, Pick& hit) const {
  const Geometry g = geometry(layout);
  int column = -1;
  for (int c = 0; c < Klondike::COLUMNS; ++c) {
    if (x >= g.columnX(c) && x < g.columnX(c) + g.cardWidth) column = c;
  }

  if (y >= g.topY && y < g.topY + g.cardHeight) {
    if (game.wasteCount() > 0 && contains(wasteTopRect(g), x, y)) {
      hit = Pick{PileKind::Waste, 0, -1};
      return true;
    }
    if (column == 0) {
      hit = Pick{PileKind::Stock, 0, -1};
      return true;
    }
    if (column >= 3) {
      hit = Pick{PileKind::Foundation, column - 3, -1};
      return true;
    }
    return false;
  }

  if (column < 0 || y < g.tableauY || y >= g.bottom) return false;
  hit = Pick{PileKind::Tableau, column, -1};
  const int count = game.columnCount(column);
  for (int i = count - 1; i >= 0; --i) {
    const int top = cardY(g, column, i);
    const int bottom = i == count - 1 ? top + g.cardHeight : cardY(g, column, i + 1);
    if (y >= top && y < bottom) {
      // Hidden cards can't be picked; a tap there targets the column.
      if (!(game.columnCard(column, i) & Klondike::FACE_DOWN)) hit.index = i;
      break;
    }
  }
  return true;
}

bool SolitaireActivity::isPicked(const PileKind kind, const int pile, const int index) const {
  if (picked.kind != kind || picked.kind == PileKind::Stock) return false;
  if (kind == PileKind::Tableau) return pile == picked.pile && index >= picked.index;
  return kind == PileKind::Waste || pile == picked.pile;
}

GameActivity::Change SolitaireActivity::moveSelection(const Pick& target) {
  const bool topCard = picked.kind == PileKind::Waste ||
                       (picked.kind == PileKind::Tableau && picked.index == game.columnCount(picked.pile) - 1);
  bool moved = false;
  if (target.kind == PileKind::Foundation) {
    moved = topCard && game.moveToFoundation(picked.kind, picked.pile);
  } else if (target.kind == PileKind::Tableau) {
    moved = game.moveToColumn(picked.kind, picked.pile, picked.index, target.pile);
  }
  picked = Pick{};
  if (moved) return Change::State;
  // Not a legal move: pick up the tapped card instead, when it can be picked.
  const bool pickable = (target.kind == PileKind::Tableau && target.index >= 0) ||
                        (target.kind == PileKind::Waste && game.wasteCount() > 0) ||
                        (target.kind == PileKind::Foundation && game.foundationRank(target.pile) > 0);
  if (pickable) picked = target;
  return Change::Redraw;
}

GameActivity::Change SolitaireActivity::onTap(const int x, const int y, const GameLayout& layout) {
  Pick hit;
  if (!hitTest(layout, x, y, hit)) {
    if (picked.kind == PileKind::Stock) return Change::None;
    picked = Pick{};
    return Change::Redraw;
  }
  if (hit.kind == PileKind::Stock) {
    picked = Pick{};
    return game.drawFromStock() ? Change::State : Change::Redraw;
  }

  if (picked.kind == PileKind::Stock) {
    const bool pickable = (hit.kind == PileKind::Tableau && hit.index >= 0) || hit.kind == PileKind::Waste ||
                          (hit.kind == PileKind::Foundation && game.foundationRank(hit.pile) > 0);
    if (!pickable) return Change::None;
    picked = hit;
    return Change::Redraw;
  }

  // Tapping the picked card again sends it to its foundation.
  const bool same = hit.kind == picked.kind && hit.pile == picked.pile &&
                    (hit.kind != PileKind::Tableau || hit.index == picked.index);
  if (same) {
    const bool topCard = picked.kind == PileKind::Waste ||
                         (picked.kind == PileKind::Tableau && picked.index == game.columnCount(picked.pile) - 1);
    const bool moved = topCard && game.moveToFoundation(picked.kind, picked.pile);
    picked = Pick{};
    return moved ? Change::State : Change::Redraw;
  }
  return moveSelection(hit);
}

void SolitaireActivity::drawSlot(const Geometry& g, const int x, const int y) const {
  renderer.drawRoundedRect(x, y, g.cardWidth, g.cardHeight, 1, CARD_RADIUS, true);
}

void SolitaireActivity::drawCardBack(const Geometry& g, const int x, const int y) const {
  renderer.fillRoundedRect(x, y, g.cardWidth, g.cardHeight, CARD_RADIUS, Color::LightGray);
  renderer.drawRoundedRect(x, y, g.cardWidth, g.cardHeight, 1, CARD_RADIUS, true);
}

void SolitaireActivity::drawCard(const Geometry& g, const int x, const int y, const uint8_t card, const bool fullFace,
                                 const bool isPickedCard) const {
  // A picked card is shaded gray; cards are opaque so overlaps hide what is below.
  renderer.fillRoundedRect(x, y, g.cardWidth, g.cardHeight, CARD_RADIUS,
                           isPickedCard ? Color::LightGray : Color::White);
  renderer.drawRoundedRect(x, y, g.cardWidth, g.cardHeight, isPickedCard ? 2 : 1, CARD_RADIUS, true);

  const int suit = Klondike::suit(card);
  const bool red = Klondike::isRed(card);
  const char* rank = RANKS[Klondike::rank(card)];
  constexpr int PAD = 4;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, x + PAD, y + 2, rank, true, EpdFontFamily::BOLD);
  const int rankWidth = renderer.getTextWidth(UI_12_FONT_ID, rank, EpdFontFamily::BOLD);
  const int small = std::min(lineHeight - 4, g.cardWidth - rankWidth - 3 * PAD);
  if (small >= 6) drawSuit(renderer, suit, x + 2 * PAD + rankWidth + small / 2, y + 2 + lineHeight / 2, small, red);
  if (fullFace) {
    const int big = std::min(g.cardWidth, g.cardHeight - lineHeight) * 3 / 5;
    drawSuit(renderer, suit, x + g.cardWidth / 2, y + lineHeight + (g.cardHeight - lineHeight) / 2, big, red);
  }
}

void SolitaireActivity::drawGame(const GameLayout& layout) {
  const Geometry g = geometry(layout);

  // Stock, waste (fanned in Draw 3), then one foundation per suit.
  if (game.stockCount() > 0) {
    drawCardBack(g, g.columnX(0), g.topY);
  } else {
    drawSlot(g, g.columnX(0), g.topY);
  }
  const int shown = std::min(game.wasteCount(), game.drawThree() ? 3 : 1);
  if (shown == 0) drawSlot(g, g.columnX(1), g.topY);
  for (int i = 0; i < shown; ++i) {
    const int index = game.wasteCount() - shown + i;
    const bool top = i == shown - 1;
    drawCard(g, g.columnX(1) + i * (g.cardWidth / 3), g.topY, game.wasteCard(index), top,
             top && isPicked(PileKind::Waste, 0, -1));
  }
  for (int suit = 0; suit < Klondike::SUITS; ++suit) {
    const int x = g.columnX(3 + suit);
    const int rank = game.foundationRank(suit);
    if (rank == 0) {
      drawSlot(g, x, g.topY);
      drawSuit(renderer, suit, x + g.cardWidth / 2, g.topY + g.cardHeight / 2, g.cardWidth / 3, true);
    } else {
      drawCard(g, x, g.topY, static_cast<uint8_t>(suit * 13 + rank - 1), true,
               isPicked(PileKind::Foundation, suit, -1));
    }
  }

  for (int column = 0; column < Klondike::COLUMNS; ++column) {
    const int x = g.columnX(column);
    const int count = game.columnCount(column);
    if (count == 0) {
      drawSlot(g, x, g.tableauY);
      continue;
    }
    int downStep = 0;
    int upStep = 0;
    columnSteps(g, column, downStep, upStep);
    int y = g.tableauY;
    for (int i = 0; i < count; ++i) {
      const uint8_t card = game.columnCard(column, i);
      if (card & Klondike::FACE_DOWN) {
        drawCardBack(g, x, y);
        y += downStep;
      } else {
        drawCard(g, x, y, card, i == count - 1, isPicked(PileKind::Tableau, column, i));
        y += upStep;
      }
    }
  }
}

#endif
