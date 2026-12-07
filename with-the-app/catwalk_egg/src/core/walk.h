// walk.h
// One finished walk, as stored in the flash queue and uploaded to /ingest.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

enum WalkFlags : uint32_t {
  // The clock chip had lost its time when the walk started, so the timestamps are on a wrong
  // timeline. Sync shifts them once it knows the real time, and never uploads them before that.
  kWalkClockUnset = 1u << 0,
};

struct Walk {
  uint32_t startEpoch;  // UTC seconds
  uint32_t endEpoch;
  uint32_t steps;
  float distanceM;
  uint32_t flags;

  uint32_t durationS() const { return endEpoch > startEpoch ? endEpoch - startEpoch : 0; }
  bool clockUnset() const { return flags & kWalkClockUnset; }
};

// The backend's device id rule: ^[a-z0-9][a-z0-9-]{2,39}$
bool deviceIdIsValid(const char* id);

// "dogtama-7f3a" from the last two bytes of the chip's MAC: the id of an egg from before 1.1.0.
constexpr size_t kDeviceIdMax = 41;  // 40 characters plus the terminator
void makeDeviceId(const char* prefix, const uint8_t mac[6], char out[kDeviceIdMax]);
// "dogtama-24587cd17f3a" from the whole Wi-Fi MAC, the twelve digits pairing sends as "mac": the id
// of an egg that starts on 1.1.0 or later. Four digits could be guessed and claimed by a stranger;
// with all twelve the backend can tell that the id is the egg's own.
void makeFullDeviceId(const char* prefix, const uint8_t wifiMac[6], char out[kDeviceIdMax]);
// The id an egg takes the first time this firmware starts on it, and keeps (the board saves it).
// One that has run an earlier firmware keeps the short id: its row, its history and its token are
// under it. A new egg takes the full one.
void firstDeviceId(const char* prefix, const uint8_t chipMac[6], const uint8_t wifiMac[6], bool usedBefore,
                   char out[kDeviceIdMax]);

// walk_id = "<device_id>-<start epoch>", the walks table's primary key, so a re-upload of the same
// walk can never create a second row.
constexpr size_t kWalkIdMax = kDeviceIdMax + 11;
void formatWalkId(const char* deviceId, uint32_t startEpoch, char out[kWalkIdMax]);

}  // namespace luna
