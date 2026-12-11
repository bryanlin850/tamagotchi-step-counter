#include "step_log.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "civil_time.h"
#include "walk_queue.h"  // crc32

namespace luna {

namespace {

// The last byte is the format version: 2 adds a day's `full` (10 December 2026). Version 1 still
// loads, with no day full, so an update keeps the steps.
constexpr uint8_t kTodayMagic[4] = {'L', 'S', 'T', 2};
constexpr uint8_t kLogMagic[4] = {'L', 'S', 'L', 2};
constexpr uint8_t kTodayMagicV1[4] = {'L', 'S', 'T', 1};
constexpr uint8_t kLogMagicV1[4] = {'L', 'S', 'L', 1};

int slotFor(int32_t day) { return ((day % StepLog::kRecentDays) + StepLog::kRecentDays) % StepLog::kRecentDays; }

int localHour(const LocalNow& now) {
  int64_t local = static_cast<int64_t>(now.epoch) + now.offsetS;
  return static_cast<int>(((local % 86400) + 86400) % 86400 / 3600);
}

uint32_t addCapped(uint32_t a, uint32_t b, uint32_t cap) { return b > cap - std::min(a, cap) ? cap : a + b; }

// A clock that knows the time, and a time it could be: a clock read that went wrong and came back
// from before 2026 never moves today's row onto that date, where the backend would refuse it.
bool dated(const LocalNow& now) { return now.valid && now.epoch >= kEarliestValidEpoch; }

// Little-endian writing and reading with a bounds check, so a short blob reads as a bad one.
class Writer {
 public:
  Writer(uint8_t* out, size_t cap) : p_(out), cap_(cap) {}
  void bytes(const uint8_t* b, size_t n) {
    if (n_ + n <= cap_) memcpy(p_ + n_, b, n);
    n_ += n;
  }
  void u8(uint8_t v) { bytes(&v, 1); }
  void u16(uint16_t v) {
    uint8_t b[2] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)};
    bytes(b, 2);
  }
  void u32(uint32_t v) {
    uint8_t b[4];
    for (int i = 0; i < 4; i++) b[i] = static_cast<uint8_t>(v >> (8 * i));
    bytes(b, 4);
  }
  void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
  void day(const StepDay& d) {
    i32(d.day);
    u32(d.steps);
    u32(d.goal);
    for (uint16_t h : d.hours) u16(h);
    u8(d.full ? 1 : 0);
  }
  // The CRC of everything so far; the length, or 0 when it didn't fit.
  size_t finish() {
    if (n_ + 4 > cap_) return 0;
    u32(crc32(p_, n_));
    return n_;
  }

 private:
  uint8_t* p_;
  size_t cap_, n_ = 0;
};

class Reader {
 public:
  Reader(const uint8_t* in, size_t len) : p_(in), len_(len) {}
  bool ok() const { return ok_; }
  bool magic(const uint8_t (&m)[4]) {
    if (take(4) && memcmp(p_ + at_ - 4, m, 4) != 0) ok_ = false;
    return ok_;
  }
  // The current format or the one before it (`v1_`: days without `full`).
  bool magic(const uint8_t (&m)[4], const uint8_t (&v1)[4]) {
    if (!take(4)) return false;
    v1_ = memcmp(p_ + at_ - 4, v1, 4) == 0;
    if (!v1_ && memcmp(p_ + at_ - 4, m, 4) != 0) ok_ = false;
    return ok_;
  }
  uint8_t u8() { return take(1) ? p_[at_ - 1] : 0; }
  uint16_t u16() { return take(2) ? static_cast<uint16_t>(p_[at_ - 2] | p_[at_ - 1] << 8) : 0; }
  uint32_t u32() {
    if (!take(4)) return 0;
    const uint8_t* b = p_ + at_ - 4;
    return static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 |
           static_cast<uint32_t>(b[3]) << 24;
  }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  void day(StepDay& d) {
    d.day = i32();
    d.steps = u32();
    d.goal = u32();
    for (uint16_t& h : d.hours) h = u16();
    d.full = !v1_ && u8() == 1;
  }
  // Everything was read, and the CRC after it matches.
  bool finish() {
    size_t body = at_;
    uint32_t crc = u32();
    return ok_ && at_ == len_ && crc == crc32(p_, body);
  }

