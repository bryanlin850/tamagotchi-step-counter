// Waymond's screens, drawn with the sample numbers of mock/cat-screens.html's strip (the art
// thread's mock, which they follow pixel for pixel), and an unhatched egg's.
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

constexpr uint16_t kCatSky = rgb565(0xc0e4f8), kCatPanel = rgb565(0xa0d4f0), kCatInk = rgb565(0x181830),
                   kCatLeaf = rgb565(0x288c48),
                   kCatSun = rgb565(0xa84000), kCatPink = rgb565(0xb82858),
                   kKibble = rgb565(0xf8a830);
// The dog's night: none of it may show on the cat's screens.
constexpr uint16_t kDogColours[] = {rgb565(0x101430), rgb565(0x0c1026), rgb565(0x1a2150), rgb565(0xf8dc88),
                                    rgb565(0x60c8d8), rgb565(0xc0ecd0)};

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
  int count(uint16_t colour) const {
    int n = 0;
    for (uint16_t p : px) n += p == colour;
    return n;
  }
};

// As test_screens.cpp: with LUNA_SCREENS_DIR set, every screen is also written there as a .ppm.
void save(const Frame& f, const std::string& name) {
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

constexpr float kStepM = 0.72f;  // the mock's step length

ScreenStyle catStyle() {
  ScreenStyle st{"Waymond", false};
  st.pet = Pet::Cat;
  return st;
}

IdleView catIdle(uint32_t steps, int hour, int minute, Mood mood) {
  IdleView v{};
  v.batteryPct = 64;
  v.sinceLastWalkS = UINT32_MAX;
  v.clockValid = true;
  v.localTimeS = hour * 3600 + minute * 60;
  v.stepsToday = steps;
  v.stepGoal = 10000;
  v.todayM = steps * kStepM;
  v.mood = mood;
  // His mood bar, in the middle of his mood's quarter of it (full with the goal met).
  v.moodBlocks = mood == Mood::Sleeping ? 0 : steps >= 10000 ? 16 : mood == Mood::Happy ? 14 : mood == Mood::Content ? 11
                 : mood == Mood::Restless ? 7 : 3;
  // A 4-day streak, today's in it once the goal is met.
  v.streak = steps >= 10000 ? 5 : 4;
  v.streakAtRisk = steps < 10000 && hour >= 19;
  return v;
}

// The mock's week: six days ago ... yesterday, then today's 6,240 (a Thursday).
StatsView catWeek() {
  StatsView v{};
  const uint32_t steps[] = {11240, 6420, 10380, 12110, 4870, 10050, 6240};
  for (int i = 0; i < 7; i++) {
    v.daySteps[i] = steps[i];
    v.dayGoal[i] = 10000;
  }
  v.weekday = 4;
  v.streak = 1;
  v.totalSteps = 1204330 + 6240;
  v.daysMet = 142;
  v.daysCounted = 151;
  v.bestStreak = 21;
  v.totalM = v.totalSteps * kStepM;
  return v;
}

Frame draw(const ScreenModel& m, uint32_t t = 0, ScreenStyle st = catStyle()) {
  Frame f;
  drawScreen(f.c, m.state(), st, t);
  return f;
}

bool anyDogColour(const Frame& f) {
  for (uint16_t c : kDogColours)
    if (f.count(c)) return true;
  return false;
}

// An unhatched egg floats in Luna's night (her moon and stars) with no grass under it, and no pet.
bool eggInTheStars(const Frame& f) {
  constexpr uint16_t kGrass[] = {rgb565(0x183838), rgb565(0x285848), rgb565(0x487858)};
  for (uint16_t c : kGrass)
    if (f.count(c)) return false;
  int moon = 0;  // her moon's yellow, in the sky's top left
  for (int y = 24; y < 100; y++)
    for (int x = 0; x < 80; x++) {
      const uint16_t p = f.px[y * kScreenW + x];
      moon += (p >> 11) >= 26 && ((p >> 5) & 63) >= 44 && (p & 31) <= 18;
    }
  return moon > 100 && f.count(rgb565(0x60c8d8)) == 0 && f.count(rgb565(0xc0ecd0)) == 0 &&
         f.count(rgb565(0xf8f8f8)) > 0 && f.count(rgb565(0x3868d0)) > 0;  // the white egg and its blue zigzag
}

}  // namespace

