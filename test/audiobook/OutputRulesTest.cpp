// The Audio Output screen's questions and row reasons, the output icon, the boot restore and the sleep
// park, as pure functions of their inputs.
#include <OutputRules.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>
#include <ostream>

namespace audiocore {

// Readable values in failure messages.
void PrintTo(const OutputBadge b, std::ostream* os) {
  switch (b) {
    case OutputBadge::Speaker:
      *os << "Speaker";
      return;
    case OutputBadge::SpeakerWorking:
      *os << "SpeakerWorking";
      return;
    case OutputBadge::Headphones:
      *os << "Headphones";
      return;
    case OutputBadge::HeadphonesLinked:
      *os << "HeadphonesLinked";
      return;
    case OutputBadge::HeadphonesWorking:
      *os << "HeadphonesWorking";
      return;
    case OutputBadge::UsbDac:
      *os << "UsbDac";
      return;
    case OutputBadge::UsbDacWorking:
      *os << "UsbDacWorking";
      return;
  }
  *os << "?";
}

void PrintTo(const Ask a, std::ostream* os) {
  switch (a) {
    case Ask::Nothing:
      *os << "Nothing";
      return;
    case Ask::SpeakerTakesOver:
      *os << "SpeakerTakesOver";
      return;
    case Ask::ForgetOnly:
      *os << "ForgetOnly";
      return;
    case Ask::PlaybackPauses:
      *os << "PlaybackPauses";
      return;
    case Ask::SearchPauses:
      *os << "SearchPauses";
      return;
    case Ask::UseNow:
      *os << "UseNow";
      return;
  }
  *os << "?";
}

void PrintTo(const ScreenStep s, std::ostream* os) {
  switch (s) {
    case ScreenStep::None:
      *os << "None";
      return;
    case ScreenStep::ChooseSpeaker:
      *os << "ChooseSpeaker";
      return;
    case ScreenStep::ChooseBluetooth:
      *os << "ChooseBluetooth";
      return;
    case ScreenStep::ChooseUsbDac:
      *os << "ChooseUsbDac";
      return;
    case ScreenStep::HeadphonesOn:
      *os << "HeadphonesOn";
      return;
    case ScreenStep::HeadphonesOff:
      *os << "HeadphonesOff";
      return;
    case ScreenStep::Forget:
      *os << "Forget";
      return;
    case ScreenStep::Search:
      *os << "Search";
      return;
    case ScreenStep::EndPairing:
      *os << "EndPairing";
      return;
  }
  *os << "?";
}

void PrintTo(const AfterPick a, std::ostream* os) {
  switch (a) {
    case AfterPick::Wait:
      *os << "Wait";
      return;
    case AfterPick::AskUse:
      *os << "AskUse";
      return;
    case AfterPick::EndPairing:
      *os << "EndPairing";
      return;
    case AfterPick::Done:
      *os << "Done";
      return;
  }
  *os << "?";
}

void PrintTo(const RowBlock b, std::ostream* os) {
  switch (b) {
    case RowBlock::None:
      *os << "None";
      return;
    case RowBlock::NoBus:
      *os << "NoBus";
      return;
    case RowBlock::Busy:
      *os << "Busy";
      return;
    case RowBlock::HeadphonesOff:
      *os << "HeadphonesOff";
      return;
    case RowBlock::NoHeadset:
      *os << "NoHeadset";
      return;
    case RowBlock::SpeakerChosen:
      *os << "SpeakerChosen";
      return;
    case RowBlock::Playing:
      *os << "Playing";
      return;
  }
  *os << "?";
}

void PrintTo(const ParkStep s, std::ostream* os) {
  *os << (s == ParkStep::SelectSpeaker ? "SelectSpeaker" : s == ParkStep::RenewSpeaker ? "RenewSpeaker" : "?");
}

}  // namespace audiocore

