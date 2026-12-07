// rings.h
// When a reminder rings on the egg (docs/v1-sync-contract.md, sections 5 and 9), by the rule the
// phone's notifications go by: the latest of a group's times that has come rings once, in the
// hour after it, unless a check-off skips it (a walk, for the walk group). A check-off skips the
// time it is nearest to: one after the halfway point since the time before, and at most 3 hours
// before it, or any time after it.
//
// Times here are local seconds: a UTC epoch plus the zone's offset, so a day starts at a multiple
// of 86,400.
#pragma once

#include <stdint.h>

#include "care.h"

namespace luna {

constexpr int64_t kRingMakeUpS = 3600;       // a time the egg missed (asleep, on a walk) still rings this long after
constexpr int64_t kRingSkipMaxS = 3 * 3600;  // the most a check-off before a time skips it by
constexpr int64_t kPreSyncS = 5 * 60;        // the quiet sync before each time, for the app's check-offs

// The latest of the group's times at or before `now`, and the one before that (local seconds).
// False for a group with no times.
bool latestTime(const ReminderTimes& t, int64_t now, int64_t& at, int64_t& previous);

// The first of the group's times after `now` (local seconds), or 0 for a group with no times.
int64_t nextTime(const ReminderTimes& t, int64_t now);

// The earliest check-off that skips `at`, one of the group's times (local seconds): halfway back to
// the time before it, and at most 3 hours before it.
int64_t skipsFrom(const ReminderTimes& t, int64_t at);

// The time to ring now (local seconds), or 0: the latest time, if it came under an hour ago, the
// group is on, it hasn't rung yet (rangFor < it) and no check-off skips it. lastCheck: the latest
// check-off, local seconds, 0 for none.
int64_t ringDue(const ReminderTimes& t, int64_t now, int64_t lastCheck, int64_t rangFor);

// The latest time still waiting on a check-off: on, under an hour ago and not skipped, rung or
// not. 0 for none. What the idle screen's reminder bubble shows.
int64_t ringWaiting(const ReminderTimes& t, int64_t now, int64_t lastCheck);

}  // namespace luna