TEST(the_cats_screens_match_the_mocks_strip) {
  struct Case {
    const char* name;
    std::function<void(ScreenModel&)> show;
  } cases[] = {
      {"content", [](ScreenModel& m) { m.showIdle(catIdle(6240, 14, 10, Mood::Content), 0); }},
      {"streak-at-risk", [](ScreenModel& m) { m.showIdle(catIdle(6240, 19, 40, Mood::Content), 0); }},
      {"streak-long",
       [](ScreenModel& m) {
         IdleView v = catIdle(10480, 20, 30, Mood::Happy);
         v.streak = 365;
         m.showIdle(v, 0);
       }},
      {"hungry", [](ScreenModel& m) { m.showIdle(catIdle(2800, 16, 0, Mood::Restless), 0); }},
      {"sad", [](ScreenModel& m) { m.showIdle(catIdle(1200, 18, 0, Mood::Sad), 0); }},
      {"asleep", [](ScreenModel& m) { m.showIdle(catIdle(820, 23, 40, Mood::Sleeping), 0); }},
      {"walking",
       [](ScreenModel& m) {
         IdleView v = catIdle(7412, 17, 25, Mood::Content);
         v.moving = true;
         m.showIdle(v, 0);
       }},
      {"fed",
       [](ScreenModel& m) {
         IdleView v = catIdle(10012, 18, 5, Mood::Happy);
         v.fed = true;
         v.streak = 2;
         v.fedAtS = v.localTimeS;
         m.showIdle(v, 0);
       }},
      {"fed-idle", [](ScreenModel& m) { m.showIdle(catIdle(10480, 20, 30, Mood::Happy), 0); }},
      {"petted",
       [](ScreenModel& m) {
         m.showIdle(catIdle(6240, 14, 10, Mood::Content), 0);
         m.keyPressed(Key::Pet, 0);
       }},
      {"stats", [](ScreenModel& m) { m.showStats(catWeek(), 0); }},
      {"all-time",
       [](ScreenModel& m) {
         StatsView v = catWeek();
         v.allTimePage = true;
         m.showStats(v, 0);
       }},
      {"info",
       [](ScreenModel& m) {
         InfoView v{"dogtama-4b8c", "1.1.0", 64, SyncOutcome::Ok, 12 * 60, 0, 1, "Home Wi-Fi"};
         m.showInfo(v, 0);
       }},
      {"setup",
       [](ScreenModel& m) {
         SetupView v{};
         snprintf(v.code, sizeof(v.code), "K7MX4Q");
         snprintf(v.radioName, sizeof(v.radioName), "EGG-4B8C");
         v.step = SetupStep::Waiting;
         v.counting = true;
         v.msLeft = 4 * 60000 + 59000;
         m.showSetup(v, 0);
       }},
      {"off", [](ScreenModel& m) { m.showSwitchingOff(0); }},
      {"charge-me",
       [](ScreenModel& m) {
         IdleView v = catIdle(6240, 14, 10, Mood::Content);
         v.batteryPct = 12;
         m.showIdle(v, 0);
       }},
      {"charging",
       [](ScreenModel& m) {
         IdleView v = catIdle(6240, 14, 10, Mood::Content);
         v.batteryPct = 12;
         v.charging = true;
         m.showIdle(v, 0);
       }},
  };
  for (const Case& k : cases) {
    ScreenModel m;
    k.show(m);
    ScreenState s = m.state();
    s.pressed = Key::None;  // the strip shows no key's flash
    Frame f;
    drawScreen(f.c, s, catStyle(), 0);
    int untouched = f.count(0x1234);
    if (untouched) fprintf(stderr, "  %s: %d pixels left undrawn\n", k.name, untouched);
    CHECK_EQ(untouched, 0);
    if (anyDogColour(f)) fprintf(stderr, "  %s: a colour of the dog's\n", k.name);
    CHECK(!anyDogColour(f));
    save(f, std::string("cat-") + k.name);
  }
}

