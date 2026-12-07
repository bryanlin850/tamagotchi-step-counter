// The screens drawn on a computer: what ScreenModel keeps, what drawScreen() draws and when it
// says the picture next changes. Set LUNA_SCREENS_DIR to also write every screen there as a .ppm
// (with the mock's sample numbers), to compare with mock/png or just look at.
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/screens.h"
#include "check.h"

using namespace luna;

namespace {

constexpr uint16_t kSky = rgb565(0x101430), kPanel = rgb565(0x0c1026), kFace = rgb565(0x1a2150),
                   kMoon = rgb565(0xf8dc88), kGreen = rgb565(0x78e0a0), kPink = rgb565(0xf86c90),
                   kCream = rgb565(0xf8f0d8), kTeal = rgb565(0x60c8d8);

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};

void save(const Frame& f, const char* name) {
  const char* dir = getenv("LUNA_SCREENS_DIR");
  if (!dir) return;
  std::string path = std::string(dir) + "/" + name + ".ppm";
  FILE* out = fopen(path.c_str(), "wb");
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

// The mock's sample numbers (mock/screens.template.html), shown at t = 0.
IdleView sampleIdle() {
  IdleView v{};
  v.batteryPct = 72;
  v.sinceLastWalkS = UINT32_MAX;
  v.clockValid = true;
  v.localTimeS = 18 * 3600 + 35 * 60;  // 6:35 PM
  return v;
}

StatsView sampleWeek() {
  StatsView v{};
  const float km[] = {2.1f, 0, 3.4f, 1.6f, 2.4f, 2.9f, 1.2f};  // six days ago ... today
  for (int i = 0; i < 7; i++) {
    v.days[i].distanceM = km[i] * 1000;
    v.days[i].walks = km[i] > 0 ? 1 : 0;
  }
  v.week.walks = 7;
  v.weekday = 1;  // Monday
  return v;
}

SetupView sampleSetup() {
  SetupView v{};
  snprintf(v.code, sizeof(v.code), "K7MX4Q");
  snprintf(v.radioName, sizeof(v.radioName), "EGG-7f3a");
  v.step = SetupStep::Waiting;
  v.counting = true;
  v.msLeft = 4 * 60000 + 59000;
  return v;
}

// Pixels that differ between two frames.
int differ(const Frame& a, const Frame& b) {
  int n = 0;
  for (size_t i = 0; i < a.px.size(); i++) n += a.px[i] != b.px[i];
  return n;
}

// How many pixels of a colour rows from..to-1 hold.
int countIn(const Frame& f, uint16_t colour, int from, int to) {
  int n = 0;
  for (int y = from; y < to; y++)
    for (int x = 0; x < kScreenW; x++) n += f.c.at(x, y) == colour;
  return n;
}

// Rows from..to-1 match in both frames.
bool sameRows(const Frame& a, const Frame& b, int from, int to) {
  for (int y = from; y < to; y++)
    for (int x = 0; x < kScreenW; x++)
      if (a.c.at(x, y) != b.c.at(x, y)) return false;
  return true;
}

}  // namespace

TEST(key_layout_follows_the_mock) {
  CHECK(keyAt(Bar::Home, 10, 250) == Key::Menu);
  CHECK(keyAt(Bar::Home, 120, 250) == Key::Care);
  CHECK(keyAt(Bar::Home, 239, 279) == Key::Info);
  CHECK(keyAt(Bar::Home, 120, 199) == Key::Pet);  // a tap on the dog's scene pets it too
  CHECK(keyAt(Bar::Home, 0, 0) == Key::Pet);
  CHECK(keyAt(Bar::Home, 120, -1) == Key::None);
  CHECK(keyAt(Bar::Stats, 120, 100) == Key::None);
  CHECK(keyAt(Bar::Stats, 119, 230) == Key::Back);
  CHECK(keyAt(Bar::Stats, 120, 230) == Key::Page);
  CHECK(keyAt(Bar::Info, 119, 230) == Key::Back);
  CHECK(keyAt(Bar::Info, 120, 230) == Key::SyncNow);  // UNITS moved to MENU
  CHECK(keyAt(Bar::Info, 200, 230) == Key::SyncNow);
  CHECK(keyAt(Bar::Info, 120, 86) == Key::Pair);  // the PAIR box, and a finger's room around it
  CHECK(keyAt(Bar::Info, 0, kPairTop) == Key::Pair);
  CHECK(keyAt(Bar::Info, 239, kPairBottom - 1) == Key::Pair);
  CHECK(keyAt(Bar::Info, 120, kPairTop - 1) == Key::None);  // the name
  CHECK(keyAt(Bar::Info, 120, kPairBottom) == Key::None);   // the rows
  CHECK(keyAt(Bar::Home, 120, 86) == Key::Pet);  // only INFO has the PAIR box
  CHECK(keyAt(Bar::Setup, 79, 230) == Key::Cancel);
  CHECK(keyAt(Bar::Setup, 80, 230) == Key::None);  // the time left
  CHECK(keyAt(Bar::Setup, 20, 120) == Key::None);
  CHECK(keyAt(Bar::None, 120, 250) == Key::None);
  CHECK(keyAt(Bar::None, 120, 100) == Key::None);
  CHECK(keyAt(Bar::Home, -1, 250) == Key::None);
  CHECK(keyAt(Bar::Home, 240, 250) == Key::None);
}

