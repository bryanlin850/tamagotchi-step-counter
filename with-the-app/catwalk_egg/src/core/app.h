// app.h
// The egg's state machine (plan, section 7):
//
//   OFF --PWR--> IDLE --hold BOOT 1 s--> WALKING --hold BOOT 1 s--> SUMMARY --> SYNC --> IDLE --2 min--> OFF
//                  \--BOOT press or MENU key--> MENU --STATS--> STATS
//                  |                               \--REMINDERS--> REMINDERS --a group--> REMINDER
//                  |                               \--DAILY GOAL (a cat)--> GOAL
//                  \--CARE key--> CARE --FEED--> FEED --4 s or a tap--> IDLE
//                  |                    \--CLEAN LITTER (a cat)--> LITTER --all scooped--> IDLE
//                  |                    \--FETCH, PLAY--> the games (game.h)
//                  \--a reminder's time--> RING --FEED, CLEAN--> FEED, LITTER; BOOT held--> WALKING
//                  |                          \--LATER, a press, 60 s untouched--> IDLE
//                  \--INFO key--> INFO --PAIR--> SETUP --committed--> SYNC
//                                                   \--CANCEL key, 5 min with no phone--> IDLE
//   EGG (unpaired) --shaken with the screen lit, as long as FEED's shake--> SETUP --committed--> SYNC
//   On MENU, CARE, INFO and every page off them: BACK goes up a level, a BOOT or PWR press goes home.
//   WALKING --10 min with no step--> SUMMARY, the walk ending at its last step
//   SYNC --unpaired in the app--> EGG;  --401--> SETUP
//   IDLE, STATS, INFO --PWR held 1 s, let go--> SYNC
//                     --PWR held 5 s--> SWITCHING OFF --2.5 s--> OFF
//
// Buttons: any press on a dark screen only lights it (except holding BOOT, which always starts or
// ends a walk). In IDLE a BOOT press opens MENU. On IDLE, STATS and INFO, PWR held a second and
// let go syncs now (the touch bar says LET GO TO SYNC), and held on to 5 s switches the egg off
// (from 2 s it says KEEP HOLDING TO SWITCH OFF); not during a walk. The idle screen has a tag by
// each of the two buttons on the egg's left edge naming it, BOOT and PWR. The touch bar along the
// bottom of the screen only works while it is lit: MENU, CARE and INFO on the idle screen (a tap
// on the pet pets it), BACK and a second page on STATS, BACK and SYNC (now) on INFO, which also has
// the PAIR box. MENU has STATS, REMINDERS, a cat's DAILY GOAL, UNITS (miles or km on the egg's
// screens), SOUND (on, or every beep muted) and TREASURES; CARE has FEED, a cat's CLEAN LITTER,
// FETCH and PLAY. The screen goes dark 30 seconds after the last press or tap, and back home with
// it; the egg powers itself off after 2 minutes idle, never mid-walk (nor with a reminder on: below).
//
// Care (care.h, docs/v1-sync-contract.md section 9). The reminder groups (a dog's walks, food, a
// cat's litter box) and a cat's daily goal can be changed on the egg as well as in the app: a
// group's page switches it on or off, moves a time by 30 minutes a tap, adds a time an hour after
// the last and removes one; the goal goes from 5,000 to 30,000 in steps of 1,000. Each change is
// saved at once and goes up at the next sync with when it was made, and the later change wins. FEED
// (the bowl fills, the pet eats) and CLEAN LITTER (scoop the three clumps) are check-offs that go up
// the same way. With anything of that waiting, the egg syncs quietly once the screen goes dark
// (again 15 minutes after a try that failed), so the phone hears before its next reminder.
//
// Rings (rings.h, by the rule the phone's notifications go by). On the home screen, lit or dark,
// the latest of a reminder group's times that has come rings once, in the hour after it, unless a
// check-off skips it: a walk for the walk group, FEED (on the egg or in the app) for food, CLEAN
// LITTER for the litter box. The screen lights on RING and the pet asks with its own recording (a
// bark, a meow), again every 20 s up to three times; FEED or CLEAN there checks it off as on CARE,
// and for a walk BOOT held starts one. LATER, a press or a minute untouched leaves it waiting: a
// bubble over the pet on the home screen, and for food or the litter a mark on CARE, until a
// check-off or the end of the hour. Five minutes before each time that would ring, the egg syncs
// quietly once the screen is dark, so a check-off in the app since then keeps it quiet. A dog's egg
// with a reminder on doesn't switch itself off after 2 idle minutes: it light-sleeps as a cat's
// does, waking every 30 s to see. With SOUND off a ring is silent but still lights the screen.
//
// On a walk each step counts as a press: the walking screen stays lit while the dog walks, goes
// dark 30 seconds after the last step (or the last press, if that came later), and lights again at
// the next counted step. That takes 2 to 4 seconds from the dog setting off: the step counter only
// counts a run of 4 steps at walking pace (about 2 seconds at a walk), and a dark walk polls it
// every 2 seconds (kWalkPollMs). On the walking screen the dog walks while steps come in; after 4
// seconds with none it stands wagging its tail, as on the home screen, with the grass still,
// and walks again at the next counted step.
//
// A walk with no step for 10 minutes ends itself: one nobody remembered to end, or BOOT held in a
// bag. It ends as a BOOT hold would (the stop beep, the summary, its sync, then the 2 minutes to
// power-off), except that the walk is over at its last step: the 10 minutes of standing still
// aren't in its time. The step counter only counts a run of steps at walking pace, so a stop to
// sniff or chat adds no steps, and only a stop of 10 minutes ends the walk.
//
// Setup mode (pairing.h) pairs the egg with the app and gives it a network, over Bluetooth. The
// screen stays lit throughout and the Bluetooth radio is only ever on with it: the code on the
// screen is what lets a phone in, and five wrong codes bring a new one. Only the CANCEL key ends it
// early (stray button presses don't); holding BOOT still starts a walk, which ends it.
//
// An egg with no upload token is unhatched (Bryan, 14 Nov): never paired, or unpaired since. Its
// home screen is the egg, SHAKE TO HATCH, and INFO, whose page has no PAIR box; the only way into
// setup mode is to shake it while the screen is lit, as long as FEED takes to fill the bowl
// (kHatchJolts). The egg wobbles as the shakes come and cracks as they add up. CANCEL, or 5 minutes
// with no phone, goes back to the egg, to be shaken again from the start. A paired egg opens setup
// mode from PAIR on INFO, to be given a network from wherever it is.
//
// A sync can end a pairing. Unpaired in the app ("paired": false), the egg finishes uploading,
// forgets its token and networks, its pet and the pet's name, and is an unhatched egg again, so the
// next pairing hatches a new one; its queue, stats and steps stay. A 401 keeps the token and the
// queue, since it may pass, and opens setup mode on a lit screen only; CANCEL goes back.
//
// The Wi-Fi networks, the upload token and the settings live in the egg's flash, not in the build
// (secrets.h can still seed them for development: credentials.h).
//
// Check-ins: every sync reports to the backend even with no walk to upload (battery, firmware
// version, and in time any update on offer). Before powering off, the egg checks in once with the
// screen dark if its last check-in is 12 hours old or more, or unknown, unless the battery is under
// 15 %. With the walk's own sync, that is at least one check-in a day the egg is used.
//
// On the charger the battery percentage reads high (battery.h), so while the egg sees it charging
// the screens show a bolt instead, and syncs leave the percentage out (the app keeps the last one).
//
// All of that is the dog. The pet (device_config.h) comes from the app, at pairing and at every
// sync; an egg paired before pets existed is a dog, and an egg that has never been paired doesn't
// know yet: it shows an unhatched egg, takes no walks, and switches off when idle as a dog does.
//
// A cat egg (docs/cat-variant-plan.md, section 4) is a person's step tracker. It counts steps all
// day into its step log (step_log.h) from switch-on to switch-off, and never switches itself off:
// with the screen dark it light-sleeps between the step counter's reads. Today's row is saved
// every 10 minutes while steps come in, and the whole log at midnight, after uploads and before
// switching off. It syncs with the screen dark every 2 hours (or soon after switch-on when the
// last check-in is older, or unknown), and once when the day's goal is reached, which chirps and
// shows FED! for 7 s, then or the next time the screen lights (a tap ends it); under 15 % battery
// only a sync asked for with PWR runs. BOOT doesn't start walks. PWR works as on the dog, and
// switching off saves the day first. At 3 % battery it saves and switches itself off. The screens are
// mock/cat-screens.html.
//
// A drive-log build (DRIVE_LOG in config.h) gives a cat egg a DRIVE key in PET's place on the home
// bar, to mark drives (drive_log.h): DRIVE starts one with the start beep, the ground line says
// DRIVING and how long, the key says STOP, and STOP ends it with the stop beep and puts its numbers
// on the touch bar for 10 s (a tap ends them): how long, the steps counted, and what the counter
// without the beat check counted. The accelerometer is recorded while a drive goes on. Switching
// off ends a drive; a restart (a crash) ends the one that was going on, at its last save.
//
// Updates over Wi-Fi (ota.h, docs/ota.md). Every sync tells the backend this build and its spare
// slot, and keeps whatever newer build the backend offers. While one is waiting the home screen
// shows UPDATE READY across the top (a tap opens UPDATE), MENU has a dot on its key and NEW on its
// UPDATE tile; LATER on the page puts the banner away for a day. Nowhere else shows it: not a walk,
// a game, a drive or any page off MENU or CARE.
//
//   IDLE --UPDATE READY--> UPDATE --UPDATE--> GETTING READY (a sync asks for the link) --> UPDATING
//   MENU --UPDATE------/      \--LATER, BACK--> back          (the download, STOP stops it)
//                                                              --> CHECKING IT --> INSTALLING (restart)
//   UPDATING --STOP, Wi-Fi gone, battery low, a bad download--> UPDATE PAUSED (TRY AGAIN resumes it)
//   restart --> FINISHING UP (a sync proves the new build works; else back to the old) --> UPDATED!
//
// The page says to plug the egg in first, in pink under 50 % battery; under 25 % UPDATE does
// nothing until it is plugged in, and a download on battery stops at 12 %. Nothing the egg had is
// touched by an update: the walks, steps, settings and pairing live outside the app slots.
#pragma once

