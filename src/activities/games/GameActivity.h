#pragma once

#if CROSSPOINT_GAMES

#include <GameRng.h>

#include <cstddef>
#include <cstdint>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "components/themes/BaseTheme.h"
#include "fontIds.h"

// Board digits and tiles; NotoSans 18 is left out of OMIT_FONTS builds.
#ifdef OMIT_FONTS
constexpr int GAME_LARGE_FONT_ID = NOTOSANS_14_FONT_ID;
#else
constexpr int GAME_LARGE_FONT_ID = NOTOSANS_18_FONT_ID;
#endif

// Screen regions shared by render() and touch hit-testing. Rebuilt from the
// renderer each time, so it always matches the current orientation.
struct GameLayout {
  Rect header;
  Rect band;      // optional strip above the board (2048 score); empty when unused
  Rect board;     // the game fits its board inside this
  Rect controls;  // optional game controls (Sudoku keypad); empty when unused
  Rect actions;   // the tap-button bar
  bool landscape = false;
};

// Shared frame for the turn-based games: header with back button, board and
// controls layout, a bar of tap buttons, the option popup, the refresh cycle,
// and one save file per game that is written on exit and read on entry.
// Boards hit-test raw taps: a FreeInkUI screen holds 24 interactions and its
// events carry no position, and a Minesweeper grid has up to 384 cells. 2048
// takes the left-edge swipe as a move; its header back button still leaves.
class GameActivity : public Activity {
 public:
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 protected:
  static constexpr int MAX_ACTIONS = 4;
  static constexpr int MAX_OPTIONS = 4;
  // What an input did: nothing, a repaint only, or a game change worth saving.
  enum class Change : uint8_t { None, Redraw, State };

  GameActivity(const char* name, const char* saveFile, GfxRenderer& renderer, MappedInputManager& mappedInput);

  // --- subclass contract -----------------------------------------------------
  virtual const char* title() const = 0;
  // Right-aligned header text (mines left, score); empty for none.
  virtual void subtitle(char* out, size_t size) const { out[0] = '\0'; }
  // The engine state written to and read from the save file.
  virtual void* stateData() = 0;
  virtual size_t stateSize() const = 0;
  virtual bool stateValid() const = 0;
  // New-game choices (difficulties); one choice makes the popup a confirmation.
  virtual int optionCount() const { return 1; }
  virtual const char* optionLabel(int option) const;
  virtual int currentOption() const { return 0; }
  // Runs with the render lock held; generation may take a while.
  virtual void newGame(int option) = 0;
  // Non-null once the game is over; shown in a popup when it first appears or changes.
  virtual const char* endMessage() const { return nullptr; }

  // Space the game wants: a band above the board, and the keypad's height in
  // portrait or width in landscape. Zero means none.
  virtual int bandHeight() const { return 0; }
  virtual int controlsExtent(bool landscape, const Rect& area) const { return 0; }
  // Landscape puts the band, controls and buttons in a column beside a square
  // board; games whose board is wide rather than square stack them instead.
  virtual bool sideColumnInLandscape() const { return true; }
  virtual void drawGame(const GameLayout& layout) = 0;

  virtual int actionCount() const = 0;
  virtual const char* actionLabel(int action) const = 0;
  virtual bool actionSelected(int action) const { return false; }
  // Input hooks run with the render lock held.
  virtual Change onAction(int action) = 0;
  virtual Change onTap(int x, int y, const GameLayout& layout) = 0;
  virtual bool wantsLongPress() const { return false; }
  virtual Change onLongPress(int x, int y, const GameLayout& layout) { return Change::None; }
  virtual bool wantsSwipes() const { return false; }
  virtual Change onSwipe(MappedInputManager::SwipeDir direction) { return Change::None; }

  // --- helpers for subclasses ------------------------------------------------
  // Opens the new-game popup (difficulty choice, or a confirmation).
  void promptNewGame();
  GameLayout layout() const;
  void drawButton(const Rect& rect, const char* label, bool selected) const;
  void drawCenteredText(int fontId, const Rect& rect, const char* text, bool black = true, bool bold = false) const;
  static bool contains(const Rect& rect, int x, int y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
  }

  games::GameRng rng;

 private:
  void startNewGame(int option);
  void applyChange(Change change);
  void showEndPopup(const char* message);
  int actionAt(const GameLayout& layout, int x, int y) const;
  Rect actionRect(const GameLayout& layout, int action) const;
  bool loadState();
  void saveState();

  const char* saveFile;
  OptionPopup popup;
  const char* shownEnd = nullptr;
  bool dirty = false;
  bool ready = false;  // state loaded or generated; render waits for it
  int refreshCountdown = 0;
};

#endif