TEST(every_screen_draws_every_pixel) {
  ScreenModel m;
  ScreenStyle st;
  WalkingView walking{754, 1284, 898.8f, 72};
  SummaryView summary{2050, 3120, 2184.0f, true};
  InfoView info{"dogtama-7f3a", "0.1.0", 72, SyncOutcome::Ok, 3 * 3600, 0, 2, "HomeNet"};
  SetupView setup = sampleSetup();
  struct Case {
    const char* name;
    std::function<void()> show;
  } cases[] = {
      {"idle", [&] { m.showIdle(sampleIdle(), 0); }},
      {"walk", [&] { m.showWalking(walking, 0); }},
      {"walk-standing", [&] { WalkingView w = walking; w.moving = false; m.showWalking(w, 0); }},
      {"summary", [&] { m.showSummary(summary, 0); m.showSyncResult(SyncResult{SyncOutcome::Ok}, 0); }},
      {"stats", [&] { m.showStats(sampleWeek(), 0); }},
      {"info", [&] { m.showInfo(info, 0); }},
      {"setup", [&] { m.showSetup(setup, 0); }},
  };
  for (const Case& k : cases) {
    k.show();
    Frame f;
    drawScreen(f.c, m.state(), st, 0);
    int untouched = 0;
    for (uint16_t p : f.px) untouched += p == 0x1234;
    if (untouched) fprintf(stderr, "  %s: %d pixels left undrawn\n", k.name, untouched);
    CHECK_EQ(untouched, 0);
    save(f, k.name);
  }
}

TEST(idle_shows_the_pet_the_time_and_the_touch_bar) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  Frame f;
  uint32_t next = drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  CHECK(next > 0 && next <= 120);  // the next scene or pet frame
  CHECK(f.c.at(5, 270) == kPanel);
  CHECK(f.c.at(196 + 3, 12) == kGreen);  // 72 % battery: the level is green
  CHECK(f.c.at(120, 100) != kSky);       // the dog sits in the middle
}

