#include "drive_log.h"

#include <string.h>

namespace luna {

namespace {

constexpr uint8_t kMagic[4] = {'L', 'D', 'L', 1};  // the last byte is the format version

void put32(uint8_t*& p, uint32_t v) {
  for (int i = 0; i < 4; i++) *p++ = static_cast<uint8_t>(v >> (8 * i));
}

uint32_t get32(const uint8_t*& p) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(*p++) << (8 * i);
  return v;
}

}  // namespace

Drive& DriveLog::start(uint32_t startUtc) {
  open_ = false;
  if (count_ == kMax) {
    for (size_t i = 1; i < kMax; i++) rows_[i - 1] = rows_[i];
    count_--;
  }
  Drive& d = rows_[count_++];
  d = Drive();
  d.number = nextNumber_++;
  d.startUtc = startUtc;
  open_ = true;
  return d;
}

void DriveLog::clear() {
  count_ = 0;
  open_ = false;
}

size_t DriveLog::serialize(uint8_t* out, size_t cap) const {
  if (cap < kBlobBytes) return 0;
  uint8_t* p = out;
  memcpy(p, kMagic, 4);
  p += 4;
  *p++ = static_cast<uint8_t>(count_);
  *p++ = open_ ? 1 : 0;
  put32(p, nextNumber_);
  for (size_t i = 0; i < count_; i++) {
    const Drive& d = rows_[i];
    put32(p, d.number);
    put32(p, d.startUtc);
    put32(p, d.seconds);
    put32(p, d.steps);
    put32(p, d.oldSteps);
    put32(p, d.samples);
  }
  return static_cast<size_t>(p - out);
}

bool DriveLog::deserialize(const uint8_t* in, size_t len) {
  if (len < 10 || memcmp(in, kMagic, 4) != 0) return false;
  size_t n = in[4];
  if (n > kMax || len < 10 + n * kRowBytes || (in[5] && n == 0)) return false;
  const uint8_t* p = in + 6;
  nextNumber_ = get32(p);
  for (size_t i = 0; i < n; i++) {
    Drive& d = rows_[i];
    d.number = get32(p);
    d.startUtc = get32(p);
    d.seconds = get32(p);
    d.steps = get32(p);
    d.oldSteps = get32(p);
    d.samples = get32(p);
  }
  count_ = n;
  open_ = in[5] != 0;
  return true;
}

}  // namespace luna
