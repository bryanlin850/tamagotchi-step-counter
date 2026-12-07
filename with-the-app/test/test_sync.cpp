// One sync against a scripted backend.
#include <ArduinoJson.h>

#include <memory>

#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/ingest.h"
#include "../catwalk_egg/src/core/sync.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

const char* const kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

NetworkList homeOnly() {
  NetworkList n;
  n.add("Home", "password1");
  return n;
}

struct Rig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Network net{t};
  WalkQueue queue;
  DeviceConfig config;
  NetworkList networks = homeOnly();
  SyncContext ctx{"dogtama-7f3a", "0.1.0", kToken, 72};

  Rig() { net.ntpEpoch = t.epoch + 2; }  // NTP: the chip is two seconds slow
  SyncResult run() { return runSync(net, clock, queue, config, networks, ctx); }
  void addWalks(int n, uint32_t first = 1792000000, uint32_t flags = 0) {
    for (int i = 0; i < n; i++) queue.push(Walk{first + i * 3600u, first + i * 3600u + 1200, 1500, 1050.0f, flags});
  }
};

std::string acceptAll(const std::string& requestBody, const char* extra = "") {
  JsonDocument req;
  deserializeJson(req, requestBody);
  std::string ids;
  for (JsonObject w : req["walks"].as<JsonArray>()) {
    if (!ids.empty()) ids += ",";
    ids += "\"" + std::string(w["walk_id"].as<const char*>()) + "\"";
  }
  return "{\"accepted\":[" + ids + "],\"rejected\":[],\"config\":{\"stride_m\":0.7,\"tz\":\"America/Los_Angeles\"}" +
         extra + "}";
}

// A backend that accepts every walk it is sent.
class AcceptingNetwork : public fake::Network {
 public:
  using fake::Network::Network;
  int postIngest(const std::string& body, const char*, uint32_t, std::string& response) override {
    bodies.push_back(body);
    waitMs(800);
    response = acceptAll(body, extra.c_str());
    return 200;
  }
  std::string extra;
};

size_t walksIn(const std::string& body) {
  JsonDocument d;
  deserializeJson(d, body);
  return d["walks"].size();
}

}  // namespace

TEST(no_wifi_keeps_everything_and_turns_the_radio_off) {
  Rig r;
  r.addWalks(3);
  r.net.wifiUp = false;
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::NoWifi);
  CHECK_EQ(r.queue.size(), 3u);
  CHECK_EQ(r.net.disconnects, 1);
  CHECK(r.net.bodies.empty());
}

TEST(empty_queue_still_checks_in_once) {
  Rig r;
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(r.net.bodies.size(), 1u);
  CHECK_EQ(walksIn(r.net.bodies[0]), 0u);
  CHECK(r.net.bodies[0].find("\"battery_pct\":72") != std::string::npos);
  CHECK_EQ(r.net.disconnects, 1);
}

TEST(accepted_walks_leave_the_queue_in_batches_of_twenty) {
  Rig r;
  AcceptingNetwork net(r.t);
  r.addWalks(45);
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(s.uploaded, 45u);
  CHECK(s.queueChanged);
  CHECK(r.queue.empty());
  CHECK_EQ(net.bodies.size(), 3u);
  CHECK_EQ(walksIn(net.bodies[0]), 20u);
  CHECK_EQ(walksIn(net.bodies[2]), 5u);
}

TEST(a_sync_the_egg_shows_says_so_on_its_first_request_only) {
  Rig r;
  AcceptingNetwork net(r.t);
  r.addWalks(45);
  r.ctx.onScreen = true;
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(net.bodies.size(), 3u);
  // One notification for the whole sync, however many requests it takes.
  CHECK(net.bodies[0].find("\"on_screen\":true") != std::string::npos);
  CHECK(net.bodies[1].find("on_screen") == std::string::npos);
  CHECK(net.bodies[2].find("on_screen") == std::string::npos);

  Rig quiet;  // a check-in with the screen dark
  quiet.run();
  CHECK(quiet.net.bodies.at(0).find("on_screen") == std::string::npos);
}

