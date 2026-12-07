#include <NarrationMemory.h>
#include <SyncWatch.h>
#include <gtest/gtest.h>

using audiocore::SyncHold;
using audiocore::SyncWatch;

namespace {

constexpr uint32_t PASS_MS = 50;  // the reader's loop runs about this often

SyncHold gateHold(const size_t freeBytes, const size_t largestBytes) {
  return audiocore::readerGateHold(freeBytes, largestBytes);
}

// Feeds passes from `from` up to and including `to`; returns how many paused.
int run(SyncWatch& watch, const uint32_t from, const uint32_t to, const SyncHold hold, const bool behind = true,
        const bool exempt = false) {
  int pauses = 0;
  for (uint32_t t = from; t - from <= to - from; t += PASS_MS) pauses += watch.feed(t, hold, behind, exempt) ? 1 : 0;
  return pauses;
}

}  // namespace

// E-Ink 4 Plus Read Along figures (2026-12-06): playing at 35,792 B free, 22,516 B largest, with a dip to 28,024 B
// during a page refresh. Above the gate, nothing pauses.
TEST(SyncWatchTest, TheLoggedNarrationNeverPauses) {
  SyncWatch watch;
  int pauses = run(watch, 0, 60000, gateHold(35792, 22516));
  pauses += run(watch, 60050, 61000, gateHold(28024, 22516));
  pauses += run(watch, 61050, 120000, gateHold(35792, 22516));
  EXPECT_EQ(pauses, 0);
}

TEST(SyncWatchTest, FiveSecondsHeldForMemoryPausesOnce) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4950, gateHold(21 * 1024, 20 * 1024)), 0);
  EXPECT_TRUE(watch.feed(5000, SyncHold::LowFree, true, false));
  EXPECT_EQ(run(watch, 5050, 20000, SyncHold::LowFree), 0);  // once per hold
  EXPECT_EQ(watch.pauses(), 1u);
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
  EXPECT_TRUE(watch.feed(7050, SyncHold::LowFree, true, false));
}

TEST(SyncWatchTest, NothingOwedNeverPauses) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 60000, SyncHold::LowFree, /*behind=*/false), 0);
}

TEST(SyncWatchTest, ExemptPassesNeverPause) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 60000, SyncHold::LowFree, /*behind=*/true, /*exempt=*/true), 0);
}

TEST(SyncWatchTest, AnyOtherPassStartsTheCountAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4000, SyncHold::LowFree), 0);
  EXPECT_FALSE(watch.feed(4050, SyncHold::None, true, false));
  EXPECT_EQ(run(watch, 4100, 9000, SyncHold::LowFree), 0);  // 4.9 s since the count started again
  EXPECT_TRUE(watch.feed(9100, SyncHold::LowFree, true, false));

  SyncWatch input;
  EXPECT_EQ(run(input, 0, 4000, SyncHold::LowFree), 0);
  EXPECT_FALSE(input.feed(4050, SyncHold::InputHeld, true, false));
  EXPECT_EQ(run(input, 4100, 9000, SyncHold::LowFree), 0);
}

TEST(SyncWatchTest, AGapBetweenPassesStartsTheCountAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 4000, SyncHold::LowFree), 0);
  // A message over the page for 2 s: no passes.
  EXPECT_EQ(run(watch, 6000, 10900, SyncHold::LowFree), 0);
  EXPECT_TRUE(watch.feed(11000, SyncHold::LowFree, true, false));
}

TEST(SyncWatchTest, AHoldAcrossTheMillisWrapPauses) {
  SyncWatch watch;
  const uint32_t start = 0xFFFFF000u;  // 4,096 ms before the wrap
  EXPECT_EQ(run(watch, start, start + 4950, SyncHold::LowFree), 0);
  EXPECT_TRUE(watch.feed(start + 5000, SyncHold::LowFree, true, false));
}

TEST(SyncWatchTest, ANewHoldCanPauseAgain) {
  SyncWatch watch;
  EXPECT_EQ(run(watch, 0, 5000, SyncHold::LowFree), 1);
  // The pause makes the session exempt; after a resume, the hold goes on.
  EXPECT_EQ(run(watch, 5050, 8000, SyncHold::LowFree, true, /*exempt=*/true), 0);
  EXPECT_EQ(run(watch, 8050, 13050, SyncHold::LowFree), 1);
  EXPECT_EQ(watch.pauses(), 2u);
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
  EXPECT_EQ(watch.longestBehindMs(), 3500u);  // 3,050 ms to 6,550 ms
  EXPECT_TRUE(watch.hasData());
  watch.clear();
  EXPECT_FALSE(watch.hasData());
}
