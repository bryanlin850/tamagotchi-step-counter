// care_screens.cpp
// MENU and its pages (REMINDERS, a reminder group's times, a cat's DAILY GOAL) and CARE with what it
// starts here (FEED, CLEAN LITTER), drawn on the screen kit in each pet's colours. Tiles are
// friendly-finger sized: MENU's 120 x 66, CARE's 120 x 100.
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "civil_time.h"
#include "screen_kit.h"

namespace luna {
namespace kit {

// ---------------------------------------------------------------- icons

const char* const kMenuIconRows[] = {"##.########", "##.########", "...........", "...........", "##.########",
                                 "##.########", "...........", "...........", "##.########", "##.########"};
const Icon kMenuIcon = makeIcon(kMenuIconRows);

namespace {

const char* const kBellRows[] = {".....#.....", "...#####...", "..#######..", "..#######..", "..#######..",
                                 ".#########.", ".#########.", "###########", "...........", "....###....",
                                 ".....#....."};
const char* const kFlagRows[] = {"##.........", "########...", "###########", "##########.", "###########",
                                 "########...", "##.........", "##.........", "##.........", "##........."};
const char* const kSoundRows[] = {"....#......", "...##...#..", "..###.#..#.", "####...#.#.", "####...#.#.",
                                  "####...#.#.", "####...#.#.", "..###.#..#.", "...##...#..", "....#......"};
const char* const kMuteRows[] = {"....#......", "...##......", "..###.#...#", "####...#.#.", "####....#..",
                                 "####....#..", "####...#.#.", "..###.#...#", "...##......", "....#......"};
const char* const kRulerRows[] = {"###########", "#.#.#.#.#.#", "#.#.#.#.#.#", "#...#...#.#",
                                  "#.........#", "###########"};
const char* const kChestRows[] = {"..#######..", ".#########.", "###########", "...........", "#####.#####",
                                  "####...####", "#####.#####", "###########", "###########"};
// A bowl heaped with kibble; a cat in its litter tray; the dog's squeaky bone and the cat's feather on
// a wand (PLAY); a paw print (walks). CARE on the home bar is the heart.
const char* const kFoodRows[] = {"...#.#.#.#...", "..#.#.#.#.#..", ".###########.", "#############", ".............",
                                 "#############", ".###########.", "..#########..", "....#####....", "...#######..."};
const char* const kLitterRows[] = {"...#...#.....", "...##.##.....", "...#####.....", "...#.#.#..#..", "...#####...#.",
                                   "..#######..#.", "#.########.##", "#############", "#.#.#.#.#.#.#", ".###########."};
const char* const kBallRows[] = {"...#####...", ".#########.", ".##.######.", "###..######", "####..#####",
                                 "#####..####", "######..###", ".######.##.", ".#########.", "...#####..."};
const char* const kBoneRows[] = {".##.......##.", "####.....####", ".###########.", ".###########.", "####.....####",
                                 ".##.......##."};
const char* const kWandRows[] = {".....######..", "....#......#.", "...#.......#.", "..#.......###", ".#.......####",
                                 "#.......####.", "........###..", "........##...", "........#...."};
const char* const kWalkRows[] = {"...##.##...", "..###.###..", "..###.###..", "#..#...#..#", "##.......##",
                                 "##..###..##", "...#####...", "..#######..", ".#########.", ".####.####."};
const char* const kMinusRows[] = {"#######", "#######"};
const char* const kPlusRows[] = {"..###..", "..###..", "#######", "#######", "#######", "..###..", "..###.."};
const char* const kCrossRows[] = {"##...##", ".##.##.", "..###..", ".##.##.", "##...##"};
const char* const kLeftRows[] = {"....#", "...##", "..###", ".####", "#####", ".####", "..###", "...##", "....#"};
const char* const kRightRows[] = {"#....", "##...", "###..", "####.", "#####", "####.", "###..", "##...", "#...."};
const char* const kLaterRows[] = {"...#####...", ".##.....##.", ".#...#...#.", "#....#....#", "#....#....#",
                                  "#....####.#", "#.........#", "#.........#", ".#.......#.", ".##.....##.",
                                  "...#####..."};
// HEIGHT on MENU: a person beside a measure.
const char* const kHeightRows[] = {"..###...###", "..###....#.", "...#.....#.", ".#####...#.", "#.###.#..#.",
                                   "#.###.#..#.", "..###....#.", "..#.#....#.", "..#.#....#.", "..#.#...###"};
const char* const kSparkRows[] = {"...#...", "...#...", "..###..", "#######", "..###..", "...#...", "...#..."};
const Icon kBellIcon = makeIcon(kBellRows), kFlagIcon = makeIcon(kFlagRows), kSoundIcon = makeIcon(kSoundRows),
           kMuteIcon = makeIcon(kMuteRows), kRulerIcon = makeIcon(kRulerRows), kChestIcon = makeIcon(kChestRows),
           kFoodIcon = makeIcon(kFoodRows), kLitterIcon = makeIcon(kLitterRows), kBallIcon = makeIcon(kBallRows),
           kBoneIcon = makeIcon(kBoneRows), kWandIcon = makeIcon(kWandRows), kWalkIcon = makeIcon(kWalkRows),
           kMinusIcon = makeIcon(kMinusRows), kPlusIcon = makeIcon(kPlusRows), kCrossIcon = makeIcon(kCrossRows),
           kLeftIcon = makeIcon(kLeftRows), kRightIcon = makeIcon(kRightRows), kSparkIcon = makeIcon(kSparkRows),
           kLaterIcon = makeIcon(kLaterRows), kHeightIcon = makeIcon(kHeightRows);

// The litter box's own colours, the same on any scene.
constexpr uint16_t kSand = rgb565(0xe8d098), kSandDark = rgb565(0xc8a868), kClump = rgb565(0x8a6038),
                   kBoxBlue = rgb565(0x5878c8), kBoxEdge = rgb565(0x283868), kStink = rgb565(0x88b848);

// BACK in the bar's left third, the page's name across the rest; on hatching's DAILY GOAL and
// REMINDERS, BACK and NEXT.
void backBar(Canvas& c, const Theme& th, const ScreenState& s, const char* title, uint32_t t, Next& next) {
  if (s.screen == Screen::Menu && s.menu.hatching) {
    const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Next, kPlayIcon, "NEXT", th.accent}};
    bar(c, th, s, keys, 2, t, next);
    return;
  }
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}};
  bar(c, th, s, keys, 1, t, next, W / 3);
  c.rect(W / 3, BAR_Y + 14, 1, 50, th.faint);
  c.text(c.measureText(kBig, 2, title) <= W * 2 / 3 - 8 ? kBig : kSmall, 2, W * 2 / 3, 248, title, th.text, Align::Center);
}

