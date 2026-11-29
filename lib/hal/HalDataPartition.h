#pragma once

// Raw access to the unused `spiffs` data partition (partitions.csv, partitions_plus.csv), which read-aloud uses to keep
// its English word list in flash: erase, write, read, and a read-only memory map.
//
// Threads: every call takes one mutex. Erase and write stall the flash cache of both cores, so
// call them from the main loop only while no audio streams and no other task needs flash code
// or flash-mapped data. A task with a PSRAM stack must not call them at all.

#include <BoardConfig.h>

#if CROSSPOINT_TTS

// lib/EpdFont/FlashBlobCache.cpp also writes `spiffs` on ESP32 builds without PSRAM.
#if defined(ESP_PLATFORM) && !defined(BOARD_HAS_PSRAM)
#error "Read aloud's word list and FlashBlobCache would share the spiffs partition"
#endif

#include <esp_partition.h>

#include <cstddef>
#include <cstdint>
#include <mutex>

class HalDataPartition {
 public:
  static constexpr const char* DEFAULT_LABEL = "spiffs";

  // Finds the partition. Later calls return the first result.
  bool open(const char* label = DEFAULT_LABEL);
  bool isOpen() const { return partition_ != nullptr; }
  size_t size() const { return partition_ ? partition_->size : 0; }
  // Offsets and lengths of eraseRange() must be multiples of this.
  static constexpr size_t ERASE_SIZE = 4096;

  // The range must be inside the partition. write() needs erased flash.
  bool eraseRange(size_t offset, size_t length);
  bool write(size_t offset, const void* data, size_t length);
  bool read(size_t offset, void* out, size_t length);

  // Maps [offset, offset + length) read-only into the address space. `offset` must be a multiple
  // of the flash MMU page (64 KB). One mapping at a time; the pointer stays valid until munmap().
  // Null on failure.
  const uint8_t* mmap(size_t offset, size_t length);
  void munmap();
  bool isMapped() const { return mapped_; }

 private:
  bool inRange(size_t offset, size_t length) const;

  std::mutex mutex_;
  const esp_partition_t* partition_ = nullptr;
  esp_partition_mmap_handle_t mapHandle_ = 0;
  bool mapped_ = false;
};

extern HalDataPartition halDataPartition;

#endif  // CROSSPOINT_TTS
