// CARE's games (game.h): fetch's throw, chase, pickup and return, and play's toy and pounces.
#include <math.h>

#include <algorithm>

#include "../catwalk_egg/src/core/game.h"
#include "check.h"

using luna::Game;
using luna::GameKind;
using luna::PetMove;

namespace {

constexpr uint32_t kStep = 10;  // the loop's pass

struct Run {
  Game g;
  uint32_t now = 1000;
  uint8_t events = 0;  // everything since the last check

  void pass(bool down = false, int x = 0, int y = 0) {
    now += kStep;
    events |= g.update(now, down, x, y);
  }
  void idle(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += kStep) pass();
  }
  // A straight swipe from (x0, y0) to (x1, y1) over ms, then let go.
  void swipe(int x0, int y0, int x1, int y1, uint32_t ms) {
    int n = static_cast<int>(ms / kStep);
    for (int i = 0; i <= n; i++) pass(true, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
    pass();
  }
  // Passes until the pet is doing m, or `ms` runs out. True if it got there.
  bool until(PetMove m, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += kStep) {
      if (g.view().move == m) return true;
      pass();
    }
    return g.view().move == m;
  }
  bool got(uint8_t e) {
    bool yes = events & e;
    events &= ~e;
    return yes;
  }
};

}  // namespace

TEST(game_depth_scale) {
  CHECK_EQ(Game::scaleAt(Game::kHomeY), Game::kHomeScale);
  CHECK(Game::scaleAt(Game::kFarY) < Game::kHomeScale / 3);
  CHECK(Game::scaleAt(Game::kNearY) > Game::kHomeScale);
  CHECK_EQ(Game::scaleAt(0), 24);  // never nothing
}

TEST(game_fetch_round_trip) {
  Run r;
  r.g.start(GameKind::Fetch, false, r.now);
  const luna::GameView& v = r.g.view();
  CHECK(v.move == PetMove::Ready);
  CHECK(v.hint);
  CHECK_EQ(v.petX, Game::kHomeX);
  CHECK_EQ(v.ballY, Game::kBallRestY);
  CHECK_EQ(v.ballZ, 0);

  // A quick swipe up and to the right throws it up the field, to the right.
  r.swipe(120, 250, 170, 160, 100);
  CHECK(r.got(Game::kThrown));
  CHECK(!v.hint);
  r.idle(150);
  CHECK(v.ballZ > 0);  // in the air
  CHECK(v.move == PetMove::Ready);  // a moment to react
  CHECK(r.until(PetMove::Run, 200));
  CHECK(!v.faceLeft);
  // A second swipe while it's out does nothing.
  r.swipe(120, 250, 60, 150, 100);
  CHECK(!r.got(Game::kThrown));

  CHECK(r.until(PetMove::Pickup, 4000));
  CHECK(v.petY < 200);          // up the field ...
  CHECK(v.petX > Game::kHomeX);  // ... to the right
  CHECK(v.petScale < Game::kHomeScale);  // and smaller
  CHECK_EQ(v.ballZ, 0);         // the ball has stopped
  CHECK(r.until(PetMove::Carry, 1000));
  CHECK(r.got(Game::kPickedUp));
  CHECK(v.ballHeld);
  CHECK(v.faceLeft);  // heading home, to the left
  CHECK(r.until(PetMove::Drop, 6000));
  CHECK(r.got(Game::kReturned));
  CHECK_EQ(v.count, 1);
  CHECK_EQ(v.petX, Game::kHomeX);
  CHECK_EQ(v.petY, Game::kHomeY);
  CHECK(r.until(PetMove::Ready, 1500));
  CHECK(!v.ballHeld);
  CHECK_EQ(v.ballX, Game::kHomeX);
  CHECK_EQ(v.ballY, Game::kBallRestY);
  CHECK(v.hint);
  // Now it can go again.
  r.swipe(120, 250, 40, 230, 80);
  CHECK(r.got(Game::kThrown));
}

TEST(game_fetch_a_tap_throws_nothing) {
  Run r;
  r.g.start(GameKind::Fetch, false, r.now);
  r.swipe(120, 200, 125, 195, 100);  // 7 px
  CHECK(!r.got(Game::kThrown));
  r.idle(500);
  CHECK(r.g.view().move == PetMove::Ready);
}

