// app.h
// The egg's state machine. This is the cat egg on its own: no app, no Wi-Fi, no Bluetooth. Everything
// it knows it was told on its own screen.
//
//   EGG --shaken with the screen lit, as long as FEED's shake--> MEET YOUR CAT
//   MEET --REROLL (3 a hatching)--> ARE YOU SURE YOU WANT TO REROLL? --REROLL--> MEET, a new cat
//        --KEEP--> ARE YOU SURE YOU WANT TO KEEP THIS CAT? --KEEP--> BOW TIE --NEXT--> DAILY GOAL
//   DAILY GOAL --NEXT--> REMINDERS --NEXT--> HEIGHT --NEXT--> DATE --NEXT--> TIME --NEXT--> HATCHING
//   HATCHING (the egg cracks on his sunny ground as his clips are drawn) --> IDLE, with his chime
//   On hatching's pages BACK goes to the page before (not from the bow tie: he is kept by then).
//
//   IDLE --BOOT press or MENU key--> MENU --STATS, TREASURES, REMINDERS, DAILY GOAL, TIME, HEIGHT
//          \--CARE key--> CARE --FEED--> FEED --4 s or a tap--> IDLE
//          |                   \--CLEAN LITTER--> LITTER --all scooped--> IDLE
//          |                   \--FETCH, PLAY--> the games (game.h)
//          \--a reminder's time--> RING --FEED, CLEAN--> FEED, LITTER
//          |                          \--LATER, a press, 60 s untouched--> IDLE
//          \--INFO key--> INFO --RESET EGG--> ARE YOU SURE? --RESET--> EGG (his steps stay)
//   On MENU, CARE, INFO and every page off them: BACK goes up a level, a BOOT or PWR press goes home.
//   Anywhere but hatching: PWR held 5 s --> SWITCHING OFF --2.5 s--> OFF (from 1 s the touch bar says
//   to keep holding).
//
// The egg's clock runs while it has power; switched off (or flat) it can lose the time. At switch-on
// with the time lost, DATE and TIME come up first to set it again (the steps of the day go on).
//
// A hatched cat counts his owner's steps all day into his step log (step_log.h), from switch-on to
// switch-off, and never switches himself off: with the screen dark the egg light-sleeps between the
// step counter's reads. Today's row is saved every 10 minutes while steps come in, and the whole log
// at midnight and before switching off. The day's goal reached chirps and shows FED! for 7 s, then
// or the next time the screen lights. At 3 % battery he saves and switches the egg off. An egg not
// hatched yet counts nothing and switches itself off after 2 minutes dark.
//
// Buttons: any press on a dark screen only lights it. In IDLE a BOOT press opens MENU. The touch bar
// along the bottom of the screen only works while it is lit. PWR on the home screen darkens it;
// 30 seconds of inactivity also darkens the screen and returns home (setup pages stay where they were).
//
// Care (care.h): the reminder groups (food, the litter box) and the daily goal are changed on the egg:
// a group's page switches it on or off, moves a time by 30 minutes a tap, adds a time an hour after
// the last and removes one; the goal goes from 5,000 to 30,000 in steps of 1,000. FEED (the bowl
// fills, the cat eats) and CLEAN LITTER (scoop the three clumps) check a reminder off.
//
// Rings (rings.h): on the home screen, lit or dark, the latest of a reminder group's times that has
// come rings once, in the hour after it, unless a check-off skips it. The screen lights on RING and
// the cat asks with his own recording, again every 20 s up to three times; FEED or CLEAN there checks
// it off as on CARE. LATER, a press or a minute untouched leaves it waiting: a bubble over him on the
// home screen and a mark on CARE, until a check-off or the end of the hour. With SOUND off a ring is
// silent but still lights the screen.
//
// On the charger the battery percentage reads high (battery.h), so while the egg sees it charging
// the screens show a bolt instead.
#pragma once

#include <stdint.h>

#include "battery.h"
#include "button.h"
#include "care.h"
#include "cat_pack.h"
#include "cat_roller.h"
#include "cat_studio.h"
#include "device_config.h"
#include "finds.h"
#include "game.h"
#include "hal.h"
#include "step_log.h"
#include "ui.h"

