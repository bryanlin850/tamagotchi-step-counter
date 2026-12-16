// fakes.h
// In-memory stand-ins for the board, so the app logic runs on a computer. One FakeTime drives
// both millis() and the clock chip, so a test can walk the egg through minutes in microseconds.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/hal.h"
#include "../catwalk_egg/src/core/sha256.h"
#include "../catwalk_egg/src/core/ui.h"

namespace fake {

struct FakeTime {
  uint32_t ms = 1000;
  uint32_t epoch = 1793000000;  // 2026-10-26T07:33:20Z, a Monday
  void advance(uint32_t deltaMs) {
    uint32_t before = ms / 1000;
    ms += deltaMs;
    epoch += ms / 1000 - before;
  }
};

class Clock : public luna::Clock {
 public:
  explicit Clock(FakeTime& t) : t_(t) {}
  uint32_t nowUtc() override { return t_.epoch; }
  bool valid() override { return isValid; }
  void setUtc(uint32_t e) override {
    t_.epoch = e;
    isValid = true;
    sets++;
  }
  void setTimezone(const char* tz) override { this->tz = tz; }
  int32_t utcOffsetS(uint32_t) override { return offsetS; }

  bool isValid = true;
  int32_t offsetS = 0;  // the egg keeps local time as UTC0
  std::string tz;
  int sets = 0;