bool flashing(const ScreenState& s, Key k, uint32_t t, Next& next) {
  if (s.pressed != k || !before(t, s.pressedUntilMs)) return false;
  next.at(t, s.pressedUntilMs);
  return true;
}

// A tile of MENU or CARE: a rounded panel, lit while tapped, with its icon and label (two lines for
// a second one). A tile that does nothing yet is dim, with SOON.
struct Tile {
  const Icon* icon;
  const char* label;
  const char* label2;
  uint16_t color;
  bool soon;
  const char* badge = nullptr;  // a pill in the corner: NEW on UPDATE when one is waiting
};

void tile(Canvas& c, const Theme& th, const ScreenState& s, Key k, const Tile& tl, int x, int y, int w, int h,
          int scale, uint32_t t, Next& next) {
  c.roundRect(x + 4, y + 4, w - 8, h - 8, 8, flashing(s, k, t, next) ? th.faint : th.face);
  const uint16_t ink = tl.soon ? th.faint : tl.color, words = tl.soon ? th.dim : th.text;
  const char* pill = tl.soon ? "SOON" : tl.badge;
  // A pill (SOON, NEW) moves the icon aside; a cat's MENU has four rows, whose tiles close up.
  const bool shortTile = h < 60;
  const int lines = tl.label2 ? 2 : 1;
  const int gap = shortTile ? 3 : 8;
  const int iconH = tl.icon->h * scale, textH = lines * 14;
  const int top = y + (h - iconH - gap - textH) / 2;
  const int iconX = pill ? x + w / 2 - 24 : x + w / 2;
  c.icon(*tl.icon, iconX - tl.icon->w * scale / 2, top, ink, scale);
  int base = top + iconH + gap + 10;
  c.text(kSmall, c.measureText(kSmall, 2, tl.label) <= w - 12 ? 2 : 1, x + w / 2, base, tl.label, words, Align::Center);
  if (tl.label2) c.text(kSmall, 2, x + w / 2, base + 14, tl.label2, words, Align::Center);
  if (pill) {
    const int sw = c.measureText(kSmall, 2, pill) + 10, py = shortTile ? y + 7 : y + 9;
    c.roundRect(x + w - 10 - sw, py, sw, 16, 4, th.pink);
    c.text(kSmall, 2, x + w - 10 - sw / 2, py + 13, pill, th.onHi, Align::Center);
  }
}

void grid(Canvas& c, const Theme& th, const ScreenState& s, const ScreenStyle& st, Bar b,
          Tile (*tileFor)(const ScreenState&, const ScreenStyle&, const Theme&, Key), int scale, uint32_t t, Next& next) {
  const int rows = tileRows(b);
  for (int i = 0; i < rows * 2; i++) {
    Key k = tileAt(b, i);
    if (k == Key::None) continue;
    const int y0 = i / 2 * BAR_Y / rows, y1 = (i / 2 + 1) * BAR_Y / rows;
    tile(c, th, s, k, tileFor(s, st, th, k), i % 2 * W / 2, y0, W / 2, y1 - y0, scale, t, next);
  }
}

// ---------------------------------------------------------------- MENU