namespace luna {

enum class Mode { Idle, Stats, Info, SwitchingOff, Off, Menu, Care, Reminders, Reminder, Goal, Feed, Litter, Game, Find,
                  Treasures, Toys, Ring, Picker, Setup, Hatching, Localization };
const char* modeName(Mode m);

struct Touch {
  bool down = false;
  int16_t x = 0, y = 0;  // screen pixels, (0, 0) at the top left as the egg hangs
};

struct Inputs {
  bool bootDown;
  bool pwrDown;
  Touch touch{};
};

struct Identity {
  const char* firmware;
  uint32_t buildTime = 0;  // when the firmware was built, as the egg's clock counts: DATE's first guess
};

struct AppDeps {
  Clock& clock;
  StepCounter& steps;
  Storage& storage;
  Board& board;
  Ui& ui;
  CatStudio& studio;
};

class App {
 public:
  static constexpr uint32_t kScreenTimeoutMs = 30000;
  static constexpr uint32_t kIdlePowerOffMs = 120000;  // an egg not hatched yet, dark this long
  static constexpr uint32_t kStepPollMs = 60000;  // with the screen dark
  static constexpr uint32_t kRefreshMs = 1000;    // his idle screen, while lit
  static constexpr uint32_t kTouchGapMs = 60;     // a touch chip sample can drop out mid-touch
  static constexpr uint32_t kDayPollMs = 1000;            // steps into the log, whenever awake
  static constexpr int32_t kStreakWarnHour = 18;          // from 6 PM, a "!" on a streak today hasn't kept
  static constexpr uint32_t kTodaySaveMs = 10 * 60000;    // while steps come in
  static constexpr uint32_t kTimeSaveMs = 10 * 60000;     // the clock's time, for DATE after it is lost
  static constexpr uint32_t kMovingMs = 3000;             // steps this recent: the cat trots
  static constexpr uint32_t kBatteryCheckMs = 60000;
  static constexpr int kChargeMeClearPct = 18;  // CHARGE ME! goes at this or over, so it can't flicker
  static constexpr int kFlatBatteryPct = 3;     // two readings at or under it: save and off
  static constexpr uint32_t kChargeReadMs = 5000;  // a battery reading for ChargeWatch, while awake
  // After the buzzer or a busy screen the battery is still recovering this long: its readings can't be
  // the low a plug-in is measured from, or the recovery looks like a charger (Bryan, 2026-11-26).
  static constexpr uint32_t kLoadSettleMs = 30000;
  // FEED: shaking the egg fills the bowl (shake_detector.h); a full bowl checks food off and he eats.
  static constexpr uint32_t kFeedJolts = 28;           // about four seconds of a brisk shake (Bryan)
  static constexpr uint32_t kHatchJolts = kFeedJolts;  // the egg: as long a shake hatches it
  static constexpr uint32_t kShakePollMs = 100;      // the accelerometer, read this often meanwhile
  static constexpr uint32_t kFeedMs = 4000;          // then he eats this long
  static constexpr uint32_t kLitterDoneMs = 2500;    // CLEAN LITTER, once the last clump is scooped
  static constexpr uint32_t kMinStepGoal = 5000, kMaxStepGoal = 30000, kStepGoalStep = 1000;
  static constexpr uint32_t kDefaultStepGoal = 10000;
  // HEIGHT: 3 ft to 7 ft 11 in, or 90 to 240 cm; 5 ft 5 in (165 cm) to start.
  static constexpr int kMinHeightCm = 90, kMaxHeightCm = 240, kDefaultHeightCm = 165;
  static constexpr int kMinFeet = 3, kMaxFeet = 7;
  // HATCHING: the egg cracks with the drawing, and takes at least this long about it.
  static constexpr uint32_t kHatchMinMs = 4000;
  static constexpr uint32_t kPreviewLetGoMs = 1000;  // into hatching, when the MEET preview is let go of
  static constexpr uint32_t kSetupRefreshMs = 100;  // MEET, while his frames come in
  // Games and finds.
  static constexpr uint32_t kGameFrameMs = 20;  // the game's view to the screen, at most this often
  static constexpr int kMaxReveals = 4;         // finds waiting to be shown; more drop the oldest
  // Rings (rings.h).
  static constexpr uint32_t kRingRepeatMs = 20000;  // the sound again, while nobody answers
  static constexpr int kRingPlays = 3;
  static constexpr uint32_t kRingLitMs = 60000;     // the ring's screen, before it goes dark

