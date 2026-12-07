#pragma once
// Decisions of the Audio Output screen, the output icons, the boot assertion and the sleep park. Pure:
// the host tests cover them; the firmware maps the results to its own types.
#include <OutputPolicy.h>

#include <cstdint>

namespace audiocore {

// The output icon in the player and the control center.
enum class OutputBadge : uint8_t {
  Speaker,
  SpeakerWorking,     // gray background: the speaker is being set up
  Headphones,         // chosen and not linked: Play connects them
  HeadphonesLinked,   // a dot: linked to the saved headphones
  HeadphonesWorking,  // gray background: being connected or searched
  UsbDac,             // USB-C DAC chosen
  UsbDacWorking,      // gray background: the USB session is being started
};

// The USB session powers off after this long with no stream, a paused book included.
inline constexpr uint32_t USB_IDLE_MS = 30000;

// Wrap-safe like the policy's clock: true when nothing streams and the last stream ended USB_IDLE_MS ago.
inline bool usbIdleExpired(const bool streaming, const uint32_t lastStreamEndMs, const uint32_t now) {
  return !streaming && static_cast<int32_t>(now - lastStreamEndMs) >= static_cast<int32_t>(USB_IDLE_MS);
}

enum class UsbIdleStep : uint8_t {
  None,
  StopNotChosen,  // another output is chosen and nothing streams
  StopUnused,     // starting or waiting for a device with no request waiting for it
  StopIdle,       // streaming session with no stream for USB_IDLE_MS
};

struct UsbIdleResult {
  UsbIdleStep step = UsbIdleStep::None;
  uint32_t activeMs = 0;  // the new "last in use" time, for the next call
};

// When a USB-C session ends by itself, from the main loop's view of it. Activity is a stream, a running
// request, or a request that just became Ready (so a fresh session lasts until the feature's first
// stream); a paused book is none. Off and Failed sessions have nothing to stop. Nothing in builds without
// the output.
inline UsbIdleResult usbIdleStep(const UsbStage stage, const OutputKind chosen, const bool streaming,
                                 const bool working, const bool becameReady, const uint32_t lastActiveMs,
                                 const uint32_t now) {
  UsbIdleResult r;
  r.activeMs = lastActiveMs;
  if constexpr (!HAS_USB_DAC) return r;
  if (stage == UsbStage::Off || stage == UsbStage::Failed) {
    r.activeMs = now;
    return r;
  }
  if (streaming || working || becameReady) r.activeMs = now;
  if (chosen != OutputKind::UsbDac && !streaming) {
    r.step = UsbIdleStep::StopNotChosen;
  } else if (stage != UsbStage::Streaming) {
    // Starting or Waiting: nothing waits for a device once the request failed or was cancelled.
    if (!working) r.step = UsbIdleStep::StopUnused;
  } else if (usbIdleExpired(streaming, r.activeMs, now)) {
    r.step = UsbIdleStep::StopIdle;
  }
  return r;
}

// What a USB-C session takes from the heap, internal and DMA-capable RAM (the DMA part is internal too).
struct UsbSessionCost {
  uint32_t internalBytes;
  uint32_t dmaBytes;
};

// Memory a feature must leave free for a session that has not started yet.
struct MemoryReserve {
  uint32_t internalBytes = 0;
  uint32_t dmaBytes = 0;
};

// With USB-C chosen and no session up, the session's cost less the I2S channel's DMA ring that USB mode
// frees when that channel is allocated now. Nothing in other builds or once the session is up (its memory
// is gone from the free figures already).
inline MemoryReserve usbSessionReserve(const OutputKind chosen, const bool sessionUp, const UsbSessionCost cost,
                                       const bool channelUp, const uint32_t channelBytes) {
  MemoryReserve reserve;
  if constexpr (!HAS_USB_DAC) return reserve;
  if (chosen != OutputKind::UsbDac || sessionUp) return reserve;
  const uint32_t freed = channelUp ? channelBytes : 0;
  reserve.internalBytes = cost.internalBytes > freed ? cost.internalBytes - freed : 0;
  reserve.dmaBytes = cost.dmaBytes > freed ? cost.dmaBytes - freed : 0;
  return reserve;
}

// Work the icon shows: a search or restore, a request from the Audio Output screen, or a feature's
// request while it switches modes or connects. A feature's clock check is left out: Read Aloud makes one
// after every drain gap, and each would repaint the icon twice.
inline bool badgeWorking(const LinkState state, const bool requestWorking, const bool userRequest,
                         const bool pairingBusy) {
  if (pairingBusy) return true;
  return requestWorking && (userRequest || state < LinkState::Checking);
}

inline OutputBadge outputBadge(const OutputKind chosen, const bool working, const bool linkedToSaved) {
  switch (chosen) {
    case OutputKind::Speaker:
      return working ? OutputBadge::SpeakerWorking : OutputBadge::Speaker;
    case OutputKind::Bluetooth:
      if (working) return OutputBadge::HeadphonesWorking;
      return linkedToSaved ? OutputBadge::HeadphonesLinked : OutputBadge::Headphones;
    case OutputKind::UsbDac:
      return working ? OutputBadge::UsbDacWorking : OutputBadge::UsbDac;
  }
  return OutputBadge::Speaker;
}

enum class ScreenAction : uint8_t {
  ChooseSpeaker,
  ChooseBluetooth,
  ChooseUsbDac,
  HeadphonesOn,
  HeadphonesOff,
  Forget,
  Search,
  UsePick
};

// The one question an action asks before it acts.
enum class Ask : uint8_t {
  Nothing,
  SpeakerTakesOver,  // Off or Forget with Bluetooth as the output: Speaker is set, playback stays paused
  ForgetOnly,        // Forget with the speaker or USB-C as the output
  PlaybackPauses,    // an output change pauses what plays
  SearchPauses,      // a search pauses what plays until it ends
  UseNow,            // a pick saved new headphones while the speaker or USB-C is the output
};

inline Ask askBefore(const ScreenAction action, const OutputKind chosen, const bool somethingPlays) {
  switch (action) {
    case ScreenAction::HeadphonesOn:
      return Ask::Nothing;
    case ScreenAction::HeadphonesOff:
      switch (chosen) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:  // the output is not affected
          return Ask::Nothing;
        case OutputKind::Bluetooth:
          return Ask::SpeakerTakesOver;
      }
      return Ask::Nothing;
    case ScreenAction::Forget:
      switch (chosen) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:
          return Ask::ForgetOnly;
        case OutputKind::Bluetooth:
          return Ask::SpeakerTakesOver;
      }
      return Ask::ForgetOnly;
    case ScreenAction::ChooseSpeaker:
    case ScreenAction::ChooseBluetooth:
    case ScreenAction::ChooseUsbDac:
      return somethingPlays ? Ask::PlaybackPauses : Ask::Nothing;
    case ScreenAction::Search:
      return somethingPlays ? Ask::SearchPauses : Ask::Nothing;
    case ScreenAction::UsePick:
      return Ask::UseNow;
  }
  return Ask::Nothing;
}

