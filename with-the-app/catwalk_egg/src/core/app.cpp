#include "app.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "civil_time.h"
#include "distance.h"
#include "rings.h"
#include "screen_kit.h"

namespace luna {

const char* modeName(Mode m) {
  switch (m) {
    case Mode::Idle: return "idle";
    case Mode::Walking: return "walking";
    case Mode::Summary: return "summary";
    case Mode::Sync: return "sync";
    case Mode::Stats: return "stats";
    case Mode::Info: return "info";
    case Mode::Setup: return "setup";
    case Mode::SwitchingOff: return "switching off";
    case Mode::Off: return "off";
    case Mode::Menu: return "menu";
    case Mode::Care: return "care";
    case Mode::Reminders: return "reminders";
    case Mode::Reminder: return "reminder";
    case Mode::Goal: return "goal";
    case Mode::Feed: return "feed";
    case Mode::Litter: return "litter";
    case Mode::Game: return "game";
    case Mode::Find: return "find";
    case Mode::Treasures: return "treasures";
    case Mode::Toys: return "toys";
    case Mode::Picker: return "picker";
    case Mode::Update: return "update";
    case Mode::Updating: return "updating";
    case Mode::Ring: return "ring";
  }
  return "?";
}

App::~App() {
  // The screens draw from the hatched cat's pack until told otherwise.
  if (kit::catPack() == &cat_[0].pack || kit::catPack() == &cat_[1].pack) kit::setCatPack(nullptr);
  free(cat_[0].bytes);
  free(cat_[1].bytes);
}

void App::begin(uint32_t nowMs, bool pwrHeldAtBoot, bool usbAtBoot) {
  nowMs_ = nowMs;
  if (!d_.storage.loadConfig(config_)) {
    config_ = DeviceConfig();
    config_.pet = Pet::Unset;  // nothing in flash: the app hasn't said
  }
  config_.strideM = effectiveStride(config_.strideM);
  applyTimezone();
  if (!d_.storage.loadNetworks(networks_)) networks_.clear();
  d_.storage.loadToken(token_);
  // An egg that was paired before pets existed is Luna. (Not one whose token secrets.h only just
  // put in: its first sync says what it is.)
  if (config_.pet == Pet::Unset && token_[0]) {
    setPet(config_, Pet::Dog);
    d_.storage.saveConfig(config_);
  }
  if (config_.pet == Pet::Unset) config_.petName[0] = '\0';  // never paired, so never named
  loadCat();
  applyStyle();
  uint32_t mark = seedMark(id_.seed);
  if (mark && mark != d_.storage.loadSeedMark()) {
    // A flash with new networks or a new token in secrets.h: copy them in, once.
    seeded_ = applySeed(id_.seed, networks_, token_);
    if (seeded_.networks) d_.storage.saveNetworks(networks_);
    if (seeded_.tokenTaken) d_.storage.saveToken(token_);
    d_.storage.saveSeedMark(mark);
  }
  // No token: an egg that was never paired, or unpaired since. It knows no pet until it hatches.
  if (!token_[0] && config_.pet != Pet::Unset) {
    config_.pet = Pet::Unset;
    config_.petName[0] = '\0';
    d_.storage.saveConfig(config_);
    applyStyle();
  }
  if (!d_.storage.loadQueue(queue_)) queue_.clear();
  if (!d_.storage.loadStats(stats_)) stats_ = DeviceStats();
  if (!d_.storage.loadStepLog(log_)) log_.clear();
  if (!d_.storage.loadFinds(finds_)) finds_.clear();
  if (!d_.storage.loadToys(toys_)) toys_.clear();
  if (id_.driveLog) {
    if (!d_.storage.loadDriveLog(drives_)) drives_.clear();
    if (drives_.open()) {  // the egg restarted mid-drive: it ended at its last save
      drives_.end();
      d_.storage.saveDriveLog(drives_);
    }
  }
  lastCheckIn_ = d_.storage.loadLastCheckIn();
  if (!d_.storage.loadCare(care_)) care_ = CareState();
  if (!d_.storage.loadOta(ota_)) ota_ = OtaState();
  applySound();
  if (pwrHeldAtBoot) pwr_.ignoreCurrentPress();
  lastInputMs_ = nowMs;
  mode_ = Mode::Idle;
  charge_.begin(usbAtBoot);  // before the first screen, which shows it
  level_.clear();
  applyPet(nowMs);  // a cat starts counting
  beginUpdates(nowMs);  // a new build on probation finishes its install; one undone says so
  wake(nowMs);  // an unhatched egg shows SHAKE TO HATCH: only a shake opens setup mode
}

void App::update(uint32_t nowMs, const Inputs& in) {
  nowMs_ = nowMs;
  // However FEED was left (BACK, a walk, a sync, the screen going dark), the steps count again. An
  // unhatched egg counts shakes only on its lit home screen.
  if (shaking_ && !(mode_ == Mode::Feed && !fed()) && !hatching()) endShakes();
  Event b = boot_.update(in.bootDown, nowMs);
  Event p = pwr_.update(in.pwrDown, nowMs);
  if (mode_ == Mode::Off) return;
  if (mode_ == Mode::SwitchingOff) {
    if (static_cast<int32_t>(nowMs - offAtMs_) >= 0) powerOff();
    return;
  }
  watchCharge(nowMs);

  if (mode_ == Mode::Sync) {
    runSyncNow();  // blocks for up to the 20 s budget
    return;
  }

  Key key = tapped(in.touch, nowMs);  // never while the screen is dark
  if (b != Event::None || p != Event::None) lastInputMs_ = nowMs;
  if (b == Event::Down && !screenOn_) bootWoke_ = true;
  if (p == Event::Down && !screenOn_) pwrWoke_ = true;
  if (b == Event::Down || p == Event::Down) wake(nowMs);
  // The short press that lit a dark screen does nothing else.
  if (b == Event::Short || b == Event::Long) {
    if (b == Event::Short && bootWoke_) b = Event::None;
    bootWoke_ = false;
  }
  if (p == Event::Short || p == Event::Long) {
    if (p == Event::Short && pwrWoke_) p = Event::None;
    pwrWoke_ = false;
  }
  if (fedUntilMs_ && static_cast<int32_t>(fedUntilMs_ - nowMs) <= 0) fedUntilMs_ = 0;  // FED! is over
  if (key != Key::None && mode_ == Mode::Idle && fedUntilMs_) {
    fedUntilMs_ = 0;  // a tap on FED! only ends it
    render(nowMs);
    key = Key::None;
  }
  if (driveDoneUntilMs_ && static_cast<int32_t>(driveDoneUntilMs_ - nowMs) <= 0) driveDoneUntilMs_ = 0;
  if (key != Key::None && mode_ == Mode::Idle && driveDoneUntilMs_) {
    driveDoneUntilMs_ = 0;  // as on FED!, a tap on a drive's numbers only ends them
    render(nowMs);
    key = Key::None;
  }
  if (key != Key::None) d_.ui.keyPressed(key);
  if (homeLike(mode_)) {
    p = holdPwr(p, nowMs);
    if (mode_ == Mode::Off || mode_ == Mode::SwitchingOff) return;
  } else {
    endPwrHold();  // a press from a walk or setup mode carried onto them does nothing there
    pwrHere_ = false;
  }

  switch (mode_) {
    case Mode::Idle:
      if (unhatched()) {
        updateEgg(nowMs, b, p, key);
        break;
      }
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      }
      else if (b == Event::Short || key == Key::Menu) setMode(Mode::Menu, nowMs);
      else if (p == Event::Long) startSync();
      else if (key == Key::Info) setMode(Mode::Info, nowMs);
      else if (key == Key::Care) setMode(Mode::Care, nowMs);
      else if (key == Key::Update) openUpdate(nowMs);
      else if (key == Key::Pet) {
        beep(Beep::Pet);
      }
      break;
    case Mode::Stats:
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      } else if (b == Event::Short || p == Event::Short) setMode(Mode::Idle, nowMs);
      else if (key == Key::Back) setMode(Mode::Menu, nowMs);
      else if (p == Event::Long) startSync();
      else if (key == Key::Page) {
        statsAllTime_ = !statsAllTime_;
        render(nowMs);
      }
      break;
    case Mode::Info:
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      } else if (b == Event::Short || p == Event::Short || key == Key::Back) setMode(Mode::Idle, nowMs);
      else if (p == Event::Long || key == Key::SyncNow) startSync();
      else if (key == Key::Pair && !unhatched()) enterSetup(nowMs);  // an unhatched egg's page has none
      break;
    case Mode::Menu:
    case Mode::Care:
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal:
    case Mode::Feed:
    case Mode::Litter: {
      if (shaking_ && nowMs - shakePollMs_ >= kShakePollMs) pollShakes(nowMs);
      bool ending = ((mode_ == Mode::Feed && fed()) || (mode_ == Mode::Litter && clumps_ == 0)) &&
                    static_cast<int32_t>(nowMs - careUntilMs_) >= 0;
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      } else if (b == Event::Short || p == Event::Short || ending) {
        setMode(Mode::Idle, nowMs);
      } else if (p == Event::Long) {
        startSync();
      } else if (key == Key::Back) {
        // Up a level; FEED once the pet has eaten, and CLEAN LITTER once it's clean, are done and go home.
        Mode up = mode_ == Mode::Reminders || mode_ == Mode::Goal ? Mode::Menu
                  : mode_ == Mode::Reminder                       ? Mode::Reminders
                  : mode_ == Mode::Litter && clumps_              ? Mode::Care
                  : mode_ == Mode::Feed && !fed()                 ? Mode::Care
                                                                  : Mode::Idle;
        setMode(up, nowMs);
      } else if (mode_ == Mode::Menu) {
        if (key == Key::Stats) {
          statsAllTime_ = false;
          setMode(Mode::Stats, nowMs);
        } else if (key == Key::Reminders) setMode(Mode::Reminders, nowMs);
        else if (key == Key::Goal && cat()) setMode(Mode::Goal, nowMs);
        else if (key == Key::Units) toggleUnits(nowMs);
        else if (key == Key::Sound) toggleSound(nowMs);
        else if (key == Key::Treasures) openTreasures(nowMs);
        else if (key == Key::Update) openUpdate(nowMs);
      } else if (mode_ == Mode::Care) {
        if (key == Key::Feed) startFeed(nowMs);
        else if (key == Key::Litter && cat()) startLitter(nowMs);
        else if (key == Key::Fetch) startGame(GameKind::Fetch, nowMs);
        else if (key == Key::Play) startGame(GameKind::Play, nowMs);
        else if (key == Key::Drive && driveKey()) {
          toggleDrive(nowMs);
          setMode(Mode::Idle, nowMs);
        }
      } else if (mode_ == Mode::Reminders) {
        if (key == Key::RemindWalk && walks()) openReminder(Remind::Walk, nowMs);
        else if (key == Key::RemindFood) openReminder(Remind::Food, nowMs);
        else if (key == Key::RemindLitter && cat()) openReminder(Remind::Litter, nowMs);
      } else if (mode_ == Mode::Reminder) {
        if (key != Key::None) editReminder(key, nowMs);
      } else if (mode_ == Mode::Goal) {
        if (key == Key::Minus || key == Key::Plus) stepGoal(key == Key::Plus ? 1 : -1, nowMs);
      } else if (mode_ == Mode::Litter) {
        if (clumps_ == 0 && key != Key::None) setMode(Mode::Idle, nowMs);  // a tap on the clean box goes home
        else if (key >= Key::Clump1 && key <= Key::Clump3) scoop(static_cast<int>(key) - static_cast<int>(Key::Clump1), nowMs);
      }
      break;
    }
    case Mode::Game:
      updateGame(nowMs, b, p, key);
      break;
    case Mode::Find:
      updateFind(nowMs, b, p, key);
      break;
    case Mode::Treasures:
      updateTreasures(nowMs, b, p, key);
      break;
    case Mode::Toys:
      updateToys(nowMs, b, p, key);
      break;
    case Mode::Picker:
      updatePicker(nowMs, b, p, key);
      break;
    case Mode::Update:
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      } else if (b == Event::Short || p == Event::Short) {
        setMode(Mode::Idle, nowMs);
      } else if (p == Event::Long) {
        startSync();
      } else {
        updatePage(key, nowMs);
      }
      break;
    case Mode::Updating:
      // The buttons do nothing here: STOP on the screen ends it, and nothing else should by accident.
      // The screen stays lit, and a cat's steps go on counting.
      stepUpdate(key, nowMs);
      if (cat()) updateCat(d_.net.ms(), false, true);
      return;
    case Mode::Ring:
      if (b == Event::Long) {
        if (walks()) startWalk(nowMs);
      } else if (b == Event::Short || p == Event::Short || key == Key::Later) {
        setMode(Mode::Idle, nowMs);  // it waits, with its bubble
      } else if (p == Event::Long) {
        startSync();
      } else if (key == Key::Feed && ringGroup_ == Remind::Food) {
        startFeed(nowMs);
      } else if (key == Key::Litter && ringGroup_ == Remind::Litter) {
        startLitter(nowMs);
      }
      break;
    case Mode::Setup:
      updateSetup(nowMs, b, key);
      break;
    case Mode::Walking:
      if (b == Event::Long) endWalk(nowMs);
      break;
    case Mode::Summary:
      if (b == Event::Short || p == Event::Short || static_cast<int32_t>(nowMs - summaryUntilMs_) >= 0) {
        if (summary_.saved && revealCount_) {  // what the dog found on the walk, then its sync
          syncAfterReveals_ = true;
          startReveal(nowMs);
        } else if (summary_.saved) startSync();
        else setMode(Mode::Idle, nowMs);
      }
      break;
    case Mode::Sync:
    case Mode::SwitchingOff:
    case Mode::Off:
      break;
  }
  if (gameOn_ && mode_ != Mode::Game) settleGame();  // a cat's game left for a walk, a sync, ...
  if (mode_ == Mode::Sync || mode_ == Mode::Off) return;
  if (afterKeysForFinds(nowMs)) return;  // a walk's sync after its find, or a cat's find to show

  // A sync that blocked above (CHECK on UPDATE, say) leaves the last input after nowMs.
  uint32_t quietMs = static_cast<int32_t>(nowMs - lastInputMs_) > 0 ? nowMs - lastInputMs_ : 0;
  // On a walk each step counts as a press: the screen stays lit while the dog walks, and goes dark
  // 30 s after the later of the last step and the last press.
  uint32_t unseenMs = quietMs;
  if (mode_ == Mode::Walking && nowMs - walkStepMs_ < unseenMs) unseenMs = nowMs - walkStepMs_;
  bool held = boot_.held() || pwr_.held();
  bool ringLit = mode_ == Mode::Ring && static_cast<int32_t>(ringLitUntilMs_ - nowMs) > 0;
  if (screenOn_ && !held && unseenMs >= kScreenTimeoutMs && mode_ != Mode::Summary && mode_ != Mode::Setup &&
      mode_ != Mode::Updating && !ringLit) {
    darken();
    if (homeLike(mode_)) mode_ = Mode::Idle;
    if (gameOn_) settleGame();  // a game that went dark is left, as with BACK
  }
  bool idle = homeLike(mode_);
  // A button that is down but not yet debounced (say, held through the check-in below) is about to
  // wake the screen: don't power off under it.
  bool pressing = held || in.bootDown || in.pwrDown;
  // Care the phone should hear about (a check-off, a setting changed on the egg) goes up as soon as
  // nobody is looking.
  if (idle && !screenOn_ && !pressing && careSyncDue(nowMs)) {
    careTried_ = true;
    careTriedMs_ = nowMs;
    checkInQuietly();  // blocks for up to the 20 s budget
    return;
  }
  // A reminder's time coming: the phone's check-offs first, then the ring.
  if (idle && !screenOn_ && !pressing && preSyncDue()) {
    checkInQuietly();
    return;
  }
  if (mode_ == Mode::Ring && ringPlays_ < kRingPlays && nowMs - ringPlayedMs_ >= kRingRepeatMs) playRing(nowMs);
  if (mode_ == Mode::Idle && !pressing && startRing(nowMs)) return;
  if (cat()) {
    updateCat(nowMs, idle, pressing);  // never switches itself off when idle
    return;
  }
  // A dog egg that stays on for its reminders: the cat's flat-battery check, so it switches off
  // rather than ringing on until the battery gives out.
  if (idle && remindsOn() && flatBatteryOff(nowMs, pressing)) return;
  if (idle && !pressing && quietMs >= kIdlePowerOffMs) {
    if (!quietTried_ && checkInDue() && batteryAllowsCheckIn()) {
      // Blocks for up to the 20 s budget. Power off on the next pass, unless a button is down by
      // then: that wakes the screen instead. A tap that comes and goes inside the check-in is
      // missed; one more PWR press switches the egg back on.
      quietTried_ = true;
      checkInQuietly();
      return;
    }
    if (!remindsOn()) {  // else it stays on for them, light-sleeping
      powerOff();
      return;
    }
  }
  if (mode_ == Mode::Walking) {
    uint32_t stepsWere = walkSteps_;
    if (nowMs - lastPollMs_ >= kWalkPollMs) pollSteps(nowMs);
    if (drives_.open() && nowMs - driveSavedMs_ >= kTodaySaveMs) {
      // A drive-log build's recording of the walk is saved as it goes, as a cat's drive is, so a
      // restart mid-walk keeps its numbers up to the last save.
      Drive& d = drives_.current();
      d.steps = d.oldSteps = walkSteps_;
      d.seconds = (nowMs - driveStartMs_) / 1000;
      d.samples = d_.steps.recordedSamples();
      saveDrives(nowMs);
    }
    // Not under a press: a BOOT hold that is about to end the walk ends it as usual.
    if (!pressing && nowMs - walkStepMs_ >= kNoStepsEndMs) endWalk(nowMs, true);
    else if (!screenOn_ && walkSteps_ > stepsWere) wake(nowMs);  // walking again: the screen is back
    else if (screenOn_ && nowMs - lastRenderMs_ >= kRefreshMs) render(nowMs);
  }
  showHold(nowMs);
}

