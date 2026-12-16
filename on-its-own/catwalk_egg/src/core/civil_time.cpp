#include "civil_time.h"

#include <stdio.h>

namespace luna {

// Howard Hinnant's days_from_civil / civil_from_days, valid far beyond the uint32 epoch range.
int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

uint32_t epochFromCivil(const CivilTime& t) {
  int64_t days = daysFromCivil(t.year, t.month, t.day);
  int64_t s = days * 86400 + t.hour * 3600 + t.minute * 60 + t.second;
  if (s < 0) return 0;
  if (s > static_cast<int64_t>(UINT32_MAX)) return UINT32_MAX;
  return static_cast<uint32_t>(s);
}

CivilTime civilFromEpoch(uint32_t epoch) {
  int64_t z = epoch / 86400 + 719468;
  uint32_t secs = epoch % 86400;
  const int64_t era = z / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  CivilTime t;
  t.day = doy - (153 * mp + 2) / 5 + 1;
  t.month = mp < 10 ? mp + 3 : mp - 9;
  t.year = static_cast<int>(yoe + era * 400) + (t.month <= 2);
  t.hour = secs / 3600;
  t.minute = (secs / 60) % 60;
  t.second = secs % 60;
  return t;
}

int32_t localDay(uint32_t epoch, int32_t utcOffsetS) {
  int64_t local = static_cast<int64_t>(epoch) + utcOffsetS;
  int64_t day = local / 86400;
  if (local < 0 && local % 86400 != 0) day--;
  return static_cast<int32_t>(day);
}

ClockText formatClockTime(uint16_t minutes, bool clock24) {
  ClockText result{};
  const unsigned h24 = minutes / 60 % 24;
  const unsigned m = minutes % 60;
  if (clock24) {
    snprintf(result.hm, sizeof(result.hm), "%02u:%02u", h24, m);
    result.period = "";
  } else {
    snprintf(result.hm, sizeof(result.hm), "%u:%02u", h24 % 12 ? h24 % 12 : 12, m);
    result.period = h24 < 12 ? "AM" : "PM";
  }
  return result;
}

void formatIsoUtc(uint32_t epoch, char out[kIsoTimeLen]) {
  CivilTime t = civilFromEpoch(epoch);
  snprintf(out, kIsoTimeLen, "%04d-%02u-%02uT%02u:%02u:%02uZ", t.year, t.month, t.day, t.hour, t.minute,
           t.second);
}

}  // namespace luna
