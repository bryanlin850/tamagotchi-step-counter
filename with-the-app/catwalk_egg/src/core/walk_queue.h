// walk_queue.h
// Finished walks waiting for upload, oldest first. Store-and-forward: a walk stays here, and in
// flash, until the backend lists its walk_id as accepted (or as rejected for good).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "walk.h"

namespace luna {

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

class WalkQueue {
 public:
  // About two months of twice-daily walks with no Wi-Fi. When full, the oldest walk is dropped.
  static constexpr size_t kCapacity = 100;
  static constexpr size_t kRecordBytes = 20;
  static constexpr size_t kHeaderBytes = 8;
  static constexpr size_t kMaxBlobBytes = kHeaderBytes + kCapacity * kRecordBytes + 4;

  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  bool full() const { return count_ == kCapacity; }
  const Walk& operator[](size_t i) const { return walks_[i]; }

  // Returns false if the queue was full and the oldest walk was dropped to make room.
  bool push(const Walk& w);
  void erase(size_t i);
  void clear() { count_ = 0; }

  // Removes the walk whose walk_id is `walkId`. Returns false if there is none.
  bool removeId(const char* deviceId, const char* walkId);

  bool hasClockUnset() const;
  // Moves walks recorded while the clock was unset onto the real timeline (delta = real now minus
  // the clock chip's now) and clears their flag. Returns how many walks moved.
  size_t rebaseClockUnset(int64_t deltaS);

  // Flash format: "LWQ" + version byte, u16 count, u16 record size, records, CRC-32. Little endian.
  size_t serialize(uint8_t* out, size_t cap) const;
  // On any mismatch (size, magic, version, CRC) the queue is left empty and this returns false.
  bool deserialize(const uint8_t* in, size_t len);

 private:
  Walk walks_[kCapacity];
  size_t count_ = 0;
};

}  // namespace luna
