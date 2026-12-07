#pragma once

#include "CrossPointSettings.h"
#include "activities/Activity.h"
#include "components/UiAppHost.h"
#include "util/ButtonNavigator.h"
#if CROSSPOINT_AUDIOBOOK
#include <string>

#include "audio/AudiobookService.h"
#include "components/AudioControls.h"
#endif

// Top-anchored control center opened by a top-edge down-swipe, a status-bar tap,
// or a button bound to "Control Center" (iOS Control Center style): a grabber,
// the frontlight brightness/warmth sliders (on boards with a light), and a row
// of quick-setting icons — night mode, ghost-cleanup refresh, reading
// orientation, reader touch controls, and Bluetooth. Audiobook builds add,
// above the icons, one audio card and the volume and audio output row. The
// audiobook card opens the player and has the chapter slider and transport
// while a book is open. With read aloud, the card is chosen when the panel
// opens (lib/AudioCore/NowPlaying.h): an open read-aloud session, else an
// open audiobook (also paused), else the read-aloud card of an open EPUB
// book, else the audiobook. The read-aloud card has its state, a close
// button and the paragraph transport. In landscape on a board with a light (the 4 Plus), the light
// rows and icons form a left column and the audio section a right one.
// Enabled toggles have filled
// rounded squares; all other controls are outlined. The grabber sits
// along the panel's bottom edge, the edge the sheet is dragged from.
class FrontlightPanelActivity final : public Activity, private UiAppHost {
  ButtonNavigator buttonNavigator;

  uint8_t brightness = 60;
  uint8_t warmth = 50;
  bool lightOn = false;
  // lightOn is seeded from the live hardware state (Frontlight.isOn()), which
  // legitimately diverges from the saved SETTINGS.frontlightOn preference —
  // e.g. after a wake with frontlightRestoreOnWake off, the light stays off
  // live while the saved "was on" preference is deliberately kept (see
  // main.cpp's restoreLightOn). brightness/warmth have no such divergence
  // (always restored unconditionally on boot), so only lightOn needs a
  // touched-by-the-user flag: onExit() must not persist a mirror that never
  // reflected user intent in the first place.
  bool lightOnChanged = false;
  bool draggingSlider = false;
  // The touch tile toggles SETTINGS.touchReaderControls between off and this
  // remembered mode, so a Swipe or Inverted Tap user gets their mode back
  // rather than the Tap default. Seeded from the setting in onEnter().
  uint8_t touchModeRestore = CrossPointSettings::TOUCH_READER_ON;
  int panelBottom = 0;

  // Quick settings, left to right: night mode, refresh, orientation, touch, Bluetooth.
  static constexpr int kTileCount = 5;

  // SliderRowProps embeds a StyleSet, so keep it off the render stack.
  freeink::ui::SliderRowProps rowProps;

#if CROSSPOINT_AUDIOBOOK
  bool interactionOverflowLogged = false;
  uint8_t volume = 0;
  bool volumeChanged = false;
  uint32_t shownBookRevision = 0;
  uint32_t shownOutputRevision = 0;
  // The newest audiobook in Recents that is still on the card, for the card
  // while no book is open; empty when there is none. Found once, in onEnter().
  std::string recentPath;
  std::string recentTitle;
  // Written on the main loop under the render lock, read by buildAudioSection.
  audiobook::PlayerSnapshot shown;
  bool audioBookOpen = false;
  audiocore::OutputBadge outputBadge = audiocore::OutputBadge::Speaker;
  std::string cardTitle;
  char cardLine[96] = {};
  AudioControls::ChapterBar chapterBar;
  // Holds the button props (a 324-byte StyleSet) off the render stack.
  AudioControls audioControls;

  static void onAudioEvent(const freeink::ui::ActionEvent& event, void* user);
  void findRecentAudiobook();
  // The audio card shown, then the volume row.
  void buildNowPlaying(UiScreen& screen);
  // The audiobook card, with the chapter and transport rows while a book is open.
  void buildAudioSection(UiScreen& screen);
  void buildCard(UiScreen& screen);
  void buildVolumeRow(UiScreen& screen);
  bool audiobookCardShown() const;
  // The play control of the card shown, for the Confirm key: -1 when it has none (no audiobook open).
  int shownPlayControl() const;
  void setVolume(int value);
  void runAudioControl(int control, int16_t dragPermille);
  // Rebuilds the card text and time labels; true when they changed. endDrag
  // also ends a chapter drag and asks for a cleaning refresh, in the same
  // locked step that takes the position.
  bool refreshAudio(bool endDrag = false);
  // False while the audiobook's chapter and transport rows are left out.
  bool showAudioRows() const;
#endif

#if CROSSPOINT_TTS
  // The read-aloud card shows in place of the audiobook one. Chosen in
  // onEnter() and kept while the panel is up.
  bool readAloudShown = false;
  // Short screens: leave out the audiobook's chapter and transport rows so the
  // sheet fits. Set in render().
  bool compactAudio = false;
  bool cardLogged = false;  // the card and the panel's height are logged once per open
  uint32_t shownReadAloudRevision = 0;
  // OUTPUT_LINK.revision() the Read Aloud card shows; the audiobook card keeps its own.
  uint32_t shownReadAloudOutputRevision = 0;
  // Written on the main loop under the render lock, read by the section build.
  AudioControls::PlayState readAloudPlay = AudioControls::PlayState::Paused;
  bool readAloudActive = false;     // a session is open: the skips and the close button work
  const char* readAloudTitle = "";  // the feature of a session, or the idle card's title
  char readAloudLine[48] = {};      // "Playing - 1.25x"

  void buildReadAloudSection(UiScreen& screen);
  // Takes the read-aloud state to show; true when it changed.
  bool refreshReadAloud();
#endif

  static void panelScreen(UiScreen& screen, void* user);
  static void onBrightnessEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onWarmthEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onToggleEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onBrightnessStepEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onWarmthStepEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onTileEvent(const freeink::ui::ActionEvent& event, void* user);

  void buildPanelScreen(UiScreen& screen);
  // A landscape panel with a frontlight and the audio sections is too short for one column: the
  // light rows and tiles go left, the audio sections right. computePanelBottom() mirrors it.
  bool twoColumns() const;
  void buildLightRows(UiScreen& screen);
  void buildQuickTiles(UiScreen& screen);
  // One slider row: a caption line (name + live percentage) above
  // [-] [draggable 1-bit capsule] [+], plus a lamp on/off button after the +
  // when showToggle is set (the brightness row).
  void addSliderRow(UiScreen& screen, const char* label, uint8_t value, freeink::ui::ActionId sliderAction,
                    freeink::ui::ActionId stepAction, bool showToggle);
  int computePanelBottom() const;
  void adjustBrightness(int delta);
  void adjustWarmth(int delta);
  void toggleLight();
  void runTile(int idx);
  // Copy the panel's live brightness/warmth/lightOn into SETTINGS and save if
  // anything actually changed. onExit() runs it on every way out.
  void persistLightSettings();
  void close();

  // One-shot: a tile that rewrote the whole frame (night mode) re-drives it
  // with the ghost-cleanup waveform on the next render. The "refresh" tile does
  // not use this — it closes the panel and promotes the repaint underneath
  // instead (GfxRenderer::promoteNextRefresh).
  bool cleanRefreshPending = false;

 public:
  explicit FrontlightPanelActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;
};
