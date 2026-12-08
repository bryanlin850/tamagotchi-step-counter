// The games and finds through the whole App on fake hardware (app_games.cpp): FETCH and PLAY from
// CARE, a dog's find after a walk and its upload, a cat's at the shares of its goal, and TREASURES.
#include <ArduinoJson.h>

#include <algorithm>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr int kBarRow = 250;  // the touch bar's middle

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

  explicit Rig(bool cat = false) {
    net.ntpAfterMs = -1;  // the clock is right; a sync leaves it alone
    storage.pair();
    if (cat) {
      storage.makeCat();
      storage.lastCheckIn = t.epoch;  // checked in just now: no quiet sync to get in the way
    } else {
      storage.makeDog();
    }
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
  void idle(uint32_t ms) {  // a second a loop, nothing pressed
    for (uint32_t i = 0; i < ms; i += 1000) {
      t.advance(1000);
      app.update(t.ms, Inputs{false, false});
    }
  }
  void tap(int x, int y) {
    run(80, false, false, Touch{true, static_cast<int16_t>(x), static_cast<int16_t>(y)});
    run(100);
  }
  // A finger from (x0, y0) to (x1, y1) over `ms`, then lifted.
  void swipe(int x0, int y0, int x1, int y1, uint32_t ms) {
    for (uint32_t i = 0; i <= ms; i += 10) {
      int x = x0 + (x1 - x0) * static_cast<int>(i) / static_cast<int>(ms);
      int y = y0 + (y1 - y0) * static_cast<int>(i) / static_cast<int>(ms);
      run(10, false, false, Touch{true, static_cast<int16_t>(x), static_cast<int16_t>(y)});
    }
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
  // The tile for `key` on MENU's or CARE's grid.
  void tapTile(Key key) {
    Bar bar = app.mode() == Mode::Menu ? (app.config().pet == Pet::Cat ? Bar::MenuCat : Bar::MenuDog)
                                       : (app.config().pet == Pet::Cat ? Bar::CareCat : Bar::CareDog);
    int rows = tileRows(bar);
    for (int i = 0; i < 2 * rows; i++) {
      if (tileAt(bar, i) != key) continue;
      tap(i % 2 * kScreenW / 2 + kScreenW / 4, (i / 2) * kBarTop / rows + kBarTop / rows / 2);
      return;
    }
    CHECK(false);  // no such tile
  }
  void openCare() {
    tap(kScreenW / 2, kBarRow);
    CHECK(app.mode() == Mode::Care);
  }
  // A place on a cat's toy picker: 0 his own, then the gold toys, then the treasures.
  void pickToy(int place) {
    tap(kPickerLeft + place % kPickerCols * kPickerPitchX + kPickerCell / 2,
        kPickerTop + place / kPickerCols * kPickerRowPitch + kPickerCell / 2);
  }
  // FETCH or PLAY from CARE; a cat's with the toy in `toy` on his picker (his own, by default).
  void startGame(Key which, int toy = 0) {
    openCare();
    tapTile(which);
    if (app.config().pet == Pet::Cat) {
      CHECK(app.mode() == Mode::Picker);
      pickToy(toy);
    }
    CHECK(app.mode() == Mode::Game);
  }
  // PLAY's toy held on the grass until he has caught it `times` more times.
  void catches(uint32_t times) {
    const uint32_t want = app.game().view().count + times;
    while (app.game().view().count < want) {
      const uint32_t was = app.game().view().count;
      for (int i = 0; i < 40; i++) run(10, false, false, Touch{true, static_cast<int16_t>(160), static_cast<int16_t>(150 + i)});
      for (int i = 0; i < 1500 && app.game().view().count == was; i++)
        run(10, false, false, Touch{true, static_cast<int16_t>(100 + (i / 20) % 2 * 120), 200});
      CHECK_EQ(app.game().view().count, was + 1);
      if (app.game().view().count == was) return;
      run(2000);  // he lets go of it
    }
  }
  // FETCH's ball thrown and brought back `times` more times.
  void fetches(uint32_t times) {
    for (uint32_t k = 0; k < times; k++) {
      const uint32_t want = app.game().view().count + 1;
      swipe(120, 250, 150, 150, 90);
      for (int i = 0; i < 1000 && app.game().view().count < want; i++) run(10);
      CHECK_EQ(app.game().view().count, want);
      run(2000);  // the ball back at his feet, to throw again
    }
  }
  void walk(uint32_t minutes) {
    pressBoot(1200);
    for (uint32_t m = 0; m < minutes; m++) {
      run(60000);
      steps.count += 100;
    }
    pressBoot(1200);
  }
  int beeps(Beep b) const { return static_cast<int>(std::count(board.beeps.begin(), board.beeps.end(), b)); }
  size_t findsIn(size_t body) const {
    JsonDocument d;
    deserializeJson(d, net.bodies.at(body));
    return d["finds"].size();
  }
};

}  // namespace

// ---------------------------------------------------------------- games

TEST(fetch_from_care_throws_brings_back_and_goes_back_to_care) {
  Rig r;
  r.boot();
  r.startGame(Key::Fetch);
  CHECK(r.app.game().view().kind == GameKind::Fetch);
  CHECK_EQ(r.ui.last, std::string("game"));
  CHECK_EQ(r.beeps(Beep::Throw), 0);  // the tap on FETCH threw nothing
  r.swipe(120, 250, 150, 150, 90);
  CHECK_EQ(r.beeps(Beep::Throw), 1);
  for (int i = 0; i < 1000 && r.app.game().view().count == 0; i++) r.run(10);
  CHECK_EQ(r.app.game().view().count, 1u);
  CHECK_EQ(r.beeps(Beep::Fetched), 1);
  CHECK_EQ(r.ui.game.count, 1u);  // the screen has it
  CHECK(r.app.screenOn());
  r.tap(30, 258);  // BACK, in the corner
  CHECK(r.app.mode() == Mode::Care);
}

