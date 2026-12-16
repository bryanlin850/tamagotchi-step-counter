// The standalone egg end to end: shaken until it hatches, his look chosen (rerolls and the bow tie),
// the owner's settings, the hatching, then a day with him; RESET EGG, and switching on again partway.
// The painter runs here too, so the cat on these screens is one it drew.
//
// Set LUNA_SCREENS_DIR to also write each screen the walk-through stops on there as a .ppm.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "../catwalk_egg/src/art/cat_rig_data.h"
#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/cat_pack.h"
#include "../catwalk_egg/src/core/cat_roller.h"
#include "../catwalk_egg/src/core/cat_studio.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/screens.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

// The fake Ui, and the real screens' model beside it, so a test can look at the picture too.
class ShotUi : public fake::Ui {
 public:
  explicit ShotUi(fake::FakeTime& t) : t_(t) {}
  void showIdle(const IdleView& v) override {
    fake::Ui::showIdle(v);
    model.showIdle(v, t_.ms);
  }
  void showStats(const StatsView& v) override {
    fake::Ui::showStats(v);
    model.showStats(v, t_.ms);
  }
  void showInfo(const InfoView& v) override {
    fake::Ui::showInfo(v);
    model.showInfo(v, t_.ms);
  }
  void showSetup(const SetupView& v) override {
    fake::Ui::showSetup(v);
    model.showSetup(v, t_.ms);
  }
  void showMenu(const MenuView& v) override {
    fake::Ui::showMenu(v);
    model.showMenu(v, t_.ms);
  }
  void showCare(const CareView& v) override {
    fake::Ui::showCare(v);
    model.showCare(v, t_.ms);
  }
  void showSwitchingOff() override {
    fake::Ui::showSwitchingOff();
    model.showSwitchingOff(t_.ms);
  }
  void showOffHold(uint32_t heldMs) override {
    fake::Ui::showOffHold(heldMs);
    model.showOffHold(heldMs, t_.ms);
  }
  void setStyle(const ScreenStyle& st) override {
    fake::Ui::setStyle(st);
    shotStyle = st;
  }
  void keyPressed(Key k) override {
    fake::Ui::keyPressed(k);
    model.keyPressed(k, t_.ms);
  }

  // The screen as it is now: its pixels, and written to LUNA_SCREENS_DIR as <name>.ppm.
  std::vector<uint16_t> shot(const char* name, uint32_t laterMs = 400) {
    std::vector<uint16_t> px(kScreenW * kScreenH, 0);
    Canvas c(px.data());
    drawScreen(c, model.state(), shotStyle, t_.ms + laterMs);  // past the key's flash
    const char* dir = getenv("LUNA_SCREENS_DIR");
    if (!dir || !name) return px;
    std::string path = std::string(dir) + "/" + name + ".ppm";
    FILE* out = fopen(path.c_str(), "wb");
    if (!out) return px;
    fprintf(out, "P6\n%d %d\n255\n", kScreenW, kScreenH);
    for (uint16_t p : px) {
      int r = p >> 11 & 31, g = p >> 5 & 63, b = p & 31;
      unsigned char rgb[3] = {static_cast<unsigned char>(r << 3 | r >> 2), static_cast<unsigned char>(g << 2 | g >> 4),
                              static_cast<unsigned char>(b << 3 | b >> 2)};
      fwrite(rgb, 1, 3, out);
    }
    fclose(out);
    return px;
  }

  ScreenModel model;
  ScreenStyle shotStyle;

 private:
  fake::FakeTime& t_;
};

constexpr uint32_t kBuildTime = 1793000000;  // 2026-10-26

// One egg, with the board's parts faked and the painter real. `storage` can come from an egg before,
// as one switched off and on again.
struct Egg {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage& storage;
  fake::Board board;
  ShotUi ui{t};
  CatStudio studio{cat_rig, cat_rig_len};
  App app{AppDeps{clock, steps, storage, board, ui, studio}, Identity{"1.0.0", kBuildTime}};

  explicit Egg(fake::Storage& s, bool clockSet = true) : storage(s) {
    clock.isValid = clockSet;
    app.begin(t.ms, false);
  }

  void tick(uint32_t ms = 20, Inputs in = {false, false, {}}) {
    t.advance(ms);
    app.update(t.ms, in);
  }
  void tap(int x, int y) {
    Inputs in{false, false, {}};
    in.touch.down = true;
    in.touch.x = static_cast<int16_t>(x);
    in.touch.y = static_cast<int16_t>(y);
    tick(20, in);
    tick(100);
  }
  // A full debounced short press, including release.
  void press(bool power) {
    Inputs in{!power, power, {}};
    tick(10, in);
    tick(Button::kDebounceMs, in);
    tick(10);
    tick(Button::kDebounceMs);
  }
  // The painter's task, run until it has nothing left to draw, then the app's loop to show it.
  void paint() {
    while (studio.work()) {
    }
    tick(App::kSetupRefreshMs);
  }
  // Shaken as hard as FEED wants: the egg hatches into MEET YOUR CAT.
  void shake() {
    tick();
    steps.shakeCount = App::kHatchJolts;
    tick(App::kShakePollMs);
  }
  Mode mode() const { return app.mode(); }
};

// The keys' places on the touch bar (ui.h).
constexpr int kLeftX = 60, kRightX = 180, kBarY = 240;

// From a new egg to his first day: every page of hatching, with the owner's picks.
void hatch(Egg& e, int bow = 7) {
  e.shake();
  e.paint();
  e.tap(kRightX, kBarY);  // KEEP
  e.tap(kRightX, kBarY);  // ARE YOU SURE? KEEP
  const int cellW = kBowAreaW / kBowCols, cellH = (kScreenH - kBarTop) / kBowRows;
  e.tap(bow % kBowCols * cellW + cellW / 2, kBarTop + bow / kBowCols * cellH + cellH / 2);
  e.tap(220, kBarY);      // NEXT: DAILY GOAL
  e.tap(kRightX, kBarY);  // NEXT: REMINDERS
  e.tap(kRightX, kBarY);  // NEXT: HEIGHT
  e.tap(kRightX, kBarY);  // NEXT: DATE
  e.tap(kRightX, kBarY);  // NEXT: TIME
  e.tap(kRightX, kBarY);  // NEXT: HATCHING
  e.paint();
  for (int i = 0; i < 60 && e.mode() == Mode::Hatching; i++) e.tick(100);
}

}  // namespace

TEST(a_new_egg_waits_to_be_shaken_and_switches_off_when_left) {
  fake::Storage s;
  Egg e(s);
  e.tick();
  CHECK(e.mode() == Mode::Idle);
  CHECK(e.ui.idle.unhatched);
  CHECK(e.ui.style.pet == Pet::Unset);
  CHECK(!e.app.counting());
  e.ui.shot("01-egg");
  for (int i = 0; i < 160; i++) e.tick(1000);  // dark after 30 s, off 2 min after that
  CHECK(e.board.poweredOff);
}

