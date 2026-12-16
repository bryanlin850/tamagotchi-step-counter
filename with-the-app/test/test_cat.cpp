// A cat egg through whole days on fake hardware: counting, saving, syncing and switching off.
#include <ArduinoJson.h>

#include <algorithm>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr int32_t kOffset = -7 * 3600;  // the fake clock's

// UTC for a local time on 2026-10-26 (a Monday), or the days after it.
uint32_t localAt(int hour, int minute = 0, int dayAfter = 0) {
  int64_t day = daysFromCivil(2026, 10, 26) + dayAfter;
  return static_cast<uint32_t>(day * 86400 + hour * 3600 + minute * 60 - kOffset);
}

struct CatRig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  bool stress = false;  // set before app: a BATTERY_STRESS build
  App app;

  explicit CatRig(int hour = 9, int minute = 0, bool batteryStress = false)
      : stress(batteryStress),
        app{AppDeps{clock, steps, storage, net, radio, board, ui},
            Identity{"dogtama-4b8c", "0.2.0", {}, "3c8427e24b8c",
                     0, "standard", stress}} {
    t.epoch = localAt(hour, minute);
    net.ntpAfterMs = -1;  // the clock is right; a sync leaves it alone
    storage.pair();
    storage.makeCat();
    storage.lastCheckIn = t.epoch;  // checked in just now
  }
  void boot() {
    app.begin(t.ms, true);
    run(500);  // let go of the power-on press
  }
  // 10 ms a loop, as test_app.cpp's.
  void run(uint32_t ms, bool bootDown = false, bool pwrDown = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{bootDown, pwrDown};
      if (app.touchActive()) in.touch = touch;
      app.update(t.ms, in);
    }
  }
  // A second a loop, for hours with nothing pressed (the cat reads its steps once a second).
  void idle(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 1000) {
      t.advance(1000);
      app.update(t.ms, Inputs{false, false});
    }
  }
  void tap(int x, int y) {
    run(80, false, false, Touch{true, static_cast<int16_t>(x), static_cast<int16_t>(y)});
    run(100);
  }
  void pressBoot(uint32_t ms = 100) {
    run(ms, true);
    run(100);
  }
  void pressPwr(uint32_t ms = 100) {
    run(ms, false, true);
    run(100);
  }
  void dark() { run(App::kScreenTimeoutMs + 100); }
  size_t daysSent(size_t body) const {
    JsonDocument d;
    deserializeJson(d, net.bodies.at(body));
    return d["days"].size();
  }
};

}  // namespace

// While steps come in and someone looks, he trots, and the screen hears the pace from the step
// counter at every refresh to keep him in step (test_cat_screens: the_trotting_cat_keeps_step...).
TEST(the_trotting_cat_hears_the_owners_pace) {
  CatRig r;
  r.boot();
  r.steps.pace = 540;
  r.run(App::kRefreshMs + 10);
  CHECK(!r.ui.idle.moving);
  CHECK_EQ(r.ui.idle.stepMs, 0u);  // standing: no pace to keep
  r.steps.count += 12;
  r.run(App::kRefreshMs + 10);
  CHECK(r.ui.idle.moving);
  CHECK_EQ(r.ui.idle.stepMs, 540u);
  r.steps.pace = 610;
  r.steps.count += 2;
  r.run(App::kRefreshMs + 10);
  CHECK_EQ(r.ui.idle.stepMs, 610u);
}

TEST(a_cat_counts_steps_all_day_and_never_switches_itself_off) {
  CatRig r;
  r.boot();
  CHECK(r.app.counting());
  CHECK(r.steps.running);
  CHECK(r.steps.allDay);  // the person's detector settings
  CHECK(r.ui.style.pet == Pet::Cat);
  r.dark();
  r.idle(30 * 60000);
  CHECK(!r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.canSleep());  // light sleep between reads
  r.steps.count += 1500;
  r.idle(2000);
  CHECK_EQ(r.app.stepLog().today().steps, 1500u);
  CHECK_EQ(r.app.stepLog().today().hours[9], 1500);
  CHECK_EQ(r.app.stepLog().today().goal, 10000u);
  CHECK_EQ(r.app.stepLog().today().day, localDay(r.t.epoch, kOffset));
  CHECK_EQ(r.net.connects, 0);  // the last check-in was this morning
}

