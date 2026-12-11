// ingest.h
// The upload contract with the backend's /ingest function (supabase/README.md, and the V1 fields
// in docs/v1-sync-contract.md, section 2):
//   request  {"device_id", "firmware", "battery_pct"?, "walks": [{walk_id, started_at, ended_at,
//             duration_s, steps, distance_m}], "networks_rev", "wifi"?: {ssid, rssi}, "units"}
//   response {"accepted": [walk_id], "rejected": [{walk_id, reason}],
//             "config": {stride_m, tz, tz_posix?, name, walk_interval_h}, "server_epoch",
//             "paired", "networks_rev", "networks"?: [{ssid, password}], "firmware"?: {...}}
//
// Updates over Wi-Fi (ota.h; docs/v1-sync-contract.md, section 10): every request says "ota":
// {"build", "variant", "slot", "install"?, "failed"?: {"build", "error"}}, and a reply with an update
// for the egg has "firmware": {"version", "build", "size", "sha256", "notes"?, "url"?}; "url", the
// download link, only comes when the request said "install": true. No "firmware": nothing to offer.
//
// A cat egg also sends its day log (docs/v1-sync-contract.md, section 7): "days": [{day, steps,
// goal, hours}], and gets "accepted_days" and "rejected_days" back, which only come when the
// request had "days". Every egg gets "pet" and "step_goal" in config. A dog's body is as before.
//
// The first request of a sync the egg shows on its screen also says "on_screen": true, and the
// backend tells the phone the sync worked (docs/v1-sync-contract.md, section 8).
//
// Care (docs/v1-sync-contract.md, section 9): "settings" has the reminder groups changed on the egg
// ({"walk"|"food"|"litter": {"on", "times": ["HH:MM"], "at"}}, and a cat's "step_goal": {"value",
// "at"}) and "care" the FEED and CLEAN LITTER check-offs ([{"kind", "at"}]); each only when there is
// some. Every reply's config has the groups ("reminders", "reminder_times", "food_reminders",
// "food_times", "litter_reminders", "litter_times") and "care" the latest check-off of each kind
// ({"food", "litter"}, epoch seconds or null). A backend from before section 9 sends neither.
//
// A hatched cat (cat_pack.h, section 11): every request from firmware that has them says "cat_art",
// the sha256 of the pack the egg holds ("" for none), and the reply's "cat_art" is the pack it should
// hold, {"sha256", "size", "url"?}, or null for none.
//
// Finds (section 9) go up with the first request of a sync: "finds": [{item, at, walk_id or
// goal_pct}]. A 200 takes them all, stored or refused for good.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "care.h"
#include "device_config.h"
#include "networks.h"
#include "ota.h"
#include "step_log.h"
#include "walk.h"