// Bryan, 11 November 2026: the cat trots as fast as whoever carries him, as the dog walks, on the
// same stretched scale (12 November): 100 steps a minute or fewer play his drawing at its own 100 ms
// a frame, 130 or more at 2x (a frame every 50 ms; his top is higher than the dog's 1.6x, his frames
// coming half as often), in a straight line between. The wall under him runs on the same clock, a
// pixel a frame.
TEST(the_trotting_cat_keeps_step_with_his_owner) {
  // His clip's ms in a real second, with the app refreshing the screen once a second as it does.
  auto clipMsPerS = [](uint32_t stepMs) {
    ScreenModel m;
    IdleView v = catIdle(7412, 17, 25, Mood::Content);
    v.moving = true;
    v.stepMs = stepMs;
    m.showIdle(v, 0);
    v.refresh = true;
    for (uint32_t t = 1000; t <= 10000; t += 1000) m.showIdle(v, t);
    return walkClock(m.state(), 11000) - walkClock(m.state(), 10000);
  };
  CHECK_EQ(clipMsPerS(0), 1000u);     // the pace not known yet: his drawing's own 100 ms a frame
  CHECK_EQ(clipMsPerS(600), 1000u);   // 100 a minute, a stroll: that speed
  CHECK_EQ(clipMsPerS(800), 1000u);   // slower stays there
  CHECK_EQ(clipMsPerS(2000), 1000u);
  CHECK_EQ(clipMsPerS(500), 1666u);   // 120, Bryan's usual: 1.67x
  CHECK_EQ(clipMsPerS(460), 2000u);   // 130, brisk: 2x, the top
  CHECK_EQ(clipMsPerS(320), 2000u);   // quicker stays there

  // At 130 a minute the screen redraws 20 times a second, once for each of his frames, the wall
  // moving a pixel with each.
  ScreenModel m;
  IdleView v = catIdle(7412, 17, 25, Mood::Content);
  v.moving = true;
  v.stepMs = 460;
  m.showIdle(v, 0);
  Frame a, b, c;
  uint32_t t = 200;
  t += drawScreen(a.c, m.state(), catStyle(), t);  // to the start of his next frame
  uint32_t start = t;
  drawScreen(a.c, m.state(), catStyle(), t);
  for (int i = 0; i < 16; i++) {
    uint32_t wait = drawScreen(b.c, m.state(), catStyle(), t);
    CHECK_EQ(wait, 50u);
    t += wait;
    if (i == 0) {
      // A frame on: the bricks moved a pixel left (a row of them just under his paws).
      int moved = 0, same = 0;
      drawScreen(c.c, m.state(), catStyle(), t);
      for (int x = 0; x < kScreenW - 1; x++) {
        moved += c.c.at(x, 177) == b.c.at(x + 1, 177);
        same += c.c.at(x, 177) == b.c.at(x, 177);
      }
      CHECK(moved == kScreenW - 1 && same < kScreenW - 1);
    }
  }
  CHECK_EQ(t - start, 800u);  // his 16 frames

  // Once he's trotting, the screen's refreshes (a new count each second) don't start him over.
  ScreenModel n;
  n.showIdle(v, 0);
  v.refresh = true;
  n.showIdle(v, 1000);
  CHECK_EQ(walkClock(n.state(), 1000), 2000u);
  v.refresh = false;  // nor does the idle screen shown afresh (the app's render)
  n.showIdle(v, 2000);
  CHECK_EQ(walkClock(n.state(), 2000), 4000u);
  v.moving = false;  // he stops; set off again, he starts from his first frame
  n.showIdle(v, 3000);
  v.moving = true;
  n.showIdle(v, 4000);
  CHECK_EQ(walkClock(n.state(), 4000), 0u);
}

TEST(the_bowl_fills_with_the_days_steps) {
  auto kibbleAt = [](uint32_t steps) {
    ScreenModel m;
    m.showIdle(catIdle(steps, 14, 10, Mood::Content), 0);
    return draw(m).count(kKibble);
  };
  CHECK_EQ(kibbleAt(0), 0);
  CHECK(kibbleAt(1250) > 0);  // an eighth: the first row
  CHECK(kibbleAt(5000) > kibbleAt(2500));
  CHECK(kibbleAt(10000) > kibbleAt(9000));  // heaped
  CHECK_EQ(kibbleAt(10000), kibbleAt(25000));
}

