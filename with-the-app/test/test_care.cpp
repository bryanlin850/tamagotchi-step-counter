// The care features (docs/v1-sync-contract.md, section 9): reminder times as the egg edits them,
// the care state it keeps in flash, and how settings and check-offs go up and come back.
#include <ArduinoJson.h>

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/care.h"
#include "../catwalk_egg/src/core/ingest.h"
#include "../catwalk_egg/src/core/sync.h"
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

TEST(settings_and_check_offs_go_out_as_the_contract_spells_them) {
  IngestRequest req{"cattama-4b8c", "1.0.0", 72, nullptr, 0};
  ReminderTimes food = times({hm(8), hm(18, 30)}, true), litter = times({hm(20)}, false);
  req.groups[static_cast<int>(Remind::Food)] = &food;
  req.groupAt[static_cast<int>(Remind::Food)] = 1794297600;  // 2026-11-10T08:00:00Z
  req.groups[static_cast<int>(Remind::Litter)] = &litter;
  req.sendGoal = true;
  req.goal = 12000;
  CheckOff fed{CareKind::Food, false, 1794297480};
  const CheckOff* care[] = {&fed};
  req.care = care;
  req.careCount = 1;
  std::string body;
  buildIngestBody(req, body);
  JsonDocument d;
  CHECK(deserializeJson(d, body) == DeserializationError::Ok);
  JsonObject s = d["settings"];
  CHECK(!s["walk"].is<JsonObject>());
  CHECK_EQ(s["food"]["on"].as<bool>(), true);
  CHECK_EQ(s["food"]["times"].size(), 2u);
  CHECK_EQ(std::string(s["food"]["times"][1].as<const char*>()), std::string("18:30"));
  CHECK_EQ(std::string(s["food"]["at"].as<const char*>()), std::string("2026-11-10T08:00:00Z"));
  CHECK_EQ(s["litter"]["on"].as<bool>(), false);
  CHECK(s["litter"].as<JsonObject>()["at"].isNull());
  CHECK(body.find(R"("litter":{"on":false,"times":["20:00"],"at":null})") != std::string::npos);
  CHECK_EQ(s["step_goal"]["value"].as<int>(), 12000);
  CHECK(body.find(R"("step_goal":{"value":12000,"at":null})") != std::string::npos);
  CHECK_EQ(d["care"].size(), 1u);
  CHECK_EQ(std::string(d["care"][0]["kind"].as<const char*>()), std::string("food"));
  CHECK_EQ(std::string(d["care"][0]["at"].as<const char*>()), std::string("2026-11-10T07:58:00Z"));

  // Nothing to send: neither part.
  IngestRequest plain{"cattama-4b8c", "1.0.0", 72, nullptr, 0};
  buildIngestBody(plain, body);
  CHECK(body.find("settings") == std::string::npos);
  CHECK(body.find("care") == std::string::npos);
}

TEST(the_reply_brings_every_group_and_the_latest_check_offs) {
  IngestResponse r;
  CHECK(parseIngestResponse(
      R"({"accepted":[],"config":{"reminders":true,"reminder_times":["11:00","19:00","22:00"],)"
      R"("food_reminders":true,"food_times":["08:00","18:30"],"litter_reminders":false,"litter_times":["20:00"]},)"
      R"("care":{"food":1794318000,"litter":null},"rejected_settings":[{"group":"walk","reason":"x"}],)"
      R"("rejected_care":[]})",
      r));
  CHECK(r.hasGroup[0] && r.hasGroup[1] && r.hasGroup[2]);
  CHECK(r.group[0] == times({hm(11), hm(19), hm(22)}, true));
  CHECK(r.group[1] == times({hm(8), hm(18, 30)}, true));
  CHECK(r.group[2] == times({hm(20)}, false));
  CHECK(r.hasCare[0]);
  CHECK_EQ(r.care[0], 1794318000u);
  CHECK(!r.hasCare[1]);
  CHECK_EQ(r.rejectedSettings, 1u);
  CHECK_EQ(r.rejectedCare, 0u);
  CHECK(r.careAnswered);
  CHECK(r.refusals == (std::vector<std::string>{"walk: x"}));
}