// Only a dog's walk keeps the screen lit with steps: a cat counts all day, and his screen still goes
// dark 30 s after the last press however much his person walks, and steps don't light it.
TEST(a_cats_steps_neither_keep_the_screen_lit_nor_light_it) {
  CatRig r;
  r.boot();
  for (int s = 0; s < 40; s++) {
    r.run(1000);
    r.steps.count += 2;
  }
  CHECK(!r.app.screenOn());
  r.steps.count += 200;
  r.idle(10000);
  CHECK(!r.app.screenOn());
  CHECK(r.app.canSleep());
  CHECK_EQ(r.app.stepLog().today().steps, 280u);
}

TEST(a_dog_still_counts_only_on_walks_and_switches_off_idle) {
  CatRig r;
  r.storage.makeDog();
  r.storage.remindersOff();  // with a reminder on it stays on for it (test_rings.cpp)
  r.boot();
  CHECK(!r.app.counting());
  CHECK(!r.steps.running);
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(r.board.poweredOff);
}

TEST(a_cat_syncs_quietly_every_two_hours) {
  CatRig r;
  r.boot();
  r.dark();
  r.idle(115 * 60000);
  CHECK_EQ(r.net.connects, 0);
  r.idle(10 * 60000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(!r.app.screenOn());  // dark, and no beep
  CHECK(std::find(r.board.beeps.begin(), r.board.beeps.end(), Beep::Ok) == r.board.beeps.end());
  CHECK_EQ(r.daysSent(0), 1u);  // today, so far
  CHECK(r.net.bodies.at(0).find("on_screen") == std::string::npos);  // no notification for it
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  r.idle(100 * 60000);
  CHECK_EQ(r.net.connects, 1);
  r.idle(25 * 60000);
  CHECK_EQ(r.net.connects, 2);
}

TEST(a_failed_sync_waits_two_hours_before_the_next_quiet_one) {
  CatRig r;
  r.storage.lastCheckIn = 0;  // never: one as soon as the screen goes dark
  r.net.wifiUp = false;
  r.boot();
  r.dark();
  r.idle(2000);
  CHECK_EQ(r.net.connects, 1);
  r.idle(60 * 60000);
  CHECK_EQ(r.net.connects, 1);
  r.idle(61 * 60000);
  CHECK_EQ(r.net.connects, 2);
}

TEST(under_15_percent_only_pwr_syncs) {
  CatRig r;
  r.storage.lastCheckIn = 0;
  r.board.battery = 14;
  r.boot();
  r.dark();
  r.idle(3 * 3600000);
  CHECK_EQ(r.net.connects, 0);
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
}

TEST(reaching_the_goal_chirps_shows_fed_and_syncs_once_dark) {
  CatRig r;
  r.boot();
  int saves = r.storage.todaySaves;
  r.steps.count = 10000;
  r.run(1100);
  CHECK(r.board.beeps.back() == Beep::Goal);
  CHECK(r.ui.idle.fed);  // the screen was lit
  CHECK_EQ(r.ui.idle.streak, 1u);
  CHECK(r.storage.todaySaves > saves);  // a met goal is in flash at once
  CHECK_EQ(r.net.connects, 0);
  r.dark();
  r.idle(2000);
  CHECK_EQ(r.net.connects, 1);  // so the phone sees it, though the last check-in was this morning
  // Steps after the goal don't chirp again.
  size_t beeps = r.board.beeps.size();
  r.steps.count += 500;
  r.idle(2000);
  CHECK_EQ(r.board.beeps.size(), beeps);
}

// The goal's chirp is when he looks, and the goal's sync starts then too: a press during it lights
// the screen at once (the board watches the buttons while the sync blocks the loop), and does
// nothing more. FED! follows when the sync is over.
TEST(a_press_during_the_goal_sync_lights_the_screen_and_does_nothing_more) {
  CatRig r;
  r.boot();
  r.dark();
  r.board.pressInWatch = true;
  r.steps.count = 10000;
  r.idle(1000);  // the goal, and its sync
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.board.watches, 1);
  CHECK(!r.board.watching);
  CHECK(r.board.backlight);
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK(r.ui.idle.fed);
  CHECK(std::find(r.board.beeps.begin(), r.board.beeps.end(), Beep::Ok) == r.board.beeps.end());  // still quiet
  // The press is still down as the sync ends: letting go of it opens nothing.
  r.run(300, true);
  r.run(100);
  CHECK(r.app.mode() == Mode::Idle);
  // The next press works as usual.
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Menu);
}

