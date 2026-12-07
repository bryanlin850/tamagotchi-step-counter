#include "rings.h"

namespace luna {

namespace {

constexpr int64_t kDayS = 86400;

int64_t dayStart(int64_t t) { return (t >= 0 ? t / kDayS : (t - kDayS + 1) / kDayS) * kDayS; }

}  // namespace

bool latestTime(const ReminderTimes& t, int64_t now, int64_t& at, int64_t& previous) {
  if (t.count == 0) return false;
  const int64_t today = dayStart(now);
  at = previous = INT64_MIN;
  // Today's times, yesterday's and the day before's: the latest at or before now, and the latest
  // before that (yesterday's last time, for the first of today).
  for (int d = 0; d <= 2; d++) {
    for (int i = 0; i < t.count; i++) {
      int64_t s = today - d * kDayS + static_cast<int64_t>(t.at[i]) * 60;
      if (s <= now && s > at) at = s;
    }
  }
  for (int d = 0; d <= 2; d++) {
    for (int i = 0; i < t.count; i++) {
      int64_t s = today - d * kDayS + static_cast<int64_t>(t.at[i]) * 60;
      if (s < at && s > previous) previous = s;
    }
  }
  return true;
}

int64_t nextTime(const ReminderTimes& t, int64_t now) {
  if (t.count == 0) return 0;
  const int64_t today = dayStart(now);
  for (int d = 0; d <= 1; d++)
    for (int i = 0; i < t.count; i++) {  // in order: the first after now is the next
      int64_t s = today + d * kDayS + static_cast<int64_t>(t.at[i]) * 60;
      if (s > now) return s;
    }
  return 0;
}

int64_t skipsFrom(const ReminderTimes& t, int64_t at) {
  int64_t latest, previous;
  if (!latestTime(t, at, latest, previous)) return at;
  int64_t window = (latest - previous) / 2;
  if (window > kRingSkipMaxS) window = kRingSkipMaxS;
  return latest - window;
}

int64_t ringWaiting(const ReminderTimes& t, int64_t now, int64_t lastCheck) {
  int64_t at, previous;
  if (!t.on || !latestTime(t, now, at, previous) || now - at >= kRingMakeUpS) return 0;
  if (lastCheck && lastCheck >= skipsFrom(t, at)) return 0;  // nearest to this time, or after it
  return at;
}

int64_t ringDue(const ReminderTimes& t, int64_t now, int64_t lastCheck, int64_t rangFor) {
  int64_t at = ringWaiting(t, now, lastCheck);
  return at && rangFor < at ? at : 0;
}

}  // namespace luna
