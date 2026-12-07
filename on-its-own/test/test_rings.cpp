// When a reminder rings on the egg (rings.h), and the egg around it: the ring screen and its sound,
// LATER and the bubble, check-offs that skip a time, the quiet sync before each time and a dog egg
// kept on for its reminders. The screens themselves are drawn at the end.
#include <stdio.h>
#include <stdlib.h>

#include <functional>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/rings.h"
#include "../catwalk_egg/src/core/screen_kit.h"
#include "../catwalk_egg/src/core/screens.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr int32_t kOffset = -7 * 3600;  // the fake clock's
constexpr int64_t kDay = 86400;

// UTC for a local time on 2026-10-26, or the days after it.
uint32_t localAt(int hour, int minute = 0, int dayAfter = 0) {
  int64_t day = daysFromCivil(2026, 10, 26) + dayAfter;
  return static_cast<uint32_t>(day * 86400 + hour * 3600 + minute * 60 - kOffset);
}
// Local seconds, as rings.h counts them, for a time on that day.
int64_t local(int hour, int minute = 0, int dayAfter = 0) { return static_cast<int64_t>(localAt(hour, minute, dayAfter)) + kOffset; }

ReminderTimes times(std::initializer_list<uint16_t> minutes, bool on = true) {
  ReminderTimes t;
  std::vector<uint16_t> v(minutes);
  t.assign(v.data(), v.size());
  t.on = on;
  return t;
}

const uint8_t kWalkBit = 1 << static_cast<int>(Remind::Walk), kFoodBit = 1 << static_cast<int>(Remind::Food),
              kLitterBit = 1 << static_cast<int>(Remind::Litter);


}  // namespace

// ---------------------------------------------------------------- rings.h

TEST(the_latest_and_next_reminder_times_wrap_round_midnight) {
  ReminderTimes t = times({11 * 60, 19 * 60, 22 * 60});
  int64_t at, previous;
  CHECK(latestTime(t, local(12, 0), at, previous));
  CHECK_EQ(at, local(11, 0));
  CHECK_EQ(previous, local(22, 0) - kDay);  // last night's
  CHECK(latestTime(t, local(0, 30), at, previous));
  CHECK_EQ(at, local(22, 0) - kDay);
  CHECK_EQ(previous, local(19, 0) - kDay);
  CHECK(latestTime(t, local(11, 0), at, previous));  // the time itself has come
  CHECK_EQ(at, local(11, 0));
  CHECK_EQ(nextTime(t, local(11, 0)), local(19, 0));
  CHECK_EQ(nextTime(t, local(23, 0)), local(11, 0, 1));
  // One time a day: the one before is yesterday's.
  ReminderTimes once = times({8 * 60});
  CHECK(latestTime(once, local(9, 0), at, previous));
  CHECK_EQ(previous, at - kDay);
  CHECK_EQ(skipsFrom(once, local(8, 0)), local(5, 0));  // at most 3 h before
  ReminderTimes none;
  CHECK(!latestTime(none, local(9, 0), at, previous));
  CHECK_EQ(nextTime(none, local(9, 0)), 0);
}

TEST(a_time_rings_once_in_the_hour_after_it) {
  ReminderTimes t = times({8 * 60});
  CHECK_EQ(ringDue(t, local(7, 59), 0, 0), 0);
  CHECK_EQ(ringDue(t, local(8, 0), 0, 0), local(8, 0));
  CHECK_EQ(ringDue(t, local(8, 59), 0, 0), local(8, 0));  // missed while asleep: it makes up
  CHECK_EQ(ringDue(t, local(9, 0), 0, 0), 0);             // an hour on: too late
  CHECK_EQ(ringDue(t, local(8, 10), 0, local(8, 0)), 0);   // rung already
  CHECK_EQ(ringWaiting(t, local(8, 10), 0), local(8, 0));  // still waiting on a check-off, rung or not
  // Just after midnight, last night's 23:30.
  ReminderTimes late = times({23 * 60 + 30});
  CHECK_EQ(ringDue(late, local(0, 10, 1), 0, 0), local(23, 30));
  CHECK_EQ(ringDue(times({8 * 60}, false), local(8, 0), 0, 0), 0);  // switched off
  CHECK_EQ(ringDue(ReminderTimes(), local(8, 0), 0, 0), 0);
}

TEST(a_check_off_skips_the_time_it_is_nearest_to) {
  // 8:00 and 18:00: a check-off from 5:00 (3 h, under halfway back) skips 8:00, as does one after it.
  ReminderTimes t = times({8 * 60, 18 * 60});
  CHECK_EQ(ringDue(t, local(8, 0), local(5, 1), 0), 0);
  CHECK_EQ(ringDue(t, local(8, 0), local(4, 59), 0), local(8, 0));
  CHECK_EQ(ringWaiting(t, local(8, 20), local(8, 10)), 0);  // fed after it rang: no longer waiting
  // 8:00 and 9:00: halfway is 8:30. A check-off at 8:20 is 8:00's, so 9:00 still rings.
  ReminderTimes close = times({8 * 60, 9 * 60});
  CHECK_EQ(ringDue(close, local(9, 0), local(8, 20), 0), local(9, 0));
  CHECK_EQ(ringDue(close, local(9, 0), local(8, 31), 0), 0);
  CHECK_EQ(skipsFrom(close, local(9, 0)), local(8, 30));
}

// ---------------------------------------------------------------- the egg














// ---------------------------------------------------------------- the screens

namespace {

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};





}  // namespace