namespace luna {

// The backend takes up to 100 per request; smaller batches keep each TLS request short.
constexpr size_t kWalksPerRequest = 20;
constexpr size_t kDaysPerRequest = 20;  // the backend takes up to 100

struct IngestRequest {
  const char* deviceId;
  const char* firmware;
  int batteryPct;  // -1 = leave it out
  const Walk* const* walks;
  size_t walkCount;
  uint32_t networksRev = 0;  // always sent: it is what marks V1 firmware
  const char* wifiSsid = nullptr;  // the network this sync went through; nullptr = leave "wifi" out
  int wifiRssi = 0;
  bool miles = true;  // "units": the egg's own setting
  bool onScreen = false;  // "on_screen": true goes out only when set
  // A cat's day rows; "days" goes out (even empty) only with sendDays.
  bool sendDays = false;
  const StepDay* const* days = nullptr;
  size_t dayCount = 0;
  // Care: the groups to send (nullptr = not this one), with when each changed (0 = null), the goal,
  // and the check-offs.
  const ReminderTimes* groups[kRemindGroups] = {};
  uint32_t groupAt[kRemindGroups] = {};
  bool sendGoal = false;
  uint32_t goal = 0;
  uint32_t goalAt = 0;
  const CheckOff* const* care = nullptr;
  size_t careCount = 0;
  // "finds" (section 9) as JSON text, from findsJson() in finds.h; empty = leave it out.
  std::string finds{};
  // "toys" (section 9): a cat's toys used and traded, from toysJson() in toys.h; empty = leave it out.
  std::string toys{};
  // "ota" (ota.h); nullptr leaves it out.
  const OtaReport* ota = nullptr;
  // "cat_art" (cat_pack.h): the sha256 in hex of the hatched cat's pack the egg holds, "" for none;
  // nullptr leaves it out.
  const char* catArt = nullptr;
};

void buildIngestBody(const IngestRequest& req, std::string& out);

struct IngestResponse {
  std::vector<std::string> accepted;
  std::vector<std::string> rejected;  // walk_ids only; the reasons are logged, not kept
  bool hasStride = false;
  float strideM = 0;
  bool hasTz = false;
  std::string tz;
  bool hasTzPosix = false;
  std::string tzPosix;
  bool hasName = false;  // config had "name"; a null one leaves `name` empty
  std::string name;
  bool hasWalkEvery = false;
  int walkEveryH = 0;
  uint32_t serverEpoch = 0;  // 0 = not sent
  bool unpaired = false;  // "paired": false; a backend from before V1 never says so
  bool hasNetworksRev = false;
  uint32_t networksRev = 0;
  // "networks" came as a list: the whole list to replace the egg's with, newest first. Entries
  // that aren't an ssid and a password are left out.
  bool hasNetworks = false;
  std::vector<SavedNetwork> networks;
  // "ota_ok": true: the backend took the request's "ota" (logged its failure report and looked for
  // an update), so "firmware" or its absence is the answer. Without it, neither means anything.
  bool otaOk = false;
  // "firmware": an update for this egg, all of its fields valid; with "url" when the request asked.
  bool hasOffer = false;
  OtaOffer offer;
  std::string downloadUrl;
  // "cat_art" (cat_pack.h), to a request that sent one: hasCatArt when the reply had it. catArtNone
  // when it was null: no hatched cat, Waymond as built in. Otherwise the pack the egg should hold,
  // with its link when the egg holds another. Anything malformed is as good as not sent.
  bool hasCatArt = false;
  bool catArtNone = false;
  uint8_t catArtSha[kSha256Bytes] = {};
  uint32_t catArtSize = 0;
  std::string catArtUrl;
  bool hasPet = false;  // "dog" or "cat"; anything else is as good as not sent
  Pet pet = Pet::Dog;
  bool hasStepGoal = false;
  int stepGoal = 0;
  bool hasNudgeHour = false;
  int nudgeHour = 0;
  std::vector<int32_t> acceptedDays;  // local day numbers
  std::vector<int32_t> rejectedDays;
  // "streak": a cat's days in a row that kept the streak, as the backend counts them, ending on
  // streakDay (yesterday where the egg lives; StepLog::adoptStreak).
  bool hasStreak = false;
  int32_t streakDay = -1;
  uint32_t streakDays = 0;
  // Care: each reminder group the config had (its switch and its times, all of them valid), and the
  // latest check-off of each kind ("care", when not null).
  bool hasGroup[kRemindGroups] = {};
  ReminderTimes group[kRemindGroups];
  bool hasCare[kCareKinds] = {};
  uint32_t care[kCareKinds] = {};
  // What the backend refused, how many, and why, as "food: reason" or "litter 1793001000: reason"
  // (the first kRefusalsKept of them, for the log). careAnswered: the reply has "rejected_care",
  // which a backend that knows section 9 sends whenever the request had check-offs; one from before
  // it ignores them, so they stay on the egg. findsAnswered: the same for finds and "rejected_finds",
  // toysAnswered for toys and "rejected_toys" (which a backend leaves out when it couldn't store them).
  static constexpr size_t kRefusalsKept = 6;
  size_t rejectedSettings = 0, rejectedCare = 0, rejectedFinds = 0, rejectedToys = 0;
  std::vector<std::string> refusals;
  bool careAnswered = false;
  bool findsAnswered = false;
  bool toysAnswered = false;
};

// False if the body is not the JSON object the contract describes.
bool parseIngestResponse(const std::string& body, IngestResponse& out);

}  // namespace luna