 private:
  bool take(size_t n) {
    if (!ok_ || at_ + n > len_) return ok_ = false;
    at_ += n;
    return true;
  }
  const uint8_t* p_;
  size_t len_, at_ = 0;
  bool ok_ = true;
  bool v1_ = false;
};

}  // namespace

bool StepLog::settle(const LocalNow& now, uint32_t goal) {
  if (!dated(now)) return false;
  const int32_t d = localDay(now.epoch, now.offsetS);
  bool closed = false;
  if (today_.day < 0) {
    today_.day = d;
  } else if (d > today_.day) {
    close();
    today_ = StepDay();
    today_.day = d;
    closed = true;
  } else if (d < today_.day) {
    today_.day = d;  // the clock went back a day or more: what the egg counted as today is today
  }
  today_.goal = goal;
  if (undated_) {
    today_.steps = addCapped(today_.steps, undated_, kMaxDaySteps);
    undated_ = 0;
  }
  return closed;
}

void StepLog::add(uint32_t steps, const LocalNow& now) {
  if (!steps) return;
  if (!dated(now) || today_.day < 0) {
    undated_ = addCapped(undated_, steps, kMaxDaySteps);
    return;
  }
  uint32_t before = today_.steps;
  today_.steps = addCapped(before, steps, kMaxDaySteps);
  uint16_t& hour = today_.hours[localHour(now)];
  hour = static_cast<uint16_t>(addCapped(hour, today_.steps - before, UINT16_MAX));
}

// Today's row joins the finished days: the upload queue, the week and the totals.
void StepLog::close() {
  const StepDay& d = today_;
  if (pendingCount_ == kPendingMax) {  // two months with no Wi-Fi: the oldest day goes
    memmove(&pending_[0], &pending_[1], (kPendingMax - 1) * sizeof(StepDay));
    pendingCount_--;
  }
  pending_[pendingCount_++] = d;

  Recent& r = recent_[slotFor(d.day)];
  if (r.day <= d.day) r = Recent{d.day, d.steps, d.goal};

  closedSteps_ += d.steps;
  closedDays_++;
  if (d.met()) closedMet_++;
  if (d.kept()) {
    streak_ = static_cast<uint16_t>((lastClosed_ == d.day - 1 ? streak_ : 0) + 1);
    best_ = std::max(best_, streak_);
  } else {
    streak_ = 0;
  }
  lastClosed_ = std::max(lastClosed_, d.day);
}

void StepLog::clear() {
  today_ = StepDay();
  undated_ = 0;
  clearLog();
}

void StepLog::clearLog() {
  pendingCount_ = 0;
  for (Recent& r : recent_) r = Recent();
  closedSteps_ = closedDays_ = closedMet_ = 0;
  streak_ = best_ = 0;
  lastClosed_ = -1;
}

bool StepLog::removePending(int32_t day) {
  for (size_t i = 0; i < pendingCount_; i++) {
    if (pending_[i].day != day) continue;
    memmove(&pending_[i], &pending_[i + 1], (pendingCount_ - i - 1) * sizeof(StepDay));
    pendingCount_--;
    return true;
  }
  return false;
}

StepDay StepLog::onDay(int32_t day) const {
  if (day == today_.day) return today_;
  StepDay out;
  const Recent& r = recent_[slotFor(day)];
  if (r.day == day) {
    out.day = day;
    out.steps = r.steps;
    out.goal = r.goal;
  }
  return out;
}

bool StepLog::markFull() {
  if (today_.day < 0 || today_.full) return false;
  today_.full = true;
  return true;
}

uint32_t StepLog::streak(int32_t today) const {
  uint32_t s = lastClosed_ == today - 1 ? streak_ : 0;
  if (today_.day == today && today_.kept()) s++;
  return s;
}

