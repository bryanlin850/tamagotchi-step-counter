// The care features: reminder times as the egg edits them,
// the care state it keeps in flash, and how settings and check-offs go up and come back.

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/care.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr uint16_t hm(int h, int m = 0) { return static_cast<uint16_t>(h * 60 + m); }

ReminderTimes times(std::initializer_list<uint16_t> list, bool on = true) {
  ReminderTimes t;
  std::vector<uint16_t> v(list);
  CHECK(t.assign(v.data(), v.size()));
  t.on = on;
  return t;
}

std::vector<uint16_t> list(const ReminderTimes& t) { return std::vector<uint16_t>(t.at, t.at + t.count); }

}  // namespace

// ---------------------------------------------------------------- times of day

TEST(hh_mm_reads_and_writes_the_contracts_times) {
  uint16_t m = 1;
  CHECK(parseHhMm("00:00", m) && m == 0);
  CHECK(parseHhMm("08:30", m) && m == 510);
  CHECK(parseHhMm("23:59", m) && m == 1439);
  for (const char* bad : {"24:00", "8:30", "08:60", "08-30", "08:30:00", "", "ab:cd"}) CHECK(!parseHhMm(bad, m));
  CHECK(!parseHhMm(nullptr, m));
  char out[kHhMmLen];
  formatHhMm(510, out);
  CHECK_EQ(std::string(out), std::string("08:30"));
  formatHhMm(0, out);
  CHECK_EQ(std::string(out), std::string("00:00"));
}

TEST(a_groups_times_are_kept_in_order_and_each_once) {
  ReminderTimes t;
  const uint16_t in[] = {hm(18), hm(8), hm(18), hm(12, 30)};
  CHECK(t.assign(in, 4));
  CHECK(list(t) == (std::vector<uint16_t>{hm(8), hm(12, 30), hm(18)}));
  const uint16_t late[] = {hm(8), 1440};
  CHECK(!t.assign(late, 2));
  CHECK_EQ(t.count, 3);  // as it was
  uint16_t many[13];
  for (int i = 0; i < 13; i++) many[i] = static_cast<uint16_t>(i * 60);
  CHECK(!t.assign(many, 13));
  CHECK(t.assign(many, 12));
  CHECK_EQ(t.count, 12);
  CHECK_EQ(t.find(hm(11)), 11);
  CHECK_EQ(t.find(hm(12)), -1);
}

TEST(minus_and_plus_move_a_time_half_an_hour_round_the_clock_past_the_others) {
  ReminderTimes t = times({hm(8), hm(8, 30), hm(18)});
  CHECK_EQ(t.step(0, -1), 0);
  CHECK(list(t) == (std::vector<uint16_t>{hm(7, 30), hm(8, 30), hm(18)}));
  CHECK_EQ(t.step(0, 1), 0);  // 8:00
  CHECK_EQ(t.step(0, 1), 1);  // 8:30 is taken: on to 9:00, after it
  CHECK(list(t) == (std::vector<uint16_t>{hm(8, 30), hm(9), hm(18)}));
  ReminderTimes night = times({hm(23, 30)});
  CHECK_EQ(night.step(0, 1), 0);
  CHECK_EQ(night.at[0], 0);  // midnight
  CHECK_EQ(night.step(0, -1), 0);
  CHECK_EQ(night.at[0], hm(23, 30));
  CHECK_EQ(night.step(1, 1), -1);
  // A walk time on a quarter hour keeps its quarter.
  ReminderTimes walk = times({hm(11, 15)});
  walk.step(0, 1);
  CHECK_EQ(walk.at[0], hm(11, 45));
}

TEST(add_a_time_puts_it_an_hour_after_the_last) {
  ReminderTimes t;
  CHECK_EQ(t.add(hm(8)), 0);
  CHECK_EQ(t.at[0], hm(8));
  CHECK_EQ(t.add(hm(8)), 1);
  CHECK_EQ(t.at[1], hm(9));
  ReminderTimes late = times({hm(23, 30)});
  CHECK_EQ(late.add(hm(8)), 0);  // 00:30, first in the day
  CHECK(list(late) == (std::vector<uint16_t>{hm(0, 30), hm(23, 30)}));
  // An hour after the last is taken (the list wraps): the next free half hour.
  ReminderTimes wrap = times({hm(0, 30), hm(1), hm(23, 30)});
  CHECK(wrap.add(hm(8)) >= 0);
  CHECK(wrap.find(hm(1, 30)) >= 0);
  ReminderTimes full;
  for (int i = 0; i < ReminderTimes::kMax; i++) CHECK(full.add(hm(6)) >= 0);
  CHECK_EQ(full.add(hm(6)), -1);
  CHECK_EQ(full.count, ReminderTimes::kMax);
  full.remove(0);
  full.remove(99);
  CHECK_EQ(full.count, ReminderTimes::kMax - 1);
  CHECK_EQ(full.at[0], hm(7));
}

// ---------------------------------------------------------------- the egg's care state

TEST(a_new_egg_has_the_backends_defaults) {
  CareState c;
  CHECK(c.group(Remind::Walk) == times({hm(11), hm(19), hm(22)}, true));
  CHECK(c.group(Remind::Food) == times({hm(8), hm(18)}, false));
  CHECK(c.group(Remind::Litter) == times({hm(20)}, false));
  CHECK(!c.pending(false));
  CHECK(!c.pending(true));
}