namespace {

using audiocore::AfterPick;
using audiocore::Ask;
using audiocore::HAS_USB_DAC;
using audiocore::LinkState;
using audiocore::OutputBadge;
using audiocore::OutputKind;
using audiocore::PairPhase;
using audiocore::ParkStep;
using audiocore::RowBlock;
using audiocore::ScreenAction;
using audiocore::ScreenFacts;
using audiocore::ScreenRow;
using audiocore::ScreenStep;

// OutputRulesNoUsbTest builds this file without the USB-C output.
#if defined(ECHOPOINT_USB_DAC)
constexpr OutputKind OUTPUTS[] = {OutputKind::Speaker, OutputKind::Bluetooth, OutputKind::UsbDac};
#else
constexpr OutputKind OUTPUTS[] = {OutputKind::Speaker, OutputKind::Bluetooth};
#endif
constexpr bool BOTH[] = {false, true};
constexpr ScreenAction ACTIONS[] = {
    ScreenAction::ChooseSpeaker, ScreenAction::ChooseBluetooth, ScreenAction::ChooseUsbDac, ScreenAction::HeadphonesOn,
    ScreenAction::HeadphonesOff, ScreenAction::Forget,          ScreenAction::Search,       ScreenAction::UsePick};
constexpr LinkState STATES[] = {LinkState::Closed,     LinkState::Idle,   LinkState::WaitGap,  LinkState::Switching,
                                LinkState::Connecting, LinkState::Linked, LinkState::Checking, LinkState::Ready,
                                LinkState::Lost,       LinkState::Failed, LinkState::Pairing,  LinkState::Restoring};

const char* outputName(const OutputKind o) {
  switch (o) {
    case OutputKind::Speaker:
      return "Speaker";
    case OutputKind::Bluetooth:
      return "Bluetooth";
    case OutputKind::UsbDac:
      return "UsbDac";
  }
  return "?";
}

// A screen where every row can act: bus open, the switch On, a headset saved, nothing running.
ScreenFacts allClear(const OutputKind chosen) {
  ScreenFacts f;
  f.busOpen = true;
  f.chosen = chosen;
  f.switchOn = true;
  f.haveHeadset = true;
  f.somethingPlays = false;
  f.pairingBusy = false;
  f.linkBusy = false;
  f.canPair = true;
  return f;
}

TEST(OutputRulesTest, SpeakerBadgeIgnoresLink) {
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Speaker, false, true), OutputBadge::Speaker);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Speaker, false, false), OutputBadge::Speaker);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Speaker, true, true), OutputBadge::SpeakerWorking);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Speaker, true, false), OutputBadge::SpeakerWorking);
}

TEST(OutputRulesTest, WorkingBeforeLinked) {
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Bluetooth, true, true), OutputBadge::HeadphonesWorking);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Bluetooth, true, false), OutputBadge::HeadphonesWorking);
}

TEST(OutputRulesTest, LinkedGetsDot) {
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Bluetooth, false, true), OutputBadge::HeadphonesLinked);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::Bluetooth, false, false), OutputBadge::Headphones);
}

TEST(OutputRulesTest, FeatureCheckKeepsIcon) {
  EXPECT_FALSE(audiocore::badgeWorking(LinkState::Checking, true, false, false));
  EXPECT_TRUE(audiocore::badgeWorking(LinkState::Switching, true, false, false));
  EXPECT_TRUE(audiocore::badgeWorking(LinkState::Checking, true, true, false));
  EXPECT_TRUE(audiocore::badgeWorking(LinkState::Idle, false, false, true));
  // A feature's request shows work only while it switches modes or connects; a user request always.
  for (const LinkState s : STATES) {
    const auto i = static_cast<unsigned>(s);
    EXPECT_EQ(audiocore::badgeWorking(s, true, false, false), s < LinkState::Checking) << "state " << i;
    EXPECT_TRUE(audiocore::badgeWorking(s, true, true, false)) << "state " << i;
    EXPECT_FALSE(audiocore::badgeWorking(s, false, false, false)) << "state " << i;
    EXPECT_FALSE(audiocore::badgeWorking(s, false, true, false)) << "state " << i;
    EXPECT_TRUE(audiocore::badgeWorking(s, false, false, true)) << "state " << i;
  }
}

TEST(OutputRulesTest, OffAtBluetoothAsksWhenIdle) {
  EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOff, OutputKind::Bluetooth, false), Ask::SpeakerTakesOver);
}

TEST(OutputRulesTest, OneQuestionForOffWhilePlaying) {
  EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOff, OutputKind::Bluetooth, true), Ask::SpeakerTakesOver);
}

TEST(OutputRulesTest, OffAtSpeakerDoesNotAsk) {
  EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOff, OutputKind::Speaker, true), Ask::Nothing);
  EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOff, OutputKind::Speaker, false), Ask::Nothing);
}