Tile menuTile(const ScreenState& s, const ScreenStyle& st, const Theme& th, Key k) {
  switch (k) {
    case Key::Stats: return {&kStatsIcon, "STATS", nullptr, th.accent, false};
    case Key::Reminders: return {&kBellIcon, st.language == Language::Slovak ? "PRIPOM." : "REMINDERS", nullptr, th.hi, false};
    case Key::Goal: return {&kFlagIcon, st.language == Language::Slovak ? "DEN. CIEĽ" : "DAILY GOAL", nullptr, th.green, false};
    case Key::Units: return {&kRulerIcon, "UNITS", nullptr, th.hi, false};
    case Key::Sound:
      return {s.menu.sound ? &kSoundIcon : &kMuteIcon, s.menu.sound ? "SOUND ON" : "SOUND OFF", nullptr,
              s.menu.sound ? th.accent : th.pink, false};
    case Key::Treasures: return {&kChestIcon, "TREASURES", nullptr, th.hi, !kGamesBuilt};
    case Key::Clock: return {&kLaterIcon, "TIME", nullptr, th.accent, false};
    case Key::Height: return {&kHeightIcon, "HEIGHT", nullptr, th.green, false};
    default: return {&kMenuIcon, "", nullptr, th.text, true};
  }
}

// UNITS shows both units with the egg's own one lit, as INFO's key did.
void unitsChips(Canvas& c, const Theme& th, const ScreenStyle& st, int cx, int y) {
  static const char* const units[] = {"MI", "KM"};
  const int bw = 30, bh = 18, gap = 4;
  for (int i = 0; i < 2; i++) {
    int x = cx - bw - gap / 2 + i * (bw + gap);
    bool lit = (i == 0) == st.miles;
    c.roundRect(x, y, bw, bh, 3, lit ? th.hi : th.faint);
    if (!lit) c.roundRect(x + 2, y + 2, bw - 4, bh - 4, 2, th.face);
    c.text(kSmall, 2, x + bw / 2, y + 14, units[i], lit ? th.onHi : th.dim, Align::Center);
  }
}

void drawMenuGrid(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const Bar b = Bar::Menu;
  grid(c, th, s, st, b, menuTile, 2, t, next);
  // UNITS: the chips in place of the ruler, so the tile says which is on.
  for (int i = 0; i < tileRows(b) * 2; i++) {
    if (tileAt(b, i) != Key::Units) continue;
    const int rows = tileRows(b), x0 = i % 2 * W / 2, y0 = i / 2 * BAR_Y / rows, y1 = (i / 2 + 1) * BAR_Y / rows;
    const int iconTop = y0 + (y1 - y0 - kRulerIcon.h * 2 - 8 - 14) / 2;
    c.rect(x0 + 8, iconTop - 2, W / 2 - 16, kRulerIcon.h * 2 + 4, flashing(s, Key::Units, t, next) ? th.faint : th.face);
    unitsChips(c, th, st, x0 + W / 4, iconTop - 4);
  }
  localizationBar(c, th, s, true, t, next);
}

// ---------------------------------------------------------------- REMINDERS and a group's page

const Icon& groupIcon(Remind g) { return g == Remind::Walk ? kWalkIcon : g == Remind::Food ? kFoodIcon : kLitterIcon; }
const char* groupName(Remind g) { return g == Remind::Walk ? "WALKS" : g == Remind::Food ? "FOOD" : "LITTER BOX"; }

void drawReminders(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const Remind groups[2] = {st.pet == Pet::Cat ? Remind::Food : Remind::Walk,
                            st.pet == Pet::Cat ? Remind::Litter : Remind::Food};
  const Key keys[2] = {st.pet == Pet::Cat ? Key::RemindFood : Key::RemindWalk,
                       st.pet == Pet::Cat ? Key::RemindLitter : Key::RemindFood};
  c.icon(kBellIcon, W / 2 - c.measureText(kSmall, 2, "REMINDERS") / 2 - 30, 10, th.hi, 2);
  c.text(kSmall, 2, W / 2 + 12, 26, "REMINDERS", th.text, Align::Center);
  for (int i = 0; i < 2; i++) {
    const int h = (BAR_Y - kRemindersTop) / 2, y0 = kRemindersTop + i * h;
    const Remind g = groups[i];
    const int gi = static_cast<int>(g);
    c.roundRect(4, y0 + 3, W - 8, h - 6, 8, flashing(s, keys[i], t, next) ? th.faint : th.face);
    const Icon& icon = groupIcon(g);
    c.icon(icon, 34 - icon.w * 3 / 2, y0 + h / 2 - icon.h * 3 / 2, s.menu.on[gi] ? th.hi : th.dim, 3);
    c.text(kSmall, 2, 66, y0 + 34, groupName(g), th.text);
    char state[16];
    if (!s.menu.on[gi]) snprintf(state, sizeof(state), "OFF");
    else if (s.menu.count[gi] == 1) snprintf(state, sizeof(state), "1 TIME");
    else snprintf(state, sizeof(state), c.tr("%u TIMES"), static_cast<unsigned>(s.menu.count[gi]));
    c.text(kBig, 2, 66, y0 + 60, state, s.menu.on[gi] ? th.accent : th.dim);
    c.icon(kRightIcon, W - 24, y0 + h / 2 - 9, th.dim, 2);
  }
  backBar(c, th, s, "REMINDERS", t, next);
}

