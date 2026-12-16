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
    case Mode::Stats: return "stats";
    case Mode::Info: return "info";
    case Mode::SwitchingOff: return "switching off";
    case Mode::Off: return "off";
    case Mode::Menu: return "menu";
    case Mode::Localization: return "localization";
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
    case Mode::Ring: return "ring";
    case Mode::Setup: return "setup";
    case Mode::Hatching: return "hatching";
  }
  return "?";
}

App::~App() {
  // The screens draw from his pack until told otherwise.
  if (kit::catPack() == &cat_[0].pack || kit::catPack() == &cat_[1].pack) kit::setCatPack(nullptr);
  free(cat_[0].bytes);
  free(cat_[1].bytes);
}

void App::begin(uint32_t nowMs, bool pwrHeldAtBoot, bool usbAtBoot) {
  nowMs_ = nowMs;
  if (!d_.storage.loadConfig(config_)) config_ = DeviceConfig();
  config_.strideM = strideForHeight(config_.heightCm);
  d_.clock.setTimezone("UTC0");  // the clock keeps local time itself
  if (!d_.storage.loadHatch(hatch_)) hatch_ = HatchSave();
  config_.pet = unhatched() ? Pet::Unset : Pet::Cat;
  if (!d_.storage.loadStepLog(log_)) log_.clear();
  if (!d_.storage.loadFinds(finds_)) finds_.clear();
  if (!d_.storage.loadToys(toys_)) toys_.clear();
  if (!d_.storage.loadCare(care_)) care_ = CareState();
  applySound();
  applyStyle();
  if (pwrHeldAtBoot) pwr_.ignoreCurrentPress();
  lastInputMs_ = nowMs;
  mode_ = Mode::Idle;
  charge_.begin(usbAtBoot);  // before the first screen, which shows it
  level_.clear();
  if (hatched()) {
    startCounting(nowMs);
    loadCat(nowMs);
    if (!d_.clock.valid()) {
      loadClockFields();
      setupFrom_ = SetupFrom::ClockLost;
      setupPage_ = SetupPage::Date;
      mode_ = Mode::Setup;
    }
  } else if (hatch_.stage == HatchSave::Choosing) {
    // Switched off while choosing: MEET again with the cat it showed, and the rerolls it had left.
    shownCount_ = 0;
    d_.storage.loadCatLook(lookJson_, sizeof(lookJson_));
    d_.studio.preview(hatch_.cat, hatch_.bow);
    setupFrom_ = SetupFrom::Hatching;
    setupPage_ = SetupPage::Meet;
    mode_ = Mode::Setup;
  }
  wake(nowMs);
}

void App::update(uint32_t nowMs, const Inputs& in) {
  nowMs_ = nowMs;
  // However FEED was left (BACK, the screen going dark), the steps count again. The egg counts
  // shakes only on its lit home screen.
  if (shaking_ && !(mode_ == Mode::Feed && !fed()) && !hatchShaking()) endShakes();
  Event b = boot_.update(in.bootDown, nowMs);
  Event p = pwr_.update(in.pwrDown, nowMs);
  if (mode_ == Mode::Off) return;
  if (mode_ == Mode::SwitchingOff) {
    if (static_cast<int32_t>(nowMs - offAtMs_) >= 0) powerOff();
    return;
  }
  watchCharge(nowMs);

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
  if (key != Key::None) d_.ui.keyPressed(key);
  if (mode_ != Mode::Hatching) {
    p = holdPwr(p, nowMs);
    if (mode_ == Mode::Off || mode_ == Mode::SwitchingOff) return;
  } else {
    endPwrHold();
    pwrHere_ = false;
  }

  // A short PWR press on the lit home screen uses the same sleep path as the inactivity timeout.
  // A press that woke the display was consumed above; the long hold still switches off.
  const bool sleepRequested = p == Event::Short && mode_ == Mode::Idle;
  switch (mode_) {
    case Mode::Idle:
      if (sleepRequested) {
        sleepDisplay();
        endShakes();  // stop hatching shakes when its home screen goes dark
        break;
      }
      if (unhatched()) {
        updateEgg(nowMs, b, p, key);
        break;
      }
      if (repainting_) break;  // HATCHING: nothing to tap until he is drawn again
      if (b == Event::Short || key == Key::Menu) setMode(Mode::Menu, nowMs);
      else if (key == Key::Info) setMode(Mode::Info, nowMs);
      else if (key == Key::Care) setMode(Mode::Care, nowMs);
      else if (key == Key::Pet) beep(Beep::Pet);
      break;
    case Mode::Stats:
      if (b == Event::Short || p == Event::Short) setMode(Mode::Idle, nowMs);
      else if (key == Key::Back) setMode(Mode::Menu, nowMs);
      else if (key == Key::Page) {
        statsAllTime_ = !statsAllTime_;
        render(nowMs);
      }
      break;
    case Mode::Info:
      if (infoResetAsk_) {  // ARE YOU SURE?
        if (key == Key::Yes) {
          infoResetAsk_ = false;
          resetEgg(nowMs);
        } else if (key == Key::Back || b == Event::Short || p == Event::Short) {
          infoResetAsk_ = false;
          render(nowMs);
        }
      } else if (b == Event::Short || p == Event::Short || key == Key::Back) {
        setMode(Mode::Idle, nowMs);
      } else if (key == Key::Localization && unhatched()) {
        setMode(Mode::Localization, nowMs);
      } else if (key == Key::Reset && !unhatched()) {
        infoResetAsk_ = true;
        render(nowMs);
      }
      break;
    case Mode::Menu:
    case Mode::Localization:
    case Mode::Care:
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal:
    case Mode::Feed:
    case Mode::Litter: updateMenus(nowMs, b, p, key); break;
    case Mode::Game: updateGame(nowMs, b, p, key); break;
    case Mode::Find: updateFind(nowMs, b, p, key); break;
    case Mode::Treasures: updateTreasures(nowMs, b, p, key); break;
    case Mode::Toys: updateToys(nowMs, b, p, key); break;
    case Mode::Picker: updatePicker(nowMs, b, p, key); break;
    case Mode::Ring:
      if (b == Event::Short || p == Event::Short || key == Key::Later) {
        setMode(Mode::Idle, nowMs);  // it waits, with its bubble
      } else if (key == Key::Feed && ringGroup_ == Remind::Food) {
        startFeed(nowMs);
      } else if (key == Key::Litter && ringGroup_ == Remind::Litter) {
        startLitter(nowMs);
      }
      break;
    case Mode::Setup: updateSetup(nowMs, b, p, key); break;
    case Mode::Hatching: updateHatching(nowMs); break;
    case Mode::SwitchingOff:
    case Mode::Off: break;
  }
  if (gameOn_ && mode_ != Mode::Game) settleGame();  // a game left for whatever reason
  if (mode_ == Mode::Off || mode_ == Mode::SwitchingOff) return;
  afterKeysForFinds(nowMs);

  const uint32_t quietMs = static_cast<int32_t>(nowMs - lastInputMs_) > 0 ? nowMs - lastInputMs_ : 0;
  const bool held = boot_.held() || pwr_.held();
  const bool ringLit = mode_ == Mode::Ring && static_cast<int32_t>(ringLitUntilMs_ - nowMs) > 0;
  if (screenOn_ && !held && quietMs >= kScreenTimeoutMs && !ringLit && mode_ != Mode::Hatching) {
    sleepDisplay();
  }
  const bool idle = homeLike(mode_);
  // A button that is down but not yet debounced is about to wake the screen: don't power off under it.
  const bool pressing = held || in.bootDown || in.pwrDown;
  if (mode_ == Mode::Setup && screenOn_ && d_.studio.previewSerial() != previewSerial_ &&
      nowMs - lastRenderMs_ >= kSetupRefreshMs)
    render(nowMs);  // more of his preview, or his bow tie
  if (!hatched()) {
    // Not hatched yet: an egg on its own switches off after 2 minutes dark; one being chosen waits.
    if (unhatched() && idle && !screenOn_ && !pressing && quietMs >= kIdlePowerOffMs) powerOff();
    return;
  }
  if (mode_ == Mode::Ring && ringPlays_ < kRingPlays && nowMs - ringPlayedMs_ >= kRingRepeatMs) playRing(nowMs);
  if (mode_ == Mode::Idle && !pressing && !sleepRequested && !repainting_ && startRing(nowMs)) return;
  updateCat(nowMs, idle, pressing);  // never switches itself off when idle
}