TEST(OutputRulesTest, ForgetAlwaysAsks) {
  for (const bool plays : BOTH) {
    EXPECT_EQ(audiocore::askBefore(ScreenAction::Forget, OutputKind::Bluetooth, plays), Ask::SpeakerTakesOver)
        << "playing " << plays;
    EXPECT_EQ(audiocore::askBefore(ScreenAction::Forget, OutputKind::Speaker, plays), Ask::ForgetOnly)
        << "playing " << plays;
  }
}

TEST(OutputRulesTest, OnNeverAsks) {
  for (const OutputKind chosen : OUTPUTS) {
    for (const bool plays : BOTH) {
      EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOn, chosen, plays), Ask::Nothing)
          << outputName(chosen) << ", playing " << plays;
    }
  }
}

TEST(OutputRulesTest, ChangeAndSearchAskOnlyWhilePlaying) {
  for (const OutputKind chosen : OUTPUTS) {
    for (const ScreenAction change :
         {ScreenAction::ChooseSpeaker, ScreenAction::ChooseBluetooth, ScreenAction::ChooseUsbDac}) {
      EXPECT_EQ(audiocore::askBefore(change, chosen, true), Ask::PlaybackPauses) << outputName(chosen);
      EXPECT_EQ(audiocore::askBefore(change, chosen, false), Ask::Nothing) << outputName(chosen);
    }
    EXPECT_EQ(audiocore::askBefore(ScreenAction::Search, chosen, true), Ask::SearchPauses) << outputName(chosen);
    EXPECT_EQ(audiocore::askBefore(ScreenAction::Search, chosen, false), Ask::Nothing) << outputName(chosen);
  }
}

TEST(OutputRulesTest, UsePickAlwaysAsks) {
  for (const OutputKind chosen : OUTPUTS) {
    for (const bool plays : BOTH) {
      EXPECT_EQ(audiocore::askBefore(ScreenAction::UsePick, chosen, plays), Ask::UseNow)
          << outputName(chosen) << ", playing " << plays;
    }
  }
}

TEST(OutputRulesTest, CancelDoesNothingButKeepSpeaker) {
  for (const ScreenAction a : ACTIONS) {
    const ScreenStep expected = a == ScreenAction::UsePick ? ScreenStep::EndPairing : ScreenStep::None;
    EXPECT_EQ(audiocore::stepFor(a, false), expected) << "action " << static_cast<unsigned>(a);
  }
}

TEST(OutputRulesTest, YesMapsToItsStep) {
  EXPECT_EQ(audiocore::stepFor(ScreenAction::ChooseSpeaker, true), ScreenStep::ChooseSpeaker);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::ChooseBluetooth, true), ScreenStep::ChooseBluetooth);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::ChooseUsbDac, true), ScreenStep::ChooseUsbDac);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::HeadphonesOn, true), ScreenStep::HeadphonesOn);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::HeadphonesOff, true), ScreenStep::HeadphonesOff);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::Forget, true), ScreenStep::Forget);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::Search, true), ScreenStep::Search);
  EXPECT_EQ(audiocore::stepFor(ScreenAction::UsePick, true), ScreenStep::ChooseBluetooth);
}

TEST(OutputRulesTest, AfterPickTable) {
  constexpr OutputKind SPEAKER = OutputKind::Speaker;
  constexpr OutputKind BLUETOOTH = OutputKind::Bluetooth;
  // Unless a row says otherwise: Pairing, Speaker chosen, the switch On, a headset saved.
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::Picking, SPEAKER, true, true), AfterPick::Wait);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, SPEAKER, true, true), AfterPick::AskUse);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, BLUETOOTH, true, true),
            AfterPick::EndPairing);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, SPEAKER, true, false),
            AfterPick::EndPairing);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, SPEAKER, false, true),
            AfterPick::EndPairing);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickFailed, SPEAKER, true, true), AfterPick::Done);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::ScanDone, SPEAKER, true, true), AfterPick::Done);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::Scanning, SPEAKER, true, true), AfterPick::Done);
  EXPECT_EQ(audiocore::afterPick(LinkState::Restoring, PairPhase::PickSaved, SPEAKER, true, true), AfterPick::Done);
  EXPECT_EQ(audiocore::afterPick(LinkState::Restoring, PairPhase::Picking, SPEAKER, true, true), AfterPick::Done);
}