// A big square key with a sign on it, for - and +.
void signKey(Canvas& c, const Theme& th, const ScreenState& s, Key k, const Icon& sign, int x, int y, int w, int h,
             bool enabled, uint32_t t, Next& next) {
  c.roundRect(x, y, w, h, 8, flashing(s, k, t, next) ? th.faint : th.face);
  c.icon(sign, x + w / 2 - sign.w * 2, y + h / 2 - sign.h * 2, enabled ? th.text : th.faint, 4);
}

// The ON and OFF chips, the lit one the group's state.
void onOffChips(Canvas& c, const Theme& th, bool on, int right, int y) {
  static const char* const words[] = {"ON", "OFF"};
  const int bw = 40, bh = 22, gap = 4;
  for (int i = 0; i < 2; i++) {
    int x = right - 2 * bw - gap + i * (bw + gap);
    bool lit = (i == 0) == on;
    c.roundRect(x, y, bw, bh, 4, lit ? (on ? th.green : th.pink) : th.faint);
    if (!lit) c.roundRect(x + 2, y + 2, bw - 4, bh - 4, 3, th.sky);
    c.text(kSmall, 2, x + bw / 2, y + 16, words[i], lit ? th.onHi : th.dim, Align::Center);
  }
}

void drawReminder(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const MenuView& v = s.menu;
  const ReminderTimes& times = v.times;
  // Its name and switch along the top: a tap anywhere there switches it.
  if (flashing(s, Key::Toggle, t, next)) c.rect(0, 0, W, kTimeTop, th.face);
  const Icon& icon = groupIcon(v.group);
  c.icon(icon, 12, kTimeTop / 2 - icon.h, v.times.on ? th.hi : th.dim, 2);
  // LITTER BOX is too wide beside the switch: just LITTER here.
  c.text(kSmall, 2, 12 + icon.w * 2 + 8, kTimeTop / 2 + 6, v.group == Remind::Litter ? "LITTER" : groupName(v.group), th.text);
  onOffChips(c, th, times.on, W - 10, kTimeTop / 2 - 11);
  c.rect(12, kTimeTop - 1, W - 24, 1, th.faint);

  // The time - and + move, between them.
  const bool any = times.count > 0;
  signKey(c, th, s, Key::Minus, kMinusIcon, 4, kTimeTop + 6, kStepKeyW - 8, kArrowTop - kTimeTop - 12, any, t, next);
  signKey(c, th, s, Key::Plus, kPlusIcon, W - kStepKeyW + 4, kTimeTop + 6, kStepKeyW - 8, kArrowTop - kTimeTop - 12, any,
          t, next);
  const int mid = (kTimeTop + kArrowTop) / 2;
  if (any) {
    const ClockText clock = formatClockTime(times.at[v.index < times.count ? v.index : 0], st.clock24);
    uint16_t color = times.on ? th.text : th.dim;
    c.text(kBig, 3, W / 2, mid + (st.clock24 ? 10 : 4), clock.hm, color, Align::Center);
    if (*clock.period) c.text(kSmall, 2, W / 2, mid + 26, clock.period, times.on ? th.hi : th.dim, Align::Center);
  } else {
    c.text(kSmall, 2, W / 2, mid - 2, "NO TIMES", th.dim, Align::Center);
    c.text(kSmall, 2, W / 2, mid + 16, "TAP ADD", th.dim, Align::Center);
  }

  // Which of how many, with the arrows to the others.
  const int arrowsMid = (kArrowTop + BAR_Y) / 2;
  if (times.count > 1) {
    if (flashing(s, Key::PrevTime, t, next)) c.roundRect(8, kArrowTop + 6, W / 3 - 16, BAR_Y - kArrowTop - 12, 6, th.face);
    if (flashing(s, Key::NextTime, t, next))
      c.roundRect(W * 2 / 3 + 8, kArrowTop + 6, W / 3 - 16, BAR_Y - kArrowTop - 12, 6, th.face);
    c.icon(kLeftIcon, W / 6 - kLeftIcon.w, arrowsMid - kLeftIcon.h, th.text, 2);
    c.icon(kRightIcon, W * 5 / 6 - kRightIcon.w, arrowsMid - kRightIcon.h, th.text, 2);
  }
  if (any) {
    char which[24];
    snprintf(which, sizeof(which), c.tr("%d OF %u"), (v.index < times.count ? v.index : 0) + 1, static_cast<unsigned>(times.count));
    c.text(kSmall, 2, W / 2, arrowsMid + 5, which, th.dim, Align::Center);
  }

  const bool full = times.count >= ReminderTimes::kMax;
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text},
                         {Key::AddTime, kPlusIcon, "ADD", full ? th.faint : th.green},
                         {Key::RemoveTime, kCrossIcon, "REMOVE", any ? th.pink : th.faint}};
  bar(c, th, s, keys, 3, t, next);
}