bool App::touchActive() const { return screenOn_ && mode_ != Mode::Hatching; }

bool App::homeLike(Mode m) const {
  switch (m) {
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal: return !menuHatching_;  // hatching's pages stay where they are
    case Mode::Idle:
    case Mode::Stats:
    case Mode::Info:
    case Mode::Menu:
    case Mode::Localization:
    case Mode::Care:
    case Mode::Feed:
    case Mode::Litter:
    case Mode::Game:
    case Mode::Find:
    case Mode::Treasures:
    case Mode::Toys:
    case Mode::Picker:
    case Mode::Ring: return true;
    default: return false;
  }
}

Bar App::barFor(Mode m) const {
  switch (m) {
    case Mode::Idle: return unhatched() ? Bar::HomeEgg : repainting_ ? Bar::Hatching : Bar::Home;
    case Mode::Hatching: return Bar::Hatching;
    case Mode::Stats: return Bar::Stats;
    case Mode::Info: return infoResetAsk_ ? Bar::ResetAsk : unhatched() ? Bar::InfoEgg : Bar::Info;
    case Mode::Menu: return Bar::Menu;
    case Mode::Localization: return Bar::Localization;
    case Mode::Care: return Bar::Care;
    case Mode::Reminders: return menuHatching_ ? Bar::RemindersSetup : Bar::Reminders;
    case Mode::Reminder: return Bar::Reminder;
    case Mode::Goal: return menuHatching_ ? Bar::GoalSetup : Bar::Goal;
    case Mode::Feed: return fed() ? Bar::Feed : Bar::FeedShake;
    case Mode::Litter: return Bar::Litter;
    case Mode::Game: return game_.view().toys ? Bar::GameToys : Bar::Game;
    case Mode::Find: return Bar::Find;
    case Mode::Toys: return Bar::Toys;
    case Mode::Picker: return Bar::Picker;
    case Mode::Treasures: return tradeCard_ ? Bar::TradeCard : Bar::Treasures;
    case Mode::Ring: return ringGroup_ == Remind::Food ? Bar::RingFood : Bar::RingLitter;
    case Mode::Setup:
      switch (setupPage_) {
        case SetupPage::Meet: return Bar::Meet;
        case SetupPage::AskReroll:
        case SetupPage::AskKeep: return Bar::Ask;
        case SetupPage::Bow: return Bar::Bow;
        case SetupPage::Height: return metric_ ? Bar::HeightCm : Bar::HeightFtIn;
        case SetupPage::Date: return Bar::Date;
        case SetupPage::Time: return config_.clock24 ? Bar::Time24 : Bar::Time;
      }
      return Bar::None;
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
  tapNew_ = true;  // and where it landed, for TREASURES and the bow ties
  tapX_ = t.x;
  tapY_ = t.y;
  return keyAt(barFor(mode_), t.x, t.y);
}

// PWR on any screen but hatching's last: held, the touch bar says to keep holding, and at 5 s the egg
// switches off. Short presses are passed through; releasing after the hold prompt cancels shutdown.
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
  bool ours = pwrHere_;
  endPwrHold();
  if (!pwr_.held()) pwrHere_ = false;
  if (!ours || p == Event::Long) return Event::None;
  return p;
}

void App::endPwrHold() {
  pwrHeldMs_ = 0;
  if (offHoldShown_) {
    d_.ui.showOffHold(0);
    offHoldShown_ = false;
  }
}

bool App::canSleep() const {
  if (screenOn_ || boot_.held() || pwr_.held() || d_.studio.busy()) return false;
  return (hatched() && mode_ == Mode::Idle) || mode_ == Mode::Setup;
}

uint32_t App::sleepBudgetMs(uint32_t nowMs) const {
  if (!counting_) return kStepPollMs;  // only a press wakes it
  const uint32_t since = nowMs - lastDayPollMs_;
  return since >= kStepPollMs ? 0 : kStepPollMs - since;
}