TEST(shaking_the_egg_brings_a_random_cat_to_meet) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK_EQ(e.ui.setup.rerollsLeft, kRerolls);
  CHECK(s.hatch.stage == HatchSave::Choosing);
  CHECK(std::find(e.board.beeps.begin(), e.board.beeps.end(), Beep::Hatched) != e.board.beeps.end());
  CHECK_EQ(static_cast<int>(e.ui.setup.cat.frame_count), 0);  // not drawn yet: the cracked egg shows
  e.ui.shot("02-meet-drawing");
  for (int i = 0; i < 3; i++) e.studio.work();  // three frames drawn of his idle clip
  e.tick(App::kSetupRefreshMs);
  CHECK_EQ(static_cast<int>(e.ui.setup.cat.frame_count), 1);  // he stands still until it is all drawn
  e.paint();
  CHECK(e.ui.setup.cat.frame_count > 1);  // then plays it
  CHECK(e.studio.previewDone());
  e.ui.shot("03-meet");
}

TEST(a_reroll_asks_first_and_brings_a_different_cat) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  const cp_cat first = s.hatch.cat;
  e.tap(kLeftX, kBarY);  // REROLL
  CHECK(e.ui.setup.page == SetupPage::AskReroll);
  e.ui.shot("04-ask-reroll");
  e.tap(kLeftX, kBarY);  // BACK: nothing changes
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK_EQ(e.ui.setup.rerollsLeft, kRerolls);
  CHECK(memcmp(&first, &s.hatch.cat, sizeof(first)) == 0);
  e.tap(kLeftX, kBarY);
  e.tap(kRightX, kBarY);  // YES
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK_EQ(e.ui.setup.rerollsLeft, kRerolls - 1);
  CHECK_EQ(static_cast<int>(s.hatch.rerollsLeft), kRerolls - 1);
  CHECK(memcmp(&first, &s.hatch.cat, sizeof(first)) != 0);
  e.paint();
  CHECK(e.ui.setup.cat.frame_count > 0);
}

TEST(the_rerolls_run_out) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  for (int i = 0; i < kRerolls; i++) {
    e.tap(kLeftX, kBarY);
    e.tap(kRightX, kBarY);
  }
  CHECK_EQ(e.ui.setup.rerollsLeft, 0);
  e.paint();
  e.ui.shot("05-meet-no-rerolls");
  e.board.beeps.clear();
  e.tap(kLeftX, kBarY);  // REROLL with none left: no question, an error beep
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK(!e.board.beeps.empty() && e.board.beeps.back() == Beep::Error);
}

TEST(keeping_him_asks_first_then_the_bow_tie_shows_at_once) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  e.tap(kRightX, kBarY);  // KEEP
  CHECK(e.ui.setup.page == SetupPage::AskKeep);
  e.ui.shot("06-ask-keep");
  e.tap(kRightX, kBarY);  // YES
  CHECK(e.ui.setup.page == SetupPage::Bow);
  e.ui.shot("07-bow");
  const uint32_t serial = e.studio.previewSerial();
  const int cellW = kBowAreaW / kBowCols, cellH = (kScreenH - kBarTop) / kBowRows;
  const int pick = s.hatch.bow == 2 ? 3 : 2;
  e.tap(pick * cellW + cellW / 2, kBarTop + cellH / 2);
  CHECK_EQ(static_cast<int>(s.hatch.bow), pick);
  CHECK_EQ(e.ui.setup.bow, pick);
  CHECK(e.studio.previewSerial() != serial);  // recoloured, not drawn again
  CHECK(e.studio.previewDone());
  e.tick(App::kSetupRefreshMs);
  e.ui.shot("08-bow-picked");
}

TEST(the_owners_settings_come_after_the_bow_tie) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  e.tap(kRightX, kBarY);
  e.tap(kRightX, kBarY);
  e.tap(220, kBarY);  // NEXT
  CHECK(e.mode() == Mode::Goal);
  CHECK(e.ui.menu.hatching);
  CHECK_EQ(e.ui.menu.stepGoal, 10000u);
  e.ui.shot("09-goal");
  e.tap(40, 170);  // -
  CHECK_EQ(e.ui.menu.stepGoal, 9000u);
  for (int i = 0; i < 10; i++) e.tap(40, 170);
  CHECK_EQ(e.ui.menu.stepGoal, 5000u);  // no lower
  for (int i = 0; i < 30; i++) e.tap(200, 170);
  CHECK_EQ(e.ui.menu.stepGoal, 30000u);  // no higher
  for (int i = 0; i < 18; i++) e.tap(40, 170);
  CHECK_EQ(e.ui.menu.stepGoal, 12000u);
  e.tap(kRightX, kBarY);  // NEXT
  CHECK(e.mode() == Mode::Reminders);
  CHECK(!e.ui.menu.on[static_cast<int>(Remind::Food)]);  // off until switched on
  CHECK(!e.ui.menu.on[static_cast<int>(Remind::Litter)]);
  e.ui.shot("10-reminders");
  e.tap(120, 20);  // the REMINDERS title is no key
  CHECK(e.mode() == Mode::Reminders);
  e.tap(120, 160);  // the litter box card
  CHECK(e.mode() == Mode::Reminder);
  CHECK(e.ui.menu.group == Remind::Litter);
  e.tap(kLeftX, kBarY);  // BACK
  CHECK(e.mode() == Mode::Reminders);
  e.tap(kRightX, kBarY);  // NEXT
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.page == SetupPage::Height);
  CHECK(!e.ui.setup.metric);
  CHECK_EQ(static_cast<int>(e.ui.setup.feet), 5);
  CHECK_EQ(static_cast<int>(e.ui.setup.inches), 5);
  e.ui.shot("11-height-ft");
  e.tap(180, 60);  // + inches
  CHECK_EQ(static_cast<int>(e.ui.setup.inches), 6);
  e.tap(60, 170);  // - feet
  CHECK_EQ(static_cast<int>(e.ui.setup.feet), 4);
  e.tap(60, 60);  // + feet
  e.tap(120, 15);  // CM
  CHECK(e.ui.setup.metric);
  CHECK_EQ(static_cast<int>(e.ui.setup.heightCm), 168);  // 5 ft 6 in
  e.ui.shot("12-height-cm");
  e.tap(60, 170);  // -10
  e.tap(180, 60);  // +1
  CHECK_EQ(static_cast<int>(e.ui.setup.heightCm), 159);
  e.tap(kRightX, kBarY);  // NEXT
  CHECK_EQ(static_cast<int>(s.config.heightCm), 159);
  CHECK(s.config.heightMetric);
  CHECK(fabsf(s.config.strideM - 0.658f) < 0.001f);
  CHECK_EQ(s.config.stepGoal, 12000u);
  CHECK(e.ui.setup.page == SetupPage::Date);
  CHECK_EQ(static_cast<int>(e.ui.setup.year), 2026);
  CHECK_EQ(static_cast<int>(e.ui.setup.month), 10);
  CHECK_EQ(static_cast<int>(e.ui.setup.day), 26);
  e.ui.shot("13-date");
  e.tap(40, 60);  // + month
  e.tap(120, 170);  // - day
  e.tap(kRightX, kBarY);
  CHECK(e.ui.setup.page == SetupPage::Time);
  e.ui.shot("14-time");
  e.tap(200, 60);  // AM / PM
  e.tap(kRightX, kBarY);  // NEXT: hatching
  CHECK(e.mode() == Mode::Hatching);
  CHECK_EQ(e.clock.sets, 1);
  const CivilTime c = civilFromEpoch(e.clock.nowUtc());
  CHECK_EQ(c.month, 11u);
  CHECK_EQ(c.day, 25u);
  CHECK_EQ(c.hour, 19u);  // 07:33 turned to PM
  CHECK_EQ(c.minute, 33u);
}