TEST(unanswered_walks_stay_and_are_not_resent_in_the_same_sync) {
  Rig r;
  r.addWalks(3);
  // Accepts only the first walk and says nothing about the other two.
  r.net.replies.push_back({200, R"({"accepted":["dogtama-7f3a-1792000000"],"config":{}})", 500});
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(s.uploaded, 1u);
  CHECK_EQ(r.queue.size(), 2u);
  CHECK_EQ(r.net.bodies.size(), 1u);
}

TEST(rejected_walks_are_dropped) {
  Rig r;
  r.addWalks(2);
  r.net.replies.push_back({200,
                           R"({"accepted":["dogtama-7f3a-1792000000"],
                               "rejected":[{"walk_id":"dogtama-7f3a-1792003600","reason":"bad"}]})",
                           500});
  SyncResult s = r.run();
  CHECK_EQ(s.uploaded, 1u);
  CHECK_EQ(s.dropped, 1u);
  CHECK(r.queue.empty());
}

TEST(a_bad_token_keeps_the_queue) {
  Rig r;
  r.addWalks(2);
  r.net.replies.push_back({401, R"({"error":"unauthorized"})", 300});
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::AuthFailed);
  CHECK_EQ(s.httpStatus, 401);
  CHECK_EQ(r.queue.size(), 2u);
  CHECK(!s.queueChanged);
  CHECK_EQ(r.net.disconnects, 1);
}

TEST(server_errors_and_dropped_connections_keep_the_queue) {
  for (int status : {500, 502, -1}) {
    Rig r;
    r.addWalks(2);
    r.net.replies.push_back({status, status > 0 ? "<html>oops</html>" : "", 300});
    if (status < 0) r.net.replies.push_back({status, "", 300});  // the second try fails too
    SyncResult s = r.run();
    CHECK(s.outcome == SyncOutcome::ServerError);
    CHECK_EQ(r.queue.size(), 2u);
  }
  Rig r;
  r.addWalks(1);
  r.net.replies.push_back({200, "not json", 300});
  CHECK(r.run().outcome == SyncOutcome::ServerError);
  CHECK_EQ(r.queue.size(), 1u);
}

TEST(a_request_that_never_completed_is_tried_once_more) {
  Rig r;
  r.addWalks(2);
  r.net.replies.push_back({-1, "", 8000});  // no connection to the server
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(s.httpStatus, 200);
  CHECK_EQ(r.net.bodies.size(), 2u);
  CHECK_EQ(r.net.bodies[0], r.net.bodies[1]);

  // Only once a sync: the walks stay for the next one.
  Rig r2;
  r2.addWalks(2);
  for (int status : {-11, -1, -1}) r2.net.replies.push_back({status, "", 3000});
  s = r2.run();
  CHECK(s.outcome == SyncOutcome::ServerError);
  CHECK_EQ(s.httpStatus, -1);
  CHECK_EQ(r2.net.bodies.size(), 2u);
  CHECK_EQ(r2.queue.size(), 2u);
}

TEST(no_second_request_without_the_time_for_it) {
  Rig r;
  r.net.replies.push_back({-11, "", 15500});  // the join took 3 s: 1.5 s left
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::ServerError);
  CHECK_EQ(r.net.bodies.size(), 1u);
}

TEST(config_from_the_backend_is_applied) {
  Rig r;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"stride_m":0.74,"tz":"America/New_York"}})", 300});
  SyncResult s = r.run();
  CHECK(s.configChanged);
  CHECK_NEAR(r.config.strideM, 0.74, 1e-6);
  CHECK_EQ(std::string(r.config.tz), std::string("America/New_York"));

  // Same values again: nothing to save.
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"stride_m":0.74,"tz":"America/New_York"}})", 300});
  CHECK(!r.run().configChanged);
}

TEST(a_nonsense_stride_from_the_backend_is_ignored) {
  Rig r;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"stride_m":12.0}})", 300});
  SyncResult s = r.run();
  CHECK(!s.configChanged);
  CHECK_NEAR(r.config.strideM, kDefaultStrideM, 1e-6);
}