// A battery reading every few seconds for ChargeWatch. A lit screen that shows the battery follows
// at once when charging starts or stops.
void App::watchCharge(uint32_t nowMs) {
  if (screenOn_ && loadedMode()) loadedUntilMs_ = nowMs + kLoadSettleMs;
  if (chargeRead_ && nowMs - chargeReadMs_ < kChargeReadMs) return;
  chargeRead_ = true;
  chargeReadMs_ = nowMs;
  bool was = charge_.charging();
  // Play pulls the battery down 50 mV or more near empty, and it comes back up as play stops: the
  // lowest reading of a game, then the next at rest, looked like a plug-in (Bryan, 2026-11-26).
  bool loaded = static_cast<int32_t>(loadedUntilMs_ - nowMs) > 0;
  charge_.add(d_.board.batteryMv(), nowMs, loaded);
  // The level starts again when charging starts or stops (on the charger it reads high). Play's dip
  // it keeps: the median rides out a short one.
  if (charge_.charging() != was) level_.clear();
  level_.add(d_.board.batteryPct(), nowMs);
  if (charge_.charging() == was || !screenOn_) return;
  if (mode_ == Mode::Idle) {
    lastRenderMs_ = nowMs;
    IdleView v = idleView();
    v.refresh = true;  // the same screen: FED! stays
    d_.ui.showIdle(v);
  } else if (mode_ == Mode::Info) {
    render(nowMs);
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

// Manual and timed sleep must leave the egg in the same state, without cutting its power.
void App::sleepDisplay() {
  darken();
  if (homeLike(mode_)) mode_ = Mode::Idle;
  infoResetAsk_ = false;
  if (gameOn_) settleGame();  // preserve any hearts already earned
}

void App::render(uint32_t nowMs) {
  lastRenderMs_ = nowMs;
  switch (mode_) {
    case Mode::Idle:
    case Mode::Hatching: d_.ui.showIdle(idleView()); break;
    case Mode::Stats: {
      const int32_t day = today();
      const bool valid = d_.clock.valid();
      StatsView v;
      v.allTimePage = statsAllTime_;
      if (valid) v.weekday = ((day + 4) % 7 + 7) % 7;  // day 0, 1970-01-01, was a Thursday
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
      d_.ui.showStats(v);
      break;
    }
    case Mode::Info: {
      InfoView v;
      v.firmware = id_.firmware;
      v.batteryPct = batteryPct();
      v.charging = charge_.charging();
      v.hatched = hatched();
      v.resetAsk = infoResetAsk_;
      v.totalSteps = log_.totalSteps();
      if (hatched() && hatch_.hatchedAt && d_.clock.valid() && d_.clock.nowUtc() >= hatch_.hatchedAt) {
        v.ageKnown = true;
        v.daysOld = static_cast<uint32_t>(today() - localDay(hatch_.hatchedAt, 0));
      }
      d_.ui.showInfo(v);
      break;
    }
    case Mode::Menu:
    case Mode::Localization:
    case Mode::Reminders:
    case Mode::Reminder:
    case Mode::Goal: d_.ui.showMenu(menuView()); break;
    case Mode::Care:
    case Mode::Feed:
    case Mode::Litter: d_.ui.showCare(careView()); break;
    case Mode::Game:
      gameFrameMs_ = nowMs;
      d_.ui.showGame(game_.view());
      break;
    case Mode::Find: d_.ui.showFind(revealing_); break;
    case Mode::Treasures: d_.ui.showTreasures(treasuresView()); break;
    case Mode::Toys:
    case Mode::Picker: d_.ui.showToys(toysView()); break;
    case Mode::Ring: {
      RingView v;
      v.group = ringGroup_;
      d_.ui.showRing(v);
      break;
    }
    case Mode::Setup: d_.ui.showSetup(setupView()); break;
    case Mode::SwitchingOff: d_.ui.showSwitchingOff(); break;
    case Mode::Off: break;
  }
}

IdleView App::idleView() {
  const uint32_t now = d_.clock.nowUtc();
  const bool valid = d_.clock.valid();
  IdleView v;
  v.batteryPct = batteryPct();
  v.clockValid = valid;
  v.charging = charge_.charging();
  v.chargeMe = chargeMeShown();
  if (unhatched()) {
    v.unhatched = true;
    v.hatch = static_cast<uint8_t>(shakes_ * 100 / kHatchJolts);
  } else if (mode_ == Mode::Hatching) {
    v.catHatching = true;
    v.catPct = static_cast<int8_t>(hatchingPct(nowMs_));
  } else if (repainting_) {
    v.catHatching = true;
    v.catPct = static_cast<int8_t>(std::max(0, d_.studio.packPct()));
  }
  bool hatchedToday = false;
  if (valid) {
    v.localTimeS = static_cast<int32_t>(now % 86400);
    v.careDue = hatched() ? careDue() : 0;
    hatchedToday = hatch_.hatchedAt && localDay(hatch_.hatchedAt, 0) == localDay(now, 0);
  }
  if (!hatched()) return v;
  v.stepsToday = log_.shownToday(valid);
  v.stepGoal = config_.stepGoal;
  v.todayM = distanceM(v.stepsToday, config_.strideM);
  // His mood bar: his steps, the day's care and what his games gave (mood.h).
  const uint8_t care = careDoneToday(), hearts = gameHeartsToday();
  const CatFeeling feeling = catFeelingFor(v.localTimeS, v.stepsToday, v.stepGoal, hatchedToday, care, hearts);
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
    const uint8_t was = catFeelingFor(v.localTimeS, v.stepsToday, v.stepGoal, hatchedToday, careWas, heartsWas).blocks;
    if (feeling.mood != Mood::Sleeping && was < feeling.blocks) v.gainBlink = static_cast<uint8_t>(feeling.blocks - was);
  }
  v.moving = stepsSeen_ && nowMs_ - lastStepMs_ < kMovingMs;
  if (v.moving) v.stepMs = d_.steps.stepMs();  // he trots in step with whoever carries him
  checkFull(nowMs_);  // care just done may have filled his bar
  v.streak = valid ? log_.streak(localDay(now, 0)) : 0;
  const bool kept = valid && log_.today().day == localDay(now, 0) && log_.today().kept();
  v.streakAtRisk = valid && v.streak > 0 && !kept && v.localTimeS >= kStreakWarnHour * 3600;
  v.fedAtS = log_.today().met() ? fedAtS_ : -1;
  if (fedPending_ && screenOn_ && mode_ == Mode::Idle && !repainting_) {  // FED! once, for whoever looks first
    v.fed = true;
    fedPending_ = false;
    fedUntilMs_ = nowMs_ + kFedShowMs;
  }
  return v;
}

void App::applyStyle() {
  ScreenStyle st;
  st.miles = config_.miles;
  st.pet = config_.pet;
  st.buttonActions = true;
  st.language = config_.language;
  st.clock24 = config_.clock24;
  d_.ui.setStyle(st);
}

// Language and clock format on the second settings page, saved at once.
void App::setLanguage(Language language, uint32_t nowMs) {
  if (config_.language == language) return;
  config_.language = language;
  d_.storage.saveConfig(config_);
  applyStyle();
  render(nowMs);
}

void App::setClock24(bool clock24, uint32_t nowMs) {
  if (config_.clock24 == clock24) return;
  config_.clock24 = clock24;
  d_.storage.saveConfig(config_);
  applyStyle();
  render(nowMs);
}

// UNITS on MENU, saved at once.
void App::toggleUnits(uint32_t nowMs) {
  config_.miles = !config_.miles;
  d_.storage.saveConfig(config_);
  applyStyle();
  render(nowMs);
}

int32_t App::today() { return localDay(d_.clock.nowUtc(), 0); }

LocalNow App::localNow() { return LocalNow{d_.clock.nowUtc(), 0, d_.clock.valid()}; }

// ---------------------------------------------------------------- his day

// The step counter runs all day from hatching.
void App::startCounting(uint32_t nowMs) {
  if (counting_) return;
  d_.steps.startAllDay();
  counting_ = true;
  dayRaw_ = 0;
  lastDayPollMs_ = todaySavedMs_ = timeSavedMs_ = batteryCheckedMs_ = nowMs;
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
  // Steps, or a lower goal, or steps from before the clock was set.
  if (!metWas && log_.today().met()) reachedGoal(nowMs);
  checkFull(nowMs);
  findsForGoal();  // 25, 50, 75 and 100 % of the goal each bring something
}

void App::checkFull(uint32_t nowMs) {
  const StepDay& t = log_.today();
  // Also at the goal, so a goal raised later in the day doesn't take the day back.
  if (!d_.clock.valid() || t.day != today() || t.full) return;
  if (!catKeepsStreak(t.steps, t.goal, careDoneToday(), gameHeartsToday())) return;
  log_.markFull();
  d_.storage.saveStepToday(log_);
  todayDirty_ = false;
  todaySavedMs_ = nowMs;
}

// A chirp now and FED! for whoever looks next.
void App::reachedGoal(uint32_t nowMs) {
  LocalNow now = localNow();
  fedAtS_ = now.valid ? static_cast<int32_t>(now.epoch % 86400) : -1;
  beep(Beep::Goal);
  d_.storage.saveStepToday(log_);
  todayDirty_ = false;
  todaySavedMs_ = nowMs;
  fedPending_ = true;
  if (screenOn_ && mode_ == Mode::Idle) render(nowMs);
}

void App::updateCat(uint32_t nowMs, bool idle, bool pressing) {
  (void)idle;
  if (nowMs - lastDayPollMs_ >= kDayPollMs) pollDay(nowMs);
  if (todayDirty_ && nowMs - todaySavedMs_ >= kTodaySaveMs) {
    d_.storage.saveStepToday(log_);
    todayDirty_ = false;
    todaySavedMs_ = nowMs;
  }
  if (d_.clock.valid() && nowMs - timeSavedMs_ >= kTimeSaveMs) {
    d_.storage.saveLastTime(d_.clock.nowUtc());
    timeSavedMs_ = nowMs;
  }
  if (repainting_ && d_.studio.packPct() == 100) {
    keepPack(nowMs);
    repainting_ = false;
    if (screenOn_ && mode_ == Mode::Idle) render(nowMs);
  } else if (repainting_ && d_.studio.packFailed()) {
    repainting_ = false;  // Waymond as built in, until the next switch-on tries again
    if (screenOn_ && mode_ == Mode::Idle) render(nowMs);
  }
  if (laterPending_ && d_.studio.packPct() == 100) {  // find and present are in: the whole cat, kept
    laterPending_ = false;
    keepPack(nowMs);
  } else if (laterPending_ && d_.studio.packFailed()) {
    laterPending_ = false;  // his idle clip stands in until the next switch-on tries again
  }
  if (flatBatteryOff(nowMs, pressing)) return;
  // The day's count and his pose follow the steps while someone looks.
  if (screenOn_ && mode_ == Mode::Idle && nowMs - lastRenderMs_ >= kRefreshMs) {
    lastRenderMs_ = nowMs;
    IdleView v = idleView();
    v.refresh = true;
    d_.ui.showIdle(v);
  }
}

// Once a minute, the battery. Two readings in a row at or under kFlatBatteryPct, off the charger,
// switch the egg off before it can't power the board. True when it did.
bool App::flatBatteryOff(uint32_t nowMs, bool pressing) {
  if (nowMs - batteryCheckedMs_ < kBatteryCheckMs) return false;
  batteryCheckedMs_ = nowMs;
  int pct = batteryPct();
  flatReadings_ = !charge_.charging() && pct >= 0 && pct <= kFlatBatteryPct ? flatReadings_ + 1 : 0;
  if (flatReadings_ < 2 || pressing) return false;
  switchOff(nowMs);
  return true;
}

// Off by PWR, or a flat battery: his day is in flash first, and carries on at the next switch-on.
// A lit screen says so for a moment first.
void App::switchOff(uint32_t nowMs) {
  if (gameOn_) settleGame();  // a game that reached 3 keeps what it gave, as with BACK
  if (counting_) {
    pollDay(nowMs);
    d_.storage.saveStepLog(log_);
    todayDirty_ = false;
  }
  if (d_.clock.valid()) d_.storage.saveLastTime(d_.clock.nowUtc());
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

// ---------------------------------------------------------------- MENU and CARE

void App::updateMenus(uint32_t nowMs, Event b, Event p, Key key) {
  if (shaking_ && nowMs - shakePollMs_ >= kShakePollMs) pollShakes(nowMs);
  const bool ending = ((mode_ == Mode::Feed && fed()) || (mode_ == Mode::Litter && clumps_ == 0)) &&
                      static_cast<int32_t>(nowMs - careUntilMs_) >= 0;
  if (menuHatching_) {  // DAILY GOAL and REMINDERS while hatching: BACK and NEXT, and no way home
    if (key == Key::Next && mode_ != Mode::Reminder) {
      setupNext(nowMs);
    } else if (key == Key::Back) {
      if (mode_ == Mode::Reminder) setMode(Mode::Reminders, nowMs);
      else setupBack(nowMs);
    } else if (mode_ == Mode::Reminders) {
      if (key == Key::RemindFood) openReminder(Remind::Food, nowMs);
      else if (key == Key::RemindLitter) openReminder(Remind::Litter, nowMs);
    } else if (mode_ == Mode::Reminder) {
      if (key != Key::None) editReminder(key, nowMs);
    } else if (mode_ == Mode::Goal) {
      if (key == Key::Minus || key == Key::Plus) stepGoal(key == Key::Plus ? 1 : -1, nowMs);
    }
    return;
  }
  if (b == Event::Short || p == Event::Short || ending) {
    setMode(Mode::Idle, nowMs);
  } else if (key == Key::Back) {
    // Up a level; FEED once he has eaten, and CLEAN LITTER once it's clean, are done and go home.
    Mode up = mode_ == Mode::Localization ? (unhatched() ? Mode::Info : Mode::Menu)
              : mode_ == Mode::Reminders || mode_ == Mode::Goal ? Mode::Menu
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
    else if (key == Key::Goal) setMode(Mode::Goal, nowMs);
    else if (key == Key::Units) toggleUnits(nowMs);
    else if (key == Key::Sound) toggleSound(nowMs);
    else if (key == Key::Localization) setMode(Mode::Localization, nowMs);
    else if (key == Key::Treasures) openTreasures(nowMs);
    else if (key == Key::Height) openSetup(SetupPage::Height, SetupFrom::Menu, nowMs);
    else if (key == Key::Clock) openSetup(SetupPage::Date, SetupFrom::Menu, nowMs);
  } else if (mode_ == Mode::Localization) {
    if (key == Key::Language) setLanguage(config_.language == Language::English ? Language::Slovak : Language::English, nowMs);
    else if (key == Key::ClockFormat) setClock24(!config_.clock24, nowMs);
  } else if (mode_ == Mode::Care) {
    if (key == Key::Feed) startFeed(nowMs);
    else if (key == Key::Litter) startLitter(nowMs);
    else if (key == Key::Fetch) startGame(GameKind::Fetch, nowMs);
    else if (key == Key::Play) startGame(GameKind::Play, nowMs);
  } else if (mode_ == Mode::Reminders) {
    if (key == Key::RemindFood) openReminder(Remind::Food, nowMs);
    else if (key == Key::RemindLitter) openReminder(Remind::Litter, nowMs);
  } else if (mode_ == Mode::Reminder) {
    if (key != Key::None) editReminder(key, nowMs);
  } else if (mode_ == Mode::Goal) {
    if (key == Key::Minus || key == Key::Plus) stepGoal(key == Key::Plus ? 1 : -1, nowMs);
  } else if (mode_ == Mode::Litter) {
    if (clumps_ == 0 && key != Key::None) setMode(Mode::Idle, nowMs);  // a tap on the clean box goes home
    else if (key >= Key::Clump1 && key <= Key::Clump3) scoop(static_cast<int>(key) - static_cast<int>(Key::Clump1), nowMs);
  }
}

MenuView App::menuView() const {
  MenuView v;
  switch (mode_) {
    case Mode::Localization: v.page = MenuPage::Localization; break;
    case Mode::Reminders: v.page = MenuPage::Reminders; break;
    case Mode::Reminder: v.page = MenuPage::Reminder; break;
    case Mode::Goal: v.page = MenuPage::Goal; break;
    default: break;
  }
  v.hatching = menuHatching_;
  v.fromInfo = unhatched();
  v.sound = config_.sound;
  v.stepGoal = config_.stepGoal;
  for (int g = 0; g < kRemindGroups; g++) {
    const ReminderTimes& t = care_.group(static_cast<Remind>(g));
    v.on[g] = t.on;
    v.count[g] = t.count;
    v.first[g] = t.count ? t.at[0] : 0;
  }
  v.group = editGroup_;
  v.times = care_.group(editGroup_);
  v.index = editIndex_;
  return v;
}

CareView App::careView() const {
  CareView v;
  v.page = mode_ == Mode::Feed ? CarePage::Feed : mode_ == Mode::Litter ? CarePage::Litter : CarePage::Care;
  v.clumps = clumps_;
  v.bowl = static_cast<uint8_t>(bowl_ * 100 / kFeedJolts);
  v.done = (mode_ == Mode::Feed && fed()) || (mode_ == Mode::Litter && clumps_ == 0);
  return v;
}

// SOUND on MENU, saved at once. Switched back on, it beeps to say so.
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

// A tap on a reminder group's page. A change is saved at once.
void App::editReminder(Key key, uint32_t nowMs) {
  ReminderTimes& t = care_.edit(editGroup_);
  const uint16_t first = editGroup_ == Remind::Food ? 8 * 60 : 20 * 60;  // an empty group's first time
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

// The shakes so far fill the bowl. A full one checks food off, and he eats for a few seconds.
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
  shakes_ = 0;  // the egg's cracks go with them: the next shakes start from none
  d_.steps.stopShakes();
}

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

void App::checkOff(CareKind k) {
  care_.checkOff(k, d_.clock.nowUtc(), d_.clock.valid());
  saveCare();
}

void App::saveCare() { d_.storage.saveCare(care_); }

// The day's care for his mood bar: what the egg saw done today, and FEED or CLEAN checked off today.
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
      if (at && localDay(at, 0) == day) done |= careBit(cares[i]);
    }
  }
  return done;
}