#include <stdint.h>

#include "battery.h"
#include "button.h"
#include "care.h"
#include "cat_pack.h"
#include "credentials.h"
#include "device_config.h"
#include "finds.h"
#include "game.h"
#include "hal.h"
#include "networks.h"
#include "pairing.h"
#include "stats.h"
#include "step_log.h"
#include "sync.h"
#include "ui.h"
#include "walk_queue.h"

namespace luna {

enum class Mode { Idle, Walking, Summary, Sync, Stats, Info, Setup, SwitchingOff, Off,
                  Menu, Care, Reminders, Reminder, Goal, Feed, Litter, Game, Find, Treasures, Toys, Update,
                  Updating, Ring, Picker };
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
  const char* deviceId;
  const char* firmware;
  BuildSeed seed{};  // networks and a token from secrets.h, if it has any
  const char* mac = "";  // the Wi-Fi station MAC as 12 lowercase hex digits, for luna-info
  bool driveLog = false;  // DRIVE_LOG in config.h: a cat egg's DRIVE key and its drive log
  uint32_t build = 0;     // FIRMWARE_BUILD: what updates go by; 0 = a development build, never offered one
  const char* variant = "standard";  // which builds the backend offers it (a drive-log build has its own)
  bool batteryStress = false;  // BATTERY_STRESS in config.h: no low-battery limits, to run the cell flat
};

