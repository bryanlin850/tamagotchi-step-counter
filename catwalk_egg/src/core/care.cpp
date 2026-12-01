#include "care.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

namespace luna {

namespace {

constexpr uint8_t kMagic[4] = {'L', 'C', 'S', 1};  // last byte is the format version

void putU16(uint8_t* p, uint16_t v) {
  p[0] = v & 0xFF;
  p[1] = v >> 8;
}
void putU32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 0xFF;
}
uint16_t getU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t wrap(int minutes) { return static_cast<uint16_t>(((minutes % kMinutesPerDay) + kMinutesPerDay) % kMinutesPerDay); }

}  // namespace

const char* remindName(Remind r) {
  switch (r) {
    case Remind::Walk: return "walk";
    case Remind::Food: return "food";
    case Remind::Litter: return "litter";
  }
  return "?";
}

const char* careKindName(CareKind k) { return k == CareKind::Food ? "food" : "litter"; }

bool parseHhMm(const char* text, uint16_t& minutes) {
  if (!text || strlen(text) != 5 || text[2] != ':') return false;
  for (int i : {0, 1, 3, 4})
    if (text[i] < '0' || text[i] > '9') return false;
  int h = (text[0] - '0') * 10 + (text[1] - '0'), m = (text[3] - '0') * 10 + (text[4] - '0');
  if (h > 23 || m > 59) return false;
  minutes = static_cast<uint16_t>(h * 60 + m);
  return true;
}

void formatHhMm(uint16_t minutes, char out[kHhMmLen]) {
  minutes %= kMinutesPerDay;
  snprintf(out, kHhMmLen, "%02u:%02u", static_cast<unsigned>(minutes / 60), static_cast<unsigned>(minutes % 60));
}

// ---------------------------------------------------------------- one group's times

bool ReminderTimes::assign(const uint16_t* minutes, size_t n) {
  uint16_t sorted[kMax];
  uint8_t k = 0;
  for (size_t i = 0; i < n; i++) {
    if (minutes[i] >= kMinutesPerDay) return false;
    if (std::find(sorted, sorted + k, minutes[i]) != sorted + k) continue;
    if (k == kMax) return false;
    sorted[k++] = minutes[i];
  }
  std::sort(sorted, sorted + k);
  memcpy(at, sorted, k * sizeof(uint16_t));
  count = k;
  return true;
}

int ReminderTimes::find(uint16_t minutes) const {
  for (int i = 0; i < count; i++)
    if (at[i] == minutes) return i;
  return -1;
}

int ReminderTimes::step(int i, int dir) {
  if (i < 0 || i >= count) return -1;
  uint16_t m = at[i];
  do m = wrap(m + (dir < 0 ? -1 : 1) * static_cast<int>(kStepMin));
  while (find(m) >= 0 && m != at[i]);
  if (m == at[i]) return i;  // every half hour on its offset is taken
  uint16_t rest[kMax];
  int n = 0;
  for (int j = 0; j < count; j++)
    if (j != i) rest[n++] = at[j];
  rest[n++] = m;
  assign(rest, n);
  return find(m);
}

int ReminderTimes::add(uint16_t first) {
  if (count >= kMax) return -1;
  uint16_t m = count ? wrap(at[count - 1] + kAddGapMin) : wrap(first);
  for (int tries = 0; find(m) >= 0 && tries < kMinutesPerDay / kStepMin; tries++) m = wrap(m + kStepMin);
  if (find(m) >= 0) return -1;
  uint16_t all[kMax];
  memcpy(all, at, count * sizeof(uint16_t));
  all[count] = m;
  assign(all, count + 1);
  return find(m);
}

void ReminderTimes::remove(int i) {
  if (i < 0 || i >= count) return;
  memmove(at + i, at + i + 1, (count - i - 1) * sizeof(uint16_t));
  count--;
}

bool ReminderTimes::operator==(const ReminderTimes& o) const {
  return on == o.on && count == o.count && memcmp(at, o.at, count * sizeof(uint16_t)) == 0;
}

// ---------------------------------------------------------------- the egg's care

CareState::CareState() {
  static const uint16_t walk[] = {11 * 60, 19 * 60, 22 * 60}, food[] = {8 * 60, 18 * 60}, litter[] = {20 * 60};
  edit(Remind::Walk).assign(walk, 3);
  edit(Remind::Walk).on = true;
  edit(Remind::Food).assign(food, 2);
  edit(Remind::Litter).assign(litter, 1);
}

void CareState::changed(Remind r, uint32_t epoch) {
  changed_[static_cast<int>(r)] = true;
  changedAt_[static_cast<int>(r)] = epoch;
}

void CareState::goalChanged(uint32_t epoch) {
  goalChanged_ = true;
  goalChangedAt_ = epoch;
}

bool CareState::apply(Remind r, const ReminderTimes& t) {
  ReminderTimes& g = edit(r);
  if (g == t) return false;
  g = t;
  return true;
}