bool App::markCare(CatCare c) {
  const bool first = !(careDoneToday() & careBit(c));
  careDone_ |= careBit(c);
  return first;
}

// His care just done: his bar's block if it is the day's first, and the +1 moment on the home screen
// either way. Before the check-off is kept, which would make it look done already.
void App::careGain(CatCare c) { gainAtHome(c, markCare(c) ? 1 : 0, nowMs_); }

void App::gainAtHome(CatCare c, uint8_t hearts, uint32_t nowMs, Toy toy, int left) {
  gainKind_ = c;
  gainHearts_ = hearts;
  gainToy_ = toy;
  gainLeft_ = static_cast<int16_t>(left);
  gainAtMs_ = nowMs;
  gainPending_ = true;
}

// ---------------------------------------------------------------- rings

bool App::remindsOn() const {
  for (Remind r : {Remind::Food, Remind::Litter}) {
    const ReminderTimes& t = care_.group(r);
    if (t.on && t.count) return true;
  }
  return false;
}

int64_t App::localSeconds() { return d_.clock.nowUtc(); }

// What checks a group off: the latest FEED or CLEAN LITTER.
int64_t App::lastCheck(Remind g, int64_t offsetS) const {
  uint32_t at = g == Remind::Food ? care_.lastCare(CareKind::Food) : care_.lastCare(CareKind::Litter);
  return at ? static_cast<int64_t>(at) + offsetS : 0;
}