// What an answer does. A "no" does nothing, except that "Keep speaker" ends the search.
enum class ScreenStep : uint8_t {
  None,
  ChooseSpeaker,
  ChooseBluetooth,
  ChooseUsbDac,
  HeadphonesOn,
  HeadphonesOff,
  Forget,
  Search,
  EndPairing
};

inline ScreenStep stepFor(const ScreenAction action, const bool yes) {
  if (!yes) return action == ScreenAction::UsePick ? ScreenStep::EndPairing : ScreenStep::None;
  switch (action) {
    case ScreenAction::ChooseSpeaker:
      return ScreenStep::ChooseSpeaker;
    case ScreenAction::ChooseBluetooth:
    case ScreenAction::UsePick:
      return ScreenStep::ChooseBluetooth;
    case ScreenAction::ChooseUsbDac:
      return ScreenStep::ChooseUsbDac;
    case ScreenAction::HeadphonesOn:
      return ScreenStep::HeadphonesOn;
    case ScreenAction::HeadphonesOff:
      return ScreenStep::HeadphonesOff;
    case ScreenAction::Forget:
      return ScreenStep::Forget;
    case ScreenAction::Search:
      return ScreenStep::Search;
  }
  return ScreenStep::None;
}

// After a pick: wait while it connects, then ask about the new headphones or end the search.
enum class AfterPick : uint8_t { Wait, AskUse, EndPairing, Done };

inline AfterPick afterPick(const LinkState state, const PairPhase phase, const OutputKind chosen,
                           const bool headphonesOn, const bool haveHeadset) {
  if (state != LinkState::Pairing) return AfterPick::Done;  // a restore or a request ended the pick
  if (phase == PairPhase::Picking) return AfterPick::Wait;
  // A failed pick keeps its text until the user acts or leaves; a new search starts over.
  if (phase != PairPhase::PickSaved) return AfterPick::Done;
  switch (chosen) {
    case OutputKind::Speaker:
    case OutputKind::UsbDac:
      break;
    case OutputKind::Bluetooth:  // the new headphones are the output already
      return AfterPick::EndPairing;
  }
  if (!headphonesOn || !haveHeadset) return AfterPick::EndPairing;
  return AfterPick::AskUse;
}