TEST(on_the_charger_a_bolt_takes_the_place_of_the_battery_level) {
  ScreenModel m;
  IdleView v = sampleIdle();
  v.batteryPct = 96;  // what the charger makes it read
  v.charging = true;
  m.showIdle(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  save(f, "idle-charging");
  CHECK(f.c.at(196 + 3, 12) != kGreen);  // no level
  CHECK(f.c.at(204, 10) == kGreen);      // the bolt inside the battery
  CHECK(f.c.at(185, 8) == kGreen);       // and a bigger one where the number was

  WalkingView w{754, 1284, 898.8f, 96, true};
  m.showWalking(w, 0);
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  save(f, "walk-charging");
  CHECK(f.c.at(204, 10) == kGreen);

  InfoView info{"dogtama-7f3a", "0.1.0", 96, SyncOutcome::Ok, 3 * 3600, 0, 2, "HomeNet", true};
  m.showInfo(info, 0);
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  save(f, "info-charging");
}

// No step for a few seconds on a walk: the dog stands wagging its tail on the home screen's still
// scene, exactly as on idle, with the walk's status line, numbers and touch bar kept.
TEST(a_walk_with_no_steps_shows_the_dog_standing_as_on_idle) {
  ScreenModel m;
  WalkingView w{754, 1284, 898.8f, 72};
  w.moving = false;
  m.showWalking(w, 0);
  Frame standing, walking, idle;
  for (uint32_t t : {0u, 900u, 2300u}) {
    drawScreen(standing.c, m.state(), ScreenStyle{}, t);
    ScreenModel i;
    i.showIdle(sampleIdle(), 0);
    drawScreen(idle.c, i.state(), ScreenStyle{}, t);
    // The dog and the scene behind it, clear of the status line, idle's BOOT and PWR tags along the
    // left edge, and the ground line.
    int differ = 0;
    for (int y = 30; y < 176; y++)
      for (int x = 64; x < 196; x++) differ += standing.c.at(x, y) != idle.c.at(x, y);
    CHECK_EQ(differ, 0);
  }
  ScreenModel mw;
  mw.showWalking(WalkingView{754, 1284, 898.8f, 72}, 0);
  drawScreen(walking.c, mw.state(), ScreenStyle{}, 0);
  drawScreen(standing.c, m.state(), ScreenStyle{}, 0);
  save(standing, "walk-standing");
  int differ = 0, bar = 0;
  for (int y = 30; y < 176; y++)
    for (int x = 0; x < kScreenW; x++) differ += standing.c.at(x, y) != walking.c.at(x, y);
  CHECK(differ > 1000);  // a different dog, and still grass
  for (int y = kBarTop; y < kScreenH; y++)  // the walk's numbers are the same
    for (int x = 0; x < kScreenW; x++) bar += standing.c.at(x, y) != walking.c.at(x, y);
  CHECK_EQ(bar, 0);
  for (int x = 0; x < kScreenW; x++) CHECK_EQ(standing.c.at(x, 14), walking.c.at(x, 14));  // WALKING, battery
}

TEST(the_idle_clock_runs_on_between_updates) {
  ScreenModel m;
  IdleView v = sampleIdle();
  v.localTimeS = 18 * 3600 + 35 * 60 + 59;  // one second before 6:36
  m.showIdle(v, 5000);
  Frame a, b, c;
  drawScreen(a.c, m.state(), ScreenStyle{}, 5000);
  drawScreen(b.c, m.state(), ScreenStyle{}, 5900);
  drawScreen(c.c, m.state(), ScreenStyle{}, 6000);
  // Only the clock's rows (above the moon and the dog) are compared; the animation moves on too.
  auto clockDiffers = [](const Frame& x, const Frame& y) {
    for (int yy = 4; yy < 20; yy++)
      for (int xx = 20; xx < 120; xx++)
        if (x.c.at(xx, yy) != y.c.at(xx, yy)) return true;
    return false;
  };
  CHECK(!clockDiffers(a, b));
  CHECK(clockDiffers(b, c));
}

TEST(a_clock_that_is_not_set_shows_dashes) {
  ScreenModel m;
  IdleView v = sampleIdle();
  v.localTimeS = -1;
  v.clockValid = false;
  m.showIdle(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  save(f, "idle-no-clock");
}

TEST(petting_plays_the_petting_clip_on_the_happy_scene_then_settles) {
  ScreenModel m, plain;
  m.showIdle(sampleIdle(), 0);
  plain.showIdle(sampleIdle(), 0);
  m.keyPressed(Key::Pet, 1000);
  CHECK(m.state().petting);
  const uint32_t loop = ScreenModel::petMs();
  CHECK_EQ(loop, 16u * 120);  // Bryan's 16 frames, 120 ms each
  CHECK_EQ(m.state().petSinceMs, 1000u);
  CHECK_EQ(m.state().petUntilMs, 1000 + loop);
  Frame petted, sitting;
  uint32_t next = drawScreen(petted.c, m.state(), ScreenStyle{}, 1000);
  drawScreen(sitting.c, plain.state(), ScreenStyle{}, 1000);
  CHECK(next > 0 && next <= 120);  // the clip's next frame
  CHECK(differ(sitting, petted) > 0);
  save(petted, "idle-petting");
  Frame flash, plainFlash;
  drawScreen(flash.c, m.state(), ScreenStyle{}, 1100);
  drawScreen(plainFlash.c, plain.state(), ScreenStyle{}, 1100);
  CHECK(sameRows(flash, plainFlash, kBarTop, kScreenH));  // a pet is a tap on the scene: no key flashes
  // It plays once, then the idle scene and the sitting dog are back.
  Frame last, plainLast, after, plainAfter;
  drawScreen(last.c, m.state(), ScreenStyle{}, 1000 + loop - 1);
  drawScreen(plainLast.c, plain.state(), ScreenStyle{}, 1000 + loop - 1);
  CHECK(differ(last, plainLast) > 0);
  drawScreen(after.c, m.state(), ScreenStyle{}, 1000 + loop);
  drawScreen(plainAfter.c, plain.state(), ScreenStyle{}, 1000 + loop);
  CHECK_EQ(differ(after, plainAfter), 0);
}

TEST(a_pat_while_petting_plays_the_clip_once_more_without_starting_over) {
  ScreenModel once, twice;
  once.showIdle(sampleIdle(), 0);
  twice.showIdle(sampleIdle(), 0);
  once.keyPressed(Key::Pet, 1000);
  twice.keyPressed(Key::Pet, 1000);
  const uint32_t loop = ScreenModel::petMs();
  twice.keyPressed(Key::Pet, 1000 + loop / 2);
  CHECK_EQ(twice.state().petSinceMs, 1000u);
  CHECK_EQ(twice.state().petUntilMs, 1000 + 2 * loop);
  twice.keyPressed(Key::Pet, 1000 + loop / 2 + 10);  // pats in a row add one time round, not more
  CHECK_EQ(twice.state().petUntilMs, 1000 + 2 * loop);
  // Once the key's flash is over, the clip is where it would have been after one pat.
  const uint32_t later = 1000 + loop / 2 + 10 + ScreenModel::kPressFlashMs;
  Frame a, b;
  drawScreen(a.c, once.state(), ScreenStyle{}, later);
  drawScreen(b.c, twice.state(), ScreenStyle{}, later);
  CHECK_EQ(differ(a, b), 0);
  // After one play the first has settled and the second goes round again.
  drawScreen(a.c, once.state(), ScreenStyle{}, 1000 + loop);
  drawScreen(b.c, twice.state(), ScreenStyle{}, 1000 + loop);
  CHECK(differ(a, b) > 0);
  // A pat after the clip has ended starts it from the beginning.
  once.keyPressed(Key::Pet, 5000);
  CHECK_EQ(once.state().petSinceMs, 5000u);
  CHECK_EQ(once.state().petUntilMs, 5000 + loop);
}

TEST(a_tapped_key_flashes_briefly) {
  ScreenModel m;
  m.showStats(sampleWeek(), 0);
  m.keyPressed(Key::Page, 100);
  Frame f, later;
  uint32_t next = drawScreen(f.c, m.state(), ScreenStyle{}, 150);
  CHECK(f.c.at(230, 270) == kFace);  // the right-hand key
  CHECK(f.c.at(10, 270) == kPanel);
  CHECK_EQ(next, 110u);  // stats is still otherwise
  CHECK_EQ(drawScreen(later.c, m.state(), ScreenStyle{}, 260), kNever);
  CHECK(later.c.at(230, 270) == kPanel);
}

TEST(a_new_screen_drops_the_old_ones_flash_and_petting) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  m.keyPressed(Key::Pet, 10);
  m.keyPressed(Key::Stats, 20);
  m.showStats(sampleWeek(), 20);
  CHECK(m.state().pressed == Key::None);
  CHECK(!m.state().petting);
}

TEST(holding_boot_fills_a_bar_over_a_second) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  CHECK(m.showHold(40, 1000));
  CHECK(!m.showHold(50, 1010));  // still the same hold: nothing new to draw
  Frame half, gone;
  drawScreen(half.c, m.state(), ScreenStyle{}, 1460);  // held 500 ms
  CHECK(half.c.at(119, 200) == kMoon);
  CHECK(half.c.at(121, 200) != kMoon);
  CHECK(m.showHold(0, 1600));
  drawScreen(gone.c, m.state(), ScreenStyle{}, 1600);
  CHECK(gone.c.at(10, 200) != kMoon);
}