TEST(ntp_sets_the_clock_chip) {
  Rig r;
  SyncResult s = r.run();
  CHECK(s.clockSet);
  CHECK_EQ(r.clock.sets, 1);
}

TEST(a_sync_says_how_far_real_time_moved_the_clock) {
  Rig r;
  r.net.ntpEpoch = r.t.epoch + 86400;  // the chip a day behind, less the seconds the sync takes
  SyncResult s = r.run();
  CHECK(s.clockSet);
  CHECK(s.clockMovedS > 86400 - 20 && s.clockMovedS <= 86400);
  Rig ahead;
  ahead.net.ntpEpoch = ahead.t.epoch - 3600;
  CHECK(ahead.run().clockMovedS < -3600);
}

TEST(walks_from_an_unset_clock_wait_for_real_time_then_upload) {
  Rig r;
  AcceptingNetwork net(r.t);
  // The chip lost power and restarted at 2000-01-01; a walk happened an hour "after" that.
  r.clock.isValid = false;
  r.t.epoch = 946688400 + 7200;
  r.queue.push(Walk{946688400 + 3600, 946688400 + 5400, 2000, 1400.0f, kWalkClockUnset});
  net.ntpAfterMs = 1500;
  uint32_t realNow = 1792600000;
  net.ntpEpoch = realNow;

  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.clockSet);
  CHECK_EQ(s.uploaded, 1u);
  CHECK(r.queue.empty());
  // Shifted onto the real timeline: a 2026 date, same 30-minute duration.
  JsonDocument d;
  deserializeJson(d, net.bodies[0]);
  std::string ended = d["walks"][0]["ended_at"].as<const char*>();
  CHECK_EQ(ended.substr(0, 4), std::string("2026"));
  CHECK_EQ(d["walks"][0]["duration_s"].as<int>(), 1800);
}

TEST(when_ntp_is_blocked_server_epoch_sets_the_clock) {
  Rig r;
  AcceptingNetwork net(r.t);
  r.clock.isValid = false;
  r.t.epoch = 946688400 + 7200;
  r.queue.push(Walk{946688400 + 3600, 946688400 + 5400, 2000, 1400.0f, kWalkClockUnset});
  net.ntpAfterMs = -1;
  net.extra = ",\"server_epoch\":1792600000";

  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.clockSet);
  // First request is the check-in that learns the time, second carries the rebased walk.
  CHECK_EQ(net.bodies.size(), 2u);
  CHECK_EQ(walksIn(net.bodies[0]), 0u);
  CHECK_EQ(walksIn(net.bodies[1]), 1u);
  CHECK(r.queue.empty());
}

TEST(after_a_slow_join_the_wait_for_ntp_still_leaves_the_first_request_its_time) {
  Rig r;
  AcceptingNetwork net(r.t);
  r.clock.isValid = false;
  r.t.epoch = 946688400 + 7200;
  r.queue.push(Walk{946688400 + 3600, 946688400 + 5400, 2000, 1400.0f, kWalkClockUnset});
  net.connectMs = 15650;  // 4.35 s left of the 20: a 1.85 s wait, not a whole number of 100 ms polls
  net.ntpAfterMs = -1;
  net.extra = ",\"server_epoch\":1792600000";

  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(s.clockSet);
  CHECK(!net.bodies.empty());
}

TEST(walks_from_an_unset_clock_never_upload_without_real_time) {
  Rig r;
  r.clock.isValid = false;
  r.t.epoch = 946688400 + 7200;
  r.queue.push(Walk{946688400 + 3600, 946688400 + 5400, 2000, 1400.0f, kWalkClockUnset});
  r.net.ntpAfterMs = -1;  // no NTP, and the fake backend sends no server_epoch
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(!s.clockSet);
  CHECK_EQ(r.queue.size(), 1u);
  CHECK(r.queue[0].clockUnset());
  for (const std::string& b : r.net.bodies) CHECK_EQ(walksIn(b), 0u);
}

