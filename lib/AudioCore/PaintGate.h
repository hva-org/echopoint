#pragma once
// Whether the reader may move the read-aloud view on this pass: turn a page, go to another chapter or paint the
// highlight. Pure: the reader feeds it the internal heap figures, the host tests replay them. The speech never
// waits for it; a view that waited goes straight to the unit read now.
#include <NarrationMemory.h>

#include <cstddef>
#include <cstdint>

namespace audiocore {

enum class PaintVerdict : uint8_t {
  Paint,    // above the reader's gate: the view follows as usual
  CatchUp,  // under the gate for HOLD_RETRY_MS: the view may move once, to the unit read now
  Hold,     // under the gate, or under the floor: the view waits
};

class PaintGate {
 public:
  // Under the gate, the view moves at most this often. A sentence lasts a few seconds.
  static constexpr uint32_t HOLD_RETRY_MS = 3000;

  // One reader pass at `nowMs` with the internal heap's free bytes and largest block.
  PaintVerdict decide(const uint32_t nowMs, const size_t internalFree, const size_t internalLargest) {
    if (internalFree > READER_FREE_GATE && internalLargest > READER_LARGEST_GATE) {
      held_ = false;
      return PaintVerdict::Paint;
    }
    if (!held_) {
      held_ = true;
      sinceMs_ = nowMs;
    }
    if (internalFree < READER_FREE_FLOOR || internalLargest < READER_LARGEST_FLOOR) return PaintVerdict::Hold;
    return nowMs - sinceMs_ >= HOLD_RETRY_MS ? PaintVerdict::CatchUp : PaintVerdict::Hold;
  }

  // A CatchUp pass moved the view or asked for a paint: the next one waits HOLD_RETRY_MS again.
  void caughtUp(const uint32_t nowMs) {
    sinceMs_ = nowMs;
    catchUps_++;
  }

  bool held() const { return held_; }  // under the gate at the last pass
  uint32_t catchUps() const { return catchUps_; }

  void clear() { *this = PaintGate(); }

 private:
  bool held_ = false;
  uint32_t sinceMs_ = 0;  // the hold's start, or the last catch-up
  uint32_t catchUps_ = 0;
};

}  // namespace audiocore