  App(const AppDeps& deps, const Identity& id) : d_(deps), id_(id) {}
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  // pwrHeldAtBoot: the PWR press that switched the board on is still down. usbAtBoot: the board
  // started on USB power, so it is on the charger.
  void begin(uint32_t nowMs, bool pwrHeldAtBoot, bool usbAtBoot = false);
  void update(uint32_t nowMs, const Inputs& in);

  Mode mode() const { return mode_; }
  bool screenOn() const { return screenOn_; }
  // True while a tap would do something, so the touch chip only needs reading then.
  bool touchActive() const;
  // True when the processor can light-sleep until a button or the next step poll wakes it.
  bool canSleep() const;
  uint32_t sleepBudgetMs(uint32_t nowMs) const;

  const DeviceConfig& config() const { return config_; }
  const StepLog& stepLog() const { return log_; }
  bool counting() const { return counting_; }
  bool hatched() const { return hatch_.stage == HatchSave::Hatched; }
  const HatchSave& hatchSave() const { return hatch_; }
  bool charging() const { return charge_.charging(); }
  const ChargeWatch::Change& chargeChange() const { return charge_.lastChange(); }
  const CareState& care() const { return care_; }

  // Games and finds (app_games.cpp). FETCH and PLAY start a game; TREASURES shows what he has
  // found. BACK, or a BOOT or PWR press, goes back.
  void startGame(GameKind kind, uint32_t nowMs);
  void openTreasures(uint32_t nowMs);
  const Game& game() const { return game_; }
  const FindLog& finds() const { return finds_; }
  const ToyBox& toys() const { return toys_; }

 private:
  using Event = Button::Event;

  bool cat() const { return config_.pet == Pet::Cat; }
  bool unhatched() const { return hatch_.stage == HatchSave::Egg; }
  Key tapped(const Touch& t, uint32_t nowMs);
  void beep(Beep b);       // the buzzer, noting the load for watchCharge
  bool loadedMode() const;  // a game, a find, FEED, LITTER, the toys or treasures, a reminder ringing
  int batteryPct() const;  // level_'s median, or a reading now when it has none
  bool chargeMeShown();    // updates chargeMe_
  void powerOff();
  void setMode(Mode m, uint32_t nowMs);
  void wake(uint32_t nowMs);
  void darken();
  void sleepDisplay();
  void render(uint32_t nowMs);
  IdleView idleView();
  Event holdPwr(Event p, uint32_t nowMs);
  void endPwrHold();
  void switchOff(uint32_t nowMs);
  void applyStyle();
  void toggleUnits(uint32_t nowMs);
  void setLanguage(Language language, uint32_t nowMs);
  void setClock24(bool clock24, uint32_t nowMs);
  void watchCharge(uint32_t nowMs);
  // The home-like screens: MENU, CARE, INFO and the pages off them, where PWR holds count as on the
  // home screen. A dark screen goes back home from them.
  bool homeLike(Mode m) const;
  Bar barFor(Mode m) const;
  // Care.
  MenuView menuView() const;
  CareView careView() const;
  void toggleSound(uint32_t nowMs);
  void applySound();
  void openReminder(Remind r, uint32_t nowMs);
  void editReminder(Key key, uint32_t nowMs);
  void stepGoal(int dir, uint32_t nowMs);
  void startFeed(uint32_t nowMs);
  void pollShakes(uint32_t nowMs);
  void endShakes();
  bool fed() const { return bowl_ >= kFeedJolts; }
  void startLitter(uint32_t nowMs);
  void scoop(int clump, uint32_t nowMs);
  void checkOff(CareKind k);
  void saveCare();
  void updateMenus(uint32_t nowMs, Event b, Event p, Key key);

