// MENU, CARE and their pages, drawn on a computer for each pet. LUNA_SCREENS_DIR writes each as a
// .ppm, as test_screens.cpp does.
#include <stdio.h>
#include <stdlib.h>

#include <functional>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/screens.h"
#include "check.h"

using namespace luna;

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

int undrawn(const Frame& f) {
  int n = 0;
  for (uint16_t p : f.px) n += p == 0x1234;
  return n;
}

int differing(const Frame& a, const Frame& b, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) n += a.c.at(x, y) != b.c.at(x, y);
  return n;
}
int differing(const Frame& a, const Frame& b) { return differing(a, b, 0, 0, kScreenW, kScreenH); }

ScreenStyle style(Pet p, bool miles = true) {
  ScreenStyle st;
  snprintf(st.petName, sizeof(st.petName), "%s", p == Pet::Cat ? "Waymond" : "Luna");
  st.miles = miles;
  st.pet = p;
  return st;
}

MenuView sampleMenu(MenuPage page) {
  MenuView v{};
  v.page = page;
  v.stepGoal = 12000;
  v.on[0] = true;
  v.count[0] = 3;
  v.count[1] = 2;
  v.on[2] = true;
  v.count[2] = 1;
  return v;
}

MenuView reminderPage(Remind g, bool on, std::initializer_list<uint16_t> times, int index) {
  MenuView v = sampleMenu(MenuPage::Reminder);
  v.group = g;
  std::vector<uint16_t> t(times);
  v.times.assign(t.data(), t.size());
  v.times.on = on;
  v.index = index;
  return v;
}

Frame drawMenu(const MenuView& v, const ScreenStyle& st, uint32_t t = 0) {
  ScreenModel m;
  m.showMenu(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), st, t);
  return f;
}

Frame drawCare(const CareView& v, const ScreenStyle& st, uint32_t t = 0) {
  ScreenModel m;
  m.showCare(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), st, t);
  return f;
}

}  // namespace

TEST(every_menu_and_care_screen_draws_every_pixel) {
  struct Case {
    std::string name;
    std::function<Frame()> draw;
  };
  std::vector<Case> cases;
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    const std::string pet = p == Pet::Cat ? "cat" : "dog";
    const ScreenStyle st = style(p);
    ScreenStyle drive = st;
    drive.driveKey = p == Pet::Cat;
    cases.push_back({"menu-" + pet, [=] { return drawMenu(sampleMenu(MenuPage::Menu), st); }});
    cases.push_back({"reminders-" + pet, [=] { return drawMenu(sampleMenu(MenuPage::Reminders), st); }});
    cases.push_back({"reminder-food-" + pet, [=] { return drawMenu(reminderPage(Remind::Food, true, {480, 1080}, 1), st); }});
    cases.push_back({"reminder-off-" + pet, [=] { return drawMenu(reminderPage(Remind::Food, false, {480, 1080}, 0), st); }});
    cases.push_back({"reminder-empty-" + pet, [=] { return drawMenu(reminderPage(Remind::Food, false, {}, 0), st); }});
    cases.push_back({"care-" + pet, [=] { return drawCare(CareView{}, st); }});
    cases.push_back({"feed-" + pet, [=] { return drawCare(CareView{CarePage::Feed, false, 0, true}, st, 600); }});
    cases.push_back({"feed-empty-" + pet, [=] { return drawCare(CareView{CarePage::Feed, false, 0, false}, st, 600); }});
    cases.push_back({"feed-half-" + pet, [=] { return drawCare(CareView{CarePage::Feed, false, 0, false, 50}, st, 600); }});
    if (p == Pet::Cat) {
      cases.push_back({"goal-cat", [=] { return drawMenu(sampleMenu(MenuPage::Goal), st); }});
      cases.push_back({"reminder-litter-cat", [=] { return drawMenu(reminderPage(Remind::Litter, true, {1200}, 0), st); }});
      cases.push_back({"care-cat-drive", [=] { return drawCare(CareView{}, drive); }});
      cases.push_back({"care-cat-driving", [=] { return drawCare(CareView{CarePage::Care, true, 0, false}, drive); }});
      cases.push_back({"litter-cat", [=] { return drawCare(CareView{CarePage::Litter, false, 0b111, false}, st); }});
      cases.push_back({"litter-one-left-cat", [=] { return drawCare(CareView{CarePage::Litter, false, 0b010, false}, st); }});
      cases.push_back({"litter-done-cat", [=] { return drawCare(CareView{CarePage::Litter, false, 0, true}, st, 600); }});
    } else {
      cases.push_back({"reminder-walk-dog", [=] {
                         return drawMenu(reminderPage(Remind::Walk, true, {660, 1140, 1320}, 2), st);
                       }});
      std::vector<uint16_t> full;
      for (int i = 0; i < ReminderTimes::kMax; i++) full.push_back(static_cast<uint16_t>(360 + i * 60));
      cases.push_back({"reminder-full-dog", [=] {
                         MenuView v = reminderPage(Remind::Walk, true, {}, 11);
                         v.times.assign(full.data(), full.size());
                         v.times.on = true;
                         return drawMenu(v, st);
                       }});
    }
  }
  for (const Case& k : cases) {
    Frame f = k.draw();
    int n = undrawn(f);
    if (n) fprintf(stderr, "  %s: %d pixels left undrawn\n", k.name.c_str(), n);
    CHECK_EQ(n, 0);
    save(f, k.name);
  }
}

