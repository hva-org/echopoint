#pragma once

#if CROSSPOINT_GAMES

#include <array>

#include "activities/UiListActivity.h"

// Home → Games: the list of games. Each game runs on top of this screen and
// returns here when closed.
class GamesMenuActivity final : public UiListActivity {
 public:
  explicit GamesMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;

 private:
  static constexpr int GAME_COUNT = 5;

  int listCount() const override { return GAME_COUNT; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;
  // Opened from Home in place of it, so Back returns there.
  void onBackButton() override;

  std::array<freeink::ui::ListItem, GAME_COUNT> rowItems{};
};

#endif