bool App::touchActive() const {
  return screenOn_ && (homeLike(mode_) || mode_ == Mode::Setup || mode_ == Mode::Updating);
}

bool App::homeLike(Mode m) {
  switch (m) {
    case Mode::Idle:
    case Mode::Stats:
    case Mode::Info:
    case Mode::Menu:
    case Mode::Care:
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal:
    case Mode::Feed:
    case Mode::Litter:
    case Mode::Game:
    case Mode::Find:
    case Mode::Treasures:
    case Mode::Toys:
    case Mode::Picker:
    case Mode::Update:
    case Mode::Ring: return true;
    default: return false;
  }
}

Bar App::barFor(Mode m) const {
  switch (m) {
    case Mode::Idle:
      if (unhatched()) return Bar::HomeEgg;
      return updateNotice() == UpdateNotice::Banner ? Bar::HomeBanner : Bar::Home;
    case Mode::Stats: return Bar::Stats;
    case Mode::Info: return unhatched() ? Bar::InfoEgg : Bar::Info;
    case Mode::Setup: return Bar::Setup;
    case Mode::Menu: return cat() ? Bar::MenuCat : Bar::MenuDog;
    case Mode::Care: return driveKey() ? Bar::CareCatDrive : cat() ? Bar::CareCat : Bar::CareDog;
    case Mode::Reminders: return cat() ? Bar::RemindersCat : Bar::RemindersDog;
    case Mode::Reminder: return Bar::Reminder;
    case Mode::Goal: return Bar::Goal;
    case Mode::Feed: return fed() ? Bar::Feed : Bar::FeedShake;
    case Mode::Litter: return Bar::Litter;
    case Mode::Game: return game_.view().toys ? Bar::GameToys : Bar::Game;
    case Mode::Find: return Bar::Find;
    case Mode::Toys: return Bar::Toys;
    case Mode::Picker: return Bar::Picker;
    case Mode::Treasures: return tradeCard_ ? Bar::TradeCard : Bar::Treasures;
    case Mode::Update:
      return updateStage_ == UpdateStage::Done || updateStage_ == UpdateStage::Undone ? Bar::UpdateOk : Bar::Update;
    case Mode::Updating: return Bar::Updating;
    case Mode::Ring:
      return ringGroup_ == Remind::Walk ? Bar::RingWalk : ringGroup_ == Remind::Food ? Bar::RingFood : Bar::RingLitter;
    default: return Bar::None;
  }
}

// A tap is the start of a touch while the screen is lit. Any tap keeps the screen lit; one on the
// touch bar returns its key.
Key App::tapped(const Touch& t, uint32_t nowMs) {
  tapNew_ = false;
  if (!t.down) {
    if (touching_ && nowMs - lastTouchMs_ >= kTouchGapMs) touching_ = false;
    return Key::None;
  }
  bool fresh = !touching_;
  touching_ = true;
  lastTouchMs_ = nowMs;
  touchX_ = t.x;  // where the finger is, for a game
  touchY_ = t.y;
  if (!fresh || !touchActive()) return Key::None;
  lastInputMs_ = nowMs;
  tapNew_ = true;  // and where it landed, for TREASURES
  tapX_ = t.x;
  tapY_ = t.y;
  return keyAt(barFor(mode_), t.x, t.y);
}

// The bar that fills while BOOT is held towards starting or ending a walk.
void App::showHold(uint32_t nowMs) {
  uint32_t ms = screenOn_ && walks() && mode_ != Mode::Summary ? boot_.holdMs(nowMs) : 0;
  if (ms == 0 && !holdShown_) return;
  d_.ui.showHold(ms);
  holdShown_ = ms != 0;
}

// PWR on the home, stats and info screens, either pet's: held a second, the touch bar says LET GO
// TO SYNC, and letting go syncs; held on, it says to keep holding, and at 5 s the egg switches off.
// Returns the event for the rest of update(): Long when it is time to sync.
App::Event App::holdPwr(Event p, uint32_t nowMs) {
  if (p == Event::Down) pwrHere_ = true;
  uint32_t held = pwrHere_ ? pwr_.downMs(nowMs) : 0;  // 0 for the press that switched the egg on, too
  if (held >= kSwitchOffHoldMs) {
    switchOff(nowMs);
    return Event::None;
  }
  if (held) {
    pwrHeldMs_ = held;
    if (screenOn_) {
      d_.ui.showOffHold(held);
      offHoldShown_ = true;
    }
    lastInputMs_ = nowMs;
    return p == Event::Long ? Event::None : p;
  }
  uint32_t was = pwrHeldMs_;
  bool ours = pwrHere_;
  endPwrHold();
  if (!pwr_.held()) pwrHere_ = false;
  if (!ours) return Event::None;  // a press carried in from a walk or setup mode, its long press too
  if (was >= Button::kLongMs && pwr_.wasLong()) return Event::Long;
  return p;
}

// The PWR hold's prompt goes, and so does the hold.
void App::endPwrHold() {
  pwrHeldMs_ = 0;
  if (offHoldShown_) {
    d_.ui.showOffHold(0);
    offHoldShown_ = false;
  }
}

bool App::canSleep() const {
  if (screenOn_ || boot_.held() || pwr_.held()) return false;
  return mode_ == Mode::Walking || (mode_ == Mode::Idle && (cat() || (walks() && remindsOn())));
}

uint32_t App::sleepBudgetMs(uint32_t nowMs) const {
  // A dog kept on for its reminders wakes to see if one is due (a ring can come a little late).
  if (mode_ == Mode::Idle && !cat()) return kDogSleepMs;
  // A cat wakes for the step counter, which wants reading well inside a minute anyway.
  bool walking = mode_ == Mode::Walking;
  uint32_t since = nowMs - (walking ? lastPollMs_ : lastDayPollMs_);
  uint32_t every = walking ? kWalkPollMs : kStepPollMs;
  return since >= every ? 0 : every - since;
}

void App::startWalk(uint32_t nowMs) {
  walkStartEpoch_ = d_.clock.nowUtc();
  walkClockUnset_ = !d_.clock.valid();
  d_.steps.startWalk();
  walkSteps_ = stepBase_ = lastRaw_ = 0;
  lastPollMs_ = walkStepMs_ = nowMs;
  if (id_.driveLog) {
    // A drive-log build's dog records every walk as a cat's marked drive is (Bryan, 10 November
    // 2026: walks with the egg on the leash, to see the pace the walking dog keeps step with).
    LocalNow now = localNow();
    Drive& d = drives_.start(now.valid ? now.epoch : 0);
    driveStartMs_ = nowMs;
    d_.steps.startRecording(d.number, d.startUtc);
    saveDrives(nowMs);
  }
  beep(Beep::Start);
  setMode(Mode::Walking, nowMs);
}