TEST(game_fetch_hard_sideways_stays_on_the_screen) {
  Run r;
  r.g.start(GameKind::Fetch, false, r.now);
  r.swipe(60, 240, 230, 236, 90);  // fast, to the right
  CHECK(r.got(Game::kThrown));
  CHECK(r.until(PetMove::Pickup, 5000));
  CHECK(r.g.view().ballX > 200 && r.g.view().ballX < 240);  // by the right edge, still in sight
  CHECK(r.g.view().petX > 150 && r.g.view().petX < r.g.view().ballX);
  CHECK(r.until(PetMove::Ready, 8000));  // and back with it
  CHECK_EQ(r.g.view().count, 1);
}

TEST(game_fetch_slow_swipe_is_a_short_lob) {
  Run fast, slow;
  fast.g.start(GameKind::Fetch, false, fast.now);
  slow.g.start(GameKind::Fetch, false, slow.now);
  fast.swipe(120, 250, 120, 150, 80);
  slow.swipe(120, 250, 120, 150, 600);
  CHECK(fast.until(PetMove::Pickup, 5000));
  CHECK(slow.until(PetMove::Pickup, 5000));
  CHECK(fast.g.view().petY < slow.g.view().petY);  // the fast one went farther up the field
}

TEST(game_fetch_cat_pounces_to_pick_it_up) {
  Run r;
  r.g.start(GameKind::Fetch, true, r.now);
  r.swipe(120, 250, 60, 170, 100);
  CHECK(r.until(PetMove::Pickup, 4000));
  r.pass();
  CHECK(r.got(Game::kPickedUp));  // his trill comes with the pounce, at its start
  CHECK(r.g.view().faceLeft);
  CHECK(r.until(PetMove::Ready, 8000));
  CHECK_EQ(r.g.view().count, 1);
}

TEST(game_play_toy_hangs_then_follows_the_finger) {
  Run r;
  r.g.start(GameKind::Play, false, r.now);
  const luna::GameView& v = r.g.view();
  CHECK(v.hint);
  CHECK(v.string);
  CHECK_EQ(v.fingerY, 0);  // from the top of the screen
  r.idle(1000);
  CHECK(v.move == PetMove::Watch);  // out of reach, in the air
  int hangY = v.ballY;
  CHECK(hangY < Game::kGroundY - 60);
  for (int i = 0; i < 50; i++) r.pass(true, 60, 100);
  CHECK(!v.hint);
  CHECK(fabs(v.ballX - 60) < 3);
  CHECK(fabs(v.ballY - 134) < 3);  // hanging below the finger
  CHECK_EQ(v.fingerX, 60);
  CHECK(v.string);
  // Let go: it falls to the grass and the string goes.
  r.idle(600);
  CHECK(!v.string);
  CHECK(v.ballY >= Game::kGroundY - 10);
}

TEST(game_play_pounce_on_a_still_toy_is_a_catch) {
  Run r;
  r.g.start(GameKind::Play, false, r.now);
  // Drag the toy down to the grass just ahead of the pet, and hold it still.
  for (int i = 0; i < 40; i++) r.pass(true, 150, 100 + i * 3);
  for (int i = 0; i < 60; i++) r.pass(true, 150, Game::kGroundY - 40);
  CHECK(r.until(PetMove::Pounce, 3000));
  CHECK(!r.g.view().faceLeft);
  CHECK(r.until(PetMove::Hold, 1000));
  CHECK(r.got(Game::kPounced));
  CHECK(r.got(Game::kCaught));
  CHECK_EQ(r.g.view().count, 1);
  CHECK(r.g.view().cheerSinceMs != 0);
  // It sits back a moment after, before the next.
  CHECK(r.until(PetMove::Watch, 1500));
}

TEST(game_play_cat_holds_the_toy_he_catches) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  for (int i = 0; i < 40; i++) r.pass(true, 150, 100 + i * 3);
  for (int i = 0; i < 60; i++) r.pass(true, 150, Game::kGroundY - 40);
  CHECK(r.until(PetMove::Pounce, 3000));
  CHECK(r.until(PetMove::Hold, 1000));
  CHECK(r.got(Game::kCaught));
  CHECK(r.g.view().ballHeld);  // between his paws, on his back
  CHECK(r.until(PetMove::Watch, 1500));
  CHECK(!r.g.view().ballHeld);
}

