// The upload body and the response, checked against supabase/README.md.
#include <ArduinoJson.h>

#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/ingest.h"
#include "check.h"

using namespace luna;

TEST(body_matches_the_contract) {
  Walk a{1792602000, 1792604050, 3120, 2184.0f, 0};
  Walk b{1792690000, 1792691000, 1234, 863.8f, 0};
  const Walk* walks[] = {&a, &b};
  std::string body;
  buildIngestBody(IngestRequest{"dogtama-7f3a", "0.1.0", 72, walks, 2}, body);

  JsonDocument doc;
  CHECK(deserializeJson(doc, body) == DeserializationError::Ok);
  CHECK_EQ(std::string(doc["device_id"].as<const char*>()), std::string("dogtama-7f3a"));
  CHECK_EQ(std::string(doc["firmware"].as<const char*>()), std::string("0.1.0"));
  CHECK_EQ(doc["battery_pct"].as<int>(), 72);
  CHECK_EQ(doc["walks"].size(), 2u);
  JsonObject w = doc["walks"][0];
  CHECK_EQ(std::string(w["walk_id"].as<const char*>()), std::string("dogtama-7f3a-1792602000"));
  CHECK_EQ(std::string(w["started_at"].as<const char*>()), std::string("2026-10-21T17:00:00Z"));
  CHECK_EQ(std::string(w["ended_at"].as<const char*>()), std::string("2026-10-21T17:34:10Z"));
  CHECK_EQ(w["duration_s"].as<int>(), 2050);
  CHECK_EQ(w["steps"].as<int>(), 3120);
  CHECK(w["duration_s"].is<int>());
  CHECK(w["steps"].is<int>());
  // Whole and one-decimal distances go out exactly, with no float noise.
  CHECK(body.find("\"distance_m\":2184,") != std::string::npos || body.find("\"distance_m\":2184}") != std::string::npos);
  CHECK(body.find("\"distance_m\":863.8") != std::string::npos);
  CHECK(body.find("863.79") == std::string::npos);
}

TEST(battery_is_left_out_when_unknown_and_walks_can_be_empty) {
  std::string body;
  buildIngestBody(IngestRequest{"dogtama-7f3a", "0.1.0", -1, nullptr, 0}, body);
  CHECK_EQ(body, std::string(R"({"device_id":"dogtama-7f3a","firmware":"0.1.0","walks":[],"networks_rev":0,"units":"mi"})"));
}

TEST(the_v1_fields_go_out_as_the_contract_spells_them) {
  IngestRequest req{"dogtama-7f3a", "1.0.0", 72, nullptr, 0};
  req.networksRev = 3;
  req.wifiSsid = "HomeNet";
  req.wifiRssi = -42;
  req.miles = false;
  std::string body;
  buildIngestBody(req, body);
  CHECK_EQ(body, std::string(R"({"device_id":"dogtama-7f3a","firmware":"1.0.0","battery_pct":72,"walks":[],)"
                             R"("networks_rev":3,"wifi":{"ssid":"HomeNet","rssi":-42},"units":"km"})"));
}

TEST(on_screen_goes_out_only_for_a_sync_the_egg_shows) {
  IngestRequest req{"dogtama-7f3a", "1.0.0", 72, nullptr, 0};
  std::string body;
  buildIngestBody(req, body);
  CHECK(body.find("on_screen") == std::string::npos);
  req.onScreen = true;
  buildIngestBody(req, body);
  CHECK_EQ(body, std::string(R"({"device_id":"dogtama-7f3a","firmware":"1.0.0","battery_pct":72,"walks":[],)"
                             R"("networks_rev":0,"units":"mi","on_screen":true})"));
}

TEST(parses_the_full_response) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({
    "accepted": ["dogtama-7f3a-1761062400", "dogtama-7f3a-1761070000"],
    "rejected": [{"walk_id": "dogtama-7f3a-1761062999", "reason": "ended_at is before started_at"},
                 {"walk_id": null, "reason": "walk is not an object"}],
    "config": {"stride_m": 0.74, "tz": "America/New_York"},
    "server_epoch": 1761064500
  })", r));
  CHECK_EQ(r.accepted.size(), 2u);
  CHECK_EQ(r.accepted[1], std::string("dogtama-7f3a-1761070000"));
  CHECK_EQ(r.rejected.size(), 1u);
  CHECK_EQ(r.rejected[0], std::string("dogtama-7f3a-1761062999"));
  CHECK(r.hasStride);
  CHECK_NEAR(r.strideM, 0.74, 1e-6);
  CHECK(r.hasTz);
  CHECK_EQ(r.tz, std::string("America/New_York"));
  CHECK_EQ(r.serverEpoch, 1761064500u);
}