TEST(the_whole_sync_fits_the_radio_budget) {
  Rig r;
  r.addWalks(100);
  // A slow backend: each request takes 6 s and accepts nothing.
  for (int i = 0; i < 10; i++) r.net.replies.push_back({200, R"({"accepted":[]})", 6000});
  uint32_t start = r.t.ms;
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(r.t.ms - start <= r.ctx.budgetMs + 6000);  // the last request may run past, never start past
  CHECK(r.net.bodies.size() < 5u);
  CHECK_EQ(r.queue.size(), 100u);
}

TEST(a_join_slower_than_the_connect_limit_is_no_wifi) {
  Rig r;
  r.net.connectMs = 16001;
  CHECK(r.run().outcome == SyncOutcome::NoWifi);
  Rig r2;
  r2.net.connectMs = 15000;  // a second try at the network fits
  CHECK(r2.run().outcome == SyncOutcome::Ok);
}

TEST(out_of_time_after_a_slow_join) {
  Rig r;
  r.ctx.budgetMs = 13000;
  r.net.connectMs = 11000;
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::OutOfTime);
  CHECK(r.net.bodies.empty());
  CHECK_EQ(r.net.disconnects, 1);
}

TEST(an_offer_comes_back_from_the_first_answer) {
  fake::FakeTime t;
  fake::Clock clock{t};
  AcceptingNetwork net{t};
  net.ntpEpoch = t.epoch;
  WalkQueue queue;
  DeviceConfig config;
  NetworkList networks = homeOnly();
  SyncContext ctx{"dogtama-7f3a", "0.3.0", kToken, 72};
  OtaReport ota;
  ota.build = 300;
  ota.slotBytes = 3145728;
  ctx.ota = &ota;

  net.extra = ",\"firmware\":{\"version\":\"0.4.0\",\"build\":412,\"size\":2600000,"
              "\"sha256\":\"9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08\","
              "\"url\":\"https://example.invalid/fw.bin\"}";
  SyncResult r = runSync(net, clock, queue, config, networks, ctx);
  CHECK(r.outcome == SyncOutcome::Ok);
  CHECK(r.hasOffer);
  CHECK_EQ(r.offer.build, 412u);
  CHECK_EQ(r.downloadUrl, std::string("https://example.invalid/fw.bin"));
  CHECK(net.bodies.back().find("\"ota\":{\"build\":300") != std::string::npos);
  CHECK(!net.connected);  // the radio is off after it, as after any sync

  ctx.keepWifi = true;  // the sync before a download leaves it on
  r = runSync(net, clock, queue, config, networks, ctx);
  CHECK(net.connected);

  net.extra = "";
  ctx.keepWifi = false;
  r = runSync(net, clock, queue, config, networks, ctx);
  CHECK(!r.hasOffer);
}

TEST(wifi_is_off_after_a_failed_sync_even_when_it_was_to_be_kept) {
  Rig r;
  r.ctx.keepWifi = true;
  r.net.replies.push_back({500, "oops", 100});
  r.net.replies.push_back({500, "oops", 100});
  SyncResult s = runSync(r.net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome != SyncOutcome::Ok);
  CHECK(!r.net.connected);
}

TEST(no_token_or_no_saved_network_means_no_radio) {
  Rig r;
  r.addWalks(1);
  SyncContext unpaired = r.ctx;
  unpaired.token = "";
  SyncResult s = runSync(r.net, r.clock, r.queue, r.config, r.networks, unpaired);
  CHECK(s.outcome == SyncOutcome::NotPaired);
  NetworkList none;
  s = runSync(r.net, r.clock, r.queue, r.config, none, r.ctx);
  CHECK(s.outcome == SyncOutcome::NoWifi);
  CHECK_EQ(r.net.connects, 0);
  CHECK_EQ(r.net.disconnects, 0);
  CHECK_EQ(r.queue.size(), 1u);
}

