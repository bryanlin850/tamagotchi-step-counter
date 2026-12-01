// hal.h
// What the app logic needs from the board, as small interfaces. src/hw/ implements them on the
// ESP32; test/fakes.h implements them on a computer so the logic can be tested without a board.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "care.h"
#include "catpaint.h"
#include "device_config.h"
#include "finds.h"
#include "sha256.h"
#include "step_log.h"
#include "toys.h"

namespace luna {

class Clock {
 public:
  virtual ~Clock() = default;
  // Seconds since 1970 on the egg's own clock, which keeps the owner's local time (the egg has no
  // time zones: SET TIME sets it to the time on the owner's watch).
  virtual uint32_t nowUtc() = 0;
  // False when the clock chip lost the time (it runs on the egg's battery, so a flat battery or a
  // switch-off can stop it) and nobody has set it since.
  virtual bool valid() = 0;
  virtual void setUtc(uint32_t epoch) = 0;
  virtual void setTimezone(const char* posixTz) = 0;
  virtual int32_t utcOffsetS(uint32_t epoch) = 0;  // local minus the clock's time: 0 on this egg
};

class StepCounter {
 public:
  virtual ~StepCounter() = default;
  virtual void startWalk() = 0;      // accelerometer on, count from zero
  // As startWalk(), tuned for a person carrying the egg all day: a longer run of steps before any
  // count, and only steps that keep a walking beat, so fidgeting, a car or a bag on a seat don't
  // add up.
  virtual void startAllDay() = 0;
  virtual uint32_t steps() = 0;      // count since startWalk() or startAllDay()
  virtual void stopWalk() = 0;       // accelerometer off
  // The time from one step to the next lately, in ms (StepDetector::stepGapSamples), for the
  // trotting cat to keep step. 0 while it isn't known yet.
  virtual uint32_t stepMs() { return 0; }

  // FEED (shake_detector.h): from startShakes() the accelerometer counts shakes, not steps, until
  // stopShakes(). It is switched on for it if it was off (an egg not hatched yet) and back off
  // after; the day's count goes on from where it was. startWalk() or startAllDay() ends it.
  virtual void startShakes() {}
  virtual uint32_t shakes() { return 0; }  // jolts since startShakes()
  virtual void stopShakes() {}
};

// The hatched cat as the egg keeps him (App): how far hatching has got, the rerolls left, the bow tie
// picked and the recipe the cat painter draws him from. The pack itself is kept apart (below), and
// drawn again from the recipe if it is lost.
struct HatchSave {
  static constexpr uint8_t kVersion = 1;
  enum Stage : uint8_t { Egg = 0, Choosing = 1, Hatched = 2 };
  uint8_t version = kVersion;
  uint8_t stage = Egg;
  uint8_t rerollsLeft = 0;
  uint8_t bow = 0;
  uint32_t hatchedAt = 0;  // the clock's time at hatching; 0 = not hatched, or the clock unset then
  cp_cat cat{};
};

class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool loadConfig(DeviceConfig& c) = 0;
  virtual bool saveConfig(const DeviceConfig& c) = 0;
  // The day's steps (step_log.h): today's row on its own, saved often, and the rest.
  virtual bool loadStepLog(StepLog& log) = 0;
  virtual bool saveStepToday(const StepLog& log) = 0;
  virtual bool saveStepLog(const StepLog& log) = 0;  // the rest, then today
  // The reminders and the check-offs (care.h).
  virtual bool loadCare(CareState& care) = 0;
  virtual bool saveCare(const CareState& care) = 0;
  // What the cat has found (finds.h).
  virtual bool loadFinds(FindLog& log) = 0;
  virtual bool saveFinds(const FindLog& log) = 0;
  // His toys used and traded, and the day's game hearts (toys.h).
  virtual bool loadToys(ToyBox& box) = 0;
  virtual bool saveToys(const ToyBox& box) = 0;
  // The hatched cat (above).
  virtual bool loadHatch(HatchSave& h) = 0;
  virtual bool saveHatch(const HatchSave& h) = 0;
  // The clock's time, saved now and then: SET TIME starts from it after the clock lost the time.
  virtual uint32_t loadLastTime() { return 0; }
  virtual void saveLastTime(uint32_t /*epoch*/) {}

  // A hatched cat's pack (cat_pack.h), kept in FAT. The defaults keep nothing, as a board without FAT.
  // A buffer for a pack, in PSRAM on the egg; freed with free().
  virtual uint8_t* catBuffer(size_t len) { return static_cast<uint8_t*>(malloc(len)); }
  // The pack kept, in a catBuffer(), and the hash it was saved with; nullptr when there is none.
  // The hash is kept apart from the pack, so a pack that changed in flash no longer matches it.
  virtual uint8_t* loadCatPack(size_t& len, uint8_t /*sha*/[kSha256Bytes]) {
    len = 0;
    return nullptr;
  }
  virtual bool saveCatPack(const uint8_t* /*bytes*/, size_t /*len*/, const uint8_t /*sha*/[kSha256Bytes]) {
    return false;
  }
  // Whether or not one is kept.
  virtual void removeCatPack() {}
  // The cat's look as the cat menu names it (catLookJson in cat_roller.h), kept for a phone to
  // draw the same cat if the egg is ever paired with the CatWalk app. nullptr removes it.
  virtual void saveCatLook(const char* /*json*/) {}
  // The look saved last, into `out` (empty if none). The length, 0 for none.
  virtual size_t loadCatLook(char* out, size_t cap) {
    if (cap) out[0] = 0;
    return 0;
  }
};

// Throw: a ball thrown. Fetched: back with it, or a catch. Squeak: the toy caught. Found: a find's
// reveal.
enum class Beep {
  Start, Stop, Ok, Error, Pet, Goal, Throw, Fetched, Squeak, Found,
  // Hatching's chimes (Bryan, 14 November 2026): a soft two notes up as the egg's first crack shows,
  // two higher and a little louder at the second, and four up at full volume as the cat comes out.
  FirstCrack, SecondCrack, Hatched,
};
// A reminder's ring (rings.h): a recording of the cat asking, each group its own. (The dog's are
// still in the sound table.)
enum class Sound : uint8_t { DogWalk, DogFood, CatFood, CatLitter };

class Board {
 public:
  virtual ~Board() = default;
  virtual void setBacklight(bool on) = 0;
  virtual void beep(Beep b) = 0;
  // Plays a recording through the buzzer, about a second of it, returning when it ends (after any
  // beep still sounding).
  virtual void play(Sound s) = 0;
  // SOUND off on MENU: every beep (and ring) stays quiet until it is on again.
  virtual void setMuted(bool muted) = 0;
  virtual int batteryPct() = 0;  // -1 when there is no sensible reading
  virtual int batteryMv() = 0;   // the battery terminal, which reads high on the charger (battery.h)
  virtual void powerOff() = 0;   // drops the SYS_EN latch; on USB power the board keeps running
  // From the chip's random number generator. With the radios never on it is a good pseudo-random
  // source, plenty for rolling a cat.
  virtual void randomBytes(uint8_t* out, size_t n) = 0;
};

}  // namespace luna
