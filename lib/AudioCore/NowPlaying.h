#pragma once

// The one audio card the control center shows, chosen once when it opens so its layout does not change
// while it is up.

#include <cstdint>

namespace audiocore {

enum class NowPlayingCard : uint8_t { Audiobook, ReadAloud };

// What is open and playing when the control center opens.
struct NowPlayingFacts {
  bool readAloudSession = false;  // a read-aloud session is open: the voice or the book's narration
  bool readerOpen = false;        // an EPUB book that can be read aloud is open, also under the control center
  bool audiobookOpen = false;
  bool audiobookPlaying = false;
  bool audiobookWaiting = false;      // Play pressed, the output not ready yet
  bool audiobookOutputCause = false;  // the output stopped or refused it, and its card says why
  bool audiobookProblem = false;      // it cannot play on, and its card says why
};

// An open session first; then an audiobook that plays, waits for its output or was stopped with a reason
// to show; then the start of the open book; else the audiobook card (the open or latest audiobook, or the
// file browser). A plainly paused audiobook gives way to the open book.
constexpr NowPlayingCard nowPlayingCard(const NowPlayingFacts& facts) {
  if (facts.readAloudSession) return NowPlayingCard::ReadAloud;
  const bool audiobookBusy =
      facts.audiobookPlaying || facts.audiobookWaiting || facts.audiobookOutputCause || facts.audiobookProblem;
  if (facts.audiobookOpen && audiobookBusy) return NowPlayingCard::Audiobook;
  if (facts.readerOpen) return NowPlayingCard::ReadAloud;
  return NowPlayingCard::Audiobook;
}

}  // namespace audiocore