// His streak's flame, left of its number: lit all day, with a "!" on it from the nudge hour while today
// is not kept yet.
int streakIconPixels(const Frame& f, uint16_t colour) {
  int n = 0;
  for (int y = 16; y < 46; y++)
    for (int x = 180; x < 203; x++) n += f.c.at(x, y) == colour;
  return n;
}

TEST(the_streak_flame_is_always_lit_and_warns_from_the_nudge_hour) {
  const uint16_t flame = rgb565(0xf88830), alert = rgb565(0xe83040);
  ScreenModel m;
  m.showIdle(catIdle(6240, 14, 10, Mood::Content), 0);
  Frame afternoon = draw(m);
  CHECK(streakIconPixels(afternoon, flame) > 20);
  CHECK_EQ(streakIconPixels(afternoon, alert), 0);
  m.showIdle(catIdle(6240, 19, 40, Mood::Content), 0);
  Frame evening = draw(m);
  CHECK(streakIconPixels(evening, flame) > 20);
  CHECK(streakIconPixels(evening, alert) > 20);
  m.showIdle(catIdle(10480, 20, 30, Mood::Happy), 0);
  CHECK_EQ(streakIconPixels(draw(m), alert), 0);
}

// FED! in sun orange, where the keys are otherwise.
bool fedInTheBar(const Frame& f) {
  int n = 0;
  for (int y = 214; y < 237; y++)
    for (int x = 16; x < 90; x++) n += f.c.at(x, y) == kCatSun;
  return n > 100;
}

TEST(fed_shows_for_seven_seconds_in_the_bar_then_idle) {
  ScreenModel m;
  IdleView v = catIdle(10012, 18, 5, Mood::Happy);
  v.fed = true;
  v.streak = 3;
  m.showIdle(v, 1000);
  CHECK(fedInTheBar(draw(m, 1000)));
  // A refresh with new numbers keeps it; it ends at 7 s.
  v.fed = false;
  v.refresh = true;
  m.showIdle(v, 2000);
  CHECK(m.state().fed);
  CHECK(fedInTheBar(draw(m, 1000 + kFedShowMs - 1)));
  CHECK(!fedInTheBar(draw(m, 1000 + kFedShowMs)));
  // A plain idle screen (a tap on FED!) ends it at once.
  v.fed = true;
  v.refresh = false;
  m.showIdle(v, 3000);
  v.fed = false;
  m.showIdle(v, 3100);
  CHECK(!m.state().fed);
}

// The mood bar: 16 blocks of 6 px, 2 px apart, from x 65 (after the heart), rows 27 to 36.
int litBlocks(const Frame& f, uint16_t colour) {
  int n = 0;
  for (int i = 0; i < 16; i++) n += f.c.at(67 - 16 + i * 8 + 3, 31) == colour;
  return n;
}

TEST(a_cats_care_blinks_its_new_block_and_says_plus_one_by_him) {
  const uint16_t kBored = rgb565(0xf8a830), kHeart = rgb565(0xe84070);
  ScreenModel m;
  IdleView v = catIdle(2800, 10, 0, Mood::Restless);
  v.moodBlocks = 8;  // 7 from his steps, and the one FEED just added
  Frame plain;
  {
    ScreenModel quiet;
    quiet.showIdle(v, 1000);
    plain = draw(quiet, 1000);
  }
  CHECK_EQ(litBlocks(plain, kBored), 8);
  v.gain = true;
  v.gainKind = CatCare::Feed;
  v.gainHearts = v.gainBlink = 1;
  m.showIdle(v, 1000);
  CHECK(m.state().petting);  // he is petted through it
  Frame off = draw(m, 1000), on = draw(m, 1000 + kGainBlinkStepMs), off2 = draw(m, 1000 + 2 * kGainBlinkStepMs);
  CHECK_EQ(litBlocks(off, kBored), 7);  // the new block arrives: off, on, off...
  CHECK_EQ(litBlocks(on, kBored), 8);
  CHECK_EQ(litBlocks(off2, kBored), 7);
  Frame solid = draw(m, 1000 + kGainBlinkMs);
  CHECK_EQ(litBlocks(solid, kBored), 8);  // ...then it stays
  // +1 and a heart in a bubble up to his left, under the bar; his steps stay on the ground line.
  auto heartsAt = [&](const Frame& f) {
    int n = 0;
    for (int y = 44; y < 76; y++)
      for (int x = 4; x < 80; x++) n += f.c.at(x, y) == kHeart;
    return n;
  };
  CHECK_EQ(heartsAt(plain), 0);
  CHECK(heartsAt(solid) > 50);
  save(off, "cat-gain-blink");
  save(solid, "cat-gain");
  // A refresh with new numbers keeps it; it is over after kGainShowMs.
  v.gain = false;
  v.refresh = true;
  m.showIdle(v, 2000);
  CHECK(heartsAt(draw(m, 1000 + kGainShowMs - 1)) > 50);
  CHECK_EQ(heartsAt(draw(m, 1000 + kGainShowMs)), 0);
}

