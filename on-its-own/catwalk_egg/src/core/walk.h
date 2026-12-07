// walk.h
// One finished walk (a dog's, which the stats and finds still know about).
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

}  // namespace luna