TEST(hatching_cracks_the_egg_as_he_is_drawn_then_his_day_starts) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  e.tap(kRightX, kBarY);
  e.tap(kRightX, kBarY);
  e.tap(220, kBarY);
  for (int i = 0; i < 5; i++) e.tap(kRightX, kBarY);
  CHECK(e.mode() == Mode::Hatching);
  e.tick(100);
  CHECK(e.ui.idle.catHatching);
  CHECK_EQ(e.ui.idle.catPct, 0);  // nothing drawn yet
  e.ui.shot("15-hatching-start");
  e.board.beeps.clear();
  e.paint();  // all of him
  e.tick(2000);
  CHECK(e.mode() == Mode::Hatching);  // never quicker than kHatchMinMs
  CHECK(e.ui.idle.catPct >= kFirstCrackPct);
  e.ui.shot("16-hatching-cracked");
  for (int i = 0; i < 30 && e.mode() == Mode::Hatching; i++) e.tick(100);
  CHECK(e.mode() == Mode::Idle);
  CHECK(e.app.hatched());
  CHECK(e.app.counting());
  CHECK(e.steps.allDay);
  CHECK(s.hatch.stage == HatchSave::Hatched);
  CHECK(s.hatch.hatchedAt > e.clock.nowUtc() - 60 && s.hatch.hatchedAt <= e.clock.nowUtc());
  CHECK_EQ(s.catPackSaves, 1);
  CHECK(e.ui.style.pet == Pet::Cat);
  CHECK(!e.ui.idle.catHatching);
  const std::vector<Beep>& b = e.board.beeps;
  CHECK(std::find(b.begin(), b.end(), Beep::FirstCrack) != b.end());
  CHECK(std::find(b.begin(), b.end(), Beep::SecondCrack) != b.end());
  CHECK(!b.empty() && b.back() == Beep::Hatched);
  e.ui.shot("17-home");
}

TEST(he_counts_steps_towards_the_goal_set_while_hatching) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  CHECK(e.app.hatched());
  e.steps.count = 4321;
  e.tick(1000);
  e.tick(App::kRefreshMs);
  CHECK_EQ(e.ui.idle.stepsToday, 4321u);
  CHECK_EQ(e.ui.idle.stepGoal, 10000u);
  e.ui.shot("18-home-steps");
}

// His streak: a day is kept at its goal (or with his mood bar full), and stays kept.
TEST(a_day_at_its_goal_keeps_his_streak) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.tick(App::kRefreshMs);
  CHECK_EQ(e.ui.idle.streak, 0u);
  CHECK(!e.ui.idle.streakAtRisk);  // nothing to lose
  e.steps.count = 10000;
  e.tick(1000);
  e.tick(App::kRefreshMs);
  CHECK_EQ(e.ui.idle.streak, 1u);
  CHECK(!e.ui.idle.streakAtRisk);
  e.ui.shot("18b-home-streak");
}

TEST(menu_has_time_and_height_and_no_radio) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.tap(kLeftX - 20, kBarY);  // MENU
  CHECK(e.mode() == Mode::Menu);
  e.ui.shot("19-menu");
  bool time = false, height = false;
  for (int i = 0; i < 2 * tileRows(Bar::Menu); i++) {
    time |= tileAt(Bar::Menu, i) == Key::Clock;
    height |= tileAt(Bar::Menu, i) == Key::Height;
  }
  CHECK(time && height);
  e.tap(180, 5 * kBarTop / 8);  // HEIGHT, third row on the right
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.page == SetupPage::Height);
  CHECK(e.ui.setup.from == SetupFrom::Menu);
  e.ui.shot("20-height-from-menu");
  e.tap(kLeftX, kBarY);  // BACK
  CHECK(e.mode() == Mode::Menu);
  e.tap(60, 5 * kBarTop / 8);  // TIME, third row on the left
  CHECK(e.ui.setup.page == SetupPage::Date);
  CHECK(e.ui.setup.from == SetupFrom::Menu);
}

TEST(menu_next_arrow_mirrors_back_and_has_a_matching_divider) {
  ScreenState state;
  state.screen = Screen::Menu;
  state.menu.page = MenuPage::Menu;
  ScreenStyle style;
  style.pet = Pet::Cat;
  for (Language language : {Language::English, Language::Slovak}) {
    style.language = language;
    std::vector<uint16_t> px(kScreenW * kScreenH);
    Canvas c(px.data());
    drawScreen(c, state, style, 400);
    auto at = [&](int x, int y) { return px[y * kScreenW + x]; };
    // The two 12 x 22 arrow icons are literal horizontal reflections, including color.
    for (int y = kBarTop + 18; y < kBarTop + 40; ++y)
      for (int x = 34; x < 46; ++x)
        CHECK_EQ(at(x, y), at(kScreenW - 1 - x, y));
    CHECK(at(34, kBarTop + 28) != at(120, kBarTop + 28)); // an actual arrow, not blank
    for (int y = kBarTop + 14; y < kBarTop + 64; ++y) {
      CHECK_EQ(at(kScreenW / 3, y), at(kScreenW * 2 / 3, y));
      CHECK(at(kScreenW / 3, y) != at(kScreenW / 2, y));
    }
  }
}

TEST(localization_settings_are_saved_and_restored) {
  fake::Storage s;
  {
    Egg e(s);
    hatch(e);
    e.tap(40, kBarY);
    CHECK(e.mode() == Mode::Menu);
    CHECK(e.app.config().language == Language::English);
    CHECK(!e.app.config().clock24);
    CHECK(keyAt(Bar::Menu, 40, kBarY) == Key::Back);
    CHECK(keyAt(Bar::Menu, 120, kBarY) == Key::None);
    CHECK(keyAt(Bar::Menu, 200, kBarY) == Key::Localization);
    e.tap(120, kBarY);
    CHECK(e.mode() == Mode::Menu);
    e.tap(200, kBarY);
    CHECK(e.mode() == Mode::Localization);
    CHECK(e.ui.menu.page == MenuPage::Localization);
    CHECK(!e.ui.menu.fromInfo);  // MENU's second page: its key back says PREV
    CHECK_EQ(tileRows(Bar::Localization), tileRows(Bar::Menu));
    CHECK(keyAt(Bar::Localization, 60, 25) == Key::Language);
    CHECK(keyAt(Bar::Localization, 180, 25) == Key::ClockFormat);
    CHECK(keyAt(Bar::Localization, 60, 75) == Key::None);
    CHECK(keyAt(Bar::Localization, 180, kBarY) == Key::None);
    e.ui.shot("en-localization");
    e.tap(60, 75);  // empty tile slot
    CHECK(e.app.config().language == Language::English);
    e.tap(180, kBarY);  // empty footer
    CHECK(e.mode() == Mode::Localization);
    e.tap(60, 25);  // Slovak
    CHECK(e.app.config().language == Language::Slovak);
    CHECK(s.config.language == Language::Slovak);
    CHECK(e.ui.shotStyle.language == Language::Slovak);
    CHECK(!e.app.config().clock24);  // independent
    e.tap(180, 25);  // 24-hour
    CHECK(e.app.config().clock24);
    CHECK(s.config.clock24);
    CHECK(e.ui.shotStyle.clock24);
    e.ui.shot("sk-localization");
    e.tap(40, kBarY);
    CHECK(e.mode() == Mode::Menu);
    e.ui.shot("sk-menu");
    e.tap(40, kBarY);
    CHECK(e.mode() == Mode::Idle);
    e.ui.shot("sk-home-24h");
    e.tap(120, kBarY);
    e.ui.shot("sk-care");
    e.tap(40, kBarY);
    e.tap(200, kBarY);
    e.ui.shot("sk-info");
    e.paint();
  }
  Egg e(s);
  e.tick();
  CHECK(e.app.config().language == Language::Slovak);
  CHECK(e.ui.shotStyle.language == Language::Slovak);
  CHECK(e.app.config().clock24 && e.ui.shotStyle.clock24);
  e.tap(40, kBarY);
  e.tap(160, kBarY);
  CHECK(e.mode() == Mode::Localization);
  e.tap(60, 25);
  CHECK(e.app.config().language == Language::English);
  CHECK(s.config.language == Language::English);
  CHECK(e.app.config().clock24);
  e.tap(180, 25);
  CHECK(!e.app.config().clock24 && !s.config.clock24);
}