struct AppDeps {
  Clock& clock;
  StepCounter& steps;
  Storage& storage;
  Network& net;
  SetupRadio& radio;
  Board& board;
  Ui& ui;
  FirmwareSlot* slot = nullptr;  // the app slots, for updates; nullptr: none (ota.h)
};

class App {
 public:
  static constexpr uint32_t kScreenTimeoutMs = 30000;
  static constexpr uint32_t kIdlePowerOffMs = 120000;
  static constexpr uint32_t kSummaryMs = 8000;
  static constexpr uint32_t kReachMs = 12000;  // setup mode: asking the backend from the network just joined
  static constexpr uint32_t kStepPollMs = 60000;  // a cat's, with the screen dark
  static constexpr uint32_t kWalkPollMs = 2000;   // while walking: when the last step came, to 2 s
  static constexpr uint32_t kNoStepsEndMs = 10 * 60000;  // a walk with no step this long ends itself
  static constexpr uint32_t kRefreshMs = 1000;    // walking screen and a cat's idle, while lit
  static constexpr uint32_t kMinWalkS = 30;       // shorter is a mis-press, not a walk
  static constexpr uint32_t kTouchGapMs = 60;     // a touch chip sample can drop out mid-touch
  static constexpr uint32_t kCheckInEveryS = 12 * 3600;
  static constexpr int kCheckInMinBatteryPct = 15;  // below this only a walk's own sync uses Wi-Fi
  // A cat's.
  static constexpr uint32_t kDayPollMs = 1000;            // steps into the log, whenever awake
  static constexpr uint32_t kTodaySaveMs = 10 * 60000;    // while steps come in
  static constexpr uint32_t kCatCheckInEveryS = 2 * 3600;
  static constexpr uint32_t kCatSyncGapMs = 2 * 3600000;  // after any try, before the next quiet one
  static constexpr uint32_t kNudgeLeadS = 600;            // the sync before the evening nudge
  static constexpr uint32_t kMovingMs = 3000;             // steps this recent: the cat trots
  // A dog's walk: no step this long and the dog stands, until the next. Above the cat's 3 s: the first
  // counted step can take that long after a walk starts (a run of 4, then the next poll).
  static constexpr uint32_t kWalkStillMs = 4000;
  static constexpr uint32_t kBatteryCheckMs = 60000;
  static constexpr int kChargeMeClearPct = 18;  // CHARGE ME! goes at this or over, so it can't flicker
  static constexpr int kFlatBatteryPct = 3;               // two readings at or under it: save and off
  // Charging (battery.h).
  static constexpr uint32_t kChargeReadMs = 5000;   // a battery reading for ChargeWatch, while awake
  static constexpr uint32_t kRadioSettleMs = 60000;  // the battery creeps back up this long after Wi-Fi
  // After the buzzer or a busy screen the battery is still recovering this long: its readings can't be
  // the low a plug-in is measured from, or the recovery looks like a charger (Bryan, 2026-11-26).
  static constexpr uint32_t kLoadSettleMs = 30000;
  // A hatched cat's download (cat_pack.h), right after the sync that asks for it (the egg on screen
  // as HATCHING until a cat's first look comes): all of it within kCatFetchMs, a connection with
  // nothing for kCatStallMs is dead, and kCatTries in a row that bring nothing give up until the
  // next sync.
  static constexpr uint32_t kCatFetchMs = 120000;
  static constexpr uint32_t kCatStallMs = 20000;
  static constexpr int kCatTries = 5;
  static constexpr uint32_t kCatRetryMs = 2000;
  // Care.
  // FEED: shaking the egg fills the bowl (shake_detector.h); a full bowl checks food off and the
  // pet eats.
  static constexpr uint32_t kFeedJolts = 28;         // about four seconds of a brisk shake (Bryan)
  static constexpr uint32_t kHatchJolts = kFeedJolts;  // an unhatched egg: as long a shake opens setup mode
  static constexpr uint32_t kShakePollMs = 100;      // the accelerometer, read this often meanwhile
  static constexpr uint32_t kFeedMs = 4000;          // then the pet eats this long
  static constexpr uint32_t kLitterDoneMs = 2500;    // CLEAN LITTER, once the last clump is scooped
  static constexpr uint32_t kCareRetryMs = 15 * 60000;  // after a quiet sync of care that failed
  static constexpr uint32_t kMinStepGoal = 5000, kMaxStepGoal = 30000, kStepGoalStep = 1000;  // on the egg
  // Games and finds.
  static constexpr uint32_t kGameFrameMs = 20;        // the game's view to the screen, at most this often
  static constexpr uint32_t kFindCardWaitMs = 10000;  // after a walk, its find's card waits this for a tap
  static constexpr int kMaxReveals = 4;               // finds waiting to be shown; more drop the oldest