TEST(parses_the_plan_minimal_response) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted": ["dogtama-7f3a-1761062400"], "config": {"stride_m": 0.70, "tz": "America/Los_Angeles"}})", r));
  CHECK_EQ(r.accepted.size(), 1u);
  CHECK(r.rejected.empty());
  CHECK_EQ(r.serverEpoch, 0u);
  CHECK(r.hasStride);
}

TEST(stride_as_a_whole_number_still_parses) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted": [], "config": {"stride_m": 1}})", r));
  CHECK(r.hasStride);
  CHECK_NEAR(r.strideM, 1.0, 1e-6);
  CHECK(!r.hasTz);
}

TEST(garbage_is_not_a_response) {
  IngestResponse r;
  CHECK(!parseIngestResponse("", r));
  CHECK(!parseIngestResponse("<html>502 Bad Gateway</html>", r));
  CHECK(!parseIngestResponse("[1,2,3]", r));
  CHECK(parseIngestResponse("{}", r));  // valid, just says nothing
  CHECK(r.accepted.empty());
  CHECK(!r.hasStride);
}

TEST(an_offered_update_parses) {
  IngestResponse r;
  const char* sha = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
  std::string body = std::string(R"({"accepted": [], "firmware": {"version": "0.4.0", "build": 412, "size": 2600000, "sha256": ")") +
                     sha + R"(", "notes": "New toys", "url": "https://example.supabase.co/storage/v1/object/sign/firmware/x.bin?token=t"}})";
  CHECK(parseIngestResponse(body, r));
  CHECK(r.hasOffer);
  CHECK_EQ(r.offer.build, 412u);
  CHECK_EQ(std::string(r.offer.version), std::string("0.4.0"));
  CHECK_EQ(r.offer.size, 2600000u);
  CHECK_EQ(r.offer.sha256[0], 0x9f);
  CHECK_EQ(r.offer.sha256[31], 0x08);
  CHECK_EQ(std::string(r.offer.notes), std::string("New toys"));
  CHECK(r.downloadUrl.rfind("https://", 0) == 0);

  // Without a link (a sync that didn't ask for one), it is still the offer.
  body = std::string(R"({"firmware": {"version": "0.4.0", "build": 412, "size": 2600000, "sha256": ")") + sha + R"("}})";
  CHECK(parseIngestResponse(body, r));
  CHECK(r.hasOffer);
  CHECK(r.downloadUrl.empty());
  CHECK_EQ(std::string(r.offer.notes), std::string(""));
}

TEST(ota_ok_says_the_backend_took_the_ota) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted": [], "ota_ok": true})", r));
  CHECK(r.otaOk);
  CHECK(!r.hasOffer);
  for (const char* body : {R"({"accepted": []})", R"({"ota_ok": false})", R"({"ota_ok": "yes"})", R"({"ota_ok": 1})"}) {
    IngestResponse n;
    CHECK(parseIngestResponse(body, n));
    CHECK(!n.otaOk);
  }
}

TEST(an_offer_missing_a_part_is_no_offer) {
  IngestResponse r;
  const char* sha = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
  const std::string good = std::string(R"("sha256": ")") + sha + "\"";
  const std::string cases[] = {
      R"({"firmware": "0.4.0"})",                                                            // not the shape
      R"({"firmware": {"version": "0.4.0", "size": 2600000, )" + good + "}}",                // no build
      R"({"firmware": {"version": "0.4.0", "build": 0, "size": 2600000, )" + good + "}}",    // build 0
      R"({"firmware": {"version": "0.4.0", "build": 412, )" + good + "}}",                   // no size
      R"({"firmware": {"build": 412, "size": 2600000, )" + good + "}}",                      // no version
      R"({"firmware": {"version": "0.4.0-a-very-long-build-name", "build": 412, "size": 2600000, )" + good + "}}",
      R"({"firmware": {"version": "0.4.0", "build": 412, "size": 2600000, "sha256": "abc"}})",  // a short hash
      R"({"firmware": {"version": "0.4.0", "build": 412, "size": 2600000, "sha256": ")" + std::string(64, 'g') + "\"}}",
  };
  for (const std::string& c : cases) {
    CHECK(parseIngestResponse(c, r));
    CHECK(!r.hasOffer);
  }
}

TEST(only_an_https_link_is_kept) {
  IngestResponse r;
  const char* sha = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
  std::string body = std::string(R"({"firmware": {"version": "0.4.0", "build": 412, "size": 2600000, "sha256": ")") + sha +
                     R"(", "url": "http://example.invalid/fw.bin"}})";
  CHECK(parseIngestResponse(body, r));
  CHECK(r.hasOffer);
  CHECK(r.downloadUrl.empty());
}