TEST(localization_can_be_chosen_before_hatching) {
  fake::Storage s;
  Egg e(s);
  CHECK(e.app.config().language == Language::English);
  CHECK(keyAt(Bar::InfoEgg, 160, kBarY) == Key::Localization);
  e.tap(40, kBarY);
  CHECK(e.mode() == Mode::Info);
  e.tap(160, kBarY);
  CHECK(e.mode() == Mode::Localization);
  CHECK(e.ui.menu.fromInfo);  // its key back to INFO says BACK
  e.tap(60, 25);
  e.tap(180, 25);
  CHECK(e.app.config().language == Language::Slovak);
  CHECK(s.config.language == Language::Slovak);
  CHECK(e.ui.shotStyle.language == Language::Slovak);
  CHECK(e.app.config().clock24 && s.config.clock24);
  e.ui.shot("sk-egg-localization");
  e.tap(40, kBarY);
  CHECK(e.mode() == Mode::Info);
  e.tap(40, kBarY);
  CHECK(e.mode() == Mode::Idle);
}

TEST(clock_format_handles_midnight_noon_and_evening) {
  CHECK_EQ(std::string(formatClockTime(0, true).hm), "00:00");
  CHECK_EQ(std::string(formatClockTime(0, true).period), "");
  CHECK_EQ(std::string(formatClockTime(0, false).hm), "12:00");
  CHECK_EQ(std::string(formatClockTime(0, false).period), "AM");
  CHECK_EQ(std::string(formatClockTime(720, false).hm), "12:00");
  CHECK_EQ(std::string(formatClockTime(720, false).period), "PM");
  CHECK_EQ(std::string(formatClockTime(1230, true).hm), "20:30");
  CHECK_EQ(std::string(formatClockTime(1230, false).hm), "8:30");
  CHECK_EQ(std::string(formatClockTime(1230, false).period), "PM");
}

TEST(clock_24_hour_edit_has_two_columns_and_wraps_at_midnight) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.tap(40, kBarY);
  e.tap(160, kBarY);
  e.tap(180, 25);
  e.tap(40, kBarY);
  e.tap(60, 125); // TIME
  CHECK(e.ui.setup.page == SetupPage::Date);
  e.tap(kRightX, kBarY);
  CHECK(e.ui.setup.page == SetupPage::Time);
  e.ui.shot("time-edit-24h");
  const unsigned hour = e.ui.setup.hour;
  const unsigned minute = e.ui.setup.minute;
  CHECK(keyAt(Bar::Time24, 60, 60) == Key::Up0);
  CHECK(keyAt(Bar::Time24, 180, 60) == Key::Up1);
  for (unsigned i = hour; i < 24; ++i) e.tap(60, 60);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.hour), 0u);
  e.tap(60, 170);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.hour), 23u);
  e.tap(180, 60);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.minute), (minute + 1) % 60);
  e.tap(kRightX, kBarY);
  CHECK(e.mode() == Mode::Menu);
  const CivilTime clock = civilFromEpoch(e.clock.nowUtc());
  CHECK_EQ(clock.hour, 23u);
  CHECK_EQ(clock.minute, (minute + 1) % 60);
}

TEST(slovak_date_editor_is_day_month_year_and_english_keeps_month_first) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.clock.setUtc(epochFromCivil(CivilTime{2028, 1, 31, 15, 30, 0}));
  e.tap(40, kBarY);
  e.tap(160, kBarY);
  e.tap(60, 25);  // Slovak
  CHECK(e.app.config().language == Language::Slovak);
  CHECK_EQ(civilFromEpoch(e.clock.nowUtc()).day, 31u);  // locale does not move the clock
  e.tap(40, kBarY);
  e.tap(60, 125);  // TIME opens DATE first
  CHECK(e.ui.setup.page == SetupPage::Date);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 31u);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.month), 1u);
  e.ui.shot("sk-date-dd-mm-yyyy");
  e.tap(40, 170);  // day down (left)
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 30u);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.month), 1u);
  e.tap(120, 60);  // month up (middle); clamp to leap-year February
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.month), 2u);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 29u);
  e.tap(200, 60);  // year up; clamp to Feb 28
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.year), 2029u);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 28u);
  e.tap(kRightX, kBarY);  // TIME
  e.tap(kRightX, kBarY);  // SAVE
  const CivilTime saved = civilFromEpoch(e.clock.nowUtc());
  CHECK_EQ(saved.day, 28u);
  CHECK_EQ(saved.month, 2u);
  CHECK_EQ(saved.year, 2029);
  e.tap(160, kBarY);
  e.tap(60, 25);  // English
  e.tap(40, kBarY);
  e.tap(60, 125);
  CHECK(e.ui.setup.page == SetupPage::Date);
  e.ui.shot("en-date-month-first");
  e.tap(40, 60);  // month up (left)
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.month), 3u);
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 28u);
  e.tap(120, 60);  // day up (middle)
  CHECK_EQ(static_cast<unsigned>(e.ui.setup.day), 29u);
}

TEST(slovak_utf8_letters_have_one_glyph_and_keep_their_advance) {
  const char* const marks[] = {"Á", "Ä", "Č", "Ď", "É", "Í", "Ĺ", "Ľ", "Ň",
                              "Ó", "Ô", "Ŕ", "Š", "Ť", "Ú", "Ý", "Ž"};
  const char* const bases[] = {"A", "A", "C", "D", "E", "I", "L", "L", "N",
                              "O", "O", "R", "S", "T", "U", "Y", "Z"};
  std::vector<uint16_t> pixels(kScreenW * kScreenH);
  Canvas c(pixels.data());
  for (const LunaFont* f : {&LunaBig8, &LunaSmall8}) {
    for (size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); ++i) {
      CHECK_EQ(Canvas::measure(*f, 2, marks[i]), Canvas::measure(*f, 2, bases[i]));
      c.fill(0);
      c.text(*f, 2, 20, 40, bases[i], 0xffff);
      const auto ascii = pixels;
      c.fill(0);
      c.text(*f, 2, 20, 40, marks[i], 0xffff);
      CHECK(pixels != ascii);
    }
  }
  c.setLanguage(Language::Slovak);
  CHECK_EQ(std::string(c.tr("BACK")), "SPÄŤ");
  CHECK_EQ(c.measureText(LunaSmall8, 2, "BACK"), Canvas::measure(LunaSmall8, 2, "SPÄŤ"));
  CHECK_EQ(std::string(c.tr("SLEEP")), "SPÁNOK");  // the home screen's PWR tag; not SPAŤ, which reads as SPÄŤ (BACK)
  CHECK_EQ(std::string(c.tr("PREV")), "SPÄŤ");  // the second menu page's key back
  CHECK_EQ(std::string(c.tr("unknown")), "unknown");
}