void drawGoal(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const uint32_t goal = s.menu.stepGoal;
  c.icon(kFlagIcon, W / 2 - c.measureText(kSmall, 2, "DAILY GOAL") / 2 - 30, 18, th.green, 2);
  c.text(kSmall, 2, W / 2 + 12, 34, "DAILY GOAL", th.text, Align::Center);
  char number[12];
  grouped(goal, number, sizeof(number));
  c.text(kBig, 3, W / 2, 96, number, th.text, Align::Center);
  c.text(kSmall, 2, W / 2, 120, "STEPS A DAY", th.dim, Align::Center);
  const int y = kGoalKeyTop, h = BAR_Y - y - 8;
  signKey(c, th, s, Key::Minus, kMinusIcon, 8, y, W / 3 - 16, h, goal > 5000, t, next);
  signKey(c, th, s, Key::Plus, kPlusIcon, W * 2 / 3 + 8, y, W / 3 - 16, h, goal < 30000, t, next);
  c.text(kSmall, 2, W / 2, y + h / 2 - 2, "1,000", th.dim, Align::Center);
  c.text(kSmall, 2, W / 2, y + h / 2 + 14, "A TAP", th.dim, Align::Center);
  backBar(c, th, s, "GOAL", t, next);
}

// ---------------------------------------------------------------- CARE

Tile careTile(const ScreenState&, const ScreenStyle& st, const Theme& th, Key k) {
  switch (k) {
    case Key::Feed: return {&kFoodIcon, "FEED", nullptr, th.hi, false};
    case Key::Litter: return {&kLitterIcon, "CLEAN", "LITTER", th.accent, false};
    case Key::Fetch: return {&kBallIcon, "FETCH", nullptr, th.green, !kGamesBuilt};
    case Key::Play:  // each pet's toy: the dog's squeaky bone, the cat's feather on a wand
      return {st.pet == Pet::Cat ? &kWandIcon : &kBoneIcon, "PLAY", nullptr, th.pink, !kGamesBuilt};
    default: return {&kHeartIcon, "", nullptr, th.text, true};
  }
}

void drawCareGrid(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const Bar b = Bar::Care;
  grid(c, th, s, st, b, careTile, tileRows(b) > 2 ? 2 : 3, t, next);
  backBar(c, th, s, "CARE", t, next);
}

// FEED's bar once the bowl is full.
void yumBar(Canvas& c, const Theme& th) {
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  c.text(kBig, 3, W / 2, 246, "YUM!", th.hi, Align::Center);
  c.text(kSmall, 2, W / 2, 268, "FOOD CHECKED OFF", th.dim, Align::Center);
}

// The bowl in front of the pet's paws, heaped up as the egg is shaken and emptied as the pet eats.
constexpr int kBowlRows = 6;
void feedBowl(Canvas& c, const Theme& th, int fill /* of kBowlRows */) {
  const int w = 64, h = 18, x = W / 2 - w / 2, y = kPetFeet - 4;
  c.roundRect(x - 2, y - 2, w + 4, h + 4, 8, th.text);
  c.roundRect(x, y, w, h, 7, th.pink);
  c.rect(x + 4, y + 3, w - 8, 2, th.face);  // the rim's inside
  for (int i = 0; i < fill; i++) {
    const int rowW = w - 12 - i * 6;
    for (int k = 0; k < rowW; k += 6) c.rect(W / 2 - rowW / 2 + k + (i % 2) * 3, y + 3 - i * 2, 4, 2, th.kibble);
  }
}

// FEED's kibble: each handful is three pieces, a moment apart, falling from above the top of the
// screen onto the heap in the bowl. The heap grows as a handful's first piece lands.
constexpr uint32_t kFallMs = 450, kPieceGapMs = 70, kPieces = 3;
constexpr uint32_t kHandfulMs = kFallMs + (kPieces - 1) * kPieceGapMs;  // from its first piece to its last
constexpr int kBowlTop = kPetFeet - 4 + 3;  // the rim's inside, where the heap's bottom row sits

int bowlRows(uint8_t percent) { return (percent * kBowlRows + 99) / 100; }

// The handfuls still on this page, oldest first.
uint32_t firstDrop(const ScreenState& s) {
  return s.dropCount > ScreenState::kDrops ? s.dropCount - ScreenState::kDrops : 0;
}
const ScreenState::Drop& drop(const ScreenState& s, uint32_t i) { return s.drops[i % ScreenState::kDrops]; }

// What has landed in the bowl by `t`: everything, unless a handful is still on its way down.
uint8_t landed(const ScreenState& s, uint32_t t) {
  for (uint32_t i = firstDrop(s); i < s.dropCount; i++)
    if (static_cast<int32_t>(t - drop(s, i).ms) < static_cast<int32_t>(kFallMs)) return drop(s, i).from;
  return s.care.bowl;
}

// A falling piece of kibble: a round nugget, 6 x 5, shaded underneath so it shows against the pet.
void nugget(Canvas& c, const Theme& th, int x, int y) {
  const uint16_t shade = (th.kibble >> 1) & 0x7BEF;  // half as bright
  c.rect(x + 1, y, 4, 1, th.kibble);
  c.rect(x, y + 1, 6, 2, th.kibble);
  c.rect(x + 5, y + 2, 1, 1, shade);
  c.rect(x, y + 3, 6, 1, shade);
  c.rect(x + 1, y + 4, 4, 1, shade);
}