 private:
  FakeTime& t_;
};

class Steps : public luna::StepCounter {
 public:
  void startWalk() override {
    running = true;
    allDay = false;
    count = 0;
    shaking = shakeOnly = false;
  }
  void startAllDay() override {
    running = allDay = true;
    count = 0;
    shaking = shakeOnly = false;
  }
  uint32_t steps() override { return count; }
  void stopWalk() override { running = allDay = shaking = shakeOnly = false; }
  uint32_t stepMs() override { return pace; }
  // FEED and the egg's hatching shakes: the accelerometer goes on for them if it was off.
  void startShakes() override {
    shaking = true;
    shakeOnly = !running;
    running = true;
    shakeCount = 0;
  }
  uint32_t shakes() override { return shaking ? shakeCount : 0; }
  void stopShakes() override {
    if (!shaking) return;
    shaking = false;
    if (shakeOnly) running = false;
    shakeOnly = false;
  }
  bool shaking = false;
  bool shakeOnly = false;  // switched on just for the shakes
  uint32_t shakeCount = 0;
  bool running = false;
  bool allDay = false;  // started with the person's settings
  uint32_t count = 0;
  uint32_t pace = 0;  // stepMs()
};

// Keeps each thing as its serialized blob where flash does, so every test also exercises the format.
class Storage : public luna::Storage {
 public:
  bool loadConfig(luna::DeviceConfig& c) override {
    if (!hasConfig) return false;
    c = config;
    return true;
  }
  bool saveConfig(const luna::DeviceConfig& c) override {
    config = c;
    hasConfig = true;
    configSaves++;
    return true;
  }
  bool loadStepLog(luna::StepLog& log) override {
    log.clear();
    bool any = !logBlob.empty() && log.deserializeLog(logBlob.data(), logBlob.size());
    return (!todayBlob.empty() && log.deserializeToday(todayBlob.data(), todayBlob.size())) || any;
  }
  bool saveStepToday(const luna::StepLog& log) override {
    todayBlob.resize(luna::StepLog::kTodayBlobBytes);
    todayBlob.resize(log.serializeToday(todayBlob.data(), todayBlob.size()));
    todaySaves++;
    return true;
  }
  bool saveStepLog(const luna::StepLog& log) override {
    logBlob.resize(luna::StepLog::kMaxLogBlobBytes);
    logBlob.resize(log.serializeLog(logBlob.data(), logBlob.size()));
    logSaves++;
    return saveStepToday(log);
  }
  bool loadCare(luna::CareState& care) override { return !careBlob.empty() && care.deserialize(careBlob.data(), careBlob.size()); }
  bool saveCare(const luna::CareState& care) override {
    careBlob.resize(luna::CareState::kBlobBytes);
    careBlob.resize(care.serialize(careBlob.data(), careBlob.size()));
    careSaves++;
    return true;
  }
  bool loadToys(luna::ToyBox& box) override { return !toysBlob.empty() && box.deserialize(toysBlob.data(), toysBlob.size()); }
  bool saveToys(const luna::ToyBox& box) override {
    toysBlob.resize(luna::ToyBox::kMaxBlobBytes);
    toysBlob.resize(box.serialize(toysBlob.data(), toysBlob.size()));
    toysSaves++;
    return !toysBlob.empty();
  }
  bool loadFinds(luna::FindLog& log) override { return !findsBlob.empty() && log.deserialize(findsBlob.data(), findsBlob.size()); }
  bool saveFinds(const luna::FindLog& log) override {
    findsBlob.resize(luna::FindLog::kMaxBlobBytes);
    findsBlob.resize(log.serialize(findsBlob.data(), findsBlob.size()));
    findsSaves++;
    return true;
  }
  bool loadHatch(luna::HatchSave& h) override {
    h = luna::HatchSave();
    if (!hasHatch) return false;
    h = hatch;
    return true;
  }
  bool saveHatch(const luna::HatchSave& h) override {
    hatch = h;
    hasHatch = true;
    hatchSaves++;
    return true;
  }
  uint32_t loadLastTime() override { return lastTime; }
  void saveLastTime(uint32_t epoch) override { lastTime = epoch; }
  // A hatched cat's pack, as FAT keeps it.
  uint8_t* loadCatPack(size_t& len, uint8_t sha[luna::kSha256Bytes]) override {
    len = 0;
    if (catPack.empty() || !catHeldSaved || catUnreadable) return nullptr;
    len = catPack.size();
    memcpy(sha, catHeld, sizeof(catHeld));
    uint8_t* b = static_cast<uint8_t*>(malloc(len));
    memcpy(b, catPack.data(), len);
    return b;
  }
  bool saveCatPack(const uint8_t* b, size_t len, const uint8_t sha[luna::kSha256Bytes]) override {
    catPackSaves++;
    catHeldSaved = false;
    if (fatFull) return false;
    catPack.assign(reinterpret_cast<const char*>(b), len);
    memcpy(catHeld, sha, sizeof(catHeld));
    catHeldSaved = true;
    return true;
  }
  void saveCatLook(const char* json) override {
    look = json ? json : "";
    lookSaves++;
  }
  size_t loadCatLook(char* out, size_t cap) override {
    if (!cap) return 0;
    size_t n = std::min(look.size(), cap - 1);
    memcpy(out, look.data(), n);
    out[n] = 0;
    return n;
  }
  void removeCatPack() override {
    catPack.clear();
    catHeldSaved = false;
    catPackRemoves++;
  }