void App::endWalk(uint32_t nowMs, bool noSteps) {
  pollSteps(nowMs);
  if (drives_.open()) {  // a drive-log build's recording of the walk
    drives_.current().steps = drives_.current().oldSteps = walkSteps_;
    endDrive(nowMs);
  }
  d_.steps.stopWalk();

  Walk w{};
  w.startEpoch = walkStartEpoch_;
  w.endEpoch = d_.clock.nowUtc();
  if (noSteps) {
    // The walk was over at its last step, not when the wait for another ran out. With no step at
    // all that is its start, so it is too short to keep.
    uint32_t stillS = (nowMs - walkStepMs_) / 1000;
    w.endEpoch = w.endEpoch > stillS ? w.endEpoch - stillS : 0;
    lastInputMs_ = nowMs;  // the summary and the idle screen after it get their usual time
  }
  if (w.endEpoch < w.startEpoch) w.endEpoch = w.startEpoch;  // clock chip glitch; keep the steps
  w.steps = walkSteps_;
  w.distanceM = distanceM(w.steps, config_.strideM);
  w.flags = walkClockUnset_ ? static_cast<uint32_t>(kWalkClockUnset) : 0u;

  summary_ = SummaryView{w.durationS(), w.steps, w.distanceM, w.durationS() >= kMinWalkS,
                         noSteps ? kNoStepsEndMs / 60000 : 0};
  if (summary_.saved) {
    queue_.push(w);  // a full queue drops its oldest walk
    d_.storage.saveQueue(queue_);
    stats_.record(w, localDay(w.startEpoch, d_.clock.utcOffsetS(w.startEpoch)));
    d_.storage.saveStats(stats_);
    findAfterWalk(w);  // shown after the summary, before the sync
  }
  beep(Beep::Stop);
  summaryUntilMs_ = nowMs + kSummaryMs;
  setMode(Mode::Summary, nowMs);
}

void App::startSync() {
  bool afterWalk = mode_ == Mode::Summary;
  mode_ = Mode::Sync;
  // Draw "syncing" now; the blocking sync itself runs on the next update().
  if (!screenOn_) {
    screenOn_ = true;
    d_.board.setBacklight(true);
  }
  if (holdShown_) {
    d_.ui.showHold(0);
    holdShown_ = false;
  }
  // After a walk the summary stays up while it syncs; any other sync shows on the idle screen.
  if (!afterWalk) d_.ui.showIdle(idleView());
  d_.ui.showSyncing();
}

void App::runSyncNow() {
  catHatchedNow_ = false;
  checkIn(true);
  // A cat that hatched in this sync has just had the hatch's chime: that says it went well.
  if (!catHatchedNow_) beep(lastSync_.outcome == SyncOutcome::Ok ? Beep::Ok : Beep::Error);
  catHatchedNow_ = false;

  // The screen stays lit for a full timeout, counted from when the sync finished.
  uint32_t nowMs = d_.net.ms();
  lastSyncMs_ = lastInputMs_ = lastRenderMs_ = nowMs;
  mode_ = Mode::Idle;
  d_.ui.showIdle(idleView());
  d_.ui.showSyncResult(lastSync_);
  // The backend doesn't know the token: the egg needs the app again, and the screen is lit, so open
  // setup mode. CANCEL keeps the token. (Unpaired from the app, it is an egg again: checkIn().)
  if (!lastSync_.unpaired && lastSync_.outcome == SyncOutcome::AuthFailed) enterSetup(nowMs);
}

// One sync, whatever started it. A sync that reached the backend counts as a check-in. One the
// screen shows (`onScreen`) has the backend tell the phone it worked; a quiet one doesn't.
void App::checkIn(bool onScreen, bool install) {
  // A sync blocks for up to 20 s, and only ever runs once FEED is over (a dark screen's quiet sync
  // can start in the same pass that left it): the steps count through it, not shakes.
  endShakes();
  // On the charger the percentage reads high: leave it out, and the app keeps the last one.
  SyncContext ctx{id_.deviceId, id_.firmware, token_, charge_.charging() ? -1 : batteryPct()};
  ctx.onScreen = onScreen;
  ctx.care = &care_;
  ctx.finds = &finds_;
  ctx.toys = &toys_;
  OtaReport ota;
  ota.build = id_.build;
  ota.variant = id_.variant;
  ota.slotBytes = updatesPossible() ? d_.slot->spareBytes() : 0;
  ota.install = install;
  ota.failedBuild = ota_.failedBuild;
  ota.failedError = ota_.failedError;
  ctx.ota = &ota;
  ctx.keepWifi = install;
  // A cat says which hatched look it holds; Wi-Fi stays on in case the answer is a new one to fetch.
  char held[2 * kSha256Bytes + 1] = "";
  if (cat()) {
    if (catSlot_ >= 0) sha256Hex(catHeld_, held);
    ctx.catArt = held;
    ctx.keepWifi = true;
  }
  if (cat()) {
    pollDay(d_.net.ms());
    d_.storage.saveStepToday(log_);  // the steps so far are in flash, whatever the sync does
    todayDirty_ = false;
    todaySavedMs_ = d_.net.ms();
    ctx.days = &log_;
    catSyncTried_ = true;
    catSyncTriedMs_ = d_.net.ms();
    goalSyncDue_ = false;
  }
  const int32_t dayWas = log_.today().day;
  const bool metWas = log_.today().met();
  lastSync_ = runSync(d_.net, d_.clock, queue_, config_, networks_, ctx);
  syncs_++;
  if (lastSync_.queueChanged) d_.storage.saveQueue(queue_);
  if (lastSync_.careChanged) saveCare();
  if (lastSync_.daysChanged) d_.storage.saveStepLog(log_);
  if (lastSync_.findsChanged) d_.storage.saveFinds(finds_);
  if (lastSync_.toysChanged) d_.storage.saveToys(toys_);
  if (lastSync_.unpaired) {
    // The walks went up first. The token and the networks go; the queue and the stats stay. The pet
    // goes too, below, once the config has been read.
    memset(token_, 0, sizeof(token_));
    d_.storage.saveToken(token_);
    networks_.clear();
    lastSync_.networksChanged = true;
  }
  if (lastSync_.networksChanged) d_.storage.saveNetworks(networks_);
  if (lastSync_.configChanged) {
    d_.storage.saveConfig(config_);
    applyTimezone();
    applyStyle();
    if (lastSync_.petChanged) applyPet(d_.net.ms());
  }
  if (lastSync_.unpaired) resetToEgg(d_.net.ms());
  // The sync just after pairing sets the clock from the network: the clock's reading at pairing,
  // moved as far as the clock just was, is when the pairing really was, even on a clock that was a
  // little off then, or unset. With no network time, an unset clock set since gives the time now.
  if (pairedAtFromSync_ && lastSync_.clockSet) {
    config_.pairedAtS = static_cast<uint32_t>(static_cast<int64_t>(pairedAtRaw_) + lastSync_.clockMovedS);
    d_.storage.saveConfig(config_);
  } else if (config_.pairedAtS == DeviceConfig::kPairedBeforeClock && d_.clock.valid()) {
    config_.pairedAtS = d_.clock.nowUtc();
    d_.storage.saveConfig(config_);
  }
  pairedAtFromSync_ = false;
  // A lower goal from the app, or steps from before the clock was set, can feed him with no step.
  if (cat() && !metWas && log_.today().day == dayWas && log_.today().met()) reachedGoal(d_.net.ms());
  findsForGoal();  // the same, or a clock that just got the date, for the shares of the goal
  if (lastSync_.outcome == SyncOutcome::Ok) {
    lastCheckIn_ = d_.clock.nowUtc();
    d_.storage.saveLastCheckIn(lastCheckIn_);
    takeOffer();
    if (cat() && lastSync_.hasCatArt) takeCatArt();
    else if (catWantSize_ == kCatAwaited) dropCat();  // a backend that doesn't hatch cats: Waymond
  }
  // Kept on for the cat's look and not needed after all, or no more.
  if (ctx.keepWifi && !install && lastSync_.outcome == SyncOutcome::Ok) d_.net.disconnect();
  // The seconds a sync blocked for are no hold: a PWR press still down from before it (the dog's
  // long press, say, on an egg the sync just made a cat) does nothing more.
  if (pwr_.held()) pwr_.ignoreCurrentPress();
  radioUsed_ = true;
  radioOffMs_ = d_.net.ms();
}

// The check-in before power-off: the screen stays dark and the buzzer quiet, since nobody is
// looking; the result only goes to the log (and to INFO, should a press wake the screen).
void App::checkInQuietly() {
  checkIn(false);
  lastSyncMs_ = d_.net.ms();
  d_.ui.showSyncResult(lastSync_);
}

bool App::checkInDue() {
  if (!d_.clock.valid() || lastCheckIn_ == 0) return true;
  uint32_t now = d_.clock.nowUtc();
  return now < lastCheckIn_ || now - lastCheckIn_ >= (cat() ? kCatCheckInEveryS : kCheckInEveryS);
}

bool App::batteryAllowsCheckIn() {
  if (charge_.charging()) return true;  // the board runs on USB power then, not the battery
  if (id_.batteryStress) return true;   // a stress-test build syncs all the way down
  int pct = batteryPct();
  return pct < 0 || pct >= kCheckInMinBatteryPct;  // -1: no reading that can be a cell, so let it through
}

// A battery reading every few seconds for ChargeWatch. A lit screen that shows the battery follows
// at once when charging starts or stops.
void App::watchCharge(uint32_t nowMs) {
  if (screenOn_ && loadedMode()) loadedUntilMs_ = nowMs + kLoadSettleMs;
  if (chargeRead_ && nowMs - chargeReadMs_ < kChargeReadMs) return;
  chargeRead_ = true;
  chargeReadMs_ = nowMs;
  bool was = charge_.charging();
  bool settling = mode_ == Mode::Setup || (radioUsed_ && nowMs - radioOffMs_ < kRadioSettleMs);
  // Play pulls the battery down 50 mV or more near empty, and it comes back up as play stops: the
  // lowest reading of a game, then the next at rest, looked like a plug-in (Bryan, 2026-11-26).
  bool loaded = static_cast<int32_t>(loadedUntilMs_ - nowMs) > 0;
  charge_.add(d_.board.batteryMv(), nowMs, settling || loaded);
  // The level leaves out the radio's dip and creep back, and starts again when charging starts or
  // stops (on the charger it reads high). Play's dip it keeps: the median rides out a short one.
  if (charge_.charging() != was) level_.clear();
  if (!settling) level_.add(d_.board.batteryPct(), nowMs);
  if (charge_.charging() == was || !screenOn_) return;
  if (mode_ == Mode::Idle) {
    lastRenderMs_ = nowMs;
    IdleView v = idleView();
    v.refresh = true;  // the same screen: a sync badge or FED! stays
    d_.ui.showIdle(v);
  } else if (mode_ == Mode::Walking || mode_ == Mode::Info || mode_ == Mode::Update) {
    render(nowMs);  // UPDATE's advice follows the charger
  }
}

void App::beep(Beep b) {
  loadedUntilMs_ = nowMs_ + kLoadSettleMs;
  d_.board.beep(b);
}

bool App::loadedMode() const {
  switch (mode_) {
    case Mode::Game: case Mode::Find: case Mode::Feed: case Mode::Litter: case Mode::Toys: case Mode::Picker:
    case Mode::Treasures: case Mode::Ring: return true;
    default: return false;
  }
}

void App::powerOff() {
  d_.ui.showPowerOff();
  darken();
  mode_ = Mode::Off;
  d_.board.powerOff();
}

void App::setMode(Mode m, uint32_t nowMs) {
  mode_ = m;
  if (screenOn_) render(nowMs);
  else wake(nowMs);
}

void App::wake(uint32_t nowMs) {
  quietTried_ = false;  // a fresh idle spell gets its own check-in before power-off
  if (screenOn_) return;
  screenOn_ = true;
  revealsLit_ = revealCount_;  // someone is looking: the finds waiting now can show
  d_.board.setBacklight(true);
  render(nowMs);
}

void App::darken() {
  if (!screenOn_) return;
  screenOn_ = false;
  revealsLit_ = 0;
  d_.board.setBacklight(false);
}

