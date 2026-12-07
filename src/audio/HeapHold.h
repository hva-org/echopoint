#pragma once

#if defined(CROSSPOINT_SERIAL_TEST_HOOKS) && CROSSPOINT_AUDIOBOOK

#include <cstddef>

namespace audiobook {

// Serial test hook CMD:HEAP_HOLD <KB>|off: holds internal RAM until only <KB> is free, to test what read aloud
// does under low memory; "off" gives it back. Writes the reply line into `out`. Main loop.
void heapHold(const char* argument, char* out, size_t cap);

}  // namespace audiobook

#endif