TEST(idle_has_a_tag_by_each_side_button) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  Frame names, actions;
  drawScreen(names.c, m.state(), ScreenStyle{}, 0);
  ScreenStyle st;
  st.buttonActions = true;
  drawScreen(actions.c, m.state(), st, 0);
  // Against the left edge, level with BOOT (row 137) on the scene and with PWR on the touch bar's
  // top edge, each with a triangle pointing out at its button.
  CHECK(names.c.at(1, 137) == kFace);
  CHECK(names.c.at(4, 137) == kCream);
  CHECK(names.c.at(1, 207) == kFace);
  CHECK(names.c.at(4, 207) == kCream);
  CHECK(names.c.at(1, 120) != kFace);  // nothing above BOOT's tag
  // BOOT and PWR, or WALK and SYNC: only the words differ.
  CHECK(differ(names, actions) > 0);
  CHECK(sameRows(names, actions, 0, 129));
  CHECK(sameRows(names, actions, 145, 199));
  CHECK(sameRows(names, actions, 215, kScreenH));
  save(actions, "idle-button-actions");
}

TEST(holding_pwr_says_let_go_to_sync_then_keep_holding_to_switch_off) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  m.showOffHold(1, 1000);  // held since 999
  Frame early, letGo, keep;
  CHECK(drawScreen(early.c, m.state(), ScreenStyle{}, 999 + 500) <= 16);  // the bar grows
  CHECK(countIn(early, kPink, 202, kScreenH) > 0);  // under a second: the touch bar, PET's heart and all
  CHECK(countIn(early, kTeal, 202, kScreenH) > 0);
  CHECK(early.c.at(10, kBarTop) == kMoon);
  drawScreen(letGo.c, m.state(), ScreenStyle{}, 999 + 1300);
  CHECK(countIn(letGo, kTeal, 202, kScreenH) > 0);  // LET GO TO SYNC
  CHECK_EQ(countIn(letGo, kPink, 202, kScreenH), 0);
  CHECK(letGo.c.at(10, kBarTop) == kMoon);  // the bar still fills along its top
  drawScreen(keep.c, m.state(), ScreenStyle{}, 999 + 3200);
  CHECK(countIn(keep, kPink, 202, kScreenH) > 0);  // KEEP HOLDING TO SWITCH OFF
  CHECK_EQ(countIn(keep, kTeal, 202, kScreenH), 0);
  ScreenModel plain;  // the pet area is left alone, but for the top row of PWR's tag, which steps aside
  plain.showIdle(sampleIdle(), 0);
  Frame unheld;
  drawScreen(unheld.c, plain.state(), ScreenStyle{}, 999 + 3200);
  CHECK(sameRows(unheld, keep, 0, kBarTop - 1));
  CHECK(!sameRows(unheld, keep, kBarTop - 1, kBarTop));
  save(letGo, "idle-pwr-let-go");
  save(keep, "idle-pwr-keep-holding");
  m.showOffHold(0, 999 + 1400);
  Frame back;
  drawScreen(back.c, m.state(), ScreenStyle{}, 999 + 1400);
  CHECK(countIn(back, kPink, 202, kScreenH) > 0);
}

TEST(the_dog_switches_off_under_the_moon) {
  ScreenModel m;
  m.showSwitchingOff(0);
  Frame f;
  uint32_t next = drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  CHECK(next > 0 && next <= kSwitchingOffMs);
  int untouched = 0;
  for (uint16_t p : f.px) untouched += p == 0x1234;
  CHECK_EQ(untouched, 0);
  ScreenModel idle;  // the idle screen's moonlit scene and dog, under the status line
  idle.showIdle(sampleIdle(), 0);
  Frame home;
  drawScreen(home.c, idle.state(), ScreenStyle{}, 0);
  CHECK(sameRows(home, f, 30, 129));
  CHECK_EQ(countIn(f, rgb565(0xc0e4f8), 0, kScreenH), 0);  // none of the cat's day
  save(f, "switching-off");
  Frame dark;
  CHECK_EQ(drawScreen(dark.c, m.state(), ScreenStyle{}, kSwitchingOffMs), kNever);
  CHECK(dark.c.at(120, 140) == 0);
}

