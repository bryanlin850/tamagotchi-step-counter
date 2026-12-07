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

  // A paired dog (or cat) egg at a local time on the Monday, checked in just then, with the
  // backend's reminder defaults (a dog's walks at 11:00, 19:00 and 22:00; food and litter off).
  explicit Rig(bool cat = false, int hour = 10, int minute = 58) {
    t.epoch = localAt(hour, minute);
    net.ntpAfterMs = -1;  // the clock is right; a sync leaves it alone
    storage.pair();
    if (cat) storage.makeCat();
    else storage.makeDog();
    storage.lastCheckIn = t.epoch;
  }
  // The reminder groups in flash before boot, changed from the defaults.
  void groups(const std::function<void(CareState&)>& change) {
    CareState c;
    change(c);
    storage.saveCare(c);
    storage.careSaves = 0;
  }
  void boot() {
    app.begin(t.ms, true);
    run(500);  // let go of the power-on press
  }
  void run(uint32_t ms, bool bootDown = false, bool pwrDown = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{bootDown, pwrDown};
      if (app.touchActive()) in.touch = touch;
      app.update(t.ms, in);
    }
  }
  // Nothing pressed, a second a loop, until the local time.
  void until(int hour, int minute, int second = 0) {
    uint32_t target = localAt(hour, minute) + second;
    while (t.epoch < target) {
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
  void dark() { run(App::kScreenTimeoutMs + 100); }
  void later() { tap(180, 240); }   // LATER, on the touch bar's right half
  void answer() { tap(60, 240); }   // FEED or CLEAN, on its left half
};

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

TEST(a_dogs_walk_reminder_rings_with_a_bark_and_lights_the_screen) {
  Rig r;
  r.boot();
  r.dark();
  CHECK(!r.app.screenOn());
  r.until(10, 59, 59);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.board.plays.empty());
  r.until(11, 0, 1);
  CHECK(r.app.mode() == Mode::Ring);
  CHECK(r.app.screenOn());
  CHECK_EQ(r.ui.last, std::string("ring"));
  CHECK(r.ui.ring.group == Remind::Walk);
  CHECK_EQ(r.board.plays.size(), 1u);
  CHECK(r.board.plays[0] == Sound::DogWalk);
  // Again every 20 s, three times in all, and dark after a minute: it waits, with its bubble.
  r.run(App::kRingRepeatMs);
  CHECK_EQ(r.board.plays.size(), 2u);
  r.run(App::kRingRepeatMs);
  CHECK_EQ(r.board.plays.size(), 3u);
  r.run(App::kRingRepeatMs - 3000);
  CHECK(r.app.screenOn());
  r.run(3000);
  CHECK(!r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
  r.run(App::kRingRepeatMs * 2);
  CHECK_EQ(r.board.plays.size(), 3u);
  r.pressBoot();
  CHECK_EQ(r.ui.last, std::string("idle"));
  CHECK_EQ(r.ui.idle.careDue, kWalkBit);
  // The hour over, it waits no more.
  r.dark();
  r.until(12, 0, 1);
  r.pressBoot();
  CHECK_EQ(r.ui.idle.careDue, 0);
  CHECK_EQ(r.board.plays.size(), 3u);
}

TEST(later_leaves_the_reminder_waiting_and_it_does_not_ring_again) {
  Rig r;
  r.boot();
  r.until(11, 0, 1);  // lit or dark, it rings
  CHECK(r.app.mode() == Mode::Ring);
  r.later();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.idle.careDue, kWalkBit);
  CHECK_EQ(r.board.plays.size(), 1u);  // LATER stops the repeats
  r.run(App::kRingRepeatMs * 3);
  r.until(11, 30);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.board.plays.size(), 1u);
}

TEST(a_walk_before_the_time_keeps_it_quiet_and_needs_no_sync) {
  Rig r(false, 10, 50);
  r.storage.stats.lastWalkEnd = localAt(9, 30);  // nearer 11:00 than last night's 22:00, and within 3 h
  r.storage.hasStats = true;
  r.boot();
  r.dark();
  size_t posts = r.net.bodies.size();
  r.until(11, 10);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.board.plays.empty());
  CHECK_EQ(r.net.bodies.size(), posts);  // no quiet sync before it: nothing to hear
  r.pressBoot();
  CHECK_EQ(r.ui.idle.careDue, 0);
}

