#include <PaintGate.h>
#include <gtest/gtest.h>

using audiocore::PaintGate;
using audiocore::PaintVerdict;
using audiocore::READER_FREE_FLOOR;
using audiocore::READER_FREE_GATE;
using audiocore::READER_LARGEST_FLOOR;
using audiocore::READER_LARGEST_GATE;

namespace {

constexpr uint32_t RETRY = PaintGate::HOLD_RETRY_MS;

// Between the floor and the gate on both figures.
constexpr size_t LOW_FREE = READER_FREE_GATE - 1024;
constexpr size_t LOW_LARGEST = READER_LARGEST_GATE - 1024;
// Above the gate on both figures.
constexpr size_t OK_FREE = READER_FREE_GATE + 1;
constexpr size_t OK_LARGEST = READER_LARGEST_GATE + 1;

PaintVerdict underGate(PaintGate& gate, const uint32_t nowMs) { return gate.decide(nowMs, LOW_FREE, LOW_LARGEST); }

}  // namespace

TEST(PaintGateTest, AboveTheGatePaintsAndIsNotHeld) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, OK_FREE, OK_LARGEST), PaintVerdict::Paint);
  EXPECT_FALSE(gate.held());
}

TEST(PaintGateTest, ExactlyAtTheFreeGateHolds) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, READER_FREE_GATE, OK_LARGEST), PaintVerdict::Hold);
  EXPECT_TRUE(gate.held());
}

TEST(PaintGateTest, ExactlyAtTheLargestGateHolds) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, OK_FREE, READER_LARGEST_GATE), PaintVerdict::Hold);
  EXPECT_TRUE(gate.held());
}

TEST(PaintGateTest, UnderTheGateHoldsUntilTheRetryTimeThenCatchesUp) {
  PaintGate gate;
  EXPECT_EQ(underGate(gate, 10000), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, 10000 + RETRY - 1), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, 10000 + RETRY), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, CatchUpRepeatsUntilTheReaderReportsItAndThenWaitsAgain) {
  PaintGate gate;
  underGate(gate, 0);
  EXPECT_EQ(underGate(gate, RETRY), PaintVerdict::CatchUp);
  EXPECT_EQ(underGate(gate, RETRY + 500), PaintVerdict::CatchUp);  // not reported yet
  gate.caughtUp(RETRY + 1000);
  EXPECT_EQ(underGate(gate, RETRY + 1000 + RETRY - 1), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, RETRY + 1000 + RETRY), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, CatchUpsCountsTheReports) {
  PaintGate gate;
  EXPECT_EQ(gate.catchUps(), 0u);
  gate.caughtUp(RETRY);
  gate.caughtUp(2 * RETRY);
  EXPECT_EQ(gate.catchUps(), 2u);
}

TEST(PaintGateTest, UnderTheFreeFloorHoldsEvenAfterTheRetryTime) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, READER_FREE_FLOOR - 1, OK_LARGEST), PaintVerdict::Hold);
  EXPECT_EQ(gate.decide(10 * RETRY, READER_FREE_FLOOR - 1, OK_LARGEST), PaintVerdict::Hold);
}

TEST(PaintGateTest, UnderTheLargestFloorHoldsEvenAfterTheRetryTime) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, OK_FREE, READER_LARGEST_FLOOR - 1), PaintVerdict::Hold);
  EXPECT_EQ(gate.decide(10 * RETRY, OK_FREE, READER_LARGEST_FLOOR - 1), PaintVerdict::Hold);
}

TEST(PaintGateTest, ExactlyAtTheFloorsMayCatchUp) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, READER_FREE_FLOOR, READER_LARGEST_FLOOR), PaintVerdict::Hold);
  EXPECT_EQ(gate.decide(RETRY, READER_FREE_FLOOR, READER_LARGEST_FLOOR), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, ComingBackAboveTheFloorAfterTheWindowCatchesUpAtOnce) {
  PaintGate gate;
  EXPECT_EQ(gate.decide(0, READER_FREE_FLOOR - 1, OK_LARGEST), PaintVerdict::Hold);
  EXPECT_EQ(gate.decide(2 * RETRY, READER_FREE_FLOOR - 1, OK_LARGEST), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, 2 * RETRY + 50), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, GoingBackAboveTheGateEndsTheHoldAndANewHoldStartsAFreshWindow) {
  PaintGate gate;
  underGate(gate, 0);
  EXPECT_EQ(gate.decide(RETRY - 1, OK_FREE, OK_LARGEST), PaintVerdict::Paint);
  EXPECT_FALSE(gate.held());
  EXPECT_EQ(underGate(gate, RETRY), PaintVerdict::Hold);  // the old window would have ended here
  EXPECT_TRUE(gate.held());
  EXPECT_EQ(underGate(gate, 2 * RETRY - 1), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, 2 * RETRY), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, TheWindowSurvivesTheMillisWrap) {
  PaintGate gate;
  const uint32_t start = 0xFFFFF000u;  // 4,096 ms before the wrap
  EXPECT_EQ(underGate(gate, start), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, start + RETRY - 1), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, start + RETRY), PaintVerdict::CatchUp);  // past the wrap
  gate.caughtUp(start + RETRY);
  EXPECT_EQ(underGate(gate, start + 2 * RETRY - 1), PaintVerdict::Hold);
  EXPECT_EQ(underGate(gate, start + 2 * RETRY), PaintVerdict::CatchUp);
}

TEST(PaintGateTest, ClearForgetsTheHoldAndTheCount) {
  PaintGate gate;
  underGate(gate, 0);
  gate.caughtUp(RETRY);
  gate.clear();
  EXPECT_FALSE(gate.held());
  EXPECT_EQ(gate.catchUps(), 0u);
  EXPECT_EQ(underGate(gate, 10 * RETRY), PaintVerdict::Hold);  // a fresh window, not the old one
}