void fallingKibble(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  // Where each piece falls, across the heap: a different spot for each piece of a run of handfuls.
  static constexpr int8_t kAcross[] = {-12, 3, -5, 10, -14, 7, -1, 13, -9, 0, 12, -7};
  constexpr int kAbove = -7;  // starts just off the top of the screen
  bool falling = false;
  for (uint32_t i = firstDrop(s); i < s.dropCount; i++) {
    const ScreenState::Drop& d = drop(s, i);
    const int land = kBowlTop - 2 * bowlRows(d.to) - 3;  // on top of the heap it makes
    for (uint32_t p = 0; p < kPieces; p++) {
      const uint32_t start = d.ms + p * kPieceGapMs;
      if (static_cast<int32_t>(t - start) < 0) {  // not dropped yet
        falling = true;
        continue;
      }
      const uint32_t since = t - start;
      if (since >= kFallMs) continue;
      falling = true;
      // Falling as things do: slow at first, then faster and faster.
      const int y = kAbove + static_cast<int>(static_cast<int64_t>(land - kAbove) * since * since / (kFallMs * kFallMs));
      nugget(c, th, W / 2 - 3 + kAcross[(i * kPieces + p) % sizeof(kAcross)], y);
    }
  }
  if (falling) next.in(30);
}

// FEED while the bowl fills, and for a moment after while the last kibble lands: the pet waits by
// it, the food falls in, and the bar shows the egg shaking (or, once it's full, YUM!).
void drawShakeToFill(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const bool cat = st.pet == Pet::Cat;
  drawScene(c, art(cat ? Art::SceneCatIdle : Art::SceneIdle), t, next);
  drawPet(c, art(cat ? Art::PetCatHungry : Art::PetDog), t - s.sinceMs, next);
  feedBowl(c, th, bowlRows(landed(s, t)));
  fallingKibble(c, th, s, t, next);
  if (s.care.done) {
    yumBar(c, th);
    return;
  }
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}};
  bar(c, th, s, keys, 1, t, next, W / 3);
  c.rect(W / 3, BAR_Y + 14, 1, 50, th.faint);
  shakeHint(c, th, t, next, false);
}

void drawFeed(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  // The pet eats once the last handful is in.
  const uint32_t eatFrom = s.dropCount ? std::max(s.careDoneMs, drop(s, s.dropCount - 1).ms + kHandfulMs) : s.careDoneMs;
  if (!s.care.done || static_cast<int32_t>(t - eatFrom) < 0) {
    if (s.care.done) next.at(t, eatFrom);
    drawShakeToFill(c, s, st, th, t, next);
    return;
  }
  const bool cat = st.pet == Pet::Cat;
  const uint32_t since = t - eatFrom;
  drawScene(c, art(cat ? Art::SceneCatHappy : Art::SceneHappy), t, next);
  // Waymond eats twice through his eating clip, then sits back fed. The dog's eating clip isn't
  // in yet: her happy hops, while the bowl empties.
  const LunaSprite& eating = art(Art::PetCatEating);
  const uint32_t eatMs = cat ? 2 * eating.loop_ms : 3000;
  if (!cat) drawPet(c, art(Art::PetDogHappy), since, next);
  else if (since < eatMs) drawPet(c, eating, since, next);
  else drawPet(c, art(Art::PetCatFed), since - eatMs, next);
  const int fill = since < eatMs ? static_cast<int>(kBowlRows - since * kBowlRows / eatMs) : 0;
  if (since < eatMs) next.in(100);
  feedBowl(c, th, fill);
  yumBar(c, th);
}

// A clump of litter, with stink lines over it that waver.
void clump(Canvas& c, int cx, int cy, uint32_t t, Next& next) {
  c.roundRect(cx - 14, cy - 6, 28, 14, 6, kClump);
  c.roundRect(cx - 8, cy - 11, 16, 10, 5, kClump);
  c.rect(cx - 6, cy - 8, 4, 2, kSandDark);
  next.period(t, 250);
  const int wobble = static_cast<int>(t / 250 % 4);
  for (int l = 0; l < 3; l++) {
    const int x = cx - 10 + l * 10;
    for (int k = 0; k < 4; k++) {
      int dx = ((k + wobble + l) % 4 < 2) ? 0 : 2;
      c.rect(x + dx, cy - 24 - k * 6, 2, 5, kStink);
    }
  }
}

void sparkle(Canvas& c, const Theme& th, int cx, int cy, uint32_t t, Next& next) {
  next.period(t, 200);
  if (t / 200 % 2) c.icon(kSparkIcon, cx - 7, cy - 7, th.hi, 2);
  else c.icon(kSparkIcon, cx - 3, cy - 3, th.text, 1);
}

// The litter box, clean, small on the grass to the pet's left: what the cat sniffs once it's done.
void cleanBox(Canvas& c) {
  const int x = 8, w = 58, top = 158, bottom = 182;
  c.roundRect(x - 2, top - 2, w + 4, bottom - top + 4, 6, kBoxEdge);
  c.roundRect(x, top, w, bottom - top, 5, kBoxBlue);
  c.roundRect(x + 4, top + 3, w - 8, 7, 3, kSand);
  for (int k = 0; k < 5; k++) c.rect(x + 9 + k * 9, top + 5 + (k * 3) % 4, 2, 2, kSandDark);
}