TEST(the_egg_syncs_quietly_five_minutes_before_a_time_once) {
  Rig r(false, 10, 50);
  r.boot();
  r.dark();
  size_t posts = r.net.bodies.size();
  r.until(10, 54, 59);
  CHECK_EQ(r.net.bodies.size(), posts);
  r.until(10, 55, 1);
  CHECK_EQ(r.net.bodies.size(), posts + 1);
  CHECK(!r.app.screenOn());  // quietly
  r.until(10, 59);
  CHECK_EQ(r.net.bodies.size(), posts + 1);
}

TEST(a_feed_in_the_app_heard_at_the_quiet_sync_keeps_the_food_ring_quiet) {
  Rig r(false, 7, 50);
  r.groups([](CareState& c) { c.edit(Remind::Food) = times({8 * 60}); });
  r.boot();
  r.dark();
  // The phone's FED IT at 7:52, in the reply to the sync at 7:55.
  char reply[160];
  snprintf(reply, sizeof(reply), R"({"accepted":[],"rejected":[],"config":{"stride_m":0.7},"care":{"food":%lu,"litter":null}})",
           static_cast<unsigned long>(localAt(7, 52)));
  r.net.replies.push_back({200, reply, 300});
  r.until(7, 56);
  CHECK(r.net.replies.empty());
  CHECK_EQ(r.app.care().lastCare(CareKind::Food), localAt(7, 52));
  r.until(8, 5);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.board.plays.empty());
}

TEST(feed_on_a_food_ring_checks_it_off) {
  Rig r(false, 7, 59);
  r.groups([](CareState& c) { c.edit(Remind::Food) = times({8 * 60}); });
  r.boot();
  r.until(8, 0, 1);
  CHECK(r.app.mode() == Mode::Ring);
  CHECK(r.ui.ring.group == Remind::Food);
  CHECK(r.board.plays.at(0) == Sound::DogFood);
  r.answer();
  CHECK(r.app.mode() == Mode::Feed);
  CHECK_EQ(r.app.care().outboxSize(), 0u);  // not until the bowl is shaken full
  r.steps.shakeCount = App::kFeedJolts;
  r.run(App::kShakePollMs + 10);
  CHECK_EQ(r.app.care().outboxSize(), 1u);
  CHECK(r.app.care().outbox(0).kind == CareKind::Food);
  r.run(App::kFeedMs + 200);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.idle.careDue, 0);
}

TEST(a_cat_rings_for_food_and_the_litter_box_with_meows) {
  Rig r(true, 7, 59);
  r.groups([](CareState& c) {
    c.edit(Remind::Food) = times({8 * 60});
    c.edit(Remind::Litter) = times({8 * 60 + 30});
  });
  r.boot();
  r.until(8, 0, 1);
  CHECK(r.app.mode() == Mode::Ring);
  CHECK(r.ui.ring.group == Remind::Food);
  CHECK(r.board.plays.at(0) == Sound::CatFood);
  r.later();
  CHECK_EQ(r.ui.idle.careDue, kFoodBit);
  r.until(8, 30, 1);
  CHECK(r.app.mode() == Mode::Ring);
  CHECK(r.ui.ring.group == Remind::Litter);
  CHECK(r.board.plays.back() == Sound::CatLitter);
  r.answer();
  CHECK(r.app.mode() == Mode::Litter);
  r.tap(40, 160);
  r.tap(120, 160);
  r.tap(200, 160);
  CHECK(r.app.care().lastCare(CareKind::Litter) != 0u);
  r.run(3000);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.idle.careDue, kFoodBit);  // food still waits; the box is clean
}

TEST(a_pat_and_waiting_food_leave_a_cats_mood_bar_alone) {
  Rig r(true, 10, 0);  // no steps at 10 am: four blocks
  r.groups([](CareState& c) { c.edit(Remind::Food) = times({10 * 60 + 30}); });
  r.boot();
  CHECK_EQ(r.ui.idle.moodBlocks, 4);
  r.tap(120, 120);  // a pat
  CHECK_EQ(r.ui.idle.moodBlocks, 4);
  CHECK(r.ui.gains.empty());
  r.until(10, 30, 1);
  CHECK(r.app.mode() == Mode::Ring);
  r.later();
  CHECK_EQ(r.ui.idle.careDue, kFoodBit);
  CHECK_EQ(r.ui.idle.moodBlocks, 4);  // food waits: nothing is taken away
}

TEST(a_dog_egg_with_a_reminder_on_light_sleeps_instead_of_switching_off) {
  Rig r(false, 12, 0);
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(!r.board.poweredOff);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.app.canSleep());
  CHECK_EQ(r.app.sleepBudgetMs(r.t.ms), App::kDogSleepMs);
  // Every reminder off: off after its 2 idle minutes, as ever.
  Rig off(false, 12, 0);
  off.storage.remindersOff();
  off.boot();
  off.run(App::kIdlePowerOffMs + 1000);
  CHECK(off.board.poweredOff);
}