TEST(the_summary_hops_for_joy_from_when_it_comes_up) {
  const SummaryView v{2050, 3120, 2184.0f, true};
  ScreenModel m, refreshed;
  m.showSummary(v, 5000);
  refreshed.showSummary(v, 5000);
  refreshed.showSummary(v, 6000);  // the app redraws every second: the clip does not start over
  CHECK_EQ(refreshed.state().sinceMs, 5000u);
  Frame a, b;
  uint32_t next = drawScreen(a.c, m.state(), ScreenStyle{}, 6050);
  drawScreen(b.c, refreshed.state(), ScreenStyle{}, 6050);
  CHECK(next > 0 && next <= 90);  // Bryan's frames, 90 ms each
  CHECK_EQ(differ(a, b), 0);
  // Standing, the dog's paws are on the grass: the outline under them is the row above the feet
  // line. In frame 5, the top of the first hop, nothing of it is near the grass.
  auto outlineNear = [](const Frame& f, int y0, int y1) {
    bool any = false;
    for (int y = y0; y < y1; y++)
      for (int x = 48; x < 192; x++) any |= f.c.at(x, y) == 0;
    return any;
  };
  Frame standing, hop;
  drawScreen(standing.c, m.state(), ScreenStyle{}, 5000);
  drawScreen(hop.c, m.state(), ScreenStyle{}, 5000 + 4 * 90);
  CHECK(outlineNear(standing, 175, 176));
  CHECK(!outlineNear(hop, 166, 176));
  save(hop, "summary-hop");
}

TEST(the_summary_badge_goes_saved_syncing_synced) {
  ScreenModel m;
  m.showSummary(SummaryView{2050, 3120, 2184.0f, true}, 0);
  Frame saved, syncing, synced, failed;
  drawScreen(saved.c, m.state(), ScreenStyle{}, 0);
  m.showSyncing();
  uint32_t next = drawScreen(syncing.c, m.state(), ScreenStyle{}, 0);
  CHECK(next <= 120);
  m.showSyncResult(SyncResult{SyncOutcome::Ok}, 0);
  drawScreen(synced.c, m.state(), ScreenStyle{}, 0);
  CHECK(differ(saved, syncing) > 0);
  CHECK(differ(syncing, synced) > 0);
  m.showSyncResult(SyncResult{SyncOutcome::NoWifi}, 0);
  drawScreen(failed.c, m.state(), ScreenStyle{}, 0);
  bool pinkCloud = false;
  for (int x = 0; x < kScreenW; x++) pinkCloud |= failed.c.at(x, 186) == kPink;
  CHECK(pinkCloud);
  save(syncing, "summary-syncing");
  save(failed, "summary-no-wifi");
}

TEST(a_walk_that_ended_itself_says_so_until_its_sync_starts) {
  SummaryView plain{1210, 2000, 1400.0f, true};
  SummaryView still = plain;
  still.noStepsMin = 10;
  ScreenModel a, b;
  a.showSummary(plain, 0);
  b.showSummary(still, 0);
  Frame fa, fb;
  drawScreen(fa.c, a.state(), ScreenStyle{}, 0);
  drawScreen(fb.c, b.state(), ScreenStyle{}, 0);
  const int kBadgeTop = 170;
  CHECK(sameRows(fa, fb, 0, kBadgeTop));  // the headline and the dog
  CHECK(sameRows(fa, fb, kBarTop, kScreenH));  // the walk's numbers
  // NO STEPS FOR 10 MIN in place of SAVED, clear of both edges.
  int x0 = kScreenW, x1 = -1;
  for (int y = kBadgeTop; y < kBarTop; y++)
    for (int x = 0; x < kScreenW; x++)
      if (fa.c.at(x, y) != fb.c.at(x, y)) x0 = std::min(x0, x), x1 = std::max(x1, x);
  CHECK(x1 > x0);
  CHECK(x0 >= 12 && x1 < kScreenW - 12);
  save(fb, "summary-no-steps");
  // Once its sync starts the badge is the sync's, as for any walk.
  a.showSyncing();
  b.showSyncing();
  drawScreen(fa.c, a.state(), ScreenStyle{}, 0);
  drawScreen(fb.c, b.state(), ScreenStyle{}, 0);
  CHECK_EQ(differ(fa, fb), 0);
  // A walk with no step at all is too short to keep, and says only that.
  ScreenModel shortPlain, shortStill;
  shortPlain.showSummary(SummaryView{0, 0, 0.0f, false}, 0);
  shortStill.showSummary(SummaryView{0, 0, 0.0f, false, 10}, 0);
  drawScreen(fa.c, shortPlain.state(), ScreenStyle{}, 0);
  drawScreen(fb.c, shortStill.state(), ScreenStyle{}, 0);
  CHECK_EQ(differ(fa, fb), 0);
}