void drawLitter(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  if (s.care.done) {  // all clean: Waymond sniffs the box and hops (the dog hops), and it sparkles
    const uint32_t since = t - s.careDoneMs;
    const bool cat = st.pet == Pet::Cat;
    drawScene(c, art(cat ? Art::SceneCatHappy : Art::SceneHappy), t, next);
    const LunaSprite& sniff = art(Art::PetCatSniffBox);
    if (!cat) {
      drawPet(c, art(Art::PetDogHappy), since, next);
    } else {
      cleanBox(c);
      if (since < sniff.loop_ms) drawPet(c, sniff, since, next);
      else drawPet(c, art(Art::PetCatHappy), since - sniff.loop_ms, next);
    }
    sparkle(c, th, 40, 60, t, next);
    sparkle(c, th, 200, 48, t + 100, next);
    sparkle(c, th, 30, 150, t + 150, next);
    sparkle(c, th, 210, 140, t + 50, next);
    c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
    c.rect(0, BAR_Y, W, 2, th.faint);
    c.text(kBig, 2, W / 2, 246, "ALL CLEAN!", th.hi, Align::Center);
    c.text(kSmall, 2, W / 2, 268, "LITTER CHECKED OFF", th.dim, Align::Center);
    return;
  }
  c.fill(th.sky);
  c.rect(0, 176, W, BAR_Y - 176, th.face);
  c.text(kSmall, 2, W / 2, 30, "TAP EACH CLUMP", th.text, Align::Center);
  c.text(kSmall, 2, W / 2, 48, "TO SCOOP IT", th.dim, Align::Center);
  // The box: blue sides round a bed of litter.
  const int x0 = 10, x1 = W - 10, top = 112, bottom = 186;
  c.roundRect(x0 - 2, top - 2, x1 - x0 + 4, bottom - top + 4, 10, kBoxEdge);
  c.roundRect(x0, top, x1 - x0, bottom - top, 9, kBoxBlue);
  c.roundRect(x0 + 8, top + 6, x1 - x0 - 16, 30, 6, kSand);
  for (int k = 0; k < 18; k++) c.rect(x0 + 16 + k * 11, top + 12 + (k * 7) % 18, 2, 2, kSandDark);
  for (int i = 0; i < 3; i++) {
    const int cx = W / 6 + i * W / 3, cy = top + 22;
    if (s.care.clumps & (1u << i)) clump(c, cx, cy, t, next);
    else sparkle(c, th, cx, cy - 6, t + i * 70, next);
  }
  backBar(c, th, s, "SCOOP", t, next);
}

// ---------------------------------------------------------------- a reminder ringing

}  // namespace

// A speech bubble: mint in the scene's ink, with a tail from its bottom edge at tailX, stepping
// down towards the pet's head (left or right, as `dir` says).
void speech(Canvas& c, const Theme& th, int x, int y, int w, int h, int tailX, int dir) {
  for (int k = 0; k < 3; k++) {  // the tail, three steps of it
    const int tw = 12 - k * 4, tx = tailX + dir * k * 4;
    c.rect(tx - 2, y + h - 2 + k * 4, tw + 4, 6, th.shadow);
  }
  c.roundRect(x - 2, y - 2, w + 4, h + 4, 10, th.shadow);
  c.roundRect(x, y, w, h, 8, th.mint);
  for (int k = 0; k < 3; k++) {
    const int tw = 12 - k * 4, tx = tailX + dir * k * 4;
    c.rect(tx, y + h - 2 + k * 4, tw, 4, th.mint);
  }
}

namespace {

const char* ringWords(Remind g) { return g == Remind::Walk ? "WALK TIME!" : g == Remind::Food ? "FEED ME!" : "LITTER BOX!"; }

}  // namespace

// The pet asks: its waiting scene, a bubble along the top with the group's icon and what it wants,
// bobbing, and the keys that answer it (a walk is BOOT held, as ever).
void drawRing(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const bool cat = st.pet == Pet::Cat;
  const Remind g = s.ring.group;
  const uint32_t since = t - s.sinceMs;
  // Until Codex's asking clips come: the cat hungry or cross, the dog hopping.
  drawScene(c, art(cat ? Art::SceneCatIdle : Art::SceneIdle), t, next);
  drawPet(c, art(cat ? (g == Remind::Litter ? Art::PetCatSad : Art::PetCatHungry) : Art::PetDogHappy), since, next);
  next.period(since, 400);
  const int bob = since / 400 % 2 ? 3 : 0;
  const int x = 10, y = 6 + bob, w = W - 20, h = 50;
  speech(c, th, x, y, w, h, W / 2 - 6, -1);
  const Icon& icon = groupIcon(g);
  const char* words = ringWords(g);
  const int tw = c.measureText(kBig, 2, words);
  const int scale = icon.w * 3 + 10 + tw <= w - 20 ? 3 : 2, iw = icon.w * scale, gap = scale * 3;  // LITTER BOX! is wide
  const int left = W / 2 - (iw + gap + tw) / 2;
  c.icon(icon, left, y + h / 2 - icon.h * scale / 2, th.pink, scale);
  c.text(kBig, 2, left + iw + gap, y + h / 2 + 8, words, th.shadow);
  if (g == Remind::Walk) {
    const BarKey keys[] = {{Key::None, kWalkIcon, "HOLD BOOT", th.hi}, {Key::Later, kLaterIcon, "LATER", th.dim}};
    bar(c, th, s, keys, 2, t, next);
    buttonTag(c, th, kBootRow, "WALK", th.panel);
  } else {
    const BarKey keys[] = {g == Remind::Food ? BarKey{Key::Feed, kFoodIcon, "FEED", th.hi}
                                             : BarKey{Key::Litter, kLitterIcon, "CLEAN", th.accent},
                           {Key::Later, kLaterIcon, "LATER", th.dim}};
    bar(c, th, s, keys, 2, t, next);
  }
  holdFeedback(c, th, s, t, next);
}