  // Hatching (the end of app.cpp).
  bool hatchShaking() const { return mode_ == Mode::Idle && unhatched() && screenOn_; }
  void updateEgg(uint32_t nowMs, Event b, Event p, Key key);
  void pollHatch(uint32_t nowMs);
  uint64_t randomSeed();
  void rollNew();          // a new cat on MEET, never one shown this hatching
  void startChoosing(uint32_t nowMs);
  void openSetup(SetupPage page, SetupFrom from, uint32_t nowMs);
  void updateSetup(uint32_t nowMs, Event b, Event p, Key key);
  void setupNext(uint32_t nowMs);  // NEXT on hatching's DAILY GOAL, REMINDERS, HEIGHT, DATE or TIME
  void setupBack(uint32_t nowMs);
  SetupView setupView();
  void spinHeight(Key key);
  void spinClock(Key key);
  void loadClockFields();  // DATE and TIME start from the clock, else the last time saved, else the build's
  void saveClock();
  void startHatching(uint32_t nowMs);
  void updateHatching(uint32_t nowMs);
  int hatchingPct(uint32_t nowMs) const;
  void hatchDone(uint32_t nowMs);
  void saveHatch();
  void resetEgg(uint32_t nowMs);
  // His pack: the one kept in flash, read at switch-on (drawn again from his recipe if it is gone),
  // and swapping what the screens draw.
  void loadCat(uint32_t nowMs);
  void useCat(uint8_t* bytes, size_t len, const CatPack* pack);
  void dropCat();
  void freeOldCats();  // with none drawn, both slots let go: room for a new cat's drawing
  bool keepPack(uint32_t nowMs);  // the studio's pack, checked, saved and drawn; false when none or bad
  void packLater(const uint8_t* bytes, size_t len);  // find and present, if the pack still owes them

  // Rings.
  bool remindsOn() const;  // any group on, with a time
  int64_t localSeconds();
  int64_t lastCheck(Remind g, int64_t offsetS) const;  // local seconds, 0 for none
  uint8_t careDue();
  bool startRing(uint32_t nowMs);
  void playRing(uint32_t nowMs);
  int32_t today();
  LocalNow localNow();
  // His day.
  void startCounting(uint32_t nowMs);
  void pollDay(uint32_t nowMs);
  void reachedGoal(uint32_t nowMs);
  // The day keeps his streak (catKeepsStreak: the goal met, or his mood bar filled from what the day
  // earned). Kept with today's row, whatever the goal becomes later.
  void checkFull(uint32_t nowMs);
  void updateCat(uint32_t nowMs, bool idle, bool pressing);
  bool flatBatteryOff(uint32_t nowMs, bool pressing);
  // Games and finds (app_games.cpp).
  bool inGames() const {
    return mode_ == Mode::Game || mode_ == Mode::Find || mode_ == Mode::Treasures || mode_ == Mode::Toys ||
           mode_ == Mode::Picker;
  }
  void updateGame(uint32_t nowMs, Event boot, Event pwr, Key key);
  void updateFind(uint32_t nowMs, Event boot, Event pwr, Key key);
  void updateTreasures(uint32_t nowMs, Event boot, Event pwr, Key key);
  void updateToys(uint32_t nowMs, Event boot, Event pwr, Key key);
  void openToys(uint32_t nowMs);
  void backToGame(uint32_t nowMs);
  void giveToy(uint32_t nowMs);  // the toy picked for the game, onto the game
  void backFromGame(uint32_t nowMs);
  // His games (toys.h): the picker first, then the game with the toy picked on it; leaving it
  // (however) settles what it was worth.
  void openPicker(GameKind kind, uint32_t nowMs);
  void updatePicker(uint32_t nowMs, Event boot, Event pwr, Key key);
  void playToy(const Toy& toy, uint32_t nowMs);
  bool settleGame();  // true when it gave hearts or kept a treasure: the home screen says so
  void trade(uint32_t nowMs);
  void backFromTreasures(uint32_t nowMs);
  void findsForGoal();
  void addFind(const Find& f, bool clockValid);
  int pickFind(Pet pet);
  bool revealDue() const;
  void afterKeysForFinds(uint32_t nowMs);
  void startReveal(uint32_t nowMs);
  void endReveals(uint32_t nowMs);
  TreasuresView treasuresView() const;
  ToysView toysView();