TEST(the_network_joined_becomes_the_last_used_one) {
  Rig r;
  r.networks.add("Pat's iPhone", "hotspot99");
  r.net.joins = 1;
  SyncResult s = r.run();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(s.networksChanged);
  CHECK_EQ(std::string(r.networks.lastUsed()), std::string("Pat's iPhone"));
  CHECK_EQ(r.net.tokens.back(), std::string(kToken));
  CHECK(!r.run().networksChanged);  // the same one again

  // A join that fails changes nothing.
  r.net.wifiUp = false;
  r.net.joins = 0;
  s = r.run();
  CHECK(!s.networksChanged);
  CHECK_EQ(std::string(r.networks.lastUsed()), std::string("Pat's iPhone"));
}

TEST(every_request_reports_the_list_revision_the_network_and_the_units) {
  Rig r;
  AcceptingNetwork net(r.t);
  net.signal = -61;
  r.networks.add("Pat's iPhone", "hotspot99");
  r.networks.setRev(3);
  net.joins = 1;
  r.config.miles = false;
  r.addWalks(25);
  runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK_EQ(net.bodies.size(), 2u);
  for (const std::string& body : net.bodies) {
    JsonDocument d;
    deserializeJson(d, body);
    CHECK_EQ(d["networks_rev"].as<int>(), 3);
    CHECK_EQ(std::string(d["wifi"]["ssid"].as<const char*>()), std::string("Pat's iPhone"));
    CHECK_EQ(d["wifi"]["rssi"].as<int>(), -61);
    CHECK_EQ(std::string(d["units"].as<const char*>()), std::string("km"));
  }
}

TEST(the_apps_settings_come_down_with_the_config) {
  Rig r;
  const char* settings = R"({"accepted":[],"config":{"stride_m":0.7,"tz":"Europe/Lisbon",
      "tz_posix":"WET0WEST,M3.5.0/1,M10.5.0","name":"Biscuit","walk_interval_h":6}})";
  r.net.replies.push_back({200, settings, 300});
  SyncResult s = r.run();
  CHECK(s.configChanged);
  CHECK_EQ(std::string(r.config.tz), std::string("Europe/Lisbon"));
  CHECK_EQ(std::string(timezoneRule(r.config)), std::string("WET0WEST,M3.5.0/1,M10.5.0"));  // not in the egg's table
  CHECK_EQ(std::string(r.config.petName), std::string("Biscuit"));
  CHECK_EQ(r.config.walkEveryH, 6);
  r.net.replies.push_back({200, settings, 300});
  CHECK(!r.run().configChanged);  // the same again: nothing to save

  // A zone with no rule from the backend falls back to the egg's table.
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"tz":"America/New_York"}})", 300});
  CHECK(r.run().configChanged);
  CHECK_EQ(std::string(r.config.tzPosix), std::string(""));
  CHECK_EQ(std::string(timezoneRule(r.config)), std::string("EST5EDT,M3.2.0,M11.1.0"));
  CHECK_EQ(std::string(r.config.petName), std::string("Biscuit"));  // no "name": kept
  CHECK_EQ(r.config.walkEveryH, 6);
}

TEST(nonsense_settings_are_left_out_and_no_name_means_the_default) {
  Rig r;
  r.config.walkEveryH = 6;
  strcpy(r.config.petName, "Biscuit");
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"tz":"America/Chicago","tz_posix":"CST6CDT M3.2.0",
      "name":null,"walk_interval_h":0}})", 300});
  SyncResult s = r.run();
  CHECK(s.configChanged);
  CHECK_EQ(std::string(r.config.petName), std::string("Luna"));
  CHECK_EQ(std::string(r.config.tzPosix), std::string(""));  // a space: not a rule
  CHECK_EQ(r.config.walkEveryH, 6);
  for (const char* odd : {R"("walk_interval_h":73)", R"("walk_interval_h":-8)", R"("name":"   ")"}) {
    r.net.replies.push_back({200, std::string(R"({"accepted":[],"config":{)") + odd + "}}", 300});
    r.run();
    CHECK_EQ(r.config.walkEveryH, 6);
    CHECK_EQ(std::string(r.config.petName), std::string("Luna"));
  }
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"tz":"America/Chicago","tz_posix":")" + std::string(64, 'X') + "\"}}", 300});
  r.run();
  CHECK_EQ(std::string(r.config.tzPosix), std::string(""));  // longer than 63
}

