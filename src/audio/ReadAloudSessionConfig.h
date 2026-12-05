#pragma once

#if CROSSPOINT_TTS

#include <freertos/FreeRTOS.h>

#include <cstddef>
#include <cstdint>

// Shared by the two parts of ReadAloudService (ReadAloudService.cpp, ReadAloudNarrationPlayer.cpp):
// the voice and the narration feed the same message buffer and output task.
namespace readaloud {

constexpr size_t SAMPLES_PER_MESSAGE = 512;
// About 6 s of 16 kHz audio plus message headers.
constexpr size_t MESSAGE_BYTES = 200 * 1024;

// In PSRAM, as the audiobook's decoder task, which also runs halAudio.write: internal RAM is short
// during narration. The task does no flash or card access.
constexpr uint32_t OUT_STACK = 6144;
constexpr UBaseType_t OUT_PRIORITY = 6;
constexpr BaseType_t AUDIO_CORE = 0;
constexpr TickType_t WAIT_TICKS = pdMS_TO_TICKS(50);

// Memory gates.
// Internal RAM after the audio channel is held. A narration session then takes 17-23 KB while it
// plays (E-Ink 4 Plus log, 2026-12-05), and the reader moves the highlight only above 24 KB free
// (EpubReaderActivity's RENDER_MIN_FREE_HEAP). Also the reserve kept when the voice takes its fast
// scratch and out stage.
constexpr size_t MIN_INTERNAL_FREE = 48 * 1024;
constexpr size_t MIN_INTERNAL_LARGEST = 16 * 1024;
constexpr size_t PSRAM_MARGIN = 256 * 1024;
// The DMA-capable part of internal RAM, after the audio channel took its buffers (about 13.5 KB).
// On the E-Ink 4 Plus 33.8-34.2 KB was then free, and a narration session took about 14 KB of it:
// 8 KB at the start (the reader task's 6 KB stack is its largest block) and 6 KB when its track
// opened (device log, 2026-12-05). The rest is room for the reader's pages while it plays.
constexpr size_t MIN_DMA_FREE = 24 * 1024;
constexpr size_t MIN_DMA_LARGEST = 8 * 1024;

}  // namespace readaloud

#endif