TEST(the_request_reports_the_build_and_any_failed_install) {
  OtaReport ota;
  ota.build = 300;
  ota.variant = "battery-stress";
  ota.slotBytes = 3145728;
  IngestRequest req{"dogtama-7f3a", "0.3.0", 80, nullptr, 0};
  req.ota = &ota;
  std::string body;
  buildIngestBody(req, body);
  CHECK(body.find(R"("ota":{"build":300,"variant":"battery-stress","slot":3145728})") != std::string::npos);

  ota.install = true;
  ota.failedBuild = 412;
  ota.failedError = OtaError::RolledBack;
  buildIngestBody(req, body);
  CHECK(body.find(R"("install":true)") != std::string::npos);
  CHECK(body.find(R"("failed":{"build":412,"error":"rolled_back"})") != std::string::npos);

  req.ota = nullptr;  // a later batch says nothing about it
  buildIngestBody(req, body);
  CHECK(body.find("\"ota\"") == std::string::npos);
}

TEST(parses_the_v1_response) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({
    "accepted": ["dogtama-3588-1761062400"], "rejected": [],
    "config": {"stride_m": 0.705, "tz": "America/Chicago", "tz_posix": "CST6CDT,M3.2.0,M11.1.0",
               "name": "Luna", "walk_interval_h": 8},
    "server_epoch": 1761064500, "paired": true, "networks_rev": 4,
    "networks": [{"ssid": "HomeNet", "password": "password1"}, {"ssid": "Pat's iPhone", "password": "hotspot99"}]
  })", r));
  CHECK(r.hasTzPosix);
  CHECK_EQ(r.tzPosix, std::string("CST6CDT,M3.2.0,M11.1.0"));
  CHECK(r.hasName);
  CHECK_EQ(r.name, std::string("Luna"));
  CHECK(r.hasWalkEvery);
  CHECK_EQ(r.walkEveryH, 8);
  CHECK(!r.unpaired);
  CHECK(r.hasNetworksRev);
  CHECK_EQ(r.networksRev, 4u);
  CHECK(r.hasNetworks);
  CHECK_EQ(r.networks.size(), 2u);
  CHECK_EQ(std::string(r.networks[1].ssid), std::string("Pat's iPhone"));
  CHECK_EQ(std::string(r.networks[1].pass), std::string("hotspot99"));
}

TEST(a_null_name_is_sent_and_a_missing_one_is_not) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"config": {"name": null}})", r));
  CHECK(r.hasName);
  CHECK(r.name.empty());
  CHECK(parseIngestResponse(R"({"config": {"tz": "UTC"}})", r));
  CHECK(!r.hasName);
  CHECK(parseIngestResponse(R"({"config": {"name": 7, "walk_interval_h": 8.5}})", r));
  CHECK(!r.hasName);
  CHECK(!r.hasWalkEvery);
  CHECK(parseIngestResponse(R"({"config": {"walk_interval_h": "8"}})", r));
  CHECK(!r.hasWalkEvery);
}

TEST(only_an_explicit_false_means_unpaired) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"paired": false})", r));
  CHECK(r.unpaired);
  CHECK(parseIngestResponse(R"({"paired": true})", r));
  CHECK(!r.unpaired);
  CHECK(parseIngestResponse(R"({})", r));  // a backend from before V1
  CHECK(!r.unpaired);
  CHECK(parseIngestResponse(R"({"paired": 0})", r));
  CHECK(!r.unpaired);
}

TEST(a_network_list_keeps_only_entries_the_egg_can_use) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"networks_rev": 9, "networks": [
    {"ssid": "Home", "password": "password1"},
    {"ssid": "Open cafe", "password": ""},
    {"ssid": "Short", "password": "1234567"},
    {"ssid": "", "password": "password1"},
    {"ssid": "123456789012345678901234567890123", "password": "password1"},
    {"ssid": "No password"},
    "Home",
    {"ssid": "Cabin", "password": "cabin123"}
  ]})", r));
  CHECK(r.hasNetworks);
  CHECK_EQ(r.networks.size(), 3u);
  CHECK_EQ(std::string(r.networks[0].ssid), std::string("Home"));
  CHECK_EQ(std::string(r.networks[1].pass), std::string(""));
  CHECK_EQ(std::string(r.networks[2].ssid), std::string("Cabin"));

  // An empty list is a list: forget them all. No list, or not a list, is none.
  CHECK(parseIngestResponse(R"({"networks_rev": 10, "networks": []})", r));
  CHECK(r.hasNetworks);
  CHECK(r.networks.empty());
  CHECK(parseIngestResponse(R"({"networks_rev": 10, "networks": null})", r));
  CHECK(!r.hasNetworks);
  CHECK(r.hasNetworksRev);
  CHECK(parseIngestResponse(R"({"networks_rev": -1})", r));
  CHECK(!r.hasNetworksRev);
}