void App::render(uint32_t nowMs) {
  lastRenderMs_ = nowMs;
  switch (mode_) {
    case Mode::Idle:
      d_.ui.showIdle(idleView());
      break;
    case Mode::Walking: {
      pollSteps(nowMs);
      uint32_t now = d_.clock.nowUtc();
      uint32_t elapsed = now > walkStartEpoch_ ? now - walkStartEpoch_ : 0;
      WalkingView v{elapsed, walkSteps_, distanceM(walkSteps_, config_.strideM), batteryPct(),
                    charge_.charging()};
      v.moving = nowMs - walkStepMs_ < kWalkStillMs;
      v.stepMs = d_.steps.stepMs();
      d_.ui.showWalking(v);
      break;
    }
    case Mode::Summary:
      d_.ui.showSummary(summary_);
      break;
    case Mode::Stats: {
      int32_t day = today();
      StatsView v{stats_.onDay(day), stats_.lastSevenDays(day), stats_.allTime, queue_.size(), {}, -1, statsAllTime_};
      for (int i = 0; i < DeviceStats::kDays; i++) v.days[i] = stats_.onDay(day - (DeviceStats::kDays - 1) + i);
      bool valid = d_.clock.valid();
      if (valid) v.weekday = ((day + 4) % 7 + 7) % 7;  // day 0, 1970-01-01, was a Thursday
      if (cat()) {
        for (int i = 0; valid && i < DeviceStats::kDays; i++) {
          StepDay d = log_.onDay(day - (DeviceStats::kDays - 1) + i);
          v.daySteps[i] = d.steps;
          v.dayGoal[i] = d.goal;
        }
        v.daySteps[DeviceStats::kDays - 1] = log_.shownToday(valid);
        v.dayGoal[DeviceStats::kDays - 1] = config_.stepGoal;
        v.streak = valid ? log_.streak(day) : 0;
        v.bestStreak = log_.bestStreak(valid ? day : -2);
        v.daysMet = log_.daysMet();
        v.daysCounted = log_.daysCounted();
        v.totalSteps = log_.totalSteps();
        v.totalM = distanceM(v.totalSteps, config_.strideM);
        v.daysQueued = log_.pendingCount();
      }
      d_.ui.showStats(v);
      break;
    }
    case Mode::Info: {
      // This power-on's last sync, else the last good one in flash: the egg switches itself off 2
      // minutes after its last use, so without it LAST SYNC would nearly always read NOT YET.
      SyncOutcome last = lastSync_.outcome;
      uint32_t since = UINT32_MAX;
      uint32_t now = d_.clock.nowUtc();
      if (last != SyncOutcome::Never) {
        since = (nowMs - lastSyncMs_) / 1000;
      } else if (lastCheckIn_ && d_.clock.valid() && now >= lastCheckIn_) {
        last = SyncOutcome::Ok;
        since = now - lastCheckIn_;
      }
      InfoView v{id_.deviceId, id_.firmware, batteryPct(), last, since, queue_.size(), networks_.size(), {}};
      strncpy(v.lastNetwork, networks_.lastUsed(), sizeof(v.lastNetwork) - 1);
      v.charging = charge_.charging();
      v.pair = !unhatched();
      d_.ui.showInfo(v);
      break;
    }
    case Mode::Setup:
      showSetup(nowMs);
      break;
    case Mode::Menu:
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal:
      d_.ui.showMenu(menuView());
      break;
    case Mode::Care:
    case Mode::Feed:
    case Mode::Litter:
      d_.ui.showCare(careView());
      break;
    case Mode::Game:
      gameFrameMs_ = nowMs;
      d_.ui.showGame(game_.view());
      break;
    case Mode::Find:
      d_.ui.showFind(revealing_);
      break;
    case Mode::Treasures:
      d_.ui.showTreasures(treasuresView());
      break;
    case Mode::Toys:
    case Mode::Picker:
      d_.ui.showToys(toysView());
      break;
    case Mode::Update:
    case Mode::Updating:
      updateRenderMs_ = nowMs;
      d_.ui.showUpdate(updateView());
      break;
    case Mode::Ring: {
      RingView v;
      v.group = ringGroup_;
      d_.ui.showRing(v);
      break;
    }
    case Mode::Sync:
      d_.ui.showSyncing();
      break;
    case Mode::SwitchingOff:
      d_.ui.showSwitchingOff();
      break;
    case Mode::Off:
      break;
  }
}

IdleView App::idleView() {
  uint32_t now = d_.clock.nowUtc();
  uint32_t since = stats_.lastWalkEnd && now >= stats_.lastWalkEnd ? now - stats_.lastWalkEnd : UINT32_MAX;
  bool valid = d_.clock.valid();
  IdleView v{queue_.size(), batteryPct(), since, lastSync_.outcome, valid, -1, 0.0f,
             moodFor(stats_.lastWalkEnd != 0, since, config_.walkEveryH)};
  v.charging = charge_.charging();
  v.chargeMe = chargeMeShown();
  v.update = updateNotice();
  if (unhatched()) {
    v.unhatched = true;
    v.hatch = static_cast<uint8_t>(hatch_ * 100 / kHatchJolts);
  } else if (catHatching()) {
    v.catHatching = true;
    v.catPct = static_cast<int8_t>(catPct_);
  }
  bool pairedToday = false;
  if (valid) {
    int32_t offset = d_.clock.utcOffsetS(now);
    int64_t local = static_cast<int64_t>(now) + offset;
    v.localTimeS = static_cast<int32_t>((local % 86400 + 86400) % 86400);
    v.todayM = stats_.onDay(localDay(now, offset)).distanceM;
    v.careDue = careDue();
    pairedToday = config_.pairedAtS > DeviceConfig::kPairedBeforeClock &&
                  localDay(config_.pairedAtS, d_.clock.utcOffsetS(config_.pairedAtS)) == localDay(now, offset);
  }
  if (cat()) {
    v.stepsToday = log_.shownToday(valid);
    v.stepGoal = config_.stepGoal;
    v.todayM = distanceM(v.stepsToday, config_.strideM);
    // His mood bar: his steps, the day's care and what his games gave (mood.h).
    const uint8_t care = careDoneToday(), hearts = gameHeartsToday();
    const CatFeeling feeling = catFeelingFor(v.localTimeS, v.stepsToday, v.stepGoal, pairedToday, care, hearts);
    v.mood = feeling.mood;
    v.moodBlocks = feeling.blocks;
    if (gainPending_ && nowMs_ - gainAtMs_ >= kGainWaitMs) gainPending_ = false;  // the screen went dark first
    if (gainPending_ && screenOn_ && mode_ == Mode::Idle) {  // +N once, on the first view after the care
      gainPending_ = false;
      v.gain = true;
      v.gainKind = gainKind_;
      v.gainHearts = gainHearts_;
      v.gainToy = gainToy_;
      v.gainLeft = gainLeft_;
      // The bar as it was: the blocks that blink are the ones it added.
      const bool game = gainKind_ == CatCare::Fetch || gainKind_ == CatCare::Play;
      const uint8_t careWas = game || !gainHearts_ ? care : care & static_cast<uint8_t>(~careBit(gainKind_));
      const uint8_t heartsWas = game ? static_cast<uint8_t>(hearts - std::min(hearts, gainHearts_)) : hearts;
      const uint8_t was = catFeelingFor(v.localTimeS, v.stepsToday, v.stepGoal, pairedToday, careWas, heartsWas).blocks;
      if (feeling.mood != Mood::Sleeping && was < feeling.blocks) v.gainBlink = static_cast<uint8_t>(feeling.blocks - was);
    }
    v.moving = stepsSeen_ && nowMs_ - lastStepMs_ < kMovingMs;
    if (v.moving) v.stepMs = d_.steps.stepMs();  // he trots in step with whoever carries him
    v.streak = valid ? log_.streak(localDay(now, d_.clock.utcOffsetS(now))) : 0;
    v.fedAtS = log_.today().met() ? fedAtS_ : -1;
    if (fedPending_ && screenOn_ && mode_ == Mode::Idle) {  // FED! once, for whoever looks first
      v.fed = true;
      fedPending_ = false;
      fedUntilMs_ = nowMs_ + kFedShowMs;
    }
    if (driveKey() && drives_.open()) {
      v.driving = true;
      v.driveS = (nowMs_ - driveStartMs_) / 1000;
    } else if (driveKey() && driveDoneUntilMs_ && drives_.size()) {
      const Drive& d = drives_.at(drives_.size() - 1);
      v.driveDone = true;
      v.driveS = d.seconds;
      v.driveSteps = d.steps;
      v.driveOldSteps = d.oldSteps;
    }
  }
  return v;
}

void App::pollSteps(uint32_t nowMs) {
  lastPollMs_ = nowMs;
  uint32_t raw = d_.steps.steps();
  if (raw < lastRaw_) stepBase_ += lastRaw_;  // the IMU counter restarted from zero
  lastRaw_ = raw;
  uint32_t total = stepBase_ + raw;
  if (total > walkSteps_) walkStepMs_ = nowMs;
  walkSteps_ = total;
}

// Setup mode starts: a new pairing code, the radio on, then a new token, whose hash luna-info shows.
void App::enterSetup(uint32_t nowMs) {
  uint8_t r[kTokenBytes];
  do d_.board.randomBytes(r, sizeof(r));
  while (!codeFromBytes(r, sizeof(r), setupCode_));
  char name[kRadioNameMax];
  radioName(id_.deviceId, name);
  if (!d_.radio.start(name, setupCode_)) {
    beep(Beep::Error);
    memset(setupCode_, 0, sizeof(setupCode_));
    if (mode_ == Mode::Setup) setMode(Mode::Idle, nowMs);  // a restart with a new code that failed
    return;
  }
  // Made once the radio is on, when the chip's random numbers are truly random.
  d_.board.randomBytes(r, sizeof(r));
  tokenFromBytes(r, setupToken_);
  memset(r, 0, sizeof(r));
  setup_.begin(nowMs);
  answerInfo();
  lastInputMs_ = nowMs;
  setMode(Mode::Setup, nowMs);
}

// What luna-info answers: the egg, the new token's hash, and why a join just failed.
void App::answerInfo() {
  char hash[kTokenMax];
  tokenHash(setupToken_, hash);
  d_.radio.setInfo(
      infoAnswer(id_.deviceId, id_.mac, id_.firmware, hash, config_.miles, setup_.joinFailure(), setup_.net()));
}

void App::updateSetup(uint32_t nowMs, Event boot, Key key) {
  lastInputMs_ = nowMs;  // lit throughout, so it never powers off under a phone
  if (boot == Event::Long && walks()) {
    endSetup();
    startWalk(nowMs);
    return;
  }
  if (key == Key::Cancel) {
    endSetup();
    setMode(Mode::Idle, nowMs);
    return;
  }
  bool changed = false;
  for (int i = 0; i < 8; i++) {  // the radio keeps the rest for the next pass
    SetupNews n = d_.radio.poll();
    if (n.kind == SetupNews::Kind::None) break;
    changed |= setup_.take(n, nowMs);
    memset(n.pass, 0, sizeof(n.pass));
  }
  if (setup_.step() == SetupStep::Checking) {
    // On the network: before the egg calls it joined, does the backend answer from there? A network
    // with a sign-in page, or a router that is offline, lets the egg in and leads nowhere, and the
    // egg would pair and never sync. The screen and luna-info say so first: the check blocks.
    answerInfo();
    showSetup(nowMs);
    const bool online = d_.net.reach(kReachMs);
    d_.radio.confirmJoin(online);
    setup_.checked(online);
    lastInputMs_ = nowMs = d_.net.ms();
    changed = true;
  }
  if (changed) answerInfo();  // a join that failed, or one that is being tried again
  if (setup_.step() == SetupStep::Paired) {
    finishSetup(nowMs);
  } else if (setup_.codeSpent()) {
    endSetup();
    enterSetup(nowMs);  // a new code, a new token, and the same 5 minutes as any new session
  } else if (setup_.expired(nowMs)) {
    endSetup();
    setMode(Mode::Idle, nowMs);
  } else if (changed) {
    showSetup(nowMs);
  }
}

// The phone committed: the backend has the token's hash. Keep the token and the network, become
// the pet the app chose, and sync.
void App::finishSetup(uint32_t nowMs) {
  showSetup(nowMs);  // PAIRED! while the radio winds down
  // A commit with no pet is the dog app as it was before cats: a new egg becomes a dog.
  Pet pet = setup_.committedPet();
  if (pet == Pet::Unset && config_.pet == Pet::Unset) pet = Pet::Dog;
  if (pet == Pet::Cat && config_.pet == Pet::Unset) {
    // Hatched just now: the egg stays an egg until the first sync names his look (or says he's
    // Waymond as built in).
    memset(catWant_, 0, kSha256Bytes);
    catWantSize_ = kCatAwaited;
    d_.storage.saveCatWant(catWant_, catWantSize_);
  }
  if (pet != Pet::Unset) setPetFromApp(pet, nowMs);
  // Paired today, as the backend's paired_at says: a cat has his first day (catFeelingFor).
  pairedAtRaw_ = d_.clock.nowUtc();
  config_.pairedAtS = d_.clock.valid() ? pairedAtRaw_ : DeviceConfig::kPairedBeforeClock;
  d_.storage.saveConfig(config_);
  pairedAtFromSync_ = true;  // the sync below has the network's time
  memcpy(token_, setupToken_, kTokenMax);
  d_.storage.saveToken(token_);
  const SavedNetwork& net = setup_.network();
  networks_.addNewest(net.ssid, net.pass);
  networks_.setLastUsed(net.ssid);
  networks_.setRev(0);  // so the first sync brings the app's whole list, this network in it
  d_.storage.saveNetworks(networks_);
  endSetup();
  startSync();
}

