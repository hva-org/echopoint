#include <AudioOwnerCore.h>
#include <gtest/gtest.h>

#include <vector>

using audiocore::AudioOwnerCore;
using audiocore::AudioUser;

namespace {

struct Stop {
  AudioUser stopped;
  AudioUser takenBy;
};

std::vector<Stop> stops;
AudioOwnerCore* owner = nullptr;

// As the services do: the stopped feature releases its own claim.
void stopAudiobook(const AudioUser takenBy) {
  stops.push_back({AudioUser::Audiobook, takenBy});
  owner->release(AudioUser::Audiobook);
}
void stopReadAloud(const AudioUser takenBy) {
  stops.push_back({AudioUser::ReadAloud, takenBy});
  owner->release(AudioUser::ReadAloud);
  owner->release(AudioUser::ReadAlong);
}

class AudioOwnerCoreTest : public ::testing::Test {
 protected:
  AudioOwnerCore core{stopAudiobook, stopReadAloud, stopReadAloud};
  void SetUp() override {
    stops.clear();
    owner = &core;
  }
};

TEST_F(AudioOwnerCoreTest, FirstClaimStopsNothing) {
  EXPECT_EQ(core.claim(AudioUser::Audiobook), AudioUser::None);
  EXPECT_EQ(core.holder(), AudioUser::Audiobook);
  EXPECT_TRUE(stops.empty());
}

TEST_F(AudioOwnerCoreTest, ClaimStopsTheOtherHolderAndSaysWhoTookIt) {
  core.claim(AudioUser::Audiobook);
  EXPECT_EQ(core.claim(AudioUser::ReadAloud), AudioUser::Audiobook);
  ASSERT_EQ(stops.size(), 1u);
  EXPECT_EQ(stops[0].stopped, AudioUser::Audiobook);
  EXPECT_EQ(stops[0].takenBy, AudioUser::ReadAloud);
  // The stopped feature's release left the new claim in place.
  EXPECT_EQ(core.holder(), AudioUser::ReadAloud);
}

TEST_F(AudioOwnerCoreTest, ClaimAgainBySameFeatureStopsNothing) {
  core.claim(AudioUser::ReadAlong);
  EXPECT_EQ(core.claim(AudioUser::ReadAlong), AudioUser::None);
  EXPECT_TRUE(stops.empty());
  EXPECT_EQ(core.holder(), AudioUser::ReadAlong);
}

TEST_F(AudioOwnerCoreTest, ReleaseByAnotherFeatureKeepsTheHolder) {
  core.claim(AudioUser::ReadAloud);
  core.release(AudioUser::Audiobook);
  EXPECT_EQ(core.holder(), AudioUser::ReadAloud);
  core.release(AudioUser::ReadAloud);
  EXPECT_EQ(core.holder(), AudioUser::None);
}

TEST_F(AudioOwnerCoreTest, ClaimAfterReleaseStopsNothing) {
  core.claim(AudioUser::Audiobook);
  core.release(AudioUser::Audiobook);
  EXPECT_EQ(core.claim(AudioUser::ReadAloud), AudioUser::None);
  EXPECT_TRUE(stops.empty());
}

TEST_F(AudioOwnerCoreTest, ClaimByNoneChangesNothing) {
  core.claim(AudioUser::Audiobook);
  EXPECT_EQ(core.claim(AudioUser::None), AudioUser::None);
  EXPECT_EQ(core.holder(), AudioUser::Audiobook);
  EXPECT_TRUE(stops.empty());
}

TEST(AudioOwnerCoreNoTts, MissingStopIsSkipped) {
  // An audiobook-only build has no Read Aloud to stop.
  AudioOwnerCore core{nullptr, nullptr, nullptr};
  core.claim(AudioUser::ReadAloud);
  EXPECT_EQ(core.claim(AudioUser::Audiobook), AudioUser::ReadAloud);
  EXPECT_EQ(core.holder(), AudioUser::Audiobook);
}

}  // namespace
