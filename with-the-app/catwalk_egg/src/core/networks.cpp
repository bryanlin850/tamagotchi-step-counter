#include "networks.h"

#include <limits.h>
#include <string.h>

#include "walk_queue.h"  // crc32

namespace luna {

namespace {

constexpr uint8_t kMagic[3] = {'L', 'W', 'N'};
constexpr uint8_t kVersion = 2;  // 1 had no revision

bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

void copy(char* dst, const char* src, size_t cap) {
  strncpy(dst, src, cap);
  dst[cap - 1] = '\0';
}

// A u8 length and the bytes; false when there is no room.
bool putString(uint8_t* out, size_t cap, size_t& at, const char* s) {
  size_t n = strlen(s);
  if (n > 255 || at + 1 + n > cap) return false;
  out[at++] = static_cast<uint8_t>(n);
  memcpy(out + at, s, n);
  at += n;
  return true;
}

bool getString(const uint8_t* in, size_t len, size_t& at, char* out, size_t cap) {
  if (at >= len) return false;
  size_t n = in[at++];
  if (n >= cap || at + n > len) return false;
  memcpy(out, in + at, n);
  out[n] = '\0';
  at += n;
  return true;
}

}  // namespace

bool ssidIsValid(const char* ssid) {
  if (!ssid) return false;
  size_t n = strlen(ssid);
  return n >= 1 && n < kSsidMax;
}

bool passIsValid(const char* pass) {
  if (!pass) return false;
  size_t n = strlen(pass);
  if (n == 0) return true;
  if (n == 64) {
    for (size_t i = 0; i < n; i++)
      if (!isHex(pass[i])) return false;
    return true;
  }
  if (n < 8 || n > 63) return false;
  for (size_t i = 0; i < n; i++)
    if (pass[i] < 0x20 || pass[i] > 0x7e) return false;
  return true;
}

int NetworkList::find(const char* ssid) const {
  if (!ssid) return -1;
  for (size_t i = 0; i < count_; i++)
    if (strcmp(nets_[i].ssid, ssid) == 0) return static_cast<int>(i);
  return -1;
}

bool NetworkList::add(const char* ssid, const char* pass) {
  if (!ssidIsValid(ssid) || !passIsValid(pass)) return false;
  int i = find(ssid);
  if (i < 0) {
    if (count_ == kCapacity) return false;
    i = static_cast<int>(count_++);
    copy(nets_[i].ssid, ssid, kSsidMax);
  }
  copy(nets_[i].pass, pass, kPassMax);
  return true;
}

bool NetworkList::addNewest(const char* ssid, const char* pass) {
  if (!ssidIsValid(ssid) || !passIsValid(pass)) return false;
  int i = find(ssid);
  size_t from = i >= 0 ? static_cast<size_t>(i) : count_ < kCapacity ? count_ : kCapacity - 1;
  if (i < 0 && count_ == kCapacity && strcmp(lastUsed_, nets_[from].ssid) == 0) lastUsed_[0] = '\0';  // dropped
  memmove(&nets_[1], &nets_[0], from * sizeof(SavedNetwork));  // over the old copy, or the dropped one
  if (i < 0 && count_ < kCapacity) count_++;
  memset(&nets_[0], 0, sizeof(SavedNetwork));
  copy(nets_[0].ssid, ssid, kSsidMax);
  copy(nets_[0].pass, pass, kPassMax);
  return true;
}

bool NetworkList::remove(const char* ssid) {
  int i = find(ssid);
  if (i < 0) return false;
  memset(nets_[i].pass, 0, kPassMax);  // don't leave the password behind in RAM
  memmove(&nets_[i], &nets_[i + 1], (count_ - i - 1) * sizeof(SavedNetwork));
  count_--;
  memset(&nets_[count_], 0, sizeof(SavedNetwork));
  if (strcmp(lastUsed_, ssid) == 0) lastUsed_[0] = '\0';
  return true;
}

void NetworkList::clear() {
  memset(nets_, 0, sizeof(nets_));
  count_ = 0;
  lastUsed_[0] = '\0';
  rev_ = 0;
}

bool NetworkList::setLastUsed(const char* ssid) {
  if (!ssidIsValid(ssid) || strcmp(lastUsed_, ssid) == 0) return false;
  copy(lastUsed_, ssid, kSsidMax);
  return true;
}

size_t NetworkList::serialize(uint8_t* out, size_t cap) const {
  if (cap < 5) return 0;
  memcpy(out, kMagic, 3);
  out[3] = kVersion;
  out[4] = static_cast<uint8_t>(count_);
  size_t at = 5;
  for (size_t i = 0; i < count_; i++)
    if (!putString(out, cap, at, nets_[i].ssid) || !putString(out, cap, at, nets_[i].pass)) return 0;
  if (!putString(out, cap, at, lastUsed_) || at + 8 > cap) return 0;
  for (int b = 0; b < 4; b++) out[at++] = (rev_ >> (8 * b)) & 0xFF;
  uint32_t crc = crc32(out, at);
  for (int b = 0; b < 4; b++) out[at++] = (crc >> (8 * b)) & 0xFF;
  return at;
}

bool NetworkList::deserialize(const uint8_t* in, size_t len) {
  clear();
  if (len < 5 + 1 + 4 || memcmp(in, kMagic, 3) != 0 || in[3] < 1 || in[3] > kVersion) return false;
  const bool hasRev = in[3] >= 2;
  size_t body = len - 4;
  uint32_t crc = 0;
  for (int b = 0; b < 4; b++) crc |= static_cast<uint32_t>(in[body + b]) << (8 * b);
  if (crc32(in, body) != crc) return false;
  size_t n = in[4], at = 5;
  if (n > kCapacity) return false;
  for (size_t i = 0; i < n; i++) {
    SavedNetwork& net = nets_[i];
    if (!getString(in, body, at, net.ssid, kSsidMax) || !getString(in, body, at, net.pass, kPassMax) ||
        !ssidIsValid(net.ssid) || !passIsValid(net.pass)) {
      clear();
      return false;
    }
    count_ = i + 1;
  }
  if (!getString(in, body, at, lastUsed_, kSsidMax) || at + (hasRev ? 4 : 0) != body) {
    clear();
    return false;
  }
  if (hasRev)
    for (int b = 0; b < 4; b++) rev_ |= static_cast<uint32_t>(in[at + b]) << (8 * b);
  return true;
}

size_t orderNetworks(const NetworkList& known, const SeenNetwork* seen, size_t seenCount, size_t* order) {
  // Best RSSI per known network; INT_MIN = not seen.
  int best[NetworkList::kCapacity];
  size_t knownCount = known.size();
  for (size_t k = 0; k < knownCount; k++) {
    best[k] = INT_MIN;
    for (size_t s = 0; s < seenCount; s++)
      if (seen[s].ssid && strcmp(seen[s].ssid, known[k].ssid) == 0 && seen[s].rssi > best[k]) best[k] = seen[s].rssi;
  }
  // Insertion sort, stable, so equal signals and unseen networks keep the order they were saved in.
  for (size_t k = 0; k < knownCount; k++) {
    size_t j = k;
    while (j > 0 && best[order[j - 1]] < best[k]) {
      order[j] = order[j - 1];
      j--;
    }
    order[j] = k;
  }
  return knownCount;
}

}  // namespace luna