// Setup mode ends, however it ends: radio off, and nothing of the session left in RAM.
void App::endSetup() {
  d_.radio.stop();
  radioUsed_ = true;
  radioOffMs_ = d_.net.ms();
  setup_.wipe();
  memset(setupToken_, 0, sizeof(setupToken_));
  memset(setupCode_, 0, sizeof(setupCode_));
}

void App::showSetup(uint32_t nowMs) {
  SetupView v{};
  memcpy(v.code, setupCode_, kCodeMax);
  radioName(id_.deviceId, v.radioName);
  v.step = setup_.step();
  v.wrongCode = setup_.wrongCode();
  v.notFound = setup_.notFound();
  v.noAnswer = setup_.noAnswer();
  v.noInternet = setup_.noInternet();
  strncpy(v.network, setup_.network().ssid, sizeof(v.network) - 1);
  v.counting = setup_.counting();
  v.msLeft = v.counting ? setup_.msLeft(nowMs) : 0;
  d_.ui.showSetup(v);
}

void App::applyTimezone() { d_.clock.setTimezone(timezoneRule(config_)); }

void App::applyStyle() {
  ScreenStyle st;
  strncpy(st.petName, config_.petName, sizeof(st.petName) - 1);
  st.miles = config_.miles;
  st.pet = config_.pet;
  st.driveKey = driveKey();
  d_.ui.setStyle(st);
}

// UNITS on MENU: the egg's own setting, saved at once. The phone's unit setting never changes it.
void App::toggleUnits(uint32_t nowMs) {
  config_.miles = !config_.miles;
  d_.storage.saveConfig(config_);
  applyStyle();
  render(nowMs);
}

int32_t App::today() {
  uint32_t now = d_.clock.nowUtc();
  return localDay(now, d_.clock.utcOffsetS(now));
}

LocalNow App::localNow() {
  uint32_t now = d_.clock.nowUtc();
  return LocalNow{now, d_.clock.utcOffsetS(now), d_.clock.valid()};
}

// ---------------------------------------------------------------- a cat

// The step counter runs all day for a cat, and only for walks otherwise.
void App::applyPet(uint32_t nowMs) {
  if (cat() && !counting_) {
    d_.steps.startAllDay();
    counting_ = true;
    dayRaw_ = 0;
    lastDayPollMs_ = todaySavedMs_ = batteryCheckedMs_ = nowMs;
  } else if (!cat() && counting_) {
    pollDay(nowMs);
    if (drives_.open()) endDrive(nowMs);
    d_.steps.stopWalk();
    counting_ = false;
    d_.storage.saveStepLog(log_);  // kept: it goes up if the egg is a cat again
    todayDirty_ = goalSyncDue_ = fedPending_ = false;
  }
}

// luna-commit named a pet: it's this one from now on, before the first sync says so too.
void App::setPetFromApp(Pet p, uint32_t nowMs) {
  if (p == config_.pet) return;
  setPet(config_, p);
  d_.storage.saveConfig(config_);
  applyStyle();
  applyPet(nowMs);
}

// The steps counted since the last poll go into today's row; at midnight the day closes.
void App::pollDay(uint32_t nowMs) {
  if (!counting_) return;
  lastDayPollMs_ = nowMs;
  uint32_t raw = d_.steps.steps();
  uint32_t n = raw >= dayRaw_ ? raw - dayRaw_ : raw;  // the counter restarted from zero
  dayRaw_ = raw;
  LocalNow now = localNow();
  int32_t dayWas = log_.today().day;
  bool metWas = log_.today().met();
  if (log_.settle(now, config_.stepGoal)) {
    d_.storage.saveStepLog(log_);
    todayDirty_ = false;
    todaySavedMs_ = nowMs;
  }
  if (log_.today().day != dayWas) metWas = false;
  if (n) {
    log_.add(n, now);
    stepsSeen_ = true;
    lastStepMs_ = nowMs;
    todayDirty_ = true;
  }
  if (drives_.open()) {
    Drive& d = drives_.current();
    d.steps += n;
    uint32_t old = d_.steps.stepsWithoutBeat();
    d.oldSteps += old >= driveOldRaw_ ? old - driveOldRaw_ : old;  // it restarts with the other
    driveOldRaw_ = old;
    d.seconds = (nowMs - driveStartMs_) / 1000;
    d.samples = d_.steps.recordedSamples();
  }
  // Steps, or a sync's lower goal, or steps from before the clock was set.
  if (!metWas && log_.today().met()) reachedGoal(nowMs);
  findsForGoal();  // 25, 50, 75 and 100 % of the goal each bring something
}

// A chirp now, FED! for whoever looks next, and a sync so the phone sees it.
void App::reachedGoal(uint32_t nowMs) {
  LocalNow now = localNow();
  int64_t local = static_cast<int64_t>(now.epoch) + now.offsetS;
  fedAtS_ = now.valid ? static_cast<int32_t>((local % 86400 + 86400) % 86400) : -1;
  beep(Beep::Goal);
  d_.storage.saveStepToday(log_);
  todayDirty_ = false;
  todaySavedMs_ = nowMs;
  fedPending_ = goalSyncDue_ = true;
  if (screenOn_ && mode_ == Mode::Idle) render(nowMs);
}

void App::updateCat(uint32_t nowMs, bool idle, bool pressing) {
  if (nowMs - lastDayPollMs_ >= kDayPollMs) pollDay(nowMs);
  if (todayDirty_ && nowMs - todaySavedMs_ >= kTodaySaveMs) {
    d_.storage.saveStepToday(log_);
    todayDirty_ = false;
    todaySavedMs_ = nowMs;
  }
  if (drives_.open() && nowMs - driveSavedMs_ >= kTodaySaveMs) saveDrives(nowMs);
  if (flatBatteryOff(nowMs, pressing)) return;
  if (idle && !screenOn_ && !pressing && catSyncDue(nowMs)) {
    checkInQuietly();  // blocks for up to the 20 s budget; the steps go on counting meanwhile
    return;
  }
  // The day's count and the cat's pose follow the steps while someone looks.
  if (screenOn_ && mode_ == Mode::Idle && nowMs - lastRenderMs_ >= kRefreshMs) {
    lastRenderMs_ = nowMs;
    IdleView v = idleView();
    v.refresh = true;
    d_.ui.showIdle(v);
  }
}

// A cat, or a dog kept on for its reminders: once a minute, the battery. Two readings in a row at or
// under kFlatBatteryPct, off the charger, switch the egg off before it can't power the board. True
// when it did.
bool App::flatBatteryOff(uint32_t nowMs, bool pressing) {
  if (id_.batteryStress) return false;  // a stress-test build runs until the cell gives out
  if (nowMs - batteryCheckedMs_ < kBatteryCheckMs) return false;
  batteryCheckedMs_ = nowMs;
  int pct = batteryPct();
  flatReadings_ = !charge_.charging() && pct >= 0 && pct <= kFlatBatteryPct ? flatReadings_ + 1 : 0;
  if (flatReadings_ < 2 || pressing || mode_ == Mode::Setup) return false;
  switchOff(nowMs);
  return true;
}

// Every 2 hours with the last check-in older than that (or unknown), once for a goal reached, and
// once a day 10 minutes before the nudge hour, so the backend's evening nudge reads a fresh count
// (for a nudge at midnight, 5 minutes after it, once the new day's row exists); never under 15 %
// battery.
bool App::catSyncDue(uint32_t nowMs) {
  if (!batteryAllowsCheckIn()) return false;
  if (goalSyncDue_) return true;
  if (d_.clock.valid() && !log_.today().met()) {
    LocalNow now = localNow();
    int64_t local = static_cast<int64_t>(now.epoch) + now.offsetS;
    int32_t timeS = static_cast<int32_t>((local % 86400 + 86400) % 86400);
    int32_t at = config_.nudgeHour ? config_.nudgeHour * 3600 - static_cast<int32_t>(kNudgeLeadS) : 300;
    int32_t day = localDay(now.epoch, now.offsetS);
    if (timeS >= at && nudgeSyncDay_ != day) {
      nudgeSyncDay_ = day;
      return true;
    }
  }
  if (catSyncTried_ && nowMs - catSyncTriedMs_ < kCatSyncGapMs) return false;
  return checkInDue();
}

// Off by PWR, or a cat's flat battery: a cat's day is in flash first, and carries on at the next
// switch-on. A lit screen says so for a moment first.
void App::switchOff(uint32_t nowMs) {
  if (gameOn_) settleGame();  // a game that reached 3 keeps what it gave, as with BACK
  if (cat()) {
    pollDay(nowMs);
    d_.storage.saveStepLog(log_);
    todayDirty_ = false;
    if (drives_.open()) endDrive(nowMs);
  }
  if (holdShown_) {
    d_.ui.showHold(0);
    holdShown_ = false;
  }
  offHoldShown_ = false;  // SWITCHING OFF takes the screen, prompt and all
  pwrHeldMs_ = 0;
  if (!screenOn_) {
    powerOff();
    return;
  }
  beep(Beep::Stop);
  mode_ = Mode::SwitchingOff;
  offAtMs_ = nowMs + kSwitchingOffMs;
  render(nowMs);
}

// ---------------------------------------------------------------- care

MenuView App::menuView() const {
  MenuView v;
  switch (mode_) {
    case Mode::Reminders: v.page = MenuPage::Reminders; break;
    case Mode::Reminder: v.page = MenuPage::Reminder; break;
    case Mode::Goal: v.page = MenuPage::Goal; break;
    default: break;
  }
  v.sound = config_.sound;
  v.stepGoal = config_.stepGoal;
  for (int g = 0; g < kRemindGroups; g++) {
    v.on[g] = care_.group(static_cast<Remind>(g)).on;
    v.count[g] = care_.group(static_cast<Remind>(g)).count;
  }
  v.group = editGroup_;
  v.times = care_.group(editGroup_);
  v.index = editIndex_;
  v.updateReady = updateNotice() != UpdateNotice::None;
  return v;
}

CareView App::careView() const {
  CareView v;
  v.page = mode_ == Mode::Feed ? CarePage::Feed : mode_ == Mode::Litter ? CarePage::Litter : CarePage::Care;
  v.driving = driveKey() && drives_.open();
  v.clumps = clumps_;
  v.bowl = static_cast<uint8_t>(bowl_ * 100 / kFeedJolts);
  v.done = (mode_ == Mode::Feed && fed()) || (mode_ == Mode::Litter && clumps_ == 0);
  return v;
}

// SOUND on MENU: the egg's own, saved at once. Switched back on, it beeps to say so.
void App::toggleSound(uint32_t nowMs) {
  config_.sound = !config_.sound;
  d_.storage.saveConfig(config_);
  applySound();
  if (config_.sound) beep(Beep::Pet);
  render(nowMs);
}

void App::applySound() { d_.board.setMuted(!config_.sound); }

void App::openReminder(Remind r, uint32_t nowMs) {
  editGroup_ = r;
  editIndex_ = 0;
  setMode(Mode::Reminder, nowMs);
}

// A tap on a reminder group's page. A change is saved at once, with when it was made, for the next
// sync to take up.
void App::editReminder(Key key, uint32_t nowMs) {
  ReminderTimes& t = care_.edit(editGroup_);
  // An empty group's first time, as the backend's defaults have it.
  const uint16_t first = editGroup_ == Remind::Walk ? 11 * 60 : editGroup_ == Remind::Food ? 8 * 60 : 20 * 60;
  bool changed = false;
  switch (key) {
    case Key::Toggle:
      t.on = !t.on;
      if (t.on && t.count == 0) editIndex_ = t.add(first);  // on with nothing to ring at: one time to start
      changed = true;
      break;
    case Key::Minus:
    case Key::Plus:
      if (t.count) {
        editIndex_ = t.step(editIndex_, key == Key::Plus ? 1 : -1);
        changed = true;
      }
      break;
    case Key::PrevTime:
      if (t.count) editIndex_ = (editIndex_ + t.count - 1) % t.count;
      break;
    case Key::NextTime:
      if (t.count) editIndex_ = (editIndex_ + 1) % t.count;
      break;
    case Key::AddTime: {
      int i = t.add(first);
      if (i < 0) {
        beep(Beep::Error);  // 12 already
      } else {
        editIndex_ = i;
        changed = true;
      }
      break;
    }
    case Key::RemoveTime:
      if (t.count) {
        t.remove(editIndex_);
        if (editIndex_ >= t.count) editIndex_ = t.count ? t.count - 1 : 0;
        changed = true;
      }
      break;
    default: return;
  }
  if (editIndex_ < 0) editIndex_ = 0;
  if (changed) {
    care_.changed(editGroup_, d_.clock.valid() ? d_.clock.nowUtc() : 0);
    saveCare();
  }
  render(nowMs);
}