  // Updates.
  static constexpr uint32_t kInstallStepMs = 120;     // of download or check per update(), so STOP still works
  static constexpr uint32_t kUpdateRenderMs = 250;    // the progress, while it moves
  static constexpr uint32_t kRestartShowMs = 1500;    // INSTALLING is up this long before the restart
  static constexpr int kConfirmTries = 3;             // syncs the new build gets to prove itself
  static constexpr uint32_t kConfirmRetryMs = 15000;  // between them
  static constexpr int kReconnectTries = 3;           // Wi-Fi joins after it drops mid-download
  static constexpr uint32_t kReconnectMs = 15000;     // each
  static constexpr uint32_t kUpdateBatteryMs = 5000;  // a battery reading this often during a download

  // Rings (rings.h).
  static constexpr uint32_t kRingRepeatMs = 20000;  // the sound again, while nobody answers
  static constexpr int kRingPlays = 3;
  static constexpr uint32_t kRingLitMs = 60000;     // the ring's screen, before it goes dark
  static constexpr uint32_t kDogSleepMs = 30000;    // a dog egg kept on for its reminders wakes this often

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

  const WalkQueue& queue() const { return queue_; }
  const DeviceStats& stats() const { return stats_; }
  const DeviceConfig& config() const { return config_; }
  const NetworkList& networks() const { return networks_; }
  const char* token() const { return token_; }
  // What secrets.h put in flash at this boot (nothing, unless it changed since the last one).
  const SeedResult& seeded() const { return seeded_; }
  const SyncResult& lastSync() const { return lastSync_; }
  uint32_t syncs() const { return syncs_; }  // since switch-on, each whatever its outcome
  const StepLog& stepLog() const { return log_; }
  // The egg counts steps all day (a cat).
  bool counting() const { return counting_; }
  uint32_t walkSteps() const { return walkSteps_; }
  uint32_t lastCheckIn() const { return lastCheckIn_; }
  bool charging() const { return charge_.charging(); }
  const ChargeWatch::Change& chargeChange() const { return charge_.lastChange(); }
  // True when the last check-in is 12 h old or more, or unknown (none yet, or the clock lost time).
  bool checkInDue();
  // A drive-log build's drives (drive_log.h), and forgetting them all, which waits for no drive to
  // be going on (false while one is).
  const DriveLog& drives() const { return drives_; }
  bool forgetDrives();
  const CareState& care() const { return care_; }
  const OtaState& ota() const { return ota_; }
  // What the home screen and MENU show of an update waiting: the banner is put away during a drive.
  UpdateNotice updateNotice() const;
  // The update page or install as the screen shows it.
  UpdateView updateView() const;
  // The update test hook's battery (test_hook.h): what the update page and the download take the
  // battery to be, on battery at pct or on the charger; pct -1 goes back to the real one. Nothing
  // else on the egg sees it.
  void fakeBattery(int pct, bool charging);