bool StepLog::adoptStreak(int32_t day, uint32_t days) {
  // Only up to yesterday, as the egg's today sees it: never a day it is still counting.
  if (day < 0 || today_.day < 0 || day != today_.day - 1) return false;
  const uint16_t n = static_cast<uint16_t>(std::min<uint32_t>(days, UINT16_MAX));
  const uint16_t mine = lastClosed_ == day ? streak_ : 0;
  if (n <= mine) return false;
  streak_ = n;
  lastClosed_ = std::max(lastClosed_, day);
  best_ = std::max(best_, streak_);
  return true;
}

uint32_t StepLog::bestStreak(int32_t today) const { return std::max<uint32_t>(best_, streak(today)); }

size_t StepLog::serializeToday(uint8_t* out, size_t cap) const {
  Writer w(out, cap);
  w.bytes(kTodayMagic, 4);
  w.day(today_);
  w.u32(undated_);
  return w.finish();
}

size_t StepLog::serializeLog(uint8_t* out, size_t cap) const {
  Writer w(out, cap);
  w.bytes(kLogMagic, 4);
  w.u16(static_cast<uint16_t>(pendingCount_));
  for (size_t i = 0; i < pendingCount_; i++) w.day(pending_[i]);
  for (const Recent& r : recent_) {
    w.i32(r.day);
    w.u32(r.steps);
    w.u32(r.goal);
  }
  w.u32(closedSteps_);
  w.u32(closedDays_);
  w.u32(closedMet_);
  w.u16(streak_);
  w.u16(best_);
  w.i32(lastClosed_);
  return w.finish();
}

bool StepLog::deserializeToday(const uint8_t* in, size_t len) {
  Reader r(in, len);
  StepDay d;
  uint32_t undated = 0;
  if (r.magic(kTodayMagic, kTodayMagicV1)) {
    r.day(d);
    undated = r.u32();
  }
  today_ = StepDay();
  undated_ = 0;
  if (!r.finish() || d.steps > kMaxDaySteps || undated > kMaxDaySteps) return false;
  if (d.day >= 0 && d.day > lastClosed_) today_ = d;
  undated_ = undated;
  return true;
}

bool StepLog::deserializeLog(const uint8_t* in, size_t len) {
  // Read in place (the log is too big for a copy on the loop's stack); today is loaded apart.
  Reader r(in, len);
  size_t n = r.magic(kLogMagic, kLogMagicV1) ? r.u16() : 0;
  bool ok = r.ok() && n <= kPendingMax;
  pendingCount_ = ok ? n : 0;
  for (size_t i = 0; i < pendingCount_; i++) {
    r.day(pending_[i]);
    if (pending_[i].steps > kMaxDaySteps || pending_[i].day < 0) ok = false;
  }
  for (Recent& d : recent_) {
    d.day = r.i32();
    d.steps = r.u32();
    d.goal = r.u32();
  }
  closedSteps_ = r.u32();
  closedDays_ = r.u32();
  closedMet_ = r.u32();
  streak_ = r.u16();
  best_ = r.u16();
  lastClosed_ = r.i32();
  if (ok && r.finish()) return true;
  clearLog();
  return false;
}

void formatDay(int32_t day, char out[kDayTextLen]) {
  CivilTime t = civilFromEpoch(static_cast<uint32_t>(std::max<int32_t>(day, 0)) * 86400u);
  snprintf(out, kDayTextLen, "%04d-%02u-%02u", t.year, t.month, t.day);
}

bool parseDay(const char* text, int32_t& day) {
  if (!text || strlen(text) != 10 || text[4] != '-' || text[7] != '-') return false;
  for (int i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (text[i] < '0' || text[i] > '9') return false;
  int year = (text[0] - '0') * 1000 + (text[1] - '0') * 100 + (text[2] - '0') * 10 + (text[3] - '0');
  unsigned month = static_cast<unsigned>((text[5] - '0') * 10 + (text[6] - '0'));
  unsigned dom = static_cast<unsigned>((text[8] - '0') * 10 + (text[9] - '0'));
  if (year < 1970 || month < 1 || month > 12 || dom < 1 || dom > 31) return false;
  int64_t d = daysFromCivil(year, month, dom);
  char check[kDayTextLen];
  formatDay(static_cast<int32_t>(d), check);
  if (strcmp(check, text) != 0) return false;  // 2026-02-30 and the like
  day = static_cast<int32_t>(d);
  return true;
}

}  // namespace luna
