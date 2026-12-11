// MENU and CARE on fake hardware: the pages they open, reminder times and the cat's goal changed on
// the egg, FEED (the egg shaken to fill the bowl) and CLEAN LITTER, SOUND, and the quiet sync that
// takes what changed up.
#include <ArduinoJson.h>

#include <memory>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr uint16_t hm(int h, int m = 0) { return static_cast<uint16_t>(h * 60 + m); }

// Where to tap: a dog's MENU tiles are 120 x 66 (three rows), a cat's 120 x 50 (four), CARE's
// 120 x 100 (two rows), the bar starts at y 200.
struct At {
  int x, y;
};
constexpr At kCareKey{120, 250}, kBack{40, 250};
constexpr At kTopLeft{60, 30}, kTopRight{180, 30}, kMidLeft{60, 100}, kMidRight{180, 100}, kLowLeft{60, 166},
    kLowRight{180, 166};
constexpr At kCatGoal{60, 75};
constexpr At kFeedTile{60, 50}, kLitterTile{180, 50}, kFetchTile{60, 150}, kPlayTile{180, 150};
constexpr At kUpperHalf{120, 50}, kLowerHalf{120, 150};
constexpr At kToggle{120, 30}, kMinus{30, 100}, kPlus{210, 100}, kPrev{30, 170}, kNext{210, 170}, kAdd{120, 250},
    kRemove{210, 250};
constexpr At kGoalMinus{30, 160}, kGoalPlus{210, 160};  // DAILY GOAL's keys, below the goal

struct Rig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  std::unique_ptr<App> app;

  explicit Rig(Pet pet = Pet::Dog) {
    net.ntpEpoch = t.epoch;
    storage.pair();
    if (pet == Pet::Cat) storage.makeCat();
    else storage.makeDog();
    storage.lastCheckIn = t.epoch;  // checked in just now: no quiet check-in of its own
    app = make();
  }
  std::unique_ptr<App> make() {
    return std::make_unique<App>(AppDeps{clock, steps, storage, net, radio, board, ui},
                                 Identity{"dogtama-7f3a", "0.1.0", {}, "3c8427e17f3a"});
  }
  void boot() {
    app->begin(t.ms, true);
    run(500);
  }
  void reboot() {
    app = make();
    boot();
  }
  void run(uint32_t ms, bool boot = false, bool pwr = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{boot, pwr};
      if (app->touchActive()) in.touch = touch;
      app->update(t.ms, in);
    }
  }
  void tap(At a) {
    run(80, false, false, Touch{true, static_cast<int16_t>(a.x), static_cast<int16_t>(a.y)});
    run(100);
  }
  void pressBoot() {
    run(100, true);
    run(100);
  }
  Mode mode() const { return app->mode(); }
  const CareState& care() const { return app->care(); }
  JsonDocument sent(size_t i) {
    JsonDocument d;
    deserializeJson(d, net.bodies.at(i));
    return d;
  }
};

std::vector<uint16_t> list(const ReminderTimes& t) { return std::vector<uint16_t>(t.at, t.at + t.count); }

}  // namespace

TEST(boot_opens_menu_and_back_goes_up_a_level_at_a_time) {
  Rig r;
  r.boot();
  r.pressBoot();
  CHECK(r.mode() == Mode::Menu);
  r.tap(kTopRight);  // REMINDERS
  CHECK(r.mode() == Mode::Reminders);
  CHECK_EQ(r.ui.last, std::string("reminders"));
  r.tap(kLowerHalf);  // FOOD
  CHECK(r.mode() == Mode::Reminder);
  CHECK(r.ui.menu.group == Remind::Food);
  CHECK(r.ui.menu.times == r.care().group(Remind::Food));
  r.tap(kBack);
  CHECK(r.mode() == Mode::Reminders);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Menu);
  r.tap(kTopLeft);  // STATS
  CHECK(r.mode() == Mode::Stats);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Menu);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Idle);
  // BOOT from deep in goes straight home, and a dark screen does too.
  r.pressBoot();
  r.tap(kTopRight);
  r.tap(kUpperHalf);  // WALKS
  CHECK(r.mode() == Mode::Reminder);
  CHECK(r.ui.menu.group == Remind::Walk);
  r.pressBoot();
  CHECK(r.mode() == Mode::Idle);
  r.pressBoot();
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(r.mode() == Mode::Idle);
  CHECK(!r.app->screenOn());
}

