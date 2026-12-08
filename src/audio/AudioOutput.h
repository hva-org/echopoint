#pragma once

// The one owner of the Bluetooth audio module: HalAudio's commands and streams
// are private to OutputLink. A feature asks for the user's chosen output with a
// request tied to its AudioUser and gets Ready or a typed cause; it never
// switches the output or connects by itself. Only the Audio Output screen changes
// the choice, through a UserChoice. Main loop only.

#if CROSSPOINT_AUDIOBOOK

#include <HalAudio.h>
#include <OutputPolicy.h>
#include <OutputRules.h>

#include <cstddef>
#include <cstdint>

class BtHeadphonesActivity;

namespace audiobook {

struct PlayerSnapshot;
enum class ChoiceEdit : uint8_t;  // AudioSettings.h

// Proof that the Audio Output screen asked; only that screen can make one.
class UserChoice {
  UserChoice() = default;
  friend class ::BtHeadphonesActivity;
};

// Short: one-line surfaces (cards, player status, step popup, screen subtitle).
// Long: the read-aloud error popup.
enum class TextForm : uint8_t { Short, Long };

class OutputLink {
 public:
  static OutputLink& instance();

  // Every main-loop pass: polls the module, performs at most one policy
  // action, and logs state changes. A pick is saved only while `storageFree`.
  void tick(bool storageFree);
  // Opens the module UART and the audio bus without sending a command.
  // Idempotent; false when it cannot open.
  bool open();

  // Features. request(), startStream() and holdChannel() need
  // AUDIO_OWNER.holder() == user.
  audiocore::OutputPoll request(audiocore::AudioUser user, audiocore::RequestKind kind);
  audiocore::OutputPoll poll(audiocore::AudioUser user) const;
  // A refusal decided from the settings alone (no headset paired), before any claim.
  audiocore::OutputCause refusalAtOnce() const;
  // Drops `user`'s request in any state, also after the holder changed.
  void cancel(audiocore::AudioUser user);
  // None: streaming. Requires `user`'s Ready lease.
  audiocore::OutputCause startStream(audiocore::AudioUser user);
  // Only the user that started the stream.
  void stopStream(audiocore::AudioUser user);
  // None, NoBus or NoDmaMemory.
  audiocore::OutputCause holdChannel(audiocore::AudioUser user);
  void releaseChannel(audiocore::AudioUser user);

  // The Audio Output screen. Each action does nothing when its can-predicate is false.
  void chooseOutput(UserChoice, audiocore::OutputKind output);
  // The "Bluetooth Headphones" switch. Off with Bluetooth as the output also sets Speaker.
  void setHeadphonesOn(UserChoice, bool on);
  void connectNow(UserChoice);
  void scan(UserChoice);
  void pick(UserChoice, const char* address);
  // Leaving the search list.
  void endPairing(UserChoice);
  // Leaving the screen: ends a search or pick, and a pending test tone is dropped.
  void leaveScreen(UserChoice);
  void forget(UserChoice);
  void testTone(UserChoice);
  bool canChoose() const;
  bool canConnectNow() const;
  bool canPair() const;
  bool canPick() const;
  bool canForget() const;
  bool canTestTone() const;
  bool canSetHeadphones() const;  // not while a search, pick or restore runs

  // Status, main loop.
  audiocore::OutputKind chosen() const;
  bool haveHeadset() const;
  // A request or lease, a search, a pick, a restore, or a stream.
  bool busy() const;
  // Something the control center shows before a feature's own line.
  bool hasNews() const;
  audiocore::LinkState state() const;
  audiocore::PairPhase pairPhase() const;
  // Moves with policy and module changes, and every 2 s while a request works.
  uint32_t revision() const;
  size_t statusText(char* out, size_t cap) const;
  size_t progressText(char* out, size_t cap) const;
  size_t causeText(audiocore::OutputCause cause, TextForm form, char* out, size_t cap) const;
  // "Speaker", the saved headphones' name, or "Headphones", by the user's choice.
  const char* outputName() const;
  bool headphonesOn() const;
  // The output's name, at most 12 bytes of a headphones name.
  size_t outputShortName(char* out, size_t cap) const;
  // The output icon in the player and the control center.
  audiocore::OutputBadge badge() const;
  // The USB-C row's subtitle: the device name while streaming, else the last USB cause (short), else "".
  // Returns the length written.
  size_t usbRowText(char* out, size_t cap) const;
  // Heap the next USB-C session takes that is not taken yet; zero unless USB-C is chosen and its session is
  // not streaming. Read Aloud adds it to its internal and DMA floors.
  audiocore::MemoryReserve readAloudReserve() const;

