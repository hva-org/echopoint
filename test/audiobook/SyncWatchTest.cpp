#include <NarrationMemory.h>
#include <SyncWatch.h>
#include <gtest/gtest.h>

using audiocore::SyncHold;
using audiocore::SyncVerdict;
using audiocore::SyncWatch;

namespace {

constexpr uint32_t PASS_MS = 50;  // the reader's loop runs about this often

SyncHold gateHold(const size_t freeBytes, const size_t largestBytes) {
  return audiocore::readerGateHold(freeBytes, largestBytes);
}

// Feeds passes from `from` up to and including `to`; returns how many gave `verdict`.
int runFor(const SyncVerdict verdict, SyncWatch& watch, const uint32_t from, const uint32_t to, const SyncHold hold,
           const bool owed = true, const bool exempt = false) {
  int count = 0;
  for (uint32_t t = from; t - from <= to - from; t += PASS_MS) count += watch.feed(t, hold, owed, exempt) == verdict;
  return count;
}

// Memory pauses.
int run(SyncWatch& watch, const uint32_t from, const uint32_t to, const SyncHold hold, const bool owed = true,
        const bool exempt = false) {
  return runFor(SyncVerdict::LowMemory, watch, from, to, hold, owed, exempt);
}

int stalls(SyncWatch& watch, const uint32_t from, const uint32_t to, const SyncHold hold, const bool owed = true,
           const bool exempt = false) {
  return runFor(SyncVerdict::Stalled, watch, from, to, hold, owed, exempt);
}

}  // namespace

// E-Ink 4 Plus Read Along figures (2026-12-06): playing at 35,792 B free, 22,516 B largest, with a dip to 28,024 B
// during a page refresh. Above the gate, nothing pauses for memory.
TEST(SyncWatchTest, TheLoggedNarrationNeverPausesForMemory) {
  SyncWatch watch;
  int pauses = run(watch, 0, 60000, gateHold(35792, 22516));
  pauses += run(watch, 60050, 61000, gateHold(28024, 22516));
  pauses += run(watch, 61050, 120000, gateHold(35792, 22516));
  EXPECT_EQ(pauses, 0);
}

TEST(SyncWatchTest, FiveSecondsHeldForMemoryPausesOnce) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4950, gateHold(21 * 1024, 20 * 1024)), 0);
  EXPECT_EQ(watch.feed(5000, SyncHold::LowFree, true, false), SyncVerdict::LowMemory);
  EXPECT_EQ(run(watch, 5050, 20000, SyncHold::LowFree), 0);  // once per hold
  EXPECT_EQ(watch.memoryPauses(), 1u);
}

TEST(SyncWatchTest, ALowLargestBlockCountsAsAMemoryHold) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 5000, gateHold(40 * 1024, 15 * 1024)), 1);
}

TEST(SyncWatchTest, ARenderStopsTheCountWithoutStartingItAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 3000, SyncHold::LowFree), 0);        // 3.0 s counted
  EXPECT_EQ(run(watch, 3050, 5000, SyncHold::RenderBusy), 0);  // not counted
  EXPECT_EQ(run(watch, 5050, 7000, SyncHold::LowFree), 0);     // 1.95 s more: 4.95 s
  EXPECT_EQ(watch.feed(7050, SyncHold::LowFree, true, false), SyncVerdict::LowMemory);
}

TEST(SyncWatchTest, NothingOwedNeverPauses) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 60000, SyncHold::LowFree, /*owed=*/false), 0);
}

TEST(SyncWatchTest, ExemptPassesNeverPause) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 60000, SyncHold::LowFree, /*owed=*/true, /*exempt=*/true), 0);
}

TEST(SyncWatchTest, AnyOtherPassStartsTheCountAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4000, SyncHold::LowFree), 0);
  EXPECT_EQ(watch.feed(4050, SyncHold::None, true, false), SyncVerdict::None);
  EXPECT_EQ(run(watch, 4100, 9000, SyncHold::LowFree), 0);  // 4.9 s since the count started again
  EXPECT_EQ(watch.feed(9100, SyncHold::LowFree, true, false), SyncVerdict::LowMemory);

  SyncWatch input;
  EXPECT_EQ(run(input, 0, 4000, SyncHold::LowFree), 0);
  EXPECT_EQ(input.feed(4050, SyncHold::InputHeld, true, false), SyncVerdict::None);
  EXPECT_EQ(run(input, 4100, 9000, SyncHold::LowFree), 0);
}

TEST(SyncWatchTest, AGapBetweenPassesStartsTheCountAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4000, SyncHold::LowFree), 0);
  // A message over the page for 2 s: no passes.
  EXPECT_EQ(run(watch, 6000, 10900, SyncHold::LowFree), 0);
  EXPECT_EQ(watch.feed(11000, SyncHold::LowFree, true, false), SyncVerdict::LowMemory);
}

TEST(SyncWatchTest, AHoldAcrossTheMillisWrapPauses) {
  SyncWatch watch;
  const uint32_t start = 0xFFFFF000u;  // 4,096 ms before the wrap
  EXPECT_EQ(run(watch, start, start + 4950, SyncHold::LowFree), 0);
  EXPECT_EQ(watch.feed(start + 5000, SyncHold::LowFree, true, false), SyncVerdict::LowMemory);
}