TEST(a_dog_egg_kept_on_for_its_reminders_switches_off_on_a_flat_battery) {
  Rig r(false, 12, 0);
  r.boot();
  r.run(App::kIdlePowerOffMs + 1000);
  CHECK(!r.board.poweredOff);  // on for its reminders
  r.board.battery = 3;
  r.run(App::kBatteryCheckMs + 1000);
  CHECK(!r.board.poweredOff);  // one reading isn't enough
  r.run(App::kBatteryCheckMs + 1000);
  CHECK(r.board.poweredOff);
}

TEST(a_ring_waits_for_the_home_screen_and_a_set_clock) {
  Rig r(false, 10, 59);
  r.boot();
  r.pressBoot();  // MENU
  CHECK(r.app.mode() == Mode::Menu);
  for (int i = 0; i < 3; i++) {  // 11:00 passes on MENU, kept lit by taps on its title
    r.run(25000);
    r.tap(180, 250);
  }
  CHECK(r.app.mode() == Mode::Menu);
  CHECK(r.board.plays.empty());
  r.tap(30, 240);  // BACK: home, and it rings
  CHECK(r.app.mode() == Mode::Ring);

  Rig unset(false, 10, 59);
  unset.clock.isValid = false;
  unset.boot();
  unset.until(11, 5);
  CHECK(unset.app.mode() == Mode::Idle);
  CHECK(unset.board.plays.empty());
}

TEST(sound_off_rings_without_a_sound) {
  Rig r(false, 10, 59);
  r.storage.config.sound = false;
  r.boot();
  r.until(11, 0, 1);
  CHECK(r.app.mode() == Mode::Ring);
  CHECK(r.board.plays.empty());
}

TEST(holding_boot_on_a_walk_ring_starts_the_walk) {
  Rig r(false, 10, 59);
  r.boot();
  r.until(11, 0, 1);
  CHECK(r.app.mode() == Mode::Ring);
  r.pressBoot(1200);
  CHECK(r.app.mode() == Mode::Walking);
}

// ---------------------------------------------------------------- the screens

namespace {

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};

void save(const Frame& f, const std::string& name) {
  const char* dir = getenv("LUNA_SCREENS_DIR");
  if (!dir) return;
  FILE* out = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
  if (!out) return;
  fprintf(out, "P6\n%d %d\n255\n", kScreenW, kScreenH);
  for (uint16_t c : f.px) {
    int r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    unsigned char rgb[3] = {static_cast<unsigned char>(r << 3 | r >> 2), static_cast<unsigned char>(g << 2 | g >> 4),
                            static_cast<unsigned char>(b << 3 | b >> 2)};
    fwrite(rgb, 1, 3, out);
  }
  fclose(out);
}

int differing(const Frame& a, const Frame& b, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) n += a.c.at(x, y) != b.c.at(x, y);
  return n;
}

ScreenStyle style(Pet p) {
  ScreenStyle st;
  snprintf(st.petName, sizeof(st.petName), "%s", p == Pet::Cat ? "Waymond" : "Luna");
  st.pet = p;
  return st;
}

IdleView idle(uint8_t careDue) {
  IdleView v{};
  v.batteryPct = 80;
  v.clockValid = true;
  v.localTimeS = 11 * 3600 + 5 * 60;
  v.careDue = careDue;
  return v;
}

}  // namespace

TEST(the_ring_screen_draws_for_each_group_and_pet) {
  struct Case {
    Pet pet;
    Remind group;
    const char* name;
  } cases[] = {{Pet::Dog, Remind::Walk, "ring-dog-walk"},
               {Pet::Dog, Remind::Food, "ring-dog-food"},
               {Pet::Cat, Remind::Food, "ring-cat-food"},
               {Pet::Cat, Remind::Litter, "ring-cat-litter"}};
  for (const Case& k : cases) {
    ScreenModel m;
    RingView v;
    v.group = k.group;
    m.showRing(v, 1000);
    Frame f, later;
    uint32_t next = drawScreen(f.c, m.state(), style(k.pet), 1000);
    CHECK(next < 1000u);  // it bobs
    int undrawn = 0;
    for (uint16_t p : f.px) undrawn += p == 0x1234;
    CHECK_EQ(undrawn, 0);
    drawScreen(later.c, m.state(), style(k.pet), 1400);
    CHECK(differing(f, later, 0, 0, kScreenW, 70) > 0);  // the bubble moved
    save(f, k.name);
  }
}