TEST(a_care_he_already_had_today_says_plus_nothing_and_already_where_his_steps_are) {
  const uint16_t kBored = rgb565(0xf8a830);
  const CatCare kinds[] = {CatCare::Fetch, CatCare::Play, CatCare::Feed, CatCare::Clean};
  const char* names[] = {"cat-already-fetch", "cat-already-play", "cat-already-feed", "cat-already-clean"};
  IdleView v = catIdle(2800, 10, 0, Mood::Restless);
  ScreenModel quiet;
  quiet.showIdle(v, 1000);
  Frame plain = draw(quiet, 1000);
  for (int i = 0; i < 4; i++) {
    ScreenModel m;
    IdleView g = v;
    g.gain = true;
    g.gainKind = kinds[i];
    m.showIdle(g, 1000);
    Frame f = draw(m, 1000);
    CHECK_EQ(litBlocks(f, kBored), 7);  // nothing blinks
    int ground = 0, bubble = 0, cut = 0;
    for (int y = 178; y < 198; y++)
      for (int x = 0; x < kScreenW; x++) {
        ground += f.c.at(x, y) != plain.c.at(x, y);
        if (x < 2 || x >= kScreenW - 2) cut += f.c.at(x, y) != plain.c.at(x, y);
      }
    for (int y = 44; y < 76; y++)
      for (int x = 4; x < 80; x++) bubble += f.c.at(x, y) == kCatInk;
    CHECK(ground > 200);  // the line where his steps were
    CHECK_EQ(cut, 0);     // and it fits the screen
    CHECK(bubble > 50);   // +0 in its bubble
    save(f, names[i]);
    Frame after = draw(m, 1000 + kGainShowMs);
    int left = 0;
    for (int y = 178; y < 198; y++)
      for (int x = 0; x < kScreenW; x++) left += after.c.at(x, y) != plain.c.at(x, y);
    CHECK_EQ(left, 0);  // his steps again
  }
}

TEST(holding_pwr_fills_the_bar_to_switching_off_with_a_notch_at_the_sync) {
  ScreenModel m;
  m.showIdle(catIdle(6240, 14, 10, Mood::Content), 0);
  m.showOffHold(1, 1000);
  Frame early = draw(m, 1500);  // half a second: a fifth of the way less a bit
  CHECK(early.c.at(10, kBarTop) == kCatSun);
  CHECK(early.c.at(48, kBarTop) == kCatInk);  // the notch: let go here to sync
  CHECK(early.c.at(100, kBarTop) != kCatSun);
  // Past the second, the touch bar says what letting go does; from 2 s, what holding on does.
  auto barHas = [](const Frame& f, uint16_t colour) {
    for (int y = kBarTop + 2; y < kScreenH; y++)
      for (int x = 0; x < kScreenW; x++)
        if (f.c.at(x, y) == colour) return true;
    return false;
  };
  CHECK(barHas(early, kCatLeaf) && barHas(early, kCatPink));  // STATS and PET still
  Frame letGo = draw(m, 2300);
  CHECK(barHas(letGo, kCatLeaf) && !barHas(letGo, kCatPink));  // LET GO TO SYNC
  Frame late = draw(m, 4000);
  CHECK(!barHas(late, kCatLeaf) && barHas(late, kCatPink));  // KEEP HOLDING TO SWITCH OFF
  CHECK(!anyDogColour(letGo) && !anyDogColour(late));
  save(letGo, "cat-pwr-let-go");
  save(late, "cat-pwr-keep-holding");
  CHECK(late.c.at(130, kBarTop) == kCatSun);
  m.showOffHold(0, 4000);
  CHECK(draw(m, 4000).c.at(10, kBarTop) != kCatSun);
  // Switching off: his steps saved, then dark once it has said so.
  m.showSwitchingOff(5000);
  Frame off = draw(m, 5000);
  CHECK(off.count(kCatPanel) > 0);
  CHECK_EQ(drawScreen(off.c, m.state(), catStyle(), 5000 + kSwitchingOffMs), kNever);
  CHECK(off.c.at(120, 140) == 0);
}

