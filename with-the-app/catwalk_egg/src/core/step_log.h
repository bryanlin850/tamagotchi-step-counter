// step_log.h
// A cat egg's steps, day by day (docs/cat-variant-plan.md, section 4.2; the upload is section 7
// of docs/v1-sync-contract.md). Today's row counts every step towards the day's goal, split by
// local hour; at local midnight it closes and waits, with the other finished days, until the
// backend has it. Seven days of totals and the all-time numbers stay for the egg's own stats
// screen once the rows have gone up.
//
// Steps counted while the clock chip doesn't know the time (it lost power with no backup cell)
// wait on their own and join today as soon as the time is back: they count towards the day, in
// no hour. A row never goes up without a date, and a time from before 2026 (a bad read of the
// chip) counts as no clock.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

// The time as the step log needs it: UTC, the local offset at that moment, and whether the clock
// knows the time at all.
struct LocalNow {
  uint32_t epoch;
  int32_t offsetS;
  bool valid;
};

struct StepDay {
  int32_t day = -1;  // local day number (localDay()), -1 = none
  uint32_t steps = 0;
  uint32_t goal = 0;        // the goal in force that day
  uint16_t hours[24] = {};  // steps in each local hour; they may add up to less than `steps`
  bool full = false;        // the day kept his streak when it was looked at (catKeepsStreak); stays
  bool met() const { return goal && steps >= goal; }
  // The day keeps the streak: the goal met, or kept earlier (the bar full, or a lower goal met).
  bool kept() const { return met() || full; }
};

class StepLog {
 public:
  static constexpr size_t kPendingMax = 60;          // finished days waiting to go up; then the oldest go
  static constexpr int kRecentDays = 7;              // for the stats screen
  static constexpr uint32_t kMaxDaySteps = 150000;   // the backend's limit for a day
  static constexpr size_t kTodayBlobBytes = 73;
  static constexpr size_t kRowBytes = 61;
  static constexpr size_t kMaxLogBlobBytes = 6 + kPendingMax * kRowBytes + kRecentDays * 12 + 20 + 4;

  // Brings today up to `now`: at local midnight the day closes and a new one starts, with `goal`
  // in force; steps counted with no clock join today. Does nothing while the clock doesn't know
  // the time. True when a day closed: save the whole log then.
  bool settle(const LocalNow& now, uint32_t goal);
  // Steps counted just now; with no clock they wait apart. Call settle() first.
  void add(uint32_t steps, const LocalNow& now);

  const StepDay& today() const { return today_; }
  uint32_t undated() const { return undated_; }
  // Today's steps as the screens show them: today's row, or with no clock the steps since it
  // went (no telling which day the row is).
  uint32_t shownToday(bool clockValid) const { return clockValid ? today_.steps + undated_ : undated_; }

  size_t pendingCount() const { return pendingCount_; }
  const StepDay& pending(size_t i) const { return pending_[i]; }
  // A finished day the backend took, or turned down for good. False if it isn't waiting.
  bool removePending(int32_t day);

  // The row for a day of the last week (today's included); an empty one for a day with none.
  StepDay onDay(int32_t day) const;
  // Today keeps the streak (the goal met or his mood bar full), and stays kept. True when that is new
  // (save today then).
  bool markFull();
  // Days in a row that kept the streak (StepDay::kept), up to today: today joins once it is kept.
  uint32_t streak(int32_t today) const;
  uint32_t bestStreak(int32_t today) const;
  // The backend's streak, `days` in a row ending on `day` (yesterday, where the egg lives): taken when
  // it is longer than the egg's own, which missed a day the backend has (a FEED from the app, or the
  // egg flashed afresh). True when it changed anything (save the log then).
  bool adoptStreak(int32_t day, uint32_t days);
  uint32_t daysMet() const { return closedMet_ + (today_.met() ? 1 : 0); }
  uint32_t daysCounted() const { return closedDays_ + (today_.day >= 0 ? 1 : 0); }
  uint32_t totalSteps() const { return closedSteps_ + today_.steps + undated_; }

  void clear();

  // Two blobs in flash: today's row, small enough to save every few minutes, and the rest.
  // Little endian, a magic and version first and a CRC-32 last (as WalkQueue's).
  size_t serializeToday(uint8_t* out, size_t cap) const;
  size_t serializeLog(uint8_t* out, size_t cap) const;
  // On any mismatch the part is left empty and these return false. Load the log first: a saved
  // today that the log already closed (power lost between the two saves at midnight) is dropped,
  // keeping only its steps from no clock.
  bool deserializeToday(const uint8_t* in, size_t len);
  bool deserializeLog(const uint8_t* in, size_t len);

 private:
  struct Recent {
    int32_t day = -1;
    uint32_t steps = 0;
    uint32_t goal = 0;
  };

  void close();
  void clearLog();  // all but today

  StepDay today_;
  uint32_t undated_ = 0;
  StepDay pending_[kPendingMax];
  size_t pendingCount_ = 0;
  Recent recent_[kRecentDays];  // slot = day % 7, as DeviceStats
  uint32_t closedSteps_ = 0;    // every finished day
  uint32_t closedDays_ = 0;
  uint32_t closedMet_ = 0;
  uint16_t streak_ = 0;  // days in a row kept, ending at lastClosed_
  uint16_t best_ = 0;
  int32_t lastClosed_ = -1;
};

// "2026-11-03" for a local day number.
constexpr size_t kDayTextLen = 11;
void formatDay(int32_t day, char out[kDayTextLen]);
// The local day number for "2026-11-03"; false when it isn't one.
bool parseDay(const char* text, int32_t& day);

}  // namespace luna