  // Games and finds (app_games.cpp). FETCH and PLAY start a game; TREASURES shows what the pet has
  // found. BACK, or a BOOT or PWR press, goes back.
  void startGame(GameKind kind, uint32_t nowMs);
  void openTreasures(uint32_t nowMs);
  const Game& game() const { return game_; }
  const FindLog& finds() const { return finds_; }
  const ToyBox& toys() const { return toys_; }

 private:
  using Event = Button::Event;

  bool cat() const { return config_.pet == Pet::Cat; }
  // No upload token: never paired, or unpaired since. It shows the egg and hatches when shaken.
  bool unhatched() const { return token_[0] == '\0'; }
  bool walks() const { return config_.pet == Pet::Dog; }  // only a dog takes walks
  Key tapped(const Touch& t, uint32_t nowMs);
  void startWalk(uint32_t nowMs);
  void endWalk(uint32_t nowMs, bool noSteps = false);  // noSteps: it ended itself (kNoStepsEndMs)
  void startSync();
  void runSyncNow();
  // install: the sync before an update's download, which asks for its link and keeps Wi-Fi on.
  void checkIn(bool onScreen, bool install = false);
  void checkInQuietly();
  bool batteryAllowsCheckIn();
  void beep(Beep b);       // the buzzer, noting the load for watchCharge
  bool loadedMode() const;  // a game, a find, FEED, LITTER, the toys or treasures, a reminder ringing
  int batteryPct() const;  // level_'s median, or a reading now when it has none
  bool chargeMeShown();    // updates chargeMe_
  void powerOff();
  void setMode(Mode m, uint32_t nowMs);
  void wake(uint32_t nowMs);
  void darken();
  void render(uint32_t nowMs);
  IdleView idleView();
  void showHold(uint32_t nowMs);
  Event holdPwr(Event p, uint32_t nowMs);
  void endPwrHold();
  void switchOff(uint32_t nowMs);
  void pollSteps(uint32_t nowMs);
  void enterSetup(uint32_t nowMs);
  void answerInfo();
  void updateSetup(uint32_t nowMs, Event boot, Key key);
  void finishSetup(uint32_t nowMs);
  void endSetup();
  void showSetup(uint32_t nowMs);
  void applyTimezone();
  void applyStyle();
  void toggleUnits(uint32_t nowMs);
  // The home-like screens: MENU, CARE, INFO and the pages off them, where PWR holds and the 2 idle
  // minutes count as on the home screen. A dark screen goes back home from them.
  static bool homeLike(Mode m);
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
  // The egg, unpaired: its home screen counts shakes while lit, and enough open setup mode.
  bool hatching() const { return mode_ == Mode::Idle && unhatched() && screenOn_; }
  void updateEgg(uint32_t nowMs, Event boot, Event pwr, Key key);
  void pollHatch(uint32_t nowMs);
  // Unpaired from the app: back to an egg that knows no pet, so the next pairing hatches a new one.
  void resetToEgg(uint32_t nowMs);
  // A hatched cat (cat_pack.h): the pack kept in flash at power-on; after a sync, the pack the
  // backend wants, downloaded and checked there and then; and swapping what the screens draw.
  void loadCat();
  void takeCatArt();
  bool fetchCat(const std::string& url);
  void useCat(uint8_t* bytes, size_t len, const CatPack* pack, const uint8_t sha[kSha256Bytes]);
  void dropCat();
  void freeStaleCat();
  bool catWanted() const;
  bool catHatching() const;
  bool homeShown() const;
  bool fed() const { return bowl_ >= kFeedJolts; }
  void startLitter(uint32_t nowMs);
  void scoop(int clump, uint32_t nowMs);
  void checkOff(CareKind k);
  void saveCare();
  bool careSyncDue(uint32_t nowMs);
  // Rings.
  bool hasGroup(Remind g) const;  // a dog's walks and food, a cat's food and litter box
  bool remindsOn() const;         // any of them on, with a time
  int64_t localSeconds();
  int64_t lastCheck(Remind g, int64_t offsetS) const;  // local seconds, 0 for none
  uint8_t careDue();
  bool startRing(uint32_t nowMs);
  void playRing(uint32_t nowMs);
  bool preSyncDue();
  int32_t today();
  LocalNow localNow();
  // Updates (the end of app.cpp).
  void beginUpdates(uint32_t nowMs);
  void takeOffer();
  void openUpdate(uint32_t nowMs);
  void updatePage(Key key, uint32_t nowMs);
  void startInstall(uint32_t nowMs);
  void stepUpdate(Key key, uint32_t nowMs);
  void askForDownload(uint32_t nowMs);
  void reconnect(uint32_t nowMs);
  void stepDownload(Key key, uint32_t nowMs);
  void installEnded(OtaError why, uint32_t nowMs);
  void installReady(uint32_t nowMs);
  void confirmUpdate(uint32_t nowMs);
  void showUndone(OtaError why, uint32_t build, uint32_t nowMs);
  UpdatePower updatePowerNow() const;
  int updatePct() const;        // the battery as updates see it (fakeBattery)
  bool updateCharging() const;
  bool updatesPossible() const { return d_.slot && d_.slot->spareBytes() > 0; }
  // A cat's.
  void applyPet(uint32_t nowMs);
  void setPetFromApp(Pet p, uint32_t nowMs);
  void pollDay(uint32_t nowMs);
  void reachedGoal(uint32_t nowMs);
  void updateCat(uint32_t nowMs, bool idle, bool pressing);
  bool flatBatteryOff(uint32_t nowMs, bool pressing);
  bool catSyncDue(uint32_t nowMs);
  void watchCharge(uint32_t nowMs);
  // A drive-log build's.
  bool driveKey() const { return id_.driveLog && cat(); }
  void toggleDrive(uint32_t nowMs);
  void endDrive(uint32_t nowMs);
  void saveDrives(uint32_t nowMs);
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
  // A cat's games (toys.h): the picker first, then the game with the toy picked on it; leaving it
  // (however) settles what it was worth.
  void openPicker(GameKind kind, uint32_t nowMs);
  void updatePicker(uint32_t nowMs, Event boot, Event pwr, Key key);
  void playToy(const Toy& toy, uint32_t nowMs);
  bool settleGame();  // true when it gave hearts or kept a treasure: the home screen says so
  void trade(uint32_t nowMs);
  void backFromTreasures(uint32_t nowMs);
  void findAfterWalk(const Walk& w);
  void findsForGoal();
  void addFind(const Find& f, bool clockValid);
  int pickFind(Pet pet);
  bool revealDue() const;
  bool afterKeysForFinds(uint32_t nowMs);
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
  bool holdShown_ = false;
  bool pwrHere_ = false;       // the PWR press now down began on a screen where holding it counts
  uint32_t pwrHeldMs_ = 0;     // that press so far
  bool offHoldShown_ = false;  // its prompt is up
  bool statsAllTime_ = false;
  uint32_t lastInputMs_ = 0;
  uint32_t lastRenderMs_ = 0;
  uint32_t summaryUntilMs_ = 0;