TEST(OutputRulesTest, RowReasons) {
  ScreenFacts f;

  // Output.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, allClear(OutputKind::Speaker)), RowBlock::None);
  f = allClear(OutputKind::Speaker);
  f.busOpen = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::NoBus);
  f = allClear(OutputKind::Speaker);
  f.pairingBusy = true;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::Busy);
  f = allClear(OutputKind::Speaker);
  f.switchOn = false;
  // With USB-C the list still offers the speaker and USB-C; without it the row is blocked.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), HAS_USB_DAC ? RowBlock::None : RowBlock::HeadphonesOff);
  f = allClear(OutputKind::Speaker);
  f.haveHeadset = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), HAS_USB_DAC ? RowBlock::None : RowBlock::NoHeadset);
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, allClear(OutputKind::Bluetooth)), RowBlock::None);
  f = allClear(OutputKind::Bluetooth);
  f.haveHeadset = false;  // Bluetooth chosen with none saved: the speaker can still be chosen
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::None);

  // Pair.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Pair, allClear(OutputKind::Speaker)), RowBlock::None);
  f = allClear(OutputKind::Speaker);
  f.busOpen = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Pair, f), RowBlock::NoBus);
  for (const bool canPair : BOTH) {
    f = allClear(OutputKind::Speaker);
    f.switchOn = false;
    f.canPair = canPair;
    EXPECT_EQ(audiocore::rowBlock(ScreenRow::Pair, f), RowBlock::HeadphonesOff) << "canPair " << canPair;
  }
  f = allClear(OutputKind::Speaker);
  f.canPair = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Pair, f), RowBlock::Busy);

  // Connect Now.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, allClear(OutputKind::Bluetooth)), RowBlock::None);
  f = allClear(OutputKind::Bluetooth);
  f.busOpen = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, f), RowBlock::NoBus);
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, allClear(OutputKind::Speaker)), RowBlock::SpeakerChosen);
  for (const bool linkBusy : BOTH) {
    // Not busy: a Read Aloud drain gap, where the link reports idle while the session plays.
    f = allClear(OutputKind::Bluetooth);
    f.somethingPlays = true;
    f.linkBusy = linkBusy;
    EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, f), RowBlock::Playing) << "linkBusy " << linkBusy;
  }
  f = allClear(OutputKind::Bluetooth);
  f.linkBusy = true;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, f), RowBlock::Busy);

  // Test Sound.
  for (const OutputKind chosen : OUTPUTS) {
    EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, allClear(chosen)), RowBlock::None) << outputName(chosen);
    f = allClear(chosen);
    f.busOpen = false;
    EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::NoBus) << outputName(chosen);
    for (const bool linkBusy : BOTH) {
      f = allClear(chosen);
      f.somethingPlays = true;
      f.linkBusy = linkBusy;
      EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::Playing)
          << outputName(chosen) << ", linkBusy " << linkBusy;
    }
    f = allClear(chosen);
    f.linkBusy = true;
    EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::Busy) << outputName(chosen);
  }
  f = allClear(OutputKind::Bluetooth);
  f.haveHeadset = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::NoHeadset);
  f = allClear(OutputKind::Speaker);
  f.haveHeadset = false;  // the speaker needs no headset
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::None);

  // The switch and Forget: blocked only while a search, pick or restore runs.
  for (const ScreenRow row : {ScreenRow::Headphones, ScreenRow::Forget}) {
    for (const OutputKind chosen : OUTPUTS) {
      f = allClear(chosen);
      EXPECT_EQ(audiocore::rowBlock(row, f), RowBlock::None) << outputName(chosen);
      f.pairingBusy = true;
      EXPECT_EQ(audiocore::rowBlock(row, f), RowBlock::Busy) << outputName(chosen);
    }
  }
}

TEST(OutputRulesTest, RestoreAtBootOnce) {
  EXPECT_TRUE(audiocore::restoreAtBoot(OutputKind::Speaker, LinkState::Closed, true, false));
  EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::Bluetooth, LinkState::Closed, true, false));
  EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::Speaker, LinkState::Idle, true, false));
  EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::Speaker, LinkState::Restoring, true, false));
  for (const LinkState s : STATES) {
    const auto i = static_cast<unsigned>(s);
    EXPECT_EQ(audiocore::restoreAtBoot(OutputKind::Speaker, s, true, false), s == LinkState::Closed) << "state " << i;
    EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::Bluetooth, s, true, false)) << "state " << i;
  }
}