// DAILY GOAL's - and +: to the next whole thousand down or up, from 5,000 to 30,000.
void App::stepGoal(int dir, uint32_t nowMs) {
  uint32_t g = config_.stepGoal;
  uint32_t next = dir > 0 ? (g / kStepGoalStep + 1) * kStepGoalStep : ((g + kStepGoalStep - 1) / kStepGoalStep - 1) * kStepGoalStep;
  next = next < kMinStepGoal ? kMinStepGoal : next > kMaxStepGoal ? kMaxStepGoal : next;
  if (next != g) {
    config_.stepGoal = next;
    d_.storage.saveConfig(config_);
    care_.goalChanged(d_.clock.valid() ? d_.clock.nowUtc() : 0);
    saveCare();
    pollDay(nowMs);  // today's row takes the new goal, and a lower one can feed him now
  }
  render(nowMs);
}

// FEED: an empty bowl, and the owner shakes the egg to fill it.
void App::startFeed(uint32_t nowMs) {
  bowl_ = 0;
  d_.steps.startShakes();
  shaking_ = true;
  shakePollMs_ = nowMs;
  setMode(Mode::Feed, nowMs);
}

// The shakes so far fill the bowl. A full one checks food off, and the pet eats for a few seconds.
void App::pollShakes(uint32_t nowMs) {
  shakePollMs_ = nowMs;
  uint32_t n = d_.steps.shakes();
  if (n > kFeedJolts) n = kFeedJolts;
  if (n <= bowl_) return;
  bowl_ = n;
  lastInputMs_ = nowMs;  // someone is shaking it: the screen stays lit
  if (fed()) {
    endShakes();
    careGain(CatCare::Feed);
    checkOff(CareKind::Food);
    beep(Beep::Pet);
    careUntilMs_ = nowMs + kFeedMs;
  }
  render(nowMs);
}

void App::endShakes() {
  if (!shaking_) return;
  shaking_ = false;
  hatch_ = 0;  // an egg's cracks go with them: the next shakes start from none
  d_.steps.stopShakes();
}

// An unhatched egg's home screen: INFO, and shaking it while the screen is lit. A BOOT press does
// nothing more than light the screen (there is no MENU yet); PWR holds work as on any home screen.
void App::updateEgg(uint32_t nowMs, Event b, Event p, Key key) {
  (void)b;
  if (key == Key::Info) {
    setMode(Mode::Info, nowMs);
    return;
  }
  if (p == Event::Long) {
    startSync();
    return;
  }
  if (!hatching()) return;
  if (!shaking_) {  // the screen just lit, or came back from INFO or setup mode: from the start
    d_.steps.startShakes();
    shaking_ = true;
    shakePollMs_ = nowMs;
  }
  if (nowMs - shakePollMs_ >= kShakePollMs) pollHatch(nowMs);
}

// The shakes so far crack the egg, a chime as each crack shows; as many as fill FEED's bowl open
// setup mode, for the app, with the hatch's chime once its screen is up.
void App::pollHatch(uint32_t nowMs) {
  shakePollMs_ = nowMs;
  uint32_t n = d_.steps.shakes();
  if (n > kHatchJolts) n = kHatchJolts;
  if (n <= hatch_) return;
  const uint32_t was = hatch_ * 100 / kHatchJolts;
  hatch_ = n;
  lastInputMs_ = nowMs;  // someone is shaking it: the screen stays lit
  if (hatch_ >= kHatchJolts) {
    endShakes();
    enterSetup(nowMs);
    if (mode_ == Mode::Setup) beep(Beep::Hatched);
    return;
  }
  render(nowMs);  // the crack shows as its chime plays
  const uint32_t now = hatch_ * 100 / kHatchJolts;
  if (was < kSecondCrackPct && now >= kSecondCrackPct) beep(Beep::SecondCrack);
  else if (was < kFirstCrackPct && now >= kFirstCrackPct) beep(Beep::FirstCrack);
}

// Unpaired in the app: the egg forgets its pet and the pet's name and shows the egg again. The next
// pairing makes it whatever the app that pairs it says, and a cat hatches with a new look.
void App::resetToEgg(uint32_t nowMs) {
  if (config_.pet == Pet::Unset && !config_.petName[0]) return;
  config_.pet = Pet::Unset;
  config_.petName[0] = '\0';
  d_.storage.saveConfig(config_);
  dropCat();  // the next pairing hatches a new one
  applyStyle();
  applyPet(nowMs);  // a cat's steps stop counting, and his day so far is saved
}

// The pack in flash, if it is the one that was saved (its hash is the one kept beside it) and
// sound, and the pack the backend last wanted. One that changed in flash isn't drawn: the egg then
// holds none, and the next sync fetches it again.
void App::loadCat() {
  if (!d_.storage.loadCatWant(catWant_, catWantSize_)) catWantSize_ = 0;
  if (config_.pet != Pet::Cat) return;
  size_t len = 0;
  uint8_t saved[kSha256Bytes] = {}, sha[kSha256Bytes];
  uint8_t* bytes = d_.storage.loadCatPack(len, saved);
  CatPack pack;
  if (bytes) sha256(bytes, len, sha);
  if (bytes && memcmp(sha, saved, kSha256Bytes) == 0 && readCatPack(bytes, len, pack)) {
    useCat(bytes, len, &pack, sha);
  } else {
    free(bytes);
  }
}

// After a sync that said which pack the egg should hold: none (Waymond as built in), the one it
// has, or a new one, fetched there and then.
void App::takeCatArt() {
  if (lastSync_.catArtNone) {
    dropCat();
    return;
  }
  if (catWantSize_ != lastSync_.catArtSize || memcmp(catWant_, lastSync_.catArtSha, kSha256Bytes) != 0) {
    memcpy(catWant_, lastSync_.catArtSha, kSha256Bytes);
    catWantSize_ = lastSync_.catArtSize;
    d_.storage.saveCatWant(catWant_, catWantSize_);
  }
  if (!catWanted() || catWantSize_ == kCatAwaited || lastSync_.catArtUrl.empty()) return;
  fetchCat(lastSync_.catArtUrl);
}

// The home screen is up: idle, or a sync shown on it.
bool App::homeShown() const { return screenOn_ && (mode_ == Mode::Idle || mode_ == Mode::Sync); }

// The pack wanted, over the Wi-Fi the sync kept: into memory, resuming with a Range request after a
// drop, then checked against its sha256 and read as a pack, kept in flash, and drawn. Meanwhile a
// cat with no look yet shows the egg, HATCHING, cracking as the bytes come (catPct_), with the
// chimes an unhatched egg's shakes make as each crack shows (Bryan, 15 November 2026). The egg
// stays up, fully cracked, through the seconds the save to flash takes: the cat shows, with the
// hatch's chime, only when all of it is done, so nothing looks stuck with him already on screen.
// False leaves everything as it was, for the next sync to try again.
bool App::fetchCat(const std::string& url) {
  const uint32_t size = catWantSize_ == kCatAwaited ? 0 : catWantSize_;
  freeStaleCat();
  uint8_t* buf = size ? d_.storage.catBuffer(size) : nullptr;
  if (!buf) return false;
  Network& net = d_.net;
  const uint32_t start = net.ms();
  uint32_t got = 0, lastData = start, openedAt = 0;
  int tries = 0;
  bool open = false;
  int shownPct = -1;
  const bool hatching = homeShown() && catHatching();  // seen and heard: his first look, on a lit home screen
  auto show = [&](int pct) {
    if (pct == shownPct) return;
    const int was = shownPct;
    shownPct = catPct_ = pct;
    if (homeShown() && catHatching()) d_.ui.showIdle(idleView());
    if (!hatching) return;
    if (was < kSecondCrackPct && pct >= kSecondCrackPct) beep(Beep::SecondCrack);
    else if (was < kFirstCrackPct && pct >= kFirstCrackPct) beep(Beep::FirstCrack);
  };
  show(0);
  while (got < size && net.ms() - start < kCatFetchMs && tries < kCatTries) {
    if (!open) {
      uint32_t length = 0;
      const int status = net.openDownload(url.c_str(), got, 10000, length);
      if (status == Network::kNoWifi) break;
      if (status == 200) got = 0;  // the whole file, whatever was asked
      if ((status != 200 && status != 206) || (length != 0 && length != size - got)) {
        net.closeDownload();
        tries++;
        net.waitMs(kCatRetryMs);
        continue;
      }
      open = true;
      openedAt = got;
      lastData = net.ms();
    }
    const int n = net.readDownload(buf + got, std::min<uint32_t>(8192, size - got), 50);
    if (n < 0 || (n == 0 && net.ms() - lastData >= kCatStallMs)) {
      net.closeDownload();
      open = false;
      tries = got - openedAt >= 64 * 1024 ? 1 : tries + 1;  // one that brought plenty was worth it
      continue;
    }
    if (n == 0) continue;
    got += static_cast<uint32_t>(n);
    lastData = net.ms();
    show(static_cast<int>(static_cast<uint64_t>(got) * 100 / size));
  }
  net.closeDownload();
  uint8_t sha[kSha256Bytes];
  CatPack pack;
  bool ok = got == size;
  if (ok) {
    sha256(buf, size, sha);
    ok = memcmp(sha, catWant_, kSha256Bytes) == 0 && readCatPack(buf, size, pack);
  }
  if (!ok) {
    catPct_ = -1;
    free(buf);
    if (homeShown()) d_.ui.showIdle(idleView());
    return false;
  }
  d_.storage.saveCatPack(buf, size, sha);  // drawn even if FAT says no; then fetched again at power-on
  catPct_ = -1;
  useCat(buf, size, &pack, sha);
  if (homeShown()) d_.ui.showIdle(idleView());
  if (hatching) {
    beep(Beep::Hatched);
    catHatchedNow_ = true;
  }
  return true;
}

// The screens draw this pack from now on (nullptr: Waymond as built in). The one drawn until now is
// kept until the next swap, as the screen task may be mid-frame with it; the one before that goes.
void App::useCat(uint8_t* bytes, size_t len, const CatPack* pack, const uint8_t sha[kSha256Bytes]) {
  (void)len;
  const int s = catNext_;  // not drawn since the last swap
  catNext_ ^= 1;
  free(cat_[s].bytes);
  cat_[s] = CatArt();
  if (bytes) {
    cat_[s].bytes = bytes;
    cat_[s].pack = *pack;
    memcpy(catHeld_, sha, kSha256Bytes);
  } else {
    memset(catHeld_, 0, kSha256Bytes);
  }
  catSlot_ = bytes ? s : -1;
  kit::setCatPack(bytes ? &cat_[s].pack : nullptr);
}

// The pack drawn before the one drawn now: gone before a download, so the egg holds two at most.
void App::freeStaleCat() {
  CatArt& stale = cat_[catNext_];
  free(stale.bytes);
  stale = CatArt();
}

// No hatched look wanted (or unpaired): Waymond as built in, and nothing kept. The kept pack goes
// whether or not it is the one drawn: one that couldn't be read at power-on is still in flash.
void App::dropCat() {
  if (catWantSize_) {
    memset(catWant_, 0, kSha256Bytes);
    catWantSize_ = 0;
    d_.storage.saveCatWant(catWant_, 0);
  }
  d_.storage.removeCatPack();
  if (catSlot_ >= 0) useCat(nullptr, 0, nullptr, nullptr);
}

// A cat whose look the backend has named and that the egg doesn't hold: fetched at a sync.
bool App::catWanted() const {
  return config_.pet == Pet::Cat && catWantSize_ &&
         (catSlot_ < 0 || memcmp(catHeld_, catWant_, kSha256Bytes) != 0);
}

// One that has no look on the egg yet, or hasn't heard which it is since hatching: the egg,
// HATCHING. A new bow tie keeps the cat drawn as he was until it comes.
bool App::catHatching() const { return catWanted() && catSlot_ < 0; }

// CLEAN LITTER: three clumps in the box; it is checked off once the last is scooped.
void App::startLitter(uint32_t nowMs) {
  clumps_ = 0b111;
  setMode(Mode::Litter, nowMs);
}

void App::scoop(int clump, uint32_t nowMs) {
  uint8_t bit = static_cast<uint8_t>(1u << clump);
  if (!(clumps_ & bit)) return;
  clumps_ &= static_cast<uint8_t>(~bit);
  beep(Beep::Pet);
  if (clumps_ == 0) {
    careGain(CatCare::Clean);
    checkOff(CareKind::Litter);
    careUntilMs_ = nowMs + kLitterDoneMs;
  }
  render(nowMs);
}