// A long sync (a slow join): FED! still gets its whole time after it, and the sync's mark shows on
// the home screen the press woke.
TEST(after_a_long_goal_sync_fed_lasts_its_time_and_the_sync_mark_shows) {
  CatRig r;
  r.net.connectMs = 12000;
  r.boot();
  r.dark();
  r.board.pressInWatch = true;
  r.steps.count = 10000;
  r.idle(1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.screenOn());
  CHECK(r.ui.idle.fed);
  CHECK(r.ui.last == "sync-result");
  CHECK(r.ui.syncResult.outcome == SyncOutcome::Ok);
  r.run(kFedShowMs - 1000);
  CHECK(r.app.mode() == Mode::Idle);  // FED! still up: the finds wait for it
  r.run(2000);
  CHECK(r.app.mode() == Mode::Find);  // then the goal's finds
}

TEST(a_pwr_press_held_past_a_failed_sync_neither_syncs_again_nor_switches_off) {
  CatRig r;
  r.net.wifiUp = false;  // a full network: every try runs to its end
  r.boot();
  r.dark();
  r.board.pressInWatch = true;
  r.steps.count = 10000;
  r.idle(1000);  // the goal, and its sync
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.lastSync().outcome == SyncOutcome::NoWifi);
  CHECK(r.app.screenOn());
  r.run(6000, false, true);  // still down as the sync ends, and held on
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.board.poweredOff);
  r.run(100);
  CHECK(r.app.mode() == Mode::Idle);  // let go: FED! is still up, 7 s from the end of the sync
  r.run(2000);
  CHECK(r.app.mode() == Mode::Find);  // then the goal's finds, as on any wake
}

TEST(a_press_during_a_failed_sync_lights_the_screen_for_the_full_timeout_after_it) {
  CatRig r;
  r.storage.lastCheckIn = r.t.epoch - 3 * 3600;  // one as soon as the screen goes dark
  r.net.wifiUp = false;
  r.board.pressInWatch = true;
  r.boot();
  r.dark();
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.screenOn());
  r.run(App::kScreenTimeoutMs - 1000);
  CHECK(r.app.screenOn());
  r.run(2000);
  CHECK(!r.app.screenOn());
  CHECK_EQ(r.net.connects, 1);  // and the next try waits its two hours
}

TEST(a_sync_with_no_press_stays_dark_and_a_lit_one_needs_no_watch) {
  CatRig r;
  r.boot();
  r.dark();
  r.steps.count = 10000;
  r.idle(1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.board.watches, 1);
  CHECK(!r.board.watching);
  CHECK(!r.board.backlight);
  CHECK(!r.app.screenOn());
  r.pressPwr(1200);  // PWR's sync, on a lit screen
  r.run(50);
  CHECK_EQ(r.net.connects, 2);
  CHECK_EQ(r.board.watches, 1);
}

TEST(a_goal_met_in_the_dark_shows_fed_when_the_screen_lights) {
  CatRig r;
  r.boot();
  r.dark();
  r.steps.count = 10000;
  r.idle(2000);  // the goal sync runs too
  CHECK(r.board.beeps.back() != Beep::Error);
  CHECK(r.ui.idle.fed == false);
  r.idle(40 * 60000);  // in his pocket a while
  r.pressBoot();       // only lights the screen
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.ui.idle.fed);
  // Its time is when the goal was crossed, not when he looked.
  CHECK(r.ui.idle.fedAtS >= 9 * 3600 && r.ui.idle.fedAtS < 9 * 3600 + 5 * 60);
  CHECK(r.ui.idle.localTimeS >= 9 * 3600 + 40 * 60);
}