TEST(a_swipe_that_starts_on_back_leaves_the_game) {
  Rig r;
  r.boot();
  r.startGame(Key::Fetch);
  r.swipe(30, 258, 150, 150, 90);
  CHECK(r.app.mode() == Mode::Care);
  CHECK_EQ(r.beeps(Beep::Throw), 0);
}

TEST(boot_and_pwr_presses_leave_a_game_and_a_hold_starts_a_walk) {
  Rig r;
  r.boot();
  r.startGame(Key::Play);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Care);
  r.tapTile(Key::Play);
  CHECK(r.app.mode() == Mode::Game);
  r.pressBoot(1200);
  CHECK(r.app.mode() == Mode::Walking);
}

TEST(a_game_left_alone_goes_dark_and_home) {
  Rig r;
  r.boot();
  r.startGame(Key::Fetch);
  r.run(App::kScreenTimeoutMs - 1000);
  CHECK(r.app.mode() == Mode::Game);
  CHECK(r.app.screenOn());
  r.run(2000);
  CHECK(!r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
}

// Near empty, play pulls the battery 90 mV down and it comes back as play stops: that recovery is
// no charger (Bryan's egg said it was charging, unplugged, 2026-11-26). A plug-in still counts.
TEST(the_battery_coming_back_after_play_is_not_a_charger) {
  Rig r;
  r.board.mv = 3700;
  r.boot();
  r.run(10000);  // readings at rest, the screen still lit
  r.startGame(Key::Play);
  r.board.mv = 3610;  // the screen at full tilt and a chirp at every catch
  for (int i = 0; i < 12; i++) r.run(10000, false, false, Touch{true, static_cast<int16_t>(80 + 5 * i), 120});
  r.pressBoot();  // home
  CHECK(r.app.mode() != Mode::Game);
  r.board.mv = 3700;  // rested
  r.idle(3 * 60000);
  CHECK(!r.app.charging());
  r.board.mv = 3700 + ChargeWatch::kJumpMv + 10;  // now plugged in
  r.idle(20000);
  CHECK(r.app.charging());
}

// A plug-in in the middle of a long game still shows: the readings at rest from before it are long
// gone from the 2-minute window, and the last of them stands in.
TEST(plugging_in_during_a_long_game_shows) {
  Rig r;
  r.board.mv = 3700;
  r.boot();
  r.run(10000);
  r.startGame(Key::Play);
  r.board.mv = 3620;
  for (int i = 0; i < 18; i++) r.run(10000, false, false, Touch{true, static_cast<int16_t>(80 + 5 * i), 120});
  CHECK(!r.app.charging());
  r.board.mv = 3700 + ChargeWatch::kJumpMv + 10;  // plugged in, still playing
  r.run(10000, false, false, Touch{true, 120, 120});
  CHECK(r.app.mode() == Mode::Game);
  CHECK(r.app.charging());
}

TEST(playing_keeps_the_screen_lit) {
  Rig r;
  r.boot();
  r.startGame(Key::Play);
  for (int i = 0; i < 4; i++) r.run(10000, false, false, Touch{true, static_cast<int16_t>(80 + 20 * i), 120});
  CHECK(r.app.screenOn());
  CHECK(r.app.mode() == Mode::Game);
}

TEST(play_the_dog_catches_the_squeaky_toy_held_on_the_grass) {
  Rig r;
  r.boot();
  r.startGame(Key::Play);
  r.run(300);  // the tap on PLAY lifts
  // Down to the grass ahead of her, and held still there.
  for (int i = 0; i < 40; i++) r.run(10, false, false, Touch{true, static_cast<int16_t>(160), static_cast<int16_t>(150 + i)});
  for (int i = 0; i < 400 && r.app.game().view().count == 0; i++) r.run(10, false, false, Touch{true, 160, 200});
  CHECK_EQ(r.app.game().view().count, 1u);
  CHECK_EQ(r.beeps(Beep::Squeak), 1);
}

TEST(play_the_cat_trills_at_a_catch) {
  Rig r(true);
  r.boot();
  r.startGame(Key::Play);
  r.run(300);
  for (int i = 0; i < 40; i++) r.run(10, false, false, Touch{true, static_cast<int16_t>(160), static_cast<int16_t>(150 + i)});
  for (int i = 0; i < 400 && r.app.game().view().count == 0; i++) r.run(10, false, false, Touch{true, 160, 200});
  CHECK_EQ(r.app.game().view().count, 1u);
  CHECK_EQ(r.beeps(Beep::Fetched), 1);
  CHECK_EQ(r.beeps(Beep::Squeak), 0);
}

// ---------------------------------------------------------------- a dog's find

TEST(a_dogs_game_goes_back_to_care_with_no_bar) {
  Rig r;
  r.boot();
  r.startGame(Key::Play);
  r.run(300);
  for (int i = 0; i < 40; i++) r.run(10, false, false, Touch{true, static_cast<int16_t>(160), static_cast<int16_t>(150 + i)});
  for (int i = 0; i < 400 && r.app.game().view().count == 0; i++) r.run(10, false, false, Touch{true, 160, 200});
  CHECK_EQ(r.app.game().view().count, 1u);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Care);
  CHECK(r.ui.gains.empty());
}