  WalkQueue queue_;
  DeviceStats stats_;
  DeviceConfig config_;
  NetworkList networks_;
  char token_[kTokenMax] = "";
  SeedResult seeded_;
  SyncResult lastSync_;
  uint32_t lastSyncMs_ = 0;
  uint32_t syncs_ = 0;
  uint32_t lastCheckIn_ = 0;  // UTC epoch, 0 = none on record
  bool quietTried_ = false;   // this idle spell's check-in before power-off has run

  // The walk in progress.
  uint32_t walkStartEpoch_ = 0;
  bool walkClockUnset_ = false;
  uint32_t walkSteps_ = 0;
  uint32_t stepBase_ = 0, lastRaw_ = 0;  // survives the IMU resetting its counter mid-walk
  uint32_t lastPollMs_ = 0;
  uint32_t walkStepMs_ = 0;  // when the walk's count last went up; its start until the first step
  SummaryView summary_{};

  // A cat's day.
  StepLog log_;
  bool counting_ = false;
  uint32_t dayRaw_ = 0;        // the step counter's count at the last poll
  uint32_t lastDayPollMs_ = 0;
  bool stepsSeen_ = false;     // lastStepMs_ is set
  uint32_t lastStepMs_ = 0;
  bool todayDirty_ = false;    // today's row has steps flash hasn't
  uint32_t todaySavedMs_ = 0;
  bool fedPending_ = false;    // the goal was met; FED! the next time the screen lights
  bool pairedAtFromSync_ = false;  // just paired: the next sync's network time corrects pairedAtS
  uint32_t pairedAtRaw_ = 0;       // the clock's reading at that pairing, set or not
  bool goalSyncDue_ = false;
  bool catSyncTried_ = false;
  int32_t nudgeSyncDay_ = -1;  // the local day of the last sync before the nudge hour
  uint32_t catSyncTriedMs_ = 0;
  uint32_t fedUntilMs_ = 0;    // FED! is up until then; 0 = it is not up
  int32_t fedAtS_ = -1;        // when today's goal was met, local seconds since midnight
  // A cat's care today that his mood bar counts (mood.h), a careBit each, on local day careDay_
  // (-1 with the clock unset). FEED and CLEAN also count from the latest check-off, the egg's or
  // the app's. FETCH and PLAY count their hearts instead (toys.h), which are kept in flash.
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
  bool radioUsed_ = false;     // radioOffMs_ is set
  uint32_t radioOffMs_ = 0;    // when Wi-Fi or Bluetooth last went off
  uint32_t nowMs_ = 0;         // as of the latest update()