TEST(what_the_backend_refused_is_counted_and_kept_for_the_log) {
  IngestResponse r;
  std::string care;
  for (int i = 0; i < 8; i++)
    care += std::string(i ? "," : "") + R"({"kind":"litter","at":)" + std::to_string(1794318000 + i) +
            R"(,"reason":"a dog has no litter box"})";
  CHECK(parseIngestResponse(R"({"accepted":[],"rejected_settings":[{"group":"step_goal"}],"rejected_care":[)" + care + "]}", r));
  CHECK_EQ(r.rejectedSettings, 1u);
  CHECK_EQ(r.rejectedCare, 8u);
  CHECK_EQ(r.refusals.size(), IngestResponse::kRefusalsKept);  // the count is whole, the reasons capped
  CHECK_EQ(r.refusals[0], std::string("step_goal: no reason given"));
  CHECK_EQ(r.refusals[1], std::string("litter 1794318000: a dog has no litter box"));
  CHECK(r.careAnswered);
  IngestResponse old;
  CHECK(parseIngestResponse(R"({"accepted":[],"config":{"stride_m":0.7}})", old));
  CHECK(!old.careAnswered);  // a backend from before section 9 never read the check-offs
  CHECK(old.refusals.empty());
}

TEST(a_group_with_a_bad_time_or_from_an_older_backend_is_left_out) {
  IngestResponse r;
  CHECK(parseIngestResponse(
      R"({"accepted":[],"config":{"food_reminders":true,"food_times":["8:00"],"litter_reminders":true,)"
      R"("reminders":true,"reminder_times":["11:00"]}})",
      r));
  CHECK(!r.hasGroup[1]);  // a time the egg can't read
  CHECK(!r.hasGroup[2]);  // no times at all
  CHECK(r.hasGroup[0]);
  IngestResponse old;
  CHECK(parseIngestResponse(R"({"accepted":[],"config":{"stride_m":0.7}})", old));
  CHECK(!old.hasGroup[0] && !old.hasGroup[1] && !old.hasGroup[2]);
  CHECK(!old.hasCare[0] && !old.hasCare[1]);
}

// ---------------------------------------------------------------- a sync

namespace {

const char* const kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

struct CareRig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Network net{t};
  WalkQueue queue;
  DeviceConfig config;
  NetworkList networks;
  CareState care;
  SyncContext ctx{"cattama-4b8c", "0.1.0", kToken, 72};

  explicit CareRig(Pet pet = Pet::Cat) {
    net.ntpEpoch = t.epoch;
    networks.add("Home", "password1");
    config.pet = pet;
    ctx.care = &care;
  }
  SyncResult run() { return runSync(net, clock, queue, config, networks, ctx); }
  void reply(const std::string& config, const std::string& extra = "") {
    net.replies.push_back({200, R"({"accepted":[],"config":{)" + config + "}" + extra + "}", 300});
  }
  JsonDocument sent(size_t i = 0) {
    JsonDocument d;
    deserializeJson(d, net.bodies.at(i));
    return d;
  }
};

const char* const kAllGroups = R"("reminders":true,"reminder_times":["11:00","19:00","22:00"],)"
                               R"("food_reminders":true,"food_times":["07:00","18:00"],)"
                               R"("litter_reminders":false,"litter_times":["20:00"])";

}  // namespace

