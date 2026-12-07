// sha256.h
// SHA-256 (FIPS 180-4): the hash of the upload token the egg shows the phone while pairing
// (pairing.h), and the check on a firmware update before the egg boots it (ota.h), which goes
// through Sha256 a piece at a time. Plain C++ so it runs in the host tests.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

constexpr size_t kSha256Bytes = 32;
void sha256(const uint8_t* data, size_t len, uint8_t out[kSha256Bytes]);

// The same, fed in pieces of any size.
class Sha256 {
 public:
  Sha256() { reset(); }
  void reset();
  void add(const uint8_t* data, size_t len);
  void finish(uint8_t out[kSha256Bytes]);  // then reset() before the next

 private:
  uint32_t h_[8];
  uint8_t block_[64];
  size_t used_ = 0;    // bytes waiting in block_
  uint64_t total_ = 0;  // bytes added
};

}  // namespace luna