TEST(a_cat_egg_sends_its_days_as_the_contract_spells_them) {
  StepDay d;
  d.day = static_cast<int32_t>(daysFromCivil(2026, 11, 3));
  d.steps = 11412;
  d.goal = 10000;
  d.hours[7] = 312;
  d.hours[8] = 1840;
  d.hours[12] = 9260;
  const StepDay* days[] = {&d};
  IngestRequest req{"dogtama-4b8c", "0.2.0", 64, nullptr, 0};
  req.sendDays = true;
  req.days = days;
  req.dayCount = 1;
  std::string body;
  buildIngestBody(req, body);
  CHECK(body.find(R"("days":[{"day":"2026-11-03","steps":11412,"goal":10000,)"
                  R"("hours":[0,0,0,0,0,0,0,312,1840,0,0,0,9260,0,0,0,0,0,0,0,0,0,0,0]}])") != std::string::npos);
  // With nothing to send it is still there, so the response says what it took.
  req.dayCount = 0;
  buildIngestBody(req, body);
  CHECK(body.find(R"("days":[])") != std::string::npos);
  // A dog sends none.
  buildIngestBody(IngestRequest{"dogtama-7f3a", "0.2.0", 64, nullptr, 0}, body);
  CHECK(body.find("\"days\"") == std::string::npos);
}

TEST(parses_the_cat_settings_and_the_days_taken) {
  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted":[],
    "accepted_days":["2026-11-03","2026-11-04",7,"yesterday"],
    "rejected_days":[{"day":"2026-11-01","reason":"hours add up to more than steps"},
                     {"day":"2026-02-30","reason":"not a date"},{"day":null},"2026-11-02"],
    "config":{"pet":"cat","step_goal":12000,"nudge_hour":0}})",
                            r));
  CHECK(r.hasPet);
  CHECK(r.pet == Pet::Cat);
  CHECK(r.hasStepGoal);
  CHECK_EQ(r.stepGoal, 12000);
  CHECK(r.hasNudgeHour);
  CHECK_EQ(r.nudgeHour, 0);
  CHECK_EQ(r.acceptedDays.size(), 2u);
  CHECK_EQ(r.acceptedDays[1], static_cast<int32_t>(daysFromCivil(2026, 11, 4)));
  CHECK_EQ(r.rejectedDays.size(), 1u);
  CHECK_EQ(r.rejectedDays[0], static_cast<int32_t>(daysFromCivil(2026, 11, 1)));

  IngestResponse odd;
  CHECK(parseIngestResponse(R"({"accepted":[],"config":{"pet":"fish","step_goal":"lots","nudge_hour":null}})", odd));
  CHECK(!odd.hasPet);
  CHECK(!odd.hasStepGoal);
  CHECK(!odd.hasNudgeHour);
  CHECK(odd.acceptedDays.empty());
  IngestResponse dog;
  CHECK(parseIngestResponse(R"({"accepted":[],"config":{"pet":"dog"}})", dog));
  CHECK(dog.hasPet);
  CHECK(dog.pet == Pet::Dog);
}

// Streaks (contract section 14): a full day says so, and the backend's streak comes back.
TEST(a_full_day_says_so_and_the_backends_streak_is_read) {
  StepDay d;
  d.day = static_cast<int32_t>(daysFromCivil(2026, 12, 9));
  d.steps = 8000;
  d.goal = 12000;
  d.full = true;
  const StepDay* days[] = {&d};
  IngestRequest req{"dogtama-4b8c", "1.2.0", 64, nullptr, 0};
  req.sendDays = true;
  req.days = days;
  req.dayCount = 1;
  std::string body;
  buildIngestBody(req, body);
  CHECK(body.find(R"(0,0,0,0],"full":true}])") != std::string::npos);
  d.full = false;
  buildIngestBody(req, body);
  CHECK(body.find("full") == std::string::npos);

  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted":[],"streak":{"day":"2026-12-09","days":12}})", r));
  CHECK(r.hasStreak);
  CHECK_EQ(r.streakDay, static_cast<int32_t>(daysFromCivil(2026, 12, 9)));
  CHECK_EQ(r.streakDays, 12u);
  for (const char* odd : {R"({"accepted":[],"streak":null})", R"({"accepted":[],"streak":{"day":"2026-12-09"}})",
                          R"({"accepted":[],"streak":{"day":"soon","days":3}})", R"({"accepted":[],"streak":{"day":"2026-12-09","days":-1}})"}) {
    IngestResponse o;
    CHECK(parseIngestResponse(odd, o));
    CHECK(!o.hasStreak);
  }
}
