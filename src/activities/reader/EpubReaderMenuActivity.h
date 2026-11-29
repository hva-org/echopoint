#pragma once
#include <Epub.h>
#include <I18n.h>

#include <atomic>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

class EpubReaderMenuActivity final : public UiListActivity {
 public:
  // Menu actions available from the reader menu.
  enum class MenuAction {
    SELECT_CHAPTER,
    FOOTNOTES,
    TEXT_SETTINGS,
    NIGHT_MODE,
    FRONTLIGHT,
    BLUETOOTH,
    GO_TO_PERCENT,
    AUTO_PAGE_TURN,
    ROTATE_SCREEN,
    BOOKMARKS,
    SAVE_CLIPPING,
    VIEW_CLIPPINGS,
    TOGGLE_BOOKMARK,
    SCREENSHOT,
    DISPLAY_QR,
    GO_HOME,
    SYNC,
    DELETE_CACHE,
    DICTIONARY
#if CROSSPOINT_TTS
    ,
    READ_ALOUD_PLAY,
    READ_ALOUD_GO_TO_POSITION,
    READ_ALOUD_SETTINGS
#endif
  };

  struct MenuItem {
    MenuAction action;
    StrId labelId;
  };

#if CROSSPOINT_TTS
  // What the read-aloud rows depend on.
  struct ReadAloudState {
    bool active = false;
    bool following = true;
    bool paused = false;
  };
#endif

  static void toggleBluetooth();
  static void buildMenuItems(std::vector<MenuItem>& items, bool hasFootnotes, bool hasBookmarks, bool hasClippings);
#if CROSSPOINT_TTS
  // As above, plus the read-aloud rows: "Go to reading position" only while reading and not following.
  static void buildMenuItems(std::vector<MenuItem>& items, bool hasFootnotes, bool hasBookmarks, bool hasClippings,
                             ReadAloudState readAloud);
  // The play row says what it does: start, pause or resume.
  static StrId readAloudPlayLabel(bool active, bool paused);
#endif

  explicit EpubReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& title,
                                  const int currentPage, const int totalPages, const int bookProgressPercent,
                                  const uint8_t currentOrientation, const bool hasFootnotes, bool hasBookmarks,
                                  bool hasClippings, MenuAction& selectedAction
#if CROSSPOINT_TTS
                                  ,
                                  ReadAloudState readAloud
#endif
  );

  void onEnter() override;
  void onExit() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;
  bool acceptsRemoteInput() const override { return routingReady(); }

 private:
  // Row storage: menuItems is at most MAX_MENU_ITEMS, so a
  // fixed-capacity array avoids any heap allocation for the row list. Labels
  // are set once in the constructor (buildMenuRowItems()); buildScreen()
  // only refreshes rows whose values reflect live state.
#if CROSSPOINT_TTS
  static constexpr size_t MAX_MENU_ITEMS = 19 + 3;  // + the three read-aloud rows
#else
  static constexpr size_t MAX_MENU_ITEMS = 19;
#endif
  freeink::ui::ListItem menuRowItems[MAX_MENU_ITEMS]{};
  void buildMenuRowItems();

  int listCount() const override { return static_cast<int>(menuItems.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  // Popup input runs before any button or touch handling.
  bool handleCustomInput() override;
  // Back closes on RELEASE and Confirm activates on RELEASE; everything else
  // (row navigation, page jumps) falls through to the base handler.
  bool handleButtons() override;
  // Header via GUI.drawHeader inside the safe area for the battery indicator.
  void drawChrome() override;

  void closeCancelled();

  // Fixed menu layout
  std::vector<MenuItem> menuItems;
  MenuAction& selectedAction;

  OptionPopup optionPopup;
  std::string title = "Reader Menu";
  uint8_t pendingOrientation = 0;
  uint8_t selectedPageTurnOption = 0;
  const std::vector<StrId> orientationLabels = {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW, StrId::STR_INVERTED,
                                                StrId::STR_LANDSCAPE_CCW};
  const std::vector<const char*> pageTurnLabels = {I18N.get(StrId::STR_STATE_OFF), "1", "3", "6", "12"};
  int currentPage = 0;
  int totalPages = 0;
  int bookProgressPercent = 0;
#if CROSSPOINT_TTS
  // Reading goes on under the menu: the play row's label is taken from the session when it is
  // drawn. This is the label drawn last (render task writes, loop compares).
  std::atomic<StrId> shownPlayLabel{StrId::STR_TTS_START};
#endif
};