  // main.cpp only, without a UserChoice (output_writers_guard).
  // Once per boot with the speaker chosen, and the headphones switch On or headphones saved: opens the bus and
  // sets speaker mode, since a powered module keeps headset mode and its link across a restart. tick() sends
  // the commands. False when it did nothing.
  bool restoreChosen();
  // Before sleep: speaker mode when headset mode may be in play and the bus is open. Sends no I2C. Blocks
  // until AT+MODE=1 has left the UART, or budgetMs. When it cuts a connect short, it also waits for that
  // connect's late answer, up to SLEEP_PARK_CONNECT_MS instead. True when sent or not needed.
  bool parkForSleep(uint32_t budgetMs);
#if HAL_AUDIO_USB_DAC
  // Ends the USB-C session and waits for it (a few seconds at most): USB Drive, an update, a restart and sleep.
  // True when it is fully released; USB Drive does not start otherwise.
  bool closeUsb();
#endif

 private:
  OutputLink() = default;
  audiocore::Choice choice() const;
  audiocore::ModuleFacts facts() const;
  void perform(audiocore::Action action, uint32_t now, bool storageFree);
  void logChange(uint32_t now);
  void noteDma();
#if HAL_AUDIO_USB_DAC
  void tickUsbIdle(uint32_t now);
#endif
  audiocore::OutputPoll requestPolicy(audiocore::AudioUser user, audiocore::RequestKind kind, uint32_t now);
  void cancelFeatureRequest(uint32_t now);
  void endPairingAt(uint32_t now);
  void noteProbe(audiocore::ProbeResult result, uint8_t stepBefore);
  void savePick();
  bool linkedTo(const char* address) const;
  const char* pickName() const;
  // The only caller of applyChoiceEdit(): saves, then pauses the holder and switches the module when the
  // output changed.
  void applyChoice(UserChoice, ChoiceEdit edit);

  audiocore::OutputPolicy policy_;
  char pick_[metalio_bt::ADDRESS_LENGTH + 1] = {};
  audiocore::AudioUser streamUser_ = audiocore::AudioUser::None;
  audiocore::AudioUser channelUser_ = audiocore::AudioUser::None;
  // DMA-capable free and largest block at the last NoDmaMemory, for its text.
  uint32_t dmaFree_ = 0;
  uint32_t dmaLargest_ = 0;
  // Start of the last request, search or pick: the log's seconds and the pick's countdown.
  uint32_t requestAt_ = 0;
  // Settings changes made here (choice, headset), for revision().
  uint32_t revision_ = 0;
  audiocore::LinkState loggedState_ = audiocore::LinkState::Closed;
  audiocore::OutputCause loggedCause_ = audiocore::OutputCause::None;
  uint8_t loggedCheckStep_ = 0;
#if HAL_AUDIO_USB_DAC
  // Last time the USB-C session was in use, for the idle rule; the last USB cause, for the chooser's row.
  uint32_t usbActiveAt_ = 0;
  audiocore::OutputCause lastUsbCause_ = audiocore::OutputCause::None;
  audiocore::LinkState usbLastState_ = audiocore::LinkState::Closed;
  bool usbStopSent_ = false;
  // The stage and name last seen, so a change bumps revision().
  HalAudio::UsbStage usbShownStage_ = HalAudio::UsbStage::Off;
  bool usbShownNamed_ = false;
#endif
};

}  // namespace audiobook

#define OUTPUT_LINK audiobook::OutputLink::instance()

namespace audiobook {

// A 2 s mode gap, then 0.7 s from AT+RX=2 to AT+MODE=1, with margin.
inline constexpr uint32_t SLEEP_PARK_MS = 3000;
// A park that cuts a connect short: also room for the connect's late answer and a second speaker pair.
inline constexpr uint32_t SLEEP_PARK_CONNECT_MS = 6000;

// OUTPUT_LINK.tick(); called once per main-loop pass.
void tickOutput(bool storageFree);
// OUTPUT_LINK.statusText().
size_t outputStatus(char* out, size_t cap);
// Playing, Paused, Finished, a problem, an output cause, or the output's progress.
size_t playbackStateText(const PlayerSnapshot& snapshot, char* out, size_t cap);

}  // namespace audiobook

#endif
