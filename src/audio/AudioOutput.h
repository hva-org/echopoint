#pragma once

// The one owner of the Bluetooth audio module: HalAudio's commands and streams
// are private to OutputLink. A feature asks for the user's chosen output with a
// request tied to its AudioUser and gets Ready or a typed cause; it never
// switches the output or connects by itself. Only the headphones screen changes
// the choice, through a UserChoice. Main loop only.

#if CROSSPOINT_AUDIOBOOK

#include <HalAudio.h>
#include <OutputPolicy.h>

#include <cstddef>
#include <cstdint>

class BtHeadphonesActivity;

namespace audiobook {

struct PlayerSnapshot;

// Proof that the headphones screen asked; only that screen can make one.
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

  // The headphones screen. Each action does nothing when its can-predicate is false.
  void chooseOutput(UserChoice, audiocore::OutputKind output);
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

 private:
  OutputLink() = default;
  audiocore::Choice choice() const;
  audiocore::ModuleFacts facts() const;
  void perform(audiocore::Action action, uint32_t now, bool storageFree);
  void logChange(uint32_t now);
  void noteDma();
  audiocore::OutputPoll requestPolicy(audiocore::AudioUser user, audiocore::RequestKind kind, uint32_t now);
  void cancelFeatureRequest(uint32_t now);
  void endPairingAt(uint32_t now);
  void noteProbe(audiocore::ProbeResult result, uint8_t stepBefore);
  void savePick();
  bool linkedTo(const char* address) const;
  const char* pickName() const;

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
};

}  // namespace audiobook

#define OUTPUT_LINK audiobook::OutputLink::instance()

namespace audiobook {

// OUTPUT_LINK.tick(); called once per main-loop pass.
void tickOutput(bool storageFree);
audiocore::OutputKind chosenOutput();
const char* outputName();
// OUTPUT_LINK.statusText().
size_t outputStatus(char* out, size_t cap);
// Playing, Paused, Finished, a problem, an output cause, or the output's progress.
size_t playbackStateText(const PlayerSnapshot& snapshot, char* out, size_t cap);

}  // namespace audiobook

#endif
