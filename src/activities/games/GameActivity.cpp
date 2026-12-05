#include "GameActivity.h"

#if CROSSPOINT_GAMES

#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <esp_random.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "activities/reader/ReaderUtils.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr const char* SAVE_DIR = "/.crosspoint/games";
constexpr uint32_t SAVE_MAGIC = 0x4D475043;  // "CPGM"
constexpr uint8_t SAVE_FORMAT = 1;
constexpr int GAP = 8;

struct SaveHeader {
  uint32_t magic;
  uint8_t format;
  uint8_t reserved;
  uint16_t size;
};

}  // namespace

GameActivity::GameActivity(const char* name, const char* saveFile, GfxRenderer& renderer,
                           MappedInputManager& mappedInput)
    : Activity(name, renderer, mappedInput), rng(esp_random()), saveFile(saveFile) {}

const char* GameActivity::optionLabel(int) const { return tr(STR_GAMES_NEW_GAME); }

void GameActivity::onEnter() {
  Activity::onEnter();
  refreshCountdown = SETTINGS.getRefreshFrequency();
  {
    RenderLock lock(*this);
    if (!loadState()) {
      // A rejected file may have half-filled the state; 2048 keeps its best score across new games.
      memset(stateData(), 0, stateSize());
      HalPowerManager::Lock power;
      newGame(0);
      dirty = true;
    }
    // A finished game reopens quietly; its end popup was already shown.
    shownEnd = endMessage();
    ready = true;
  }
  requestUpdate();
}

void GameActivity::onExit() {
  if (dirty) saveState();
  Activity::onExit();
}

void GameActivity::loop() {
  if (popup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  if (wantsSwipes()) {
    // Checked before Back, so a right swipe from the left edge is a move here.
    const auto direction = mappedInput.wasSwipe();
    if (direction != MappedInputManager::SwipeDir::None) {
      Change change;
      {
        RenderLock lock(*this);
        change = onSwipe(direction);
      }
      applyChange(change);
      return;
    }
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  int x = 0;
  int y = 0;
  // Only games that use long press ask: the check swallows the rest of a held touch.
  if (wantsLongPress() && mappedInput.wasScreenLongPress(x, y)) {
    const GameLayout current = layout();
    Change change;
    {
      RenderLock lock(*this);
      change = onLongPress(x, y, current);
    }
    applyChange(change);
    return;
  }

  if (!mappedInput.wasScreenTapped(x, y)) return;
  const GameLayout current = layout();
  Change change;
  {
    RenderLock lock(*this);
    const int action = actionAt(current, x, y);
    change = action >= 0 ? onAction(action) : onTap(x, y, current);
  }
  applyChange(change);
}

void GameActivity::applyChange(const Change change) {
  if (change == Change::None) return;
  if (change == Change::State) {
    RenderLock lock(*this);  // the popup is drawn by the render task
    dirty = true;
    const char* end = endMessage();
    if (end != nullptr && end != shownEnd) showEndPopup(end);
    shownEnd = end;
  }
  requestUpdate();
}

void GameActivity::showEndPopup(const char* message) {
  const char* options[] = {tr(STR_GAMES_NEW_GAME), tr(STR_GAMES_CLOSE)};
  popup.showMessage("", message, options, 2, 0, [this](const int choice) {
    if (choice == 0) startNewGame(currentOption());
  });
}

void GameActivity::promptNewGame() {
  const char* labels[MAX_OPTIONS];
  const int count = std::min(optionCount(), MAX_OPTIONS);
  for (int i = 0; i < count; ++i) labels[i] = optionLabel(i);
  popup.show(tr(STR_GAMES_NEW_GAME), labels, count, count > 1 ? currentOption() : 0,
             [this](const int option) { startNewGame(option); });
}

void GameActivity::startNewGame(const int option) {
  {
    // Render lock first: the render task holds the single power lock while it draws.
    RenderLock lock(*this);
    HalPowerManager::Lock power;  // full CPU speed while a puzzle is generated
    newGame(option);
  }
  dirty = true;
  shownEnd = nullptr;
  requestUpdate();
}

GameLayout GameActivity::layout() const {
  GameLayout out;
  auto& theme = UITheme::getInstance();
  const auto& metrics = theme.getMetrics();
  out.header = theme.getHeaderRect(renderer, true, false);
  const Rect safe = theme.getScreenSafeArea(renderer, true, false);
  const int side = metrics.contentSidePadding / 2;
  const int top = out.header.y + out.header.height + GAP;
  const Rect area(safe.x + side, top, safe.width - 2 * side, safe.y + safe.height - side - top);
  const int actionHeight = renderer.getLineHeight(UI_12_FONT_ID) + 24;
  const int band = bandHeight();
  out.landscape = area.width > area.height;

  if (out.landscape && sideColumnInLandscape()) {
    const int controls = controlsExtent(true, area);
    const int boardWidth = std::min(area.height, area.width - std::max(controls, area.width / 3) - GAP);
    out.board = Rect(area.x, area.y, boardWidth, area.height);
    const int columnX = area.x + boardWidth + GAP;
    const int columnWidth = area.x + area.width - columnX;
    out.actions = Rect(columnX, area.y + area.height - actionHeight, columnWidth, actionHeight);
    int y = area.y;
    if (band > 0) {
      out.band = Rect(columnX, y, columnWidth, band);
      y += band + GAP;
    }
    if (controls > 0) out.controls = Rect(columnX, y, columnWidth, out.actions.y - GAP - y);
    return out;
  }

  out.actions = Rect(area.x, area.y + area.height - actionHeight, area.width, actionHeight);
  int y = area.y;
  if (band > 0) {
    out.band = Rect(area.x, y, area.width, band);
    y += band + GAP;
  }
  int bottom = out.actions.y - GAP;
  const int controls = controlsExtent(false, area);
  if (controls > 0) {
    out.controls = Rect(area.x, bottom - controls, area.width, controls);
    bottom = out.controls.y - GAP;
  }
  out.board = Rect(area.x, y, area.width, bottom - y);
  return out;
}

Rect GameActivity::actionRect(const GameLayout& current, const int action) const {
  const int count = std::max(1, std::min(actionCount(), MAX_ACTIONS));
  const int width = (current.actions.width - (count - 1) * GAP) / count;
  return Rect(current.actions.x + action * (width + GAP), current.actions.y, width, current.actions.height);
}

int GameActivity::actionAt(const GameLayout& current, const int x, const int y) const {
  const int count = std::min(actionCount(), MAX_ACTIONS);
  for (int action = 0; action < count; ++action) {
    if (contains(actionRect(current, action), x, y)) return action;
  }
  return -1;
}

void GameActivity::drawCenteredText(const int fontId, const Rect& rect, const char* text, const bool black,
                                    const bool bold) const {
  const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int width = renderer.getTextWidth(fontId, text, style);
  const int height = renderer.getLineHeight(fontId);
  renderer.drawText(fontId, rect.x + (rect.width - width) / 2, rect.y + (rect.height - height) / 2, text, black, style);
}

void GameActivity::drawButton(const Rect& rect, const char* label, const bool selected) const {
  constexpr int RADIUS = 6;
  if (selected) {
    renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, RADIUS, Color::Black);
  } else {
    renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, 2, RADIUS, true);
  }
  drawCenteredText(UI_12_FONT_ID, rect, label, !selected);
}

