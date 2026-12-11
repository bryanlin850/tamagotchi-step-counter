// ui.h
// What each screen shows. The app logic fills these in; a Ui draws them: src/hw/screen_ui on the
// 240 x 280 screen (pixels from src/core/screens) and src/hw/serial_ui as text over USB.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "care.h"
#include "device_config.h"
#include "finds.h"
#include "game.h"
#include "mood.h"
#include "networks.h"
#include "ota.h"
#include "pairing.h"
#include "stats.h"
#include "sync.h"
#include "toys.h"

namespace luna {

struct IdleView {
  size_t queued;            // walks waiting for upload
  int batteryPct;           // -1 = unknown
  uint32_t sinceLastWalkS;  // UINT32_MAX = no walk yet
  SyncOutcome lastSync;
  bool clockValid;
  int32_t localTimeS;  // seconds since local midnight, -1 when the clock is not set
  float todayM;        // walked so far today
  Mood mood;           // from the time between walks, or for a cat from his mood bar
  uint8_t moodBlocks = 0;  // a cat's mood bar (mood.h): 0 to kCatMoodBlocks
  // A cat's care just done (FETCH, PLAY, FEED or CLEAN), on the first view after it: the home screen's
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
  // A cat's day: steps so far towards the goal.
  uint32_t stepsToday = 0;
  uint32_t stepGoal = 0;
  bool moving = false;  // steps came in over the last few seconds: the cat trots
  uint32_t stepMs = 0;  // while he trots, the pace he keeps step with (WalkingView::stepMs); 0 = not known
  bool fed = false;     // the first view since the goal was met with nobody looking: FED!
  bool refresh = false; // the same idle screen with new numbers: a sync badge and FED! stay
  uint32_t streak = 0;  // days in a row that kept the streak (goal met or mood bar full), today's included
  // From the nudge hour on (DeviceConfig::nudgeHour, when the backend's evening nudge may come) with a
  // streak to lose and today not kept yet: a "!" on the flame.
  bool streakAtRisk = false;
  int32_t fedAtS = -1;  // local seconds since midnight when today's goal was met; -1 = not known
  bool charging = false;  // on the charger (battery.h): a bolt, not batteryPct, which reads high
  bool chargeMe = false;  // the cat says CHARGE ME! (App: kLowBatteryPct down, until 18 %)
  // An update is ready (ota.h): UPDATE READY across the top, or minimised to a dot on MENU.
  UpdateNotice update = UpdateNotice::None;
  // Reminders that came and nothing has checked off yet (rings.h), a bit for each Remind: a bubble
  // over the pet, and a mark on CARE for food or the litter box.
  uint8_t careDue = 0;
  // Not paired (App::unhatched): the egg, SHAKE TO HATCH, and how far the shakes have cracked it,
  // in percent of the shakes that open setup mode.
  bool unhatched = false;
  uint8_t hatch = 0;
  // A cat whose hatched look (cat_pack.h) hasn't come yet: the egg again, HATCHING, cracked as far as
  // its download has got (catPct, percent; -1 when none is going on).
  bool catHatching = false;
  int8_t catPct = -1;
};
// The cracks an unhatched egg's shakes make: one from a third of the way, a second from two thirds
// (percent of the shakes that hatch it, as IdleView::hatch).
constexpr uint8_t kFirstCrackPct = 34, kSecondCrackPct = 67;

struct WalkingView {
  uint32_t elapsedS;
  uint32_t steps;
  float distanceM;
  int batteryPct;
  bool charging = false;
  bool moving = true;  // a step in the last few seconds: the dog walks; else it stands, as on idle
  uint32_t stepMs = 0;  // the owner's pace, ms from step to step (StepCounter::stepMs); 0 = not known yet
};

struct SummaryView {
  uint32_t durationS;
  uint32_t steps;
  float distanceM;
  bool saved;  // false when the walk was too short to keep
  uint32_t noStepsMin = 0;  // the walk ended itself after this many minutes with no step; 0 = BOOT ended it
};

struct StatsView {
  Totals today;
  Totals week;  // the last seven local days, today included
  Totals allTime;
  size_t queued;
  Totals days[DeviceStats::kDays];  // six days ago ... today
  int weekday;                      // today, 0 = Sunday; -1 when the clock is not set
  bool allTimePage;                 // the all-time totals instead of the week's bars
  // A cat's: steps each day towards that day's goal (six days ago ... today), and all time.
  uint32_t daySteps[DeviceStats::kDays] = {};
  uint32_t dayGoal[DeviceStats::kDays] = {};  // 0 = no row that day
  uint32_t streak = 0, bestStreak = 0, daysMet = 0, daysCounted = 0;
  uint32_t totalSteps = 0;
  float totalM = 0;
  size_t daysQueued = 0;  // finished days waiting to go up
};

struct InfoView {
  const char* deviceId;
  const char* firmware;
  int batteryPct;
  SyncOutcome lastSync;
  uint32_t sinceSyncS;  // UINT32_MAX = no sync known (none since power-on, and none in flash the clock can date)
  size_t queued;
  size_t savedNetworks;
  char lastNetwork[kSsidMax];  // the one the last sync joined, "" before the first
  bool charging = false;
  bool pair = true;  // the PAIR box; an unhatched egg has none (only a shake opens setup mode)
};

// Setup mode: the pairing code, the name the phone lists, and how far the phone has got.
struct SetupView {
  char code[kCodeMax];
  char radioName[kRadioNameMax];
  SetupStep step;
  bool wrongCode;
  bool notFound;            // JoinFailed: the network wasn't there
  bool noAnswer;            // JoinFailed: the router never let the egg in
  bool noInternet;          // JoinFailed: joined, but nothing answered from there (with none of the three, a wrong password)
  char network[kSsidMax];   // the one the phone sent, "" before
  bool counting;            // no phone is connected, so setup mode ends by itself after
  uint32_t msLeft;          // this long, as of when the view was sent
};

// A find (finds.h) being shown: the pet finds it (its find clip), holds it up (its present clip),
// then a card with the item big, its name, NEW! the first time or how many there are now. A tap
// closes the card, or brings the next find when more are waiting (the cat's, from the pocket).
struct FindView {
  Pet pet = Pet::Dog;
  uint8_t item = 0;
  bool gold = false;    // a cat's gold copy of it (finds.h's pickGold)
  bool isNew = false;
  uint16_t count = 0;   // how many of it there are now, this one included
  uint8_t goalPct = 0;  // the cat's: the share of the goal it came at; 0 for a dog's walk
  uint8_t more = 0;     // finds still to show after this one
  int kinds = 0;        // different items found so far, for "7 OF 15"
  bool cardNow = false; // straight to the card (the next of several, or a tap during the clips)
};

// TREASURES (from MENU): each of the pet's items with how many it has, under it, the ones it hasn't
// found as a dim ?, 10 to a page in treasureOrder (finds.h). A tap on one names it; with more than
// one page, the arrows either side of the title go to the others. A cat's (toys.h) instead show each
// side by side with its gold one, 9 pairs a page, in treasureOrder too (treasuresShown), with what is left
// of each under it: a gold one he hasn't got is the toy's shadow. A tap on any he has found but the
// star opens its trade card (`trade`; TRADE in the bar opens it again), which trades 10 for a gold
// copy and is greyed with fewer.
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
// never runs out) and what it gives in its corner, then a ? for each of the game's treasures not
// found yet. A tap on one with any left starts the game.
constexpr int kMaxPickerToys = 1 + 2 * kMaxItems;
struct ToysView {
  Pet pet = Pet::Dog;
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
  int missingCount = 0;               // the game's treasures not found yet: a ? each, after the toys
  int missing[kMaxItems] = {};
  bool gameDone = false;  // the game has given its 3 today: every toy +0
};

// MENU (the home bar's left key, and a BOOT press) and its pages: STATS opens from it, REMINDERS lists
// the pet's reminder groups, each with a page of its own (on or off, and its times), and the cat's
// DAILY GOAL has a page; UNITS and SOUND switch in place.
enum class MenuPage : uint8_t { Menu, Reminders, Reminder, Goal };
struct MenuView {
  MenuPage page = MenuPage::Menu;
  bool sound = true;      // SOUND: on, or every beep and ring muted
  uint32_t stepGoal = 0;  // a cat's DAILY GOAL
  // REMINDERS: each group's switch and how many times it has (walk, food, litter).
  bool on[kRemindGroups] = {};
  uint8_t count[kRemindGroups] = {};
  // A group's page: its times, and which of them - and + move.
  Remind group = Remind::Food;
  ReminderTimes times{};
  int index = 0;
  bool updateReady = false;  // UPDATE has NEW on it
};

// CARE (the home bar's middle key) and what it starts: FEED and, for a cat, CLEAN LITTER, which
// check a reminder off, and FETCH and PLAY (game.h).
enum class CarePage : uint8_t { Care, Feed, Litter };
// A reminder ringing (rings.h): the pet asks for it, with its sound, on a screen of its own. FEED
// or CLEAN from there checks it off; LATER (or a press) leaves it waiting, with a bubble on the
// home screen until something checks it off or the hour is up. A walk is asked for: BOOT held
// starts one.
struct RingView {
  Remind group = Remind::Food;
};
struct CareView {
  CarePage page = CarePage::Care;
  // CLEAN LITTER: the clumps still in the box (bit i is clump i), then the happy ending once none are.
  uint8_t clumps = 0;
  bool done = false;
  uint8_t bowl = 0;  // FEED: how full the shakes have made the bowl, in percent; full, the pet eats
};

// UPDATE (a MENU tile, or a tap on the home screen's UPDATE READY) and an install (ota.h). The page
// shows what is on offer, or that nothing is; an install goes through the rest in order and ends by
// restarting the egg into the new firmware, which syncs to confirm itself and says it is done.
enum class UpdateStage : uint8_t {
  // The page (Mode::Update).
  Offer,     // an update is ready: its version and notes, plug in first, the battery's verdict
  UpToDate,  // nothing newer is known: CHECK asks the backend
  NoSlot,    // this egg's flash has no spare slot: one more USB flash first
  Done,      // the new firmware confirmed itself
  Stopped,   // an install ended without installing (error says why); TRY AGAIN resumes it
  Undone,    // the new firmware didn't confirm, or kept crashing, and the egg went back (error)
  // An install (Mode::Updating).
  Checking,      // a sync for the download link (or, from CHECK, for the latest offer)
  Downloading,   // done of size bytes
  Reconnecting,  // Wi-Fi dropped mid-download
  Verifying,     // the slot read back against the SHA-256
  Restarting,    // into the new firmware
  Finishing,     // the new firmware's first start: a sync to confirm it
};
// UPDATE FAILED's report (otaReported): going up now, sent, or to go with the next sync that gets
// through.
enum class UpdateReport : uint8_t { None, Sending, Sent, Later };
struct UpdateView {
  UpdateStage stage = UpdateStage::UpToDate;
  char version[kOtaVersionMax] = "";  // the offer's; when Done, the one now running
  char running[kOtaVersionMax] = "";  // this firmware's
  char notes[kOtaNotesMax] = "";
  uint32_t size = 0, done = 0;        // bytes
  UpdatePower power = UpdatePower::Ok;
  int batteryPct = -1;
  OtaError error = OtaError::None;    // Stopped and Undone: why
  bool checking = false;              // UpToDate: CHECK's sync is going on
  bool checked = false;               // UpToDate: a CHECK just now; checkOutcome says how it went
  SyncOutcome checkOutcome = SyncOutcome::Never;
  bool devBuild = false;              // build 0: never offered one, so UpToDate has no CHECK
  UpdateReport report = UpdateReport::None;  // Stopped and Undone
};

// How the screens show the owner's choices: the pet and its name, from the app, and the distance
// unit, set on the egg (UNITS on MENU). Each pet has its own art, colours and
// words; an egg that doesn't know its pet yet shows neither.
struct ScreenStyle {
  char petName[DeviceConfig::kPetNameMax] = "Luna";
  bool miles = false;
  Pet pet = Pet::Dog;
  // The home screen's tags by the two side buttons say what each does (WALK or MENU, and SYNC)
  // instead of naming it, BOOT and PWR.
  bool buttonActions = false;
};

// The touch bar along the bottom of the screen, from kBarTop down: MENU, CARE and INFO on the idle
// screen, BACK and the second page on stats, BACK and SYNC (now) on info, CANCEL on setup, BACK on
// MENU, CARE and their pages, and on a reminder group's page ADD and REMOVE too; BACK (or LATER) and
// UPDATE (or CHECK, TRY AGAIN) on UPDATE, OK across the bar once an update is done or undone,
// and STOP during an install. The info screen's
// PAIR box, with a finger's room around it, is a key too, and on the idle screen so is everything
// above the bar: a tap on the pet pets it. Above the bar MENU and CARE are grids of tiles (two
// across, kMenuRows and kCareRows down), REMINDERS has a row per group, a group's page has its
// switch along the top, - and + either side of its time and the arrows to the other times below,
// DAILY GOAL has - and +, and CLEAN LITTER a clump in each third of the box. Touch only counts
// while the screen is lit. A new key goes last, with its name in SerialUi::keyPressed
// (src/hw/serial_ui.cpp) and that file's static_assert moved to it.
enum class Key {
  None, Stats, Pet, Info, Back, Page, SyncNow, Units, Pair, Cancel,
  Menu, Care, Reminders, Goal, Sound, Treasures, Feed, Litter, Fetch, Play,
  RemindWalk, RemindFood, RemindLitter, Toggle, Minus, Plus, PrevTime, NextTime, AddTime, RemoveTime,
  Clump1, Clump2, Clump3,
  Toys,  // a game's TOYS, in the corner opposite BACK
  PrevPage, NextPage,  // TREASURES' and TOYS' arrows, with more than one page
  Update, Install, Stop,
  Later,  // a ring put off
  Trade,  // TREASURES: a treasure's trade, and its card's TRADE
};
enum class Bar {
  None, Home, Stats, Info, Setup,
  MenuDog, MenuCat, CareDog, CareCat,
  RemindersDog, RemindersCat, Reminder, Goal, Feed, Litter,
  Game, Find, Treasures,  // a game's BACK in the corner, a find's card (all of it), TREASURES' BACK
  GameToys, Toys,         // a game with TOYS in the other corner, and the TOYS page's BACK
  HomeBanner, Update, Updating, UpdateOk,
  FeedShake,  // FEED while the bowl fills: only BACK; once it's full, Feed (a tap anywhere ends it)
  RingFood, RingLitter, RingWalk,  // a reminder ringing: its keys
  HomeEgg, InfoEgg,  // an unhatched egg's home (INFO, and SHAKE beside it) and INFO (BACK, no PAIR box)
  Picker,  // a cat's toy picker: its toys, BACK, and the next page
  TradeCard,  // a treasure's trade card: BACK and TRADE
  TreasurePairs,  // a cat's TREASURES: as Treasures, its page arrows only above the pairs
};
constexpr int kScreenW = 240, kScreenH = 280;
constexpr int kBarTop = 200;
constexpr int kPairTop = 44, kPairBottom = 114;
// MENU's and CARE's tiles, two across; the cat's MENU has a fourth row for UPDATE.
constexpr int kMenuRows = 3, kCareRows = 2;
// The home screen's UPDATE READY banner: a tap from here down to kBannerBottom opens UPDATE.
constexpr int kBannerTop = 22, kBannerBottom = 60;
// A reminder group's page: the switch above kTimeTop, - and + either side of the time down to
// kArrowTop, the arrows to the other times below it.
constexpr int kTimeTop = 64, kArrowTop = 140, kStepKeyW = 64;
// DAILY GOAL: - and + from here down to the bar; above them only the goal itself.
constexpr int kGoalKeyTop = 134;
// CLEAN LITTER: the clumps are taps from here down to the bar, a third of the width each.
constexpr int kLitterTop = 96;
constexpr uint32_t kSwitchOffHoldMs = 5000;  // PWR held this long switches it off
constexpr uint32_t kSwitchingOffMs = 2500;   // SWITCHING OFF shows this long before the screen goes dark
// A cat's (mock/cat-screens.html).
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
// A cat's TREASURES (Bryan, 8 December 2026): each treasure side by side with its gold one, a pair
// to a place, 3 places a row, 3 rows, a count under each tile; the page's arrows either side of its
// title, above them. treasuresShown says which goes where.
constexpr int kGoldPairCols = 3, kGoldPairRows = 3, kGoldPairCell = 36, kGoldPairGap = 2;
constexpr int kGoldPairW = 2 * kGoldPairCell + kGoldPairGap;
constexpr int kGoldPairPitchX = 79, kGoldPairPitchY = 51, kGoldPairTop = 42;
constexpr int kGoldPairLeft = (kScreenW - (kGoldPairCols - 1) * kGoldPairPitchX - kGoldPairW) / 2;
constexpr int kGoldPairsPerPage = kGoldPairCols * kGoldPairRows;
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
// The place on a cat's TREASURES page under a touch (0 to kGoldPairsPerPage - 1), either tile of its pair
// or its counts, or -1.
int pairAt(int x, int y);
inline int pairPages(int places) {
  return places <= kGoldPairsPerPage ? 1 : (places + kGoldPairsPerPage - 1) / kGoldPairsPerPage;
}
// Whether TREASURES counts the item as found: it, or for a cat what it stands in for (goldSource).
bool treasureFound(Pet pet, const TreasuresView& v, int item);
// TREASURES' items in the order it shows them, and how many: treasureOrder (finds.h), for a dog and
// for a cat (Bryan, 8 December 2026: not most to least after all).
int treasuresShown(Pet pet, const TreasuresView& v, int out[kMaxItems]);
// The place on a picker page under a touch (0 to kPickerPerPage - 1), its count below it too, or -1.
int pickerAt(int x, int y);
inline int pickerPages(int toys) { return toys <= kPickerPerPage ? 1 : (toys + kPickerPerPage - 1) / kPickerPerPage; }
// How many pages `places` take, at least one.
inline int treasurePages(int places) {
  return places <= kTreasuresPerPage ? 1 : (places + kTreasuresPerPage - 1) / kTreasuresPerPage;
}
// MENU's and CARE's tiles, two across, left to right and top to bottom; Key::None leaves a place
// empty. How many rows the bar's grid has (0 for other bars), and
// the tile at place i, from 0 to 2 * rows - 1.
int tileRows(Bar bar);
Key tileAt(Bar bar, int i);

class Ui {
 public:
  virtual ~Ui() = default;
  virtual void showIdle(const IdleView& v) = 0;
  virtual void showWalking(const WalkingView& v) = 0;
  virtual void showSummary(const SummaryView& v) = 0;
  virtual void showStats(const StatsView& v) = 0;
  virtual void showInfo(const InfoView& v) = 0;
  virtual void showSetup(const SetupView& v) = 0;
  virtual void showSyncing() = 0;
  virtual void showSyncResult(const SyncResult& r) = 0;
  virtual void showPowerOff() = 0;
  // The dog's name or the distance unit changed; screens drawn from now on use the new one.
  virtual void setStyle(const ScreenStyle& s) = 0;
  // A key on the touch bar was tapped; called before the app acts on it.
  virtual void keyPressed(Key k) = 0;
  // How long BOOT has been held towards starting or ending a walk; 0 once it is let go or the
  // long press has fired.
  virtual void showHold(uint32_t heldMs) = 0;
  // How long PWR has been held towards syncing (when let go after a second) and switching off;
  // 0 once it is let go.
  virtual void showOffHold(uint32_t heldMs) = 0;
  // PWR was held 5 s (or a cat's battery is flat): the egg is about to switch off, a cat's day saved.
  virtual void showSwitchingOff() = 0;
  // CARE's games: the game as it is now, sent on every pass of the loop while one is up.
  virtual void showGame(const GameView& v) = 0;
  // Something the pet found, from the start of its reveal.
  virtual void showFind(const FindView& v) = 0;
  virtual void showTreasures(const TreasuresView& v) = 0;
  virtual void showToys(const ToysView& v) = 0;
  // MENU and its pages; CARE and its actions.
  virtual void showMenu(const MenuView& v) = 0;
  virtual void showCare(const CareView& v) = 0;
  // UPDATE and an install (ota.h).
  virtual void showUpdate(const UpdateView& v) = 0;
  // A reminder ringing (rings.h).
  virtual void showRing(const RingView& v) = 0;
};

}  // namespace luna
