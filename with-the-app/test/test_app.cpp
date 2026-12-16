// The state machine, driven through whole walks on fake hardware.
#include <algorithm>

#include "../catwalk_egg/src/core/app.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

struct Rig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  App app{AppDeps{clock, steps, storage, net, radio, board, ui}, Identity{"dogtama-7f3a", "0.1.0", {}, "3c8427e17f3a"}};

  Rig() {
    net.ntpEpoch = t.epoch;
    storage.pair();  // Wi-Fi and a token already in flash, as on an egg in use
    // Its walk reminders off, so it switches itself off when idle, as a dog egg with no reminder on
    // does (test_rings.cpp has them on).
    storage.remindersOff();
  }
  void boot(bool pwrHeld = true) { app.begin(t.ms, pwrHeld); }

  // Runs the main loop for `ms` with the buttons held and the glass touched as given, 10 ms per
  // iteration. The touch chip is only read while a tap would count, as in lunagotchi.ino.
  void run(uint32_t ms, bool boot = false, bool pwr = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{boot, pwr};
      if (app.touchActive()) in.touch = touch;
      app.update(t.ms, in);
    }
  }
  void tap(int x, int y) {
    run(80, false, false, Touch{true, static_cast<int16_t>(x), static_cast<int16_t>(y)});
    run(100);
  }
  void pressBoot(uint32_t holdMs = 100) {
    run(holdMs, true);
    run(100);
  }
  void pressPwr(uint32_t holdMs = 100) {
    run(holdMs, false, true);
    run(100);
  }
  void holdBoot() { pressBoot(1200); }
  // After a kept walk's summary, what the dog found: a tap for its card, a tap to keep it, and the
  // walk's sync runs. Nothing when no find is up.
  void keepFind() {
    if (app.mode() == Mode::Find) tap(120, 100);
    if (app.mode() == Mode::Find) tap(120, 100);
  }
  // MENU (a BOOT press), then its STATS tile.
  void openStats() {
    pressBoot();
    if (app.mode() != Mode::Menu) pressBoot();  // the first press may only have lit the screen
    tap(60, 30);
  }
  void walk(uint32_t minutes, uint32_t stepsPerMinute = 100) {
    for (uint32_t m = 0; m < minutes; m++) {
      run(60000);
      steps.count += stepsPerMinute;
    }
  }
};

}  // namespace

TEST(boots_into_idle_with_the_screen_lit) {
  Rig r;
  r.boot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());
  CHECK(r.board.backlight);
  CHECK_EQ(r.ui.last, std::string("idle"));
  CHECK_EQ(r.clock.tz, std::string("CST6CDT,M3.2.0,M11.1.0"));  // America/Chicago until the app says otherwise
  // Letting go of the PWR press that switched it on does nothing.
  r.run(500, false, true);
  r.run(200);
  CHECK(r.app.mode() == Mode::Idle);
}

TEST(a_whole_walk_from_start_to_upload) {
  Rig r;
  r.boot();
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(r.steps.running);
  CHECK(r.board.beeps.back() == Beep::Start);
  uint32_t startEpoch = r.clock.nowUtc();

  r.walk(30);  // 3000 steps
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Summary);
  CHECK(!r.steps.running);
  CHECK(r.board.beeps.back() == Beep::Stop);
  CHECK_EQ(r.ui.summary.steps, 3000u);
  CHECK_NEAR(r.ui.summary.distanceM, 2100.0, 0.01);
  CHECK(r.ui.summary.saved);
  CHECK(r.ui.summary.durationS >= 30u * 60);
  // Saved to flash before any Wi-Fi happens.
  CHECK_EQ(r.app.queue().size(), 1u);
  CHECK_EQ(r.app.queue()[0].startEpoch / 10, startEpoch / 10);
  WalkQueue fromFlash;
  CHECK(r.storage.loadQueue(fromFlash));
  CHECK_EQ(fromFlash.size(), 1u);
  CHECK_EQ(r.app.stats().allTime.walks, 1u);

  // Summary shows for 8 s, then the sync runs and the walk leaves the queue.
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.net.bodies.size(), 1u);
  CHECK(r.net.bodies[0].find("\"steps\":3000") != std::string::npos);
  CHECK(r.net.bodies[0].find("\"on_screen\":true") != std::string::npos);  // the phone hears it worked
  CHECK(r.ui.syncResult.outcome == SyncOutcome::Ok);
  CHECK(!r.net.connected);
}

TEST(the_backend_accepting_a_walk_removes_it_from_flash) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(5);
  r.holdBoot();
  char id[kWalkIdMax];
  formatWalkId("dogtama-7f3a", r.app.queue()[0].startEpoch, id);
  r.net.replies.push_back({200, std::string("{\"accepted\":[\"") + id + "\"],\"config\":{\"stride_m\":0.7}}", 400});
  r.pressBoot();  // skip the rest of the summary
  r.keepFind();
  r.run(50);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.queue().empty());
  WalkQueue fromFlash;
  CHECK(r.storage.loadQueue(fromFlash));
  CHECK(fromFlash.empty());
}

TEST(no_wifi_after_a_walk_keeps_it_for_next_time) {
  Rig r;
  r.boot();
  r.net.wifiUp = false;
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.lastSync().outcome == SyncOutcome::NoWifi);
  CHECK(r.board.beeps.back() == Beep::Error);
  CHECK_EQ(r.app.queue().size(), 1u);

  // Next walk, Wi-Fi is back: both go up.
  r.net.wifiUp = true;
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK_EQ(r.net.bodies.size(), 1u);
  CHECK(r.net.bodies[0].find("\"walks\":[{") != std::string::npos);
}

TEST(a_mis_press_is_not_a_walk) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.run(5000);
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Summary);
  CHECK(!r.ui.summary.saved);
  CHECK(r.app.queue().empty());
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.net.connects, 0);  // no Wi-Fi for a cancelled walk
}

TEST(screen_darkens_and_the_waking_press_does_nothing_else) {
  Rig r;
  r.boot();
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  CHECK(!r.board.backlight);
  r.pressBoot();
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);  // lit, but did not open the menu
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Menu);
  CHECK_EQ(r.ui.last, std::string("menu"));
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Idle);
}

TEST(stats_screen_returns_to_idle_when_the_screen_times_out) {
  Rig r;
  r.boot();
  r.openStats();
  CHECK(r.app.mode() == Mode::Stats);
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
}

TEST(holding_boot_on_a_dark_screen_still_starts_a_walk) {
  Rig r;
  r.boot();
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(r.app.screenOn());
}

TEST(idle_powers_off_after_two_minutes_but_never_mid_walk) {
  Rig r;
  r.boot();
  r.run(App::kIdlePowerOffMs - 1000);
  CHECK(!r.board.poweredOff);
  r.run(2000);
  CHECK(r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Off);

  Rig w;
  w.boot();
  w.holdBoot();
  w.walk(10);
  CHECK(!w.board.poweredOff);
  CHECK(w.app.mode() == Mode::Walking);
}

TEST(walking_with_a_dark_screen_can_sleep_until_the_next_step_poll) {
  Rig r;
  r.boot();
  r.holdBoot();
  CHECK(!r.app.canSleep());  // screen lit
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(r.app.canSleep());
  uint32_t budget = r.app.sleepBudgetMs(r.t.ms);
  CHECK(budget > 0 && budget <= App::kWalkPollMs);
  r.run(100, true);  // BOOT down
  CHECK(!r.app.canSleep());
}

// On a walk each step counts as a press: lit while the dog walks, dark 30 s after the last step,
// lit again by the next one.
TEST(walking_steps_keep_the_screen_lit_and_wake_it_again) {
  Rig r;
  r.boot();
  r.holdBoot();
  for (int s = 0; s < 5 * 60; s++) {  // 5 minutes at 2 steps a second, no press
    r.run(1000);
    r.steps.count += 2;
    CHECK(r.app.screenOn());
  }
  CHECK(r.board.backlight);
  CHECK(!r.app.canSleep());
  CHECK_EQ(r.ui.last, std::string("walking"));

  // She stops to sniff: dark 30 s after the poll that saw her last step, up to 2 s after it.
  r.run(App::kScreenTimeoutMs - 100);
  CHECK(r.app.screenOn());
  r.run(App::kWalkPollMs + 200);
  CHECK(!r.app.screenOn());
  CHECK(!r.board.backlight);
  CHECK(r.app.canSleep());
  r.run(60000);
  CHECK(!r.app.screenOn());
  CHECK(r.app.mode() == Mode::Walking);

  // Off again: lit at the next step poll, showing the walk so far, with no press.
  r.steps.count += 4;
  r.run(App::kWalkPollMs + 10);
  CHECK(r.app.screenOn());
  CHECK(r.board.backlight);
  CHECK(r.app.mode() == Mode::Walking);
  CHECK_EQ(r.ui.last, std::string("walking"));
  CHECK_EQ(r.ui.walking.steps, 604u);
  // That one step's 30 s, then dark again.
  r.run(App::kScreenTimeoutMs + App::kWalkPollMs);
  CHECK(!r.app.screenOn());
  CHECK_EQ(r.app.walkSteps(), 604u);
}