TEST(holding_boot_on_menu_or_care_still_starts_a_walk) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  CHECK(r.mode() == Mode::Care);
  r.run(1200, true);
  r.run(100);
  CHECK(r.mode() == Mode::Walking);
}

TEST(a_food_reminder_changed_on_the_egg_is_saved_dated_and_survives_a_power_cycle) {
  Rig r;
  r.boot();
  r.pressBoot();
  r.tap(kTopRight);
  r.tap(kLowerHalf);  // FOOD: off, 8:00 and 18:00
  CHECK(!r.ui.menu.times.on);
  r.tap(kToggle);
  CHECK(r.care().group(Remind::Food).on);
  CHECK(r.care().isChanged(Remind::Food));
  CHECK_EQ(r.care().changedAt(Remind::Food), r.t.epoch);
  r.tap(kPlus);  // 8:00 -> 8:30
  CHECK(list(r.care().group(Remind::Food)) == (std::vector<uint16_t>{hm(8, 30), hm(18)}));
  CHECK_EQ(r.ui.menu.index, 0);
  r.tap(kNext);
  CHECK_EQ(r.ui.menu.index, 1);
  r.tap(kMinus);  // 18:00 -> 17:30
  r.tap(kAdd);    // an hour after the last: 18:30
  CHECK(list(r.care().group(Remind::Food)) == (std::vector<uint16_t>{hm(8, 30), hm(17, 30), hm(18, 30)}));
  CHECK_EQ(r.ui.menu.index, 2);
  r.tap(kPrev);
  r.tap(kRemove);  // 17:30 goes
  CHECK(list(r.care().group(Remind::Food)) == (std::vector<uint16_t>{hm(8, 30), hm(18, 30)}));
  CHECK_EQ(r.ui.menu.index, 1);
  CHECK_EQ(r.storage.careSaves, 5);  // each change, not the moves between times
  r.reboot();
  CHECK(r.care().group(Remind::Food).on);
  CHECK(list(r.care().group(Remind::Food)) == (std::vector<uint16_t>{hm(8, 30), hm(18, 30)}));
  CHECK(r.care().isChanged(Remind::Food));
}

TEST(switching_on_an_empty_group_gives_it_a_time_and_a_full_one_says_no) {
  Rig r;
  r.boot();
  r.pressBoot();
  r.tap(kTopRight);
  r.tap(kLowerHalf);
  r.tap(kRemove);
  r.tap(kRemove);
  CHECK_EQ(r.care().group(Remind::Food).count, 0);
  r.tap(kPlus);  // nothing to move
  CHECK_EQ(r.care().group(Remind::Food).count, 0);
  r.tap(kToggle);
  CHECK(list(r.care().group(Remind::Food)) == (std::vector<uint16_t>{hm(8)}));
  for (int i = 0; i < 11; i++) r.tap(kAdd);
  CHECK_EQ(r.care().group(Remind::Food).count, ReminderTimes::kMax);
  r.board.beeps.clear();
  r.tap(kAdd);
  CHECK_EQ(r.care().group(Remind::Food).count, ReminderTimes::kMax);
  CHECK(!r.board.beeps.empty() && r.board.beeps.back() == Beep::Error);
}

TEST(a_dog_edits_walks_and_food_and_a_cat_food_and_litter) {
  Rig dog;
  dog.boot();
  dog.pressBoot();
  dog.tap(kTopRight);
  CHECK(dog.ui.menu.page == MenuPage::Reminders);
  dog.tap(kUpperHalf);
  CHECK(dog.ui.menu.group == Remind::Walk);
  dog.tap(kToggle);  // walks off
  CHECK(!dog.care().group(Remind::Walk).on);
  CHECK(dog.care().isChanged(Remind::Walk));

  Rig cat(Pet::Cat);
  cat.boot();
  cat.pressBoot();
  cat.tap(kTopRight);
  cat.tap(kUpperHalf);
  CHECK(cat.ui.menu.group == Remind::Food);
  cat.tap(kBack);
  cat.tap(kLowerHalf);
  CHECK(cat.ui.menu.group == Remind::Litter);
  CHECK(list(cat.ui.menu.times) == (std::vector<uint16_t>{hm(20)}));
}