TEST(a_goal_lowered_below_the_days_steps_feeds_him) {
  CatRig r;
  r.boot();
  r.steps.count = 8000;
  r.idle(2000);
  CHECK(!r.app.stepLog().today().met());
  size_t beeps = r.board.beeps.size();
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"step_goal":7000}})", 300});
  r.pressPwr(1200);  // a sync brings the app's new goal; no step since
  bool fed = false;
  for (int i = 0; i < 150 && !fed; i++) {
    r.run(10);
    fed = r.ui.idle.fed;
  }
  CHECK(fed);
  CHECK(r.app.stepLog().today().met());
  CHECK(std::find(r.board.beeps.begin() + beeps, r.board.beeps.end(), Beep::Goal) != r.board.beeps.end());
  CHECK_EQ(r.net.connects, 1);
  r.dark();
  r.idle(2000);
  CHECK_EQ(r.net.connects, 2);  // and the sync that tells the phone
}

TEST(a_tap_long_after_the_last_fed_is_a_tap) {
  CatRig r;
  r.boot();
  r.t.advance(0x80000000u);  // 24.8 days on, past where the millisecond clock's halves meet
  r.pressPwr();               // lights the screen
  r.tap(10, 250);
  CHECK(r.app.mode() == Mode::Menu);
}

TEST(a_tap_on_fed_only_ends_it) {
  CatRig r;
  r.boot();
  r.steps.count = 10000;
  r.run(1100);
  CHECK(r.ui.idle.fed);
  r.tap(10, 250);  // where MENU is, under FED!
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.ui.keys.empty());
  CHECK(!r.ui.idle.fed);
  r.tap(10, 250);
  CHECK(r.app.mode() == Mode::Menu);
}

TEST(a_sync_ten_minutes_before_the_nudge_hour) {
  CatRig r(17, 40);  // the nudge is at 18:00
  r.boot();
  r.dark();
  r.idle(8 * 60000);
  CHECK_EQ(r.net.connects, 0);
  r.idle(3 * 60000);
  CHECK_EQ(r.net.connects, 1);
  r.idle(70 * 60000);
  CHECK_EQ(r.net.connects, 1);  // once a day
}

TEST(no_sync_before_the_nudge_once_the_goal_is_met) {
  CatRig r(18, 0);
  r.boot();
  r.steps.count = 10500;
  r.run(1100);
  r.dark();
  r.idle(2000);
  CHECK_EQ(r.net.connects, 1);  // the goal's
  r.idle(60 * 60000);
  CHECK_EQ(r.net.connects, 1);
}

TEST(a_nudge_at_midnight_syncs_at_five_past) {
  CatRig r(0, 1);
  r.storage.config.nudgeHour = 0;
  r.boot();
  r.dark();
  r.idle(2 * 60000);
  CHECK_EQ(r.net.connects, 0);
  r.idle(3 * 60000);
  CHECK_EQ(r.net.connects, 1);
}

TEST(pwr_let_go_after_a_second_syncs) {
  CatRig r;
  r.boot();
  r.pressPwr(1500);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.net.bodies.at(0).find("\"on_screen\":true") != std::string::npos);
  CHECK(r.board.beeps.back() == Beep::Ok);
  CHECK(!r.ui.offHolds.empty());
  CHECK_EQ(r.ui.offHolds.back(), 0u);  // the bar went once it was let go
  CHECK(r.app.mode() == Mode::Idle);
  // A short press does nothing; under a second does nothing either.
  r.pressPwr(100);
  r.pressPwr(800);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
}