TEST(care_has_feed_litter_fetch_and_play) {
  CHECK_EQ(tileRows(Bar::Care), 2);
  CHECK(tileAt(Bar::Care, 0) == Key::Feed);
  CHECK(tileAt(Bar::Care, 1) == Key::Litter);
  CHECK(tileAt(Bar::Care, 2) == Key::Fetch);
  CHECK(tileAt(Bar::Care, 3) == Key::Play);
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.tap(120, kBarY);  // CARE
  CHECK(e.mode() == Mode::Care);
  e.ui.shot("21-care");
}

TEST(reset_egg_asks_first_then_brings_back_the_egg_keeping_the_steps) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.steps.count = 2500;
  e.tick(1000);
  e.tap(200, kBarY);  // INFO
  CHECK(e.mode() == Mode::Info);
  CHECK(e.ui.info.hatched);
  CHECK(e.ui.info.ageKnown);
  CHECK_EQ(e.ui.info.daysOld, 0u);
  e.ui.shot("22-info");
  e.tap(kRightX, kBarY);  // RESET EGG
  CHECK(e.ui.info.resetAsk);
  e.ui.shot("23-reset-ask");
  e.tap(kLeftX, kBarY);  // BACK: nothing happens
  CHECK(!e.ui.info.resetAsk);
  CHECK(e.app.hatched());
  e.tap(kRightX, kBarY);
  e.tap(kRightX, kBarY);  // RESET
  CHECK(e.mode() == Mode::Idle);
  CHECK(!e.app.hatched());
  CHECK(e.ui.idle.unhatched);
  CHECK(s.hatch.stage == HatchSave::Egg);
  CHECK(s.catPackRemoves >= 1);
  CHECK(!e.app.counting());
  CHECK_EQ(e.app.stepLog().today().steps, 2500u);  // his steps stay in the log
  CHECK_EQ(s.config.stepGoal, 10000u);
  // And shaken again, a new cat with all his rerolls.
  e.shake();
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK_EQ(e.ui.setup.rerollsLeft, kRerolls);
}

TEST(switched_off_while_choosing_it_comes_back_to_the_same_cat) {
  fake::Storage s;
  cp_cat chosen{};
  {
    Egg e(s);
    e.shake();
    e.tap(kLeftX, kBarY);
    e.tap(kRightX, kBarY);  // one reroll used
    chosen = s.hatch.cat;
  }
  Egg e(s);
  e.tick();
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.page == SetupPage::Meet);
  CHECK_EQ(e.ui.setup.rerollsLeft, kRerolls - 1);
  CHECK(memcmp(&chosen, &s.hatch.cat, sizeof(chosen)) == 0);
  e.paint();
  CHECK(e.ui.setup.cat.frame_count > 0);
}

TEST(switched_off_while_hatching_he_comes_back_and_hatches) {
  fake::Storage s;
  cp_cat kept{};
  {
    Egg e(s);
    e.shake();
    e.paint();
    e.tap(kRightX, kBarY);
    e.tap(kRightX, kBarY);
    e.tap(220, kBarY);
    for (int i = 0; i < 5; i++) e.tap(kRightX, kBarY);
    CHECK(e.mode() == Mode::Hatching);
    kept = s.hatch.cat;
    CHECK(s.hatch.stage == HatchSave::Hatched);  // his from here
    e.studio.work();  // a little of him drawn, then the egg restarts
  }
  Egg e(s);
  e.tick(App::kRefreshMs);
  CHECK(e.mode() == Mode::Idle);  // not MEET and another cat
  CHECK(e.app.hatched());
  CHECK(memcmp(&kept, &s.hatch.cat, sizeof(kept)) == 0);
  CHECK(e.ui.idle.catHatching);
  e.paint();
  e.tick(App::kRefreshMs);
  CHECK(!e.ui.idle.catHatching);
  CHECK_EQ(s.catPackSaves, 1);
}

TEST(switched_on_again_he_is_drawn_from_flash) {
  fake::Storage s;
  {
    Egg e(s);
    hatch(e);
    CHECK(e.app.hatched());
    e.paint();  // find and present
  }
  Egg e(s);
  e.tick();
  CHECK(e.app.hatched());
  CHECK(e.app.counting());
  CHECK(!e.ui.idle.catHatching);
  CHECK(!e.studio.busy());  // nothing to draw again
}

// Switched off before find and present were in: drawn at the next switch-on, his idle clip standing
// in meanwhile (Home as usual, not HATCHING), then kept.
TEST(switched_off_before_find_and_present_they_are_drawn_at_the_next_start) {
  fake::Storage s;
  {
    Egg e(s);
    hatch(e);
    CHECK(e.studio.busy());  // find and present under way
  }
  CHECK_EQ(s.catPackSaves, 1);
  CHECK(cp_pack_owes_later(reinterpret_cast<const uint8_t*>(s.catPack.data()), s.catPack.size()));
  Egg e(s);
  e.tick();
  CHECK(e.app.hatched());
  CHECK(!e.ui.idle.catHatching);
  CHECK(e.studio.busy());
  e.paint();
  CHECK_EQ(s.catPackSaves, 2);
  CHECK(!cp_pack_owes_later(reinterpret_cast<const uint8_t*>(s.catPack.data()), s.catPack.size()));
  CHECK(!e.studio.busy());
}

// In two goes, the same pack byte for byte as in one: find and present standing in as idle in the
// first, drawn into it in the second, his other sides kept where a cat has them.
TEST(a_pack_drawn_in_two_goes_is_the_same_as_in_one) {
  cp_rig* rig = cp_rig_open(cat_rig, cat_rig_len);
  CHECK(rig != nullptr);
  Rng rng(9001);
  int sided = 0, plain = 0;
  for (int i = 0; i < 400 && (sided < 1 || plain < 1); i++) {
    cp_cat cat{};
    CHECK(recipeFor(rollCat(rng, 3), cat));
    int& seen = cp_two_sided(&cat) ? sided : plain;
    if (seen) continue;
    seen++;
    uint8_t *all = nullptr, *now = nullptr, *later = nullptr;
    size_t allLen = 0, nowLen = 0, laterLen = 0;
    CHECK_EQ(cp_pack_staged(rig, &cat, &all, &allLen, nullptr, nullptr, nullptr, CP_PACK_ALL, nullptr, 0), 0);
    CHECK_EQ(cp_pack_staged(rig, &cat, &now, &nowLen, nullptr, nullptr, nullptr, CP_PACK_NOW, nullptr, 0), 0);
    CHECK(cp_pack_owes_later(now, nowLen));
    CHECK(!cp_pack_owes_later(all, allLen));
    CatPack p;
    CHECK(readCatPack(now, nowLen, p));  // a pack the egg reads as it is
    CHECK_EQ(p.clips[kCatPackClips - 1].frame_count, p.clips[0].frame_count);  // idle, standing in
    CHECK_EQ(cp_pack_staged(rig, &cat, &later, &laterLen, nullptr, nullptr, nullptr, CP_PACK_LATER, now, nowLen), 0);
    CHECK_EQ(laterLen, allLen);
    CHECK(later && all && laterLen == allLen && memcmp(later, all, allLen) == 0);
    uint8_t* bad = nullptr;
    size_t badLen = 0;
    CHECK(cp_pack_staged(rig, &cat, &bad, &badLen, nullptr, nullptr, nullptr, CP_PACK_LATER, all, allLen) != 0);  // owes nothing
    CHECK(bad == nullptr);
    std::vector<uint8_t> damaged(now, now + nowLen);  // present's place past the end: refused, nothing read there
    const uint32_t far = static_cast<uint32_t>(nowLen + 4096);
    memcpy(damaged.data() + 12 + 4 * (kCatPackClips - 1), &far, 4);
    CHECK(cp_pack_staged(rig, &cat, &bad, &badLen, nullptr, nullptr, nullptr, CP_PACK_LATER, damaged.data(), damaged.size()) != 0);
    CHECK(!cp_pack_owes_later(damaged.data(), damaged.size()));
    free(all);
    free(now);
    free(later);
  }
  CHECK(sided == 1 && plain == 1);
  cp_rig_close(rig);
}