// Kept at the goal, a day stays kept when the goal is raised after (contract section 14).
TEST(a_goal_raised_after_it_was_met_doesnt_take_the_day_back) {
  Rig r(Pet::Cat);
  r.boot();
  r.steps.count = 10000;
  r.run(1100);
  CHECK(r.app->stepLog().today().met());
  CHECK(r.app->stepLog().today().full);
  r.pressBoot();
  r.tap(kCatGoal);  // DAILY GOAL
  r.tap(kGoalPlus);
  CHECK_EQ(r.app->stepLog().today().goal, 11000u);
  CHECK(!r.app->stepLog().today().met());
  CHECK(r.app->stepLog().today().kept());
  CHECK_EQ(r.app->stepLog().streak(r.app->stepLog().today().day), 1u);
}

TEST(a_cats_daily_goal_moves_by_a_thousand_from_five_to_thirty_thousand) {
  Rig r(Pet::Cat);
  r.boot();
  r.pressBoot();
  r.tap(kCatGoal);  // DAILY GOAL
  CHECK(r.mode() == Mode::Goal);
  CHECK_EQ(r.ui.menu.stepGoal, 10000u);
  r.tap(kMinus);  // beside the goal, above the keys: nothing
  r.tap(kPlus);
  CHECK_EQ(r.app->config().stepGoal, 10000u);
  CHECK(!r.care().isGoalChanged());
  r.tap(kGoalPlus);
  CHECK_EQ(r.app->config().stepGoal, 11000u);
  CHECK_EQ(r.storage.config.stepGoal, 11000u);
  CHECK(r.care().isGoalChanged());
  CHECK_EQ(r.ui.menu.stepGoal, 11000u);
  for (int i = 0; i < 25; i++) r.tap(kGoalPlus);
  CHECK_EQ(r.app->config().stepGoal, 30000u);
  for (int i = 0; i < 30; i++) r.tap(kGoalMinus);
  CHECK_EQ(r.app->config().stepGoal, 5000u);
  // A goal from the app off the thousands moves to the next one either way.
  r.storage.config.stepGoal = 12345;
  r.reboot();
  r.pressBoot();
  r.tap(kCatGoal);
  r.tap(kGoalMinus);
  CHECK_EQ(r.app->config().stepGoal, 12000u);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Menu);

  Rig dog;
  dog.boot();
  dog.pressBoot();
  dog.tap(kMidLeft);  // a dog's UNITS is here: no goal page
  CHECK(dog.mode() == Mode::Menu);
}

TEST(sound_off_mutes_every_beep_and_is_kept) {
  Rig r;
  r.boot();
  r.pressBoot();
  r.tap(kMidRight);  // SOUND
  CHECK(!r.app->config().sound);
  CHECK(r.board.muted);
  CHECK(!r.ui.menu.sound);
  CHECK(!r.storage.config.sound);
  r.reboot();
  CHECK(r.board.muted);
  r.pressBoot();
  r.board.beeps.clear();
  r.tap(kMidRight);  // on again, with a beep to say so
  CHECK(!r.board.muted);
  CHECK(!r.board.beeps.empty());
}