TEST(pwr_held_five_seconds_saves_the_day_and_switches_off) {
  CatRig r;
  r.boot();
  r.steps.count = 1234;
  int logSaves = r.storage.logSaves;
  r.run(App::kRefreshMs);
  r.run(kSwitchOffHoldMs + 50, false, true);
  CHECK(r.app.mode() == Mode::SwitchingOff);
  CHECK_EQ(r.ui.last, std::string("switching-off"));
  CHECK(r.board.beeps.back() == Beep::Stop);
  CHECK(r.storage.logSaves > logSaves);
  CHECK(!r.board.poweredOff);
  CHECK_EQ(r.net.connects, 0);  // no sync on the way
  r.run(kSwitchingOffMs, false, true);
  CHECK(r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Off);
  // Next switch-on: the day carries on.
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-4b8c", "0.2.0"}};
  r.steps.count = 0;
  again.begin(r.t.ms, true);
  CHECK_EQ(again.stepLog().today().steps, 1234u);
}

TEST(a_flat_battery_saves_and_switches_off) {
  CatRig r;
  r.boot();
  r.dark();
  r.board.battery = 4;
  r.idle(5 * 60000);
  CHECK(!r.board.poweredOff);
  r.board.battery = 3;
  r.idle(App::kBatteryCheckMs);
  CHECK(!r.board.poweredOff);  // one reading isn't enough, and the level takes half a minute to follow
  int logSaves = r.storage.logSaves;
  r.idle(2 * App::kBatteryCheckMs + 1000);
  CHECK(r.board.poweredOff);
  CHECK(r.storage.logSaves > logSaves);
}

// BATTERY_STRESS: under 15 % the 2-hour syncs go on, and at 3 % it stays on and counts.
TEST(a_battery_stress_build_syncs_when_low_and_never_switches_itself_off) {
  CatRig r(9, 0, true);
  r.boot();
  r.dark();
  r.board.battery = App::kCheckInMinBatteryPct - 1;
  r.idle(App::kCatSyncGapMs + 60000);
  CHECK(r.net.connects >= 1);
  r.board.battery = 2;
  r.idle(5 * App::kBatteryCheckMs);
  CHECK(!r.board.poweredOff);
  CHECK(r.app.counting());

  CatRig plain;  // the usual build, at the same battery: no sync, and off
  plain.boot();
  plain.dark();
  plain.board.battery = App::kCheckInMinBatteryPct - 1;
  plain.idle(App::kCatSyncGapMs + 60000);
  CHECK_EQ(plain.net.connects, 0);
  plain.board.battery = 2;
  plain.idle(5 * App::kBatteryCheckMs);
  CHECK(plain.board.poweredOff);
}

// The battery the screen shows is the last minute's median: a dip while he purrs doesn't show,
// and CHARGE ME! comes at 15 % and stays until 18 %, so it can't flicker (Bryan, 2026-11-25).
TEST(the_shown_battery_ignores_a_dip_and_charge_me_waits_for_18) {
  CatRig r;
  r.board.battery = 28;
  r.boot();
  r.run(30000);  // lit, readings every 5 s
  r.board.battery = 14;  // a pat: the buzzer and the screen pull it down (long enough for a reading)
  r.run(6000);
  r.board.battery = 28;
  r.run(App::kRefreshMs + 100);
  CHECK_EQ(r.ui.idle.batteryPct, 28);
  CHECK(!r.ui.idle.chargeMe);
  auto later = [&](int pct) {  // a minute at pct, then a look at the screen
    r.board.battery = pct;
    r.idle(60000);
    r.pressBoot();
    r.run(App::kRefreshMs + 100);
  };
  later(15);  // really low now
  CHECK_EQ(r.ui.idle.batteryPct, 15);
  CHECK(r.ui.idle.chargeMe);
  later(17);  // wobbling back up: still says it
  CHECK(r.ui.idle.chargeMe);
  later(18);
  CHECK(!r.ui.idle.chargeMe);
}