TEST(a_kept_walk_finds_something_shown_after_the_summary_then_its_sync_sends_it) {
  Rig r;
  r.boot();
  r.walk(5);
  CHECK(r.app.mode() == Mode::Summary);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);  // in flash before any Wi-Fi
  FindLog fromFlash;
  CHECK(r.storage.loadFinds(fromFlash));
  CHECK_EQ(fromFlash.pendingCount(), 1u);
  const Find f = r.app.finds().pending(0);
  CHECK(f.pet == Pet::Dog);
  CHECK(f.walkStart == r.app.queue()[0].startEpoch);

  r.run(App::kSummaryMs + 100);
  CHECK(r.app.mode() == Mode::Find);
  CHECK_EQ(r.ui.last, std::string("find"));
  CHECK_EQ(r.ui.find.item, f.item);
  CHECK(r.ui.find.isNew);
  CHECK_EQ(r.ui.find.count, 1u);
  CHECK_EQ(r.ui.find.kinds, 1);
  CHECK_EQ(r.ui.find.goalPct, 0);
  CHECK_EQ(r.net.connects, 0);  // the sync waits for it
  r.run(kFindHeldFromMs + 50);
  CHECK_EQ(r.beeps(Beep::Found), 1);

  r.tap(120, 100);  // the card at once
  CHECK(r.app.mode() == Mode::Find);
  CHECK(r.ui.find.cardNow);
  r.tap(120, 100);  // kept: on to the walk's sync
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.findsIn(0), 1u);
  char walkId[kWalkIdMax];
  formatWalkId("dogtama-7f3a", f.walkStart, walkId);
  std::string want = std::string("\"item\":\"") + itemAt(Pet::Dog, f.item).id + "\"";
  CHECK(r.net.bodies[0].find(want) != std::string::npos);
  CHECK(r.net.bodies[0].find(std::string("\"walk_id\":\"") + walkId + "\"") != std::string::npos);
  CHECK_EQ(r.app.finds().pendingCount(), 0u);  // the 200 took it
  CHECK(r.storage.loadFinds(fromFlash));
  CHECK_EQ(fromFlash.pendingCount(), 0u);
  CHECK_EQ(fromFlash.count(Pet::Dog, f.item), 1u);  // still hers in TREASURES
}

TEST(a_walks_find_left_alone_goes_on_to_the_sync) {
  Rig r;
  r.boot();
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  CHECK(r.app.mode() == Mode::Find);
  r.run(kFindCardMs + App::kFindCardWaitMs - 500);
  CHECK(r.app.mode() == Mode::Find);
  CHECK(r.app.screenOn());
  r.run(1000);
  CHECK_EQ(r.net.connects, 1);
  CHECK(r.app.mode() == Mode::Idle);
}

TEST(a_walk_too_short_to_keep_finds_nothing) {
  Rig r;
  r.boot();
  r.pressBoot(1200);
  r.run(10000);
  r.pressBoot(1200);
  CHECK(!r.ui.summary.saved);
  r.run(App::kSummaryMs + 100);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.app.finds().kinds(Pet::Dog), 0);
}

TEST(finds_wait_for_a_sync_that_works) {
  Rig r;
  r.boot();
  r.net.wifiUp = false;
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK(r.app.lastSync().outcome == SyncOutcome::NoWifi);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  r.net.wifiUp = true;
  r.net.replies.push_back({500, "{}", 100});
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK(r.app.lastSync().outcome == SyncOutcome::ServerError);
  CHECK_EQ(r.findsIn(0), 2u);
  CHECK_EQ(r.app.finds().pendingCount(), 2u);
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK_EQ(r.findsIn(r.net.bodies.size() - 1), 3u);
  CHECK_EQ(r.app.finds().pendingCount(), 0u);
}

TEST(a_walk_on_an_unset_clock_finds_something_that_never_goes_up) {
  Rig r;
  r.clock.isValid = false;
  r.boot();
  r.walk(5);
  CHECK_EQ(r.app.finds().kinds(Pet::Dog), 1);
  CHECK_EQ(r.app.finds().pendingCount(), 0u);
}

TEST(finds_survive_a_restart) {
  Rig r;
  r.boot();
  r.walk(5);
  App again{AppDeps{r.clock, r.steps, r.storage, r.net, r.radio, r.board, r.ui}, Identity{"dogtama-7f3a", "0.1.0"}};
  again.begin(r.t.ms, true);
  CHECK_EQ(again.finds().kinds(Pet::Dog), 1);
  CHECK_EQ(again.finds().pendingCount(), 1u);
}

// ---------------------------------------------------------------- a cat's finds

TEST(a_cat_finds_something_at_each_quarter_of_the_goal_once_a_day) {
  Rig r(true);
  r.boot();
  r.steps.count = 2400;  // the goal is 10,000
  r.idle(2000);
  CHECK_EQ(r.app.finds().kinds(Pet::Cat), 0);
  r.steps.count = 2600;
  r.idle(2000);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  CHECK_EQ(r.app.finds().pending(0).goalPct, 25);
  CHECK(r.app.finds().pending(0).pet == Pet::Cat);
  r.steps.count = 5100;
  r.idle(2000);
  r.steps.count = 5900;
  r.idle(2000);
  CHECK_EQ(r.app.finds().pendingCount(), 2u);
  CHECK_EQ(r.app.finds().pending(1).goalPct, 50);
  r.steps.count = 10200;  // 75 and 100 at once
  const int saves = r.storage.findsSaves;
  r.idle(2000);
  CHECK_EQ(r.app.finds().pendingCount(), 4u);
  CHECK_EQ(r.app.finds().pending(2).goalPct, 75);
  CHECK_EQ(r.app.finds().pending(3).goalPct, 100);
  // A second apart, so the backend keeps both even when they are the same item.
  CHECK_EQ(r.app.finds().pending(3).atUtc, r.app.finds().pending(2).atUtc + 1);
  // Saved once, the two finds with their shares: a restart can't lose one and keep its share.
  CHECK_EQ(r.storage.findsSaves, saves + 1);
  FindLog fromFlash;
  CHECK(fromFlash.deserialize(r.storage.findsBlob.data(), r.storage.findsBlob.size()));
  CHECK_EQ(fromFlash.pendingCount(), 4u);
  CHECK_EQ(fromFlash.sharesFound(r.app.stepLog().today().day), 0x0F);
  r.steps.count = 30000;
  r.idle(2000);
  CHECK_EQ(r.app.finds().pendingCount(), 4u);  // nothing past 100 %
}