// On the board, "SYNCING..." in the status line ran into the battery's "95%", and the longest
// result, "NOT SYNCED", would have run into it further. A sync now takes the ground line instead.
TEST(a_sync_from_idle_takes_the_ground_line_and_leaves_the_status_line_alone) {
  IdleView v = sampleIdle();
  v.batteryPct = 100;  // the widest battery reading
  ScreenModel plain, m;
  plain.showIdle(v, 0);
  m.showIdle(v, 0);
  m.showSyncing();
  const int kStatusRows = 28, kGroundTop = 178;  // the pet's head starts below the status line
  Frame a, b;
  drawScreen(a.c, plain.state(), ScreenStyle{}, 600);
  drawScreen(b.c, m.state(), ScreenStyle{}, 600);  // all three dots
  CHECK(sameRows(a, b, 0, kStatusRows));            // the clock and the battery, untouched
  CHECK(!sameRows(a, b, kGroundTop, kBarTop));
  save(b, "idle-syncing");

  m.showSyncResult(SyncResult{SyncOutcome::ServerError}, 1000);  // "NOT SYNCED"
  drawScreen(a.c, plain.state(), ScreenStyle{}, 1000);
  drawScreen(b.c, m.state(), ScreenStyle{}, 1000);
  CHECK(sameRows(a, b, 0, kStatusRows));
  CHECK(!sameRows(a, b, kGroundTop, kBarTop));
  bool pinkCloud = false;
  for (int x = 0; x < kScreenW; x++) pinkCloud |= b.c.at(x, 186) == kPink;
  CHECK(pinkCloud);
  save(b, "idle-not-synced");

  // It stays for kSyncResultMs, then the line goes back to its hint.
  const uint32_t later = 1000 + ScreenModel::kSyncResultMs;
  drawScreen(a.c, plain.state(), ScreenStyle{}, later - 1);
  drawScreen(b.c, m.state(), ScreenStyle{}, later - 1);
  CHECK(!sameRows(a, b, kGroundTop, kBarTop));
  drawScreen(a.c, plain.state(), ScreenStyle{}, later);
  drawScreen(b.c, m.state(), ScreenStyle{}, later);
  CHECK(differ(a, b) == 0);
  CHECK(m.state().sync == ScreenState::Sync::Done);  // still known, just no longer shown

  m.showIdle(v, later + 100);
  CHECK(m.state().sync == ScreenState::Sync::None);
}

TEST(walking_plays_the_walk_clip) {
  ScreenModel m;
  m.showWalking(WalkingView{754, 1284, 898.8f, 72}, 0);
  Frame a, b, c;
  uint32_t next = drawScreen(a.c, m.state(), ScreenStyle{}, 0);
  CHECK_EQ(next, 40u);  // the walk's next frame, 40 ms on
  drawScreen(b.c, m.state(), ScreenStyle{}, 40);
  CHECK_EQ(drawScreen(c.c, m.state(), ScreenStyle{}, 20), 20u);
  // The dog's legs and the grass under it move together, a frame every 40 ms (the grass a pixel,
  // as fast as her planted paws slide back), so the screen redraws once a frame and not between.
  auto changed = [](const Frame& p, const Frame& q, int y0, int y1) {
    int n = 0;
    for (int y = y0; y < y1; y++)
      for (int x = 0; x < kScreenW; x++) n += p.c.at(x, y) != q.c.at(x, y);
    return n;
  };
  CHECK(changed(a, b, 22, 176) > 0);
  CHECK(changed(a, b, 176, 200) > 0);
  CHECK_EQ(changed(a, c, 0, kScreenH), 0);
  // Its paws stand on the grass: the outline under them is the row above the feet line.
  bool paw = false;
  for (int x = 48; x < 192; x++) paw |= a.c.at(x, 175) == 0;
  CHECK(paw);
}

