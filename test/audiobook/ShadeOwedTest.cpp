#include <ShadeOwed.h>
#include <gtest/gtest.h>

using audiocore::NO_UNIT;
using audiocore::ShadeUnits;
using audiocore::ShadeView;
using audiocore::unitKey;

namespace {

ShadeUnits units(const bool playing, const uint32_t playingGen, const uint32_t playingId, const uint32_t readerGen,
                 const bool readerUnit, const uint32_t readerId) {
  return {playing, playingGen, playingId, readerGen, readerUnit, readerId};
}

}  // namespace

TEST(ShadeOwedTest, TheUnitReadNowIsTheTarget) {
  EXPECT_EQ(audiocore::shadeTarget(units(true, 3, 41, 3, true, 40)), unitKey(3, 41));
}

TEST(ShadeOwedTest, BeforeTheSoundTheUnitTheSessionStartsAtIsTheTarget) {
  EXPECT_EQ(audiocore::shadeTarget(units(false, 0, 0, 0, true, 7)), unitKey(0, 7));
}

TEST(ShadeOwedTest, NoUnitAnywhereIsNoTarget) {
  EXPECT_EQ(audiocore::shadeTarget(units(false, 0, 0, 0, false, 0)), NO_UNIT);
}

// A skip raises the reader's generation; the output still names the unit read before it until the next one
// plays. A slow first sentence after a skip must not look like a stall.
TEST(ShadeOwedTest, RightAfterASkipTheUnitSkippedToIsTheTarget) {
  EXPECT_EQ(audiocore::shadeTarget(units(true, 3, 41, 4, true, 50)), unitKey(4, 50));
  EXPECT_EQ(audiocore::shadeTarget(units(true, 0xFFFFFFFFu, 41, 0, true, 50)), unitKey(0, 50));  // across the wrap
}

// The output plays a generation the reader never asked for: still owed, so the watch pauses with a log line.
TEST(ShadeOwedTest, AGenerationTheReaderDoesNotKnowStaysTheTarget) {
  EXPECT_EQ(audiocore::shadeTarget(units(true, 5, 2, 4, true, 50)), unitKey(5, 2));
  EXPECT_EQ(audiocore::shadeTarget(units(true, 0, 2, 0xFFFFFFFFu, true, 50)), unitKey(0, 2));  // across the wrap
}

TEST(ShadeOwedTest, OwedUntilShownOrSettled) {
  const uint64_t target = unitKey(3, 41);
  EXPECT_TRUE(audiocore::shadeOwed(target, unitKey(3, 40), NO_UNIT));
  EXPECT_FALSE(audiocore::shadeOwed(target, target, NO_UNIT));           // drawn
  EXPECT_FALSE(audiocore::shadeOwed(target, unitKey(3, 40), target));    // a silence, the readiness wait, ...
  EXPECT_FALSE(audiocore::shadeOwed(NO_UNIT, unitKey(3, 40), NO_UNIT));  // nothing to shade
}

TEST(ShadeOwedTest, APageThatCanShowTheHighlightIsNotExempt) { EXPECT_FALSE(audiocore::shadeExempt(ShadeView{})); }

// Each case in which no highlight can be owed, alone.
TEST(ShadeOwedTest, EachViewWithoutAHighlightIsExempt) {
  ShadeView covered;
  covered.covered = true;
  ShadeView loading;
  loading.pageReady = false;
  ShadeView browsing;
  browsing.following = false;
  ShadeView styleOff;
  styleOff.styleOff = true;
  ShadeView paused;
  paused.paused = true;
  ShadeView starting;
  starting.starting = true;
  for (const ShadeView& view : {covered, loading, browsing, styleOff, paused, starting}) {
    EXPECT_TRUE(audiocore::shadeExempt(view));
  }
}

// Sound after the first highlight: the cases that keep a start silent, and those that let it play.

TEST(ShadeOwedTest, TheSoundWaitsUntilTheReaderHasAUnit) {
  // The first pass after a start runs before the reader has moved to its first unit: nothing is owed yet.
  EXPECT_FALSE(audiocore::firstSoundFree(ShadeView{}, NO_UNIT, /*owed=*/false));
}

TEST(ShadeOwedTest, TheSoundWaitsForAnOwedHighlight) {
  EXPECT_FALSE(audiocore::firstSoundFree(ShadeView{}, unitKey(0, 7), /*owed=*/true));
}

TEST(ShadeOwedTest, TheSoundWaitsWhileTheChapterLoads) {
  ShadeView loading;
  loading.pageReady = false;
  EXPECT_FALSE(audiocore::firstSoundFree(loading, unitKey(0, 7), /*owed=*/true));
}

TEST(ShadeOwedTest, AHighlightDrawnOrNotNeededLetsTheSoundStart) {
  EXPECT_TRUE(audiocore::firstSoundFree(ShadeView{}, unitKey(0, 7), /*owed=*/false));
}

TEST(ShadeOwedTest, APageThatCannotShowAHighlightLetsTheSoundStart) {
  ShadeView covered;
  covered.covered = true;
  ShadeView browsing;
  browsing.following = false;
  ShadeView styleOff;
  styleOff.styleOff = true;
  for (const ShadeView& view : {covered, browsing, styleOff}) {
    EXPECT_TRUE(audiocore::firstSoundFree(view, NO_UNIT, false));
    EXPECT_TRUE(audiocore::firstSoundFree(view, unitKey(0, 7), true));
  }
}