TEST(the_apps_network_list_replaces_the_eggs_once_the_last_request_is_done) {
  Rig r;
  AcceptingNetwork net(r.t);
  net.ntpEpoch = r.t.epoch;
  r.networks.add("Old cafe", "password2");
  r.networks.setLastUsed("Old cafe");
  net.joins = 1;  // through Old cafe
  net.extra = R"(,"networks_rev":4,"networks":[{"ssid":"Pat's iPhone","password":"hotspot99"},)"
              R"({"ssid":"Home","password":"newpass12"}])";
  r.addWalks(25);
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(s.uploaded, 25u);
  // The second request still went out under the old list.
  CHECK_EQ(net.bodies.size(), 2u);
  CHECK(net.bodies[1].find("\"networks_rev\":0") != std::string::npos);
  CHECK(s.networksReplaced && s.networksChanged);
  CHECK_EQ(r.networks.rev(), 4u);
  CHECK_EQ(r.networks.size(), 2u);
  CHECK_EQ(std::string(r.networks[0].ssid), std::string("Pat's iPhone"));
  CHECK_EQ(std::string(r.networks[1].pass), std::string("newpass12"));
  CHECK_EQ(r.networks.find("Old cafe"), -1);  // removed in the app, though this sync used it
  CHECK_EQ(std::string(r.networks.lastUsed()), std::string(""));

  // Next time the egg says it has revision 4, and the last used one stays marked.
  net.extra = R"(,"networks_rev":5,"networks":[{"ssid":"Home","password":"newpass12"}])";
  net.joins = 1;  // Home is second now
  s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(net.bodies.back().find("\"networks_rev\":4") != std::string::npos);
  CHECK_EQ(r.networks.size(), 1u);
  CHECK_EQ(std::string(r.networks.lastUsed()), std::string("Home"));
  CHECK_EQ(r.networks.rev(), 5u);
}

TEST(a_revision_without_a_list_keeps_both_the_list_and_the_revision) {
  Rig r;
  r.networks.setRev(3);
  r.net.replies.push_back({200, R"({"accepted":[],"networks_rev":5})", 300});
  SyncResult s = r.run();
  CHECK(!s.networksReplaced);
  CHECK_EQ(r.networks.rev(), 3u);
  CHECK_EQ(r.networks.size(), 1u);
  // And a list without a revision is not applied either.
  r.net.replies.push_back({200, R"({"accepted":[],"networks":[]})", 300});
  s = r.run();
  CHECK(!s.networksReplaced);
  CHECK_EQ(r.networks.size(), 1u);
  // An empty list with its revision forgets them all.
  r.net.replies.push_back({200, R"({"accepted":[],"networks_rev":6,"networks":[]})", 300});
  s = r.run();
  CHECK(s.networksReplaced);
  CHECK(r.networks.empty());
  CHECK_EQ(r.networks.rev(), 6u);
}