// The dog on the walking screen walks while steps come in, stands still 4 s after the last one,
// and walks again at the next.
TEST(the_walking_dog_stands_when_steps_stop_and_walks_when_they_resume) {
  Rig r;
  r.boot();
  r.holdBoot();
  CHECK(r.ui.walking.moving);  // just started: walking off
  for (int s = 0; s < 20; s++) {
    r.run(500);
    r.steps.count += 1;
    CHECK(r.ui.walking.moving);
  }
  // A sniff: standing within a render of 4 s after the poll that saw the last step.
  r.run(App::kWalkStillMs - 1500);
  CHECK(r.ui.walking.moving);
  r.run(App::kRefreshMs + 1500);
  CHECK(!r.ui.walking.moving);
  CHECK_EQ(r.ui.last, std::string("walking"));
  CHECK(r.app.mode() == Mode::Walking);
  r.run(10000);
  CHECK(!r.ui.walking.moving);
  // Off again: walking at the next render that counts the steps.
  r.steps.count += 4;
  r.run(App::kRefreshMs + 10);
  CHECK(r.ui.walking.moving);
  CHECK_EQ(r.ui.walking.steps, 24u);

  // A walk started and no step yet: standing once the first 4 s are up.
  Rig q;
  q.boot();
  q.holdBoot();
  q.run(App::kWalkStillMs + App::kRefreshMs);
  CHECK(!q.ui.walking.moving);
  CHECK(q.app.screenOn());
}

// The walking screen hears the owner's pace from the step counter at every render, to keep the dog
// in step (screens: the_walking_dog_keeps_step_with_her_owner).
TEST(the_walking_screen_hears_the_owners_pace) {
  Rig r;
  r.boot();
  r.holdBoot();
  CHECK_EQ(r.ui.walking.stepMs, 0u);  // not known in the first steps
  r.steps.pace = 520;
  r.steps.count = 8;
  r.run(App::kRefreshMs + 10);
  CHECK_EQ(r.ui.walking.stepMs, 520u);
  r.steps.pace = 610;
  r.run(App::kRefreshMs + 10);
  CHECK_EQ(r.ui.walking.stepMs, 610u);
}

// A press and a step each keep it lit for 30 s from themselves: whichever came last counts.
TEST(the_walking_screen_goes_dark_after_the_later_of_the_last_step_and_press) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.steps.count = 20;
  r.run(App::kWalkPollMs + 10);  // the step seen now
  r.run(20000);
  r.pressPwr();  // 20 s after the step
  r.run(App::kScreenTimeoutMs - 1000);
  CHECK(r.app.screenOn());  // 50 s after the step, under 30 s after the press
  r.run(2000);
  CHECK(!r.app.screenOn());

  // A step 20 s after a press keeps it lit past the press's 30 s.
  r.pressPwr();
  CHECK(r.app.screenOn());
  r.run(20000);
  r.steps.count += 10;
  r.run(App::kScreenTimeoutMs - App::kWalkPollMs - 1000);
  CHECK(r.app.screenOn());
  r.run(App::kWalkPollMs + 3000);
  CHECK(!r.app.screenOn());
}

// Outside a walk nothing has changed: a step count on the idle screen of a dog keeps nothing lit,
// and a walk's steps stop counting once it is over.
TEST(steps_keep_the_screen_lit_only_during_a_walk) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(3);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);  // the walk's sync
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());
  for (int s = 0; s < 40; s++) {  // a step counter that somehow still counts: no matter
    r.run(1000);
    r.steps.count += 2;
  }
  CHECK(!r.app.screenOn());
  r.run(5000);
  CHECK(!r.app.screenOn());
}

// Nobody ended it: 10 minutes with no step end it as BOOT would, but at its last step.
TEST(a_walk_with_no_step_for_ten_minutes_ends_itself_at_its_last_step) {
  Rig r;
  r.boot();
  r.holdBoot();
  uint32_t startEpoch = r.clock.nowUtc();
  r.walk(20);  // 2000 steps, the last of them 20 minutes in
  r.run(App::kNoStepsEndMs - 5000);
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(!r.app.screenOn());
  r.run(10000);
  CHECK(r.app.mode() == Mode::Summary);
  CHECK(!r.steps.running);
  CHECK(r.board.beeps.back() == Beep::Stop);
  CHECK(r.app.screenOn());
  CHECK_EQ(r.ui.summary.noStepsMin, 10u);
  CHECK(r.ui.summary.saved);
  CHECK_EQ(r.ui.summary.steps, 2000u);
  // Its time is the 20 minutes of walking (to the poll that saw the last step), not 30.
  CHECK(r.ui.summary.durationS >= 20u * 60 && r.ui.summary.durationS <= 20u * 60 + 4);
  CHECK_EQ(r.app.queue().size(), 1u);
  const Walk& w = r.app.queue()[0];
  CHECK(w.startEpoch >= startEpoch - 1 && w.startEpoch <= startEpoch);
  CHECK_EQ(w.durationS(), r.ui.summary.durationS);
  CHECK_EQ(r.app.stats().lastWalkEnd, w.endEpoch);
  CHECK(r.clock.nowUtc() - w.endEpoch >= App::kNoStepsEndMs / 1000);

  // Then the walk's own sync, as after a BOOT hold, and the usual 2 minutes to power-off.
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.net.bodies[0].find("\"steps\":2000") != std::string::npos);
  r.run(App::kIdlePowerOffMs - 10000);  // the summary ended a few seconds into the last run
  CHECK(!r.board.poweredOff);
  r.run(10000);
  CHECK(r.board.poweredOff);
}

// BOOT held in a bag: no step ever comes, so it ends itself and is too short to keep, and the egg
// gets its usual time on the idle screen before it powers off.
TEST(a_walk_started_by_mistake_ends_itself_and_is_not_kept) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.run(App::kNoStepsEndMs + 3000);
  CHECK(r.app.mode() == Mode::Summary);
  CHECK(!r.ui.summary.saved);
  CHECK_EQ(r.ui.summary.noStepsMin, 10u);
  CHECK(r.ui.summary.durationS <= 3u);
  CHECK(r.app.queue().empty());
  CHECK_EQ(r.app.stats().allTime.walks, 0u);
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());  // lit until 30 s after the walk ended, not dark at once
  r.run(App::kScreenTimeoutMs);
  CHECK(!r.app.screenOn());
  CHECK(!r.board.poweredOff);
  r.run(App::kIdlePowerOffMs + 30000);  // the quiet check-in first: none on record yet
  CHECK(r.board.poweredOff);
}

// A sniff, a chat, a red light: shorter pauses never end it, and a walk BOOT ends keeps its pause.
TEST(pauses_under_ten_minutes_never_end_a_walk) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(5);
  // walk() counts each minute's steps at its end, so the next one's first steps come a minute on:
  // a pause of 9 min 50 s, short of the 10 minutes by a few polls.
  r.run(App::kNoStepsEndMs - 70000);
  r.walk(5);
  r.run(App::kNoStepsEndMs - 60000);
  CHECK(r.app.mode() == Mode::Walking);
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Summary);
  CHECK_EQ(r.ui.summary.noStepsMin, 0u);
  CHECK_EQ(r.ui.summary.steps, 1000u);
  CHECK(r.ui.summary.durationS >= 27u * 60);  // the last 9 minutes standing are the owner's call
}

// The walking screen lit by a press, someone looking: it still ends, and a BOOT hold in progress
// when the time is up ends the walk itself.
TEST(a_walk_ends_itself_on_a_lit_screen_but_not_under_a_boot_hold) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(3);
  r.run(App::kNoStepsEndMs - 20000);
  r.pressPwr();  // lights the walking screen
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Walking);
  r.run(25000);
  CHECK(r.app.mode() == Mode::Summary);
  CHECK_EQ(r.ui.summary.noStepsMin, 10u);

  Rig h;
  h.boot();
  h.holdBoot();
  h.walk(3);
  h.run(App::kNoStepsEndMs - 500);
  h.run(1200, true);  // BOOT down across the 10-minute mark
  CHECK(h.app.mode() == Mode::Summary);
  CHECK_EQ(h.ui.summary.noStepsMin, 0u);
}

TEST(steps_survive_the_imu_counter_restarting) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(3);  // 300
  r.run(App::kStepPollMs);
  r.steps.count = 40;  // the IMU browned out and started again from zero
  r.run(App::kStepPollMs);
  r.steps.count = 140;
  r.holdBoot();
  CHECK_EQ(r.ui.summary.steps, 440u);
}

TEST(pwr_held_a_second_syncs_when_let_go) {
  Rig r;
  r.boot();
  r.run(500);
  r.run(1500, false, true);
  CHECK_EQ(r.net.connects, 0);  // still held: LET GO TO SYNC
  CHECK(!r.ui.offHolds.empty() && r.ui.offHolds.back() >= Button::kLongMs);
  r.run(100);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.net.bodies.size(), 1u);
  CHECK(r.net.bodies[0].find("\"on_screen\":true") != std::string::npos);
  CHECK_EQ(r.ui.offHolds.back(), 0u);  // the prompt went once it was let go
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());
  // A short press does nothing; under a second does nothing either.
  r.pressPwr(100);
  r.pressPwr(800);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
  // Letting go on stats (and on menu, care and info) syncs too.
  r.openStats();
  CHECK(r.app.mode() == Mode::Stats);
  r.pressPwr(1500);
  r.run(50);
  CHECK_EQ(r.net.connects, 2);
}