TEST(SyncWatchTest, ANewHoldCanPauseAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 5000, SyncHold::LowFree), 1);
  // The pause makes the session exempt; after a resume, the hold goes on.
  EXPECT_EQ(run(watch, 5050, 8000, SyncHold::LowFree, true, /*exempt=*/true), 0);
  EXPECT_EQ(run(watch, 8050, 13050, SyncHold::LowFree), 1);
  EXPECT_EQ(watch.memoryPauses(), 2u);
}

TEST(SyncWatchTest, TheSummaryCountsRunsAndTheLongest) {
  SyncWatch watch;
  run(watch, 0, 1000, SyncHold::None, false);
  run(watch, 1050, 2000, SyncHold::LowFree);  // run of 950 ms, then None
  run(watch, 2050, 3000, SyncHold::None, false);
  run(watch, 3050, 6050, SyncHold::LowFree);  // run of 3,000 ms
  run(watch, 6100, 6500, SyncHold::RenderBusy);
  run(watch, 6550, 7000, SyncHold::None, false);
  watch.finish();
  EXPECT_EQ(watch.stats(SyncHold::LowFree).runs, 2u);
  EXPECT_EQ(watch.stats(SyncHold::LowFree).longestMs, 3050u);  // from its first pass to the next run's first
  EXPECT_EQ(watch.stats(SyncHold::RenderBusy).runs, 1u);
  EXPECT_EQ(watch.longestOwedMs(), 3500u);  // 3,050 ms to 6,550 ms
  EXPECT_TRUE(watch.hasData());
  watch.clear();
  EXPECT_FALSE(watch.hasData());
}

// Stalled: the tick runs, nothing holds it, and the highlight still does not reach the unit read.

TEST(SyncWatchTest, FiveSecondsOwedWithTheTickRunningStallsOnce) {
  SyncWatch watch;
  EXPECT_EQ(stalls(watch, 0, 4950, SyncHold::None), 0);
  EXPECT_EQ(watch.feed(5000, SyncHold::None, true, false), SyncVerdict::Stalled);
  EXPECT_EQ(stalls(watch, 5050, 30000, SyncHold::None), 0);  // once per owed run
  EXPECT_EQ(watch.stalls(), 1u);
  EXPECT_EQ(watch.memoryPauses(), 0u);
}

TEST(SyncWatchTest, AHighlightShownInTimeNeverStalls) {
  // Each unit is owed for 4.5 s at most, then shown: the count starts again with each one.
  SyncWatch watch;
  int count = 0;
  for (uint32_t unit = 0; unit < 20; ++unit) {
    const uint32_t start = unit * 5000;
    count += stalls(watch, start, start + 4500, SyncHold::None);
    count += stalls(watch, start + 4550, start + 4950, SyncHold::None, /*owed=*/false);
  }
  EXPECT_EQ(count, 0);
}

TEST(SyncWatchTest, RenderAndInputHoldsDoNotCountTowardAStall) {
  SyncWatch watch;
  EXPECT_EQ(stalls(watch, 0, 2000, SyncHold::None), 0);           // 2.0 s counted
  EXPECT_EQ(stalls(watch, 2050, 6000, SyncHold::RenderBusy), 0);  // a long paint: not counted
  EXPECT_EQ(stalls(watch, 6050, 8000, SyncHold::InputHeld), 0);   // a held button: not counted
  EXPECT_EQ(stalls(watch, 8050, 11000, SyncHold::None), 0);       // 2.95 s more: 4.95 s
  EXPECT_EQ(watch.feed(11050, SyncHold::None, true, false), SyncVerdict::Stalled);
}

TEST(SyncWatchTest, LowMemoryPausesForMemoryNotAsAStall) {
  SyncWatch watch;
  EXPECT_EQ(stalls(watch, 0, 30000, SyncHold::LowFree), 0);
  EXPECT_EQ(watch.memoryPauses(), 1u);
}

TEST(SyncWatchTest, NothingOwedOrExemptNeverStalls) {
  SyncWatch notOwed;
  EXPECT_EQ(stalls(notOwed, 0, 60000, SyncHold::None, /*owed=*/false), 0);
  SyncWatch exempt;
  EXPECT_EQ(stalls(exempt, 0, 60000, SyncHold::None, /*owed=*/true, /*exempt=*/true), 0);
}

TEST(SyncWatchTest, AGapStartsTheStallCountAgain) {
  SyncWatch watch;
  EXPECT_EQ(stalls(watch, 0, 4000, SyncHold::None), 0);
  // A message over the page for 2 s: no passes.
  EXPECT_EQ(stalls(watch, 6000, 10950, SyncHold::None), 0);
  EXPECT_EQ(watch.feed(11000, SyncHold::None, true, false), SyncVerdict::Stalled);
}

TEST(SyncWatchTest, AnExemptPauseLetsTheNextRunStallAgain) {
  SyncWatch watch;
  EXPECT_EQ(stalls(watch, 0, 5000, SyncHold::None), 1);
  // The pause makes the session exempt; after Play the highlight is owed again.
  EXPECT_EQ(stalls(watch, 5050, 8000, SyncHold::None, true, /*exempt=*/true), 0);
  EXPECT_EQ(stalls(watch, 8050, 13050, SyncHold::None), 1);
  EXPECT_EQ(watch.stalls(), 2u);
}
