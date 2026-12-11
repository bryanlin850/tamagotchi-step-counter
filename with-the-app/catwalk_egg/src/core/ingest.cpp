#include "ingest.h"

#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

#include "cat_pack.h"
#include "civil_time.h"

namespace luna {

namespace {

// "at": when, or null for a change made with the clock unset.
void putAt(JsonObject o, uint32_t epoch) {
  if (!epoch) {
    o["at"] = nullptr;
    return;
  }
  char at[kIsoTimeLen];
  formatIsoUtc(epoch, at);
  o["at"] = at;
}

// A reminder group from the config: its switch and every time valid, or nothing.
bool parseGroup(JsonObjectConst config, const char* onKey, const char* timesKey, ReminderTimes& out) {
  if (!config[onKey].is<bool>() || !config[timesKey].is<JsonArrayConst>()) return false;
  uint16_t times[64];
  size_t n = 0;
  for (JsonVariantConst v : config[timesKey].as<JsonArrayConst>()) {
    uint16_t m;
    if (n == sizeof(times) / sizeof(times[0]) || !parseHhMm(v | static_cast<const char*>(nullptr), m)) return false;
    times[n++] = m;
  }
  ReminderTimes t;
  if (!t.assign(times, n)) return false;
  t.on = config[onKey].as<bool>();
  out = t;
  return true;
}

}  // namespace

void buildIngestBody(const IngestRequest& req, std::string& out) {
  JsonDocument doc;
  doc["device_id"] = req.deviceId;
  doc["firmware"] = req.firmware;
  if (req.batteryPct >= 0 && req.batteryPct <= 100) doc["battery_pct"] = req.batteryPct;
  JsonArray walks = doc["walks"].to<JsonArray>();
  for (size_t i = 0; i < req.walkCount; i++) {
    const Walk& w = *req.walks[i];
    char id[kWalkIdMax], start[kIsoTimeLen], end[kIsoTimeLen];
    formatWalkId(req.deviceId, w.startEpoch, id);
    formatIsoUtc(w.startEpoch, start);
    formatIsoUtc(w.endEpoch, end);
    JsonObject o = walks.add<JsonObject>();
    o["walk_id"] = id;
    o["started_at"] = start;
    o["ended_at"] = end;
    o["duration_s"] = w.durationS();
    o["steps"] = w.steps;
    // As a double rounded to 0.1, so 123.4 goes out as 123.4 and not 123.40000152.
    o["distance_m"] = round(static_cast<double>(w.distanceM) * 10.0) / 10.0;
  }
  doc["networks_rev"] = req.networksRev;
  if (req.wifiSsid && req.wifiSsid[0]) {
    JsonObject wifi = doc["wifi"].to<JsonObject>();
    wifi["ssid"] = req.wifiSsid;
    wifi["rssi"] = req.wifiRssi;
  }
  doc["units"] = req.miles ? "mi" : "km";
  if (req.onScreen) doc["on_screen"] = true;
  if (req.sendDays) {
    JsonArray days = doc["days"].to<JsonArray>();
    for (size_t i = 0; i < req.dayCount; i++) {
      const StepDay& d = *req.days[i];
      char day[kDayTextLen];
      formatDay(d.day, day);
      JsonObject o = days.add<JsonObject>();
      o["day"] = day;
      o["steps"] = d.steps;
      o["goal"] = d.goal;
      JsonArray hours = o["hours"].to<JsonArray>();
      for (uint16_t h : d.hours) hours.add(h);
      if (d.full) o["full"] = true;  // the day kept the streak (the goal met, or his mood bar full)
    }
  }
  bool anySetting = req.sendGoal;
  for (const ReminderTimes* g : req.groups) anySetting |= g != nullptr;
  if (anySetting) {
    JsonObject settings = doc["settings"].to<JsonObject>();
    for (int i = 0; i < kRemindGroups; i++) {
      const ReminderTimes* g = req.groups[i];
      if (!g) continue;
      JsonObject o = settings[remindName(static_cast<Remind>(i))].to<JsonObject>();
      o["on"] = g->on;
      JsonArray times = o["times"].to<JsonArray>();
      for (int j = 0; j < g->count; j++) {
        char hhmm[kHhMmLen];
        formatHhMm(g->at[j], hhmm);
        times.add(hhmm);  // copied: hhmm is gone by the time the document is written out
      }
      putAt(o, req.groupAt[i]);
    }
    if (req.sendGoal) {
      JsonObject o = settings["step_goal"].to<JsonObject>();
      o["value"] = req.goal;
      putAt(o, req.goalAt);
    }
  }
  if (req.careCount) {
    JsonArray care = doc["care"].to<JsonArray>();
    for (size_t i = 0; i < req.careCount; i++) {
      char at[kIsoTimeLen];
      formatIsoUtc(req.care[i]->at, at);
      JsonObject o = care.add<JsonObject>();
      o["kind"] = careKindName(req.care[i]->kind);
      o["at"] = at;
    }
  }
  if (!req.finds.empty()) doc["finds"] = serialized(req.finds);
  if (!req.toys.empty()) doc["toys"] = serialized(req.toys);
  if (req.ota) {
    JsonObject ota = doc["ota"].to<JsonObject>();
    ota["build"] = req.ota->build;
    ota["variant"] = req.ota->variant;
    ota["slot"] = req.ota->slotBytes;
    if (req.ota->install) ota["install"] = true;
    if (req.ota->failedBuild && req.ota->failedError != OtaError::None) {
      JsonObject failed = ota["failed"].to<JsonObject>();
      failed["build"] = req.ota->failedBuild;
      failed["error"] = otaErrorCode(req.ota->failedError);
    }
  }
  if (req.catArt) doc["cat_art"] = req.catArt;
  out.clear();
  serializeJson(doc, out);
}

namespace {

// One refused setting or check-off for the log: "food: reason", or "litter 1793001000: reason".
void keepRefusal(IngestResponse& out, const char* what, JsonVariantConst at, JsonVariantConst reason) {
  if (out.refusals.size() >= IngestResponse::kRefusalsKept) return;
  std::string line = what;
  if (at.is<uint32_t>()) {
    line += ' ';
    line += std::to_string(at.as<uint32_t>());
  } else if (at.is<const char*>()) {
    line += ' ';
    line += at.as<const char*>();
  }
  line += ": ";
  line += reason.is<const char*>() ? reason.as<const char*>() : "no reason given";
  out.refusals.push_back(line);
}

// An offer only counts with every field it needs valid; anything else is as good as none.
void parseOffer(JsonVariantConst f, IngestResponse& out) {
  if (!f.is<JsonObjectConst>()) return;
  const char* version = f["version"] | static_cast<const char*>(nullptr);
  const char* sha = f["sha256"] | static_cast<const char*>(nullptr);
  if (!f["build"].is<uint32_t>() || !f["size"].is<uint32_t>() || !version || !version[0] ||
      strlen(version) >= kOtaVersionMax)
    return;
  OtaOffer o;
  o.build = f["build"].as<uint32_t>();
  o.size = f["size"].as<uint32_t>();
  if (o.build == 0 || o.size == 0 || !parseSha256Hex(sha, o.sha256)) return;
  strncpy(o.version, version, sizeof(o.version) - 1);
  const char* notes = f["notes"] | "";
  strncpy(o.notes, notes, sizeof(o.notes) - 1);  // a longer note is cut short
  out.offer = o;
  out.hasOffer = true;
  const char* url = f["url"] | "";
  if (strncmp(url, "https://", 8) == 0 && strlen(url) < kOtaUrlMax) out.downloadUrl = url;
}

void parseCatArt(JsonObjectConst doc, IngestResponse& out) {
  bool present = false;
  for (JsonPairConst kv : doc) {
    if (strcmp(kv.key().c_str(), "cat_art") == 0) present = true;
  }
  if (!present) return;
  JsonVariantConst a = doc["cat_art"];
  if (a.isNull()) {
    out.hasCatArt = out.catArtNone = true;
    return;
  }
  if (!a.is<JsonObjectConst>() || !a["size"].is<uint32_t>()) return;
  const uint32_t size = a["size"].as<uint32_t>();
  const char* sha = a["sha256"] | static_cast<const char*>(nullptr);
  if (size == 0 || size > kCatPackMaxBytes || !parseSha256Hex(sha, out.catArtSha)) return;
  out.hasCatArt = true;
  out.catArtSize = size;
  const char* url = a["url"] | "";
  if (strncmp(url, "https://", 8) == 0 && strlen(url) < kOtaUrlMax) out.catArtUrl = url;
}

}  // namespace

bool parseIngestResponse(const std::string& body, IngestResponse& out) {
  out = IngestResponse();
  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok) return false;
  if (!doc.is<JsonObject>()) return false;