TEST(pwr_held_five_seconds_switches_the_dog_off) {
  Rig r;
  r.boot();
  r.run(500);
  int logSaves = r.storage.logSaves;
  r.run(kSwitchOffHoldMs + 50, false, true);
  CHECK(r.app.mode() == Mode::SwitchingOff);
  CHECK_EQ(r.ui.last, std::string("switching-off"));
  CHECK(r.board.beeps.back() == Beep::Stop);
  CHECK_EQ(r.net.connects, 0);  // no sync on the way, not even a check-in that is due
  CHECK_EQ(r.storage.logSaves, logSaves);  // a dog has no day to save
  CHECK(!r.board.poweredOff);
  r.run(kSwitchingOffMs, false, true);
  CHECK(r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Off);
}

TEST(a_pwr_press_from_a_walk_neither_syncs_nor_switches_off) {
  Rig r;
  r.boot();
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  r.run(kSwitchOffHoldMs + 500, false, true);  // held mid-walk: nothing
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(r.ui.offHolds.empty());
  r.run(1200, true, true);  // BOOT ends the walk, too short to keep, with PWR still down
  r.run(App::kSummaryMs + 500, false, true);
  CHECK(r.app.mode() == Mode::Idle);
  r.run(kSwitchOffHoldMs, false, true);  // and on into idle
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.ui.offHolds.empty());
  r.run(200);
  CHECK_EQ(r.net.connects, 0);
  CHECK(!r.board.poweredOff);
  // The next press is a hold again.
  r.pressPwr(1500);
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
}

TEST(config_from_a_sync_is_saved_and_the_time_zone_applied) {
  Rig r;
  r.boot();
  r.run(500);  // let go of the power-on press
  int saves = r.storage.configSaves;  // the boot saved the pet: see an_egg_paired_before_pets_is_luna
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"stride_m":0.8,"tz":"America/New_York"}})", 400});
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.storage.configSaves, saves + 1);
  CHECK_NEAR(r.storage.config.strideM, 0.8, 1e-6);
  CHECK_EQ(r.clock.tz, std::string("EST5EDT,M3.2.0,M11.1.0"));

  // The new stride applies to the next walk.
  r.holdBoot();
  r.walk(1, 1000);
  r.holdBoot();
  CHECK_NEAR(r.ui.summary.distanceM, 800.0, 0.01);
}

TEST(queue_stats_and_config_survive_a_power_cycle) {
  Rig r;
  r.net.wifiUp = false;
  r.boot();
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK_EQ(r.app.queue().size(), 1u);

  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK_EQ(again.queue().size(), 1u);
  CHECK_EQ(again.queue()[0].steps, 1000u);
  CHECK_EQ(again.stats().allTime.walks, 1u);
}

TEST(a_walk_on_an_unset_clock_is_flagged) {
  Rig r;
  r.clock.isValid = false;
  r.net.wifiUp = false;
  r.boot();
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  CHECK_EQ(r.app.queue().size(), 1u);
  CHECK(r.app.queue()[0].clockUnset());
}

TEST(stats_screen_shows_today_and_the_week) {
  Rig r;
  r.net.wifiUp = false;
  r.boot();
  for (int i = 0; i < 2; i++) {
    r.holdBoot();
    r.walk(10);
    r.holdBoot();
    r.run(App::kSummaryMs + 100);
    r.keepFind();
  }
  r.openStats();
  CHECK(r.app.mode() == Mode::Stats);
  CHECK_EQ(r.ui.stats.today.walks, 2u);
  CHECK_EQ(r.ui.stats.today.steps, 2000u);
  CHECK_EQ(r.ui.stats.week.walks, 2u);
  CHECK_EQ(r.ui.stats.queued, 2u);
}

// The touch bar: x 0-79 / 80-159 / 160-239 on the idle screen, two halves on stats and info.
constexpr int kBarRow = 250;

TEST(the_idle_bar_opens_menu_care_and_info_and_the_scene_pets_the_dog) {
  Rig r;
  r.boot();
  r.run(500);
  r.tap(40, kBarRow);
  CHECK(r.app.mode() == Mode::Menu);
  CHECK_EQ(r.ui.last, std::string("menu"));
  r.tap(40, kBarRow);  // BACK
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.last, std::string("idle"));

  r.tap(120, kBarRow);
  CHECK(r.app.mode() == Mode::Care);
  CHECK_EQ(r.ui.last, std::string("care"));
  r.tap(40, kBarRow);  // BACK
  CHECK(r.app.mode() == Mode::Idle);

  r.tap(120, 120);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.board.beeps.back() == Beep::Pet);

  r.tap(200, kBarRow);
  CHECK(r.app.mode() == Mode::Info);
  CHECK_EQ(r.ui.last, std::string("info"));
  CHECK_EQ(std::string(r.ui.info.deviceId), std::string("dogtama-7f3a"));
  CHECK(r.ui.info.lastSync == SyncOutcome::Never);
  CHECK_EQ(r.ui.info.sinceSyncS, UINT32_MAX);
  r.pressBoot();  // the buttons leave info as they leave stats
  CHECK(r.app.mode() == Mode::Idle);

  std::vector<Key> want = {Key::Menu, Key::Back, Key::Care, Key::Back, Key::Pet, Key::Info};
  CHECK(r.ui.keys == want);
}

TEST(info_remembers_the_last_sync_through_a_power_off) {
  Rig r;
  r.storage.lastCheckIn = r.t.epoch - 2 * 3600;  // synced, then switched off
  r.boot();
  r.run(500);
  r.tap(200, kBarRow);
  CHECK(r.app.mode() == Mode::Info);
  CHECK(r.ui.info.lastSync == SyncOutcome::Ok);
  CHECK(r.ui.info.sinceSyncS >= 2 * 3600u && r.ui.info.sinceSyncS < 2 * 3600u + 5);

  // A sync since power-on is what it shows, even one that failed.
  Rig f;
  f.storage.lastCheckIn = f.t.epoch - 2 * 3600;
  f.net.wifiUp = false;
  f.boot();
  f.run(500);
  f.pressPwr(1200);
  CHECK(f.app.lastSync().outcome == SyncOutcome::NoWifi);
  f.run(6000);
  f.tap(200, kBarRow);
  CHECK(f.app.mode() == Mode::Info);
  CHECK(f.ui.info.lastSync == SyncOutcome::NoWifi);

  // A clock that lost its time can't date the one in flash.
  Rig u;
  u.storage.lastCheckIn = u.t.epoch - 60;
  u.clock.isValid = false;
  u.boot();
  u.run(500);
  u.tap(200, kBarRow);
  CHECK(u.ui.info.lastSync == SyncOutcome::Never);
  CHECK_EQ(u.ui.info.sinceSyncS, UINT32_MAX);
}

TEST(sync_now_on_info_syncs_over_the_pet) {
  Rig r;
  r.boot();
  r.run(500);
  r.tap(200, kBarRow);
  r.ui.log.clear();
  r.tap(200, kBarRow);  // SYNC
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.net.bodies.at(0).find("\"on_screen\":true") != std::string::npos);
  CHECK(r.app.mode() == Mode::Idle);
  std::vector<std::string> want = {"idle", "syncing", "idle", "sync-result"};
  CHECK(r.ui.log == want);

  r.run(5000);
  r.tap(200, kBarRow);
  CHECK(r.ui.info.lastSync == SyncOutcome::Ok);
  CHECK(r.ui.info.sinceSyncS >= 5 && r.ui.info.sinceSyncS < 7);
}

TEST(the_stats_page_key_flips_between_the_week_and_all_time) {
  Rig r;
  r.boot();
  r.run(500);
  r.openStats();
  CHECK(!r.ui.stats.allTimePage);
  r.tap(200, kBarRow);
  CHECK(r.app.mode() == Mode::Stats);
  CHECK(r.ui.stats.allTimePage);
  r.tap(200, kBarRow);
  CHECK(!r.ui.stats.allTimePage);
  r.tap(200, kBarRow);
  r.pressBoot();  // back to idle, and stats opens on the week again
  r.openStats();
  CHECK(r.app.mode() == Mode::Stats);
  CHECK(!r.ui.stats.allTimePage);
}

TEST(taps_count_only_on_a_lit_screen_outside_a_walk) {
  Rig r;
  r.boot();
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.touchActive());
  r.tap(40, kBarRow);
  CHECK(!r.app.screenOn());  // a touch in a pocket does not light the screen
  CHECK(r.ui.keys.empty());

  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(!r.app.touchActive());
  r.tap(40, kBarRow);
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(r.ui.keys.empty());
}