TEST(OutputRulesTest, RestoreAtBootOnlyAfterHeadphonesWereUsed) {
  // Headphones saved with the switch Off: a link may survive, so the speaker is set.
  EXPECT_TRUE(audiocore::restoreAtBoot(OutputKind::Speaker, LinkState::Closed, false, true));
  // Switch Off and no headphones saved: the bus stays closed.
  EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::Speaker, LinkState::Closed, false, false));
  for (const LinkState s : STATES) {
    const auto i = static_cast<unsigned>(s);
    for (const OutputKind chosen : {OutputKind::Speaker, OutputKind::Bluetooth}) {
      EXPECT_FALSE(audiocore::restoreAtBoot(chosen, s, false, false)) << outputName(chosen) << ", state " << i;
    }
  }
}

TEST(OutputRulesTest, ParkDecision) {
  // Speaker driver, mode known, no link, not connecting: nothing to park.
  EXPECT_FALSE(audiocore::parkBeforeSleep(OutputKind::Speaker, true, false, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::Bluetooth, true, false, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::Speaker, false, false, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::Speaker, true, true, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::Speaker, true, false, true));
}

TEST(OutputRulesTest, ParkStepRenewsOnSpeaker) {
  EXPECT_EQ(audiocore::parkStep(OutputKind::Speaker), ParkStep::RenewSpeaker);
  EXPECT_EQ(audiocore::parkStep(OutputKind::Bluetooth), ParkStep::SelectSpeaker);
}

#if defined(ECHOPOINT_USB_DAC)

TEST(OutputRulesTest, UsbBadge) {
  EXPECT_EQ(audiocore::outputBadge(OutputKind::UsbDac, false, false), OutputBadge::UsbDac);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::UsbDac, false, true), OutputBadge::UsbDac);  // no link dot
  EXPECT_EQ(audiocore::outputBadge(OutputKind::UsbDac, true, false), OutputBadge::UsbDacWorking);
  EXPECT_EQ(audiocore::outputBadge(OutputKind::UsbDac, true, true), OutputBadge::UsbDacWorking);
}

TEST(OutputRulesTest, UsbAsks) {
  for (const bool plays : BOTH) {
    EXPECT_EQ(audiocore::askBefore(ScreenAction::ChooseUsbDac, OutputKind::Speaker, plays),
              plays ? Ask::PlaybackPauses : Ask::Nothing);
    // The output is not affected by the headphones switch or a forgotten headset.
    EXPECT_EQ(audiocore::askBefore(ScreenAction::HeadphonesOff, OutputKind::UsbDac, plays), Ask::Nothing);
    EXPECT_EQ(audiocore::askBefore(ScreenAction::Forget, OutputKind::UsbDac, plays), Ask::ForgetOnly);
  }
}

TEST(OutputRulesTest, UsbAfterPickBehavesLikeSpeaker) {
  constexpr OutputKind USB = OutputKind::UsbDac;
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, USB, true, true), AfterPick::AskUse);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, USB, false, true), AfterPick::EndPairing);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::PickSaved, USB, true, false), AfterPick::EndPairing);
  EXPECT_EQ(audiocore::afterPick(LinkState::Pairing, PairPhase::Picking, USB, true, true), AfterPick::Wait);
}

TEST(OutputRulesTest, UsbRows) {
  constexpr OutputKind USB = OutputKind::UsbDac;
  ScreenFacts f = allClear(USB);
  // Output: only the bus and a running search block it.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::None);
  f.switchOn = false;
  f.haveHeadset = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::None);
  f.busOpen = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::NoBus);
  f = allClear(USB);
  f.pairingBusy = true;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::Output, f), RowBlock::Busy);

  // Test Sound needs no headset.
  f = allClear(USB);
  f.haveHeadset = false;
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::TestSound, f), RowBlock::None);

  // Connect Now is for Bluetooth only.
  EXPECT_EQ(audiocore::rowBlock(ScreenRow::ConnectNow, allClear(USB)), RowBlock::SpeakerChosen);
}