TEST(a_list_longer_than_eight_keeps_the_newest_eight) {
  Rig r;
  std::string list = R"({"accepted":[],"networks_rev":2,"networks":[)";
  for (int i = 0; i < 10; i++) list += (i ? "," : "") + std::string(R"({"ssid":"Net )") + std::to_string(i) + R"(","password":"password"})";
  r.net.replies.push_back({200, list + "]}", 300});
  r.run();
  CHECK_EQ(r.networks.size(), 8u);
  CHECK_EQ(std::string(r.networks[7].ssid), std::string("Net 7"));
}

TEST(unpaired_from_the_app_still_uploads_every_walk_and_says_so) {
  Rig r;
  AcceptingNetwork net(r.t);
  net.ntpEpoch = r.t.epoch;
  net.extra = R"(,"paired":false,"networks_rev":7,"networks":[])";
  r.addWalks(25);
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(s.unpaired);
  CHECK_EQ(s.uploaded, 25u);
  CHECK_EQ(net.bodies.size(), 2u);
  CHECK(!s.networksReplaced);  // the caller forgets them, with the token
  CHECK_EQ(r.networks.size(), 1u);
}

namespace {

// A backend that takes every finished day it is sent, and today too.
class DayNetwork : public fake::Network {
 public:
  using fake::Network::Network;
  int postIngest(const std::string& body, const char*, uint32_t, std::string& response) override {
    bodies.push_back(body);
    waitMs(800);
    JsonDocument req;
    deserializeJson(req, body);
    std::string taken, turnedDown;
    for (JsonObject d : req["days"].as<JsonArray>()) {
      std::string day = d["day"].as<const char*>();
      std::string& list = day == reject ? turnedDown : taken;
      if (day == reject) {
        if (!list.empty()) list += ",";
        list += "{\"day\":\"" + day + "\",\"reason\":\"no\"}";
      } else if (!ignore) {
        if (!list.empty()) list += ",";
        list += "\"" + day + "\"";
      }
    }
    response = R"({"accepted":[],"accepted_days":[)" + taken + R"(],"rejected_days":[)" + turnedDown +
               R"(],"config":{"stride_m":0.7,"tz":"America/Los_Angeles"}})";
    return 200;
  }
  std::string reject;   // a day the backend turns down
  bool ignore = false;  // takes none of the others
};

size_t daysIn(const std::string& body) {
  JsonDocument d;
  deserializeJson(d, body);
  return d["days"].size();
}

struct CatRig : Rig {
  std::unique_ptr<StepLog> log = std::make_unique<StepLog>();
  DayNetwork days{t};
  CatRig() {
    days.ntpEpoch = t.epoch;
    ctx.days = log.get();
  }
  LocalNow now(int32_t dayOffset = 0, int hour = 12) {
    int32_t today = localDay(t.epoch, clock.offsetS);
    int64_t local = static_cast<int64_t>(today + dayOffset) * 86400 + hour * 3600;
    return LocalNow{static_cast<uint32_t>(local - clock.offsetS), clock.offsetS, true};
  }
  // `n` finished days before today, then today with `todaySteps`.
  void fill(int n, uint32_t todaySteps) {
    for (int i = n; i > 0; i--) {
      log->settle(now(-i), 10000);
      log->add(1000u * static_cast<uint32_t>(i), now(-i));
    }
    log->settle(now(0, 0), 10000);
    log->add(todaySteps, now(0, 0));
  }
  SyncResult runDays() { return runSync(days, clock, queue, config, networks, ctx); }
};

}  // namespace

TEST(a_cat_sync_sends_today_and_every_finished_day_then_keeps_only_today) {
  CatRig r;
  r.fill(25, 640);
  CHECK_EQ(r.log->pendingCount(), 25u);
  SyncResult s = r.runDays();
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK_EQ(r.days.bodies.size(), 2u);
  CHECK_EQ(daysIn(r.days.bodies[0]), kDaysPerRequest);  // today and 19 finished days
  CHECK_EQ(daysIn(r.days.bodies[1]), 6u);               // the other 6, not today again
  JsonDocument first;
  deserializeJson(first, r.days.bodies[0]);
  CHECK_EQ(first["days"][0]["steps"].as<int>(), 640);
  CHECK_EQ(first["days"][1]["steps"].as<int>(), 25000);  // the oldest first
  CHECK_EQ(s.daysUploaded, 25u);
  CHECK(s.daysChanged);
  CHECK_EQ(r.log->pendingCount(), 0u);
  CHECK_EQ(r.log->today().steps, 640u);  // still counting
  // Next time only today goes up.
  r.days.bodies.clear();
  s = r.runDays();
  CHECK_EQ(r.days.bodies.size(), 1u);
  CHECK_EQ(daysIn(r.days.bodies[0]), 1u);
  CHECK(!s.daysChanged);
}

TEST(a_rejected_day_leaves_the_log_and_an_unanswered_one_waits) {
  CatRig r;
  r.fill(3, 10);
  char bad[kDayTextLen];
  formatDay(r.log->pending(1).day, bad);
  r.days.reject = bad;
  r.days.ignore = true;
  SyncResult s = r.runDays();
  CHECK_EQ(r.days.bodies.size(), 1u);  // the others aren't sent twice in one sync
  CHECK_EQ(s.daysDropped, 1u);
  CHECK_EQ(s.daysUploaded, 0u);
  CHECK_EQ(r.log->pendingCount(), 2u);
  CHECK_EQ(r.log->pending(0).steps, 3000u);
  CHECK_EQ(r.log->pending(1).steps, 1000u);
}

TEST(steps_counted_with_no_clock_go_up_dated_by_the_servers_time) {
  CatRig r;
  r.clock.isValid = false;
  r.days.ntpAfterMs = -1;  // NTP blocked: the first response's server_epoch has to do
  r.log->add(500, LocalNow{0, 0, false});
  struct ServerTime : DayNetwork {
    using DayNetwork::DayNetwork;
    uint32_t epoch = 0;
    int postIngest(const std::string& body, const char* token, uint32_t ms, std::string& response) override {
      int status = DayNetwork::postIngest(body, token, ms, response);
      response.insert(response.size() - 1, ",\"server_epoch\":" + std::to_string(epoch));
      return status;
    }
  } net(r.t);
  net.ntpAfterMs = -1;
  net.epoch = r.t.epoch;
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.clockSet);
  CHECK_EQ(net.bodies.size(), 2u);
  CHECK_EQ(daysIn(net.bodies[0]), 0u);  // no date for them yet
  JsonDocument d;
  deserializeJson(d, net.bodies[1]);
  char today[kDayTextLen];
  formatDay(localDay(r.t.epoch, r.clock.offsetS), today);
  CHECK_EQ(std::string(d["days"][0]["day"].as<const char*>()), std::string(today));
  CHECK_EQ(d["days"][0]["steps"].as<int>(), 500);
  CHECK_EQ(r.log->undated(), 0u);
}