TEST(the_home_screen_shows_a_bubble_while_a_reminder_waits) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    const uint8_t due = pet == Pet::Cat ? kFoodBit | kLitterBit : kWalkBit;
    ScreenModel quiet, waiting, walkOnly;
    quiet.showIdle(idle(0), 1000);
    waiting.showIdle(idle(due), 1000);
    walkOnly.showIdle(idle(kWalkBit), 1000);
    Frame a, b, c;
    drawScreen(a.c, quiet.state(), style(pet), 1000);
    drawScreen(b.c, waiting.state(), style(pet), 1000);
    drawScreen(c.c, walkOnly.state(), style(pet), 1000);
    CHECK(differing(a, b, 120, 28, kScreenW, 80) > 200);  // the bubble by the pet's head
    // The mark on CARE: for food or the litter box, not for a walk (BOOT starts that).
    if (pet == Pet::Cat) CHECK(differing(a, b, kScreenW / 3, kBarTop, kScreenW * 2 / 3, kScreenH) > 0);
    CHECK_EQ(differing(a, c, kScreenW / 3, kBarTop, kScreenW * 2 / 3, kScreenH), 0);
    save(b, pet == Pet::Cat ? "idle-cat-care-due" : "idle-dog-walk-due");
  }
}

TEST(the_waiting_bubble_leaves_a_cats_mood_bar_alone) {
  for (uint32_t t : {1000u, 1500u}) {  // the bubble low and high in its bob
    IdleView calm = idle(0), due = idle(kFoodBit | kLitterBit);
    calm.moodBlocks = due.moodBlocks = 10;
    calm.mood = due.mood = Mood::Content;
    ScreenModel a, b;
    a.showIdle(calm, t);
    b.showIdle(due, t);
    Frame fa, fb;
    drawScreen(fa.c, a.state(), style(Pet::Cat), t);
    drawScreen(fb.c, b.state(), style(Pet::Cat), t);
    CHECK_EQ(differing(fa, fb, 0, 0, kScreenW, 42), 0);       // the clock, the battery and the bar are as they were
    CHECK(differing(fa, fb, 120, 42, kScreenW, 90) > 200);    // the bubble under the bar
  }
}

TEST(the_waiting_bubble_moves_under_update_ready) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    IdleView banner = idle(0), both = idle(kFoodBit);
    banner.update = both.update = UpdateNotice::Banner;
    ScreenModel a, b;
    a.showIdle(banner, 1000);
    b.showIdle(both, 1000);
    Frame fa, fb;
    drawScreen(fa.c, a.state(), style(pet), 1000);
    drawScreen(fb.c, b.state(), style(pet), 1000);
    CHECK_EQ(differing(fa, fb, 0, 0, kScreenW, kBannerBottom), 0);  // the banner is as it was...
    CHECK(differing(fa, fb, kScreenW / 2, kBannerBottom, kScreenW, kBannerBottom + 50) > 200);  // ...the bubble under it
    save(fb, pet == Pet::Cat ? "idle-cat-update-and-food" : "idle-dog-update-and-food");
  }
}

TEST(the_mark_on_care_is_a_small_bubble_with_a_red_bang) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    const kit::Theme& th = kit::themeFor(pet);
    ScreenModel waiting, walkOnly;
    waiting.showIdle(idle(kFoodBit), 1000);
    walkOnly.showIdle(idle(kWalkBit), 1000);
    Frame b, c;
    drawScreen(b.c, waiting.state(), style(pet), 1000);
    drawScreen(c.c, walkOnly.state(), style(pet), 1000);
    int bang = 0, bubble = 0, bangElsewhere = 0;
    for (int y = kBarTop; y < kScreenH; y++)
      for (int x = 0; x < kScreenW; x++) {
        const bool onCare = x >= kScreenW / 3 && x < kScreenW * 2 / 3;
        if (b.c.at(x, y) == th.alert) (onCare ? bang : bangElsewhere)++;
        if (onCare && b.c.at(x, y) == th.mint) bubble++;
        CHECK(c.c.at(x, y) != th.alert);
      }
    CHECK_EQ(bang, 3 * 8 + 3 * 3);  // the "!": a bar and a dot
    CHECK_EQ(bangElsewhere, 0);
    CHECK(bubble > 200);
    save(b, pet == Pet::Cat ? "idle-cat-food-due" : "idle-dog-food-due");
  }
}