TEST(OutputRulesTest, UsbIsNeverRestoredAtBoot) {
  for (const LinkState s : STATES) {
    for (const bool on : BOTH) {
      for (const bool saved : BOTH) {
        EXPECT_FALSE(audiocore::restoreAtBoot(OutputKind::UsbDac, s, on, saved));
      }
    }
  }
}

TEST(OutputRulesTest, UsbParksLikeTheSpeakerAndLeavesUsbMode) {
  EXPECT_FALSE(audiocore::parkBeforeSleep(OutputKind::UsbDac, true, false, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::UsbDac, false, false, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::UsbDac, true, true, false));
  EXPECT_TRUE(audiocore::parkBeforeSleep(OutputKind::UsbDac, true, false, true));
  EXPECT_EQ(audiocore::parkStep(OutputKind::UsbDac), ParkStep::SelectSpeaker);
}

#endif  // ECHOPOINT_USB_DAC

#if defined(ECHOPOINT_USB_DAC)

TEST(OutputRulesTest, UsbReserveIsTheSessionCostLessTheFreedChannel) {
  constexpr audiocore::UsbSessionCost COST{26000, 9000};
  constexpr uint32_t CHANNEL = 11520;
  const auto none = audiocore::usbSessionReserve(OutputKind::UsbDac, false, COST, false, CHANNEL);
  EXPECT_EQ(none.internalBytes, 26000u);
  EXPECT_EQ(none.dmaBytes, 9000u);
  // The channel's DMA ring is internal RAM too: both figures drop by its size.
  const auto freed = audiocore::usbSessionReserve(OutputKind::UsbDac, false, COST, true, CHANNEL);
  EXPECT_EQ(freed.internalBytes, 26000u - CHANNEL);
  EXPECT_EQ(freed.dmaBytes, 0u);  // 9000 < 11520: never negative
}

#else

TEST(OutputRulesTest, UsbReserveIsZeroInBuildsWithoutTheOutput) {
  const auto r = audiocore::usbSessionReserve(OutputKind::UsbDac, false, {26000, 9000}, false, 11520);
  EXPECT_EQ(r.internalBytes, 0u);
  EXPECT_EQ(r.dmaBytes, 0u);
}

#endif  // ECHOPOINT_USB_DAC

TEST(OutputRulesTest, UsbReserveIsZeroWithoutAnUnstartedUsbSession) {
  constexpr audiocore::UsbSessionCost COST{26000, 9000};
  for (const bool channel : {false, true}) {
    EXPECT_EQ(audiocore::usbSessionReserve(OutputKind::UsbDac, true, COST, channel, 11520).internalBytes, 0u);
    EXPECT_EQ(audiocore::usbSessionReserve(OutputKind::Speaker, false, COST, channel, 11520).internalBytes, 0u);
    EXPECT_EQ(audiocore::usbSessionReserve(OutputKind::Bluetooth, false, COST, channel, 11520).dmaBytes, 0u);
  }
}

#if defined(ECHOPOINT_USB_DAC)

TEST(OutputRulesTest, UsbIdleStepEndsWhatNothingUses) {
  using audiocore::UsbIdleStep;
  using audiocore::UsbStage;
  constexpr uint32_t T = 100000;
  const auto step = [](UsbStage stage, OutputKind chosen, bool streaming, bool working, bool ready, uint32_t last,
                       uint32_t now) {
    return audiocore::usbIdleStep(stage, chosen, streaming, working, ready, last, now).step;
  };
  // Off and Failed: nothing to stop, whatever is chosen.
  for (const UsbStage s : {UsbStage::Off, UsbStage::Failed}) {
    EXPECT_EQ(step(s, OutputKind::Speaker, false, false, false, 0, T), UsbIdleStep::None);
    EXPECT_EQ(step(s, OutputKind::UsbDac, false, false, false, 0, T), UsbIdleStep::None);
  }
  // Another output chosen: at once, in any live stage, unless a stream still runs.
  for (const UsbStage s : {UsbStage::Starting, UsbStage::Waiting, UsbStage::Streaming}) {
    EXPECT_EQ(step(s, OutputKind::Speaker, false, true, false, T, T), UsbIdleStep::StopNotChosen);
    EXPECT_EQ(step(s, OutputKind::Bluetooth, false, false, false, T, T), UsbIdleStep::StopNotChosen);
  }
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::Speaker, true, false, false, T, T), UsbIdleStep::None);
  // Starting or Waiting: kept while a request waits, stopped once none does (not found, cancelled).
  for (const UsbStage s : {UsbStage::Starting, UsbStage::Waiting}) {
    EXPECT_EQ(step(s, OutputKind::UsbDac, false, true, false, 0, T), UsbIdleStep::None);
    EXPECT_EQ(step(s, OutputKind::UsbDac, false, false, false, 0, T), UsbIdleStep::StopUnused);
  }
  // Streaming: the 30 s rule, restarted by a stream, a request, or a request becoming Ready.
  constexpr uint32_t IDLE = audiocore::USB_IDLE_MS;
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::UsbDac, false, false, false, T, T + IDLE - 1), UsbIdleStep::None);
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::UsbDac, false, false, false, T, T + IDLE), UsbIdleStep::StopIdle);
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::UsbDac, true, false, false, T, T + 10 * IDLE), UsbIdleStep::None);
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::UsbDac, false, true, false, T, T + 10 * IDLE), UsbIdleStep::None);
  EXPECT_EQ(step(UsbStage::Streaming, OutputKind::UsbDac, false, false, true, T, T + 10 * IDLE), UsbIdleStep::None);
}