  // A drive-log build's drives.
  DriveLog drives_;
  uint32_t driveStartMs_ = 0;      // when the open drive started, on this boot's millis()
  uint32_t driveOldRaw_ = 0;       // the count without the beat check at the last poll
  uint32_t driveSavedMs_ = 0;
  uint32_t driveDoneUntilMs_ = 0;  // the last drive's numbers are up until then; 0 = they are not

  // Care.
  CareState care_;
  Remind editGroup_ = Remind::Food;  // the group whose page is open
  int editIndex_ = 0;                // the time its - and + move
  uint8_t clumps_ = 0;               // CLEAN LITTER: the clumps still in the box
  uint32_t careUntilMs_ = 0;         // FEED, or CLEAN LITTER's ending, goes home then
  uint32_t bowl_ = 0;                // FEED: the shakes so far, up to kFeedJolts
  bool shaking_ = false;             // FEED, or an unhatched egg, has the step counter counting shakes
  uint32_t hatch_ = 0;               // an unhatched egg's shakes so far, up to kHatchJolts
  // A hatched cat's pack, in two slots used in turn: the one drawn now, and the one before it, kept
  // until the next swap in case the screen task is still drawing from it (a slot is never written
  // while the screens may be told to draw it). The drawn one's slot (-1: Waymond as built in) and
  // sha256, and the pack the backend wants (catWantSize_ 0: none).
  struct CatArt {
    uint8_t* bytes = nullptr;
    CatPack pack{};
  };
  CatArt cat_[2];
  int catSlot_ = -1;
  int catNext_ = 0;
  uint8_t catHeld_[kSha256Bytes] = {};
  uint8_t catWant_[kSha256Bytes] = {};
  uint32_t catWantSize_ = 0;
  // catWantSize_ for a cat just hatched from an unhatched egg, whose look the backend hasn't named
  // yet: the egg shows, never Waymond, until the first sync says (Bryan, 14 November 2026).
  static constexpr uint32_t kCatAwaited = UINT32_MAX;
  int catPct_ = -1;  // a download going on, for the screen
  bool catHatchedNow_ = false;  // the sync going on hatched him, with its chime: no sync beep after it
  uint32_t shakePollMs_ = 0;
  bool careTried_ = false;           // careTriedMs_ is set
  uint32_t careTriedMs_ = 0;         // the last quiet sync for care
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
  bool syncAfterReveals_ = false;  // a walk's: its sync waits for its find
  int revealsLit_ = 0;             // of those, the ones there when the screen last lit: these show
  int treasureSel_ = -1;  // by item number
  int treasurePage_ = 0;
  int toyLocked_ = -1;  // TOYS: one not found yet that was tapped
  int toysPage_ = 0;
  // A cat's toys (toys.h): what is used and traded, the picker's game and page, the toy in the game
  // and whether the game is still to be settled, and TREASURES' trade card.
  ToyBox toys_;
  GameKind pickerKind_ = GameKind::Fetch;
  int pickerPage_ = 0;
  Toy gameToy_{};
  bool gameOn_ = false;
  bool tradeCard_ = false;
  bool traded_ = false;