TEST(a_cats_finds_show_when_the_screen_next_lights_after_fed) {
  Rig r(true);
  r.boot();
  r.run(App::kScreenTimeoutMs + 100);
  CHECK(!r.app.screenOn());
  r.steps.count = 10000;  // the whole goal in his pocket: FED! and four finds
  r.idle(2000);
  r.pressBoot();  // lights the screen
  CHECK(r.ui.idle.fed);
  CHECK(r.app.mode() == Mode::Idle);
  r.run(kFedShowMs + 100);
  CHECK(r.app.mode() == Mode::Find);
  CHECK_EQ(r.ui.find.goalPct, 25);
  CHECK_EQ(r.ui.find.more, 3);
  CHECK(r.ui.find.pet == Pet::Cat);
  r.tap(120, 100);  // the card
  r.tap(120, 100);  // the next, straight to its card
  CHECK(r.app.mode() == Mode::Find);
  CHECK_EQ(r.ui.find.goalPct, 50);
  CHECK(r.ui.find.cardNow);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK_EQ(r.ui.find.goalPct, 100);
  CHECK_EQ(r.ui.find.more, 0);
  r.tap(120, 100);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.last, std::string("idle"));
}

TEST(a_find_while_the_screen_is_lit_waits_for_the_next_time) {
  Rig r(true);
  r.boot();
  r.steps.count = 3000;
  r.idle(2000);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  r.run(5000);
  CHECK(r.app.mode() == Mode::Idle);  // not over what he is doing
  r.run(App::kScreenTimeoutMs);
  CHECK(!r.app.screenOn());
  r.pressBoot();
  r.run(100);
  CHECK(r.app.mode() == Mode::Find);
}

TEST(finds_stay_on_the_egg_when_an_older_backend_ignores_them) {
  Rig r;
  r.boot();
  // A backend from before section 9: a 200 without "rejected_finds".
  r.net.replies.push_back({200, R"({"accepted":[],"rejected":[],"config":{"stride_m":0.7,"tz":"America/Los_Angeles"}})", 100});
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK_EQ(r.findsIn(0), 1u);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);  // still waiting
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK_EQ(r.findsIn(r.net.bodies.size() - 1), 2u);  // sent again with the next
  CHECK_EQ(r.app.finds().pendingCount(), 0u);
}

// A find a newer build saved (before a rollback to this one) stays on the egg for that build: a sync
// sends and takes only the ones this build can name.
TEST(a_sync_leaves_a_newer_builds_finds_on_the_egg) {
  Rig r;
  FindLog newer;
  Find old;
  old.pet = Pet::Dog;
  old.item = 0;
  old.atUtc = r.t.epoch - 3600;
  old.walkStart = r.t.epoch - 5400;
  newer.add(old, true);
  r.storage.findsBlob.resize(FindLog::kMaxBlobBytes);
  r.storage.findsBlob.resize(newer.serialize(r.storage.findsBlob.data(), r.storage.findsBlob.size()));
  r.storage.findsBlob[4 + 2 * kMaxItems * 2 + 2 + 4 + 1 + 4 + 1 + 8] = 20;  // an item past this build's
  r.boot();
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK_EQ(r.findsIn(0), 1u);  // the walk's
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  CHECK_EQ(r.app.finds().pending(0).item, 20);
  FindLog fromFlash;
  CHECK(r.storage.loadFinds(fromFlash));
  CHECK_EQ(fromFlash.pendingCount(), 1u);
}

// An egg that is the other pet now (paired again in the app) keeps the old pet's finds: the
// backend refuses them, so they wait for the egg to be that pet again.
TEST(the_old_pets_finds_stay_on_the_egg_when_it_becomes_the_other_pet) {
  Rig r;
  r.boot();
  // The walk's sync: a backend from before section 9, so the find waits.
  r.net.replies.push_back({200, R"({"accepted":[],"rejected":[],"config":{"stride_m":0.7,"tz":"America/Los_Angeles"}})", 100});
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  const std::string item = itemAt(Pet::Dog, r.app.finds().pending(0).item).id;
  // The next sync's answer: a cat now, and the dog's find refused.
  r.net.replies.push_back({200, std::string(R"({"accepted":[],"rejected":[],"rejected_finds":[{"item":")") + item +
                                    R"(","at":"x","reason":"a cat's find has goal_pct and no walk_id"}],"config":{"pet":"cat","name":null}})",
                           100});
  r.pressPwr(1200);
  r.run(50);
  CHECK(r.app.config().pet == Pet::Cat);
  CHECK_EQ(r.findsIn(r.net.bodies.size() - 1), 1u);  // sent as the dog it was
  CHECK_EQ(r.app.finds().pendingCount(), 1u);        // kept
  // As the cat, the dog's find doesn't go up.
  const size_t before = r.net.bodies.size();
  r.pressPwr(1200);
  r.run(50);
  CHECK(r.net.bodies.size() > before);
  CHECK_EQ(r.findsIn(before), 0u);
  CHECK_EQ(r.app.finds().pendingCount(), 1u);
  CHECK(r.app.finds().pending(0).pet == Pet::Dog);
}