TEST(menu_lights_the_eggs_own_unit_and_shows_sound_off) {
  const MenuView v = sampleMenu(MenuPage::Menu);
  Frame mi = drawMenu(v, style(Pet::Dog, true)), km = drawMenu(v, style(Pet::Dog, false));
  // Only the UNITS tile (the left one of the middle row) changes.
  CHECK(differing(mi, km, 0, 66, 120, 133) > 0);
  CHECK_EQ(differing(mi, km) - differing(mi, km, 0, 66, 120, 133), 0);
  MenuView muted = v;
  muted.sound = false;
  Frame quiet = drawMenu(muted, style(Pet::Dog, true));
  save(quiet, "menu-sound-off");
  CHECK(differing(mi, quiet, 120, 66, 240, 133) > 0);  // SOUND, beside it
  CHECK_EQ(differing(mi, quiet) - differing(mi, quiet, 120, 66, 240, 133), 0);
}

TEST(a_cats_menu_has_the_goal_tile_and_a_dogs_does_not) {
  const MenuView v = sampleMenu(MenuPage::Menu);
  Frame dog = drawMenu(v, style(Pet::Dog)), cat = drawMenu(v, style(Pet::Cat));
  CHECK(differing(dog, cat) > 0);
  CHECK(tileAt(Bar::MenuCat, 2) == Key::Goal);
  for (int i = 0; i < tileRows(Bar::MenuDog) * 2; i++) CHECK(tileAt(Bar::MenuDog, i) != Key::Goal);
}

TEST(a_tapped_tile_flashes_and_settles) {
  ScreenModel m;
  m.showMenu(sampleMenu(MenuPage::Menu), 0);
  Frame before;
  drawScreen(before.c, m.state(), style(Pet::Dog), 0);
  m.keyPressed(Key::Reminders, 10);
  Frame flash, after;
  uint32_t next = drawScreen(flash.c, m.state(), style(Pet::Dog), 20);
  CHECK(next > 0 && next < 1000);
  CHECK(differing(before, flash, 120, 0, 240, 66) > 0);  // REMINDERS, top right
  CHECK_EQ(differing(before, flash, 0, 66, 240, kScreenH), 0);
  drawScreen(after.c, m.state(), style(Pet::Dog), 2000);
  CHECK_EQ(differing(before, after), 0);
}

TEST(the_reminder_page_shows_the_chosen_time_and_its_switch) {
  const ScreenStyle st = style(Pet::Dog);
  Frame first = drawMenu(reminderPage(Remind::Food, true, {480, 1080}, 0), st);
  Frame second = drawMenu(reminderPage(Remind::Food, true, {480, 1080}, 1), st);
  CHECK(differing(first, second, 0, kTimeTop, kScreenW, kArrowTop) > 0);  // 8:00 AM, then 6:00 PM
  CHECK_EQ(differing(first, second, 0, 0, kScreenW, kTimeTop), 0);       // the switch as it was
  Frame off = drawMenu(reminderPage(Remind::Food, false, {480, 1080}, 0), st);
  CHECK(differing(first, off, 0, 0, kScreenW, kTimeTop) > 0);
}

TEST(clean_litter_shows_each_clump_left_then_the_happy_cat) {
  const ScreenStyle st = style(Pet::Cat);
  Frame all = drawCare(CareView{CarePage::Litter, false, 0b111, false}, st);
  Frame two = drawCare(CareView{CarePage::Litter, false, 0b101, false}, st);
  CHECK(differing(all, two, 80, kLitterTop, 160, kBarTop) > 0);  // the middle clump went
  CHECK_EQ(differing(all, two, 0, kLitterTop, 80, kBarTop), 0);
  CHECK_EQ(differing(all, two, 160, kLitterTop, 240, kBarTop), 0);
  ScreenModel m;
  m.showCare(CareView{CarePage::Litter, false, 0, true}, 100);
  CHECK_EQ(m.state().careDoneMs, 100u);
  m.showCare(CareView{CarePage::Litter, false, 0, true}, 900);  // drawn again: still from 100
  CHECK_EQ(m.state().careDoneMs, 100u);
  Frame done;
  uint32_t next = drawScreen(done.c, m.state(), st, 600);
  CHECK(next > 0 && next < 1000);  // the happy clip plays
}