TEST(one_touch_is_one_tap_even_if_the_chip_drops_a_sample) {
  Rig r;
  r.boot();
  r.run(500);
  Touch down{true, 120, 120};  // the dog
  r.run(40, false, false, down);
  r.run(30);  // shorter than kTouchGapMs
  r.run(40, false, false, down);
  r.run(100);
  CHECK_EQ(r.ui.keys.size(), 1u);
  r.tap(120, 120);
  CHECK_EQ(r.ui.keys.size(), 2u);
}

TEST(tapping_the_dog_pets_it_and_keeps_the_screen_lit) {
  Rig r;
  r.boot();
  r.run(App::kScreenTimeoutMs - 1000);
  r.tap(120, 100);  // the dog, above the bar
  std::vector<Key> want = {Key::Pet};
  CHECK(r.ui.keys == want);
  CHECK(r.board.beeps.back() == Beep::Pet);
  CHECK(r.app.mode() == Mode::Idle);
  r.run(5000);
  CHECK(r.app.screenOn());
  r.run(App::kScreenTimeoutMs);
  CHECK(!r.app.screenOn());
}

TEST(holding_boot_fills_the_hold_bar_until_the_walk_starts) {
  Rig r;
  r.boot();
  r.run(500);
  r.run(500, true);
  CHECK(!r.ui.holds.empty());
  CHECK(r.ui.holds.back() >= 400 && r.ui.holds.back() < 500);
  r.run(600, true);  // the long press fires at 1 s
  CHECK(r.app.mode() == Mode::Walking);
  CHECK_EQ(r.ui.holds.back(), 0u);
  size_t calls = r.ui.holds.size();
  r.run(500);  // let go: nothing more to report
  CHECK_EQ(r.ui.holds.size(), calls);

  // A short press on a dark screen lights it, then a hold shows the bar on the walking screen.
  r.run(App::kScreenTimeoutMs + 100);
  r.pressBoot();
  r.run(300, true);
  CHECK(r.ui.holds.back() > 0);
}

TEST(idle_view_has_the_local_time_and_today) {
  Rig r;
  r.boot();
  CHECK_EQ(r.ui.idle.localTimeS, (1793000000 - 7 * 3600) % 86400);  // 00:33:20 local
  CHECK_NEAR(r.ui.idle.todayM, 0.0, 1e-9);
  r.net.wifiUp = false;
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK_NEAR(r.ui.idle.todayM, 700.0, 0.01);

  Rig unset;
  unset.clock.isValid = false;
  unset.boot();
  CHECK_EQ(unset.ui.idle.localTimeS, -1);
}

TEST(stats_view_has_each_day_and_the_weekday) {
  Rig r;
  r.net.wifiUp = false;
  r.boot();
  r.holdBoot();
  r.walk(10);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  r.openStats();
  CHECK(r.app.mode() == Mode::Stats);
  CHECK_EQ(r.ui.stats.weekday, 1);  // Monday, local time
  CHECK_EQ(r.ui.stats.days[6].walks, 1u);
  CHECK_EQ(r.ui.stats.days[5].walks, 0u);
  CHECK_NEAR(r.ui.stats.days[6].distanceM, 700.0, 0.01);
}

TEST(idle_checks_in_with_the_screen_dark_before_powering_off) {
  Rig r;
  r.boot();  // no check-in on record
  r.run(App::kIdlePowerOffMs - 1000);
  CHECK(!r.app.screenOn());
  CHECK_EQ(r.net.connects, 0);
  r.run(2000);
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.net.bodies.size(), 1u);
  // Nothing to upload: it reports the battery and firmware, and fetches config and time.
  CHECK(r.net.bodies[0].find("\"walks\":[]") != std::string::npos);
  CHECK(r.net.bodies[0].find("\"battery_pct\":72") != std::string::npos);
  CHECK(r.net.bodies[0].find("on_screen") == std::string::npos);  // nobody is looking: no notification
  CHECK(!r.board.backlight);
  CHECK(r.board.beeps.empty());
  // The screen has the sync's mark ready, for a press during it, but stays dark.
  CHECK(std::find(r.ui.log.begin(), r.ui.log.end(), "syncing") != r.ui.log.end());
  CHECK_EQ(r.board.watches, 1);
  CHECK(!r.board.watching);
  CHECK(r.app.lastCheckIn() != 0u);
  CHECK_EQ(r.storage.lastCheckIn, r.app.lastCheckIn());
  CHECK(r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Off);
}

TEST(a_check_in_under_twelve_hours_old_means_no_wifi_before_power_off) {
  Rig r;
  r.storage.lastCheckIn = r.t.epoch - 11 * 3600;
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.net.connects, 0);

  Rig old;
  old.storage.lastCheckIn = old.t.epoch - App::kCheckInEveryS;
  old.boot();
  old.run(App::kIdlePowerOffMs + 1000);
  CHECK(old.board.poweredOff);
  CHECK_EQ(old.net.connects, 1);
  CHECK(old.storage.lastCheckIn > old.t.epoch - 3600);
}

TEST(an_unset_clock_makes_a_check_in_due_and_the_check_in_sets_it) {
  Rig r;
  r.storage.lastCheckIn = r.t.epoch - 60;  // recent, but the clock that says so cannot be trusted
  r.clock.isValid = false;
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.clock.sets > 0);
  CHECK(r.board.poweredOff);
}

TEST(low_battery_skips_the_check_in_but_not_a_walk_sync) {
  Rig r;
  r.board.battery = App::kCheckInMinBatteryPct - 1;
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.net.connects, 0);

  Rig w;
  w.board.battery = App::kCheckInMinBatteryPct - 1;
  w.boot();
  w.holdBoot();
  w.walk(5);
  w.holdBoot();
  w.run(App::kSummaryMs + 100);
  w.keepFind();
  CHECK_EQ(w.net.connects, 1);
  CHECK(w.app.lastSync().outcome == SyncOutcome::Ok);

  Rig usb;  // no reading that can be a cell: nothing to protect
  usb.board.battery = -1;
  usb.boot();
  usb.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(usb.net.connects, 1);
}

TEST(on_the_charger_a_bolt_replaces_the_battery_and_syncs_leave_it_out) {
  Rig r;
  r.boot();
  r.run(20000);  // readings at 3.90 V, the screen lit
  CHECK(!r.app.charging());
  CHECK(!r.ui.idle.charging);
  r.board.mv = 4150;  // plugged in
  r.board.battery = 96;  // and the percentage reads high
  r.run(App::kChargeReadMs);
  CHECK(r.app.charging());
  CHECK(r.ui.idle.charging);  // the lit screen follows at once
  r.tap(200, kBarRow);
  CHECK(r.ui.info.charging);
  r.pressBoot();  // back to idle
  r.pressPwr(1200);  // sync now
  r.run(100);
  CHECK_EQ(r.net.bodies.size(), 1u);
  CHECK(r.net.bodies[0].find("battery_pct") == std::string::npos);  // the app keeps the last one
  CHECK(r.ui.idle.charging);
  r.board.mv = 3900;  // unplugged
  r.board.battery = 62;
  r.run(2 * App::kChargeReadMs + 100);
  CHECK(!r.app.charging());
  CHECK(!r.ui.idle.charging);
  CHECK_EQ(r.ui.idle.batteryPct, 62);
}

TEST(started_on_usb_power_the_first_screen_shows_the_bolt) {
  Rig r;
  r.app.begin(r.t.ms, false, true);
  CHECK(r.app.charging());
  CHECK_EQ(r.ui.last, std::string("idle"));
  CHECK(r.ui.idle.charging);

  Rig low;  // a flat cell on the charger: the board runs on USB power, so the check-in still goes
  low.board.battery = App::kCheckInMinBatteryPct - 1;
  low.app.begin(low.t.ms, false, true);
  low.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(low.net.connects, 1);
  CHECK(low.net.bodies[0].find("battery_pct") == std::string::npos);
  CHECK(low.board.poweredOff);
}

TEST(walking_on_the_charger_shows_the_bolt) {
  Rig r;
  r.app.begin(r.t.ms, false, true);
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  r.run(App::kRefreshMs);
  CHECK(r.ui.walking.charging);
}

TEST(a_walk_sync_counts_as_the_check_in) {
  Rig r;
  r.boot();
  r.holdBoot();
  r.walk(5);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.lastCheckIn() != 0u);
  CHECK_EQ(r.storage.lastCheckIn, r.app.lastCheckIn());
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.net.connects, 1);  // no second sync before power-off
}

TEST(a_failed_check_in_still_powers_off_and_keeps_the_old_record) {
  Rig r;
  r.net.wifiUp = false;
  r.storage.lastCheckIn = r.t.epoch - 2 * App::kCheckInEveryS;
  uint32_t before = r.storage.lastCheckIn;
  r.boot();
  r.run(App::kIdlePowerOffMs + 30000);
  CHECK_EQ(r.net.connects, 1);  // tried once, did not loop
  CHECK(r.app.lastSync().outcome == SyncOutcome::NoWifi);
  CHECK_EQ(r.storage.lastCheckIn, before);
  CHECK(r.board.poweredOff);
  CHECK(r.board.beeps.empty());
}