// Bryan, 10 November 2026: the dog walks as fast as her owner, on a scale stretched so the change
// shows (12 November): 100 steps a minute or fewer play Bryan's drawing at its own 50 ms a frame,
// 130 or more at 1.6x (a frame every 31.25 ms), in a straight line between. The grass under her runs
// on the same clock.
TEST(the_walking_dog_keeps_step_with_her_owner) {
  // Her clip's ms in a real second, with the app telling the pace once a second as it does.
  auto clipMsPerS = [](uint32_t stepMs) {
    ScreenModel m;
    WalkingView v{754, 1284, 898.8f, 72};
    v.stepMs = stepMs;
    for (uint32_t t = 0; t <= 10000; t += 1000) m.showWalking(v, t);
    return walkClock(m.state(), 11000) - walkClock(m.state(), 10000);
  };
  // Her clip's own 40 ms a frame plays 1,000 ms of it a second; the drawing's 50 ms, 800.
  CHECK_EQ(clipMsPerS(0), 1000u);    // the pace not known yet: her clip's own speed
  CHECK_EQ(clipMsPerS(600), 799u);   // 100 a minute, a stroll: the drawing's own speed
  CHECK_EQ(clipMsPerS(800), 799u);   // 75: slower stays there
  CHECK_EQ(clipMsPerS(2000), 799u);
  CHECK_EQ(clipMsPerS(500), 1120u);  // 120, Bryan's usual: 1.4x
  CHECK_EQ(clipMsPerS(460), 1280u);  // 130, brisk: 1.6x, the top
  CHECK_EQ(clipMsPerS(320), 1280u);  // quicker stays there

  // At 130 a minute the screen redraws 32 times a second, once for each of her frames, the grass
  // moving with them.
  ScreenModel m;
  WalkingView v{754, 1284, 898.8f, 72};
  v.stepMs = 460;
  m.showWalking(v, 0);
  Frame a, b;
  uint32_t t = 200;
  t += drawScreen(a.c, m.state(), ScreenStyle{}, t);  // to the start of her next frame
  uint32_t start = t;
  drawScreen(a.c, m.state(), ScreenStyle{}, t);
  for (int i = 0; i < 32; i++) {
    uint32_t wait = drawScreen(b.c, m.state(), ScreenStyle{}, t);
    CHECK(wait == 31 || wait == 32);
    t += wait;
  }
  CHECK_NEAR(static_cast<int>(t - start), 1000, 1);
  drawScreen(b.c, m.state(), ScreenStyle{}, t);
  int differ = 0;
  for (int y = 0; y < kScreenH; y++)
    for (int x = 0; x < kScreenW; x++) differ += a.c.at(x, y) != b.c.at(x, y);
  CHECK(differ < 60);  // a whole loop later: the same picture, but for a frame's rounding
}

// A new pace is taken up over a couple of seconds, from the frame she is on: no jump, no jolt.
TEST(a_new_pace_eases_in_without_a_jump) {
  ScreenModel m;
  WalkingView v{754, 1284, 898.8f, 72};
  v.stepMs = 800;  // a stroll, 75 a minute
  for (uint32_t t = 0; t <= 5000; t += 1000) m.showWalking(v, t);
  Frame before, after;
  drawScreen(before.c, m.state(), ScreenStyle{}, 5500);
  v.stepMs = 460;  // brisk, 130 a minute
  m.showWalking(v, 5500);
  drawScreen(after.c, m.state(), ScreenStyle{}, 5500);
  for (int y = 0; y < kScreenH; y++)
    for (int x = 0; x < kScreenW; x++) CHECK_EQ(before.c.at(x, y), after.c.at(x, y));
  uint32_t slow = ScreenModel::walkRateFor(800), quick = ScreenModel::walkRateFor(460);
  m.showWalking(v, 6500);
  CHECK(m.state().walkRate > slow + (quick - slow) / 3 && m.state().walkRate < quick);  // on her way
  for (uint32_t t = 7500; t <= 11500; t += 1000) m.showWalking(v, t);
  CHECK(m.state().walkRate + (quick - slow) / 20 >= quick);  // there, near enough
  // A walk that starts again starts her clip from its first frame.
  m.showIdle(IdleView{}, 20000);
  m.showWalking(v, 30000);
  CHECK_EQ(walkClock(m.state(), 30000), 0u);
}

TEST(long_walks_still_fit_the_walk_bar) {
  ScreenModel m;
  m.showWalking(WalkingView{2 * 3600 + 5 * 60 + 9, 123456, 86419.2f, 9}, 0);  // 2:05:09, 86 km
  Frame f;
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
  save(f, "walk-long");
  // The distance and the clock share the bottom line; there must be a gap between them.
  bool gap = false;
  for (int x = 100; x < 140 && !gap; x++) {
    bool empty = true;
    for (int y = 248; y < 266; y++) empty &= f.c.at(x, y) == kPanel;
    gap |= empty;
  }
  CHECK(gap);
}

TEST(stats_all_time_page_and_miles) {
  ScreenModel m;
  StatsView v = sampleWeek();
  v.allTimePage = true;
  v.allTime = Totals{123, 456789, 321987.6f};
  v.today = Totals{2, 3120, 2184};
  v.queued = 2;
  m.showStats(v, 0);
  Frame f;
  CHECK_EQ(drawScreen(f.c, m.state(), ScreenStyle{"Luna", true}, 0), kNever);
  save(f, "stats-all-time-miles");
}

TEST(info_shows_the_bluetooth_name_and_the_pair_box) {
  ScreenModel m;
  m.showInfo(InfoView{"dogtama-3588", "0.2.0", -1, SyncOutcome::NoWifi, 30, 3, 0, ""}, 0);
  Frame f;
  drawScreen(f.c, m.state(), ScreenStyle{"a very long dog name", false}, 0);
  save(f, "info-no-wifi");
  m.showInfo(InfoView{"my-custom-egg-name", "0.2.0", 100, SyncOutcome::Ok, 4000, 0, 1, ""}, 0);
  drawScreen(f.c, m.state(), ScreenStyle{}, 0);
}

TEST(info_has_back_and_sync_now_and_no_units) {
  ScreenModel m;
  m.showInfo(InfoView{"dogtama-3588", "0.2.0", 72, SyncOutcome::Ok, 120, 0, 2, "HomeNet"}, 0);
  Frame mi, km;
  drawScreen(mi.c, m.state(), ScreenStyle{"Luna", true}, 0);
  drawScreen(km.c, m.state(), ScreenStyle{"Luna", false}, 0);
  save(mi, "info");
  CHECK(sameRows(mi, km, 0, kScreenH));  // UNITS is on MENU now
}

