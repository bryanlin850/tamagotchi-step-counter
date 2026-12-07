#include "battery.h"

#include <math.h>

#include <algorithm>

namespace luna {

namespace {

struct Point {
  float volts;
  int pct;
};

constexpr Point kCurve[] = {
    {4.20f, 100}, {4.10f, 90}, {4.00f, 78}, {3.90f, 62}, {3.80f, 42},
    {3.75f, 28},  {3.70f, 15}, {3.60f, 6},  {3.30f, 0},
};
constexpr int kPoints = sizeof(kCurve) / sizeof(kCurve[0]);

}  // namespace

int batteryPercent(float volts) {
  if (isnan(volts) || volts < 2.5f || volts > 4.5f) return -1;
  if (volts >= kCurve[0].volts) return 100;
  for (int i = 1; i < kPoints; i++) {
    if (volts >= kCurve[i].volts) {
      const Point& hi = kCurve[i - 1];
      const Point& lo = kCurve[i];
      float f = (volts - lo.volts) / (hi.volts - lo.volts);
      return static_cast<int>(lroundf(lo.pct + f * (hi.pct - lo.pct)));
    }
  }
  return 0;
}

void ChargeWatch::begin(bool onUsb) {
  kept_ = next_ = 0;
  stop();
  charging_ = onUsb;
  change_ = Change();
}

void ChargeWatch::add(int mv, uint32_t nowMs, bool settling) {
  if (mv < 0) return;
  if (charging_) {
    if (high_ < 0 || mv >= climbedFrom_ + kRiseMv) {
      climbedFrom_ = mv;  // a slow climb adds up to a step; noise rarely does twice
      climbedMs_ = nowMs;
    }
    high_ = std::max(high_, mv);
    under_ = mv <= high_ - kDropMv ? under_ + 1 : 0;
    bool dropped = under_ >= 2;
    if (dropped || nowMs - climbedMs_ >= kFlatMs) {
      note(dropped ? Why::Drop : Why::Flat, mv, dropped ? high_ : climbedFrom_);
      stop();
      kept_ = next_ = 0;  // what came before was the charger's; measure a new plug-in from here
    }
  } else {
    int low = recentLow(nowMs);
    if (low >= 0 && mv >= low + kJumpMv) {
      note(Why::Jump, mv, low);
      charging_ = true;
      high_ = climbedFrom_ = mv;
      climbedMs_ = nowMs;
    }
  }
  if (settling) return;
  recent_[next_] = Reading{nowMs, mv};
  next_ = (next_ + 1) % kKept;
  if (kept_ < kKept) kept_++;
}

int ChargeWatch::recentLow(uint32_t nowMs) const {
  int low = -1;
  for (size_t i = 0; i < kept_; i++) {
    const Reading& r = recent_[i];
    if (nowMs - r.ms <= kLowWindowMs && (low < 0 || r.mv < low)) low = r.mv;
  }
  // None that recent (a long game, whose readings are all settling): the last one at rest, so a
  // plug-in mid-game still shows. That one is from before the game, so the game's own dip and
  // recovery stay under it.
  if (low < 0 && kept_ > 0) low = recent_[(next_ + kKept - 1) % kKept].mv;
  return low;
}

void ChargeWatch::stop() {
  charging_ = false;
  high_ = climbedFrom_ = -1;
  climbedMs_ = 0;
  under_ = 0;
}

void ChargeWatch::note(Why why, int mv, int against) { change_ = Change{change_.n + 1, why, mv, against}; }

void BatteryLevel::add(int pct, uint32_t nowMs) {
  if (pct < 0) return;
  recent_[next_] = {nowMs, pct};
  next_ = (next_ + 1) % kKept;
  if (kept_ < kKept) kept_++;
}

int BatteryLevel::pct(uint32_t nowMs) const {
  if (!kept_) return kNone;
  // With no reading this last minute (the radio settling after a sync leaves them out), the minute
  // up to the newest one holds: the level keeps its last value rather than a raw reading.
  const uint32_t newest = recent_[(next_ + kKept - 1) % kKept].ms;
  if (nowMs - newest > kWindowMs) nowMs = newest;
  int in[kKept];
  size_t n = 0;
  for (size_t i = 0; i < kept_; i++)
    if (nowMs - recent_[i].ms <= kWindowMs) in[n++] = recent_[i].pct;
  std::sort(in, in + n);
  return in[n / 2];
}

}  // namespace luna