TEST(after_a_sync_the_shown_battery_holds_while_the_radio_settles) {
  CatRig r;
  r.board.battery = 28;
  r.boot();
  r.run(30000);  // a few readings at 28 %
  r.pressPwr(1500);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
  r.board.battery = 14;  // the radio's dip and creep back, left out for a minute
  // The last reading before the sync is over a minute old just before the settling ends.
  r.run(App::kRadioSettleMs - App::kRefreshMs - 600);
  r.pressBoot();
  r.run(App::kRefreshMs + 100);
  CHECK_EQ(r.ui.idle.batteryPct, 28);  // the last level holds, not the raw reading
  CHECK(!r.ui.idle.chargeMe);
}

TEST(a_flat_battery_on_the_charger_keeps_counting) {
  CatRig r;
  r.board.mv = 3350;
  r.board.battery = 4;
  r.boot();
  r.dark();
  r.board.mv = 3350 + ChargeWatch::kJumpMv;  // plugged in: the reading jumps...
  r.board.battery = 2;                        // ... and is still under the switch-off mark
  r.idle(3 * App::kBatteryCheckMs);
  CHECK(r.app.charging());
  CHECK(!r.board.poweredOff);
  CHECK(r.app.counting());
}

TEST(todays_row_is_saved_every_ten_minutes_while_steps_come_in) {
  CatRig r;
  r.boot();
  r.dark();
  int saves = r.storage.todaySaves;
  for (int m = 0; m < 35; m++) {
    r.steps.count += 90;
    r.idle(60000);
  }
  CHECK(r.storage.todaySaves - saves >= 3);
  CHECK(r.storage.todaySaves - saves <= 4);
  CHECK_EQ(r.storage.logSaves, 0);
  // And not at all while none do, once the last of them are in.
  r.idle(App::kTodaySaveMs);
  saves = r.storage.todaySaves;
  r.idle(30 * 60000);
  CHECK_EQ(r.storage.todaySaves, saves);
}

TEST(steps_survive_a_restart_and_the_counter_starting_over) {
  CatRig r;
  r.boot();
  r.dark();
  r.steps.count = 2000;
  r.idle(App::kTodaySaveMs + 2000);
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-4b8c", "0.2.0"}};
  again.begin(r.t.ms, true);
  CHECK_EQ(r.steps.count, 0u);  // started again for the new boot
  CHECK_EQ(again.stepLog().today().steps, 2000u);
  r.steps.count = 300;
  for (int i = 0; i < 3; i++) {
    r.t.advance(1000);
    again.update(r.t.ms, Inputs{false, false});
  }
  CHECK_EQ(again.stepLog().today().steps, 2300u);
}

TEST(midnight_closes_the_day_and_the_next_sync_sends_both) {
  CatRig r(23, 30);
  r.storage.config.nudgeHour = 19;
  r.boot();
  r.steps.count = 3000;
  r.dark();
  r.idle(2000);
  size_t before = r.net.bodies.size();  // past 18:50 and short: today's one evening sync
  r.idle(40 * 60000);
  CHECK_EQ(r.app.stepLog().pendingCount(), 1u);
  CHECK_EQ(r.app.stepLog().pending(0).steps, 3000u);
  CHECK(r.storage.logSaves > 0);
  CHECK_EQ(r.app.stepLog().today().steps, 0u);
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.net.bodies.size(), before + 1);
  CHECK_EQ(r.daysSent(before), 2u);
}

TEST(the_flame_warns_from_the_nudge_hour_while_the_streak_is_at_risk) {
  CatRig r(23, 0);
  r.storage.config.nudgeHour = 19;
  r.boot();
  r.steps.count = 10000;
  r.run(1100);
  CHECK_EQ(r.ui.idle.streak, 1u);
  CHECK(!r.ui.idle.streakAtRisk);  // past 7 PM, but kept
  r.t.epoch += 19 * 3600;          // the next day, 6 PM: not yet
  r.run(1100);
  CHECK_EQ(r.ui.idle.streak, 1u);
  CHECK(!r.ui.idle.streakAtRisk);
  r.t.epoch += 3600;  // 7 PM, nothing walked
  r.run(1100);
  CHECK(r.ui.idle.streakAtRisk);
  r.steps.count = 20000;  // the goal: kept
  r.run(1100);
  CHECK_EQ(r.ui.idle.streak, 2u);
  CHECK(!r.ui.idle.streakAtRisk);
}