// Under 15 % off the charger he says CHARGE ME! in a small bubble up to his left, under the mood
// bar: the steps keep the ground line and the mood bar stays.
TEST(a_low_battery_puts_charge_me_by_his_head_and_keeps_the_steps_and_mood) {
  constexpr uint16_t kCream = rgb565(0xf8f8e8), kMoodContent = rgb565(0x88d878);
  auto bubble = [](const Frame& f, int top = 44) {  // cream where the sky is, up to his left
    int n = 0;
    for (int y = top; y < top + 38; y++)
      for (int x = 6; x < 80; x++) n += f.c.at(x, y) == kCream;
    return n;
  };
  ScreenModel m;
  IdleView v = catIdle(6240, 14, 10, Mood::Content);
  m.showIdle(v, 0);
  Frame fine = draw(m);
  v.batteryPct = 15;
  v.chargeMe = true;
  m.showIdle(v, 0);
  Frame low = draw(m);
  save(low, "cat-charge-me");
  CHECK_EQ(bubble(fine), 0);
  CHECK(bubble(low) > 300);
  CHECK(low.count(kKibble) > 0);  // the bowl and the day's steps
  CHECK_EQ(low.count(kMoodContent), fine.count(kMoodContent));
  // A sync takes the ground line as ever; the bubble stays.
  m.showSyncing();
  Frame sync = draw(m, 100);
  CHECK_EQ(sync.count(kKibble), 0);
  CHECK(bubble(sync) > 300);
  // Under UPDATE READY it sits lower, clear of the banner.
  v.update = UpdateNotice::Banner;
  m.showIdle(v, 0);
  Frame upd = draw(m);
  CHECK(bubble(upd, kBannerBottom + 2) > 300);
  CHECK(upd.count(kKibble) > 0);
  // Back over 15 %: gone.
  v.update = UpdateNotice::None;
  v.batteryPct = 18;
  v.chargeMe = false;
  m.showIdle(v, 0);
  CHECK_EQ(bubble(draw(m)), 0);
}

// A game with a treasure: +1 and the toy's tile with -1 and what is left, and "YARN USED, 3 LEFT"
// on the ground line; one kept says KEPT and ALREADY PLAYED TODAY.
TEST(a_cats_game_shows_the_toy_it_used_on_the_home_screen) {
  const uint16_t kHeart = rgb565(0xe84070);
  ScreenModel m;
  IdleView v = catIdle(2800, 10, 0, Mood::Restless);
  v.moodBlocks = 9;
  v.gain = true;
  v.gainKind = CatCare::Play;
  v.gainHearts = v.gainBlink = 1;
  v.gainToy = Toy{static_cast<int8_t>(itemIndex(Pet::Cat, "yarn_ball")), false};
  v.gainLeft = 3;
  m.showIdle(v, 1000);
  Frame used = draw(m, 1000 + kGainBlinkMs);
  int hearts = 0;
  for (int y = 40; y < 120; y++)
    for (int x = 0; x < 120; x++) hearts += used.c.at(x, y) == kHeart;
  CHECK(hearts > 50);
  save(used, "cat-gain-toy");
  v.gainToy = Toy{static_cast<int8_t>(itemIndex(Pet::Cat, "fish")), true};
  v.gainHearts = v.gainBlink = 2;
  v.gainLeft = 0;
  v.moodBlocks = 11;
  m.showIdle(v, 20000);
  save(draw(m, 20000 + kGainBlinkMs), "cat-gain-toy-gold");
  v.gainHearts = v.gainBlink = 0;
  v.gainToy = Toy{static_cast<int8_t>(itemIndex(Pet::Cat, "yarn_ball")), false};
  v.gainLeft = 3;
  m.showIdle(v, 40000);
  save(draw(m, 40000 + kGainBlinkMs), "cat-gain-toy-kept");
}