TEST(a_cats_finds_go_up_with_goal_pct) {
  Rig r(true);
  r.boot();
  r.steps.count = 10000;
  r.idle(2000);
  r.run(App::kScreenTimeoutMs + 100);
  r.idle(2000);  // the goal's sync, with the screen dark
  CHECK_EQ(r.net.connects, 1);
  CHECK_EQ(r.findsIn(0), 4u);
  JsonDocument d;
  deserializeJson(d, r.net.bodies[0]);
  CHECK_EQ(d["finds"][0]["goal_pct"].as<int>(), 25);
  CHECK_EQ(d["finds"][3]["goal_pct"].as<int>(), 100);
  CHECK(d["finds"][0]["walk_id"].isNull());
  CHECK_EQ(r.app.finds().pendingCount(), 0u);
}

// ---------------------------------------------------------------- TREASURES

TEST(treasures_from_menu_shows_the_pets_finds_and_names_the_one_tapped) {
  Rig r;
  r.boot();
  r.walk(5);
  r.run(App::kSummaryMs + 100);
  r.tap(120, 100);
  r.tap(120, 100);  // the walk's find kept, and synced
  const int item = r.app.finds().last(Pet::Dog);
  r.pressBoot();  // MENU
  CHECK(r.app.mode() == Mode::Menu);
  r.tapTile(Key::Treasures);
  CHECK(r.app.mode() == Mode::Treasures);
  CHECK_EQ(r.ui.last, std::string("treasures"));
  CHECK_EQ(r.ui.treasures.counts[item], 1u);
  CHECK_EQ(r.ui.treasures.selected, -1);
  int order[kMaxItems];
  const int items = treasureOrder(Pet::Dog, order);
  CHECK_EQ(treasurePages(items), 2);  // ten a page, a count under each
  const int at = static_cast<int>(std::find(order, order + items, item) - order);
  if (at >= kTreasuresPerPage) {
    r.tap(230, 30);  // the next page's arrow, by the title
    CHECK_EQ(r.ui.treasures.page, 1);
  }
  const int pitch = kTreasureCell + kTreasureGap, place = at % kTreasuresPerPage;
  r.tap(kTreasureLeft + place % kTreasureCols * pitch + 10, kTreasureTop + place / kTreasureCols * kTreasureRowPitch + 10);
  CHECK_EQ(r.ui.treasures.selected, item);
  // The arrows go round.
  r.tap(10, 30);
  r.tap(10, 30);
  CHECK(r.app.mode() == Mode::Treasures);
  CHECK_EQ(r.ui.treasures.page, at >= kTreasuresPerPage ? 1 : 0);
  CHECK_EQ(r.ui.treasures.selected, item);
  r.tap(20, kBarRow);  // BACK
  CHECK(r.app.mode() == Mode::Menu);
}

// ---------------------------------------------------------------- toys

namespace {

// The pet has found these, before the egg starts.
void found(Rig& r, Pet pet, std::initializer_list<int> items) {
  FindLog log;
  for (int item : items) {
    Find f;
    f.pet = pet;
    f.item = static_cast<uint8_t>(item);
    log.add(f, false);
  }
  r.storage.saveFinds(log);
}

// A place on a TOYS page (or TREASURES).
void tapPlace(Rig& r, int place) {
  const int pitch = kTreasureCell + kTreasureGap;
  r.tap(kTreasureLeft + place % kTreasureCols * pitch + 10, kTreasureTop + place / kTreasureCols * kTreasureRowPitch + 10);
}

// The item's place on its game's TOYS page: after the game's own toy, in TREASURES order.
int placeOf(Pet pet, int item) {
  int toys[kMaxItems];
  int n = toysFor(pet, itemAt(pet, item).use, toys);
  for (int i = 0; i < n; i++)
    if (toys[i] == item) return i + 1;
  return -1;
}

constexpr int kToysX = 210, kToysY = 258;  // TOYS, in the corner opposite BACK

}  // namespace

TEST(no_toys_button_until_one_of_the_games_toys_is_found) {
  Rig r;
  found(r, Pet::Dog, {7});  // the squeaky duck: a play toy
  r.boot();
  r.startGame(Key::Fetch);
  CHECK(!r.ui.game.toys);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), kNoToy);  // the ball
  r.tap(kToysX, kToysY);  // only the field there
  CHECK(r.app.mode() == Mode::Game);
  r.tap(30, 258);
  r.tapTile(Key::Play);
  CHECK(r.ui.game.toys);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), kNoToy);  // the squeaky bone, until one is picked
}