  AppDeps d_;
  Identity id_;
  Mode mode_ = Mode::Idle;
  Button boot_, pwr_;
  bool bootWoke_ = false, pwrWoke_ = false;
  bool screenOn_ = false;
  bool touching_ = false;
  uint32_t lastTouchMs_ = 0;
  bool pwrHere_ = false;       // the PWR press now down began on a screen where holding it counts
  uint32_t pwrHeldMs_ = 0;     // that press so far
  bool offHoldShown_ = false;  // its prompt is up
  bool statsAllTime_ = false;
  bool infoResetAsk_ = false;  // RESET EGG's question is up on INFO
  uint32_t lastInputMs_ = 0;
  uint32_t lastRenderMs_ = 0;

  DeviceConfig config_;
  HatchSave hatch_;

  // His day.
  StepLog log_;
  bool counting_ = false;
  uint32_t dayRaw_ = 0;        // the step counter's count at the last poll
  uint32_t lastDayPollMs_ = 0;
  bool stepsSeen_ = false;     // lastStepMs_ is set
  uint32_t lastStepMs_ = 0;
  bool todayDirty_ = false;    // today's row has steps flash hasn't
  uint32_t todaySavedMs_ = 0;
  uint32_t timeSavedMs_ = 0;
  bool fedPending_ = false;    // the goal was met; FED! the next time the screen lights
  uint32_t fedUntilMs_ = 0;    // FED! is up until then; 0 = it is not up
  int32_t fedAtS_ = -1;        // when today's goal was met, local seconds since midnight
  // His care today that his mood bar counts (mood.h), a careBit each, on local day careDay_ (-1 with
  // the clock unset). FEED and CLEAN also count from the latest check-off. FETCH and PLAY count their
  // hearts instead (toys.h), which are kept in flash.
  uint8_t careDone_ = 0;
  int32_t careDay_ = INT32_MIN;
  uint8_t careDoneToday();
  bool markCare(CatCare c);  // true for the day's first of its kind
  // The home screen's +N moment, for the next view of it: which care, the blocks it added, and a
  // game's toy and how many are left of it.
  bool gainPending_ = false;
  CatCare gainKind_ = CatCare::Fetch;
  uint8_t gainHearts_ = 0;
  Toy gainToy_{};
  int16_t gainLeft_ = 0;
  uint32_t gainAtMs_ = 0;
  static constexpr uint32_t kGainWaitMs = 10000;  // not shown if the home screen comes up later than this
  void careGain(CatCare c);
  void gainAtHome(CatCare c, uint8_t hearts, uint32_t nowMs, Toy toy = Toy{}, int left = 0);
  uint8_t gameHeartsToday();
  uint32_t offAtMs_ = 0;       // SWITCHING OFF ends then
  uint32_t batteryCheckedMs_ = 0;
  int flatReadings_ = 0;
  ChargeWatch charge_;
  uint32_t loadedUntilMs_ = 0;  // readings before this are under load or recovering from it
  BatteryLevel level_;     // the last minute's readings: what batteryPct() goes by
  bool chargeMe_ = false;  // CHARGE ME! showing: from kLowBatteryPct down, until kChargeMeClearPct
  bool chargeRead_ = false;    // chargeReadMs_ is set
  uint32_t chargeReadMs_ = 0;
  uint32_t nowMs_ = 0;         // as of the latest update()

  // Care.
  CareState care_;
  Remind editGroup_ = Remind::Food;  // the group whose page is open
  int editIndex_ = 0;                // the time its - and + move
  uint8_t clumps_ = 0;               // CLEAN LITTER: the clumps still in the box
  uint32_t careUntilMs_ = 0;         // FEED, or CLEAN LITTER's ending, goes home then
  uint32_t bowl_ = 0;                // FEED: the shakes so far, up to kFeedJolts
  bool shaking_ = false;             // FEED, or the egg, has the step counter counting shakes
  uint32_t shakes_ = 0;              // the egg's shakes so far, up to kHatchJolts
  uint32_t shakePollMs_ = 0;