TEST(his_plus_one_has_charge_mes_place_for_its_moment) {
  constexpr uint16_t kCream = rgb565(0xf8f8e8), kHeart = rgb565(0xe84070);
  auto in = [](const Frame& f, uint16_t colour) {  // up to his left, under the bar
    int n = 0;
    for (int y = 44; y < 82; y++)
      for (int x = 6; x < 80; x++) n += f.c.at(x, y) == colour;
    return n;
  };
  ScreenModel m;
  IdleView v = catIdle(2800, 10, 0, Mood::Restless);
  v.batteryPct = 12;
  v.chargeMe = true;
  v.gain = true;
  v.gainKind = CatCare::Feed;
  v.gainHearts = 1;
  m.showIdle(v, 1000);
  Frame gain = draw(m, 1000 + kGainBlinkMs);
  CHECK(in(gain, kHeart) > 50);  // +1 and the heart, not CHARGE ME!
  v.gain = false;
  v.refresh = true;
  m.showIdle(v, 2000);
  Frame after = draw(m, 1000 + kGainShowMs);
  CHECK_EQ(in(after, kHeart), 0);
  CHECK(in(after, kCream) > 300);  // then CHARGE ME! is back
}

TEST(on_the_charger_the_ground_line_keeps_the_steps) {
  ScreenModel m;
  IdleView v = catIdle(6240, 14, 10, Mood::Content);
  v.batteryPct = 80;
  m.showIdle(v, 0);
  Frame full = draw(m);
  v.batteryPct = 12;  // low, but on the charger: no CHARGE ME!
  v.chargeMe = true;
  v.charging = true;
  m.showIdle(v, 0);
  Frame f = draw(m);
  CHECK_EQ(f.count(kCatPink), full.count(kCatPink));  // no pink level
  for (int y = 44; y < 82; y++)  // nor CHARGE ME!
    for (int x = 6; x < 80; x++) CHECK(f.c.at(x, y) == full.c.at(x, y));
  CHECK(f.count(kKibble) > 0);                         // the day's steps
}

// A sync that worked: a white cloud with a bold blue tick (Bryan, 26 November 2026), its V a row
// above the cloud's bottom so a white row shows under it.
TEST(a_cats_sync_that_worked_shows_a_white_cloud_with_a_blue_tick) {
  constexpr uint16_t kWhite = rgb565(0xf8f8f8), kBlue = rgb565(0x3868d0);
  ScreenModel m;
  m.showIdle(catIdle(6240, 14, 10, Mood::Content), 0);
  m.showSyncing();
  m.showSyncResult(SyncResult{SyncOutcome::Ok}, 1000);
  Frame f = draw(m, 1000);
  const int kCloudTop = 180, kCloudBottom = 193;
  int left = kScreenW;  // the cloud's left edge, on its full-width rows
  for (int x = 0; x < kScreenW; x++)
    if (f.c.at(x, kCloudTop + 9) == kWhite) left = std::min(left, x);
  CHECK(left < kScreenW / 2);
  int blue = 0, lowest = -1;
  for (int y = kCloudTop - 2; y <= kCloudBottom + 2; y++)
    for (int x = left - 2; x < left + 28; x++)
      if (f.c.at(x, y) == kBlue) blue++, lowest = std::max(lowest, y);
  CHECK_EQ(blue, 42);  // 14 rows of a 3-pixel stroke, with the V's shared row
  CHECK_EQ(lowest, kCloudBottom - 1);
  for (int x = left + 10; x < left + 13; x++) {
    CHECK(f.c.at(x, kCloudBottom - 1) == kBlue);   // the V's point
    CHECK(f.c.at(x, kCloudBottom) == kWhite);      // and white under it
  }
  save(f, "cat-synced");
}

