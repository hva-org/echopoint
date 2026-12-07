#pragma once
// Watches whether the sentence highlight and the page turns keep up with the speech. Pure: the reader feeds it
// once per read-aloud pass, and the host tests replay device figures.
#include <NarrationMemory.h>

#include <cstddef>
#include <cstdint>

namespace audiocore {

// Why a pass of the reader's read-aloud tick did not run in full.
enum class SyncHold : uint8_t {
  None,        // the tick ran
  LowFree,     // internal free at or below the reader's gate
  LowLargest,  // largest internal block at or below the reader's gate
  InputHeld,   // a button or the screen is held
  RenderBusy,  // the render task holds the lock
  Count,
};

// The reader's memory gate: which figure holds it, or None.
constexpr SyncHold readerGateHold(const size_t internalFree, const size_t internalLargest) {
  if (internalFree <= READER_FREE_GATE) return SyncHold::LowFree;
  if (internalLargest <= READER_LARGEST_GATE) return SyncHold::LowLargest;
  return SyncHold::None;
}

class SyncWatch {
 public:
  // A memory hold that lasts this long, with the speech ahead of the highlight, pauses the session. Short holds,
  // such as the dip during a page refresh, pass on their own.
  static constexpr uint32_t PAUSE_AFTER_MS = 5000;
  // Passes further apart than this (a message over the page, another screen, a radio stop) start the count again.
  static constexpr uint32_t FEED_GAP_MS = 1000;

  struct HoldStats {
    uint32_t runs = 0;  // runs of passes held for this reason
    uint32_t longestMs = 0;
  };

  // One pass at `nowMs`. `behind`: a newer unit plays than the reader has handled. `exempt`: the highlight need
  // not follow (the reader does not follow, the page is covered, the session is paused or starting). Returns
  // true once per memory hold, when it has lasted PAUSE_AFTER_MS with the speech ahead. While the render task
  // holds the lock, the count stops but is kept; anything else starts it again.
  bool feed(const uint32_t nowMs, const SyncHold hold, const bool behind, const bool exempt) {
    const bool gap = fed_ && nowMs - lastMs_ > FEED_GAP_MS;
    if (gap) {
      endRun(lastMs_);
      endBehind(lastMs_);
    }
    if (runHold_ != hold) {
      endRun(nowMs);
      runHold_ = hold;
      runStartMs_ = nowMs;
      if (hold != SyncHold::None) stats_[static_cast<uint8_t>(hold)].runs++;
    }

    const bool owed = behind && !exempt;
    if (!owed) {
      endBehind(nowMs);
    } else if (behindSinceMs_ == NOT_BEHIND) {
      behindSinceMs_ = nowMs;
    }

    const bool lowMemory = hold == SyncHold::LowFree || hold == SyncHold::LowLargest;
    bool pause = false;
    if (gap || !owed || !(lowMemory || hold == SyncHold::RenderBusy)) {
      heldMs_ = 0;
      fired_ = false;
    } else if (lowMemory) {
      // Only the time between two memory-held passes counts.
      if (lastLow_) heldMs_ += nowMs - lastMs_;
      if (heldMs_ >= PAUSE_AFTER_MS && !fired_) {
        fired_ = true;
        pauses_++;
        pause = true;
      }
    }
    lastLow_ = owed && lowMemory;
    fed_ = true;
    lastMs_ = nowMs;
    return pause;
  }

  // Closes the open runs at the last pass, for the summary at the end of a session.
  void finish() {
    if (!fed_) return;
    endRun(lastMs_);
    endBehind(lastMs_);
    runHold_ = SyncHold::Count;
  }

  bool hasData() const { return fed_; }
  const HoldStats& stats(const SyncHold hold) const { return stats_[static_cast<uint8_t>(hold)]; }
  uint32_t longestBehindMs() const { return longestBehindMs_; }
  uint32_t pauses() const { return pauses_; }
  uint32_t heldMs() const { return heldMs_; }

  void clear() { *this = SyncWatch(); }

 private:
  static constexpr uint32_t NOT_BEHIND = UINT32_MAX;

  void endRun(const uint32_t nowMs) {
    if (runHold_ == SyncHold::None || runHold_ == SyncHold::Count || !fed_) return;
    HoldStats& s = stats_[static_cast<uint8_t>(runHold_)];
    const uint32_t ms = nowMs - runStartMs_;
    if (ms > s.longestMs) s.longestMs = ms;
    runHold_ = SyncHold::Count;
  }

  void endBehind(const uint32_t nowMs) {
    if (behindSinceMs_ == NOT_BEHIND) return;
    const uint32_t ms = nowMs - behindSinceMs_;
    if (ms > longestBehindMs_) longestBehindMs_ = ms;
    behindSinceMs_ = NOT_BEHIND;
  }

  bool fed_ = false;
  uint32_t lastMs_ = 0;
  SyncHold runHold_ = SyncHold::Count;  // Count: no run open
  uint32_t runStartMs_ = 0;
  uint32_t behindSinceMs_ = NOT_BEHIND;
  uint32_t heldMs_ = 0;
  bool lastLow_ = false;
  bool fired_ = false;
  uint32_t pauses_ = 0;
  uint32_t longestBehindMs_ = 0;
  HoldStats stats_[static_cast<uint8_t>(SyncHold::Count)] = {};
};

}  // namespace audiocore