TEST(a_button_held_through_the_check_in_wakes_the_screen_instead_of_powering_off) {
  Rig r;
  r.net.wifiUp = false;  // a failed check-in, so the next idle spell is due again
  r.boot();
  while (r.net.connects == 0) r.run(10);
  CHECK(!r.board.poweredOff);
  r.pressPwr();  // still down when the check-in hands back
  CHECK(!r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());
  CHECK(r.board.backlight);

  // The next idle spell tries again before powering off.
  r.net.wifiUp = true;
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(r.net.connects, 2);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK(r.board.poweredOff);
}

TEST(a_press_during_the_check_in_before_power_off_wakes_the_screen) {
  Rig r;
  r.net.wifiUp = false;  // the long kind: every try runs to its end
  r.board.pressInWatch = true;
  r.boot();
  while (r.net.connects == 0) r.run(10);
  CHECK(r.board.backlight);  // lit by the press, while the check-in ran
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
  r.run(App::kIdlePowerOffMs / 2);
  CHECK(!r.board.poweredOff);  // a fresh idle spell, from the end of the check-in
}

TEST(the_last_check_in_survives_a_power_cycle) {
  Rig r;
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.board.poweredOff);

  // Switched on again an hour later: not due, so it powers off without Wi-Fi.
  r.t.advance(3600 * 1000);
  r.board.poweredOff = false;
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK_EQ(again.lastCheckIn(), r.storage.lastCheckIn);
  CHECK(!again.checkInDue());
  for (uint32_t i = 0; i < App::kIdlePowerOffMs + 1000; i += 10) {
    r.t.advance(10);
    again.update(r.t.ms, Inputs{false, false});
  }
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.net.connects, 1);
}

// ---------------------------------------------------------------- networks, token and settings in flash

namespace {

const char* const kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const char* const kOtherToken = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

}  // namespace

TEST(a_new_egg_has_the_default_settings_and_is_not_paired) {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  App app{AppDeps{clock, steps, storage, net, radio, board, ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  app.begin(t.ms, true);
  CHECK_EQ(std::string(app.config().tz), std::string("America/Chicago"));
  CHECK(app.config().pet == Pet::Unset);  // the app says dog or cat at pairing
  CHECK_EQ(std::string(app.config().petName), std::string(""));  // not Luna: it may be a cat
  CHECK(app.config().miles);
  CHECK(ui.style.miles);
  CHECK(ui.style.pet == Pet::Unset);
  CHECK_EQ(std::string(ui.style.petName), std::string(""));
  CHECK(app.networks().empty());
  CHECK_EQ(std::string(app.token()), std::string(""));
  // The egg, asking to be shaken: setup mode only opens once it is (an_unhatched_egg_...).
  CHECK(app.mode() == Mode::Idle);
  CHECK(ui.idle.unhatched);
  CHECK(!radio.on);
}

TEST(an_egg_with_no_token_never_switches_the_radio_on) {
  Rig r;
  r.storage.token.clear();
  r.storage.makeDog();  // a dog unpaired by firmware from before eggs hatched: an egg now
  r.boot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK_EQ(std::string(r.app.config().petName), std::string(""));
  CHECK(r.ui.idle.unhatched);
  r.run(500);
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.net.connects, 0);
  CHECK(r.app.lastSync().outcome == SyncOutcome::NotPaired);
  CHECK(r.board.beeps.back() == Beep::Error);
  CHECK(!r.radio.on);
  // An egg takes no walks.
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.app.queue().size(), 0u);
}

TEST(an_egg_with_no_saved_network_never_switches_the_radio_on) {
  Rig r;
  r.storage.pair({});
  r.boot();
  r.run(500);
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.net.connects, 0);
  CHECK(r.app.lastSync().outcome == SyncOutcome::NoWifi);
}

TEST(a_sync_uses_the_token_from_flash_and_remembers_the_network) {
  Rig r;
  r.storage.pair({{"Home", "password1"}, {"Pat's iPhone", "hotspot99"}}, kOtherToken);
  r.net.joins = 1;
  r.boot();
  r.run(500);
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(r.net.savedAtConnect, 2u);
  CHECK_EQ(r.net.tokens.size(), 1u);
  CHECK_EQ(r.net.tokens[0], std::string(kOtherToken));
  CHECK_EQ(std::string(r.app.networks().lastUsed()), std::string("Pat's iPhone"));
  CHECK_EQ(r.storage.networkSaves, 1);
  r.pressPwr(1200);  // the same network again: nothing to save
  r.run(50);
  CHECK_EQ(r.storage.networkSaves, 1);

  r.tap(200, kBarRow);  // INFO
  CHECK_EQ(std::string(r.ui.info.lastNetwork), std::string("Pat's iPhone"));
  CHECK_EQ(r.ui.info.savedNetworks, 2u);

  NetworkList back;
  CHECK(r.storage.loadNetworks(back));
  CHECK_EQ(std::string(back.lastUsed()), std::string("Pat's iPhone"));
}

TEST(secrets_h_seeds_a_new_egg_once) {
  const SeedNetwork nets[] = {{"Home", "password1"}, {"Friend", "hotspot99"}};
  Rig r;
  r.storage = fake::Storage();
  App first{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0", {nets, 2, kToken}}};
  first.begin(r.t.ms, true);
  CHECK_EQ(first.networks().size(), 2u);
  CHECK_EQ(std::string(first.token()), std::string(kToken));
  CHECK_EQ(r.storage.token, std::string(kToken));
  CHECK(r.storage.seedMark != 0);

  // Later the app removes a network (here, straight in flash). The same build boots again and
  // leaves the egg's list alone.
  NetworkList n;
  r.storage.loadNetworks(n);
  n.remove("Friend");
  r.storage.saveNetworks(n);
  int saves = r.storage.networkSaves;
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0", {nets, 2, kToken}}};
  again.begin(r.t.ms, true);
  CHECK_EQ(again.networks().size(), 1u);
  CHECK_EQ(r.storage.networkSaves, saves);

  // A build with a changed secrets.h copies in what it carries.
  const SeedNetwork changed[] = {{"Home", "password1"}, {"Friend", "newpassword"}};
  App reflashed{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui},
                Identity{"dogtama-7f3a", "0.1.0", {changed, 2, kToken}}};
  reflashed.begin(r.t.ms, true);
  CHECK_EQ(reflashed.networks().size(), 2u);
  CHECK_EQ(std::string(reflashed.networks()[1].pass), std::string("newpassword"));
}

TEST(a_placeholder_token_in_secrets_h_keeps_the_eggs_own) {
  const SeedNetwork nets[] = {{"Home", "password1"}};
  Rig r;
  r.storage.pair({}, kOtherToken);
  App app{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui},
          Identity{"dogtama-7f3a", "0.1.0", {nets, 1, "paste-the-64-hex-character-token-here"}}};
  app.begin(r.t.ms, true);
  CHECK_EQ(std::string(app.token()), std::string(kOtherToken));
  CHECK_EQ(r.storage.tokenSaves, 0);
  CHECK_EQ(app.networks().size(), 1u);
}