TEST(info_trims_a_long_network_name_and_shows_odd_characters_as_question_marks) {
  ScreenModel m;
  InfoView v{"dogtama-3588", "0.2.0", 72, SyncOutcome::Ok, 120, 0, 8, ""};
  snprintf(v.lastNetwork, sizeof(v.lastNetwork), "%s", "12345678901234567890123456789012");
  m.showInfo(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), ScreenStyle{"Zo\xc3\xab \xf0\x9f\x90\xb6 the Great Dane", true}, 0);
  save(f, "info-long-names");
  // The value keeps a gap after the WI-FI label, which ends at x = 68.
  bool clear = true;
  for (int x = 69; x < 82; x++)
    for (int y = 158; y < 172; y++) clear &= f.c.at(x, y) == kSky;
  CHECK(clear);
}

TEST(setup_shows_each_step_and_counts_down_the_time_left) {
  ScreenModel m;
  ScreenStyle st;
  SetupView v = sampleSetup();
  struct Case {
    const char* name;
    SetupStep step;
    bool wrongCode, notFound, noAnswer;
    const char* network;
  } cases[] = {
      {"setup-phone", SetupStep::Phone, false, false, false, ""},
      {"setup-wrong-code", SetupStep::Phone, true, false, false, ""},
      {"setup-joining", SetupStep::Joining, false, false, false, "HomeNet"},
      {"setup-wrong-password", SetupStep::JoinFailed, false, false, false, "HomeNet"},
      {"setup-not-found", SetupStep::JoinFailed, false, true, false, "a network with a very long name"},
      {"setup-no-answer", SetupStep::JoinFailed, false, false, true, "HomeNet"},
      {"setup-checking", SetupStep::Checking, false, false, false, "HomeNet"},
      {"setup-joined", SetupStep::Joined, false, false, false, "HomeNet"},
      {"setup-paired", SetupStep::Paired, false, false, false, "HomeNet"},
  };
  Frame wrongPassword;
  Frame waiting;
  m.showSetup(v, 0);
  drawScreen(waiting.c, m.state(), st, 0);
  for (const Case& k : cases) {
    v.step = k.step;
    v.wrongCode = k.wrongCode;
    v.notFound = k.notFound;
    v.noAnswer = k.noAnswer;
    v.counting = false;  // a phone is connected: no time left on the bar
    v.msLeft = 0;
    snprintf(v.network, sizeof(v.network), "%s", k.network);
    m.showSetup(v, 0);
    Frame f;
    drawScreen(f.c, m.state(), st, 0);
    save(f, k.name);
    CHECK(sameRows(f, waiting, 0, 120));  // the code never moves
    CHECK(!sameRows(f, waiting, 120, kBarTop));
    CHECK(!sameRows(f, waiting, kBarTop, kScreenH));  // 4:59 and TIME LEFT are gone
    // A router that never answered has its own line, which fits: nothing in the screen's edge columns.
    if (std::string(k.name) == "setup-wrong-password") wrongPassword = f;
    if (k.noAnswer) {
      CHECK(differ(f, wrongPassword) > 0);
      bool clear = true;
      for (int y = 170; y < 196; y++)
        for (int x : {0, 1, 2, 3, kScreenW - 4, kScreenW - 3, kScreenW - 2, kScreenW - 1})
          clear &= f.c.at(x, y) == f.c.at(0, 160);
      CHECK(clear);
    }
  }
  // Joined a network that leads nowhere: its own line, and not the wrong password's.
  v.step = SetupStep::JoinFailed;
  v.wrongCode = v.notFound = v.noAnswer = false;
  v.noInternet = true;
  snprintf(v.network, sizeof(v.network), "%s", "HomeNet");
  m.showSetup(v, 0);
  Frame nowhere;
  drawScreen(nowhere.c, m.state(), st, 0);
  save(nowhere, "setup-no-internet");
  CHECK(differ(nowhere, wrongPassword) > 0);
  // The time left ticks down once a second, between the app's updates.
  v = sampleSetup();
  v.msLeft = 61500;
  m.showSetup(v, 1000);
  Frame a, b, c;
  CHECK_EQ(drawScreen(a.c, m.state(), st, 1000), 500u);
  CHECK_EQ(drawScreen(b.c, m.state(), st, 1400), 100u);
  CHECK(differ(a, b) == 0);
  drawScreen(c.c, m.state(), st, 1500);
  CHECK(differ(a, c) > 0);
  CHECK(sameRows(a, c, 0, kBarTop));
  // Paired: no clock, and nothing animates.
  v.step = SetupStep::Paired;
  m.showSetup(v, 2000);
  CHECK_EQ(drawScreen(a.c, m.state(), st, 2000), kNever);
}

TEST(power_off_goes_black) {
  ScreenModel m;
  m.showIdle(sampleIdle(), 0);
  m.showPowerOff(10);
  Frame f;
  CHECK_EQ(drawScreen(f.c, m.state(), ScreenStyle{}, 10), kNever);
  CHECK(f.c.at(120, 140) == 0);
}