TEST(a_lost_pack_is_drawn_again_with_the_egg_showing_hatching) {
  fake::Storage s;
  {
    Egg e(s);
    hatch(e);
  }
  const std::string kept = s.catPack;
  s.catPack.clear();
  Egg e(s);
  e.tick(App::kRefreshMs);
  CHECK(e.ui.idle.catHatching);
  e.paint();
  e.tick(App::kRefreshMs);
  CHECK(!e.ui.idle.catHatching);
  CHECK(s.catPack == kept);  // the same cat, drawn the same
}

TEST(the_clock_lost_asks_for_the_date_and_time_at_switch_on) {
  fake::Storage s;
  {
    Egg e(s);
    hatch(e);
  }
  Egg e(s, false);
  e.tick();
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.page == SetupPage::Date);
  CHECK(e.ui.setup.from == SetupFrom::ClockLost);
  e.ui.shot("24-clock-lost");
  e.tap(kLeftX, kBarY);  // no BACK: the time is needed
  CHECK(e.ui.setup.page == SetupPage::Date);
  e.tap(kRightX, kBarY);
  e.tap(kRightX, kBarY);  // SET
  CHECK(e.mode() == Mode::Idle);
  CHECK(e.clock.valid());
}

TEST(pwr_short_sleeps_only_the_home_screen_and_keeps_counting) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  e.paint();
  CHECK(e.mode() == Mode::Idle);
  CHECK(e.app.screenOn() && e.board.backlight);
  CHECK(e.ui.style.buttonActions);
  e.ui.shot("sleep-home");

  e.press(true);
  CHECK(!e.app.screenOn() && !e.board.backlight && !e.board.poweredOff);
  CHECK(e.mode() == Mode::Idle);
  CHECK(e.app.counting() && e.steps.running);
  e.steps.count = 120;
  e.tick(App::kDayPollMs);
  CHECK_EQ(e.app.stepLog().today().steps, 120u);
  e.tap(40, kBarY);  // dark touch does not open MENU
  CHECK(!e.app.screenOn() && e.mode() == Mode::Idle);

  e.press(true);  // the waking short press does not also sleep
  CHECK(e.app.screenOn() && e.board.backlight && e.mode() == Mode::Idle);
  e.press(false);
  CHECK(e.mode() == Mode::Menu);
  e.press(true);
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);

  e.press(false);
  e.tap(60, 25);  // STATS
  CHECK(e.mode() == Mode::Stats);
  e.press(true);
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);

  e.press(false);
  e.tap(60, 125);  // date/time setup
  CHECK(e.mode() == Mode::Setup);
  e.press(true);
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);

  e.press(true);
  CHECK(!e.app.screenOn());
  e.press(false);  // BOOT wakes only
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);
  e.press(false);
  CHECK(e.mode() == Mode::Menu);
  e.tick(App::kScreenTimeoutMs + 100);
  CHECK(!e.app.screenOn() && e.mode() == Mode::Idle);
  e.press(true);
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);
}

TEST(an_unhatched_egg_can_sleep_and_wake_with_pwr) {
  fake::Storage s;
  Egg e(s);
  e.tick();
  CHECK(e.steps.shaking);
  e.press(true);
  CHECK(!e.app.screenOn() && !e.board.poweredOff);
  CHECK(!e.steps.shaking);
  e.press(true);
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle);
  CHECK(e.steps.shaking);
  e.shake();
  CHECK(e.mode() == Mode::Setup);
  e.press(true);  // choosing a cat: keep the setup screen lit
  CHECK(e.app.screenOn() && e.mode() == Mode::Setup);
}

TEST(pwr_held_five_seconds_switches_off_and_a_second_says_to_keep_holding) {
  fake::Storage s;
  Egg e(s);
  hatch(e);
  for (int i = 0; i < 60; i++) e.tick(25, Inputs{false, true, {}});
  CHECK(e.ui.offHolds.size() > 0);
  e.ui.shot("25-keep-holding", 0);
  e.tick(10);
  e.tick(Button::kDebounceMs);  // releasing the hold prompt cancels it, not a short press
  CHECK(e.app.screenOn() && e.mode() == Mode::Idle && !e.board.poweredOff);
  e.press(true);
  CHECK(!e.app.screenOn());
  for (int i = 0; i < 220 && e.mode() != Mode::SwitchingOff && e.mode() != Mode::Off; i++)
    e.tick(25, Inputs{false, true, {}});
  CHECK(e.mode() == Mode::SwitchingOff || e.mode() == Mode::Off);
}

TEST(every_rolled_cat_has_a_recipe_and_a_bow_tie) {
  Rng rng(12345);
  for (int i = 0; i < 2000; i++) {
    const int bow = static_cast<int>(rng.below(static_cast<uint32_t>(bowCount())));
    CatLook look = rollCat(rng, bow);
    cp_cat cat{};
    CHECK(recipeFor(look, cat));
    CHECK(bow < bowCount());
  }
  CHECK_EQ(bowCount(), kBowCols * kBowRows);
}