TEST(a_group_changed_on_the_egg_goes_up_and_comes_back_as_the_winner) {
  CareRig r;
  r.care.edit(Remind::Food) = times({hm(7), hm(18)}, true);
  r.care.changed(Remind::Food, r.t.epoch - 60);
  r.reply(kAllGroups);
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  JsonDocument d = r.sent();
  CHECK_EQ(d["settings"]["food"]["times"].size(), 2u);
  CHECK(!d["settings"]["walk"].is<JsonObject>());    // unchanged
  CHECK(!d["settings"]["litter"].is<JsonObject>());  // unchanged
  CHECK(s.careChanged);
  CHECK_EQ(s.settingsSent, 1u);
  CHECK(!r.care.isChanged(Remind::Food));
  CHECK(r.care.group(Remind::Food) == times({hm(7), hm(18)}, true));
  // Next time nothing goes up.
  r.reply(kAllGroups);
  s = r.run();
  CHECK(!r.sent(1)["settings"].is<JsonObject>());
  CHECK(!s.careChanged);
}

TEST(the_apps_change_comes_down_to_a_group_the_egg_left_alone) {
  CareRig r;
  r.reply(R"("food_reminders":true,"food_times":["09:30"],"litter_reminders":true,"litter_times":["21:00","06:00"])");
  SyncResult s = r.run();
  CHECK(s.careChanged);
  CHECK(r.care.group(Remind::Food) == times({hm(9, 30)}, true));
  CHECK(r.care.group(Remind::Litter) == times({hm(6), hm(21)}, true));
  CHECK(r.care.group(Remind::Walk) == CareState().group(Remind::Walk));  // not in the reply: as it was
}

TEST(an_older_backend_leaves_the_eggs_changes_waiting) {
  CareRig r;
  r.care.edit(Remind::Litter).on = true;
  r.care.changed(Remind::Litter, r.t.epoch);
  r.care.goalChanged(r.t.epoch);
  r.config.stepGoal = 15000;
  r.care.checkOff(CareKind::Food, r.t.epoch - 60, true);
  r.reply(R"("step_goal":10000)");
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(r.sent()["care"].size(), 1u);
  CHECK_EQ(r.care.outboxSize(), 1u);  // it ignored the check-off: it goes up again next time
  CHECK_EQ(s.careSent, 0u);
  CHECK(r.care.isChanged(Remind::Litter));
  CHECK(r.care.isGoalChanged());
  CHECK_EQ(r.config.stepGoal, 15000u);  // the egg's, still to go up
  CHECK(r.care.group(Remind::Litter).on);
}

TEST(the_goal_changed_on_the_egg_goes_up_and_the_reply_has_the_winner) {
  CareRig r;
  r.config.stepGoal = 15000;
  r.care.goalChanged(r.t.epoch - 30);
  r.reply(std::string(R"("step_goal":15000,)") + kAllGroups);
  SyncResult s = r.run();
  JsonDocument d = r.sent();
  CHECK_EQ(d["settings"]["step_goal"]["value"].as<int>(), 15000);
  CHECK(d["settings"]["step_goal"]["at"].is<const char*>());
  CHECK(!r.care.isGoalChanged());
  CHECK_EQ(s.settingsSent, 1u);
  // The app's later change wins: the reply says so and the egg takes it.
  r.config.stepGoal = 20000;
  r.care.goalChanged(r.t.epoch - 3600);
  r.reply(std::string(R"("step_goal":12000,)") + kAllGroups);
  r.run();
  CHECK_EQ(r.config.stepGoal, 12000u);
  CHECK(!r.care.isGoalChanged());
}

TEST(a_dog_sends_no_litter_group_nor_goal_and_a_cat_no_walk_group) {
  CareRig dog(Pet::Dog);
  dog.care.changed(Remind::Litter, 1);
  dog.care.changed(Remind::Walk, 1);
  dog.care.goalChanged(1);
  dog.care.checkOff(CareKind::Litter, dog.t.epoch, true);
  dog.reply(kAllGroups);
  dog.run();
  JsonDocument d = dog.sent();
  CHECK(d["settings"]["walk"].is<JsonObject>());
  CHECK(!d["settings"]["litter"].is<JsonObject>());
  CHECK(!d["settings"]["step_goal"].is<JsonObject>());
  CHECK(!d["care"].is<JsonArray>());
  CHECK(dog.care.isChanged(Remind::Litter));  // never sent: stays as it is

  CareRig cat;
  cat.care.changed(Remind::Walk, 1);
  cat.reply(kAllGroups);
  cat.run();
  CHECK(!cat.sent()["settings"].is<JsonObject>());
}