TEST(a_found_toy_picked_on_the_toys_page_is_played_with_and_kept) {
  const int pinecone = itemIndex(Pet::Dog, "pinecone"), sneaker = itemIndex(Pet::Dog, "sneaker");
  CHECK(itemAt(Pet::Dog, pinecone).use == Use::Fetch);
  Rig r;
  found(r, Pet::Dog, {pinecone});
  r.boot();
  r.startGame(Key::Fetch);
  CHECK(r.ui.game.toys);
  r.tap(kToysX, kToysY);
  CHECK(r.app.mode() == Mode::Toys);
  CHECK_EQ(r.ui.last, std::string("toys"));
  CHECK(r.ui.toys.kind == GameKind::Fetch);
  CHECK_EQ(r.ui.toys.inUse, kNoToy);
  CHECK_EQ(r.ui.toys.counts[pinecone], 1u);
  tapPlace(r, placeOf(Pet::Dog, sneaker));  // not found yet: named, not picked
  CHECK(r.app.mode() == Mode::Toys);
  CHECK_EQ(r.ui.toys.locked, sneaker);
  tapPlace(r, placeOf(Pet::Dog, pinecone));
  CHECK(r.app.mode() == Mode::Game);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), pinecone);
  CHECK_EQ(r.beeps(Beep::Throw), 0);  // the tap that picked it threw nothing
  r.swipe(120, 250, 150, 150, 90);  // and it throws
  CHECK_EQ(r.beeps(Beep::Throw), 1);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), pinecone);

  // Kept through a restart, for fetch only.
  r.app.begin(r.t.ms, true);
  r.run(500);
  r.startGame(Key::Fetch);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), pinecone);
  r.tap(30, 258);
  r.tapTile(Key::Play);
  CHECK(!r.ui.game.toys);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), kNoToy);

  // The game's own, in the first place, puts the ball back.
  r.tap(30, 258);
  r.tapTile(Key::Fetch);
  r.tap(kToysX, kToysY);
  CHECK_EQ(r.ui.toys.inUse, pinecone);
  tapPlace(r, 0);
  CHECK(r.app.mode() == Mode::Game);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), kNoToy);
}

// ---------------------------------------------------------------- a cat's toys (toys.h)

namespace {

// The cat at 10 am where the egg is: no steps, four blocks on his bar.
void tenAm(Rig& r) {
  r.t.epoch += 10 * 3600 - 200;
  r.storage.lastCheckIn = r.t.epoch;
}

// What the picker has in place `i`: his own (-1), or an item, gold or not.
bool pickerHas(const Rig& r, int i, int item, bool gold) {
  return i < r.ui.toys.toyCount && r.ui.toys.toys[i].item == item && (item < 0 || r.ui.toys.toys[i].gold == gold);
}

}  // namespace

TEST(a_cats_game_starts_with_his_toy_picker) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball"), butterfly = itemIndex(Pet::Cat, "butterfly");
  const int goldenFish = itemIndex(Pet::Cat, "golden_fish"), fish = itemIndex(Pet::Cat, "fish");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn, butterfly, goldenFish});
  r.boot();
  r.openCare();
  r.tapTile(Key::Play);
  CHECK(r.app.mode() == Mode::Picker);
  CHECK_EQ(r.ui.last, std::string("toys"));
  CHECK(r.ui.toys.picker);
  CHECK(r.ui.toys.kind == GameKind::Play);
  // His own, the gold fish (the golden fish he found), then the treasures he has.
  CHECK_EQ(r.ui.toys.toyCount, 4);
  CHECK(pickerHas(r, 0, kNoToy, false));
  CHECK(pickerHas(r, 1, fish, true));
  CHECK(pickerHas(r, 2, yarn, false));
  CHECK(pickerHas(r, 3, butterfly, false));
  CHECK_EQ(r.ui.toys.left[0], kNoCount);
  CHECK_EQ(r.ui.toys.left[1], 1);
  CHECK_EQ(r.ui.toys.left[2], 2);
  CHECK_EQ(r.ui.toys.worth[0], 0);
  CHECK_EQ(r.ui.toys.worth[1], 3);
  CHECK_EQ(r.ui.toys.worth[2], 1);
  CHECK(!r.ui.toys.gameDone);
  r.tap(20, kBarRow);  // BACK
  CHECK(r.app.mode() == Mode::Care);
  r.tapTile(Key::Play);
  r.pressBoot();  // BOOT too
  CHECK(r.app.mode() == Mode::Care);
  // FETCH's has none of these: his ball alone.
  r.tapTile(Key::Fetch);
  CHECK(r.app.mode() == Mode::Picker);
  CHECK(r.ui.toys.kind == GameKind::Fetch);
  CHECK_EQ(r.ui.toys.toyCount, 1);
  r.pickToy(0);
  CHECK(r.app.mode() == Mode::Game);
  CHECK(r.ui.game.goal);
  CHECK(!r.ui.game.toys);  // no TOYS key in his games
  CHECK_EQ(r.beeps(Beep::Throw), 0);  // the tap that picked it threw nothing
}

TEST(a_treasure_counts_after_three_catches_and_gives_the_days_first_heart) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn});
  r.boot();
  CHECK_EQ(r.ui.idle.moodBlocks, 4);
  // Two catches and out: nothing used, nothing given, back to CARE.
  r.startGame(Key::Play, 1);
  CHECK_EQ(static_cast<int>(r.ui.game.toy), yarn);
  r.catches(2);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Care);
  CHECK(r.ui.gains.empty());
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 2);
  r.pressBoot();
  // Three: one used up, +1, shown at home.
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.catches(1);  // and it keeps counting
  CHECK_EQ(r.app.game().view().count, 4u);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.gains.size(), 1u);
  const IdleView& g = r.ui.gains.back();
  CHECK(g.gainKind == CatCare::Play);
  CHECK_EQ(g.gainHearts, 1);
  CHECK_EQ(g.gainBlink, 1);
  CHECK_EQ(static_cast<int>(g.gainToy.item), yarn);
  CHECK_EQ(g.gainLeft, 1);
  CHECK_EQ(g.moodBlocks, 5);
  CHECK(g.mood == Mood::Restless);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 1);
  ToyBox fromFlash;
  CHECK(r.storage.loadToys(fromFlash));
  CHECK_EQ(fromFlash.left(r.app.finds(), yarn), 1);
  r.run(kGainShowMs);
  // The second of the day gives +0 and is kept.
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.ui.gains.size(), 2u);
  CHECK_EQ(r.ui.gains.back().gainHearts, 0);
  CHECK_EQ(r.ui.gains.back().gainBlink, 0);
  CHECK_EQ(r.ui.gains.back().gainLeft, 1);
  CHECK_EQ(r.ui.idle.moodBlocks, 5);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 1);
}