TEST(game_play_a_toy_left_lying_after_a_catch_waits_for_the_finger) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  for (int i = 0; i < 40; i++) r.pass(true, 150, 100 + i * 3);
  for (int i = 0; i < 60; i++) r.pass(true, 150, Game::kGroundY - 40);
  CHECK(r.until(PetMove::Hold, 4000));
  r.pass();  // let go
  CHECK_EQ(r.g.view().count, 1);
  // Left by his paws, it is no catch after catch on its own.
  r.idle(8000);
  CHECK_EQ(r.g.view().count, 1);
  CHECK(r.g.view().move == PetMove::Watch);  // sat by it, not stalking it
  // Moved a little and held still, it is game on again.
  const int x = r.g.view().ballX;
  for (int i = 0; i < 30; i++) r.pass(true, x + i, Game::kGroundY - 40);
  for (int i = 0; i < 60; i++) r.pass(true, x + 30, Game::kGroundY - 40);
  CHECK(r.until(PetMove::Hold, 4000));
  CHECK_EQ(r.g.view().count, 2);
}

TEST(game_play_chases_the_toy_on_the_finger_and_leaps_up_to_grab_it) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  const luna::GameView& v = r.g.view();
  // Across the screen from him, up high: he runs under it, crouches, and leaps.
  bool ran = false, crouched = false;
  int top = 0;
  for (int i = 0; i < 400 && v.count == 0; i++) {
    r.pass(true, 215, 40);
    ran |= v.move == PetMove::Run;
    crouched |= v.move == PetMove::Stalk;
    top = std::max<int>(top, v.petZ);
  }
  CHECK(ran);
  CHECK(crouched);
  CHECK(!v.faceLeft);
  CHECK(r.got(Game::kCaught));
  CHECK_EQ(v.count, 1);
  CHECK(v.move == PetMove::Pounce);  // caught in the air
  CHECK(v.ballHeld);
  CHECK(!v.string);  // off the finger
  CHECK(top > 100);  // the toy hung 150 px over the grass
  CHECK(fabs(v.ballY - 74) < 28);
  // Down he comes with it, and keeps it.
  CHECK(r.until(PetMove::Hold, 500));
  CHECK_EQ(v.petZ, 0);
  CHECK(v.ballY >= Game::kGroundY - 10);
}

TEST(game_play_the_next_game_waits_for_a_new_touch_after_the_catch) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  const luna::GameView& v = r.g.view();
  for (int i = 0; i < 400 && v.count == 0; i++) r.pass(true, 150, 60);
  CHECK_EQ(v.count, 1);
  // The finger stays down, and moves: the toy is his, and he sits by it.
  for (int i = 0; i < 600; i++) r.pass(true, 40 + i % 160, 60);
  CHECK_EQ(v.count, 1);
  CHECK(v.move == PetMove::Watch);
  CHECK(!v.string);
  CHECK(v.ballY >= Game::kGroundY - 10);
  CHECK(!v.hint);  // not while the finger is down
  // Lifted, the hint is back; a new touch takes the toy up, and he is after it again.
  r.idle(100);
  CHECK(v.hint);
  for (int i = 0; i < 400 && v.count == 1; i++) r.pass(true, 60, 80);
  CHECK(v.string || v.count == 2);
  CHECK_EQ(v.count, 2);
}

TEST(game_play_a_touch_during_the_catch_does_not_start_the_next) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  const luna::GameView& v = r.g.view();
  for (int i = 0; i < 400 && v.count == 0; i++) r.pass(true, 150, 60);
  CHECK_EQ(v.count, 1);
  r.idle(50);  // lifted while he still has it
  for (int i = 0; i < 600; i++) r.pass(true, 60, 80);  // and down again before he is done
  CHECK_EQ(v.count, 1);
  CHECK(!v.string);
}

TEST(game_play_a_quick_pull_gets_the_toy_away_from_a_leap) {
  Run r;
  r.g.start(GameKind::Play, true, r.now);
  const luna::GameView& v = r.g.view();
  for (int i = 0; i < 400 && v.move != PetMove::Pounce; i++) r.pass(true, 150, 60);
  CHECK(v.move == PetMove::Pounce);
  // Whisked across the screen as he takes off.
  for (int i = 0; i < 60; i++) r.pass(true, 20, 30);
  CHECK(r.got(Game::kPounced));
  CHECK(!r.got(Game::kCaught));
  CHECK_EQ(v.count, 0);
  CHECK(v.string);
  // He lands, and is after it again.
  for (int i = 0; i < 400 && v.count == 0; i++) r.pass(true, 20, 30);
  CHECK_EQ(v.count, 1);
}
