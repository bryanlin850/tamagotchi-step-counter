// Time formatting, stride to distance, ids, battery curve, time zones, settings, mood, stats.
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>

#include "../catwalk_egg/src/core/battery.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/device_config.h"
#include "../catwalk_egg/src/core/distance.h"
#include "../catwalk_egg/src/core/mood.h"
#include "../catwalk_egg/src/core/stats.h"
#include "../catwalk_egg/src/core/walk.h"
#include "check.h"

using namespace luna;

TEST(iso_time_matches_the_contract_example) {
  char s[kIsoTimeLen];
  formatIsoUtc(1792602000, s);
  CHECK_EQ(std::string(s), std::string("2026-10-21T17:00:00Z"));
  formatIsoUtc(0, s);
  CHECK_EQ(std::string(s), std::string("1970-01-01T00:00:00Z"));
  formatIsoUtc(kEarliestValidEpoch, s);
  CHECK_EQ(std::string(s), std::string("2026-01-01T00:00:00Z"));
}

TEST(civil_time_round_trips_through_leap_days) {
  CivilTime leap{2028, 2, 29, 23, 59, 59};
  uint32_t e = epochFromCivil(leap);
  CivilTime back = civilFromEpoch(e);
  CHECK_EQ(back.year, 2028);
  CHECK_EQ(back.month, 2u);
  CHECK_EQ(back.day, 29u);
  CHECK_EQ(back.second, 59u);
  CHECK_EQ(civilFromEpoch(e + 1).month, 3u);
  // Every day for 30 years agrees with libc's gmtime.
  for (uint32_t t = 1700000000; t < 1700000000u + 30u * 365 * 86400; t += 86400 + 3601) {
    time_t tt = t;
    struct tm g;
    gmtime_r(&tt, &g);
    CivilTime c = civilFromEpoch(t);
    if (c.year != g.tm_year + 1900 || c.month != unsigned(g.tm_mon + 1) || c.day != unsigned(g.tm_mday) ||
        c.hour != unsigned(g.tm_hour)) {
      CHECK(false);
      break;
    }
    CHECK_EQ(epochFromCivil(c), t);
  }
}

TEST(local_day_rolls_over_at_local_midnight) {
  // 2026-10-22T06:59:59Z is 23:59:59 the day before in Los Angeles (UTC-7).
  uint32_t justBefore = epochFromCivil({2026, 10, 22, 6, 59, 59});
  CHECK_EQ(localDay(justBefore, -7 * 3600) + 1, localDay(justBefore + 1, -7 * 3600));
  CHECK_EQ(localDay(justBefore, 0), localDay(justBefore + 1, 0));
}

TEST(distance_is_steps_times_stride) {
  CHECK_NEAR(distanceM(3120, 0.70f), 2184.0, 1e-3);
  CHECK_NEAR(distanceM(1000, 0.73f), 730.0, 1e-3);
  CHECK_NEAR(distanceM(0, 0.70f), 0.0, 1e-9);
  CHECK_NEAR(distanceM(1234, 0.6543f), 807.4, 1e-3);  // rounded to 0.1 m
}

TEST(a_nonsense_stride_falls_back_to_the_default) {
  CHECK_NEAR(effectiveStride(0.0f), kDefaultStrideM, 1e-6);
  CHECK_NEAR(effectiveStride(7.0f), kDefaultStrideM, 1e-6);
  CHECK_NEAR(effectiveStride(NAN), kDefaultStrideM, 1e-6);
  CHECK_NEAR(effectiveStride(0.81f), 0.81, 1e-6);
  CHECK_NEAR(distanceM(100, -1.0f), 70.0, 1e-3);
}


TEST(battery_curve) {
  CHECK_EQ(batteryPercent(4.25f), 100);
  CHECK_EQ(batteryPercent(4.20f), 100);
  CHECK_EQ(batteryPercent(3.80f), 42);
  CHECK_EQ(batteryPercent(3.85f), 52);
  CHECK_EQ(batteryPercent(3.30f), 0);
  CHECK_EQ(batteryPercent(3.10f), 0);
  CHECK_EQ(batteryPercent(0.4f), -1);  // USB with no cell
  CHECK_EQ(batteryPercent(5.0f), -1);
  int last = -1;
  for (float v = 3.0f; v <= 4.3f; v += 0.01f) {
    int p = batteryPercent(v);
    CHECK(p >= last);
    last = p;
  }
}