TEST(OutputRulesTest, UsbIdleStepKeepsTheActivityTime) {
  using audiocore::UsbStage;
  constexpr uint32_t T = 100000;
  const auto active = [](UsbStage stage, bool streaming, bool working, bool ready, uint32_t last, uint32_t now) {
    return audiocore::usbIdleStep(stage, OutputKind::UsbDac, streaming, working, ready, last, now).activeMs;
  };
  EXPECT_EQ(active(UsbStage::Streaming, true, false, false, T, T + 5), T + 5);
  EXPECT_EQ(active(UsbStage::Streaming, false, true, false, T, T + 5), T + 5);
  EXPECT_EQ(active(UsbStage::Streaming, false, false, true, T, T + 5), T + 5);
  EXPECT_EQ(active(UsbStage::Streaming, false, false, false, T, T + 5), T);  // a paused book is no activity
  EXPECT_EQ(active(UsbStage::Off, false, false, false, T, T + 5), T + 5);    // nothing to time
}

#else

TEST(OutputRulesTest, UsbIdleStepDoesNothingInBuildsWithoutTheOutput) {
  using audiocore::UsbStage;
  for (const UsbStage s : {UsbStage::Starting, UsbStage::Waiting, UsbStage::Streaming}) {
    EXPECT_EQ(audiocore::usbIdleStep(s, OutputKind::Speaker, false, false, false, 0, 1000000).step,
              audiocore::UsbIdleStep::None);
  }
}

#endif  // ECHOPOINT_USB_DAC

TEST(OutputRulesTest, UsbIdleExpiresAtExactlyThirtySeconds) {
  using audiocore::usbIdleExpired;
  constexpr uint32_t END = 1000000;
  EXPECT_EQ(audiocore::USB_IDLE_MS, 30000u);
  EXPECT_FALSE(usbIdleExpired(false, END, END));
  EXPECT_FALSE(usbIdleExpired(false, END, END + audiocore::USB_IDLE_MS - 1));
  EXPECT_TRUE(usbIdleExpired(false, END, END + audiocore::USB_IDLE_MS));
  EXPECT_TRUE(usbIdleExpired(false, END, END + audiocore::USB_IDLE_MS + 1));
  // A running stream never idles out.
  EXPECT_FALSE(usbIdleExpired(true, END, END + 10 * audiocore::USB_IDLE_MS));
}

TEST(OutputRulesTest, UsbIdleSurvivesTheClockWrapping) {
  using audiocore::usbIdleExpired;
  constexpr uint32_t END = 0xFFFFFFFFu - 10000u;           // 10 s before the counter wraps
  EXPECT_FALSE(usbIdleExpired(false, END, END + 20000u));  // 20 s later, wrapped past zero
  EXPECT_FALSE(usbIdleExpired(false, END, END + 29999u));
  EXPECT_TRUE(usbIdleExpired(false, END, END + 30000u));
  EXPECT_TRUE(usbIdleExpired(false, END, END + 40000u));
  // A stream that ended after `now` in counter terms is not idle yet.
  EXPECT_FALSE(usbIdleExpired(false, 5u, 0xFFFFFFF0u));
}

}  // namespace
