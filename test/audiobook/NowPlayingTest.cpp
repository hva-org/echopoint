#include <NowPlaying.h>
#include <gtest/gtest.h>

using audiocore::NowPlayingCard;
using audiocore::nowPlayingCard;
using audiocore::NowPlayingFacts;

namespace {

NowPlayingFacts inBook() {
  NowPlayingFacts facts;
  facts.readerOpen = true;
  return facts;
}

NowPlayingFacts pausedAudiobookInBook() {
  NowPlayingFacts facts = inBook();
  facts.audiobookOpen = true;
  return facts;
}

}  // namespace

TEST(NowPlayingTest, AnOpenSessionShowsItsCardEvenBesideAPlayingAudiobook) {
  NowPlayingFacts facts = pausedAudiobookInBook();
  facts.audiobookPlaying = true;
  facts.readAloudSession = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::ReadAloud);
}

TEST(NowPlayingTest, AnOpenSessionShowsItsCardWithNoBookOpen) {
  NowPlayingFacts facts;
  facts.readAloudSession = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::ReadAloud);
}

TEST(NowPlayingTest, APlayingAudiobookKeepsItsCardInAnOpenBook) {
  NowPlayingFacts facts = pausedAudiobookInBook();
  facts.audiobookPlaying = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::Audiobook);
}

TEST(NowPlayingTest, AnAudiobookWaitingForItsOutputKeepsItsCard) {
  NowPlayingFacts facts = pausedAudiobookInBook();
  facts.audiobookWaiting = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::Audiobook);
}

TEST(NowPlayingTest, AnAudiobookStoppedByItsOutputKeepsItsCardToSayWhy) {
  NowPlayingFacts facts = pausedAudiobookInBook();
  facts.audiobookOutputCause = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::Audiobook);
}

TEST(NowPlayingTest, AnAudiobookWithAPlaybackProblemKeepsItsCardToSayWhy) {
  NowPlayingFacts facts = pausedAudiobookInBook();
  facts.audiobookProblem = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::Audiobook);
}

TEST(NowPlayingTest, APausedAudiobookGivesWayToTheOpenBook) {
  EXPECT_EQ(nowPlayingCard(pausedAudiobookInBook()), NowPlayingCard::ReadAloud);
}

TEST(NowPlayingTest, BusyFactsWithoutAnOpenAudiobookDoNotHideTheOpenBook) {
  NowPlayingFacts facts = inBook();
  facts.audiobookPlaying = true;
  facts.audiobookOutputCause = true;
  EXPECT_EQ(nowPlayingCard(facts), NowPlayingCard::ReadAloud);
}

TEST(NowPlayingTest, AnOpenBookWithNothingPlayingShowsItsStart) {
  EXPECT_EQ(nowPlayingCard(inBook()), NowPlayingCard::ReadAloud);
}

TEST(NowPlayingTest, NoBookOpenShowsTheAudiobookCard) {
  EXPECT_EQ(nowPlayingCard(NowPlayingFacts{}), NowPlayingCard::Audiobook);
  NowPlayingFacts paused;
  paused.audiobookOpen = true;
  EXPECT_EQ(nowPlayingCard(paused), NowPlayingCard::Audiobook);
}