TEST(shaking_the_egg_fills_the_bowl_and_a_full_one_checks_food_off) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  CHECK_EQ(r.ui.last, std::string("care"));
  CHECK(!r.steps.running);  // a dog's accelerometer is off between walks
  r.tap(kFeedTile);
  CHECK(r.mode() == Mode::Feed);
  CHECK_EQ(r.ui.last, std::string("feed"));
  CHECK(r.steps.shaking);
  CHECK(r.steps.running);  // on for the shakes
  CHECK_EQ(r.ui.care.bowl, 0);
  CHECK(!r.ui.care.done);
  // Half full: nothing is checked off, however long it waits.
  r.steps.shakeCount = App::kFeedJolts / 2;
  r.run(App::kShakePollMs + 10);
  CHECK_EQ(r.ui.care.bowl, 50);
  r.run(App::kFeedMs * 2);
  CHECK(r.mode() == Mode::Feed);
  CHECK(!r.ui.care.done);
  CHECK_EQ(r.care().outboxSize(), 0u);
  // Full: food is checked off, the shakes stop and the dog's accelerometer goes off again.
  r.board.beeps.clear();
  r.steps.shakeCount = App::kFeedJolts + 3;
  r.run(App::kShakePollMs + 10);
  CHECK(r.ui.care.done);
  CHECK_EQ(r.ui.care.bowl, 100);
  CHECK(!r.steps.shaking);
  CHECK(!r.steps.running);
  CHECK(!r.board.beeps.empty() && r.board.beeps.back() == Beep::Pet);
  CHECK_EQ(r.care().outboxSize(), 1u);
  CHECK(r.care().outbox(0).kind == CareKind::Food);
  CHECK(r.t.epoch - r.care().lastCare(CareKind::Food) <= 1);  // just now
  CHECK(!r.storage.careBlob.empty());
  // The pet eats, then home.
  r.run(App::kFeedMs - 500);
  CHECK(r.mode() == Mode::Feed);
  r.run(1000);
  CHECK(r.mode() == Mode::Idle);
  // A tap ends the meal sooner.
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = App::kFeedJolts;
  r.run(App::kShakePollMs + 10);
  r.tap(kFeedTile);
  CHECK(r.mode() == Mode::Idle);
  CHECK_EQ(r.care().outboxSize(), 2u);
}

TEST(taps_on_a_filling_bowl_do_nothing_and_back_leaves_without_feeding) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = 5;
  r.run(App::kShakePollMs + 10);
  r.tap(kUpperHalf);
  r.tap(kLowerHalf);
  CHECK(r.mode() == Mode::Feed);
  CHECK_EQ(r.ui.care.bowl, 5 * 100 / App::kFeedJolts);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Care);
  CHECK(!r.steps.shaking);
  CHECK(!r.steps.running);
  CHECK_EQ(r.care().outboxSize(), 0u);
  // FEED again starts from an empty bowl.
  r.tap(kFeedTile);
  CHECK_EQ(r.ui.care.bowl, 0);
  CHECK_EQ(r.steps.shakeCount, 0u);
}

TEST(a_cats_count_for_the_day_goes_on_through_feed) {
  Rig r(Pet::Cat);
  r.boot();
  CHECK(r.steps.running && r.steps.allDay);
  r.tap(kCareKey);
  r.tap(kFeedTile);
  CHECK(r.steps.shaking);
  r.steps.shakeCount = App::kFeedJolts;
  r.run(App::kShakePollMs + 10);
  CHECK(r.ui.care.done);
  CHECK(!r.steps.shaking);
  CHECK(r.steps.running && r.steps.allDay);  // still counting
  CHECK_EQ(r.care().outboxSize(), 1u);
}

TEST(shaking_keeps_the_screen_lit_and_a_dark_screen_ends_feed) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  for (uint32_t n = 1; n <= 3; n++) {
    r.run(App::kScreenTimeoutMs * 2 / 3);
    r.steps.shakeCount = n;
  }
  r.run(App::kShakePollMs + 10);
  CHECK(r.app->screenOn());
  CHECK(r.mode() == Mode::Feed);
  r.run(App::kScreenTimeoutMs + 1000);  // put down
  CHECK(!r.app->screenOn());
  CHECK(r.mode() != Mode::Feed);
  CHECK(!r.steps.shaking);
  CHECK(!r.steps.running);
  CHECK_EQ(r.care().outboxSize(), 0u);
}

