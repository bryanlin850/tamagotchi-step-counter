// networks.h
// The Wi-Fi networks the egg knows, kept in its flash: home plus each friend's phone hotspot. The
// egg joins the strongest one it can see and remembers which one it used last.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

constexpr size_t kSsidMax = 33;  // 32 bytes, the 802.11 limit, plus the terminator
constexpr size_t kPassMax = 65;  // a 63-character passphrase or a 64-hex-digit key, plus the terminator

// A name of 1 to 32 bytes; a password that is empty (an open network), 8 to 63 printable ASCII
// characters, or 64 hex digits, as WPA2 allows.
bool ssidIsValid(const char* ssid);
bool passIsValid(const char* pass);

struct SavedNetwork {
  char ssid[kSsidMax];
  char pass[kPassMax];
};

class NetworkList {
 public:
  static constexpr size_t kCapacity = 8;
  static constexpr size_t kMaxBlobBytes =
      5 + kCapacity * (2 + (kSsidMax - 1) + (kPassMax - 1)) + 1 + (kSsidMax - 1) + 4 + 4;

  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  const SavedNetwork& operator[](size_t i) const { return nets_[i]; }
  int find(const char* ssid) const;  // -1 when it is not saved

  // Saves a network, or changes the password of the one with that name. False when the name or
  // password is not valid, or the list is full.
  bool add(const char* ssid, const char* pass);
  // Saves the network setup mode joined at the front of the list, where the backend keeps its
  // newest; one already saved moves there with the new password. A full list drops its last one.
  bool addNewest(const char* ssid, const char* pass);
  bool remove(const char* ssid);
  // Empties the list, last used and revision too.
  void clear();

  // The network the last sync joined, or "" before the first one.
  const char* lastUsed() const { return lastUsed_; }
  // True when that changed.
  bool setLastUsed(const char* ssid);

  // The backend's revision of the list this one came from (docs/v1-sync-contract.md, section 2):
  // 0 until a sync brings a list. It is in the same flash blob as the list, so the two are only
  // ever saved together.
  uint32_t rev() const { return rev_; }
  void setRev(uint32_t rev) { rev_ = rev; }

  // Flash format: "LWN" + version byte, u8 count, then per network a u8 length and the name, a u8
  // length and the password, then the last used name the same way, then (from version 2) the
  // revision as a u32, then a CRC-32. Version 1 blobs load with revision 0. On any mismatch the
  // list is left empty and deserialize() returns false.
  size_t serialize(uint8_t* out, size_t cap) const;
  bool deserialize(const uint8_t* in, size_t len);

 private:
  SavedNetwork nets_[kCapacity];
  size_t count_ = 0;
  char lastUsed_[kSsidMax] = "";
  uint32_t rev_ = 0;
};

struct SeenNetwork {
  const char* ssid;
  int rssi;
};

// Fills `order` (room for NetworkList::kCapacity) with indexes into `known`: the ones seen in the
// scan, strongest first, then the rest in list order (a hotspot sometimes misses the scan and
// answers anyway). Returns the count.
size_t orderNetworks(const NetworkList& known, const SeenNetwork* seen, size_t seenCount, size_t* order);

}  // namespace luna