  luna::DeviceConfig config;
  bool hasConfig = false;
  luna::HatchSave hatch;
  bool hasHatch = false;
  uint32_t lastTime = 0;
  std::vector<uint8_t> todayBlob, logBlob, careBlob, findsBlob, toysBlob;
  int careSaves = 0, findsSaves = 0, toysSaves = 0, hatchSaves = 0, configSaves = 0, todaySaves = 0, logSaves = 0;
  std::string catPack;
  uint8_t catHeld[luna::kSha256Bytes] = {};
  bool catHeldSaved = false;
  bool catUnreadable = false;
  bool fatFull = false;
  int catPackSaves = 0, catPackRemoves = 0;
  std::string look;  // the saved look's JSON, "" for none
  int lookSaves = 0;
};

class Board : public luna::Board {
 public:
  void setBacklight(bool on) override { backlight = on; }
  void beep(luna::Beep b) override {
    if (!muted) beeps.push_back(b);
  }
  void setMuted(bool m) override { muted = m; }
  void play(luna::Sound s) override {
    if (!muted) plays.push_back(s);
  }
  int batteryPct() override { return battery; }
  int batteryMv() override { return mv; }
  void powerOff() override { poweredOff = true; }
  // Counts up from `random`, so tests know what comes out.
  void randomBytes(uint8_t* out, size_t n) override {
    for (size_t i = 0; i < n; i++) out[i] = random++;
  }
  uint8_t random = 0;
  bool backlight = false;
  int battery = 72;
  int mv = 3900;
  bool poweredOff = false;
  bool muted = false;
  std::vector<luna::Beep> beeps;
  std::vector<luna::Sound> plays;
};

class Ui : public luna::Ui {
 public:
  void showIdle(const luna::IdleView& v) override {
    last = "idle";
    log.push_back(last);
    idle = v;
    if (v.gain) gains.push_back(v);
    idleHatching.push_back(v.catHatching);
    if (v.catHatching) catPcts.push_back(v.catPct);
  }
  void showStats(const luna::StatsView& v) override {
    last = "stats";
    log.push_back(last);
    stats = v;
  }
  void showInfo(const luna::InfoView& v) override {
    last = "info";
    log.push_back(last);
    info = v;
  }
  void showSetup(const luna::SetupView& v) override {
    last = "setup";
    log.push_back(last);
    setup = v;
    setups.push_back(v);
  }
  void showPowerOff() override {
    last = "off";
    log.push_back(last);
  }
  void showSwitchingOff() override {
    last = "switching-off";
    log.push_back(last);
  }
  // Named by the page: "menu", "reminders", "reminder", "goal", "localization".
  void showMenu(const luna::MenuView& v) override {
    static const char* const pages[] = {"menu", "reminders", "reminder", "goal", "localization"};
    last = pages[static_cast<int>(v.page)];
    log.push_back(last);
    menu = v;
  }
  // "care", "feed", "litter".
  void showCare(const luna::CareView& v) override {
    static const char* const pages[] = {"care", "feed", "litter"};
    last = pages[static_cast<int>(v.page)];
    log.push_back(last);
    care = v;
  }
  void showGame(const luna::GameView& v) override {
    if (last != "game") log.push_back("game");  // it comes on every pass: once in the log
    last = "game";
    game = v;
    games++;
  }
  void showFind(const luna::FindView& v) override {
    last = "find";
    log.push_back(last);
    find = v;
  }
  void showTreasures(const luna::TreasuresView& v) override {
    last = "treasures";
    log.push_back(last);
    treasures = v;
  }
  void showToys(const luna::ToysView& v) override {
    last = "toys";
    log.push_back(last);
    toys = v;
  }
  void showRing(const luna::RingView& v) override {
    last = "ring";
    log.push_back(last);
    ring = v;
  }
  void setStyle(const luna::ScreenStyle& st) override {
    style = st;
    styles++;
  }
  void keyPressed(luna::Key k) override { keys.push_back(k); }
  void showOffHold(uint32_t ms) override { offHolds.push_back(ms); }

  std::string last;
  std::vector<std::string> log;  // every screen shown, in order
  luna::IdleView idle{};
  std::vector<int> catPcts;  // each HATCHING view, how far his clips are drawn
  std::vector<bool> idleHatching;  // each idle view's catHatching, in order
  std::vector<luna::IdleView> gains;  // each idle view with a care's +1 moment, in order
  luna::StatsView stats{};
  luna::InfoView info{};
  luna::SetupView setup{};
  std::vector<luna::SetupView> setups;  // every setup screen shown, in order
  luna::GameView game{};
  int games = 0;
  luna::FindView find{};
  luna::TreasuresView treasures{};
  luna::ToysView toys{};
  luna::MenuView menu{};
  luna::CareView care{};
  luna::RingView ring{};
  luna::ScreenStyle style{};
  int styles = 0;
  std::vector<luna::Key> keys;
  std::vector<uint32_t> offHolds;
};

}  // namespace fake
