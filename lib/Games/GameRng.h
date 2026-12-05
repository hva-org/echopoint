#pragma once

#include <cstdint>

namespace games {

// xorshift32: tiny and reproducible, so host tests can pin a seed.
class GameRng {
 public:
  explicit GameRng(uint32_t seed) : state(seed != 0 ? seed : 0x9E3779B9u) {}

  uint32_t next() {
    uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return x;
  }

  // Uniform enough in [0, bound) for game sizes; bound must be > 0.
  uint32_t below(uint32_t bound) { return next() % bound; }

  void shuffle(uint8_t* items, int count) {
    for (int i = count - 1; i > 0; --i) {
      const int j = static_cast<int>(below(static_cast<uint32_t>(i + 1)));
      const uint8_t tmp = items[i];
      items[i] = items[j];
      items[j] = tmp;
    }
  }

 private:
  uint32_t state;
};

}  // namespace games