TEST(an_unhatched_egg_shows_neither_pet) {
  ScreenModel m;
  ScreenStyle st{"", false};
  st.pet = Pet::Unset;
  IdleView v{};
  v.batteryPct = 80;
  v.localTimeS = -1;
  m.showIdle(v, 0);
  Frame idle = draw(m, 0, st);
  CHECK_EQ(idle.count(0x1234), 0);
  CHECK(eggInTheStars(idle));
  CHECK_EQ(idle.count(kCatSky), 0);
  save(idle, "egg-idle");
  StatsView week{};
  week.weekday = -1;
  m.showStats(week, 0);
  Frame stats = draw(m, 0, st);
  CHECK_EQ(stats.count(0x1234), 0);
  save(stats, "egg-stats");
  m.showInfo(InfoView{"dogtama-4b8c", "1.1.0", 80, SyncOutcome::Never, UINT32_MAX, 0, 0, ""}, 0);
  save(draw(m, 0, st), "egg-info");
  m.showSwitchingOff(0);
  Frame off = draw(m, 0, st);
  CHECK_EQ(off.count(0x1234), 0);
  CHECK(eggInTheStars(off));
  CHECK_EQ(off.count(kCatSky), 0);
  save(off, "egg-switching-off");
}

TEST(an_unpaired_egg_asks_to_be_shaken_rocks_and_cracks) {
  ScreenModel m;
  ScreenStyle st{"", false};
  st.pet = Pet::Unset;
  IdleView v{};
  v.batteryPct = 80;
  v.clockValid = true;
  v.localTimeS = 9 * 3600 + 41 * 60;
  v.unhatched = true;
  m.showIdle(v, 0);
  Frame still = draw(m, 0, st);
  CHECK_EQ(still.count(0x1234), 0);
  CHECK(eggInTheStars(still));
  save(still, "egg-shake-to-hatch");
  // A third of the way: one crack, and the egg rocks for a moment.
  v.hatch = 40;
  m.showIdle(v, 1000);
  Frame rocking = draw(m, 1000, st), settled = draw(m, 1000 + ScreenModel::kHatchRockMs, st);
  CHECK(rocking.px != settled.px);
  save(rocking, "egg-hatch-rocking");
  save(settled, "egg-hatch-one-crack");
  // The same count again (a refresh): no new rock.
  Frame before = draw(m, 2000, st);
  m.showIdle(v, 2000);
  CHECK(draw(m, 2000, st).px == before.px);
  v.hatch = 80;
  m.showIdle(v, 3000);
  Frame two = draw(m, 3000 + ScreenModel::kHatchRockMs, st);
  CHECK(two.px != settled.px);
  const uint16_t crackInk = rgb565(0x3868d0);  // the egg's blue
  CHECK(two.count(crackInk) > settled.count(crackInk));  // a second crack
  save(two, "egg-hatch-two-cracks");
  // INFO without the PAIR box, and BACK alone.
  InfoView info{"dogtama-4b8c", "1.1.0", 80, SyncOutcome::Never, UINT32_MAX, 0, 0, ""};
  info.pair = false;
  m.showInfo(info, 0);
  Frame noPair = draw(m, 0, st);
  info.pair = true;
  m.showInfo(info, 0);
  Frame withPair = draw(m, 0, st);
  CHECK(noPair.px != withPair.px);
  save(noPair, "egg-info-unhatched");
}

TEST(a_cat_whose_look_is_on_its_way_shows_the_egg_hatching) {
  ScreenModel m;
  IdleView v{};
  v.batteryPct = 80;
  v.clockValid = true;
  v.localTimeS = 9 * 3600 + 41 * 60;
  v.stepGoal = 10000;
  v.mood = Mood::Content;
  m.showIdle(v, 0);
  Frame cat = draw(m);
  v.catHatching = true;
  v.catPct = -1;
  m.showIdle(v, 0);
  Frame waiting = draw(m);
  CHECK(waiting.px != cat.px);
  CHECK(waiting.count(kKibble) == 0);  // HATCHING where the bowl and the steps were
  save(waiting, "cat-hatching-waiting");
  v.catPct = 50;
  m.showIdle(v, 0);
  Frame half = draw(m);
  const uint16_t ink = rgb565(0x3868d0);  // the egg's blue
  CHECK(waiting.count(rgb565(0xf8f8f8)) > 0);  // the white egg, not Waymond
  CHECK(half.count(ink) > waiting.count(ink));  // a crack
  save(half, "cat-hatching-half");
  v.catPct = 90;
  m.showIdle(v, 0);
  Frame most = draw(m);
  CHECK(most.count(ink) > half.count(ink));  // two
  save(most, "cat-hatching-most");
}