TEST(switching_off_after_three_catches_keeps_what_the_game_gave) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn});
  r.boot();
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.run(kSwitchOffHoldMs + 50, false, true);  // PWR held from the game
  CHECK(r.app.mode() == Mode::SwitchingOff);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 1);
  ToyBox fromFlash;
  CHECK(r.storage.loadToys(fromFlash));
  CHECK_EQ(fromFlash.left(r.app.finds(), yarn), 1);
}

TEST(gold_gives_the_rest_of_the_games_three_and_each_game_counts_its_own) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball"), fish = itemIndex(Pet::Cat, "fish");
  const int goldenFish = itemIndex(Pet::Cat, "golden_fish"), star = itemIndex(Pet::Cat, "star");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, goldenFish, goldenFish, star});
  r.boot();
  r.startGame(Key::Play, 2);  // the yarn, after the gold fish
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 1);
  r.run(kGainShowMs);
  r.openCare();
  r.tapTile(Key::Play);
  CHECK_EQ(r.ui.toys.worth[1], 2);  // gold, after the yarn's +1
  r.pickToy(1);
  CHECK(r.app.mode() == Mode::Game);
  CHECK(r.ui.game.toyGold);
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 2);
  CHECK_EQ(r.ui.gains.back().gainBlink, 2);
  CHECK(r.ui.gains.back().gainToy.gold);
  CHECK_EQ(r.ui.idle.moodBlocks, 7);
  CHECK_EQ(r.app.toys().goldLeft(r.app.finds(), fish), 1);
  r.run(kGainShowMs);
  // PLAY has given its 3: the picker says so, and the last gold fish is kept.
  r.openCare();
  r.tapTile(Key::Play);
  CHECK(r.ui.toys.gameDone);
  CHECK_EQ(r.ui.toys.worth[1], 0);
  r.pickToy(1);
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 0);
  CHECK_EQ(r.app.toys().goldLeft(r.app.finds(), fish), 1);
  r.run(kGainShowMs);
  // FETCH has its own 3: the star, only ever gold, gives them all.
  r.openCare();
  r.tapTile(Key::Fetch);
  CHECK(pickerHas(r, 1, star, true));
  CHECK_EQ(r.ui.toys.worth[1], 3);
  r.pickToy(1);
  r.fetches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 3);
  CHECK(r.ui.gains.back().gainKind == CatCare::Fetch);
  CHECK_EQ(r.ui.idle.moodBlocks, 10);
  CHECK_EQ(r.app.toys().goldLeft(r.app.finds(), star), 0);
  // Used up, it stays on the picker at x0 and can't be picked.
  r.run(kGainShowMs);
  r.openCare();
  r.tapTile(Key::Fetch);
  CHECK(pickerHas(r, 1, star, true));
  CHECK_EQ(r.ui.toys.left[1], 0);
  r.pickToy(1);
  CHECK(r.app.mode() == Mode::Picker);
}

TEST(his_own_toy_gives_nothing_and_goes_back_to_care) {
  Rig r(true);
  tenAm(r);
  r.boot();
  r.startGame(Key::Play);
  r.catches(3);
  r.pressBoot();
  CHECK(r.app.mode() == Mode::Care);
  CHECK(r.ui.gains.empty());
  CHECK_EQ(r.storage.toysSaves, 0);
}

TEST(a_counted_game_left_alone_still_counts) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn});
  r.boot();
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.run(App::kScreenTimeoutMs + 2000);
  CHECK(!r.app.screenOn());
  CHECK(r.app.mode() == Mode::Idle);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 0);
  CHECK_EQ(r.app.toys().dayHearts(r.app.stepLog().today().day), 1);
  ToyBox fromFlash;
  CHECK(r.storage.loadToys(fromFlash));
  CHECK_EQ(fromFlash.left(r.app.finds(), yarn), 0);
}

TEST(the_days_hearts_survive_a_restart_and_a_new_day_starts_over) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn, yarn});
  r.boot();
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 1);
  r.app.begin(r.t.ms, true);
  r.run(500);
  CHECK_EQ(r.ui.idle.moodBlocks, 5);
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 0);
  r.run(kGainShowMs);
  // A game played past midnight counts for the new day.
  r.startGame(Key::Play, 1);
  r.catches(1);
  r.t.epoch += 24 * 3600;
  r.catches(2);
  r.pressBoot();
  CHECK_EQ(r.ui.gains.back().gainHearts, 1);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 1);
}