// The look as the CatWalk app names it (devices.cat_look), saved from MEET on, for a phone to draw the
// same cat if the egg is ever paired.
TEST(the_cats_look_is_saved_as_the_app_names_it) {
  CatLook look;
  look.pattern = "Tabby";
  look.coat = "Orange";
  look.groups = 2;
  look.group[0] = "Socks";
  look.choice[0] = "Short";
  look.group[1] = "Bib";
  look.choice[1] = "None";
  look.eyes = "Green";
  look.eyeStyle = "wide";
  look.body = -1;
  look.tail = 2;
  look.tailTrim = 18;
  look.bow = 0;
  char json[512];
  catLookJson(look, json, sizeof(json));
  CHECK_EQ(std::string(json),
           std::string(R"({"v":1,"pattern":"Tabby","coat":"Orange","marks":{"Socks":"Short","Bib":"None"},)"
                       R"("seed":null,"eyes":"Green","right_eye":null,"eye_style":"wide","body":-1,"tail":2,)"
                       R"("tail_trim":18,"bow":")") + bowName(0) + "\"}");
  look.seed = 4;
  look.rightEye = "Blue \"odd\"";
  catLookJson(look, json, sizeof(json));
  CHECK(strstr(json, R"("seed":4,)") != nullptr);
  CHECK(strstr(json, R"("right_eye":"Blue \"odd\"",)") != nullptr);
  char small[16];
  CHECK_EQ(catLookJson(look, small, sizeof(small)), static_cast<size_t>(0));  // too long: none
  CHECK_EQ(small[0], '\0');

  fake::Storage s;
  {
    Egg e(s);
    e.shake();
    CHECK(s.look.rfind(R"({"v":1,"pattern":")", 0) == 0);
    CHECK(s.look.find(std::string(R"("bow":")") + bowName(s.hatch.bow) + "\"}") != std::string::npos);
    const std::string first = s.look;
    e.tap(kLeftX, kBarY);
    e.tap(kRightX, kBarY);  // a reroll: another cat
    CHECK(s.look != first);
  }
  const std::string kept = s.look;
  Egg e(s);  // switched off and on while choosing
  e.tick();
  e.tap(kRightX, kBarY);  // KEEP
  e.tap(kRightX, kBarY);  // ARE YOU SURE? KEEP
  CHECK(e.ui.setup.page == SetupPage::Bow);
  const int bow = s.hatch.bow == 3 ? 4 : 3;
  const int cellW = kBowAreaW / kBowCols, cellH = (kScreenH - kBarTop) / kBowRows;
  e.tap(bow % kBowCols * cellW + cellW / 2, kBarTop + bow / kBowCols * cellH + cellH / 2);
  CHECK_EQ(static_cast<int>(s.hatch.bow), bow);
  const size_t at = kept.rfind(R"(,"bow":)");
  CHECK(s.look == kept.substr(0, at) + R"(,"bow":")" + bowName(bow) + "\"}");  // the same cat, his bow tie
  e.tap(220, kBarY);
  for (int i = 0; i < 5; i++) e.tap(kRightX, kBarY);
  e.paint();
  for (int i = 0; i < 60 && e.mode() == Mode::Hatching; i++) e.tick(100);
  CHECK(e.app.hatched());
  CHECK(s.look.find(std::string(R"("bow":")") + bowName(bow) + "\"}") != std::string::npos);  // kept as hatched
  e.tap(200, kBarY);      // INFO
  e.tap(kRightX, kBarY);  // RESET EGG
  e.tap(kRightX, kBarY);  // RESET
  CHECK(s.hatch.stage == HatchSave::Egg);
  CHECK(s.look.empty());  // RESET EGG: gone with him
}

// His clips are drawn from KEEP on, in stand-in colours for his bow tie, and put in the one picked as
// the pack is taken: the same pixels as drawing him in it.
TEST(his_clips_are_drawn_from_keep_and_take_the_bow_tie_picked) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  e.tap(kRightX, kBarY);  // KEEP
  e.tap(kRightX, kBarY);  // ARE YOU SURE? KEEP
  CHECK(e.ui.setup.page == SetupPage::Bow);
  CHECK(e.studio.packPct() >= 0);  // under way already
  CHECK(e.ui.setup.cat.frame_count > 1);  // his preview still plays on the bow tie page
  while (e.studio.work()) {
  }
  CHECK_EQ(e.studio.packPct(), 100);  // all drawn before a bow tie is picked
  const int bow = s.hatch.bow == 5 ? 6 : 5;
  const int cellW = kBowAreaW / kBowCols, cellH = (kScreenH - kBarTop) / kBowRows;
  e.tap(bow % kBowCols * cellW + cellW / 2, kBarTop + bow / kBowCols * cellH + cellH / 2);
  CHECK_EQ(static_cast<int>(s.hatch.bow), bow);
  e.tap(220, kBarY);
  for (int i = 0; i < 5; i++) e.tap(kRightX, kBarY);
  for (int i = 0; i < 60 && e.mode() == Mode::Hatching; i++) e.tick(100);
  CHECK(e.app.hatched());
  CHECK_EQ(s.catPackSaves, 1);  // never drawn again for the bow tie
  CHECK(cp_pack_owes_later(reinterpret_cast<const uint8_t*>(s.catPack.data()), s.catPack.size()));
  e.paint();  // find and present, after he hatched
  CHECK_EQ(s.catPackSaves, 2);
  CHECK(!cp_pack_owes_later(reinterpret_cast<const uint8_t*>(s.catPack.data()), s.catPack.size()));

  // The same pixels as his clips drawn in that bow tie from the start.
  cp_rig* rig = cp_rig_open(cat_rig, cat_rig_len);
  uint8_t* ref = nullptr;
  size_t refLen = 0;
  CHECK_EQ(cp_pack(rig, &s.hatch.cat, &ref, &refLen, nullptr, nullptr), 0);
  std::vector<uint8_t> kept(s.catPack.begin(), s.catPack.end());
  CatPack a, b;
  CHECK(readCatPack(kept.data(), kept.size(), a));
  CHECK(readCatPack(ref, refLen, b));
  int differ = 0, frames = 0;
  for (int k = 0; k < kCatPackClips; k++) {
    const LunaSprite& x = a.clips[k];
    const LunaSprite& y = b.clips[k];
    CHECK_EQ(x.frame_count, y.frame_count);
    std::vector<uint16_t> px(static_cast<size_t>(x.width) * x.height), py(px.size());
    for (int f = 0; f < x.frame_count && f < y.frame_count; f++) {
      std::fill(px.begin(), px.end(), 0xdead);
      std::fill(py.begin(), py.end(), 0xdead);
      luna_sprite_draw(&x, static_cast<uint16_t>(f), px.data(), x.width);
      luna_sprite_draw(&y, static_cast<uint16_t>(f), py.data(), y.width);
      differ += px != py;
      frames++;
    }
  }
  CHECK_EQ(differ, 0);
  CHECK(frames > 200);
  free(ref);
  cp_rig_close(rig);
}


// The pack's frames fitted on two cores at once (cp_pack_on, as the egg's second painter helps): the
// same bytes as on one, his other side included, with progress told only on the caller's thread.
TEST(the_pack_is_the_same_bytes_painted_on_two_cores) {
  cp_rig* rig = cp_rig_open(cat_rig, cat_rig_len);
  CHECK(rig != nullptr);
  cp_cat cat;
  cp_waymond(rig, &cat);
  cat.has_right_eye = 1;  // odd eyes: two sides, so the clips the egg mirrors are packed twice
  cat.right_eye[0] = {40, 90, 200};
  cat.right_eye[1] = {90, 150, 240};
  CHECK(cp_two_sided(&cat));

  struct Told {
    std::thread::id caller = std::this_thread::get_id();
    std::vector<int> done;
    int total = 0;
    bool elsewhere = false;
  };
  auto tell = [](void* ctx, int done, int total) -> int {
    Told* t = static_cast<Told*>(ctx);
    if (std::this_thread::get_id() != t->caller) t->elsewhere = true;
    t->done.push_back(done);
    t->total = total;
    return 0;
  };
  Told alone, both;
  uint8_t* one = nullptr;
  size_t oneLen = 0;
  CHECK_EQ(cp_pack_on(rig, &cat, &one, &oneLen, tell, &alone, nullptr), 0);

  struct Helper {
    std::thread t;
    std::atomic<int> frames{0};
    static void run(void* ctx, void (*fn)(void*), void* arg) { static_cast<Helper*>(ctx)->t = std::thread(fn, arg); }
    static void wait(void* ctx) { static_cast<Helper*>(ctx)->t.join(); }
    static void tick(void* ctx) { static_cast<Helper*>(ctx)->frames++; }
  } h;
  const cp_helper helper{Helper::run, Helper::wait, Helper::tick, nullptr, &h};
  uint8_t* two = nullptr;
  size_t twoLen = 0;
  CHECK_EQ(cp_pack_on(rig, &cat, &two, &twoLen, tell, &both, &helper), 0);

  CHECK_EQ(twoLen, oneLen);
  CHECK(one && two && twoLen == oneLen && memcmp(one, two, oneLen) == 0);
  CHECK(h.frames.load() > alone.total / 4);  // the helper fitted a fair share of them
  CHECK(!both.elsewhere);
  CHECK(std::is_sorted(both.done.begin(), both.done.end()));
  CHECK_EQ(both.total, alone.total);
  CHECK_EQ(both.done.back(), both.total);  // all of them told, the helper's last ones too
  CHECK_EQ(alone.done.back(), alone.total);
  free(one);
  free(two);
  cp_rig_close(rig);
}