namespace {

// ChargeWatch fed a reading every 5 s, as the app does.
struct Feed {
  ChargeWatch w;
  uint32_t ms = 0;
  explicit Feed(bool onUsb = false) { w.begin(onUsb); }
  void add(int mv, int n = 1, bool settling = false) {
    for (int i = 0; i < n; i++, ms += 5000) w.add(mv, ms, settling);
  }
};

}  // namespace

TEST(plugging_in_lifts_the_battery_into_charging) {
  Feed f;
  f.add(3900, 12);
  CHECK(!f.w.charging());
  f.add(3900 + ChargeWatch::kJumpMv - 1);
  CHECK(!f.w.charging());
  f.add(3900 + ChargeWatch::kJumpMv);  // a charger at 1 A lifts it 100 to 350 mV
  CHECK(f.w.charging());
  const ChargeWatch::Change& c = f.w.lastChange();  // for the serial log
  CHECK(c.n == 1 && c.why == ChargeWatch::Why::Jump && c.mv == 3900 + ChargeWatch::kJumpMv && c.against == 3900);
  Feed none;
  none.add(-1, 12);  // no reading that can be a cell
  none.add(4200);
  CHECK(!none.w.charging());
}

TEST(load_changes_on_battery_are_not_charging) {
  Feed f;
  f.add(3880, 6);  // screen lit
  f.add(3905, 6);  // dark: the backlight's 15 to 25 mV come back
  f.add(3870);
  for (int mv = 3870; mv <= 3930; mv += 10) f.add(mv);  // back up after a heavier load
  CHECK(!f.w.charging());
}

TEST(the_battery_creeping_back_after_the_radio_is_not_charging) {
  Feed f;
  f.add(3900, 6);
  f.add(3820, 1, true);  // straight after Wi-Fi it reads low, and creeps back for a minute
  f.add(3860, 1, true);
  f.add(3880, 1, true);
  f.add(3895, 6);
  CHECK(!f.w.charging());  // 75 mV over the reading straight after the radio, which doesn't count
  f.add(3850, 1, true);
  f.add(3900 + ChargeWatch::kJumpMv, 1, true);  // plugged in meanwhile: that still shows
  CHECK(f.w.charging());
}

TEST(unplugging_ends_charging_and_one_low_reading_does_not) {
  Feed f;
  f.add(3800, 6);
  for (int mv = 4050; mv <= 4100; mv += 2) f.add(mv);  // plugged in, then climbing 24 mV a minute
  CHECK(f.w.charging());
  f.add(4100 - ChargeWatch::kDropMv);  // one low reading is noise
  f.add(4100);
  CHECK(f.w.charging());
  f.add(3850);  // unplugged: the charger's lift goes, and the board's load comes back
  CHECK(f.w.charging());
  f.add(3848);
  CHECK(!f.w.charging());
  CHECK(f.w.lastChange().n == 2 && f.w.lastChange().why == ChargeWatch::Why::Drop);
  CHECK(f.w.lastChange().mv == 3848 && f.w.lastChange().against == 4100);
  f.add(3846, 30);  // settling on battery
  CHECK(!f.w.charging());
  f.add(3846 + ChargeWatch::kJumpMv);  // and back on the charger
  CHECK(f.w.charging());
}

TEST(the_battery_level_holds_its_last_minute_when_readings_stop) {
  BatteryLevel l;
  CHECK_EQ(l.pct(0), BatteryLevel::kNone);
  for (uint32_t ms = 0; ms <= 60000; ms += 5000) l.add(ms == 30000 ? 14 : 28, ms);
  CHECK_EQ(l.pct(60000), 28);   // the dip is outvoted
  CHECK_EQ(l.pct(200000), 28);  // none for minutes: the last minute's level holds
  l.add(20, 200000);
  CHECK_EQ(l.pct(200000), 20);  // a fresh minute starts from the new reading
  l.clear();
  CHECK_EQ(l.pct(200000), BatteryLevel::kNone);
}