TEST(a_development_build_flashed_onto_a_paired_egg_keeps_its_token) {
  const SeedNetwork nets[] = {{"Home", "password1"}};
  Rig r;
  r.storage.pair({}, kOtherToken);  // paired with the app, say
  App app{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0", {nets, 1, kToken}}};
  app.begin(r.t.ms, true);
  CHECK_EQ(std::string(app.token()), std::string(kOtherToken));
  CHECK_EQ(r.storage.token, std::string(kOtherToken));
  CHECK(app.seeded().tokenKept);
  CHECK_EQ(app.seeded().networks, 1u);
}

TEST(the_units_tile_on_menu_switches_the_egg_between_miles_and_km) {
  Rig r;
  r.boot();
  r.run(500);
  CHECK(r.ui.style.miles);
  r.tap(40, kBarRow);  // MENU
  int styles = r.ui.styles;
  r.tap(60, 100);  // UNITS
  CHECK(r.app.mode() == Mode::Menu);
  CHECK(!r.app.config().miles);
  CHECK(!r.ui.style.miles);
  CHECK_EQ(r.ui.styles, styles + 1);
  CHECK_EQ(r.ui.last, std::string("menu"));
  CHECK(!r.storage.config.miles);
  CHECK(r.ui.keys.back() == Key::Units);

  // A sync's config never touches it.
  r.pressPwr(1200);
  r.run(50);
  CHECK(!r.app.config().miles);

  // It survives a power cycle.
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK(!again.config().miles);
  CHECK(!r.ui.style.miles);

  r.tap(40, kBarRow);  // the sync went back to idle: MENU, then UNITS again
  r.tap(60, 100);
  CHECK(r.app.config().miles);
  CHECK(r.storage.config.miles);
}

// ---------------------------------------------------------------- setup mode

namespace {

using K = SetupNews::Kind;
constexpr int kPairX = 120, kPairY = 86;  // the PAIR box on INFO
constexpr int kCancelX = 20;              // CANCEL, the left third of the bar on setup

// An egg fresh from the factory: no token, no networks.
void unpaired(Rig& r) {
  r.storage.token.clear();
  r.storage.networksBlob.clear();
}

// Shakes an unhatched egg on its lit home screen until setup mode opens, as FEED fills the bowl.
void hatch(Rig& r) {
  r.run(500);
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
}

}  // namespace

TEST(an_unhatched_egg_asks_to_be_shaken_and_cracks_as_the_shakes_add_up) {
  Rig r;
  unpaired(r);
  r.boot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.screenOn());
  CHECK(!r.radio.on);
  CHECK(r.ui.idle.unhatched);
  CHECK_EQ(r.ui.idle.hatch, 0);
  r.run(500);
  CHECK(r.steps.shaking);
  CHECK(r.steps.running);  // switched on for the shakes, as for FEED
  CHECK(r.board.beeps.empty());
  // A third of the way, its first crack, with a soft chime.
  r.steps.shakeCount = App::kHatchJolts / 4;
  r.run(App::kShakePollMs + 10);
  CHECK(r.ui.idle.hatch < kFirstCrackPct);
  CHECK(r.board.beeps.empty());
  r.steps.shakeCount = App::kHatchJolts / 2;
  r.run(App::kShakePollMs + 10);
  CHECK_EQ(r.ui.idle.hatch, 50);
  CHECK(!r.radio.on);
  CHECK_EQ(r.board.beeps.size(), 1u);
  CHECK(r.board.beeps.back() == Beep::FirstCrack);
  // It waits, cracked, while the screen is lit; shaking keeps it lit.
  r.run(App::kScreenTimeoutMs - 5000);
  r.steps.shakeCount = App::kHatchJolts - 1;  // past two thirds: the second crack, a higher chime
  r.run(App::kShakePollMs + 10);
  CHECK_EQ(r.board.beeps.size(), 2u);
  CHECK(r.board.beeps.back() == Beep::SecondCrack);
  r.run(10000);
  CHECK_EQ(r.board.beeps.size(), 2u);
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
  // Dark: shakes don't count, and the next lit screen starts again from none.
  r.run(App::kScreenTimeoutMs);
  CHECK(!r.app.screenOn());
  CHECK(!r.steps.shaking);
  CHECK(!r.steps.running);
  r.steps.shakeCount = App::kHatchJolts * 2;
  r.run(1000);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.radio.on);
  r.pressBoot();  // lights it
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);  // no MENU on an egg
  CHECK(r.steps.shaking);
  CHECK_EQ(r.steps.shakeCount, 0u);
  CHECK_EQ(r.ui.idle.hatch, 0);
  r.board.beeps.clear();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.radio.on);
  CHECK(!r.steps.shaking);
  CHECK(!r.steps.running);
  // Hatched in one go: no crack chimes, only the hatch's, once the pairing screen is up.
  CHECK_EQ(r.board.beeps.size(), 1u);
  CHECK(r.board.beeps.back() == Beep::Hatched);
  r.run(5000);
  CHECK_EQ(r.board.beeps.size(), 1u);
}

TEST(an_unhatched_egg_has_no_other_way_into_setup_mode) {
  Rig r;
  unpaired(r);
  r.boot();
  r.run(500);
  // INFO, with no PAIR box: a tap where it is on a paired egg does nothing, and BACK goes home.
  r.tap(20, kBarRow);
  CHECK(r.app.mode() == Mode::Info);
  CHECK(!r.ui.info.pair);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Info);
  CHECK(!r.radio.on);
  r.tap(20, kBarRow);
  CHECK(r.app.mode() == Mode::Idle);
  // Nor a button: BOOT has no MENU to open, and held it starts no walk.
  r.pressBoot();
  r.holdBoot();
  r.pressPwr();
  CHECK(r.app.mode() == Mode::Idle);
  r.tap(200, kBarRow);  // SHAKE! is no key
  r.tap(120, 100);      // nor the egg
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.radio.starts, 0);
  // A paired egg's INFO keeps its PAIR box.
  Rig paired;
  paired.boot();
  paired.run(500);
  paired.tap(200, kBarRow);
  CHECK(paired.app.mode() == Mode::Info);
  CHECK(paired.ui.info.pair);
}

TEST(a_hatched_egg_starts_setup_mode_showing_a_code_and_offering_a_token_hash) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.app.screenOn());
  CHECK(r.radio.on);
  CHECK_EQ(r.radio.name, std::string("EGG-7f3a"));
  CHECK_EQ(r.radio.code, std::string("ABCDEF"));  // the fake's random bytes count up from 0
  CHECK_EQ(r.ui.last, std::string("setup"));
  CHECK_EQ(std::string(r.ui.setup.code), std::string("ABCDEF"));
  CHECK_EQ(std::string(r.ui.setup.radioName), std::string("EGG-7f3a"));
  CHECK(r.ui.setup.step == SetupStep::Waiting);
  CHECK(r.ui.setup.counting);
  CHECK_EQ(r.ui.setup.msLeft, SetupSession::kQuietMs);
  // luna-info shows the hash of a token made from the next 32 bytes, never the token itself.
  uint8_t bytes[kTokenBytes];
  for (size_t i = 0; i < kTokenBytes; i++) bytes[i] = static_cast<uint8_t>(32 + i);
  char token[kTokenMax], hash[kTokenMax];
  tokenFromBytes(bytes, token);
  tokenHash(token, hash);
  CHECK_EQ(r.radio.info, infoAnswer("dogtama-7f3a", "3c8427e17f3a", "0.1.0", hash, true, nullptr, "none"));
  CHECK(r.radio.info.find(token) == std::string::npos);
  CHECK_EQ(std::string(r.app.token()), std::string(""));  // only kept once the phone commits
}

TEST(a_joined_network_is_checked_before_the_egg_calls_it_joined) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  r.net.reachMs = 2500;
  r.radio.phonePairs("Cafe", "latte1234");
  r.run(20);
  // One question to the backend from the network, its answer told to the radio (which takes the
  // commit only after), and luna-info following along: joining until then, online after.
  CHECK_EQ(r.net.reaches, 1);
  CHECK_EQ(r.radio.confirms.size(), 1u);
  CHECK(r.radio.confirms[0]);
  auto said = [&](const char* what) {
    for (size_t i = 0; i < r.radio.infos.size(); i++)
      if (r.radio.infos[i].find(what) != std::string::npos) return static_cast<int>(i);
    return -1;
  };
  CHECK(said(R"("net":"none")") >= 0);
  CHECK(said(R"("net":"joining")") > said(R"("net":"none")"));
  CHECK(said(R"("net":"online")") > said(R"("net":"joining")"));
  // CHECKING INTERNET was on the screen while it asked, and the pairing went through after.
  bool checking = false;
  for (const SetupView& v : r.ui.setups) checking |= v.step == SetupStep::Checking;
  CHECK(checking);
  CHECK(r.ui.setup.step == SetupStep::Paired);
  CHECK(tokenIsValid(r.app.token()));
  CHECK_EQ(std::string(r.app.networks()[0].ssid), std::string("Cafe"));
}

TEST(a_network_with_no_internet_is_left_and_another_can_be_sent) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  // The hotel's Wi-Fi lets the egg in and leads to a sign-in page: the backend doesn't answer.
  r.net.reachOk = false;
  r.radio.phonePairs("Hotel", "room1234");
  r.run(20);
  CHECK_EQ(r.net.reaches, 1);
  CHECK_EQ(r.radio.confirms.size(), 1u);
  CHECK(!r.radio.confirms[0]);  // the radio leaves the network, and takes no commit
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.ui.setup.step == SetupStep::JoinFailed);
  CHECK(r.ui.setup.noInternet);
  CHECK(!r.ui.setup.notFound && !r.ui.setup.noAnswer);
  CHECK(r.radio.info.find(R"("join":"no_internet")") != std::string::npos);
  CHECK(r.radio.info.find(R"("net":"none")") != std::string::npos);
  CHECK_EQ(std::string(r.app.token()), std::string(""));  // nothing was kept
  CHECK_EQ(r.app.networks().size(), 0u);
  // The phone is told, and sends the home network instead, which leads somewhere.
  r.net.reachOk = true;
  r.radio.news(K::Joining, "Home", "password1");
  r.radio.news(K::Joined);
  r.radio.news(K::Committed);
  r.run(20);
  CHECK_EQ(r.net.reaches, 2);
  CHECK(r.radio.confirms.back());
  CHECK(r.ui.setup.step == SetupStep::Paired);
  CHECK(!r.ui.setup.noInternet);
  CHECK_EQ(r.app.networks().size(), 1u);
  CHECK_EQ(std::string(r.app.networks()[0].ssid), std::string("Home"));
}

