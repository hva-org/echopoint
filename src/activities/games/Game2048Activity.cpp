#include "Game2048Activity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

using games::Game2048;

namespace {
constexpr int TILE_GAP = 8;
}  // namespace

const char* Game2048Activity::title() const { return tr(STR_GAMES_2048); }

const char* Game2048Activity::endMessage() const {
  if (game.isOver()) return tr(STR_GAMES_GAME_OVER);
  return game.reachedWin() ? tr(STR_GAMES_REACHED_2048) : nullptr;
}

int Game2048Activity::bandHeight() const { return renderer.getLineHeight(UI_12_FONT_ID) + 16; }

const char* Game2048Activity::actionLabel(int) const { return tr(STR_GAMES_NEW); }

GameActivity::Change Game2048Activity::onAction(int) {
  promptNewGame();
  return Change::Redraw;
}

GameActivity::Change Game2048Activity::onSwipe(const MappedInputManager::SwipeDir direction) {
  Game2048::Direction move;
  switch (direction) {
    case MappedInputManager::SwipeDir::Left:
      move = Game2048::Direction::Left;
      break;
    case MappedInputManager::SwipeDir::Right:
      move = Game2048::Direction::Right;
      break;
    case MappedInputManager::SwipeDir::Up:
      move = Game2048::Direction::Up;
      break;
    case MappedInputManager::SwipeDir::Down:
      move = Game2048::Direction::Down;
      break;
    default:
      return Change::None;
  }
  return game.move(move, rng) ? Change::State : Change::None;
}

void Game2048Activity::drawGame(const GameLayout& layout) {
  char text[24];
  const int textY = layout.band.y + (layout.band.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  snprintf(text, sizeof(text), "%s %lu", tr(STR_GAMES_SCORE), static_cast<unsigned long>(game.score()));
  renderer.drawText(UI_12_FONT_ID, layout.band.x, textY, text, true, EpdFontFamily::BOLD);
  snprintf(text, sizeof(text), "%s %lu", tr(STR_GAMES_BEST), static_cast<unsigned long>(game.best()));
  renderer.drawText(UI_12_FONT_ID, layout.band.x + layout.band.width - renderer.getTextWidth(UI_12_FONT_ID, text),
                    textY, text);

  const int side = std::min(layout.board.width, layout.board.height);
  const int tile = (side - (Game2048::SIZE + 1) * TILE_GAP) / Game2048::SIZE;
  const int boardSize = tile * Game2048::SIZE + (Game2048::SIZE + 1) * TILE_GAP;
  const int originX = layout.board.x + (layout.board.width - boardSize) / 2;
  const int originY = layout.board.y + (layout.board.height - boardSize) / 2;
  renderer.drawRoundedRect(originX, originY, boardSize, boardSize, 2, 8, true);

  for (int cell = 0; cell < Game2048::CELLS; ++cell) {
    const Rect spot(originX + TILE_GAP + (cell % Game2048::SIZE) * (tile + TILE_GAP),
                    originY + TILE_GAP + (cell / Game2048::SIZE) * (tile + TILE_GAP), tile, tile);
    const uint8_t exponent = game.tile(cell);
    if (exponent == 0) {
      renderer.drawRoundedRect(spot.x, spot.y, spot.width, spot.height, 1, 6, true);
      continue;
    }
    // Darker tiles for larger values; the darkest carry white text.
    bool whiteText = false;
    if (exponent <= 2) {
      renderer.drawRoundedRect(spot.x, spot.y, spot.width, spot.height, 2, 6, true);
    } else if (exponent <= 5) {
      renderer.fillRoundedRect(spot.x, spot.y, spot.width, spot.height, 6, Color::LightGray);
    } else if (exponent <= 8) {
      renderer.fillRoundedRect(spot.x, spot.y, spot.width, spot.height, 6, Color::DarkGray);
      whiteText = true;
    } else {
      renderer.fillRoundedRect(spot.x, spot.y, spot.width, spot.height, 6, Color::Black);
      whiteText = true;
    }
    snprintf(text, sizeof(text), "%lu", 1ul << exponent);
    const int font = renderer.getTextWidth(GAME_LARGE_FONT_ID, text, EpdFontFamily::BOLD) < spot.width - 8
                         ? GAME_LARGE_FONT_ID
                         : UI_12_FONT_ID;
    drawCenteredText(font, spot, text, !whiteText, true);
  }
}

#endif