TEST(feed_plays_the_happy_clip) {
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    ScreenModel m;
    m.showCare(CareView{CarePage::Feed, false, 0, true}, 0);
    Frame a, b;
    uint32_t next = drawScreen(a.c, m.state(), style(p), 0);
    CHECK(next > 0 && next < 1000);
    drawScreen(b.c, m.state(), style(p), 1000);
    CHECK(differing(a, b) > 0);
  }
}

TEST(each_shake_drops_kibble_from_above_the_screen_into_the_bowl) {
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    const ScreenStyle st = style(p);
    auto draw = [&](const ScreenModel& m, uint32_t t, uint32_t* next = nullptr) {
      Frame f;
      uint32_t n = drawScreen(f.c, m.state(), st, t);
      if (next) *next = n;
      return f;
    };
    Frame empty = drawCare(CareView{CarePage::Feed, false, 0, false}, st, 600);
    Frame half = drawCare(CareView{CarePage::Feed, false, 0, false, 50}, st, 600);
    CHECK(differing(empty, half, 0, kBarTop / 2, kScreenW, kBarTop) > 0);  // a bigger heap
    CHECK(differing(empty, half, 0, kBarTop, kScreenW, kScreenH) == 0);   // the same BACK
    // A shake at 1 s: a handful falls from off the top of the screen, then the heap grows.
    ScreenModel m, already;  // drawn at the same times, so the pet's clip matches
    m.showCare(CareView{CarePage::Feed, false, 0, false}, 0);
    m.showCare(CareView{CarePage::Feed, false, 0, false, 50}, 1000);
    m.showCare(CareView{CarePage::Feed, false, 0, false, 50}, 1050);  // no new shake
    CHECK_EQ(m.state().dropCount, 1u);
    already.showCare(CareView{CarePage::Feed, false, 0, false, 50}, 0);  // half full from the start
    CHECK(differing(draw(m, 1020), draw(already, 1020), 0, 0, kScreenW, 100) == 0);  // still above the screen
    uint32_t next = 0;
    Frame falling = draw(m, 1150, &next);
    CHECK(next > 0 && next <= 30);
    CHECK(differing(falling, draw(already, 1150), 0, 0, kScreenW, 40) > 0);  // high up
    ScreenModel none;
    none.showCare(CareView{CarePage::Feed, false, 0, false}, 0);
    CHECK(differing(falling, draw(none, 1150), 0, 150, kScreenW, kBarTop) == 0);  // the bowl: nothing in yet
    CHECK(differing(draw(m, 2000), draw(already, 2000)) == 0);  // all in
  }
}

TEST(the_pet_eats_once_the_last_kibble_is_in) {
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    const ScreenStyle st = style(p);
    ScreenModel m, filling;
    m.showCare(CareView{CarePage::Feed, false, 0, false, 90}, 0);
    m.showCare(CareView{CarePage::Feed, false, 0, true, 100}, 1000);  // the shake that fills it
    filling.showCare(CareView{CarePage::Feed, false, 0, false, 90}, 0);
    Frame a, b, c2, d;
    drawScreen(a.c, m.state(), st, 1100);
    drawScreen(b.c, filling.state(), st, 1100);
    CHECK(differing(a, b, 0, 40, kScreenW, 140) == 0);  // the pet still waits by the bowl
    CHECK(differing(a, b, 0, kBarTop, kScreenW, kScreenH) > 0);  // but it says YUM!
    drawScreen(c2.c, m.state(), st, 2000);
    drawScreen(d.c, filling.state(), st, 2000);
    CHECK(differing(c2, d, 0, 40, kScreenW, 140) > 0);  // now it eats
  }
}