  // Hatching.
  bool menuHatching_ = false;  // DAILY GOAL and REMINDERS are hatching's pages, not MENU's
  SetupPage setupPage_ = SetupPage::Meet;
  SetupFrom setupFrom_ = SetupFrom::Hatching;
  static constexpr int kShownMax = 1 + kRerolls;
  // The cat on MEET, and the one kept, as the app names it (catLookJson), as saved.
  static constexpr size_t kLookJsonBytes = 512;
  char lookJson_[kLookJsonBytes] = {};
  void saveLook();
  void lookBow(int bow);
  CatLook shown_[kShownMax];  // the cats MEET has shown this hatching, the newest last
  int shownCount_ = 0;
  uint32_t previewSerial_ = 0;
  int heightCm_ = kDefaultHeightCm;  // HEIGHT while it is up
  bool metric_ = false;
  uint16_t year_ = 2026;            // DATE and TIME while they are up
  uint8_t month_ = 1, day_ = 1, hour_ = 12, minute_ = 0;
  uint32_t hatchStartMs_ = 0;
  bool hatchCracked_[2] = {};       // HATCHING's two cracks have chimed
  int shownHatchPct_ = -1;
  bool previewLetGo_ = false;       // the MEET preview's memory given back, on this hatching          // how far cracked HATCHING was last drawn
  // His pack, in two slots used in turn: the one drawn now, and the one before it, kept until the
  // next swap in case the screen task is still drawing from it (a slot is never written while the
  // screens may be told to draw it). The drawn one's slot (-1: none).
  struct CatArt {
    uint8_t* bytes = nullptr;
    CatPack pack{};
  };
  CatArt cat_[2];
  int catSlot_ = -1;
  int catNext_ = 0;
  bool laterPending_ = false;  // find and present being drawn into his pack in the background
  bool repainting_ = false;  // his pack was lost and is being drawn again: HATCHING on the home screen

  // Games and finds.
  Game game_;
  bool gameTouchIgnored_ = false;  // the touch that started the game, until it lifts
  bool tapNew_ = false;            // this update's touch is a fresh tap, at tapX_, tapY_
  int16_t tapX_ = 0, tapY_ = 0;
  int16_t touchX_ = 0, touchY_ = 0;  // the finger, while touching_
  uint32_t gameFrameMs_ = 0;
  FindLog finds_;
  uint32_t lastCatFindAt_ = 0;  // the newest goal find's time, so the next is a second later
  FindView reveals_[kMaxReveals];  // finds not shown yet, oldest first
  int revealCount_ = 0;
  FindView revealing_{};           // the one on the screen
  uint32_t revealMs_ = 0;          // when it started
  uint32_t cardAtMs_ = 0;          // when its card came up, or comes up
  bool revealBeeped_ = false;
  int revealsLit_ = 0;             // of those, the ones there when the screen last lit: these show
  int treasureSel_ = -1;  // by item number
  int treasurePage_ = 0;
  int toyLocked_ = -1;  // TOYS: one not found yet that was tapped
  int toysPage_ = 0;
  // His toys (toys.h): what is used and traded, the picker's game and page, the toy in the game and
  // whether the game is still to be settled, and TREASURES' trade card.
  ToyBox toys_;
  GameKind pickerKind_ = GameKind::Fetch;
  int pickerPage_ = 0;
  Toy gameToy_{};
  bool gameOn_ = false;
  bool tradeCard_ = false;
  bool traded_ = false;

  // Rings, each group's in local seconds.
  int64_t rangFor_[kRemindGroups] = {};  // the time each last rang for
  Remind ringGroup_ = Remind::Food;      // the ring on the screen
  int ringPlays_ = 0;
  uint32_t ringPlayedMs_ = 0;
  uint32_t ringLitUntilMs_ = 0;
};

}  // namespace luna
