#include "HalDataPartition.h"

#if CROSSPOINT_TTS

#include <Logging.h>

HalDataPartition halDataPartition;

bool HalDataPartition::open(const char* label) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (partition_) return true;
  partition_ = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, label);
  if (!partition_) {
    LOG_ERR("PART", "Data partition '%s' not found", label);
    return false;
  }
  LOG_DBG("PART", "Data partition '%s': %u bytes at 0x%x", label, static_cast<unsigned>(partition_->size),
          static_cast<unsigned>(partition_->address));
  return true;
}

bool HalDataPartition::inRange(const size_t offset, const size_t length) const {
  return partition_ && offset <= partition_->size && length <= partition_->size - offset;
}

bool HalDataPartition::eraseRange(const size_t offset, const size_t length) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!inRange(offset, length) || offset % ERASE_SIZE != 0 || length % ERASE_SIZE != 0) {
    LOG_ERR("PART", "Erase out of range: %u + %u", static_cast<unsigned>(offset), static_cast<unsigned>(length));
    return false;
  }
  const esp_err_t err = esp_partition_erase_range(partition_, offset, length);
  if (err != ESP_OK) LOG_ERR("PART", "Erase failed at %u: %d", static_cast<unsigned>(offset), static_cast<int>(err));
  return err == ESP_OK;
}

bool HalDataPartition::write(const size_t offset, const void* data, const size_t length) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!data || !inRange(offset, length)) {
    LOG_ERR("PART", "Write out of range: %u + %u", static_cast<unsigned>(offset), static_cast<unsigned>(length));
    return false;
  }
  const esp_err_t err = esp_partition_write(partition_, offset, data, length);
  if (err != ESP_OK) LOG_ERR("PART", "Write failed at %u: %d", static_cast<unsigned>(offset), static_cast<int>(err));
  return err == ESP_OK;
}

bool HalDataPartition::read(const size_t offset, void* out, const size_t length) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!out || !inRange(offset, length)) return false;
  const esp_err_t err = esp_partition_read(partition_, offset, out, length);
  if (err != ESP_OK) LOG_ERR("PART", "Read failed at %u: %d", static_cast<unsigned>(offset), static_cast<int>(err));
  return err == ESP_OK;
}

const uint8_t* HalDataPartition::mmap(const size_t offset, const size_t length) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (mapped_ || length == 0 || !inRange(offset, length)) return nullptr;
  const void* pointer = nullptr;
  const esp_err_t err = esp_partition_mmap(partition_, offset, length, ESP_PARTITION_MMAP_DATA, &pointer, &mapHandle_);
  if (err != ESP_OK) {
    LOG_ERR("PART", "Map failed at %u + %u: %d", static_cast<unsigned>(offset), static_cast<unsigned>(length),
            static_cast<int>(err));
    return nullptr;
  }
  mapped_ = true;
  return static_cast<const uint8_t*>(pointer);
}

void HalDataPartition::munmap() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!mapped_) return;
  esp_partition_munmap(mapHandle_);
  mapped_ = false;
}

#endif  // CROSSPOINT_TTS
