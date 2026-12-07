// stats.h
// The few totals the egg shows on its own stats screen: today, the last seven days and all time.
// The app has the full history from the cloud; these only need to survive a power-off.
#pragma once

#include <stdint.h>

#include "walk.h"

namespace luna {

struct Totals {
  uint32_t walks = 0;
  uint32_t steps = 0;
  float distanceM = 0;
};

struct DeviceStats {
  static constexpr uint32_t kVersion = 1;
  static constexpr int kDays = 7;

  uint32_t version = kVersion;
  Totals allTime;
  uint32_t lastWalkEnd = 0;  // UTC epoch, 0 = never
  // One slot per local day, slot = day % 7; a slot holding an older day is stale.
  int32_t slotDay[kDays] = {-1, -1, -1, -1, -1, -1, -1};
  Totals slot[kDays];

  // `day` is the local day the walk started on (see localDay()).
  void record(const Walk& w, int32_t day);
  Totals onDay(int32_t day) const;
  Totals lastSevenDays(int32_t today) const;
};

}  // namespace luna