// The groups whose time came and nothing has checked off yet, a bit each.
uint8_t App::careDue() {
  if (!d_.clock.valid()) return 0;
  const int64_t now = localSeconds();
  uint8_t due = 0;
  for (Remind r : {Remind::Food, Remind::Litter}) {
    if (ringWaiting(care_.group(r), now, lastCheck(r, 0))) due |= static_cast<uint8_t>(1u << static_cast<int>(r));
  }
  return due;
}

// On the home screen, lit or dark (not under FED!): a time that has come and not rung lights the
// screen with RING and its sound.
bool App::startRing(uint32_t nowMs) {
  if (!d_.clock.valid() || fedUntilMs_) return false;
  const int64_t now = localSeconds();
  for (Remind r : {Remind::Food, Remind::Litter}) {
    const int g = static_cast<int>(r);
    int64_t at = ringDue(care_.group(r), now, lastCheck(r, 0), rangFor_[g]);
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
  d_.board.play(ringGroup_ == Remind::Litter ? Sound::CatLitter : Sound::CatFood);  // about a second
  ringPlays_++;
  ringPlayedMs_ = nowMs;
}

// ---------------------------------------------------------------- hatching

// The egg's home screen: INFO, and shaking it while the screen is lit. A BOOT press does nothing
// more than light the screen (there is no MENU yet); PWR held switches it off as anywhere.
void App::updateEgg(uint32_t nowMs, Event b, Event p, Key key) {
  (void)b;
  (void)p;
  if (key == Key::Info) {
    setMode(Mode::Info, nowMs);
    return;
  }
  if (!hatchShaking()) return;
  if (!shaking_) {  // the screen just lit, or came back from INFO: from the start
    d_.steps.startShakes();
    shaking_ = true;
    shakePollMs_ = nowMs;
  }
  if (nowMs - shakePollMs_ >= kShakePollMs) pollHatch(nowMs);
}

// The shakes so far crack the egg, a chime as each crack shows; as many as fill FEED's bowl bring his
// first look: MEET YOUR CAT.
void App::pollHatch(uint32_t nowMs) {
  shakePollMs_ = nowMs;
  uint32_t n = d_.steps.shakes();
  if (n > kHatchJolts) n = kHatchJolts;
  if (n <= shakes_) return;
  const uint32_t was = shakes_ * 100 / kHatchJolts;
  shakes_ = n;
  lastInputMs_ = nowMs;  // someone is shaking it: the screen stays lit
  if (shakes_ >= kHatchJolts) {
    endShakes();
    beep(Beep::Hatched);
    startChoosing(nowMs);
    return;
  }
  render(nowMs);  // the crack shows as its chime plays
  const uint32_t now = shakes_ * 100 / kHatchJolts;
  if (was < kSecondCrackPct && now >= kSecondCrackPct) beep(Beep::SecondCrack);
  else if (was < kFirstCrackPct && now >= kFirstCrackPct) beep(Beep::FirstCrack);
}

uint64_t App::randomSeed() {
  uint8_t r[8];
  d_.board.randomBytes(r, sizeof(r));
  uint64_t s = nowMs_;
  for (uint8_t b : r) s = s << 8 ^ b ^ s >> 56;
  return s;
}

// A whole new cat on MEET, in a bow tie of his own until the owner picks one.
void App::rollNew() {
  Rng rng(randomSeed());
  const int bow = static_cast<int>(rng.below(static_cast<uint32_t>(bowCount())));
  CatLook look = rollCat(rng, bow, shown_, shownCount_);
  if (shownCount_ == kShownMax) {
    memmove(shown_, shown_ + 1, sizeof(shown_[0]) * (kShownMax - 1));
    shownCount_--;
  }
  shown_[shownCount_++] = look;
  catLookJson(look, lookJson_, sizeof(lookJson_));
  saveLook();
  cp_cat cat{};
  if (!recipeFor(look, cat)) return;  // never for a rolled look (cat_roller tests)
  hatch_.cat = cat;
  hatch_.bow = static_cast<uint8_t>(bow);
  d_.studio.preview(hatch_.cat, hatch_.bow);
}

void App::startChoosing(uint32_t nowMs) {
  hatch_ = HatchSave();
  hatch_.stage = HatchSave::Choosing;
  hatch_.rerollsLeft = kRerolls;
  shownCount_ = 0;
  rollNew();
  saveHatch();
  config_.pet = Pet::Cat;  // his sunny colours from here
  applyStyle();
  openSetup(SetupPage::Meet, SetupFrom::Hatching, nowMs);
}

void App::openSetup(SetupPage page, SetupFrom from, uint32_t nowMs) {
  setupFrom_ = from;
  setupPage_ = page;
  if (page == SetupPage::Height) {
    heightCm_ = config_.heightCm;
    metric_ = config_.heightMetric;
  }
  if (page == SetupPage::Date) loadClockFields();
  menuHatching_ = false;
  setMode(Mode::Setup, nowMs);
}

void App::updateSetup(uint32_t nowMs, Event b, Event p, Key key) {
  const bool press = b == Event::Short || p == Event::Short;
  if (setupFrom_ == SetupFrom::Menu && press) {  // a press goes home, as from MENU's other pages
    setMode(Mode::Idle, nowMs);
    return;
  }
  switch (setupPage_) {
    case SetupPage::Meet:
      if (key == Key::Reroll) {
        if (hatch_.rerollsLeft > 0) setupPage_ = SetupPage::AskReroll;
        else beep(Beep::Error);
        render(nowMs);
      } else if (key == Key::Keep) {
        setupPage_ = SetupPage::AskKeep;
        render(nowMs);
      }
      break;
    case SetupPage::AskReroll:
    case SetupPage::AskKeep:
      if (key == Key::Back) {
        setupPage_ = SetupPage::Meet;
        render(nowMs);
      } else if (key == Key::Yes && setupPage_ == SetupPage::AskReroll) {
        hatch_.rerollsLeft--;
        rollNew();
        saveHatch();
        setupPage_ = SetupPage::Meet;
        render(nowMs);
      } else if (key == Key::Yes) {
        freeOldCats();
        d_.studio.pack(hatch_.cat, hatch_.bow);  // his clips are drawn from now, while the owner sets the rest up
        setupPage_ = SetupPage::Bow;
        render(nowMs);
      }
      break;
    case SetupPage::Bow:
      if (key == Key::BowTie) {
        const int bow = bowAt(tapX_, tapY_);
        if (bow >= 0 && bow < bowCount() && bow != hatch_.bow) {
          hatch_.bow = static_cast<uint8_t>(bow);
          setBow(hatch_.cat, bow);
          d_.studio.setBow(bow);
          lookBow(bow);
          saveHatch();
          render(nowMs);
        }
      } else if (key == Key::Next) {
        if (d_.studio.packPct() < 0 && !d_.studio.busy()) d_.studio.pack(hatch_.cat, hatch_.bow);
        menuHatching_ = true;
        setMode(Mode::Goal, nowMs);
      }
      break;
    case SetupPage::Height:
      if (key == Key::HeightUnits) {
        metric_ = !metric_;
        render(nowMs);
      } else if (key >= Key::Up0 && key <= Key::Down2) {
        spinHeight(key);
        render(nowMs);
      } else if (key == Key::Back) {
        setupBack(nowMs);
      } else if (key == Key::Next) {
        config_.heightCm = static_cast<uint16_t>(heightCm_);
        config_.heightMetric = metric_;
        config_.strideM = strideForHeight(config_.heightCm);
        d_.storage.saveConfig(config_);
        if (setupFrom_ == SetupFrom::Hatching) {
          loadClockFields();
          setupPage_ = SetupPage::Date;
          render(nowMs);
        } else {
          setMode(Mode::Menu, nowMs);
        }
      }
      break;
    case SetupPage::Date:
    case SetupPage::Time:
      if (key >= Key::Up0 && key <= Key::Down2) {
        spinClock(key);
        render(nowMs);
      } else if (key == Key::Back && (setupPage_ == SetupPage::Time || setupFrom_ != SetupFrom::ClockLost)) {
        setupBack(nowMs);
      } else if (key == Key::Next && setupPage_ == SetupPage::Date) {
        setupPage_ = SetupPage::Time;
        render(nowMs);
      } else if (key == Key::Next) {
        saveClock();
        if (setupFrom_ == SetupFrom::Hatching) startHatching(nowMs);
        else setMode(setupFrom_ == SetupFrom::Menu ? Mode::Menu : Mode::Idle, nowMs);
      }
      break;
  }
}

// NEXT on DAILY GOAL and REMINDERS while hatching.
void App::setupNext(uint32_t nowMs) {
  if (mode_ == Mode::Goal) {
    setMode(Mode::Reminders, nowMs);
  } else if (mode_ == Mode::Reminders) {
    heightCm_ = config_.heightCm;
    metric_ = config_.heightMetric;
    menuHatching_ = false;
    setupFrom_ = SetupFrom::Hatching;
    setupPage_ = SetupPage::Height;
    setMode(Mode::Setup, nowMs);
  }
}

// BACK on hatching's settings, and on HEIGHT, DATE and TIME from MENU.
void App::setupBack(uint32_t nowMs) {
  if (mode_ == Mode::Goal) {  // to the bow tie (he is kept: not to MEET)
    menuHatching_ = false;
    setupPage_ = SetupPage::Bow;
    setMode(Mode::Setup, nowMs);
  } else if (mode_ == Mode::Reminders) {
    setMode(Mode::Goal, nowMs);
  } else if (setupPage_ == SetupPage::Time) {
    setupPage_ = SetupPage::Date;
    render(nowMs);
  } else if (setupFrom_ == SetupFrom::Menu) {
    setMode(Mode::Menu, nowMs);
  } else if (setupPage_ == SetupPage::Date) {
    setupPage_ = SetupPage::Height;
    render(nowMs);
  } else if (setupPage_ == SetupPage::Height) {
    menuHatching_ = true;
    setMode(Mode::Reminders, nowMs);
  }
}

SetupView App::setupView() {
  SetupView v;
  v.page = setupPage_;
  v.from = setupFrom_;
  previewSerial_ = d_.studio.previewSerial();
  v.cat = d_.studio.previewSprite();
  v.rerollsLeft = hatch_.rerollsLeft;
  v.bow = hatch_.bow;
  v.metric = metric_;
  v.heightCm = static_cast<uint16_t>(heightCm_);
  const int inches = static_cast<int>(heightCm_ / 2.54f + 0.5f);
  v.feet = static_cast<uint8_t>(inches / 12);
  v.inches = static_cast<uint8_t>(inches % 12);
  v.year = year_;
  v.month = month_;
  v.day = day_;
  v.hour = hour_;
  v.minute = minute_;
  return v;
}

// HEIGHT's keys: feet and inches, each wrapping round within its range, or centimetres, 10 or 1 at
// a time. Kept in centimetres either way.
void App::spinHeight(Key key) {
  const bool up = key == Key::Up0 || key == Key::Up1 || key == Key::Up2;
  const int col = up ? static_cast<int>(key) - static_cast<int>(Key::Up0) : static_cast<int>(key) - static_cast<int>(Key::Down0);
  if (metric_) {
    const int step = col == 0 ? 10 : 1;
    heightCm_ = std::max(kMinHeightCm, std::min(kMaxHeightCm, heightCm_ + (up ? step : -step)));
    return;
  }
  int inches = static_cast<int>(heightCm_ / 2.54f + 0.5f);
  int feet = inches / 12, in = inches % 12;
  if (col == 0) feet = std::max(kMinFeet, std::min(kMaxFeet, feet + (up ? 1 : -1)));
  else in = (in + (up ? 1 : 11)) % 12;
  heightCm_ = static_cast<int>((feet * 12 + in) * 2.54f + 0.5f);
}

namespace {
int daysIn(int year, int month) {
  static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return month == 2 && leap ? 29 : days[month - 1];
}
}  // namespace

// DATE's fields follow the chosen language; TIME follows the independent clock format.
void App::spinClock(Key key) {
  const bool up = key == Key::Up0 || key == Key::Up1 || key == Key::Up2;
  const int col = up ? static_cast<int>(key) - static_cast<int>(Key::Up0) : static_cast<int>(key) - static_cast<int>(Key::Down0);
  const int d = up ? 1 : -1;
  if (setupPage_ == SetupPage::Date) {
    const int dayCol = config_.language == Language::Slovak ? 0 : 1;
    const int monthCol = 1 - dayCol;
    if (col == monthCol) month_ = static_cast<uint8_t>((month_ - 1 + 12 + d) % 12 + 1);
    else if (col == dayCol) day_ = static_cast<uint8_t>((day_ - 1 + daysIn(year_, month_) + d) % daysIn(year_, month_) + 1);
    else year_ = static_cast<uint16_t>(std::max(2026, std::min(2099, year_ + d)));
    day_ = static_cast<uint8_t>(std::min<int>(day_, daysIn(year_, month_)));
  } else if (config_.clock24) {
    if (col == 0) hour_ = static_cast<uint8_t>((hour_ + 24 + d) % 24);
    else if (col == 1) minute_ = static_cast<uint8_t>((minute_ + 60 + d) % 60);
  } else {
    const bool pm = hour_ >= 12;
    if (col == 0) hour_ = static_cast<uint8_t>((hour_ % 12 + 12 + d) % 12 + (pm ? 12 : 0));
    else if (col == 1) minute_ = static_cast<uint8_t>((minute_ + 60 + d) % 60);
    else hour_ = static_cast<uint8_t>((hour_ + 12) % 24);
  }
}

void App::loadClockFields() {
  uint32_t t = d_.clock.valid() ? d_.clock.nowUtc() : d_.storage.loadLastTime();
  if (t < kEarliestValidEpoch) t = id_.buildTime;
  if (t < kEarliestValidEpoch) t = kEarliestValidEpoch;
  const CivilTime c = civilFromEpoch(t);
  year_ = static_cast<uint16_t>(std::max(2026, std::min(2099, c.year)));
  month_ = static_cast<uint8_t>(c.month);
  day_ = static_cast<uint8_t>(c.day);
  hour_ = static_cast<uint8_t>(c.hour);
  minute_ = static_cast<uint8_t>(c.minute);
}

// The date and time set, from the start of the minute. Today's steps stay today's.
void App::saveClock() {
  CivilTime c{year_, month_, day_, hour_, minute_, 0};
  const uint32_t epoch = epochFromCivil(c);
  pollDay(nowMs_);  // the steps so far go in before the clock moves
  d_.clock.setUtc(epoch);
  d_.storage.saveLastTime(epoch);
  timeSavedMs_ = nowMs_;
  pollDay(nowMs_);  // steps counted with no clock now have a day
}

// He is the egg's from here: saved as hatched, so a switch-off or restart before his clips are drawn
// brings him back (HATCHING on his home screen until they are) rather than MEET and another cat.
void App::startHatching(uint32_t nowMs) {
  hatch_.stage = HatchSave::Hatched;
  hatch_.hatchedAt = d_.clock.valid() ? d_.clock.nowUtc() : 0;
  saveHatch();
  hatchStartMs_ = nowMs;
  hatchCracked_[0] = hatchCracked_[1] = false;
  shownHatchPct_ = -1;
  previewLetGo_ = false;
  if (d_.studio.packPct() < 0 && !d_.studio.busy()) d_.studio.pack(hatch_.cat, hatch_.bow);  // in case it was lost
  lastInputMs_ = nowMs;
  setMode(Mode::Hatching, nowMs);
}

// How far the egg has cracked: as far as his clips are drawn, and no faster than kHatchMinMs.
int App::hatchingPct(uint32_t nowMs) const {
  const int drawn = std::max(0, d_.studio.packPct());
  const int shown = static_cast<int>(std::min<uint32_t>(100, (nowMs - hatchStartMs_) * 100 / kHatchMinMs));
  return std::min(drawn, shown);
}

void App::updateHatching(uint32_t nowMs) {
  lastInputMs_ = nowMs;  // lit throughout
  // Nothing shows his MEET preview from here on (no BACK out of hatching), so its memory goes to his
  // clips: room for core 1 to help. A second in, once the screen has stopped drawing the last page.
  if (!previewLetGo_ && nowMs - hatchStartMs_ >= kPreviewLetGoMs) {
    previewLetGo_ = true;
    d_.studio.releasePreview();
  }
  const int pct = hatchingPct(nowMs);
  if (!hatchCracked_[0] && pct >= kFirstCrackPct) {
    hatchCracked_[0] = true;
    beep(Beep::FirstCrack);
  }
  if (!hatchCracked_[1] && pct >= kSecondCrackPct) {
    hatchCracked_[1] = true;
    beep(Beep::SecondCrack);
  }
  if (d_.studio.packFailed()) {  // never for a sound recipe: drawn again from the start
    d_.studio.pack(hatch_.cat, hatch_.bow);
    return;
  }
  if (d_.studio.packPct() == 100 && nowMs - hatchStartMs_ >= kHatchMinMs) {
    if (keepPack(nowMs)) hatchDone(nowMs);
    else d_.studio.pack(hatch_.cat, hatch_.bow);
    return;
  }
  // Drawn again as the egg cracks further, not on a timer: each redraw is time the painter waits.
  if (pct != shownHatchPct_) {
    shownHatchPct_ = pct;
    render(nowMs);
  }
}

// Out he comes: his chime, his home screen, and his day starts counting.
void App::hatchDone(uint32_t nowMs) {
  startCounting(nowMs);
  beep(Beep::Hatched);
  setMode(Mode::Idle, nowMs);
}

void App::saveHatch() { d_.storage.saveHatch(hatch_); }

void App::saveLook() { d_.storage.saveCatLook(lookJson_[0] ? lookJson_ : nullptr); }

// A new bow tie in the saved look: its "bow" is always the last field.
void App::lookBow(int bow) {
  char* at = strstr(lookJson_, ",\"bow\":");
  if (!at) return;
  char tail[64];
  snprintf(tail, sizeof(tail), ",\"bow\":\"%s\"}", bowName(bow));
  if (static_cast<size_t>(at - lookJson_) + strlen(tail) >= sizeof(lookJson_)) return;
  strcpy(at, tail);
  saveLook();
}

// RESET EGG: back to an egg to shake, his look and what he found gone; the steps and the settings
// stay.
void App::resetEgg(uint32_t nowMs) {
  d_.studio.cancel();
  if (counting_) {
    pollDay(nowMs);
    d_.storage.saveStepLog(log_);
    d_.steps.stopWalk();
    counting_ = false;
    todayDirty_ = fedPending_ = false;
  }
  fedUntilMs_ = 0;
  gainPending_ = false;
  revealCount_ = revealsLit_ = 0;
  repainting_ = laterPending_ = false;
  dropCat();
  lookJson_[0] = 0;
  saveLook();
  finds_.clear();
  d_.storage.saveFinds(finds_);
  toys_.clear();
  d_.storage.saveToys(toys_);
  hatch_ = HatchSave();
  saveHatch();
  config_.pet = Pet::Unset;
  applyStyle();
  setMode(Mode::Idle, nowMs);
}

// His pack from flash, if it is the one that was saved (its hash is the one kept beside it) and
// sound; else drawn again from his recipe, the egg showing HATCHING meanwhile.
void App::loadCat(uint32_t nowMs) {
  (void)nowMs;
  size_t len = 0;
  uint8_t saved[kSha256Bytes] = {}, sha[kSha256Bytes];
  uint8_t* bytes = d_.storage.loadCatPack(len, saved);
  CatPack pack;
  if (bytes) sha256(bytes, len, sha);
  if (bytes && memcmp(sha, saved, kSha256Bytes) == 0 && readCatPack(bytes, len, pack)) {
    useCat(bytes, len, &pack);
    packLater(bytes, len);
    return;
  }
  free(bytes);
  d_.studio.pack(hatch_.cat, hatch_.bow);
  repainting_ = true;
}

// The studio's finished pack: into a buffer of the egg's own, read as a pack, kept in flash and drawn.
bool App::keepPack(uint32_t nowMs) {
  (void)nowMs;
  size_t len = 0;
  uint8_t* drawn = d_.studio.takePack(len);
  if (!drawn) return false;
  // A buffer from the storage (PSRAM on the egg), 4-aligned as readCatPack wants.
  uint8_t* bytes = d_.storage.catBuffer(len);
  if (bytes) memcpy(bytes, drawn, len);
  free(drawn);
  CatPack pack;
  if (!bytes || !readCatPack(bytes, len, pack)) {
    free(bytes);
    return false;
  }
  uint8_t sha[kSha256Bytes];
  sha256(bytes, len, sha);
  d_.storage.saveCatPack(bytes, len, sha);  // drawn even if FAT says no; then drawn again at switch-on
  useCat(bytes, len, &pack);
  packLater(bytes, len);
  return true;
}

// Find and present, if his pack still owes them (drawn after he hatched, or a switch-off came first):
// drawn now in the background, his idle clip standing in until they are in.
void App::packLater(const uint8_t* bytes, size_t len) {
  laterPending_ = cp_pack_owes_later(bytes, len) != 0;
  if (laterPending_) d_.studio.packLater(hatch_.cat, hatch_.bow, bytes, len);
}

// The screens draw this pack from now on (nullptr: Waymond as built in). The one drawn until now is
// kept until the next swap, as the screen task may be mid-frame with it; the one before that goes.
void App::useCat(uint8_t* bytes, size_t len, const CatPack* pack) {
  (void)len;
  const int s = catNext_;  // not drawn since the last swap
  catNext_ ^= 1;
  free(cat_[s].bytes);
  cat_[s] = CatArt();
  if (bytes) {
    cat_[s].bytes = bytes;
    cat_[s].pack = *pack;
  }
  catSlot_ = bytes ? s : -1;
  kit::setCatPack(bytes ? &cat_[s].pack : nullptr);
}

void App::dropCat() {
  d_.storage.removeCatPack();
  if (catSlot_ >= 0) useCat(nullptr, 0, nullptr);
}

// The cat before (RESET EGG drops him from the screens, but his slot keeps his clips until the next
// swap, 1-2 MB): let go once a new cat starts being drawn, long after the screens last drew him.
// Two cores drawing the new one need the room (1.0.4 ran out with him still there).
void App::freeOldCats() {
  if (catSlot_ >= 0) return;  // one is drawn: the slots stay as they are
  for (CatArt& c : cat_) {
    free(c.bytes);
    c = CatArt();
  }
}

}  // namespace luna