// On the home screen while a reminder waits: a small bubble by the pet's head with each waiting
// group's icon, bobbing, its top at `top`: the cat's is under his mood bar.
void careBubble(Canvas& c, const Theme& th, uint8_t careDue, uint32_t t, Next& next, int top) {
  static const Remind order[] = {Remind::Walk, Remind::Food, Remind::Litter};
  int n = 0;
  for (Remind g : order) n += careDue >> static_cast<int>(g) & 1;
  if (!n) return;
  next.period(t, 500);
  const int bob = t / 500 % 2 ? 2 : 0;
  const int iconW = 26, gap = 6, w = 12 + n * iconW + (n - 1) * gap + 12, h = 30;
  const int x = W - 8 - w, y = top + bob;
  speech(c, th, x, y, w, h, x + 6, -1);
  int ix = x + 8;
  for (Remind g : order) {
    if (!(careDue >> static_cast<int>(g) & 1)) continue;
    const Icon& icon = groupIcon(g);
    c.icon(icon, ix + (iconW - icon.w * 2) / 2, y + h / 2 - icon.h, th.pink, 2);
    ix += iconW + gap;
  }
  c.text(kBig, 2, x + w - 10, y + h / 2 + 8, "!", th.shadow, Align::Center);
}

// Two independent settings, with the selected chip highlighted and each half of its row tappable.
void localeChoice(Canvas& c, const Theme& th, const ScreenState& s, Key key, const char* label,
                  const char* sample, int sampleSize, int col, int y, bool selected, uint32_t t, Next& next) {
  const int x = 6 + col * (W / 2), w = W / 2 - 12, h = 42;
  c.roundRect(x, y, w, h, 6, selected ? th.hi : th.faint);
  if (!selected) c.roundRect(x + 2, y + 2, w - 4, h - 4, 5, flashing(s, key, t, next) ? th.faint : th.face);
  const int size = c.measureText(kSmall, 2, label) <= w - 6 ? 2 : 1;
  c.text(kSmall, size, x + w / 2, y + (sample ? 17 : 26), label, selected ? th.onHi : th.text, Align::Center);
  if (sample) c.text(kSmall, sampleSize, x + w / 2, y + 35, sample, selected ? th.onHi : th.dim, Align::Center);
}

void drawLocalization(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  c.text(kSmall, 2, W / 2, 26, "LOCALIZATION", th.text, Align::Center);
  c.text(kSmall, 2, W / 2, 59, "LANGUAGE", th.dim, Align::Center);
  localeChoice(c, th, s, Key::LanguageEnglish, "EN", "ENGLISH", 1, 0, 69, st.language == Language::English, t, next);
  localeChoice(c, th, s, Key::LanguageSlovak, "SK", "SLOVENČINA", 1, 1, 69, st.language == Language::Slovak, t, next);
  c.text(kSmall, 2, W / 2, 139, "TIME FORMAT", th.dim, Align::Center);
  localeChoice(c, th, s, Key::Clock12h, "12 H", "8:30 PM", 2, 0, 149, !st.clock24, t, next);
  localeChoice(c, th, s, Key::Clock24h, "24 H", "20:30", 2, 1, 149, st.clock24, t, next);
  backBar(c, th, s, st.pet == Pet::Unset ? "INFO" : "MENU 2/2", t, next);
}

void drawMenu(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  c.fill(th.sky);
  switch (s.menu.page) {
    case MenuPage::Menu: drawMenuGrid(c, s, st, th, t, next); break;
    case MenuPage::Localization: drawLocalization(c, s, st, th, t, next); break;
    case MenuPage::Reminders: drawReminders(c, s, st, th, t, next); break;
    case MenuPage::Reminder: drawReminder(c, s, st, th, t, next); break;
    case MenuPage::Goal: drawGoal(c, s, th, t, next); break;
  }
  holdFeedback(c, th, s, t, next);
}

void drawCare(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  switch (s.care.page) {
    case CarePage::Care:
      c.fill(th.sky);
      drawCareGrid(c, s, st, th, t, next);
      break;
    case CarePage::Feed: drawFeed(c, s, st, th, t, next); break;
    case CarePage::Litter: drawLitter(c, s, st, th, t, next); break;
  }
  holdFeedback(c, th, s, t, next);
}

}  // namespace kit
}  // namespace luna