// A check-off, kept in flash until a sync takes it. A fresh one is worth a sync right away, even
// soon after one that failed.
void App::checkOff(CareKind k) {
  care_.checkOff(k, d_.clock.nowUtc(), d_.clock.valid());
  saveCare();
  careTried_ = false;
}

void App::saveCare() { d_.storage.saveCare(care_); }

bool App::careSyncDue(uint32_t nowMs) {
  if (!token_[0] || networks_.empty() || !care_.pending(cat()) || !batteryAllowsCheckIn()) return false;
  return !careTried_ || nowMs - careTriedMs_ >= kCareRetryMs;
}

// ---------------------------------------------------------------- rings

bool App::hasGroup(Remind g) const {
  switch (g) {
    case Remind::Walk: return walks();
    case Remind::Food: return walks() || cat();
    case Remind::Litter: return cat();
  }
  return false;
}

bool App::remindsOn() const {
  for (int g = 0; g < kRemindGroups; g++) {
    const ReminderTimes& t = care_.group(static_cast<Remind>(g));
    if (hasGroup(static_cast<Remind>(g)) && t.on && t.count) return true;
  }
  return false;
}

int64_t App::localSeconds() {
  uint32_t now = d_.clock.nowUtc();
  return static_cast<int64_t>(now) + d_.clock.utcOffsetS(now);
}

// What checks a group off: the last walk's end for walks, the latest FEED or CLEAN LITTER for the
// others, the egg's own or the app's.
int64_t App::lastCheck(Remind g, int64_t offsetS) const {
  uint32_t at = g == Remind::Walk   ? stats_.lastWalkEnd
                : g == Remind::Food ? care_.lastCare(CareKind::Food)
                                    : care_.lastCare(CareKind::Litter);
  return at ? static_cast<int64_t>(at) + offsetS : 0;
}

// The groups whose time came and nothing has checked off yet, a bit each.
// The day's care for a cat's mood bar: what the egg saw done today, and FEED or CLEAN checked off
// today on the egg or in the app.
uint8_t App::careDoneToday() {
  const bool valid = d_.clock.valid();
  const int32_t day = valid ? today() : -1;
  if (day != careDay_) {
    careDay_ = day;
    careDone_ = 0;
  }
  uint8_t done = careDone_;
  if (valid) {
    const CareKind kinds[] = {CareKind::Food, CareKind::Litter};
    const CatCare cares[] = {CatCare::Feed, CatCare::Clean};
    for (int i = 0; i < 2; i++) {
      const uint32_t at = care_.lastCare(kinds[i]);
      if (at && localDay(at, d_.clock.utcOffsetS(at)) == day) done |= careBit(cares[i]);
    }
  }
  return done;
}

bool App::markCare(CatCare c) {
  const bool first = !(careDoneToday() & careBit(c));
  careDone_ |= careBit(c);
  return first;
}

// A cat's care just done: his bar's block if it is the day's first, and the +1 moment on the home
// screen either way. Before the check-off is kept, which would make it look done already.
void App::careGain(CatCare c) {
  if (cat()) gainAtHome(c, markCare(c) ? 1 : 0, nowMs_);
}

void App::gainAtHome(CatCare c, uint8_t hearts, uint32_t nowMs, Toy toy, int left) {
  gainKind_ = c;
  gainHearts_ = hearts;
  gainToy_ = toy;
  gainLeft_ = static_cast<int16_t>(left);
  gainAtMs_ = nowMs;
  gainPending_ = true;
}

uint8_t App::careDue() {
  if (!d_.clock.valid()) return 0;
  const int64_t now = localSeconds(), offset = now - d_.clock.nowUtc();
  uint8_t due = 0;
  for (int g = 0; g < kRemindGroups; g++) {
    Remind r = static_cast<Remind>(g);
    if (hasGroup(r) && ringWaiting(care_.group(r), now, lastCheck(r, offset))) due |= static_cast<uint8_t>(1u << g);
  }
  return due;
}

// On the home screen, lit or dark (not under FED! or a drive's numbers): a time that has come and
// not rung lights the screen with RING and its sound.
bool App::startRing(uint32_t nowMs) {
  if (!d_.clock.valid() || fedUntilMs_ || driveDoneUntilMs_) return false;
  const int64_t now = localSeconds(), offset = now - d_.clock.nowUtc();
  for (int g = 0; g < kRemindGroups; g++) {
    Remind r = static_cast<Remind>(g);
    if (!hasGroup(r)) continue;
    int64_t at = ringDue(care_.group(r), now, lastCheck(r, offset), rangFor_[g]);
    if (!at) continue;
    rangFor_[g] = at;
    ringGroup_ = r;
    ringPlays_ = 0;
    ringLitUntilMs_ = nowMs + kRingLitMs;
    lastInputMs_ = nowMs;
    setMode(Mode::Ring, nowMs);
    playRing(nowMs);
    return true;
  }
  return false;
}

void App::playRing(uint32_t nowMs) {
  Sound s = ringGroup_ == Remind::Walk     ? Sound::DogWalk
            : ringGroup_ == Remind::Litter ? Sound::CatLitter
            : cat()                        ? Sound::CatFood
                                           : Sound::DogFood;
  d_.board.play(s);  // about a second
  ringPlays_++;
  ringPlayedMs_ = nowMs;
}

// Five minutes before a time that would ring (nothing on the egg has checked it off), once.
bool App::preSyncDue() {
  if (!token_[0] || networks_.empty() || !d_.clock.valid() || !batteryAllowsCheckIn()) return false;
  const int64_t now = localSeconds(), offset = now - d_.clock.nowUtc();
  bool due = false;
  for (int g = 0; g < kRemindGroups; g++) {
    Remind r = static_cast<Remind>(g);
    const ReminderTimes& t = care_.group(r);
    if (!hasGroup(r) || !t.on) continue;
    int64_t next = nextTime(t, now);
    if (!next || next - now > kPreSyncS || next == preSyncFor_[g]) continue;
    preSyncFor_[g] = next;  // groups sharing the time share the sync
    if (lastCheck(r, offset) < skipsFrom(t, next)) due = true;
  }
  return due;
}

// ---------------------------------------------------------------- a drive-log build's drives

// DRIVE starts a drive, STOP ends it. The steps counted up to the tap go before it, or into it.
void App::toggleDrive(uint32_t nowMs) {
  pollDay(nowMs);
  if (drives_.open()) {
    endDrive(nowMs);
    beep(Beep::Stop);
    driveDoneUntilMs_ = nowMs + kDriveDoneMs;
  } else {
    LocalNow now = localNow();
    Drive& d = drives_.start(now.valid ? now.epoch : 0);
    driveStartMs_ = nowMs;
    driveOldRaw_ = d_.steps.stepsWithoutBeat();
    d_.steps.startRecording(d.number, d.startUtc);
    beep(Beep::Start);
    driveDoneUntilMs_ = 0;
    saveDrives(nowMs);
  }
  render(nowMs);
}

// Call pollDay() first, so the drive has its last steps.
void App::endDrive(uint32_t nowMs) {
  Drive& d = drives_.current();
  d.seconds = (nowMs - driveStartMs_) / 1000;
  d.samples = d_.steps.stopRecording();
  drives_.end();
  saveDrives(nowMs);
}

void App::saveDrives(uint32_t nowMs) {
  d_.storage.saveDriveLog(drives_);
  driveSavedMs_ = nowMs;
}

bool App::forgetDrives() {
  if (drives_.open()) return false;
  drives_.clear();
  driveDoneUntilMs_ = 0;
  d_.storage.saveDriveLog(drives_);
  return true;
}

// ---------------------------------------------------------------- updates
// ota.h and docs/ota.md. The download goes into the spare slot while this firmware carries on, and
// only a whole, checked download is ever booted; a new build stays on probation until a sync shows
// it works, and the chip goes back to this one if it doesn't.

UpdateNotice App::updateNotice() const {
  if (id_.build == 0) return UpdateNotice::None;  // a development build: never offered one
  UpdateNotice n = ota_.notice(id_.build, d_.clock.nowUtc(), d_.clock.valid());
  if (n == UpdateNotice::Banner && driveKey() && drives_.open()) n = UpdateNotice::Badge;  // busy driving
  return n;
}

UpdatePower App::updatePowerNow() const {
  return updatePower(updateCharging() ? -1 : updatePct(), updateCharging());
}

void App::fakeBattery(int pct, bool charging) {
  fakePct_ = pct < 0 ? -1 : pct;
  fakeCharging_ = charging;
  if (mode_ == Mode::Update) render(nowMs_);  // the page follows, as it does the charger
}

int App::updatePct() const { return fakePct_ >= 0 ? fakePct_ : d_.board.batteryPct(); }  // raw: a download stops at once

int App::batteryPct() const {
  int pct = level_.pct(nowMs_);
  return pct != BatteryLevel::kNone ? pct : d_.board.batteryPct();
}

bool App::chargeMeShown() {
  int pct = batteryPct();
  if (charge_.charging() || pct < 0) chargeMe_ = false;
  else if (pct <= kLowBatteryPct) chargeMe_ = true;
  else if (pct >= kChargeMeClearPct) chargeMe_ = false;
  return chargeMe_;
}
bool App::updateCharging() const { return fakePct_ >= 0 ? fakeCharging_ : charge_.charging(); }

// At switch-on: a new build on probation goes on to prove itself; an earlier firmware that finds
// itself running again after an install says the update was undone, and tells the backend.
void App::beginUpdates(uint32_t nowMs) {
  if (d_.slot && d_.slot->unconfirmed()) {
    mode_ = Mode::Updating;
    updateStage_ = UpdateStage::Finishing;
    updateTries_ = 0;
    updateAtMs_ = nowMs + 500;  // FINISHING UP is on the screen before the sync blocks
    return;
  }
  const uint32_t crashed = d_.slot ? d_.slot->fellBackFrom() : 0;
  if (crashed && crashed != id_.build) {
    showUndone(OtaError::Crashed, crashed, nowMs);
  } else if (ota_.installBuild && ota_.installBuild != id_.build && ota_.installFrom == id_.build) {
    showUndone(OtaError::RolledBack, ota_.installBuild, nowMs);
  } else if (ota_.installBuild || ota_.installFrom) {
    // Installed and confirmed, or a USB flash since: nothing to say.
    ota_.installBuild = ota_.installFrom = 0;
    d_.storage.saveOta(ota_);
  }
}

// UPDATE FAILED, and its report, which goes up at once (the next update()) or with the next sync
// that gets through. The banner is put away for a day, so the same build isn't pushed at the owner
// straight away.
void App::showUndone(OtaError why, uint32_t build, uint32_t nowMs) {
  ota_.installBuild = ota_.installFrom = 0;
  ota_.failedBuild = build;
  ota_.failedError = why;
  if (d_.clock.valid()) ota_.laterUntil = d_.clock.nowUtc() + OtaState::kLaterS;
  d_.storage.saveOta(ota_);
  updateError_ = why;
  report_ = UpdateReport::Sending;
  updateStage_ = UpdateStage::Undone;
  updateFrom_ = Mode::Idle;
  mode_ = Mode::Update;
  lastInputMs_ = nowMs;
}

// After a sync that reached the backend and took `ota` (ota_ok): the offer it made, or that it made
// none; and the failure report that went up with it is logged. Without ota_ok the backend couldn't
// look (its database, say), so the offer and the report stay as they were.
void App::takeOffer() {
  if (!lastSync_.otaOk) return;
  bool changed = ota_.takeOffer(id_.build && lastSync_.hasOffer ? &lastSync_.offer : nullptr, id_.build);
  if (ota_.failedBuild || ota_.failedError != OtaError::None) {
    ota_.failedBuild = 0;
    ota_.failedError = OtaError::None;
    changed = true;
  }
  if (changed) d_.storage.saveOta(ota_);
}

// UPDATE READY on the home screen, or UPDATE on MENU.
void App::openUpdate(uint32_t nowMs) {
  updateFrom_ = mode_ == Mode::Menu ? Mode::Menu : Mode::Idle;
  checked_ = checking_ = false;
  updateError_ = OtaError::None;
  report_ = UpdateReport::None;
  if (!updatesPossible()) updateStage_ = UpdateStage::NoSlot;
  else if (updateNotice() != UpdateNotice::None) updateStage_ = UpdateStage::Offer;
  else updateStage_ = UpdateStage::UpToDate;
  setMode(Mode::Update, nowMs);
}