void GameActivity::render(RenderLock&&) {
  // The manager shows a pushed screen before its onEnter runs; the game state is empty until then.
  if (!ready) return;
  const GameLayout current = layout();
  renderer.clearScreen();
  char sub[32];
  subtitle(sub, sizeof(sub));
  GUI.drawHeader(renderer, current.header, title(), sub[0] != '\0' ? sub : nullptr);
  drawGame(current);
  const int count = std::min(actionCount(), MAX_ACTIONS);
  for (int action = 0; action < count; ++action) {
    drawButton(actionRect(current, action), actionLabel(action), actionSelected(action));
  }
  // The popup draws over a fresh board, so a winning move is visible behind it.
  popup.render(renderer);
  ReaderUtils::displayWithRefreshCycle(renderer, refreshCountdown);
}

bool GameActivity::loadState() {
  char path[64];
  snprintf(path, sizeof(path), "%s/%s", SAVE_DIR, saveFile);
  if (!Storage.exists(path)) return false;
  HalFile file;
  if (!Storage.openFileForRead("GAME", path, file)) return false;
  SaveHeader header{};
  const size_t size = stateSize();
  if (file.read(&header, sizeof(header)) != static_cast<int>(sizeof(header)) || header.magic != SAVE_MAGIC ||
      header.format != SAVE_FORMAT || header.size != size) {
    LOG_ERR("GAME", "Ignoring save file %s: wrong header", path);
    return false;
  }
  if (file.read(stateData(), size) != static_cast<int>(size) || !stateValid()) {
    LOG_ERR("GAME", "Ignoring save file %s: bad game state", path);
    return false;
  }
  return true;
}

void GameActivity::saveState() {
  char path[64];
  char tmpPath[68];
  snprintf(path, sizeof(path), "%s/%s", SAVE_DIR, saveFile);
  snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);
  Storage.mkdir(SAVE_DIR);
  {
    HalFile file;
    if (!Storage.openFileForWrite("GAME", tmpPath, file)) {
      LOG_ERR("GAME", "Could not open %s for write", tmpPath);
      return;
    }
    const SaveHeader header{SAVE_MAGIC, SAVE_FORMAT, 0, static_cast<uint16_t>(stateSize())};
    if (file.write(&header, sizeof(header)) != sizeof(header) || file.write(stateData(), stateSize()) != stateSize()) {
      LOG_ERR("GAME", "Short write saving %s", tmpPath);
      return;
    }
    file.flush();
  }  // closed before the replace: SdFat cannot rename an open file
  if (!Storage.replaceFile(tmpPath, path)) {
    LOG_ERR("GAME", "Could not replace %s", path);
    return;
  }
  dirty = false;
}

#endif