// The phone leaves while the egg is asking the backend. The real radio takes the egg off the network
// at once (ble_setup), so the check usually comes back with nothing, but the answer may have come
// just before: either way the egg ends up waiting for a phone, on no network, with nothing kept.
TEST(a_phone_that_leaves_during_the_check_finds_the_egg_waiting_again) {
  for (bool answered : {false, true}) {
    Rig r;
    unpaired(r);
    r.boot();
    hatch(r);
    r.radio.news(K::PhoneConnected);
    r.radio.news(K::CodeOk);
    r.radio.news(K::Joining, "Cafe", "latte1234");
    r.radio.news(K::Joined);
    r.net.reachOk = answered;
    r.net.duringReach = [&r] { r.radio.news(K::PhoneLeft); };
    r.run(20);
    CHECK_EQ(r.net.reaches, 1);
    CHECK_EQ(r.radio.confirms.size(), 1u);
    CHECK(r.ui.setup.step == SetupStep::Waiting);
    CHECK(r.radio.info.find(R"("net":"none")") != std::string::npos);
    CHECK(r.app.mode() == Mode::Setup);
    CHECK_EQ(std::string(r.app.token()), std::string(""));
    CHECK_EQ(r.app.networks().size(), 0u);
    // The next phone pairs as if nothing had happened.
    r.net.duringReach = nullptr;
    r.net.reachOk = true;
    r.radio.phonePairs("Home", "password1");
    r.run(20);
    CHECK_EQ(r.net.reaches, 2);
    CHECK(r.ui.setup.step == SetupStep::Paired);
    CHECK_EQ(r.app.networks().size(), 1u);
    CHECK_EQ(std::string(r.app.networks()[0].ssid), std::string("Home"));
  }
}

TEST(a_phone_that_leaves_after_the_check_and_before_its_commit_finds_the_egg_waiting_again) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  r.radio.news(K::PhoneConnected);
  r.radio.news(K::CodeOk);
  r.radio.news(K::Joining, "Cafe", "latte1234");
  r.radio.news(K::Joined);
  r.run(20);
  CHECK_EQ(r.net.reaches, 1);
  CHECK(r.ui.setup.step == SetupStep::Joined);
  r.radio.news(K::PhoneLeft);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::Waiting);
  CHECK(r.radio.info.find(R"("net":"none")") != std::string::npos);
  CHECK(r.app.mode() == Mode::Setup);
}

TEST(pairing_keeps_the_token_and_the_network_then_syncs_with_them) {
  Rig r;
  r.storage.pair({{"Home", "password1"}}, "");
  NetworkList had;
  r.storage.loadNetworks(had);
  had.setRev(5);  // from an earlier pairing
  r.storage.saveNetworks(had);
  r.boot();
  hatch(r);
  CHECK(r.app.mode() == Mode::Setup);
  r.radio.phonePairs("Cafe", "latte1234");
  r.run(20);
  CHECK(!r.radio.on);
  CHECK_EQ(r.radio.stops, 1);
  CHECK(tokenIsValid(r.app.token()));
  CHECK_EQ(r.storage.token, std::string(r.app.token()));
  char hash[kTokenMax];
  tokenHash(r.app.token(), hash);
  CHECK(r.radio.info.find(hash) != std::string::npos);  // the token the backend has the hash of
  // The new network goes first, as the backend lists its newest.
  CHECK_EQ(r.app.networks().size(), 2u);
  CHECK_EQ(std::string(r.app.networks()[0].ssid), std::string("Cafe"));
  CHECK_EQ(std::string(r.app.networks()[0].pass), std::string("latte1234"));
  NetworkList fromFlash;
  CHECK(r.storage.loadNetworks(fromFlash));
  CHECK_EQ(fromFlash.find("Cafe"), 0);
  // PAIRED! on the setup screen, then the sync with the new token.
  CHECK(r.ui.setup.step == SetupStep::Paired);
  CHECK(std::find(r.ui.log.begin(), r.ui.log.end(), "syncing") != r.ui.log.end());
  r.run(100);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.net.tokens.back(), std::string(r.app.token()));
  CHECK(r.ui.syncResult.outcome == SyncOutcome::Ok);
  CHECK_EQ(std::string(r.app.networks().lastUsed()), std::string("Cafe"));
  // Revision 0, so that first sync asks for the app's whole list, which has Cafe in it now.
  CHECK_EQ(fromFlash.rev(), 0u);
  CHECK(r.net.bodies.back().find("\"networks_rev\":0") != std::string::npos);
}

TEST(setup_mode_keeps_the_screen_lit_and_the_egg_on_until_it_runs_out) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  r.run(SetupSession::kQuietMs - 1000);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.app.screenOn());
  CHECK(!r.board.poweredOff);
  CHECK(r.radio.on);
  r.run(2000);
  CHECK(r.app.mode() == Mode::Idle);  // back to the egg, to be shaken again
  CHECK(r.ui.idle.unhatched);
  CHECK(!r.radio.on);
  CHECK_EQ(std::string(r.app.token()), std::string(""));
  // Then as ever: dark after a minute, off after 2 minutes, never having switched Wi-Fi on.
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  r.run(App::kIdlePowerOffMs);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.net.connects, 0);
}

TEST(stray_presses_dont_end_setup_but_cancel_and_a_walk_do) {
  Rig r;  // a paired dog, given a network from INFO's PAIR: an egg takes no walks
  r.boot();
  r.run(500);
  r.tap(200, kBarRow);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Setup);
  r.pressBoot();
  r.pressPwr();
  r.pressPwr(1200);
  r.tap(200, kBarRow);  // the time left: not a key
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.radio.on);
  CHECK_EQ(r.net.connects, 0);
  r.tap(kCancelX, kBarRow);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.radio.on);
  CHECK(r.ui.keys.back() == Key::Cancel);

  // PAIR on INFO starts it again; holding BOOT starts a walk and switches the radio off.
  r.tap(200, kBarRow);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.ui.keys.back() == Key::Pair);
  CHECK_EQ(r.radio.starts, 2);
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Walking);
  CHECK(!r.radio.on);
  CHECK_EQ(r.radio.stops, 2);
}

TEST(cancel_on_a_hatched_egg_goes_back_to_the_egg) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  CHECK(r.app.mode() == Mode::Setup);
  r.tap(kCancelX, kBarRow);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.ui.idle.unhatched);
  CHECK(!r.radio.on);
  r.run(500);
  CHECK(r.steps.shaking);  // from the start again
  CHECK_EQ(r.ui.idle.hatch, 0);
  hatch(r);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK_EQ(r.radio.starts, 2);
}

TEST(a_pwr_press_from_setup_mode_does_nothing_on_idle_either) {
  Rig r;
  r.boot();
  r.run(500);  // let go of the power-on press
  r.tap(200, kBarRow);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Setup);
  r.run(300, false, true);  // PWR down in setup mode
  r.run(80, false, true, Touch{true, static_cast<int16_t>(kCancelX), static_cast<int16_t>(kBarRow)});
  r.run(100, false, true);  // CANCEL with PWR still down, before its second is up
  CHECK(r.app.mode() == Mode::Idle);
  r.run(1500, false, true);  // past the second on idle: no sync while held
  CHECK_EQ(r.net.connects, 0);
  CHECK(r.ui.offHolds.empty());
  r.run(kSwitchOffHoldMs, false, true);
  CHECK(r.app.mode() == Mode::Idle);
  r.run(200);  // nor when let go
  CHECK_EQ(r.net.connects, 0);
  CHECK(!r.board.poweredOff);
  r.pressPwr(1500);  // the next press is a hold again
  r.run(50);
  CHECK_EQ(r.net.connects, 1);
}

TEST(a_paired_egg_that_doesnt_commit_keeps_its_token_and_networks) {
  Rig r;
  r.boot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.radio.starts, 0);
  r.tap(200, kBarRow);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Setup);
  // The phone gets the egg onto its network, then never commits (say the backend said no). While
  // it stays connected the egg waits; once it has gone, 5 minutes.
  r.radio.news(K::PhoneConnected);
  r.radio.news(K::CodeOk);
  r.radio.news(K::Joining, "Cafe", "latte1234");
  r.radio.news(K::Joined);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::Joined);
  CHECK_EQ(std::string(r.ui.setup.network), std::string("Cafe"));
  CHECK(!r.ui.setup.counting);
  r.run(3 * SetupSession::kQuietMs);
  CHECK(r.app.mode() == Mode::Setup);
  r.radio.news(K::PhoneLeft);
  r.run(20);
  // It waits for a phone again, off the network, as before the first one came.
  CHECK(r.ui.setup.step == SetupStep::Waiting);
  CHECK_EQ(std::string(r.ui.setup.network), std::string(""));
  CHECK(r.ui.setup.counting);
  CHECK_EQ(r.ui.setup.msLeft, SetupSession::kQuietMs);
  r.run(SetupSession::kQuietMs + 100);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.radio.on);
  CHECK_EQ(r.storage.token, std::string(kToken));
  CHECK_EQ(r.storage.tokenSaves, 0);
  CHECK_EQ(r.app.networks().size(), 1u);
  CHECK_EQ(r.app.networks().find("Cafe"), -1);
}