void App::updatePage(Key key, uint32_t nowMs) {
  if (report_ == UpdateReport::Sending) {
    // UPDATE FAILED: the failure goes up in a sync with the page up (SENDING A REPORT), as CHECK's
    // does. If it doesn't get through, every sync after carries it until one does.
    checkIn(false);
    lastSyncMs_ = lastInputMs_ = d_.net.ms();
    report_ = lastSync_.outcome == SyncOutcome::Ok && lastSync_.otaOk ? UpdateReport::Sent : UpdateReport::Later;
    render(d_.net.ms());
    return;
  }
  if (checking_) {
    // CHECK: a sync with the page up (it blocks for up to the 20 s budget), then the page again.
    checking_ = false;
    checkIn(false);
    // A sync the backend answered without looking for updates (no ota_ok) couldn't check either.
    checkOutcome_ = lastSync_.outcome == SyncOutcome::Ok && !lastSync_.otaOk ? SyncOutcome::ServerError
                                                                              : lastSync_.outcome;
    beep(checkOutcome_ == SyncOutcome::Ok ? Beep::Ok : Beep::Error);
    lastSyncMs_ = lastInputMs_ = d_.net.ms();
    d_.ui.showSyncResult(lastSync_);
    checked_ = true;
    updateStage_ = updateNotice() != UpdateNotice::None ? UpdateStage::Offer : UpdateStage::UpToDate;
    render(d_.net.ms());
    return;
  }
  if (key == Key::Back) {
    // LATER puts the banner away for a day; MENU's dot and NEW stay.
    if (updateStage_ == UpdateStage::Offer && d_.clock.valid()) {
      ota_.laterUntil = d_.clock.nowUtc() + OtaState::kLaterS;
      d_.storage.saveOta(ota_);
    }
    const bool done = updateStage_ == UpdateStage::Done || updateStage_ == UpdateStage::Undone;
    setMode(done ? Mode::Idle : updateFrom_, nowMs);
    return;
  }
  if (key != Key::Install) return;
  switch (updateStage_) {
    case UpdateStage::Offer:
      if (updatePowerNow() == UpdatePower::TooLow) {
        beep(Beep::Error);  // PLUG IN: it says why on the page
        render(nowMs);
      } else {
        startInstall(nowMs);
      }
      break;
    case UpdateStage::UpToDate:
      if (id_.build == 0) break;
      checking_ = true;
      render(nowMs);
      break;
    case UpdateStage::Stopped:
      if (updateError_ == OtaError::TooBig || updateError_ == OtaError::Image || updateError_ == OtaError::Withdrawn ||
          updateError_ == OtaError::NoSlot)
        break;
      if (updatePowerNow() == UpdatePower::TooLow) {
        beep(Beep::Error);
        updateStage_ = UpdateStage::Offer;  // which says to plug in
        render(nowMs);
      } else {
        startInstall(nowMs);
      }
      break;
    default: break;
  }
}

// UPDATE: GETTING READY is drawn now; the sync that asks for the download runs on the next update().
void App::startInstall(uint32_t nowMs) {
  if (!updatesPossible() || !ota_.offer.valid()) {
    beep(Beep::Error);  // the sync since took the offer back
    return;
  }
  installBuild_ = ota_.offer.build;
  strncpy(installVersion_, ota_.offer.version, sizeof(installVersion_) - 1);
  installVersion_[sizeof(installVersion_) - 1] = '\0';
  updateError_ = OtaError::None;
  updateStage_ = UpdateStage::Checking;
  lowReadings_ = 0;
  batteryReadMs_ = nowMs;
  mode_ = Mode::Updating;
  render(nowMs);
}

void App::stepUpdate(Key key, uint32_t nowMs) {
  lastInputMs_ = nowMs;  // lit throughout, and the 30 s count after it starts at its end
  switch (updateStage_) {
    case UpdateStage::Checking: askForDownload(nowMs); return;
    case UpdateStage::Reconnecting:
      if (key == Key::Stop) {  // STOP between the tries to join
        installer_.stop(d_.net);
        installEnded(OtaError::Stopped, nowMs);
      } else {
        reconnect(nowMs);
      }
      return;
    case UpdateStage::Finishing:
      if (static_cast<int32_t>(nowMs - updateAtMs_) >= 0) confirmUpdate(nowMs);
      return;
    case UpdateStage::Restarting:
      if (static_cast<int32_t>(nowMs - updateAtMs_) >= 0) d_.slot->restart();  // doesn't return on the egg
      return;
    case UpdateStage::Downloading:
    case UpdateStage::Verifying: stepDownload(key, nowMs); return;
    default: return;
  }
}

// The sync before a download: it asks for the link (it is good for an hour) and keeps Wi-Fi on.
void App::askForDownload(uint32_t nowMs) {
  checkIn(false, true);  // blocks for up to the 20 s budget
  nowMs = d_.net.ms();
  lastSyncMs_ = nowMs;
  // No answer, or one that didn't look for updates (no ota_ok): try again later.
  if (lastSync_.outcome != SyncOutcome::Ok || !lastSync_.otaOk) {
    installEnded(lastSync_.outcome == SyncOutcome::NoWifi ? OtaError::NoWifi : OtaError::Server, nowMs);
    return;
  }
  if (!lastSync_.hasOffer || lastSync_.offer.build <= id_.build) {
    installEnded(OtaError::Withdrawn, nowMs);  // takeOffer() has forgotten it, or taken a newer one
    return;
  }
  if (lastSync_.downloadUrl.empty()) {
    installEnded(OtaError::Server, nowMs);  // still on offer, but the backend sent no link
    return;
  }
  installBuild_ = lastSync_.offer.build;
  strncpy(installVersion_, lastSync_.offer.version, sizeof(installVersion_) - 1);
  installer_.begin(lastSync_.offer, lastSync_.downloadUrl, ota_, *d_.slot, d_.storage, nowMs);
  std::string().swap(lastSync_.downloadUrl);  // the installer has its own copy
  if (installer_.stage() == OtaInstaller::Stage::Failed) {
    installEnded(installer_.error(), nowMs);
    return;
  }
  updateStage_ = installer_.stage() == OtaInstaller::Stage::Verifying ? UpdateStage::Verifying : UpdateStage::Downloading;
  render(nowMs);
}

// Wi-Fi dropped mid-download: join again (each try blocks for up to kReconnectMs) and carry on from
// the last byte in flash.
void App::reconnect(uint32_t nowMs) {
  if (static_cast<int32_t>(nowMs - updateAtMs_) < 0) return;
  size_t joined = 0;
  d_.net.disconnect();
  if (d_.net.connect(networks_, kReconnectMs, joined)) {
    nowMs = d_.net.ms();
    installer_.wifiBack(nowMs);
    updateStage_ = UpdateStage::Downloading;
    render(nowMs);
    return;
  }
  nowMs = d_.net.ms();
  if (++updateTries_ >= kReconnectTries) {
    installer_.stop(d_.net, OtaError::NoWifi);
    installEnded(OtaError::NoWifi, nowMs);
    return;
  }
  updateAtMs_ = nowMs + 2000;
  render(nowMs);
}

void App::stepDownload(Key key, uint32_t nowMs) {
  if (key == Key::Stop) {
    installer_.stop(d_.net);
    installEnded(OtaError::Stopped, nowMs);
    return;
  }
  // On battery, a download stops at kUpdateAbortPct (two readings in a row, as a radio's draw makes
  // one read low), and carries on from there on the charger.
  if (nowMs - batteryReadMs_ >= kUpdateBatteryMs) {
    batteryReadMs_ = nowMs;
    int pct = updatePct();
    lowReadings_ = !updateCharging() && pct >= 0 && pct < kUpdateAbortPct ? lowReadings_ + 1 : 0;
  }
  const UpdateStage was = updateStage_;
  switch (installer_.step(d_.net, kInstallStepMs, lowReadings_ < 2)) {
    case OtaInstaller::Stage::Downloading: updateStage_ = UpdateStage::Downloading; break;
    case OtaInstaller::Stage::Verifying: updateStage_ = UpdateStage::Verifying; break;
    case OtaInstaller::Stage::NeedWifi:
      updateStage_ = UpdateStage::Reconnecting;
      updateTries_ = 0;
      updateAtMs_ = d_.net.ms();
      render(d_.net.ms());
      return;
    case OtaInstaller::Stage::Ready: installReady(d_.net.ms()); return;
    case OtaInstaller::Stage::Failed: installEnded(installer_.error(), d_.net.ms()); return;
    default: return;
  }
  nowMs = d_.net.ms();
  if (updateStage_ != was || nowMs - updateRenderMs_ >= kUpdateRenderMs) render(nowMs);
}

// An install that stopped short: UPDATE PAUSED or UPDATE FAILED, the radio off, and the reason for
// the backend; a failure's report goes up at once (the next update()).
void App::installEnded(OtaError why, uint32_t nowMs) {
  d_.net.disconnect();
  ota_.failedBuild = installBuild_;
  ota_.failedError = why;
  d_.storage.saveOta(ota_);
  if (why != OtaError::Stopped) beep(Beep::Error);
  updateError_ = why;
  report_ = otaReported(why) ? UpdateReport::Sending : UpdateReport::None;
  updateStage_ = UpdateStage::Stopped;
  mode_ = Mode::Update;
  radioUsed_ = true;
  radioOffMs_ = nowMs;
  lastInputMs_ = nowMs;
  render(nowMs);
}

// The whole download is in the spare slot and checks out: boot it. Everything the egg has is in
// flash first, as switching off would leave it.
void App::installReady(uint32_t nowMs) {
  d_.net.disconnect();
  radioUsed_ = true;
  radioOffMs_ = nowMs;
  ota_.installBuild = installBuild_;
  ota_.installFrom = id_.build;
  ota_.forgetProgress();
  d_.storage.saveOta(ota_);  // before the switch: the firmware that boots next reads it
  if (!d_.slot->activate()) {
    ota_.installBuild = ota_.installFrom = 0;
    installEnded(OtaError::Image, nowMs);  // a fresh download next time, not this one again
    return;
  }
  if (cat()) {
    pollDay(nowMs);
    d_.storage.saveStepLog(log_);
    todayDirty_ = false;
    if (drives_.open()) endDrive(nowMs);
  }
  beep(Beep::Ok);
  updateStage_ = UpdateStage::Restarting;
  updateAtMs_ = nowMs + kRestartShowMs;
  render(nowMs);
}

// The new build's first switch-on: a sync that reaches the backend proves it can still fetch the
// next update, and confirms it. Three tries; then back to the firmware before (the chip does that
// at the restart).
void App::confirmUpdate(uint32_t nowMs) {
  checkIn(false);  // blocks for up to the 20 s budget
  nowMs = d_.net.ms();
  lastSyncMs_ = nowMs;
  updateTries_++;
  // A 401 is the backend answering too: the egg can reach it, only its pairing is in question.
  if (lastSync_.outcome == SyncOutcome::Ok || lastSync_.outcome == SyncOutcome::AuthFailed) {
    d_.slot->confirm();
    ota_.installBuild = ota_.installFrom = 0;
    d_.storage.saveOta(ota_);
    beep(Beep::Ok);
    strncpy(installVersion_, id_.firmware, sizeof(installVersion_) - 1);
    updateStage_ = UpdateStage::Done;
    updateFrom_ = Mode::Idle;
    mode_ = Mode::Update;
    lastInputMs_ = nowMs;
    render(nowMs);
    if (!lastSync_.unpaired && lastSync_.outcome == SyncOutcome::AuthFailed) enterSetup(nowMs);
    return;
  }
  if (updateTries_ >= kConfirmTries) {
    // Restarts into the firmware before, which says so. With none to go back to, this one stays.
    d_.slot->rollBack();
    mode_ = Mode::Idle;
    render(nowMs);
    return;
  }
  updateAtMs_ = nowMs + kConfirmRetryMs;
  render(nowMs);
}

UpdateView App::updateView() const {
  UpdateView v;
  v.stage = checking_ ? UpdateStage::UpToDate : updateStage_;
  const bool installing = mode_ == Mode::Updating || updateStage_ == UpdateStage::Stopped;
  const char* version = updateStage_ == UpdateStage::Done || updateStage_ == UpdateStage::Finishing ? id_.firmware
                        : installing                                                                ? installVersion_
                                                                                                    : ota_.offer.version;
  strncpy(v.version, version, sizeof(v.version) - 1);
  strncpy(v.running, id_.firmware, sizeof(v.running) - 1);
  strncpy(v.notes, ota_.offer.notes, sizeof(v.notes) - 1);
  v.size = updateStage_ == UpdateStage::Offer ? ota_.offer.size : installer_.total();
  v.done = installer_.done();
  v.power = updatePowerNow();
  v.batteryPct = updateCharging() ? -1 : updatePct();
  v.error = updateError_;
  v.checked = checked_ && !checking_;
  v.checking = checking_;
  v.checkOutcome = checkOutcome_;
  v.devBuild = id_.build == 0;
  v.report = report_;
  return v;
}

}  // namespace luna
