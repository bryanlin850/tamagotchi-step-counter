// civil_time.h
// UTC calendar <-> Unix epoch conversion and ISO 8601 formatting, without libc time zones.
// The clock chip stores calendar fields; the backend wants "2026-10-21T17:00:00Z".
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

struct CivilTime {
  int year;         // e.g. 2026
  unsigned month;   // 1-12
  unsigned day;     // 1-31
  unsigned hour;    // 0-23
  unsigned minute;  // 0-59
  unsigned second;  // 0-59
};

// Anything before this is a clock that was never set (the PCF85063 resets to 2000-01-01).
constexpr uint32_t kEarliestValidEpoch = 1767225600;  // 2026-01-01T00:00:00Z

int64_t daysFromCivil(int year, unsigned month, unsigned day);
uint32_t epochFromCivil(const CivilTime& t);
CivilTime civilFromEpoch(uint32_t epoch);

// Local day number (days since 1970-01-01 in local time), for "today" totals.
int32_t localDay(uint32_t epoch, int32_t utcOffsetS);

struct ClockText {
  char hm[8];
  const char* period;  // AM/PM, or empty for 24-hour time
};
ClockText formatClockTime(uint16_t minutes, bool clock24);

constexpr size_t kIsoTimeLen = 21;  // "2026-10-21T17:00:00Z" plus the terminator
void formatIsoUtc(uint32_t epoch, char out[kIsoTimeLen]);

}  // namespace luna