void CareState::checkOff(CareKind k, uint32_t epoch, bool valid) {
  if (outboxCount_ == kMaxOutbox) dropOutbox(1);  // the oldest goes
  outbox_[outboxCount_++] = CheckOff{k, !valid, epoch};
  if (valid) lastCare_[static_cast<int>(k)] = std::max(lastCare_[static_cast<int>(k)], epoch);
}

void CareState::dropOutbox(size_t n) {
  n = std::min(n, outboxCount_);
  memmove(outbox_, outbox_ + n, (outboxCount_ - n) * sizeof(CheckOff));
  outboxCount_ -= n;
}

bool CareState::remove(const CheckOff& c) {
  for (size_t i = 0; i < outboxCount_; i++) {
    const CheckOff& o = outbox_[i];
    if (o.kind != c.kind || o.undated != c.undated || o.at != c.at) continue;
    memmove(outbox_ + i, outbox_ + i + 1, (outboxCount_ - i - 1) * sizeof(CheckOff));
    outboxCount_--;
    return true;
  }
  return false;
}

size_t CareState::rebase(int64_t delta) {
  size_t n = 0;
  for (size_t i = 0; i < outboxCount_; i++) {
    CheckOff& c = outbox_[i];
    if (!c.undated) continue;
    int64_t at = static_cast<int64_t>(c.at) + delta;
    c.at = at < 0 ? 0 : at > static_cast<int64_t>(UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(at);
    c.undated = false;
    lastCare_[static_cast<int>(c.kind)] = std::max(lastCare_[static_cast<int>(c.kind)], c.at);
    n++;
  }
  return n;
}

bool CareState::hasUndated() const {
  for (size_t i = 0; i < outboxCount_; i++)
    if (outbox_[i].undated) return true;
  return false;
}

bool CareState::heardCare(CareKind k, uint32_t epoch) {
  uint32_t& last = lastCare_[static_cast<int>(k)];
  if (epoch <= last) return false;
  last = epoch;
  return true;
}

bool CareState::pending(bool cat) const {
  if (outboxCount_) return true;
  if (isChanged(Remind::Food)) return true;
  if (cat) return isChanged(Remind::Litter) || goalChanged_;
  return isChanged(Remind::Walk);
}

size_t CareState::serialize(uint8_t* out, size_t cap) const {
  if (cap < kBlobBytes) return 0;
  memset(out, 0, kBlobBytes);
  uint8_t* p = out;
  memcpy(p, kMagic, 4);
  p += 4;
  for (int g = 0; g < kRemindGroups; g++) {
    const ReminderTimes& t = groups_[g];
    *p++ = t.on;
    *p++ = t.count;
    for (int i = 0; i < ReminderTimes::kMax; i++, p += 2) putU16(p, i < t.count ? t.at[i] : 0);
    *p++ = changed_[g];
    putU32(p, changedAt_[g]);
    p += 4;
  }
  *p++ = goalChanged_;
  putU32(p, goalChangedAt_);
  p += 4;
  for (int k = 0; k < kCareKinds; k++, p += 4) putU32(p, lastCare_[k]);
  *p++ = static_cast<uint8_t>(outboxCount_);
  for (size_t i = 0; i < kMaxOutbox; i++, p += 6) {
    if (i >= outboxCount_) continue;
    p[0] = static_cast<uint8_t>(outbox_[i].kind);
    p[1] = outbox_[i].undated;
    putU32(p + 2, outbox_[i].at);
  }
  return kBlobBytes;
}

bool CareState::deserialize(const uint8_t* in, size_t len) {
  if (len != kBlobBytes || memcmp(in, kMagic, 4) != 0) return false;
  CareState s;
  const uint8_t* p = in + 4;
  for (int g = 0; g < kRemindGroups; g++) {
    bool on = *p++ != 0;
    uint8_t count = *p++;
    uint16_t times[ReminderTimes::kMax];
    for (int i = 0; i < ReminderTimes::kMax; i++, p += 2) times[i] = getU16(p);
    if (count > ReminderTimes::kMax || !s.groups_[g].assign(times, count) || s.groups_[g].count != count) return false;
    s.groups_[g].on = on;
    s.changed_[g] = *p++ != 0;
    s.changedAt_[g] = getU32(p);
    p += 4;
  }
  s.goalChanged_ = *p++ != 0;
  s.goalChangedAt_ = getU32(p);
  p += 4;
  for (int k = 0; k < kCareKinds; k++, p += 4) s.lastCare_[k] = getU32(p);
  s.outboxCount_ = *p++;
  if (s.outboxCount_ > kMaxOutbox) return false;
  for (size_t i = 0; i < kMaxOutbox; i++, p += 6) {
    if (i >= s.outboxCount_) continue;
    if (p[0] >= kCareKinds) return false;
    s.outbox_[i] = CheckOff{static_cast<CareKind>(p[0]), p[1] != 0, getU32(p + 2)};
  }
  *this = s;
  return true;
}

}  // namespace luna