  // Updates.
  OtaState ota_;
  OtaInstaller installer_;
  UpdateStage updateStage_ = UpdateStage::UpToDate;  // the page, or how far an install has got
  Mode updateFrom_ = Mode::Idle;   // BACK and LATER go back there
  OtaError updateError_ = OtaError::None;  // UPDATE PAUSED and UPDATE UNDONE: why
  bool checking_ = false;          // CHECK was tapped: its sync runs on the next update()
  bool checked_ = false;           // UP TO DATE: a CHECK just now, which came out as checkOutcome_
  SyncOutcome checkOutcome_ = SyncOutcome::Never;
  UpdateReport report_ = UpdateReport::None;
  int fakePct_ = -1;  // fakeBattery(): -1, the real battery
  bool fakeCharging_ = false;  // UPDATE FAILED: Sending runs its sync on the next update()
  uint32_t installBuild_ = 0;      // the build this install is for
  char installVersion_[kOtaVersionMax] = "";
  uint32_t updateRenderMs_ = 0;
  uint32_t updateAtMs_ = 0;        // the next restart, confirming sync or Wi-Fi join is due then
  int updateTries_ = 0;            // of those
  uint32_t batteryReadMs_ = 0;
  int lowReadings_ = 0;            // battery readings in a row under kUpdateAbortPct

  // Rings, each group's in local seconds.
  int64_t rangFor_[kRemindGroups] = {};    // the time each last rang for
  int64_t preSyncFor_[kRemindGroups] = {};  // the time each last synced quietly before
  Remind ringGroup_ = Remind::Food;        // the ring on the screen
  int ringPlays_ = 0;
  uint32_t ringPlayedMs_ = 0;
  uint32_t ringLitUntilMs_ = 0;

  // Setup mode.
  SetupSession setup_;
  char setupCode_[kCodeMax] = "";
  char setupToken_[kTokenMax] = "";  // made for this session; kept only if the phone commits
};

}  // namespace luna