TEST(a_dog_sync_sends_no_days) {
  Rig r;
  AcceptingNetwork net(r.t);
  SyncResult s = runSync(net, r.clock, r.queue, r.config, r.networks, r.ctx);
  CHECK(s.outcome == SyncOutcome::Ok);
  CHECK(net.bodies[0].find("\"days\"") == std::string::npos);
}

TEST(the_pet_the_goal_and_the_nudge_hour_come_down_with_the_config) {
  Rig r;
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat","name":null,"step_goal":12000,"nudge_hour":0}})", 300});
  SyncResult s = r.run();
  CHECK(s.configChanged);
  CHECK(s.petChanged);
  CHECK(r.config.pet == Pet::Cat);
  CHECK_EQ(std::string(r.config.petName), std::string("Waymond"));  // never Luna on a cat
  CHECK_EQ(r.config.stepGoal, 12000u);
  CHECK_EQ(r.config.nudgeHour, 0);
  // The same again is no change; nonsense is ignored.
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat","step_goal":12000,"nudge_hour":0}})", 300});
  s = r.run();
  CHECK(!s.configChanged);
  CHECK(!s.petChanged);
  for (const char* odd : {R"("step_goal":999)", R"("step_goal":50001)", R"("nudge_hour":24)", R"("nudge_hour":-1)",
                          R"("pet":"fish")", R"("pet":null)"}) {
    r.net.replies.push_back({200, std::string(R"({"accepted":[],"config":{)") + odd + "}}", 300});
    CHECK(!r.run().configChanged);
  }
  CHECK(r.config.pet == Pet::Cat);
  CHECK_EQ(r.config.stepGoal, 12000u);
  CHECK_EQ(r.config.nudgeHour, 0);
  // A name the app gave stays when the pet changes.
  strcpy(r.config.petName, "Mochi");
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"dog"}})", 300});
  CHECK(r.run().petChanged);
  CHECK_EQ(std::string(r.config.petName), std::string("Mochi"));
}
