// ui.h
// What each screen shows. The app logic fills these in; a Ui draws them: src/hw/screen_ui on the
// 240 x 280 screen (pixels from src/core/screens) and src/hw/serial_ui as text over USB.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../art/lunasprite.h"
#include "care.h"
#include "device_config.h"
#include "finds.h"
#include "game.h"
#include "mood.h"
#include "stats.h"
#include "toys.h"

namespace luna {

struct IdleView {
  int batteryPct = -1;        // -1 = unknown
  bool clockValid = false;
  int32_t localTimeS = -1;    // seconds since local midnight, -1 when the clock is not set
  float todayM = 0;           // walked so far today
  Mood mood = Mood::Content;  // from his mood bar
  uint8_t moodBlocks = 0;     // his mood bar (mood.h): 0 to kCatMoodBlocks
  // His care just done (FETCH, PLAY, FEED or CLEAN), on the first view after it: the home screen's
  // +1 moment. gainHearts: the blocks it added (FEED and CLEAN 1 the day's first time, a game what
  // its toy gave, up to 3; 0 shows +0 and "already" on the ground line). gainBlink: how many of the
  // bar's top blocks are new, which blink before they stay. A game's toy (gainToy, not its own) is
  // shown under +N, used up (gainLeft copies left) or kept.
  bool gain = false;
  CatCare gainKind = CatCare::Fetch;
  uint8_t gainHearts = 0;
  uint8_t gainBlink = 0;
  Toy gainToy{};
  int16_t gainLeft = 0;
  // His day: steps so far towards the goal.
  uint32_t stepsToday = 0;
  uint32_t stepGoal = 0;
  bool moving = false;  // steps came in over the last few seconds: the cat trots
  uint32_t stepMs = 0;  // while he trots, the pace he keeps step with; 0 = not known
  bool fed = false;     // the first view since the goal was met with nobody looking: FED!
  bool refresh = false; // the same idle screen with new numbers: FED! stays
  uint32_t streak = 0;  // days in a row that kept the streak (goal met or mood bar full), today's included
  // From 6 PM on (App::kStreakWarnHour) with a streak to lose and today not kept yet: a "!" on the flame.
  bool streakAtRisk = false;
  int32_t fedAtS = -1;  // local seconds since midnight when today's goal was met; -1 = not known
  bool charging = false;  // on the charger (battery.h): a bolt, not batteryPct, which reads high
  bool chargeMe = false;  // the cat says CHARGE ME! (App: kLowBatteryPct down, until 18 %)
  // Reminders that came and nothing has checked off yet (rings.h), a bit for each Remind: a bubble
  // over the cat, and a mark on CARE.
  uint8_t careDue = 0;
  // Not hatched yet (App::unhatched): the egg, SHAKE TO HATCH, and how far the shakes have cracked
  // it, in percent of the shakes that hatch it.
  bool unhatched = false;
  uint8_t hatch = 0;
  // A cat whose clips (cat_pack.h) are still being drawn: the egg on his sunny ground, HATCHING,
  // cracked as far as the drawing has got (catPct, percent). The touch bar has no keys meanwhile.
  bool catHatching = false;
  int8_t catPct = -1;
};
// The cracks the egg shows: one from a third of the way, a second from two thirds (percent, as
// IdleView::hatch and catPct).
constexpr uint8_t kFirstCrackPct = 34, kSecondCrackPct = 67;

struct StatsView {
  int weekday = -1;           // today, 0 = Sunday; -1 when the clock is not set
  bool allTimePage = false;   // the all-time totals instead of the week's bars
  // Steps each day towards that day's goal (six days ago ... today), and all time.
  uint32_t daySteps[DeviceStats::kDays] = {};
  uint32_t dayGoal[DeviceStats::kDays] = {};  // 0 = no row that day
  uint32_t streak = 0, bestStreak = 0, daysMet = 0, daysCounted = 0;
  uint32_t totalSteps = 0;
  float totalM = 0;
};

// INFO: the firmware, the battery and how long he has been around; RESET EGG starts over with a new
// cat, once asked whether to.
struct InfoView {
  const char* firmware = "";
  int batteryPct = -1;
  bool charging = false;
  bool hatched = false;     // RESET EGG, once there is a cat to reset
  bool ageKnown = false;    // daysOld is set (the clock was set when he hatched, and is now)
  uint32_t daysOld = 0;     // days since he hatched, 0 on the day he did
  uint32_t totalSteps = 0;
  bool resetAsk = false;    // RESET EGG's question is up
};

// Hatching (App): MEET YOUR CAT and its two questions, his bow tie, then the owner's settings: the
// daily goal and reminders (MENU's own pages), height, date and time. HEIGHT, DATE and TIME open
// from MENU too, and DATE and TIME at switch-on when the clock lost the time.
enum class SetupPage : uint8_t { Meet, AskReroll, AskKeep, Bow, Height, Date, Time };
enum class SetupFrom : uint8_t {
  Hatching,   // BACK and NEXT
  Menu,       // BACK and SAVE
  ClockLost,  // SET only
};
struct SetupView {
  SetupPage page = SetupPage::Meet;
  SetupFrom from = SetupFrom::Hatching;
  // MEET, its questions and the bow tie: the cat as drawn so far (frame_count 0 until his first
  // frame is in), the rerolls left and the bow tie picked.
  LunaSprite cat{};
  int rerollsLeft = 0;
  int bow = 0;
  // HEIGHT, in feet and inches or in centimetres.
  bool metric = false;
  uint16_t heightCm = 165;
  uint8_t feet = 5, inches = 5;
  // DATE and TIME.
  uint16_t year = 2026;
  uint8_t month = 1, day = 1, hour = 12, minute = 0;
};

// A find (finds.h) being shown: the pet finds it (its find clip), holds it up (its present clip),
// then a card with the item big, its name, NEW! the first time or how many there are now. A tap
// closes the card, or brings the next find when more are waiting (the cat's, from the pocket).
struct FindView {
  Pet pet = Pet::Cat;
  uint8_t item = 0;
  bool isNew = false;
  uint16_t count = 0;   // how many of it there are now, this one included
  uint8_t goalPct = 0;  // the cat's: the share of the goal it came at; 0 for a dog's walk
  uint8_t more = 0;     // finds still to show after this one
  int kinds = 0;        // different items found so far, for "7 OF 15"
  bool cardNow = false; // straight to the card (the next of several, or a tap during the clips)
};

// TREASURES (from MENU): each of the pet's items with how many it has, under it, the ones it hasn't
// found as a dim ?, 10 to a page in treasureOrder (finds.h). A tap on one names it; with more than
// one page, the arrows either side of the title go to the others. A cat's (toys.h) count what is
// left (its gold copy, sparkles and all, once only gold is left); one with 10 or more left can be traded
// (TRADE in the bar, then its card: `trade`) for a gold copy.
struct TreasuresView {
  uint16_t counts[kMaxItems] = {};  // found, by item number
  uint16_t left[kMaxItems] = {};    // a cat's: copies left, and gold ones
  uint16_t gold[kMaxItems] = {};
  bool cat = false;
  int selected = -1;  // the item last tapped, by number; -1 = none
  int page = 0;
  bool trade = false;   // the selected one's trade card is up
  bool traded = false;  // it was just traded: its gold copy shows in the bar
};

// A game's TOYS (its button, once some of its toys are found): the game's own toy, then each of the
// pet's items that is a toy for it, the ones not found yet as a dim ?, paged as TREASURES is. A tap
// on a found one picks it.
//
// A cat's picker (toys.h) instead, before each of his games: his own toy, the gold ones he has and
// the game's treasures he has found, 6 to a page, each with how many are left under it (his own
// never runs out) and what it gives in its corner. A tap on one with any left starts the game.
constexpr int kMaxPickerToys = 1 + 2 * kMaxItems;
struct ToysView {
  Pet pet = Pet::Cat;
  GameKind kind = GameKind::Fetch;
  int inUse = -1;     // kNoToy (finds.h) for the game's own
  uint16_t counts[kMaxItems] = {};
  int locked = -1;    // one not found yet that was tapped, named in the bar; -1 = none
  int page = 0;
  bool picker = false;
  int toyCount = 0;
  Toy toys[kMaxPickerToys] = {};
  int16_t left[kMaxPickerToys] = {};  // kNoCount for his own
  uint8_t worth[kMaxPickerToys] = {}; // hearts it gives now
  bool gameDone = false;  // the game has given its 3 today: every toy +0
};


// MENU (the home bar's left key, and a BOOT press) and its pages: STATS, TREASURES, HEIGHT and TIME
// open from it, REMINDERS lists the reminder groups, each with a page of its own (on or off, and its
// times), and DAILY GOAL has a page; UNITS and SOUND switch in place. Hatching shows DAILY GOAL and
// REMINDERS too (`hatching`), with BACK and NEXT in the bar.
enum class MenuPage : uint8_t { Menu, Reminders, Reminder, Goal, Localization };
struct MenuView {
  MenuPage page = MenuPage::Menu;
  bool hatching = false;
  bool fromInfo = false;  // the second page opened from an unhatched egg's INFO: its key is BACK, not PREV
  bool sound = true;      // SOUND: on, or every beep and ring muted
  uint32_t stepGoal = 0;  // DAILY GOAL
  // REMINDERS: each group's switch and how many times it has (walk, food, litter).
  bool on[kRemindGroups] = {};
  uint8_t count[kRemindGroups] = {};
  uint16_t first[kRemindGroups] = {};  // the first time of each, minutes since midnight
  // A group's page: its times, and which of them - and + move.
  Remind group = Remind::Food;
  ReminderTimes times{};
  int index = 0;
};

// CARE (the home bar's middle key) and what it starts: FEED and CLEAN LITTER, which check a reminder
// off, and FETCH and PLAY (game.h).
enum class CarePage : uint8_t { Care, Feed, Litter };
// A reminder ringing (rings.h): the cat asks for it, with its sound, on a screen of its own. FEED
// or CLEAN from there checks it off; LATER (or a press) leaves it waiting, with a bubble on the
// home screen until something checks it off or the hour is up.
struct RingView {
  Remind group = Remind::Food;
};
struct CareView {
  CarePage page = CarePage::Care;
  // CLEAN LITTER: the clumps still in the box (bit i is clump i), then the happy ending once none are.
  uint8_t clumps = 0;
  bool done = false;
  uint8_t bowl = 0;  // FEED: how full the shakes have made the bowl, in percent; full, the cat eats
};

// How the screens show the owner's choices: the pet (the cat, or the egg before he hatches) and the
// distance unit, set on the egg (UNITS on MENU).
struct ScreenStyle {
  bool miles = false;
  Pet pet = Pet::Cat;
  // The home screen's tags by the two side buttons say what each does (MENU, SLEEP) instead of
  // naming them, BOOT and PWR.
  bool buttonActions = false;
  Language language = Language::English;
  bool clock24 = false;
};

// The touch bar along the bottom of the screen, from kBarTop down: MENU, CARE and INFO on the idle
// screen, BACK and the second page on stats, BACK and RESET EGG on INFO, BACK on MENU, CARE and
// their pages, and on a reminder group's page ADD and REMOVE too. Hatching's pages have their own
// (REROLL and KEEP, BACK and NEXT). Above the bar MENU and CARE are grids of tiles (two across,
// kMenuRows and kCareRows down), REMINDERS has a row per group, a group's page has its switch along
// the top, - and + either side of its time and the arrows to the other times below, DAILY GOAL has
// - and +, CLEAN LITTER a clump in each third of the box, and HEIGHT, DATE and TIME a + over and a
// - under each number. On the idle screen everything above the bar is a key too: a tap on the cat
// pets him. Touch only counts while the screen is lit. A new key goes last, with its name in
// SerialUi::keyPressed (src/hw/serial_ui.cpp) and that file's static_assert moved to it.
enum class Key {
  None, Stats, Pet, Info, Back, Page, Units,
  Menu, Care, Reminders, Goal, Sound, Treasures, Feed, Litter, Fetch, Play,
  RemindWalk, RemindFood, RemindLitter, Toggle, Minus, Plus, PrevTime, NextTime, AddTime, RemoveTime,
  Clump1, Clump2, Clump3,
  Toys,  // a game's TOYS, in the corner opposite BACK
  PrevPage, NextPage,  // TREASURES' and TOYS' arrows, with more than one page
  Later,  // a ring put off
  Trade,  // TREASURES: a treasure's trade, and its card's TRADE
  // Hatching, and the pages it shares with MENU.
  Reroll, Keep, Yes, BowTie, Next, HeightUnits, Up0, Up1, Up2, Down0, Down1, Down2,
  Reset,   // INFO's RESET EGG
  Clock,   // MENU's TIME
  Height,  // MENU's HEIGHT
  Localization,  // MENU and unhatched INFO's second settings page
  Language, ClockFormat,  // MENU's second page: two toggles, like UNITS
};
enum class Bar {
  None, Home, Stats, Info, ResetAsk,
  Menu, Care, Reminders, Reminder, Goal, Feed, Litter,
  Game, Find, Treasures,  // a game's BACK in the corner, a find's card (all of it), TREASURES' BACK
  GameToys, Toys,         // a game with TOYS in the other corner, and the TOYS page's BACK
  FeedShake,  // FEED while the bowl fills: only BACK; once it's full, Feed (a tap anywhere ends it)
  RingFood, RingLitter,   // a reminder ringing: its keys
  HomeEgg,  // the egg before hatching: INFO, and SHAKE beside it
  Picker,  // a cat's toy picker: its toys, BACK, and the next page
  TradeCard,  // a treasure's trade card: BACK and TRADE
  Hatching,  // the egg cracking as his clips are drawn: no keys
  // Hatching's pages.
  Meet, Ask, Bow, RemindersSetup, GoalSetup,
  // HEIGHT (feet and inches, or centimetres), DATE and TIME, wherever they opened from.
  HeightFtIn, HeightCm, Date, Time,
  InfoEgg,  // the unhatched egg can choose its language before setup
  Localization, Time24,
};
constexpr int kScreenW = 240, kScreenH = 280;
constexpr int kBarTop = 200;
// MENU's and CARE's tiles, two across.
constexpr int kMenuRows = 4, kCareRows = 2;
// A reminder group's page: the switch above kTimeTop, - and + either side of the time down to
// kArrowTop, the arrows to the other times below it.
constexpr int kTimeTop = 64, kArrowTop = 140, kStepKeyW = 64;
// DAILY GOAL: - and + from here down to the bar; above them only the goal itself.
constexpr int kGoalKeyTop = 134;
constexpr int kRemindersTop = 40;  // REMINDERS: the title above the two groups
// CLEAN LITTER: the clumps are taps from here down to the bar, a third of the width each.
constexpr int kLitterTop = 96;
// HEIGHT, DATE and TIME: the units switch along the top (HEIGHT's), a + key over each number and a -
// key under it.
constexpr int kUnitsBottom = 34;
constexpr int kSpinUpTop = 38, kSpinUpBottom = 84, kSpinDownTop = 150, kSpinDownBottom = 196;
// The bow tie page: the bow ties in the bar's left two thirds, 5 across and 2 down, NEXT in its last
// third.
constexpr int kBowCols = 5, kBowRows = 2, kBowAreaW = kScreenW * 2 / 3;
// The bow tie under a touch on that page, or -1.
int bowAt(int x, int y);
constexpr uint32_t kSwitchOffHoldMs = 5000;  // PWR held this long switches it off
constexpr uint32_t kSwitchingOffMs = 2500;   // SWITCHING OFF shows this long before the screen goes dark
constexpr uint32_t kFedShowMs = 7000;        // FED! when the goal is reached, then back to idle
constexpr uint32_t kGainShowMs = 4000;       // +1 by the cat after his care, and "already" on the ground line
constexpr uint32_t kGainBlinkMs = 1600;      // the new block blinks this long first, kGainBlinkStepMs on and off
constexpr uint32_t kGainBlinkStepMs = 200;
constexpr int kLowBatteryPct = 15;           // the cat says CHARGE ME! at this or under
// A game's BACK, in the bottom left corner, and TOYS in the bottom right (the rest is the field):
// pills 4 px in from the sides, high enough to clear the panel's rounded corners. A tap counts a
// little wider and higher than a pill.
constexpr int kGamePillX = 4, kGamePillW = 80, kGamePillTop = 232, kGamePillH = 30;
constexpr int kGameBackW = kGamePillX + kGamePillW + 4, kGameBackTop = kGamePillTop - 8;
// TREASURES: 5 items a row, 2 rows, above the touch bar, each with how many under it (Bryan, 26
// November 2026: a count in the corner was easy to miss); a page's arrows are either side of its
// title, above the rows.
constexpr int kTreasureCols = 5, kTreasureRows = 2, kTreasureCell = 44, kTreasureGap = 2;
constexpr int kTreasureRowPitch = kTreasureCell + 26;  // the cell and its count
constexpr int kTreasuresPerPage = kTreasureCols * kTreasureRows;
constexpr int kPageArrowW = 48;
constexpr int kTreasureLeft = (kScreenW - kTreasureCols * kTreasureCell - (kTreasureCols - 1) * kTreasureGap) / 2;
constexpr int kTreasureTop = 60;
// A cat's toy picker: 3 big tiles a row, 2 rows, each with how many are left under it; BACK and the
// next page in the bar.
constexpr int kPickerCols = 3, kPickerRows = 2, kPickerCell = 50, kPickerPitchX = 76, kPickerRowPitch = 70;
constexpr int kPickerPerPage = kPickerCols * kPickerRows;
constexpr int kPickerLeft = (kScreenW - (kPickerCols - 1) * kPickerPitchX - kPickerCell) / 2;
constexpr int kPickerTop = 58;
// The key under a touch at (x, y), in screen pixels with (0, 0) at the top left. A game's BACK and
// TREASURES' are Key::Back; anywhere on a find's card closes it, as Key::Back.
Key keyAt(Bar bar, int x, int y);
// The place on a TREASURES page under a touch (0 to kTreasuresPerPage - 1), or -1. A TOYS page's
// places are the same, in the same order.
int treasureAt(int x, int y);
// The place on a picker page under a touch (0 to kPickerPerPage - 1), its count below it too, or -1.
int pickerAt(int x, int y);
inline int pickerPages(int toys) { return toys <= kPickerPerPage ? 1 : (toys + kPickerPerPage - 1) / kPickerPerPage; }
// How many pages `places` take, at least one.
inline int treasurePages(int places) {
  return places <= kTreasuresPerPage ? 1 : (places + kTreasuresPerPage - 1) / kTreasuresPerPage;
}
// MENU's and CARE's tiles (Bar::Menu and Bar::Care), two across, left to right and top to
// bottom; Key::None leaves a place empty. How many rows the bar's grid has (0 for other bars), and
// the tile at place i, from 0 to 2 * rows - 1.
int tileRows(Bar bar);
Key tileAt(Bar bar, int i);


class Ui {
 public:
  virtual ~Ui() = default;
  virtual void showIdle(const IdleView& v) = 0;
  virtual void showStats(const StatsView& v) = 0;
  virtual void showInfo(const InfoView& v) = 0;
  virtual void showPowerOff() = 0;
  // The distance unit or the pet changed; screens drawn from now on use the new one.
  virtual void setStyle(const ScreenStyle& s) = 0;
  // A key on the touch bar was tapped; called before the app acts on it.
  virtual void keyPressed(Key k) = 0;
  // How long PWR has been held towards switching off; 0 once it is let go.
  virtual void showOffHold(uint32_t heldMs) = 0;
  // PWR was held 5 s (or the battery is flat): the egg is about to switch off, the day saved.
  virtual void showSwitchingOff() = 0;
  // CARE's games: the game as it is now, sent on every pass of the loop while one is up.
  virtual void showGame(const GameView& v) = 0;
  // Something the cat found, from the start of its reveal.
  virtual void showFind(const FindView& v) = 0;
  virtual void showTreasures(const TreasuresView& v) = 0;
  virtual void showToys(const ToysView& v) = 0;
  // MENU and its pages; CARE and its actions.
  virtual void showMenu(const MenuView& v) = 0;
  virtual void showCare(const CareView& v) = 0;
  // A reminder ringing (rings.h).
  virtual void showRing(const RingView& v) = 0;
  // Hatching's pages, and HEIGHT, DATE and TIME.
  virtual void showSetup(const SetupView& v) = 0;
};

}  // namespace luna