TEST(the_setup_screen_follows_the_phone) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  r.run(60000);
  r.radio.news(K::PhoneConnected);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::Phone);
  CHECK(!r.ui.setup.counting);  // no time left shown while a phone is connected
  r.radio.news(K::WrongCode);
  r.run(20);
  CHECK(r.ui.setup.wrongCode);
  r.radio.news(K::CodeOk);
  r.radio.news(K::Joining, "Nope", "password1");
  r.radio.news(K::JoinFailed, "", "", true);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::JoinFailed);
  CHECK(r.ui.setup.notFound);
  CHECK(!r.ui.setup.noAnswer);
  CHECK(!r.ui.setup.wrongCode);
  // A router that never let the egg in is shown as that, not as a wrong password or a missing network.
  r.radio.news(K::Joining, "Quiet", "password1");
  r.run(20);
  CHECK(r.radio.info.find("\"join\":") == std::string::npos);  // nothing to tell while it tries
  CHECK(r.radio.info.find(R"("net":"joining")") != std::string::npos);
  r.radio.news(K::JoinFailed, "", "", false, true);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::JoinFailed);
  CHECK(r.ui.setup.noAnswer);
  CHECK(!r.ui.setup.notFound);
  // luna-info tells the phone, which only hears "wrong password" from the provisioning messages.
  CHECK(r.radio.info.find(R"("join":"no_answer")") != std::string::npos);
  CHECK(r.radio.info.find(R"("device_id":"dogtama-7f3a")") != std::string::npos);
  r.radio.news(K::PhoneLeft);
  r.run(20);
  CHECK(r.ui.setup.step == SetupStep::Waiting);
  CHECK(r.ui.setup.counting);
  CHECK_EQ(r.ui.setup.msLeft, SetupSession::kQuietMs);
  CHECK_EQ(std::string(r.ui.setup.code), std::string("ABCDEF"));
}

TEST(each_setup_session_has_its_own_code_and_token) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  std::string code = r.radio.code, info = r.radio.info;
  r.tap(kCancelX, kBarRow);
  hatch(r);
  CHECK(r.radio.code != code);
  CHECK(r.radio.info != info);
  CHECK_EQ(r.radio.code.size(), kCodeLen);
}

TEST(a_radio_that_wont_start_leaves_the_egg_on_info) {
  Rig r;
  r.radio.startOk = false;
  r.boot();
  r.tap(200, kBarRow);
  r.tap(kPairX, kPairY);
  CHECK(r.app.mode() == Mode::Info);
  CHECK(r.board.beeps.back() == Beep::Error);
  CHECK(!r.radio.on);
}

TEST(five_wrong_codes_bring_a_new_code_and_token) {
  Rig r;
  unpaired(r);
  r.boot();
  hatch(r);
  std::string code = r.radio.code, info = r.radio.info;
  for (int i = 0; i < SetupSession::kMaxWrongCodes; i++) {
    r.radio.news(K::PhoneConnected);
    r.radio.news(K::WrongCode);
    r.radio.news(K::PhoneLeft);
  }
  r.run(20);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK_EQ(r.radio.starts, 2);
  CHECK_EQ(r.radio.stops, 1);
  CHECK(r.radio.on);
  CHECK(r.radio.code != code);
  CHECK(r.radio.info != info);
  CHECK_EQ(std::string(r.ui.setup.code), r.radio.code);
  CHECK(!r.ui.setup.wrongCode);
}

// ---------------------------------------------------------------- what a sync brings from the app

TEST(unpaired_in_the_app_the_egg_uploads_then_forgets_its_pairing_and_is_an_egg_again) {
  Rig r;
  r.boot();
  r.run(500);
  r.holdBoot();
  r.walk(5);
  r.holdBoot();
  char id[kWalkIdMax];
  formatWalkId("dogtama-7f3a", r.app.queue()[0].startEpoch, id);
  r.net.replies.push_back(
      {200, std::string("{\"accepted\":[\"") + id + "\"],\"paired\":false,\"networks_rev\":7,\"networks\":[]}", 400});
  r.pressBoot();  // skip the rest of the summary
  r.keepFind();
  r.run(50);
  CHECK(r.app.queue().empty());  // the backend still took the walk
  CHECK_EQ(r.app.stats().allTime.walks, 1u);
  CHECK_EQ(std::string(r.app.token()), std::string(""));
  CHECK_EQ(r.storage.token, std::string(""));
  CHECK(r.app.networks().empty());
  NetworkList fromFlash;
  CHECK(r.storage.loadNetworks(fromFlash));
  CHECK(fromFlash.empty());
  CHECK_EQ(fromFlash.rev(), 0u);
  // An unhatched egg again: no pet, no name, asking to be shaken; the stats stay.
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.radio.on);
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK_EQ(std::string(r.app.config().petName), std::string(""));
  DeviceConfig saved;
  CHECK(r.storage.loadConfig(saved));
  CHECK(saved.pet == Pet::Unset);
  CHECK(r.ui.style.pet == Pet::Unset);
  CHECK(r.ui.idle.unhatched);
  CHECK_EQ(r.app.stats().allTime.walks, 1u);
  // It takes no walks; a shake opens setup mode for the next pairing.
  r.holdBoot();
  CHECK(r.app.mode() == Mode::Idle);
  hatch(r);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK(r.radio.on);
  CHECK_EQ(r.net.connects, 1);
}

TEST(a_name_and_pet_in_the_unpairing_reply_dont_bring_the_pet_back) {
  Rig r;
  r.storage.makeCat();
  r.boot();
  r.run(500);
  r.net.replies.push_back({200, R"({"accepted":[],"paired":false,"config":{"pet":"cat","name":"Biscuit"}})", 400});
  r.pressPwr(1200);
  r.run(50);
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK_EQ(std::string(r.app.config().petName), std::string(""));
  CHECK(!r.app.counting());  // a cat's day stops counting with him
  CHECK(r.ui.idle.unhatched);
  CHECK(r.app.mode() == Mode::Idle);
}

TEST(unpaired_at_a_quiet_check_in_the_egg_is_an_egg_at_the_next_power_on) {
  Rig r;
  r.boot();
  r.net.replies.push_back({200, R"({"accepted":[],"paired":false})", 400});
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.radio.starts, 0);  // never in the dark
  CHECK_EQ(r.storage.token, std::string(""));

  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK(again.mode() == Mode::Idle);
  CHECK(again.config().pet == Pet::Unset);
  CHECK(r.ui.idle.unhatched);
  CHECK(!r.radio.on);
}

TEST(a_401_keeps_the_token_and_offers_setup_while_the_screen_is_lit) {
  Rig r;
  r.boot();
  r.run(500);
  r.net.replies.push_back({401, R"({"error":"unauthorized"})", 300});
  r.pressPwr(1200);
  r.run(50);
  CHECK(r.app.lastSync().outcome == SyncOutcome::AuthFailed);
  CHECK(r.app.mode() == Mode::Setup);
  CHECK_EQ(r.storage.token, std::string(kToken));
  CHECK_EQ(r.app.networks().size(), 1u);
  r.tap(kCancelX, kBarRow);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(std::string(r.app.token()), std::string(kToken));
  CHECK_EQ(r.storage.tokenSaves, 0);

  // At the quiet check-in before power-off it only tries again: nothing lights up.
  r.net.replies.push_back({401, R"({"error":"unauthorized"})", 300});
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK_EQ(r.net.connects, 2);
  CHECK(r.board.poweredOff);
  CHECK_EQ(r.radio.starts, 1);
  CHECK_EQ(r.storage.token, std::string(kToken));
}

TEST(the_apps_settings_restyle_the_screen_and_set_the_clocks_zone) {
  Rig r;
  r.boot();
  r.run(500);
  int styles = r.ui.styles;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"stride_m":0.7,"tz":"Europe/Lisbon",
      "tz_posix":"WET0WEST,M3.5.0/1,M10.5.0","name":"Biscuit","walk_interval_h":6}})", 400});
  r.pressPwr(1200);
  r.run(50);
  CHECK_EQ(std::string(r.ui.style.petName), std::string("Biscuit"));
  CHECK(r.ui.styles > styles);
  CHECK_EQ(r.clock.tz, std::string("WET0WEST,M3.5.0/1,M10.5.0"));
  CHECK_EQ(r.storage.config.walkEveryH, 6);
  CHECK_EQ(std::string(r.storage.config.tzPosix), std::string("WET0WEST,M3.5.0/1,M10.5.0"));

  // Switched on again, the egg uses the backend's rule straight away.
  r.clock.tz.clear();
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK_EQ(r.clock.tz, std::string("WET0WEST,M3.5.0/1,M10.5.0"));
  CHECK_EQ(std::string(r.ui.style.petName), std::string("Biscuit"));
}

TEST(the_idle_mood_follows_the_owners_time_between_walks) {
  Rig r;
  r.storage.config.walkEveryH = 2;
  r.storage.hasConfig = true;
  r.net.ntpAfterMs = -1;  // leave the clock alone: the rig's NTP answer is from before the walk
  r.boot();
  CHECK(r.ui.idle.mood == Mood::Sleeping);  // no walk yet
  r.holdBoot();
  r.walk(1);
  r.holdBoot();
  r.run(App::kSummaryMs + 100);
  r.keepFind();
  CHECK(r.ui.idle.mood == Mood::Happy);
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  r.t.epoch += 3 * 3600;  // past the 2 hours, short of twice that
  r.pressBoot();
  CHECK(r.ui.last == "idle");
  CHECK(r.ui.idle.mood == Mood::Restless);
}