TEST(started_on_usb_it_charges_until_the_climb_stops) {
  Feed f(true);
  CHECK(f.w.charging());  // before any reading: the first screen shows the bolt
  CHECK(f.w.lastChange().n == 0);  // the boot line says so instead
  // Half a millivolt a reading, 6 mV a minute: never 5 mV at once, but a climb all the same.
  for (int i = 0; i < 12 * 30; i++) f.add(4000 + i / 2);
  CHECK(f.w.charging());
  // Topping off at 4.20 V, with a few millivolts of noise.
  const int topOff[] = {4200, 4196, 4204, 4198};
  for (uint32_t i = 0; i < ChargeWatch::kFlatMs / 5000; i++) f.add(topOff[i % 4]);
  CHECK(f.w.charging());
  f.add(4200);  // kFlatMs since it last climbed: the percentage is right again
  CHECK(!f.w.charging());
  CHECK(f.w.lastChange().n == 1 && f.w.lastChange().why == ChargeWatch::Why::Flat);
  CHECK(f.w.lastChange().against == 4200);
  f.add(4200, 30);
  CHECK(!f.w.charging());
}




TEST(the_mood_follows_the_time_between_walks) {
  const uint32_t h = 3600;
  CHECK(moodFor(false, UINT32_MAX, 8) == Mood::Sleeping);
  CHECK(moodFor(true, 0, 8) == Mood::Happy);
  CHECK(moodFor(true, 4 * h - 1, 8) == Mood::Happy);
  CHECK(moodFor(true, 4 * h, 8) == Mood::Content);
  CHECK(moodFor(true, 8 * h - 1, 8) == Mood::Content);
  CHECK(moodFor(true, 8 * h, 8) == Mood::Restless);
  CHECK(moodFor(true, 16 * h - 1, 8) == Mood::Restless);
  CHECK(moodFor(true, 16 * h, 8) == Mood::Sad);
  CHECK(moodFor(true, 1 * h, 1) == Mood::Restless);
  CHECK(moodFor(true, 100 * h, 72) == Mood::Restless);
  CHECK(moodFor(true, UINT32_MAX, 8) == Mood::Content);  // walked, but the clock can't say when
  CHECK_EQ(std::string(moodName(Mood::Restless)), std::string("restless"));
}

TEST(stats_keep_today_week_and_all_time) {
  DeviceStats s;
  Walk w{1000, 2000, 1000, 700.0f, 0};
  s.record(w, 100);
  s.record(w, 100);
  s.record(w, 103);
  CHECK_EQ(s.onDay(100).walks, 2u);
  CHECK_NEAR(s.onDay(100).distanceM, 1400.0, 1e-3);
  CHECK_EQ(s.onDay(101).walks, 0u);
  CHECK_EQ(s.lastSevenDays(103).walks, 3u);
  CHECK_EQ(s.lastSevenDays(106).walks, 3u);
  CHECK_EQ(s.lastSevenDays(107).walks, 1u);  // day 100 has dropped out of the window
  // Day 107 reuses day 100's slot.
  s.record(w, 107);
  CHECK_EQ(s.onDay(107).walks, 1u);
  CHECK_EQ(s.onDay(100).walks, 0u);
  // A late walk for a day the ring no longer holds still counts toward all time.
  s.record(w, 99);
  CHECK_EQ(s.allTime.walks, 5u);
  CHECK_EQ(s.onDay(107).walks, 1u);
  CHECK_EQ(s.lastWalkEnd, 2000u);
}

TEST(a_walk_from_an_unset_clock_counts_only_toward_all_time) {
  // The clock chip had lost its time: the walk is dated 2000-01-01, which is no real day.
  DeviceStats s;
  Walk lost{946684800, 946686600, 3000, 2100.0f, kWalkClockUnset};
  s.record(lost, 10957);
  CHECK_EQ(s.allTime.walks, 1u);
  CHECK_EQ(s.allTime.steps, 3000u);
  CHECK_EQ(s.onDay(10957).walks, 0u);
  CHECK_EQ(s.lastWalkEnd, 0u);  // not "last walk 26 years ago"
}