enum class ScreenRow : uint8_t { Output, Headphones, Pair, ConnectNow, TestSound, Forget };
// Why a row cannot act now; None: it can.
enum class RowBlock : uint8_t { None, NoBus, Busy, HeadphonesOff, NoHeadset, SpeakerChosen, Playing };

struct ScreenFacts {
  bool busOpen = false;
  OutputKind chosen = OutputKind::Speaker;
  bool switchOn = false;  // the Bluetooth Headphones switch
  bool haveHeadset = false;
  bool somethingPlays = false;  // a feature plays or waits for its output
  bool pairingBusy = false;     // a search, pick or restore runs
  bool linkBusy = false;        // OutputLink::busy(): also a request, a lease or a stream
  bool canPair = false;         // OutputPolicy::canPair()
};

inline RowBlock rowBlock(const ScreenRow row, const ScreenFacts& f) {
  switch (row) {
    case ScreenRow::Headphones:
    case ScreenRow::Forget:
      return f.pairingBusy ? RowBlock::Busy : RowBlock::None;
    case ScreenRow::Output:
      if (!f.busOpen) return RowBlock::NoBus;
      if (f.pairingBusy) return RowBlock::Busy;
      // With USB-C available the list always offers the speaker and USB-C.
      if constexpr (HAS_USB_DAC) return RowBlock::None;
      switch (f.chosen) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:
          if (!f.switchOn) return RowBlock::HeadphonesOff;
          if (!f.haveHeadset) return RowBlock::NoHeadset;
          return RowBlock::None;
        case OutputKind::Bluetooth:
          return RowBlock::None;
      }
      return RowBlock::None;
    case ScreenRow::Pair:
      if (!f.busOpen) return RowBlock::NoBus;
      if (!f.switchOn) return RowBlock::HeadphonesOff;
      return f.canPair ? RowBlock::None : RowBlock::Busy;
    case ScreenRow::ConnectNow:
      if (!f.busOpen) return RowBlock::NoBus;
      switch (f.chosen) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:
          return RowBlock::SpeakerChosen;
        case OutputKind::Bluetooth:
          break;
      }
      if (f.somethingPlays) return RowBlock::Playing;
      return f.linkBusy ? RowBlock::Busy : RowBlock::None;
    case ScreenRow::TestSound:
      if (!f.busOpen) return RowBlock::NoBus;
      if (f.somethingPlays) return RowBlock::Playing;
      switch (f.chosen) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:
          break;
        case OutputKind::Bluetooth:
          if (!f.haveHeadset) return RowBlock::NoHeadset;
          break;
      }
      return f.linkBusy ? RowBlock::Busy : RowBlock::None;
  }
  return RowBlock::None;
}

// Once per boot, with the speaker chosen and the bus not opened yet. Only when the headphones switch is On or
// headphones are saved: otherwise the bus stays closed. A link left by a reset just after Off or Forget then
// stays until a feature's next start, which sets speaker mode again.
inline bool restoreAtBoot(const OutputKind chosen, const LinkState state, const bool headphonesOn,
                          const bool haveHeadset) {
  switch (chosen) {
    case OutputKind::Speaker:
      return (headphonesOn || haveHeadset) && state == LinkState::Closed;
    case OutputKind::Bluetooth:
    case OutputKind::UsbDac:  // the port is never powered at boot
      return false;
  }
  return false;
}

// Before a sleep: the module may be in headset mode, linked or connecting, or in a mode unknown since a
// restart (a powered module keeps its mode across one).
inline bool parkBeforeSleep(const OutputKind driverOutput, const bool modeKnown, const bool headsetConnected,
                            const bool connecting) {
  bool driverInHeadsetMode = false;
  switch (driverOutput) {
    case OutputKind::Speaker:
    case OutputKind::UsbDac:  // the USB mode parks the module in speaker mode
      break;
    case OutputKind::Bluetooth:
      driverInHeadsetMode = true;
      break;
  }
  return driverInHeadsetMode || !modeKnown || headsetConnected || connecting;
}

enum class ParkStep : uint8_t { SelectSpeaker, RenewSpeaker };
// With the driver already on the speaker, selecting it sends nothing; renewing sends the speaker pair.
inline ParkStep parkStep(const OutputKind driverOutput) {
  switch (driverOutput) {
    case OutputKind::Speaker:
      return ParkStep::RenewSpeaker;
    case OutputKind::Bluetooth:
    case OutputKind::UsbDac:  // leaves USB mode
      return ParkStep::SelectSpeaker;
  }
  return ParkStep::RenewSpeaker;
}

}  // namespace audiocore