TEST(what_is_pending_follows_the_pet) {
  CareState c;
  c.changed(Remind::Litter, 100);
  CHECK(!c.pending(false));  // a dog sends no litter group
  CHECK(c.pending(true));
  c.taken(Remind::Litter);
  c.changed(Remind::Walk, 100);
  CHECK(c.pending(false));
  CHECK(!c.pending(true));  // nor a cat a walk group
  c.taken(Remind::Walk);
  c.goalChanged(5);
  CHECK(!c.pending(false));
  CHECK(c.pending(true));
  c.goalTaken();
  c.checkOff(CareKind::Food, 1000, true);
  CHECK(c.pending(false) && c.pending(true));
}

TEST(check_offs_wait_in_order_and_the_newest_twenty_stay) {
  CareState c;
  for (uint32_t i = 0; i < CareState::kMaxOutbox + 3; i++) c.checkOff(CareKind::Food, 1000 + i, true);
  CHECK_EQ(c.outboxSize(), CareState::kMaxOutbox);
  CHECK_EQ(c.outbox(0).at, 1003u);
  CHECK_EQ(c.lastCare(CareKind::Food), 1000u + CareState::kMaxOutbox + 2);
  CHECK_EQ(c.lastCare(CareKind::Litter), 0u);
  CHECK(c.remove(CheckOff{CareKind::Food, false, 1005}));
  CHECK(!c.remove(CheckOff{CareKind::Food, false, 1005}));
  CHECK(!c.remove(CheckOff{CareKind::Litter, false, 1006}));
  c.dropOutbox(3);
  CHECK_EQ(c.outbox(0).at, 1007u);
}

TEST(a_check_off_on_an_unset_clock_moves_onto_real_time) {
  CareState c;
  c.checkOff(CareKind::Litter, 500, false);
  c.checkOff(CareKind::Food, 1793000000, true);
  CHECK(c.hasUndated());
  CHECK_EQ(c.lastCare(CareKind::Litter), 0u);  // not known when
  CHECK_EQ(c.rebase(1793000000 - 1000), 1u);
  CHECK(!c.hasUndated());
  CHECK_EQ(c.outbox(0).at, 1793000000u - 500);
  CHECK(!c.outbox(0).undated);
  CHECK_EQ(c.lastCare(CareKind::Litter), 1793000000u - 500);
  CHECK_EQ(c.outbox(1).at, 1793000000u);  // a dated one stays put
}

TEST(the_latest_check_off_heard_only_moves_forward) {
  CareState c;
  CHECK(c.heardCare(CareKind::Food, 2000));
  CHECK(!c.heardCare(CareKind::Food, 2000));
  CHECK(!c.heardCare(CareKind::Food, 1500));
  CHECK_EQ(c.lastCare(CareKind::Food), 2000u);
}

TEST(care_survives_flash_and_a_bad_blob_changes_nothing) {
  CareState c;
  c.edit(Remind::Food) = times({hm(7), hm(12, 30), hm(19)}, true);
  c.changed(Remind::Food, 1793000000);
  c.goalChanged(1793000100);
  c.checkOff(CareKind::Litter, 1793000200, true);
  c.checkOff(CareKind::Food, 300, false);
  c.heardCare(CareKind::Food, 1792000000);
  uint8_t blob[CareState::kBlobBytes];
  CHECK_EQ(c.serialize(blob, sizeof(blob)), CareState::kBlobBytes);
  CHECK_EQ(c.serialize(blob, sizeof(blob) - 1), 0u);
  CareState back;
  CHECK(back.deserialize(blob, sizeof(blob)));
  CHECK(back.group(Remind::Food) == c.group(Remind::Food));
  CHECK(back.group(Remind::Walk) == c.group(Remind::Walk));
  CHECK(back.isChanged(Remind::Food));
  CHECK_EQ(back.changedAt(Remind::Food), 1793000000u);
  CHECK(!back.isChanged(Remind::Walk));
  CHECK(back.isGoalChanged());
  CHECK_EQ(back.goalChangedAt(), 1793000100u);
  CHECK_EQ(back.outboxSize(), 2u);
  CHECK(back.outbox(0).kind == CareKind::Litter);
  CHECK(back.outbox(1).undated);
  CHECK_EQ(back.lastCare(CareKind::Food), 1792000000u);
  CHECK_EQ(back.lastCare(CareKind::Litter), 1793000200u);

  CareState kept;
  CHECK(!kept.deserialize(blob, sizeof(blob) - 1));
  uint8_t bad[CareState::kBlobBytes];
  memcpy(bad, blob, sizeof(bad));
  bad[3] = 99;  // another format
  CHECK(!kept.deserialize(bad, sizeof(bad)));
  memcpy(bad, blob, sizeof(bad));
  bad[5] = 13;  // the walk group's count, past 12
  CHECK(!kept.deserialize(bad, sizeof(bad)));
  CHECK(kept.group(Remind::Walk) == CareState().group(Remind::Walk));
  CHECK_EQ(kept.outboxSize(), 0u);
}

// ---------------------------------------------------------------- the request and the reply





// ---------------------------------------------------------------- a sync

namespace {

const char* const kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";


const char* const kAllGroups = R"("reminders":true,"reminder_times":["11:00","19:00","22:00"],)"
                               R"("food_reminders":true,"food_times":["07:00","18:00"],)"
                               R"("litter_reminders":false,"litter_times":["20:00"])";

}  // namespace










