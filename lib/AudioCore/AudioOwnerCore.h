#pragma once

// Which audio feature holds the speaker. One plays at a time: a feature claims the speaker before
// it plays, and a different holder is stopped first and told who took it. No feature calls another
// feature's stop.
//
// Pure (no Arduino or FreeRTOS), so the host tests cover it. claim() and release() belong to the main
// loop; holder() may be read from any task.

#include <atomic>
#include <cstdint>

namespace audiocore {

enum class AudioUser : uint8_t { None, Audiobook, ReadAloud, ReadAlong };

class AudioOwnerCore {
 public:
  // Stops `holder`'s playback because `takenBy` claimed the speaker. Does nothing when that feature
  // has nothing open.
  using StopFn = void (*)(AudioUser takenBy);

  constexpr AudioOwnerCore(StopFn audiobook, StopFn readAloud, StopFn readAlong)
      : stops_{nullptr, audiobook, readAloud, readAlong} {}

  // `user` is about to play. A different holder is stopped first. Returns the feature that was
  // stopped, or None.
  AudioUser claim(const AudioUser user) {
    if (user == AudioUser::None) return AudioUser::None;
    const AudioUser previous = holder_.exchange(user);
    if (previous == AudioUser::None || previous == user) return AudioUser::None;
    // The stopped feature's release() finds the new holder and leaves it.
    if (const StopFn stop = stops_[static_cast<uint8_t>(previous)]) stop(user);
    return previous;
  }

  // `user` stopped playing. A claim by another feature since then is kept.
  void release(const AudioUser user) {
    AudioUser expected = user;
    holder_.compare_exchange_strong(expected, AudioUser::None);
  }

  AudioUser holder() const { return holder_.load(); }

 private:
  std::atomic<AudioUser> holder_{AudioUser::None};
  StopFn stops_[4];
};

}  // namespace audiocore
