// battery.h
// LiPo voltage to a rough percentage for the screen and the app. A resting-voltage curve for a
// typical 3.7 V cell; good to about 10 %, and worth re-checking against a real discharge.
//
// On the charger that percentage is wrong: the charger holds the battery terminal 0.1 to 0.35 V
// above the cell's own voltage, so it reads 20 to 50 points high and 100 % at about 70 %.
// ChargeWatch tells when, so the screens show a charging bolt instead.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

// Returns -1 when the reading cannot be a cell (on USB with no battery, or a floating ADC).
int batteryPercent(float volts);

// Charging, told from the battery voltage. Nothing on the board says so directly (USB power
// reaches no pin, and the charger's STAT pin is not connected), but plugging in lifts the reading
// by a step bigger than any load change on battery, and it keeps climbing while the charger pushes
// current. A board that starts on USB power is charging from its first reading.
//
// It stops counting as charging when the reading falls back (unplugged, or the charger finished
// and let go), or when it hasn't climbed for a long while: then the charger is only topping off,
// and the percentage reads 95 to 100 %, which is about right. Top-off takes 30 to 45 minutes, and
// the charger letting go at the end of it is a drop, so the flat rule is only a backstop.
class ChargeWatch {
 public:
  static constexpr int kJumpMv = 70;                // over the lowest recent reading: plugged in
  static constexpr uint32_t kLowWindowMs = 120000;  // what counts as recent
  static constexpr int kRiseMv = 5;                 // up this much since the last climb: still climbing
  static constexpr int kDropMv = 20;                // two readings this far under the high: let go
  static constexpr uint32_t kFlatMs = 45 * 60000;   // no climb for this long: topping off

  // The last start or end of charging, for the serial log: the thresholds above are estimates from
  // the cell's and the charger's datasheets, and the first charges on an egg are how they get checked.
  enum class Why : uint8_t { Jump, Drop, Flat };
  struct Change {
    uint32_t n = 0;    // changes since begin(); 0 = none yet
    Why why = Why::Jump;
    int mv = -1;       // the reading it changed at
    int against = -1;  // what that was measured against: the recent low, the high, or the last climb
  };

  void begin(bool onUsb);
  // One reading in millivolts at nowMs; a negative one is no reading. `settling`: the battery is
  // still recovering from the radio (it reads low and creeps back up), so the reading may show a
  // plug-in but doesn't become the low a later one is measured against.
  void add(int mv, uint32_t nowMs, bool settling = false);
  bool charging() const { return charging_; }
  const Change& lastChange() const { return change_; }

 private:
  struct Reading {
    uint32_t ms;
    int mv;
  };
  static constexpr size_t kKept = 32;               // a reading every 5 s fills the window with room to spare

  int recentLow(uint32_t nowMs) const;  // else the newest kept; -1 when none is kept
  void stop();
  void note(Why why, int mv, int against);

  Reading recent_[kKept] = {};
  size_t kept_ = 0, next_ = 0;
  bool charging_ = false;
  int high_ = -1;            // the highest reading since charging started; -1 = none yet
  int climbedFrom_ = -1;     // the reading at the last climb, which the next is measured from
  uint32_t climbedMs_ = 0;   // when it last climbed by kRiseMv
  int under_ = 0;            // readings in a row kDropMv under the high
  Change change_;
};

// The percentage the screens, syncs and low-battery rules go by: the median of the last minute's
// readings, one every 5 s. A single reading wobbles by several points (the ADC is good to about
// 50 mV, and a 50 mV step is 13 points in the twenties), and dips while the buzzer or the screen
// draws current: a pat took 28 % to 14 % for a second (Bryan, 2026-11-25). The median ignores both.
class BatteryLevel {
 public:
  static constexpr uint32_t kWindowMs = 60000;
  static constexpr int kNone = -1;
  void clear() { kept_ = next_ = 0; }
  void add(int pct, uint32_t nowMs);  // a negative one is no reading
  int pct(uint32_t nowMs) const;      // kNone only when cleared (or none yet)

 private:
  struct Reading {
    uint32_t ms;
    int pct;
  };
  static constexpr size_t kKept = 16;
  Reading recent_[kKept] = {};
  size_t kept_ = 0, next_ = 0;
};

}  // namespace luna
