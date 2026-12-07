#include "HeapHold.h"

#if defined(CROSSPOINT_SERIAL_TEST_HOOKS) && CROSSPOINT_AUDIOBOOK

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace audiobook {
namespace {

constexpr size_t BLOCK_BYTES = 2048;
constexpr size_t MIN_TARGET_KB = 12;   // below this the system tasks would fail
constexpr size_t MAX_TARGET_KB = 512;  // more than internal RAM

// The held blocks form a list through their first bytes, so the hook keeps one pointer, not a table.
void* held = nullptr;

void release() {
  while (held) {
    void* next = *static_cast<void**>(held);
    heap_caps_free(held);
    held = next;
  }
}

}  // namespace

void heapHold(const char* argument, char* out, const size_t cap) {
  if (strcmp(argument, "off") == 0) {
    release();
  } else {
    char* end = nullptr;
    const unsigned long targetKb = strtoul(argument, &end, 10);
    if (end == argument || *end != '\0' || targetKb < MIN_TARGET_KB || targetKb > MAX_TARGET_KB) {
      snprintf(out, cap, "HEAP_HOLD_ERR\n");
      return;
    }
    release();
    // Internal RAM by capability, whatever the malloc rules.
    while (ESP.getFreeHeap() > targetKb * 1024) {
      void* block = heap_caps_malloc(BLOCK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      if (!block) break;
      *static_cast<void**>(block) = held;
      held = block;
    }
  }
  snprintf(out, cap, "HEAP_HOLD_OK %u %u\n", static_cast<unsigned>(ESP.getFreeHeap()),
           static_cast<unsigned>(ESP.getMaxAllocHeap()));
}

}  // namespace audiobook

#endif