  for (JsonVariant v : doc["accepted"].as<JsonArray>())
    if (v.is<const char*>()) out.accepted.emplace_back(v.as<const char*>());
  for (JsonVariant v : doc["rejected"].as<JsonArray>()) {
    const char* id = v["walk_id"];
    if (id) out.rejected.emplace_back(id);
  }

  JsonObject config = doc["config"];
  if (config["stride_m"].is<float>()) {
    out.hasStride = true;
    out.strideM = config["stride_m"].as<float>();
  }
  if (config["tz"].is<const char*>()) {
    out.hasTz = true;
    out.tz = config["tz"].as<const char*>();
  }
  if (config["tz_posix"].is<const char*>()) {
    out.hasTzPosix = true;
    out.tzPosix = config["tz_posix"].as<const char*>();
  }
  // A string, or null for the egg's own default; anything else is as good as not sent.
  JsonVariantConst name = config["name"];
  if (name.is<const char*>()) {
    out.hasName = true;
    out.name = name.as<const char*>();
  } else if (name.is<JsonVariantConst>() && name.isNull()) {
    out.hasName = true;
  }
  if (config["walk_interval_h"].is<int>()) {
    out.hasWalkEvery = true;
    out.walkEveryH = config["walk_interval_h"].as<int>();
  }
  if (doc["server_epoch"].is<uint32_t>()) out.serverEpoch = doc["server_epoch"].as<uint32_t>();
  out.unpaired = doc["paired"].is<bool>() && !doc["paired"].as<bool>();
  if (doc["networks_rev"].is<uint32_t>()) {
    out.hasNetworksRev = true;
    out.networksRev = doc["networks_rev"].as<uint32_t>();
  }
  if (doc["networks"].is<JsonArray>()) {
    out.hasNetworks = true;
    for (JsonVariant v : doc["networks"].as<JsonArray>()) {
      const char* ssid = v["ssid"];
      const char* pass = v["password"];
      if (!ssidIsValid(ssid) || !passIsValid(pass)) continue;
      SavedNetwork n{};
      strncpy(n.ssid, ssid, kSsidMax - 1);
      strncpy(n.pass, pass, kPassMax - 1);
      out.networks.push_back(n);
    }
  }
  out.otaOk = doc["ota_ok"].is<bool>() && doc["ota_ok"].as<bool>();
  parseOffer(doc["firmware"], out);
  parseCatArt(doc.as<JsonObjectConst>(), out);
  out.hasPet = petFromText(config["pet"] | static_cast<const char*>(nullptr), out.pet);
  if (config["step_goal"].is<int>()) {
    out.hasStepGoal = true;
    out.stepGoal = config["step_goal"].as<int>();
  }
  if (config["nudge_hour"].is<int>()) {
    out.hasNudgeHour = true;
    out.nudgeHour = config["nudge_hour"].as<int>();
  }
  JsonObjectConst cfg = config;
  out.hasGroup[static_cast<int>(Remind::Walk)] =
      parseGroup(cfg, "reminders", "reminder_times", out.group[static_cast<int>(Remind::Walk)]);
  out.hasGroup[static_cast<int>(Remind::Food)] =
      parseGroup(cfg, "food_reminders", "food_times", out.group[static_cast<int>(Remind::Food)]);
  out.hasGroup[static_cast<int>(Remind::Litter)] =
      parseGroup(cfg, "litter_reminders", "litter_times", out.group[static_cast<int>(Remind::Litter)]);
  for (int k = 0; k < kCareKinds; k++) {
    JsonVariantConst at = doc["care"][careKindName(static_cast<CareKind>(k))];
    if (at.is<uint32_t>() && at.as<uint32_t>() > 0) {
      out.hasCare[k] = true;
      out.care[k] = at.as<uint32_t>();
    }
  }
  for (JsonVariantConst v : doc["rejected_settings"].as<JsonArrayConst>()) {
    out.rejectedSettings++;
    keepRefusal(out, v["group"] | "?", JsonVariantConst(), v["reason"]);
  }
  out.careAnswered = doc["rejected_care"].is<JsonArrayConst>();
  for (JsonVariantConst v : doc["rejected_care"].as<JsonArrayConst>()) {
    out.rejectedCare++;
    keepRefusal(out, v["kind"] | "?", v["at"], v["reason"]);
  }
  out.findsAnswered = doc["rejected_finds"].is<JsonArrayConst>();
  for (JsonVariantConst v : doc["rejected_finds"].as<JsonArrayConst>()) {
    out.rejectedFinds++;
    keepRefusal(out, v["item"] | "?", v["at"], v["reason"]);
  }
  out.toysAnswered = doc["rejected_toys"].is<JsonArrayConst>();
  for (JsonVariantConst v : doc["rejected_toys"].as<JsonArrayConst>()) {
    out.rejectedToys++;
    keepRefusal(out, v["item"] | "?", v["at"], v["reason"]);
  }
  int32_t day;
  for (JsonVariant v : doc["accepted_days"].as<JsonArray>())
    if (parseDay(v | static_cast<const char*>(nullptr), day)) out.acceptedDays.push_back(day);
  for (JsonVariant v : doc["rejected_days"].as<JsonArray>())
    if (parseDay(v["day"] | static_cast<const char*>(nullptr), day)) out.rejectedDays.push_back(day);
  JsonVariantConst streak = doc["streak"];
  if (streak["days"].is<uint32_t>() && parseDay(streak["day"] | static_cast<const char*>(nullptr), day)) {
    out.hasStreak = true;
    out.streakDay = day;
    out.streakDays = streak["days"].as<uint32_t>();
  }
  return true;
}

}  // namespace luna