TEST(no_streak_to_lose_no_warning) {
  CatRig r(21, 0);
  r.storage.config.nudgeHour = 19;
  r.boot();
  r.run(1100);
  CHECK_EQ(r.ui.idle.streak, 0u);
  CHECK(!r.ui.idle.streakAtRisk);
}

TEST(a_cats_stats_show_the_week_of_steps) {
  CatRig r;
  r.boot();
  r.steps.count = 4321;
  r.run(1100);
  r.pressBoot();  // MENU
  r.tap(60, 30);  // its STATS tile
  CHECK(r.app.mode() == Mode::Stats);
  CHECK_EQ(r.ui.stats.daySteps[6], 4321u);
  CHECK_EQ(r.ui.stats.dayGoal[6], 10000u);
  CHECK_EQ(r.ui.stats.daysCounted, 1u);
  CHECK_EQ(r.ui.stats.totalSteps, 4321u);
  CHECK_EQ(r.ui.stats.weekday, 1);  // Monday
}

TEST(holding_boot_on_a_cat_starts_no_walk) {
  CatRig r;
  r.boot();
  r.pressBoot(1200);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.steps.allDay);
  CHECK(r.ui.holds.empty());  // and no bar filling towards one
}

TEST(the_app_makes_a_new_egg_a_cat_at_pairing) {
  CatRig r;
  r.storage = fake::Storage();  // straight from the factory
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;  // shaken to hatch it
  r.run(App::kShakePollMs + 10);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK(!r.app.counting());
  CHECK(r.ui.style.pet == Pet::Unset);
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(20);
  CHECK(r.app.config().pet == Pet::Cat);
  CHECK_EQ(std::string(r.app.config().petName), std::string("Waymond"));
  CHECK(r.storage.config.pet == Pet::Cat);
  CHECK(r.app.counting());
  CHECK(r.ui.style.pet == Pet::Cat);
}

// His first day, as the backend's paired_at: hatched at 10 pm he isn't sad or asleep at once.
TEST(a_cat_paired_late_is_content_until_his_first_day_ends) {
  CatRig r(22, 0);
  r.storage = fake::Storage();
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(20);
  CHECK_EQ(r.app.config().pairedAtS, localAt(22, 0));
  CHECK_EQ(r.storage.config.pairedAtS, localAt(22, 0));
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Content);  // any other day: sad, half the goal behind
  r.idle(90 * 60000);
  r.pressBoot();
  CHECK(r.ui.idle.localTimeS >= 23 * 3600 + 30 * 60);
  CHECK(r.ui.idle.mood == Mood::Content);  // any other day: asleep
  r.t.epoch = localAt(0, 30, 1);
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Sleeping);  // the next day is an ordinary one
  r.t.epoch = localAt(15, 0, 1);
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Sad);
}

TEST(paired_with_the_clock_unset_his_first_day_starts_when_a_sync_sets_it) {
  CatRig r(21, 0);
  r.storage = fake::Storage();
  r.clock.isValid = false;
  r.net.ntpAfterMs = 500;  // the sync after pairing sets the clock
  r.net.ntpEpoch = localAt(21, 0, 0) + 10;
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(20);
  r.run(5000);
  CHECK(r.clock.isValid);
  CHECK(r.app.config().pairedAtS > DeviceConfig::kPairedBeforeClock);
  CHECK(r.app.config().pairedAtS >= localAt(21, 0) && r.app.config().pairedAtS < localAt(21, 1));
  CHECK_EQ(r.storage.config.pairedAtS, r.app.config().pairedAtS);
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Content);
}

// The clock four minutes slow at a pairing just after midnight: the sync after it has the real
// day, so his first day is the day he was really paired on.
TEST(a_pairing_just_after_midnight_on_a_slow_clock_gets_the_real_day) {
  CatRig r(23, 57);
  r.storage = fake::Storage();
  r.net.ntpAfterMs = 500;
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  r.t.epoch = localAt(23, 58);  // really 00:02, as the network says when the sync asks
  r.net.ntpEpoch = localAt(0, 2, 1);
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(20);
  r.run(5000);
  CHECK(r.app.config().pairedAtS >= localAt(0, 1, 1) && r.app.config().pairedAtS < localAt(0, 2, 1));
  r.t.epoch = localAt(22, 0, 1);
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Content);  // still his first day
}

