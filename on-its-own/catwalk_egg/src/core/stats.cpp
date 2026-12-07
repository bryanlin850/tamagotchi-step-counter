#include "stats.h"

namespace luna {

namespace {

int slotFor(int32_t day) { return ((day % DeviceStats::kDays) + DeviceStats::kDays) % DeviceStats::kDays; }

void add(Totals& t, const Walk& w) {
  t.walks++;
  t.steps += w.steps;
  t.distanceM += w.distanceM;
}

}  // namespace

void DeviceStats::record(const Walk& w, int32_t day) {
  add(allTime, w);
  if (w.clockUnset()) return;  // its date is unknown (the clock chip read 2000-01-01), so no day gets it
  if (w.endEpoch > lastWalkEnd) lastWalkEnd = w.endEpoch;
  int s = slotFor(day);
  if (slotDay[s] != day) {
    if (slotDay[s] > day) return;  // older than anything the ring still holds
    slotDay[s] = day;
    slot[s] = Totals();
  }
  add(slot[s], w);
}

Totals DeviceStats::onDay(int32_t day) const {
  int s = slotFor(day);
  return slotDay[s] == day ? slot[s] : Totals();
}

Totals DeviceStats::lastSevenDays(int32_t today) const {
  Totals sum;
  for (int i = 0; i < kDays; i++) {
    if (slotDay[i] > today - kDays && slotDay[i] <= today) {
      sum.walks += slot[i].walks;
      sum.steps += slot[i].steps;
      sum.distanceM += slot[i].distanceM;
    }
  }
  return sum;
}

}  // namespace luna