TEST(care_tiles_follow_the_pet_and_the_build) {
  CHECK(tileAt(Bar::CareDog, 0) == Key::Feed);
  CHECK(tileAt(Bar::CareDog, 1) == Key::Fetch);
  CHECK(tileAt(Bar::CareCat, 1) == Key::Litter);
  CHECK(tileAt(Bar::CareCatDrive, 4) == Key::Drive);
  CHECK(keyAt(Bar::CareCat, 180, 30) == Key::Litter);
  CHECK(keyAt(Bar::CareCat, 60, 150) == Key::Fetch);
  CHECK(keyAt(Bar::CareCatDrive, 60, 166) == Key::Drive);
  CHECK(keyAt(Bar::CareCatDrive, 180, 166) == Key::None);
  CHECK(keyAt(Bar::CareDog, 30, 250) == Key::Back);
  CHECK(keyAt(Bar::Feed, 120, 100) == Key::Back);  // a tap anywhere ends it
  CHECK(keyAt(Bar::FeedShake, 120, 100) == Key::None);  // filling: only BACK
  CHECK(keyAt(Bar::FeedShake, 30, 250) == Key::Back);
  CHECK(keyAt(Bar::Litter, 10, kLitterTop) == Key::Clump1);
  CHECK(keyAt(Bar::Litter, 120, 150) == Key::Clump2);
  CHECK(keyAt(Bar::Litter, 239, 199) == Key::Clump3);
  CHECK(keyAt(Bar::Litter, 120, kLitterTop - 1) == Key::None);
  Frame driving = drawCare(CareView{CarePage::Care, true, 0, false}, [] {
    ScreenStyle st = style(Pet::Cat);
    st.driveKey = true;
    return st;
  }());
  Frame parked = drawCare(CareView{}, [] {
    ScreenStyle st = style(Pet::Cat);
    st.driveKey = true;
    return st;
  }());
  CHECK(differing(driving, parked, 0, 133, 120, kBarTop) > 0);  // DRIVE says STOP
}

TEST(menu_keys_follow_the_layout) {
  CHECK(keyAt(Bar::MenuDog, 60, 30) == Key::Stats);
  CHECK(keyAt(Bar::MenuDog, 180, 30) == Key::Reminders);
  CHECK(keyAt(Bar::MenuDog, 60, 100) == Key::Units);
  CHECK(keyAt(Bar::MenuDog, 180, 100) == Key::Sound);
  CHECK(keyAt(Bar::MenuDog, 60, 166) == Key::Treasures);
  CHECK(keyAt(Bar::MenuDog, 180, 166) == Key::Update);
  // A cat's has four rows of 50.
  CHECK(keyAt(Bar::MenuCat, 60, 25) == Key::Stats);
  CHECK(keyAt(Bar::MenuCat, 180, 25) == Key::Reminders);
  CHECK(keyAt(Bar::MenuCat, 60, 75) == Key::Goal);
  CHECK(keyAt(Bar::MenuCat, 180, 75) == Key::Units);
  CHECK(keyAt(Bar::MenuCat, 60, 125) == Key::Sound);
  CHECK(keyAt(Bar::MenuCat, 180, 125) == Key::Treasures);
  CHECK(keyAt(Bar::MenuCat, 60, 175) == Key::Update);
  CHECK(keyAt(Bar::MenuCat, 180, 175) == Key::None);
  CHECK(keyAt(Bar::MenuCat, 79, 250) == Key::Back);
  CHECK(keyAt(Bar::MenuCat, 80, 250) == Key::None);
  CHECK(keyAt(Bar::RemindersDog, 120, 40) == Key::RemindWalk);
  CHECK(keyAt(Bar::RemindersDog, 120, 160) == Key::RemindFood);
  CHECK(keyAt(Bar::RemindersCat, 120, 40) == Key::RemindFood);
  CHECK(keyAt(Bar::RemindersCat, 120, 160) == Key::RemindLitter);
  CHECK(keyAt(Bar::Reminder, 120, 10) == Key::Toggle);
  CHECK(keyAt(Bar::Reminder, 10, 100) == Key::Minus);
  CHECK(keyAt(Bar::Reminder, 230, 100) == Key::Plus);
  CHECK(keyAt(Bar::Reminder, 120, 100) == Key::None);  // the time itself
  CHECK(keyAt(Bar::Reminder, 10, 170) == Key::PrevTime);
  CHECK(keyAt(Bar::Reminder, 230, 170) == Key::NextTime);
  CHECK(keyAt(Bar::Reminder, 10, 250) == Key::Back);
  CHECK(keyAt(Bar::Reminder, 120, 250) == Key::AddTime);
  CHECK(keyAt(Bar::Reminder, 230, 250) == Key::RemoveTime);
  CHECK(keyAt(Bar::Goal, 10, 160) == Key::Minus);
  CHECK(keyAt(Bar::Goal, 230, 160) == Key::Plus);
  CHECK(keyAt(Bar::Goal, 120, 160) == Key::None);
  // Beside the goal and its label, above the keys, a tap does nothing.
  for (int y : {70, 100, 120, kGoalKeyTop - 1}) {
    CHECK(keyAt(Bar::Goal, 10, y) == Key::None);
    CHECK(keyAt(Bar::Goal, 230, y) == Key::None);
  }
  CHECK(keyAt(Bar::Goal, 10, kGoalKeyTop) == Key::Minus);
}