// Paired seconds before midnight on a right clock, with the sync after it ending past midnight: his
// first day is the day before, and the next one is ordinary.
TEST(a_pairing_just_before_midnight_keeps_its_day_when_the_sync_ends_after_it) {
  CatRig r(23, 58);
  r.storage = fake::Storage();
  r.net.ntpAfterMs = 500;
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  r.t.epoch = localAt(23, 59) + 57;
  r.net.ntpEpoch = localAt(0, 0, 1) + 1;  // right: the sync joins 3 s on and NTP answers 0.5 s later
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(20);
  r.run(5000);
  CHECK(r.app.config().pairedAtS >= localAt(23, 59) + 55 && r.app.config().pairedAtS < localAt(0, 0, 1));
  r.t.epoch = localAt(15, 0, 1);
  r.dark();
  r.pressBoot();
  CHECK(r.ui.idle.mood == Mood::Sad);  // the day after his first: no steps by 3 pm
}

TEST(a_commit_with_no_pet_is_the_dog_app_as_it_was) {
  CatRig r;
  r.storage = fake::Storage();
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  r.radio.phonePairs("Cafe", "latte1234");
  r.run(20);
  CHECK(r.app.config().pet == Pet::Dog);
  CHECK_EQ(std::string(r.app.config().petName), std::string("Luna"));
  CHECK(!r.app.counting());
}

TEST(the_pet_can_change_with_a_sync) {
  CatRig r;
  r.storage.makeDog();
  r.boot();
  CHECK(!r.app.counting());
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat","name":null}})", 300});
  r.pressPwr(1200);  // let go after a second: the dog syncs
  r.run(50);
  CHECK_EQ(r.net.connects, 1);  // a cat now, and that was one sync
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.config().pet == Pet::Cat);
  CHECK_EQ(std::string(r.app.config().petName), std::string("Waymond"));
  CHECK(r.app.counting());
  CHECK(r.ui.style.pet == Pet::Cat);
  CHECK(r.storage.config.pet == Pet::Cat);
  int logSaves = r.storage.logSaves;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"dog"}})", 300});
  r.pressPwr(1200);
  r.run(50);
  CHECK(r.app.config().pet == Pet::Dog);
  CHECK(!r.app.counting());
  CHECK(!r.steps.running);
  CHECK(r.storage.logSaves > logSaves);  // the cat's days are kept
}

TEST(a_new_egg_takes_no_walks_and_switches_off_idle_as_a_dog_does) {
  CatRig r;
  r.storage = fake::Storage();
  r.boot();
  r.pressBoot(1200);
  CHECK(r.app.mode() == Mode::Idle);  // the egg, waiting to be shaken
  r.ui.holds.clear();
  r.pressBoot(1200);
  CHECK(r.app.mode() != Mode::Walking);
  CHECK(std::all_of(r.ui.holds.begin(), r.ui.holds.end(), [](uint32_t ms) { return ms == 0; }));  // no bar
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(r.board.poweredOff);
}

TEST(an_egg_paired_before_pets_is_luna) {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  storage.pair();  // a token, and settings from before pets
  App app{AppDeps{clock, steps, storage, net, radio, board, ui}, Identity{"dogtama-3588", "0.2.0"}};
  app.begin(t.ms, true);
  CHECK(app.config().pet == Pet::Dog);
  CHECK_EQ(std::string(app.config().petName), std::string("Luna"));
  CHECK_EQ(storage.configSaves, 1);
  CHECK(storage.config.pet == Pet::Dog);
  App again{AppDeps{clock, steps, storage, net, radio, board, ui}, Identity{"dogtama-3588", "0.2.0"}};
  again.begin(t.ms, true);
  CHECK_EQ(storage.configSaves, 1);  // only the once
}