TEST(ten_of_a_treasure_trade_for_a_gold_copy_on_treasures) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball"), leaf = itemIndex(Pet::Cat, "leaf");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn, yarn, yarn, yarn, yarn, yarn, yarn, yarn, yarn, yarn, leaf});
  r.boot();
  r.pressBoot();  // MENU
  r.tapTile(Key::Treasures);
  CHECK(r.app.mode() == Mode::Treasures);
  // His treasures side by side with their gold ones, in the usual order (Bryan, 8 December 2026):
  // the yarn first, as it is in treasureOrder, whatever he has of each.
  int order[kMaxItems];
  const int items = treasuresShown(Pet::Cat, r.ui.treasures, order);
  CHECK_EQ(order[0], yarn);
  CHECK_EQ(pairPages(items), 2);
  auto placeIn = [&](int item) { return static_cast<int>(std::find(order, order + items, item) - order); };
  auto tapPlace = [&](Rig& rig, int place) {  // the gold one of the pair, its right-hand tile
    rig.tap(kGoldPairLeft + place % kGoldPairCols * kGoldPairPitchX + kGoldPairCell + 10,
            kGoldPairTop + place / kGoldPairCols * kGoldPairPitchY + 10);
  };
  // A tap on one opens its trade card (Bryan, 8 December 2026). Not 10 of the leaf: the card shows
  // what a trade takes (Bryan, 7 December 2026), and TRADE on it does nothing.
  tapPlace(r, placeIn(leaf));
  CHECK_EQ(r.ui.treasures.selected, leaf);
  CHECK(r.ui.treasures.trade);
  r.tap(200, kBarRow);
  CHECK(r.ui.treasures.trade);
  CHECK(!r.ui.treasures.traded);
  CHECK_EQ(r.app.toys().left(r.app.finds(), leaf), 1);
  CHECK_EQ(r.app.toys().pendingCount(), 0u);
  r.tap(40, kBarRow);  // BACK
  CHECK(!r.ui.treasures.trade);
  r.tap(210, kBarRow);  // TRADE in the bar opens it again
  CHECK(r.ui.treasures.trade);
  r.tap(40, kBarRow);
  // Not for one not found yet, nor the star: those are named in the bar.
  const int keys = itemIndex(Pet::Cat, "keys"), star = itemIndex(Pet::Cat, "star");
  for (int item : {keys, star}) {
    if (placeIn(item) >= kGoldPairsPerPage) continue;
    tapPlace(r, placeIn(item));
    CHECK_EQ(r.ui.treasures.selected, item);
    CHECK(!r.ui.treasures.trade);
    r.tap(210, kBarRow);
    CHECK(!r.ui.treasures.trade);
  }
  tapPlace(r, placeIn(yarn));  // its card
  CHECK_EQ(r.ui.treasures.left[yarn], 11);
  CHECK(r.ui.treasures.trade);
  r.tap(40, kBarRow);  // BACK on the card: TREASURES again, nothing traded
  CHECK(r.app.mode() == Mode::Treasures);
  CHECK(!r.ui.treasures.trade);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 11);
  r.tap(210, kBarRow);
  r.tap(200, kBarRow);  // TRADE
  CHECK(!r.ui.treasures.trade);
  CHECK(r.ui.treasures.traded);
  CHECK_EQ(r.ui.treasures.left[yarn], 1);
  CHECK_EQ(r.ui.treasures.gold[yarn], 1);
  CHECK_EQ(r.beeps(Beep::Found), 1);
  CHECK_EQ(r.storage.toysSaves, 1);
  CHECK_EQ(r.app.toys().pendingCount(), 1u);
  CHECK(r.app.toys().pending(0).trade);
  r.tap(210, kBarRow);  // one left: the card again, and no second trade
  CHECK(r.ui.treasures.trade);
  r.tap(200, kBarRow);
  CHECK_EQ(r.app.toys().pendingCount(), 1u);
  r.tap(40, kBarRow);
  // The gold yarn is on PLAY's picker, after his own.
  r.pressBoot();
  r.pressBoot();
  r.openCare();
  r.tapTile(Key::Play);
  CHECK(pickerHas(r, 1, yarn, true));
  CHECK_EQ(r.ui.toys.worth[1], 3);
}

TEST(a_sync_sends_the_toys_used_and_takes_them_off_the_egg) {
  const int yarn = itemIndex(Pet::Cat, "yarn_ball");
  Rig r(true);
  tenAm(r);
  found(r, Pet::Cat, {yarn, yarn});
  r.boot();
  r.startGame(Key::Play, 1);
  r.catches(3);
  r.pressBoot();
  CHECK_EQ(r.app.toys().pendingCount(), 1u);
  r.run(kGainShowMs);
  // A backend from before the toys: a 200 without "rejected_toys" leaves them on the egg.
  r.net.replies.push_back({200, R"({"accepted":[],"rejected":[],"rejected_finds":[],"config":{"stride_m":0.7,"tz":"America/Los_Angeles"}})", 100});
  r.pressPwr(1200);
  r.idle(10000);
  CHECK(r.app.lastSync().outcome == SyncOutcome::Ok);
  CHECK_EQ(r.net.bodies.size(), 1u);
  JsonDocument d;
  deserializeJson(d, r.net.bodies[0]);
  CHECK_EQ(d["toys"].size(), 1u);
  CHECK_EQ(d["toys"][0]["item"].as<std::string>(), std::string("yarn_ball"));
  CHECK_EQ(d["toys"][0]["use"].as<std::string>(), std::string("play"));
  CHECK_EQ(d["toys"][0]["game"].as<std::string>(), std::string("play"));
  CHECK_EQ(d["toys"][0]["hearts"].as<int>(), 1);
  CHECK(!d["toys"][0]["gold"].as<bool>());
  CHECK(d["toys"][0]["at"].is<const char*>());
  CHECK_EQ(r.app.toys().pendingCount(), 1u);
  // Today's backend takes them.
  r.pressPwr(1200);
  r.idle(10000);
  CHECK_EQ(r.net.bodies.size(), 2u);
  CHECK_EQ(r.app.toys().pendingCount(), 0u);
  CHECK_EQ(r.app.toys().left(r.app.finds(), yarn), 1);  // still used
  ToyBox fromFlash;
  CHECK(r.storage.loadToys(fromFlash));
  CHECK_EQ(fromFlash.pendingCount(), 0u);
}

TEST(a_dogs_games_have_no_picker) {
  Rig r;
  r.boot();
  r.openCare();
  r.tapTile(Key::Play);
  CHECK(r.app.mode() == Mode::Game);
  CHECK(!r.ui.game.goal);
}