TEST(check_offs_go_up_once_and_leave_on_a_200) {
  CareRig r;
  r.care.checkOff(CareKind::Food, r.t.epoch - 120, true);
  r.care.checkOff(CareKind::Litter, r.t.epoch - 60, true);
  r.reply(kAllGroups, R"(,"care":{"food":)" + std::to_string(r.t.epoch - 120) + R"(,"litter":null},"rejected_care":[])");
  SyncResult s = r.run();
  JsonDocument d = r.sent();
  CHECK_EQ(d["care"].size(), 2u);
  CHECK_EQ(std::string(d["care"][1]["kind"].as<const char*>()), std::string("litter"));
  CHECK_EQ(s.careSent, 2u);
  CHECK_EQ(r.care.outboxSize(), 0u);
  CHECK(s.refusals.empty());
  CHECK(!r.care.pending(true));
  // A failed sync keeps them.
  r.care.checkOff(CareKind::Food, r.t.epoch, true);
  r.net.replies.push_back({500, "{}", 300});
  r.run();
  CHECK_EQ(r.care.outboxSize(), 1u);
}

TEST(a_refused_check_off_leaves_and_says_why_in_the_result) {
  CareRig r;
  r.care.checkOff(CareKind::Food, r.t.epoch - 60, true);
  r.reply(kAllGroups, R"(,"rejected_care":[{"kind":"food","at":"2026-11-11T05:00:00Z","reason":"too old"}])");
  SyncResult s = r.run();
  CHECK_EQ(s.careRejected, 1u);
  CHECK(s.refusals == (std::vector<std::string>{"food 2026-11-11T05:00:00Z: too old"}));
  CHECK_EQ(r.care.outboxSize(), 0u);  // refused for good: it doesn't go up again
}

TEST(the_apps_check_off_is_heard) {
  CareRig r;
  r.reply(kAllGroups, R"(,"care":{"food":1793001000,"litter":1792000000})");
  SyncResult s = r.run();
  CHECK(s.careChanged);
  CHECK_EQ(r.care.lastCare(CareKind::Food), 1793001000u);
  CHECK_EQ(r.care.lastCare(CareKind::Litter), 1792000000u);
}

TEST(a_check_off_from_an_unset_clock_goes_up_once_real_time_comes) {
  CareRig r;
  r.clock.isValid = false;
  r.care.checkOff(CareKind::Food, r.clock.nowUtc() - 600, false);  // ten minutes ago, by the chip
  r.net.ntpEpoch = r.t.epoch + 86400;                                 // the chip was a day slow
  r.reply(kAllGroups, R"(,"rejected_care":[])");
  SyncResult s = r.run();
  CHECK(s.clockSet);
  CHECK(s.careChanged);
  JsonDocument d = r.sent();
  CHECK_EQ(d["care"].size(), 1u);
  CHECK_EQ(r.care.outboxSize(), 0u);
}

TEST(a_sync_without_care_leaves_the_care_alone) {
  CareRig r;
  r.ctx.care = nullptr;
  r.care.checkOff(CareKind::Food, r.t.epoch, true);
  r.care.changed(Remind::Food, r.t.epoch);
  r.reply(kAllGroups);
  SyncResult s = r.run();
  CHECK(!s.careChanged);
  CHECK(r.sent()["care"].isNull());
  CHECK_EQ(r.care.outboxSize(), 1u);
}