TEST(a_quiet_sync_as_feed_goes_dark_counts_a_cats_steps_not_shakes) {
  Rig r(Pet::Cat);
  r.boot();
  r.pressBoot();
  r.tap(kTopRight);   // REMINDERS
  r.tap(kUpperHalf);  // FOOD
  r.tap(kToggle);     // a change for the phone, which goes up once the screen is dark
  r.pressBoot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = 4;
  r.run(App::kShakePollMs + 10);
  CHECK(r.steps.shaking);
  // Put down half fed: the screen goes dark and the sync starts in the same pass. The steps count
  // through the sync's 20 s, not shakes.
  int posts = 0;
  bool shakingThen = true;
  r.net.onPost = [&] {
    posts++;
    shakingThen = r.steps.shaking;
  };
  r.run(App::kScreenTimeoutMs + 1000);
  CHECK_EQ(posts, 1);
  CHECK(!shakingThen);
  CHECK(r.steps.running && r.steps.allDay);
}

TEST(a_walk_started_from_feed_counts_its_steps) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = 4;
  r.run(App::kShakePollMs + 10);
  r.run(1200, true);
  r.run(100);
  CHECK(r.mode() == Mode::Walking);
  CHECK(r.steps.running);
  CHECK(!r.steps.shaking);
  r.run(1000);
  CHECK(r.steps.running);
  CHECK_EQ(r.care().outboxSize(), 0u);
}

TEST(clean_litter_is_checked_off_once_the_last_clump_is_scooped) {
  Rig r(Pet::Cat);
  r.boot();
  r.tap(kCareKey);
  r.tap(kLitterTile);
  CHECK(r.mode() == Mode::Litter);
  CHECK_EQ(r.ui.care.clumps, 0b111);
  r.tap(At{120, 150});  // the middle clump
  CHECK_EQ(r.ui.care.clumps, 0b101);
  r.tap(At{120, 150});  // gone already
  CHECK_EQ(r.ui.care.clumps, 0b101);
  r.tap(kBack);  // walked off mid-scoop: nothing checked off
  CHECK(r.mode() == Mode::Care);
  CHECK_EQ(r.care().outboxSize(), 0u);
  r.tap(kLitterTile);
  CHECK_EQ(r.ui.care.clumps, 0b111);
  r.tap(At{20, 150});
  r.tap(At{120, 150});
  r.tap(At{220, 150});
  CHECK(r.ui.care.done);
  CHECK_EQ(r.care().outboxSize(), 1u);
  CHECK(r.care().outbox(0).kind == CareKind::Litter);
  r.run(App::kLitterDoneMs);
  CHECK(r.mode() == Mode::Idle);
}

TEST(a_cats_first_feed_and_clean_of_the_day_each_add_a_block_and_a_repeat_says_already) {
  Rig r(Pet::Cat);
  r.t.epoch += 10 * 3600 - 200;  // 10 am where the egg is: no steps, four blocks
  r.net.ntpEpoch = r.storage.lastCheckIn = r.t.epoch;
  r.boot();
  const uint8_t before = r.ui.idle.moodBlocks;
  CHECK_EQ(before, 4);
  auto feed = [&] {
    r.tap(kCareKey);
    r.tap(kFeedTile);
    r.steps.shakeCount += App::kFeedJolts;
    r.run(App::kShakePollMs + 10);
    r.run(App::kFeedMs + 100);
    CHECK(r.mode() == Mode::Idle);
  };
  auto clean = [&] {
    r.tap(kCareKey);
    r.tap(kLitterTile);
    r.tap(At{20, 150});
    r.tap(At{120, 150});
    r.tap(At{220, 150});
    r.run(App::kLitterDoneMs);
    CHECK(r.mode() == Mode::Idle);
  };
  feed();
  CHECK_EQ(r.ui.gains.size(), 1u);
  CHECK(r.ui.gains.back().gainKind == CatCare::Feed);
  CHECK_EQ(r.ui.gains.back().gainHearts, 1);
  if (r.ui.idle.mood != Mood::Sleeping) {
    CHECK(r.ui.gains.back().gainBlink);
    CHECK_EQ(r.ui.idle.moodBlocks, before + 1);
  }
  r.run(kGainShowMs);
  clean();
  CHECK_EQ(r.ui.gains.size(), 2u);
  CHECK(r.ui.gains.back().gainKind == CatCare::Clean);
  CHECK_EQ(r.ui.gains.back().gainHearts, 1);
  if (r.ui.idle.mood != Mood::Sleeping) CHECK_EQ(r.ui.idle.moodBlocks, before + 2);
  r.run(kGainShowMs);
  feed();
  CHECK_EQ(r.ui.gains.size(), 3u);
  CHECK(r.ui.gains.back().gainKind == CatCare::Feed);
  CHECK_EQ(r.ui.gains.back().gainHearts, 0);
  CHECK(!r.ui.gains.back().gainBlink);
  r.run(kGainShowMs);
  clean();
  CHECK_EQ(r.ui.gains.size(), 4u);
  CHECK_EQ(r.ui.gains.back().gainHearts, 0);
  if (r.ui.idle.mood != Mood::Sleeping) CHECK_EQ(r.ui.idle.moodBlocks, before + 2);
  // FEED and CLEAN are kept with the check-offs, so they are still counted after a restart.
  r.reboot();
  if (r.ui.idle.mood != Mood::Sleeping) CHECK_EQ(r.ui.idle.moodBlocks, before + 2);
}