// While he hatches the screen holds still (Bryan, 1 December 2026): nothing on it moves by itself,
// and more of him drawn is drawn again only as the egg cracks further.
TEST(the_hatching_screen_holds_still_between_cracks) {
  ScreenModel m;
  ScreenStyle st;
  st.pet = Pet::Cat;
  IdleView v;
  v.catHatching = true;
  v.catPct = 0;
  v.batteryPct = 80;
  v.localTimeS = 9 * 3600;
  CHECK(m.showIdle(v, 1000));  // the hatching screen comes up
  std::vector<uint16_t> px(kScreenW * kScreenH, 0);
  Canvas c(px.data());
  CHECK_EQ(drawScreen(c, m.state(), st, 1000), kNever);  // no ground moving, no clock ticking over
  v.catPct = 20;
  v.localTimeS += 120;
  CHECK(!m.showIdle(v, 2000));  // more of him drawn: the same picture
  v.catPct = kFirstCrackPct;
  CHECK(m.showIdle(v, 3000));  // the first crack
  CHECK_EQ(drawScreen(c, m.state(), st, 3000), kNever);
  v.catPct = 60;
  CHECK(!m.showIdle(v, 4000));
  v.catPct = kSecondCrackPct;
  CHECK(m.showIdle(v, 5000));  // the second
  v.charging = true;
  CHECK(m.showIdle(v, 6000));  // the battery's bolt is new
  v.catHatching = false;
  v.catPct = -1;
  CHECK(m.showIdle(v, 7000));  // out he comes
}

// With no room beside the caller's frames (the egg's PSRAM short), the helper is held back and asks
// again: the caller's core fits what it doesn't, and the pack is the same bytes.
TEST(a_helper_held_back_for_room_leaves_the_pack_the_same) {
  cp_rig* rig = cp_rig_open(cat_rig, cat_rig_len);
  CHECK(rig != nullptr);
  cp_cat cat;
  cp_waymond(rig, &cat);
  uint8_t* one = nullptr;
  size_t oneLen = 0;
  CHECK_EQ(cp_pack(rig, &cat, &one, &oneLen, nullptr, nullptr), 0);
  struct Helper {
    std::thread t;
    std::atomic<int> frames{0}, asked{0};
    std::atomic<size_t> bytes{0};
    int every = 0;  // room once in this many asks; 0: never
    static void run(void* ctx, void (*fn)(void*), void* arg) { static_cast<Helper*>(ctx)->t = std::thread(fn, arg); }
    static void wait(void* ctx) { static_cast<Helper*>(ctx)->t.join(); }
    static void tick(void* ctx) { static_cast<Helper*>(ctx)->frames++; }
    static int room(void* ctx, size_t bytes) {
      Helper* h = static_cast<Helper*>(ctx);
      h->bytes = bytes;
      const int n = ++h->asked;
      std::this_thread::yield();
      return h->every && n % h->every == 0;
    }
  };
  for (int every : {0, 3}) {
    Helper h;
    h.every = every;
    const cp_helper helper{Helper::run, Helper::wait, Helper::tick, Helper::room, &h};
    uint8_t* two = nullptr;
    size_t twoLen = 0;
    CHECK_EQ(cp_pack_on(rig, &cat, &two, &twoLen, nullptr, nullptr, &helper), 0);
    CHECK(two && twoLen == oneLen && memcmp(one, two, oneLen) == 0);
    CHECK(h.asked.load() > 0);
    if (!every) CHECK_EQ(h.frames.load(), 0);  // never let go: none of them its
    CHECK(h.bytes.load() >= 2u * 100 * 100 * CP_FIT_BYTES);  // its frame and the caller's, at their largest
    free(two);
  }
  free(one);
  cp_rig_close(rig);
}

// Hatching lets go of his MEET preview (nothing shows it after the bow tie page, and there is no BACK
// out of hatching), so its memory goes to his clips; a RESET EGG draws a new one at MEET.
TEST(hatching_lets_go_of_the_meet_preview_and_the_next_egg_draws_another) {
  fake::Storage s;
  Egg e(s);
  e.shake();
  e.paint();
  CHECK(e.ui.setup.cat.frame_count > 1);
  e.tap(kRightX, kBarY);  // KEEP
  e.tap(kRightX, kBarY);  // ARE YOU SURE? KEEP
  e.tap(220, kBarY);    // NEXT: DAILY GOAL
  e.tap(kLeftX, kBarY);  // BACK: the bow tie page, where he still plays
  CHECK(e.ui.setup.page == SetupPage::Bow);
  CHECK(e.ui.setup.cat.frame_count > 1);
  e.tap(220, kBarY);  // NEXT: DAILY GOAL again
  for (int i = 0; i < 6 && e.mode() != Mode::Hatching; i++) e.tap(kRightX, kBarY);
  CHECK(e.mode() == Mode::Hatching);
  CHECK(e.studio.previewSprite().frame_count > 0);  // not in the first second
  e.tick(App::kPreviewLetGoMs + 100);
  CHECK_EQ(e.studio.previewSprite().frame_count, 0);  // let go of
  e.paint();
  for (int i = 0; i < 60 && e.mode() == Mode::Hatching; i++) e.tick(100);
  CHECK(e.app.hatched());
  e.tap(200, kBarY);      // INFO
  e.tap(kRightX, kBarY);  // RESET EGG
  e.tap(kRightX, kBarY);  // RESET
  CHECK(s.hatch.stage == HatchSave::Egg);
  e.shake();
  e.paint();
  CHECK(e.mode() == Mode::Setup);
  CHECK(e.ui.setup.cat.frame_count > 1);  // a new preview, drawn afresh
}

// Let go of while a preview frame is being painted: the painter finishes that frame, then lets go of
// the buffers itself (never under it); a later preview draws again.
CatStudio* gReleasing = nullptr;
void releaseMidFrame() {
  if (gReleasing) gReleasing->releasePreview();
  gReleasing = nullptr;
}

TEST(the_preview_let_go_of_mid_frame_is_freed_after_the_frame_and_drawn_again_later) {
  CatStudio studio{cat_rig, cat_rig_len};
  cp_cat cat{};
  Rng rng(42);
  CHECK(recipeFor(rollCat(rng, 0), cat));
  studio.preview(cat, 0);
  gReleasing = &studio;
  studio.work(releaseMidFrame);  // the first frame: let go of while it was painted
  CHECK(gReleasing == nullptr);                  // the release came mid-frame
  CHECK_EQ(studio.previewSprite().frame_count, 0);
  CHECK(!studio.busy());
  CHECK(!studio.work());  // nothing left to draw
  studio.preview(cat, 0);
  while (studio.work()) {
  }
  CHECK(studio.previewSprite().frame_count > 1);
  CHECK(studio.previewDone());
}
