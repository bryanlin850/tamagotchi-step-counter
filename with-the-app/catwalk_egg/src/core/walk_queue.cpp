#include "walk_queue.h"

#include <string.h>

namespace luna {

namespace {

constexpr uint8_t kMagic[4] = {'L', 'W', 'Q', 1};  // last byte is the format version

void putU16(uint8_t* p, uint16_t v) {
  p[0] = v & 0xFF;
  p[1] = v >> 8;
}

void putU32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 0xFF;
}

uint16_t getU16(const uint8_t* p) { return p[0] | (p[1] << 8); }

uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t floatBits(float f) {
  uint32_t u;
  memcpy(&u, &f, 4);
  return u;
}

float bitsFloat(uint32_t u) {
  float f;
  memcpy(&f, &u, 4);
  return f;
}

}  // namespace

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc) {
  crc = ~crc;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

bool WalkQueue::push(const Walk& w) {
  bool dropped = false;
  if (full()) {
    erase(0);
    dropped = true;
  }
  walks_[count_++] = w;
  return !dropped;
}

void WalkQueue::erase(size_t i) {
  if (i >= count_) return;
  memmove(&walks_[i], &walks_[i + 1], (count_ - i - 1) * sizeof(Walk));
  count_--;
}

bool WalkQueue::removeId(const char* deviceId, const char* walkId) {
  char id[kWalkIdMax];
  for (size_t i = 0; i < count_; i++) {
    formatWalkId(deviceId, walks_[i].startEpoch, id);
    if (strcmp(id, walkId) == 0) {
      erase(i);
      return true;
    }
  }
  return false;
}

bool WalkQueue::hasClockUnset() const {
  for (size_t i = 0; i < count_; i++)
    if (walks_[i].clockUnset()) return true;
  return false;
}

size_t WalkQueue::rebaseClockUnset(int64_t deltaS) {
  size_t moved = 0;
  for (size_t i = 0; i < count_; i++) {
    Walk& w = walks_[i];
    if (!w.clockUnset()) continue;
    w.startEpoch = static_cast<uint32_t>(static_cast<int64_t>(w.startEpoch) + deltaS);
    w.endEpoch = static_cast<uint32_t>(static_cast<int64_t>(w.endEpoch) + deltaS);
    w.flags &= ~kWalkClockUnset;
    moved++;
  }
  return moved;
}

size_t WalkQueue::serialize(uint8_t* out, size_t cap) const {
  size_t need = kHeaderBytes + count_ * kRecordBytes + 4;
  if (cap < need) return 0;
  memcpy(out, kMagic, 4);
  putU16(out + 4, static_cast<uint16_t>(count_));
  putU16(out + 6, kRecordBytes);
  uint8_t* p = out + kHeaderBytes;
  for (size_t i = 0; i < count_; i++, p += kRecordBytes) {
    const Walk& w = walks_[i];
    putU32(p + 0, w.startEpoch);
    putU32(p + 4, w.endEpoch);
    putU32(p + 8, w.steps);
    putU32(p + 12, floatBits(w.distanceM));
    putU32(p + 16, w.flags);
  }
  putU32(p, crc32(out, p - out));
  return need;
}

bool WalkQueue::deserialize(const uint8_t* in, size_t len) {
  count_ = 0;
  if (!in || len < kHeaderBytes + 4) return false;
  if (memcmp(in, kMagic, 4) != 0) return false;
  size_t n = getU16(in + 4);
  if (getU16(in + 6) != kRecordBytes || n > kCapacity) return false;
  if (len != kHeaderBytes + n * kRecordBytes + 4) return false;
  const uint8_t* p = in + kHeaderBytes;
  if (crc32(in, len - 4) != getU32(in + len - 4)) return false;
  for (size_t i = 0; i < n; i++, p += kRecordBytes) {
    Walk& w = walks_[i];
    w.startEpoch = getU32(p + 0);
    w.endEpoch = getU32(p + 4);
    w.steps = getU32(p + 8);
    w.distanceM = bitsFloat(getU32(p + 12));
    w.flags = getU32(p + 16);
  }
  count_ = n;
  return true;
}

}  // namespace luna