TEST(a_dogs_feed_goes_home_with_no_bar) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = App::kFeedJolts;
  r.run(App::kShakePollMs + 10);
  r.run(App::kFeedMs + 100);
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.gains.empty());
}

TEST(a_dogs_care_has_no_litter_and_its_games_start) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kLitterTile);  // FETCH on a dog's
  CHECK(r.ui.keys.back() == Key::Fetch);
  CHECK(r.mode() == Mode::Game);
  CHECK(r.app->game().view().kind == GameKind::Fetch);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Care);
  r.tap(kFetchTile);  // PLAY
  CHECK(r.ui.keys.back() == Key::Play);
  CHECK(r.mode() == Mode::Game);
  CHECK(r.app->game().view().kind == GameKind::Play);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Care);
  r.tap(kPlayTile);  // nothing there
  CHECK(r.mode() == Mode::Care);
  r.tap(kBack);
  r.pressBoot();
  r.tap(kLowLeft);  // TREASURES
  CHECK(r.ui.keys.back() == Key::Treasures);
  CHECK(r.mode() == Mode::Treasures);
  r.tap(kBack);
  CHECK(r.mode() == Mode::Menu);
  r.tap(kLowRight);  // UPDATE (test_update.cpp)
  CHECK(r.mode() == Mode::Update);
}

TEST(a_check_off_goes_up_quietly_once_the_screen_is_dark) {
  Rig r;
  r.boot();
  r.tap(kCareKey);
  r.tap(kFeedTile);
  r.steps.shakeCount = App::kFeedJolts;
  r.run(App::kShakePollMs + App::kFeedMs);
  CHECK(r.net.bodies.empty());  // not while anyone is looking
  r.net.replies.push_back({200, R"({"accepted":[],"config":{},"rejected_care":[]})", 300});
  r.run(App::kScreenTimeoutMs + 1000);
  CHECK_EQ(r.net.bodies.size(), 1u);
  JsonDocument d = r.sent(0);
  CHECK_EQ(d["care"].size(), 1u);
  CHECK(d["on_screen"].isNull());
  CHECK_EQ(r.care().outboxSize(), 0u);
  CHECK(!r.app->screenOn());
  // Nothing left: no more quiet syncs.
  r.run(30000);
  CHECK_EQ(r.net.bodies.size(), 1u);
}

TEST(a_failed_quiet_sync_of_care_waits_before_it_tries_again) {
  Rig r(Pet::Cat);  // a cat stays on to try again
  r.net.wifiUp = false;
  r.boot();
  r.pressBoot();
  r.tap(kTopRight);
  r.tap(kUpperHalf);
  r.tap(kToggle);  // food on
  r.run(App::kScreenTimeoutMs + 1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.care().isChanged(Remind::Food));
  r.net.wifiUp = true;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"food_reminders":true,"food_times":["08:00","18:00"]}})", 300});
  for (int i = 0; i < 10; i++) r.run(60000);
  CHECK_EQ(r.net.connects, 1);
  for (int i = 0; i < 6; i++) r.run(60000);
  CHECK_EQ(r.net.connects, 2);
  CHECK(!r.care().isChanged(Remind::Food));
  JsonDocument d = r.sent(0);
  CHECK_EQ(d["settings"]["food"]["on"].as<bool>(), true);
}
