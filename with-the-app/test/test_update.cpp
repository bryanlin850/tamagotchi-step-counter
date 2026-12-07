// Updates over Wi-Fi (ota.h) on fake hardware: the state kept in flash, the installer's download
// into the spare slot (resumed, restarted, checked), and the app around it: the banner, the page,
// the battery advice, an install to its restart, the new build's probation and an update undone.
// LUNA_SCREENS_DIR writes the update screens as .ppm files, as test_screens.cpp does.
#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>

#include <memory>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/screens.h"
#include "../catwalk_egg/src/core/test_hook.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

// A firmware file whose bytes say where they are, so a misplaced piece fails the check.
std::string firmwareFile(size_t size, uint8_t seed = 1) {
  std::string f(size, '\0');
  for (size_t i = 0; i < size; i++) f[i] = static_cast<char>((i * 31 + seed + (i >> 12)) & 0xff);
  return f;
}

OtaOffer offerFor(const std::string& file, uint32_t build = 412, const char* version = "0.4.0") {
  OtaOffer o;
  o.build = build;
  snprintf(o.version, sizeof(o.version), "%s", version);
  o.size = static_cast<uint32_t>(file.size());
  sha256(reinterpret_cast<const uint8_t*>(file.data()), file.size(), o.sha256);
  snprintf(o.notes, sizeof(o.notes), "New toys");
  return o;
}

std::string offerJson(const OtaOffer& o, bool withUrl) {
  char sha[2 * kSha256Bytes + 1];
  sha256Hex(o.sha256, sha);
  char buf[512];
  snprintf(buf, sizeof(buf), R"(,"firmware":{"version":"%s","build":%lu,"size":%lu,"sha256":"%s","notes":"%s"%s})",
           o.version, static_cast<unsigned long>(o.build), static_cast<unsigned long>(o.size), sha, o.notes,
           withUrl ? R"(,"url":"https://example.supabase.co/storage/v1/object/sign/firmware/fw.bin?token=t")" : "");
  return buf;
}

// The backend: accepts every walk, takes the request's ota (ota_ok) unless firmwareDown, and then
// offers `offer` when it has one (the link only to a sync that asks for it, unless noLink).
class Backend : public fake::Network {
 public:
  using fake::Network::Network;
  int postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) override {
    if (failNext > 0) {
      failNext--;
      bodies.push_back(body);
      tokens.emplace_back(token);
      waitMs(500);
      return 503;
    }
    if (!replies.empty()) return fake::Network::postIngest(body, token, timeoutMs, response);
    bodies.push_back(body);
    tokens.emplace_back(token);
    waitMs(500);
    JsonDocument req;
    deserializeJson(req, body);
    std::string ids;
    for (JsonObject w : req["walks"].as<JsonArray>()) {
      if (!ids.empty()) ids += ",";
      ids += "\"" + std::string(w["walk_id"].as<const char*>()) + "\"";
    }
    response = "{\"accepted\":[" + ids + "],\"rejected\":[],\"config\":{\"stride_m\":0.7,\"tz\":\"America/Los_Angeles\"}";
    if (!req["ota"].isNull() && !firmwareDown) {
      response += ",\"ota_ok\":true";
      if (offer.valid()) response += offerJson(offer, (req["ota"]["install"] | false) && !noLink);
    }
    response += "}";
    return 200;
  }
  JsonDocument sent(size_t i) const {
    JsonDocument d;
    deserializeJson(d, bodies.at(i));
    return d;
  }
  JsonDocument lastSent() const { return sent(bodies.size() - 1); }

  OtaOffer offer;
  int failNext = 0;           // syncs that get a 503
  bool firmwareDown = false;  // egg_firmware fails: a 200 without ota_ok or an offer
  bool noLink = false;        // the signed link fails: the offer without its url
};

// Where to tap.
struct At {
  int x, y;
};
constexpr At kBanner{120, 40}, kPetArea{120, 150}, kMenuKey{40, 250}, kDogUpdateTile{180, 166}, kCatUpdateTile{60, 175},
    kLeft{40, 250}, kRight{200, 250};

struct Rig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  Backend net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  fake::Slot slot;
  bool hasSlot = true;
  uint32_t build = 300;
  const char* firmware = "0.3.0";
  bool driveLog = false;
  bool cuttable = false;  // the update test hook's Wi-Fi, which can be cut (test_hook.h)
  std::unique_ptr<CuttableNetwork> cut;
  std::unique_ptr<App> app;

  explicit Rig(Pet pet = Pet::Dog) {
    net.ntpEpoch = t.epoch;
    storage.pair();
    if (pet == Pet::Cat) storage.makeCat();
    else storage.makeDog();
    storage.lastCheckIn = t.epoch;  // checked in just now: no quiet check-in of its own
  }
  std::unique_ptr<App> make() {
    cut = std::make_unique<CuttableNetwork>(net);
    Network& n = cuttable ? static_cast<Network&>(*cut) : net;
    AppDeps deps{clock, steps, storage, n, radio, board, ui, hasSlot ? &slot : nullptr};
    Identity id{"dogtama-7f3a", firmware, {}, "3c8427e17f3a", driveLog, build};
    return std::make_unique<App>(deps, id);
  }
  void boot() {
    app = make();
    app->begin(t.ms, true);
    run(500);
  }
  void run(uint32_t ms, bool boot = false, bool pwr = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{boot, pwr};
      if (app->touchActive()) in.touch = touch;
      app->update(t.ms, in);
    }
  }
  void tap(At a) {
    run(80, false, false, Touch{true, static_cast<int16_t>(a.x), static_cast<int16_t>(a.y)});
    run(100);
  }
  // PWR held a second and let go: a sync.
  void sync() {
    run(1200, false, true);
    run(500);
  }
  // Until the install gets where it is going (or a minute passes).
  void runUntil(Mode m, uint32_t maxMs = 60000) {
    for (uint32_t i = 0; i < maxMs && app->mode() != m; i += 10) run(10);
  }
  void runUntilStage(UpdateStage s, uint32_t maxMs = 60000) {
    for (uint32_t i = 0; i < maxMs && !(ui.last == "update" && ui.update.stage == s); i += 10) run(10);
  }
  Mode mode() const { return app->mode(); }
  // An offer the egg heard of at a sync.
  void offered(const std::string& file) {
    net.offer = offerFor(file);
    net.file = file;
    sync();
  }
};

}  // namespace

// ---------------------------------------------------------------- the state in flash

TEST(the_update_state_survives_flash) {
  OtaState a;
  a.offer = offerFor(firmwareFile(1000));
  a.laterUntil = 1793086400;
  a.partBuild = 412;
  memcpy(a.partSha, a.offer.sha256, sizeof(a.partSha));
  a.partSlot = 1;
  a.partBytes = 262144;
  a.installBuild = 412;
  a.installFrom = 300;
  a.failedBuild = 411;
  a.failedError = OtaError::Crashed;
  uint8_t blob[OtaState::kBlobBytes + 16] = {};
  size_t n = a.serialize(blob, sizeof(blob));
  CHECK_EQ(n, OtaState::kBlobBytes);
  OtaState b;
  CHECK(b.deserialize(blob, n));
  CHECK(b.offer.sameAs(a.offer));
  CHECK_EQ(b.laterUntil, a.laterUntil);
  CHECK_EQ(b.partBytes, 262144u);
  CHECK_EQ(b.partSlot, 1);
  CHECK_EQ(b.installBuild, 412u);
  CHECK_EQ(b.installFrom, 300u);
  CHECK_EQ(b.failedBuild, 411u);
  CHECK(b.failedError == OtaError::Crashed);
  // A later build's longer blob still reads (after an update is undone); a cut one doesn't.
  CHECK(b.deserialize(blob, n + 16));
  OtaState c;
  CHECK(!c.deserialize(blob, n - 1));
  CHECK(!c.offer.valid());
  CHECK_EQ(a.serialize(blob, OtaState::kBlobBytes - 1), 0u);
  blob[0] ^= 1;  // not ours
  CHECK(!c.deserialize(blob, n));
}

TEST(the_banner_shows_for_a_newer_build_until_later) {
  OtaState st;
  CHECK(st.notice(300, 1793000000, true) == UpdateNotice::None);
  OtaOffer o = offerFor(firmwareFile(1000));
  CHECK(st.takeOffer(&o, 300));
  CHECK(!st.takeOffer(&o, 300));  // the same again: nothing changed
  CHECK(st.notice(300, 1793000000, true) == UpdateNotice::Banner);
  CHECK(st.notice(412, 1793000000, true) == UpdateNotice::None);  // running it already
  st.laterUntil = 1793000000 + OtaState::kLaterS;
  CHECK(st.notice(300, 1793000000, true) == UpdateNotice::Badge);
  CHECK(st.notice(300, 1793000000, false) == UpdateNotice::Banner);  // no clock: LATER can't count
  CHECK(st.notice(300, 1793000000 + OtaState::kLaterS, true) == UpdateNotice::Banner);  // the day is up
  // The same build with new notes keeps LATER; a newer build shows the banner again.
  OtaOffer notes = o;
  snprintf(notes.notes, sizeof(notes.notes), "Fixes");
  CHECK(st.takeOffer(&notes, 300));
  CHECK(st.notice(300, 1793000000, true) == UpdateNotice::Badge);
  OtaOffer newer = offerFor(firmwareFile(1000), 413, "0.4.1");
  CHECK(st.takeOffer(&newer, 300));
  CHECK(st.notice(300, 1793000000, true) == UpdateNotice::Banner);
  // No offer at all: forgotten. One for a build the egg has or passed: forgotten too.
  CHECK(st.takeOffer(nullptr, 300));
  CHECK(!st.offer.valid());
  CHECK(!st.takeOffer(&o, 412));
  CHECK(!st.offer.valid());
}

TEST(the_battery_says_whether_to_update) {
  CHECK(updatePower(100, true) == UpdatePower::Plugged);
  CHECK(updatePower(5, true) == UpdatePower::Plugged);
  CHECK(updatePower(-1, false) == UpdatePower::Ok);  // nothing to read: on USB
  CHECK(updatePower(50, false) == UpdatePower::Ok);
  CHECK(updatePower(49, false) == UpdatePower::Low);
  CHECK(updatePower(25, false) == UpdatePower::Low);
  CHECK(updatePower(24, false) == UpdatePower::TooLow);
  CHECK(updatePower(0, false) == UpdatePower::TooLow);
}

TEST(error_codes_are_the_contracts) {
  CHECK_EQ(std::string(otaErrorCode(OtaError::None)), std::string(""));
  CHECK_EQ(std::string(otaErrorCode(OtaError::RolledBack)), std::string("rolled_back"));
  CHECK_EQ(std::string(otaErrorCode(OtaError::Crashed)), std::string("crashed"));
  CHECK_EQ(std::string(otaErrorCode(OtaError::TooBig)), std::string("too_big"));
  CHECK_EQ(std::string(otaErrorCode(OtaError::NoWifi)), std::string("no_wifi"));
}

TEST(sha256_in_pieces_is_sha256_at_once) {
  const std::string f = firmwareFile(70001);
  uint8_t whole[kSha256Bytes], pieces[kSha256Bytes];
  sha256(reinterpret_cast<const uint8_t*>(f.data()), f.size(), whole);
  Sha256 h;
  for (size_t at = 0, n = 1; at < f.size(); at += n, n = n * 3 % 997 + 1)
    h.add(reinterpret_cast<const uint8_t*>(f.data()) + at, std::min(n, f.size() - at));
  h.finish(pieces);
  CHECK(memcmp(whole, pieces, kSha256Bytes) == 0);
  char hex[2 * kSha256Bytes + 1];
  sha256Hex(whole, hex);
  uint8_t back[kSha256Bytes];
  CHECK(parseSha256Hex(hex, back));
  CHECK(memcmp(whole, back, kSha256Bytes) == 0);
  CHECK(!parseSha256Hex("12", back));
}

// ---------------------------------------------------------------- the installer

namespace {

struct InstallRig {
  fake::FakeTime t;
  fake::Network net{t};
  fake::Storage storage;
  fake::Slot slot;
  OtaState st;
  OtaInstaller inst;
  std::string file;
  OtaOffer offer;

  explicit InstallRig(size_t size = 600 * 1024) : file(firmwareFile(size)), offer(offerFor(file)) {
    net.file = file;
    net.connected = true;  // the sync before it kept Wi-Fi on
  }
  void begin() { inst.begin(offer, "https://example.invalid/fw.bin", st, slot, storage, t.ms); }
  OtaInstaller::Stage runFor(uint32_t ms, bool batteryOk = true) {
    OtaInstaller::Stage s = inst.stage();
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      s = inst.step(net, 120, batteryOk);
      if (s != OtaInstaller::Stage::Downloading && s != OtaInstaller::Stage::Verifying) break;
    }
    return s;
  }
  bool slotHolds(const std::string& f) const { return memcmp(slot.spare.data(), f.data(), f.size()) == 0; }
};

}  // namespace

TEST(a_download_goes_into_the_spare_slot_and_checks_out) {
  InstallRig r;
  r.begin();
  CHECK(r.inst.stage() == OtaInstaller::Stage::Downloading);
  CHECK(r.runFor(60000) == OtaInstaller::Stage::Ready);
  CHECK(r.slotHolds(r.file));
  CHECK_EQ(r.slot.badOps, 0);  // every byte erased before it was written
  CHECK_EQ(r.net.opens.size(), 1u);
  CHECK_EQ(r.net.opens[0].second, 0u);
  // The progress went to flash a whole kSaveEvery at a time, and the whole file at the end.
  CHECK_EQ(r.storage.ota().partBytes, static_cast<uint32_t>(r.file.size()));
  CHECK_EQ(r.storage.ota().partBuild, 412u);
}

TEST(a_dropped_connection_carries_on_from_the_last_byte_in_flash) {
  InstallRig r;
  r.net.dropAfter = 100000;
  r.net.dropsLeft = 3;
  r.begin();
  CHECK(r.runFor(60000) == OtaInstaller::Stage::Ready);
  CHECK(r.slotHolds(r.file));
  CHECK_EQ(r.net.opens.size(), 4u);
  // Each try asks from where flash got to: whole chunks, never more than came.
  for (size_t i = 1; i < r.net.opens.size(); i++) {
    CHECK(r.net.opens[i].second > r.net.opens[i - 1].second);
    CHECK_EQ(r.net.opens[i].second % OtaInstaller::kChunk, 0u);
  }
  CHECK(r.net.downloaded < r.file.size() + 3 * OtaInstaller::kChunk);  // not fetched again from the start
}

TEST(a_power_cut_resumes_from_the_progress_saved_in_flash) {
  InstallRig r;
  r.begin();
  // Part of the way, then the battery goes: only what flash holds survives.
  for (int i = 0; i < 200 && r.inst.done() < 400 * 1024; i++) {
    r.t.advance(10);
    r.inst.step(r.net, 120, true);
  }
  const uint32_t saved = r.storage.ota().partBytes;
  CHECK_EQ(saved, OtaInstaller::kSaveEvery);
  // The next switch-on: a new installer from the state in flash. Junk past the mark (a half-written
  // block) is erased again before use.
  memset(r.slot.spare.data() + saved, 0x00, 4096);
  OtaInstaller again;
  OtaState st = r.storage.ota();
  r.net.opens.clear();
  again.begin(r.offer, "https://example.invalid/fw.bin", st, r.slot, r.storage, r.t.ms);
  CHECK_EQ(again.done(), saved);
  OtaInstaller::Stage s = again.stage();
  for (int i = 0; i < 2000 && (s == OtaInstaller::Stage::Downloading || s == OtaInstaller::Stage::Verifying); i++) {
    r.t.advance(10);
    s = again.step(r.net, 120, true);
  }
  CHECK(s == OtaInstaller::Stage::Ready);
  CHECK_EQ(r.net.opens.at(0).second, saved);
  CHECK(r.slotHolds(r.file));
}

TEST(a_different_build_in_flash_starts_over) {
  InstallRig r;
  r.st.partBuild = 411;
  r.st.partBytes = OtaInstaller::kSaveEvery;
  r.st.partSlot = r.slot.spareIndex();
  r.begin();
  CHECK_EQ(r.inst.done(), 0u);
  CHECK_EQ(r.storage.ota().partBuild, 412u);
  // Another slot (the egg runs from the other one now) starts over too.
  InstallRig s;
  s.st.partBuild = 412;
  memcpy(s.st.partSha, s.offer.sha256, sizeof(s.st.partSha));
  s.st.partBytes = OtaInstaller::kSaveEvery;
  s.st.partSlot = 0;
  s.begin();
  CHECK_EQ(s.inst.done(), 0u);
}

TEST(a_server_that_ignores_the_range_sends_it_all_again) {
  InstallRig r;
  r.net.dropAfter = 300000;
  r.net.dropsLeft = 1;
  r.net.ignoreRange = true;
  r.begin();
  CHECK(r.runFor(60000) == OtaInstaller::Stage::Ready);
  CHECK(r.slotHolds(r.file));
  CHECK_EQ(r.slot.badOps, 0);
}

TEST(a_download_that_doesnt_check_out_is_thrown_away) {
  InstallRig r;
  r.net.file[123456] ^= 0x40;  // what came isn't what the backend hashed
  r.begin();
  CHECK(r.runFor(60000) == OtaInstaller::Stage::Failed);
  CHECK(r.inst.error() == OtaError::Verify);
  CHECK_EQ(r.storage.ota().partBytes, 0u);  // the next try fetches it all again
  CHECK_EQ(r.storage.ota().partBuild, 0u);
}

TEST(what_cant_be_installed_fails_at_once) {
  InstallRig big;
  big.slot.spare.resize(500 * 1024);
  big.begin();
  CHECK(big.inst.stage() == OtaInstaller::Stage::Failed);
  CHECK(big.inst.error() == OtaError::TooBig);
  CHECK(big.net.opens.empty());

  InstallRig none;
  none.slot.spare.clear();
  none.begin();
  CHECK(none.inst.error() == OtaError::NoSlot);

  InstallRig wrongSize;
  wrongSize.net.lengthOff = 10;  // the server's file isn't the one described
  wrongSize.begin();
  CHECK(wrongSize.runFor(60000) == OtaInstaller::Stage::Failed);
  CHECK(wrongSize.inst.error() == OtaError::Server);

  InstallRig gone;
  gone.net.status = 404;
  gone.begin();
  CHECK(gone.runFor(60000) == OtaInstaller::Stage::Failed);
  CHECK(gone.inst.error() == OtaError::Server);
  CHECK_EQ(gone.net.opens.size(), static_cast<size_t>(OtaInstaller::kMaxTries));
}

TEST(a_connection_that_brings_nothing_is_given_up_on) {
  InstallRig r;
  r.net.stall = true;
  r.begin();
  CHECK(r.runFor(10 * 60000) == OtaInstaller::Stage::Failed);
  CHECK(r.inst.error() == OtaError::Download);
  CHECK_EQ(r.net.opens.size(), static_cast<size_t>(OtaInstaller::kMaxTries));
}

TEST(lost_wifi_waits_for_the_caller_to_join_again) {
  InstallRig r;
  r.net.dropAfter = 200000;
  r.net.dropsLeft = 1;
  r.net.dropWifi = true;
  r.begin();
  CHECK(r.runFor(60000) == OtaInstaller::Stage::NeedWifi);
  r.net.connected = true;
  r.inst.wifiBack(r.t.ms);
  CHECK(r.runFor(60000) == OtaInstaller::Stage::Ready);
  CHECK(r.slotHolds(r.file));
}

TEST(a_low_battery_or_stop_ends_it_and_keeps_the_progress) {
  InstallRig r;
  r.begin();
  for (int i = 0; i < 200 && r.inst.done() < 300 * 1024; i++) {
    r.t.advance(10);
    r.inst.step(r.net, 120, true);
  }
  CHECK(r.inst.step(r.net, 120, false) == OtaInstaller::Stage::Failed);
  CHECK(r.inst.error() == OtaError::Battery);
  CHECK_EQ(r.storage.ota().partBytes, OtaInstaller::kSaveEvery);

  InstallRig s;
  s.begin();
  s.runFor(30);
  s.inst.stop(s.net);
  CHECK(s.inst.stage() == OtaInstaller::Stage::Failed);
  CHECK(s.inst.error() == OtaError::Stopped);
  CHECK_EQ(s.net.closes, 1);

  InstallRig f;
  f.slot.failWrites = true;
  f.begin();
  CHECK(f.runFor(60000) == OtaInstaller::Stage::Failed);
  CHECK(f.inst.error() == OtaError::Flash);
}

// ---------------------------------------------------------------- the app

TEST(an_offer_at_a_sync_puts_up_the_banner) {
  Rig r;
  r.boot();
  CHECK(r.ui.idle.update == UpdateNotice::None);
  r.offered(firmwareFile(300 * 1024));
  JsonDocument sent = r.net.lastSent();
  CHECK_EQ(sent["ota"]["build"].as<int>(), 300);
  CHECK_EQ(std::string(sent["ota"]["variant"].as<const char*>()), std::string("standard"));
  CHECK_EQ(sent["ota"]["slot"].as<uint32_t>(), 3u * 1024 * 1024);
  CHECK(sent["ota"]["install"].isNull());
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.idle.update == UpdateNotice::Banner);
  CHECK_EQ(r.storage.ota().offer.build, 412u);
  // MENU has NEW on its UPDATE.
  r.tap(kMenuKey);
  CHECK(r.mode() == Mode::Menu);
  CHECK(r.ui.menu.updateReady);
}

TEST(the_banner_opens_update_and_later_puts_it_away_for_a_day) {
  Rig r;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  r.tap(kPetArea);  // the pet, below the banner, is still the pet
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.keys.back() == Key::Pet);
  r.tap(kBanner);
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Offer);
  CHECK_EQ(std::string(r.ui.update.version), std::string("0.4.0"));
  CHECK_EQ(std::string(r.ui.update.notes), std::string("New toys"));
  CHECK(r.ui.update.power == UpdatePower::Ok);
  r.tap(kLeft);  // LATER
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.idle.update == UpdateNotice::Badge);
  r.tap(kBanner);  // no banner: the pet
  CHECK(r.mode() == Mode::Idle);
  // MENU still has it, and its UPDATE opens the page.
  r.tap(kMenuKey);
  CHECK(r.ui.menu.updateReady);
  r.tap(kDogUpdateTile);
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Offer);
  r.tap(kLeft);
  CHECK(r.mode() == Mode::Menu);  // back where it came from
  // A day later the banner is back.
  r.t.epoch += OtaState::kLaterS;
  r.run(30000);
  r.run(100, true);  // BOOT lights the dark screen
  r.run(100);
  CHECK(r.ui.last == "idle");
  CHECK(r.ui.idle.update == UpdateNotice::Banner);
}

TEST(a_withdrawn_offer_takes_the_banner_down) {
  Rig r;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  CHECK(r.ui.idle.update == UpdateNotice::Banner);
  r.net.offer = OtaOffer();
  r.sync();
  CHECK(r.ui.idle.update == UpdateNotice::None);
  CHECK(!r.storage.ota().offer.valid());
}

TEST(a_development_build_is_never_offered_one) {
  Rig r;
  r.build = 0;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  CHECK(r.ui.idle.update == UpdateNotice::None);
  CHECK_EQ(r.net.lastSent()["ota"]["build"].as<int>(), 0);
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  CHECK(r.ui.update.stage == UpdateStage::UpToDate);
  CHECK(r.ui.update.devBuild);
  r.tap(kRight);  // no CHECK on a development build
  CHECK_EQ(r.ui.update.checking, false);
}

TEST(an_egg_with_one_app_slot_says_it_needs_usb_once_more) {
  Rig r;
  r.hasSlot = false;
  r.boot();
  r.sync();
  CHECK_EQ(r.net.lastSent()["ota"]["slot"].as<int>(), 0);
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  CHECK(r.ui.update.stage == UpdateStage::NoSlot);
}

TEST(check_asks_the_backend_on_the_spot) {
  Rig r;
  r.boot();
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  CHECK(r.ui.update.stage == UpdateStage::UpToDate);
  CHECK(!r.ui.update.checked);
  const size_t before = r.net.bodies.size();
  r.net.offer = offerFor(firmwareFile(300 * 1024));
  r.tap(kRight);  // CHECK
  CHECK_EQ(r.net.bodies.size(), before + 1);
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Offer);  // there is one now
  // Withdrawn at the next sync, then no Wi-Fi for CHECK: it says so.
  r.net.offer = OtaOffer();
  r.tap(kLeft);
  r.sync();
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  CHECK(r.ui.update.stage == UpdateStage::UpToDate);
  r.net.wifiUp = false;
  r.tap(kRight);
  CHECK(r.ui.update.stage == UpdateStage::UpToDate);
  CHECK(r.ui.update.checked);
  CHECK(r.ui.update.checkOutcome == SyncOutcome::NoWifi);
}

TEST(update_installs_and_restarts_into_the_new_build) {
  Rig r;
  r.boot();
  const std::string file = firmwareFile(600 * 1024);
  r.offered(file);
  r.tap(kBanner);
  r.tap(kRight);  // UPDATE
  CHECK(r.mode() == Mode::Updating);
  r.runUntilStage(UpdateStage::Restarting);
  CHECK(r.ui.update.stage == UpdateStage::Restarting);
  // The sync before it asked for the link and kept Wi-Fi on for the download.
  JsonDocument ask = r.net.lastSent();
  CHECK(ask["ota"]["install"].as<bool>());
  CHECK_EQ(r.net.opens.size(), 1u);
  CHECK(r.net.opens[0].first.rfind("https://example.supabase.co/", 0) == 0);
  CHECK(memcmp(r.slot.spare.data(), file.data(), file.size()) == 0);
  CHECK_EQ(r.slot.activations, 1);
  CHECK(!r.net.connected);  // the radio is off before the restart
  const OtaState st = r.storage.ota();
  CHECK_EQ(st.installBuild, 412u);
  CHECK_EQ(st.installFrom, 300u);
  CHECK_EQ(st.partBuild, 0u);
  CHECK_EQ(r.slot.restarts, 0);
  r.run(App::kRestartShowMs + 100);
  CHECK(r.slot.restarts >= 1);
  // It stayed lit the whole way.
  CHECK(r.board.backlight);
}

TEST(the_new_build_confirms_itself_with_a_sync) {
  Rig r;
  r.build = 412;
  r.firmware = "0.4.0";
  OtaState st;
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.slot.probation = true;
  r.boot();
  CHECK(r.mode() == Mode::Updating || r.mode() == Mode::Update);
  r.runUntil(Mode::Update);
  CHECK_EQ(r.slot.confirms, 1);
  CHECK(r.ui.update.stage == UpdateStage::Done);
  CHECK_EQ(std::string(r.ui.update.version), std::string("0.4.0"));
  CHECK_EQ(r.storage.ota().installBuild, 0u);
  CHECK_EQ(r.net.lastSent()["ota"]["build"].as<int>(), 412);
  r.tap(kRight);  // OK is the whole bar
  CHECK(r.mode() == Mode::Idle);
}

TEST(a_new_build_that_cant_sync_goes_back) {
  Rig r;
  r.build = 412;
  r.slot.probation = true;
  r.net.wifiUp = false;
  r.boot();
  r.run(App::kConfirmTries * (App::kConfirmRetryMs + 20000));
  CHECK_EQ(r.slot.confirms, 0);
  CHECK_EQ(r.slot.rollbacks, 1);
  CHECK_EQ(r.net.connects, App::kConfirmTries);
}

TEST(a_backend_hiccup_on_probation_is_tried_again) {
  Rig r;
  r.build = 412;
  r.slot.probation = true;
  r.net.failNext = 2;  // both requests of the first try
  r.boot();
  r.runUntil(Mode::Update, 3 * (App::kConfirmRetryMs + 20000));
  CHECK_EQ(r.slot.confirms, 1);
  CHECK_EQ(r.slot.rollbacks, 0);
}

TEST(the_firmware_before_says_the_update_was_undone) {
  Rig r;
  OtaState st;
  st.offer = offerFor(firmwareFile(1000));
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.net.offer = st.offer;
  const size_t before = r.net.bodies.size();
  r.boot();  // build 300, running again
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Undone);
  CHECK(r.ui.update.error == OtaError::RolledBack);
  CHECK_EQ(r.storage.ota().installBuild, 0u);
  // The report went up straight away, with the page up, and the page says so.
  CHECK_EQ(r.net.bodies.size(), before + 1);
  JsonDocument sent = r.net.lastSent();
  CHECK_EQ(sent["ota"]["failed"]["build"].as<int>(), 412);
  CHECK_EQ(std::string(sent["ota"]["failed"]["error"].as<const char*>()), std::string("rolled_back"));
  CHECK(r.ui.update.report == UpdateReport::Sent);
  CHECK(r.ui.update.stage == UpdateStage::Undone);
  r.tap(kLeft);  // OK
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.idle.update == UpdateNotice::Badge);  // not pushed again straight away
  // Once.
  r.sync();
  CHECK(r.net.lastSent()["ota"]["failed"].isNull());
}

TEST(a_report_that_cant_go_up_now_goes_with_the_next_sync) {
  Rig r;
  OtaState st;
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.net.wifiUp = false;
  r.boot();
  CHECK(r.ui.update.stage == UpdateStage::Undone);
  CHECK(r.ui.update.report == UpdateReport::Later);
  r.tap(kLeft);  // OK
  r.net.wifiUp = true;
  r.sync();
  CHECK_EQ(std::string(r.net.lastSent()["ota"]["failed"]["error"].as<const char*>()), std::string("rolled_back"));
  r.sync();
  CHECK(r.net.lastSent()["ota"]["failed"].isNull());
}

TEST(a_report_the_backend_couldnt_log_goes_with_the_next_sync) {
  Rig r;
  OtaState st;
  st.offer = offerFor(firmwareFile(1000));
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.net.offer = st.offer;
  r.net.firmwareDown = true;  // a 200, but egg_firmware failed: no ota_ok
  r.boot();
  CHECK(r.ui.update.stage == UpdateStage::Undone);
  CHECK(r.ui.update.report == UpdateReport::Later);
  CHECK_EQ(r.storage.ota().failedBuild, 412u);
  CHECK(r.storage.ota().offer.valid());  // no answer about updates: the offer stays
  r.tap(kLeft);  // OK
  r.sync();
  CHECK_EQ(std::string(r.net.lastSent()["ota"]["failed"]["error"].as<const char*>()), std::string("rolled_back"));
  r.net.firmwareDown = false;
  r.sync();
  CHECK_EQ(std::string(r.net.lastSent()["ota"]["failed"]["error"].as<const char*>()), std::string("rolled_back"));
  r.sync();
  CHECK(r.net.lastSent()["ota"]["failed"].isNull());  // logged now
}

TEST(a_download_sync_the_backend_couldnt_answer_is_tried_again) {
  Rig r;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  r.net.firmwareDown = true;
  r.tap(kBanner);
  r.tap(kRight);  // UPDATE
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Server);  // not withdrawn: TRY AGAIN
  CHECK(r.storage.ota().offer.valid());
  // An offer with no link is the backend's fault too.
  r.net.firmwareDown = false;
  r.net.noLink = true;
  r.tap(kRight);  // TRY AGAIN
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Server);
  r.net.noLink = false;
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Restarting);
  CHECK(r.ui.update.stage == UpdateStage::Restarting);
}

TEST(check_with_no_answer_about_updates_says_it_couldnt) {
  Rig r;
  r.boot();
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  r.net.firmwareDown = true;
  r.tap(kRight);  // CHECK
  CHECK(r.ui.update.checked);
  CHECK(r.ui.update.checkOutcome == SyncOutcome::ServerError);
}

TEST(only_a_failure_is_reported_on_the_screen) {
  CHECK(otaReported(OtaError::Verify));
  CHECK(otaReported(OtaError::Server));
  CHECK(otaReported(OtaError::RolledBack));
  CHECK(otaReported(OtaError::Crashed));
  CHECK(otaReported(OtaError::Image));
  CHECK(!otaReported(OtaError::None));
  CHECK(!otaReported(OtaError::Stopped));
  CHECK(!otaReported(OtaError::NoWifi));
  CHECK(!otaReported(OtaError::Download));
  CHECK(!otaReported(OtaError::Battery));
  CHECK(!otaReported(OtaError::Withdrawn));
}

TEST(a_build_that_kept_crashing_is_reported_as_crashed) {
  Rig r;
  r.slot.fellFrom = 412;
  r.boot();
  CHECK(r.ui.update.stage == UpdateStage::Undone);
  CHECK(r.ui.update.error == OtaError::Crashed);
  CHECK_EQ(std::string(r.net.lastSent()["ota"]["failed"]["error"].as<const char*>()), std::string("crashed"));
  CHECK(r.ui.update.report == UpdateReport::Sent);
}

TEST(a_usb_flash_after_an_install_says_nothing) {
  Rig r;
  r.build = 500;  // flashed over USB since
  OtaState st;
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.boot();
  CHECK(r.mode() == Mode::Idle);
  CHECK_EQ(r.storage.ota().installBuild, 0u);
  r.sync();
  CHECK(r.net.lastSent()["ota"]["failed"].isNull());
}

TEST(a_low_battery_says_plug_in_and_too_low_waits_for_the_charger) {
  Rig r;
  r.board.battery = 40;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  r.tap(kBanner);
  CHECK(r.ui.update.power == UpdatePower::Low);
  CHECK_EQ(r.ui.update.batteryPct, 40);
  r.tap(kLeft);  // LATER
  r.board.battery = 20;
  r.tap(kMenuKey);
  r.tap(kDogUpdateTile);
  CHECK(r.ui.update.power == UpdatePower::TooLow);
  r.tap(kRight);  // PLUG IN: nothing starts
  CHECK(r.mode() == Mode::Update);
  CHECK(r.board.beeps.back() == Beep::Error);
  r.board.battery = 40;
  r.tap(kRight);  // UPDATE, plugged in first or not
  CHECK(r.mode() == Mode::Updating);
}

TEST(a_battery_running_out_mid_download_pauses_it) {
  Rig r;
  r.board.battery = 30;
  r.boot();
  r.offered(firmwareFile(2 * 1024 * 1024));
  r.net.msPerRead = 40;  // a slow link: about 20 s
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Downloading);
  r.board.battery = 10;
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Battery);
  CHECK_EQ(r.slot.activations, 0);
  CHECK(!r.net.connected);
  CHECK(r.storage.ota().partBytes > 0);  // TRY AGAIN carries on from there
}

TEST(stop_pauses_it_and_try_again_resumes) {
  Rig r;
  r.boot();
  const std::string file = firmwareFile(1536 * 1024);
  r.offered(file);
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Downloading);
  for (int i = 0; i < 500 && r.ui.update.done < 600 * 1024; i++) r.run(10);
  r.tap(kRight);  // STOP: the whole bar
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Stopped);
  CHECK(r.ui.update.report == UpdateReport::None);  // paused, not failed: no report, no sync now
  CHECK(!r.net.connected);
  const uint32_t kept = r.storage.ota().partBytes;
  CHECK(kept >= OtaInstaller::kSaveEvery);
  r.tap(kRight);  // TRY AGAIN
  r.runUntilStage(UpdateStage::Restarting);
  CHECK_EQ(r.net.opens.back().second, kept);
  CHECK(memcmp(r.slot.spare.data(), file.data(), file.size()) == 0);
  // The stop went up with the sync before the second try.
  bool reported = false;
  for (size_t i = 0; i < r.net.bodies.size(); i++) {
    JsonDocument d = r.net.sent(i);
    if (!d["ota"]["failed"].isNull() && std::string(d["ota"]["failed"]["error"].as<const char*>()) == "stopped")
      reported = true;
  }
  CHECK(reported);
}

TEST(no_wifi_at_the_start_pauses_it) {
  Rig r;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  r.net.wifiUp = false;
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::NoWifi);
}

TEST(wifi_that_drops_mid_download_is_joined_again) {
  Rig r;
  r.boot();
  const std::string file = firmwareFile(600 * 1024);
  r.offered(file);
  r.net.dropAfter = 300000;
  r.net.dropsLeft = 1;
  r.net.dropWifi = true;
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Reconnecting);
  CHECK(r.ui.update.stage == UpdateStage::Reconnecting);
  r.runUntilStage(UpdateStage::Restarting);
  CHECK(memcmp(r.slot.spare.data(), file.data(), file.size()) == 0);
}

TEST(stop_works_while_it_waits_to_join_wifi_again) {
  Rig r;
  r.boot();
  r.offered(firmwareFile(600 * 1024));
  r.net.dropAfter = 300000;
  r.net.dropsLeft = 1;
  r.net.dropWifi = true;
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Reconnecting);
  r.net.wifiUp = false;
  const int joins = r.net.connects;
  r.run(50);  // the first try to join fails; the next is 2 s off
  CHECK(r.ui.update.stage == UpdateStage::Reconnecting);
  CHECK_EQ(r.net.connects, joins + 1);
  r.tap(kRight);  // STOP
  CHECK(r.mode() == Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Stopped);
  CHECK(r.storage.ota().partBytes > 0);  // RESUME carries on from here
}

TEST(a_download_the_chip_wont_boot_is_not_tried_again_as_is) {
  Rig r;
  r.slot.activateOk = false;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Image);
  CHECK_EQ(r.storage.ota().partBytes, 0u);
  CHECK_EQ(r.storage.ota().installBuild, 0u);
  // UPDATE FAILED: its report goes up at once (SENDING A REPORT, the tick before).
  r.run(100);
  CHECK(r.ui.update.report == UpdateReport::Sent);
  CHECK_EQ(std::string(r.net.lastSent()["ota"]["failed"]["error"].as<const char*>()), std::string("image"));
  CHECK(r.storage.ota().failedError == OtaError::None);  // done with
}

TEST(a_cat_has_update_on_its_fourth_row_and_no_banner_while_driving) {
  Rig r(Pet::Cat);
  r.driveLog = true;
  r.boot();
  r.offered(firmwareFile(300 * 1024));
  CHECK(r.ui.idle.update == UpdateNotice::Banner);
  r.tap(kMenuKey);
  CHECK(r.mode() == Mode::Menu);
  r.tap(kCatUpdateTile);
  CHECK(r.mode() == Mode::Update);
  r.tap(kLeft);  // LATER, from MENU: back to MENU, banner put away
  CHECK(r.mode() == Mode::Menu);
  r.run(100, true);  // BOOT: home
  r.run(100);
  CHECK(r.mode() == Mode::Idle);
  CHECK(r.ui.idle.update == UpdateNotice::Badge);
  r.t.epoch += OtaState::kLaterS;
  r.run(1100);  // a cat's home screen refreshes every second
  CHECK(r.ui.idle.update == UpdateNotice::Banner);
  // DRIVE on CARE: busy, so the banner goes down to the dot until the drive ends.
  r.tap(At{120, 250});  // CARE
  CHECK(r.mode() == Mode::Care);
  r.tap(At{60, 166});  // DRIVE
  CHECK(r.app->drives().open());
  CHECK(r.ui.idle.update == UpdateNotice::Badge);
  r.tap(kBanner);
  CHECK(r.mode() == Mode::Idle);  // only the pet there
}

// ---------------------------------------------------------------- the screens

namespace {

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};

void save(const Frame& f, const std::string& name) {
  const char* dir = getenv("LUNA_SCREENS_DIR");
  if (!dir) return;
  FILE* out = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
  if (!out) return;
  fprintf(out, "P6\n%d %d\n255\n", kScreenW, kScreenH);
  for (uint16_t c : f.px) {
    int r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    unsigned char rgb[3] = {static_cast<unsigned char>(r << 3 | r >> 2), static_cast<unsigned char>(g << 2 | g >> 4),
                            static_cast<unsigned char>(b << 3 | b >> 2)};
    fwrite(rgb, 1, 3, out);
  }
  fclose(out);
}

int undrawn(const Frame& f) {
  int n = 0;
  for (uint16_t p : f.px) n += p == 0x1234;
  return n;
}

ScreenStyle style(Pet p) {
  ScreenStyle st;
  snprintf(st.petName, sizeof(st.petName), "%s", p == Pet::Cat ? "Waymond" : "Luna");
  st.pet = p;
  return st;
}

UpdateView view(UpdateStage s) {
  UpdateView v;
  v.stage = s;
  snprintf(v.version, sizeof(v.version), "0.4.0");
  snprintf(v.running, sizeof(v.running), "0.3.0");
  snprintf(v.notes, sizeof(v.notes), "New toys and a faster sync");
  v.size = 2600000;
  v.done = 1100000;
  v.batteryPct = 82;
  return v;
}

Frame drawUpdateView(const UpdateView& v, const ScreenStyle& st, uint32_t t = 500) {
  ScreenModel m;
  m.showUpdate(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), st, t);
  return f;
}

}  // namespace

TEST(every_update_screen_draws_every_pixel) {
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    const std::string pet = p == Pet::Cat ? "cat" : "dog";
    const ScreenStyle st = style(p);
    struct Case {
      std::string name;
      UpdateView v;
    };
    std::vector<Case> cases;
    cases.push_back({"offer", view(UpdateStage::Offer)});
    UpdateView v = view(UpdateStage::Offer);
    v.power = UpdatePower::Plugged;
    cases.push_back({"offer-plugged", v});
    v.power = UpdatePower::Low;
    v.batteryPct = 38;
    cases.push_back({"offer-low", v});
    v.power = UpdatePower::TooLow;
    v.batteryPct = 18;
    cases.push_back({"offer-too-low", v});
    v = view(UpdateStage::Offer);
    v.notes[0] = '\0';
    cases.push_back({"offer-no-notes", v});
    cases.push_back({"up-to-date", view(UpdateStage::UpToDate)});
    v = view(UpdateStage::UpToDate);
    v.checking = true;
    cases.push_back({"checking", v});
    v = view(UpdateStage::UpToDate);
    v.checked = true;
    v.checkOutcome = SyncOutcome::NoWifi;
    cases.push_back({"check-no-wifi", v});
    v = view(UpdateStage::UpToDate);
    v.devBuild = true;
    cases.push_back({"dev-build", v});
    cases.push_back({"no-slot", view(UpdateStage::NoSlot)});
    cases.push_back({"getting-ready", view(UpdateStage::Checking)});
    cases.push_back({"downloading", view(UpdateStage::Downloading)});
    cases.push_back({"reconnecting", view(UpdateStage::Reconnecting)});
    v = view(UpdateStage::Verifying);
    v.done = 2000000;
    cases.push_back({"verifying", v});
    cases.push_back({"restarting", view(UpdateStage::Restarting)});
    cases.push_back({"finishing", view(UpdateStage::Finishing)});
    cases.push_back({"done", view(UpdateStage::Done)});
    v = view(UpdateStage::Stopped);
    v.error = OtaError::Stopped;
    cases.push_back({"stopped", v});
    v.error = OtaError::NoWifi;
    cases.push_back({"stopped-no-wifi", v});
    v.error = OtaError::Verify;
    v.report = UpdateReport::Sending;
    cases.push_back({"stopped-verify-sending", v});
    v.report = UpdateReport::Sent;
    cases.push_back({"stopped-verify", v});
    v.error = OtaError::TooBig;
    v.report = UpdateReport::Later;
    cases.push_back({"stopped-too-big", v});
    v = view(UpdateStage::Undone);
    v.error = OtaError::RolledBack;
    v.report = UpdateReport::Sent;
    cases.push_back({"undone", v});
    v.error = OtaError::Crashed;
    v.report = UpdateReport::Later;
    cases.push_back({"undone-crashed", v});
    for (const Case& c : cases) {
      Frame f = drawUpdateView(c.v, st);
      if (undrawn(f) != 0) printf("  update-%s-%s leaves %d pixels undrawn\n", c.name.c_str(), pet.c_str(), undrawn(f));
      CHECK_EQ(undrawn(f), 0);
      save(f, "update-" + c.name + "-" + pet);
    }
  }
}

TEST(the_home_screen_shows_the_banner_and_menu_its_dot) {
  for (Pet p : {Pet::Dog, Pet::Cat}) {
    const std::string pet = p == Pet::Cat ? "cat" : "dog";
    const ScreenStyle st = style(p);
    IdleView v{};
    v.queued = 0;
    v.batteryPct = 80;
    v.sinceLastWalkS = 3600;
    v.clockValid = true;
    v.localTimeS = 15 * 3600;
    v.update = UpdateNotice::Banner;
    ScreenModel m;
    m.showIdle(v, 0);
    Frame banner;
    drawScreen(banner.c, m.state(), st, 500);
    CHECK_EQ(undrawn(banner), 0);
    save(banner, "update-banner-" + pet);
    v.update = UpdateNotice::None;
    ScreenModel plain;
    plain.showIdle(v, 0);
    Frame none;
    drawScreen(none.c, plain.state(), st, 500);
    int differ = 0;
    for (int y = kBannerTop; y < kBannerBottom; y++)
      for (int x = 0; x < kScreenW; x++) differ += banner.c.at(x, y) != none.c.at(x, y);
    CHECK(differ > 500);
    v.update = UpdateNotice::Badge;
    ScreenModel badge;
    badge.showIdle(v, 0);
    Frame dot;
    drawScreen(dot.c, badge.state(), st, 500);
    save(dot, "update-badge-" + pet);
    int bar = 0;
    for (int y = kBarTop; y < kScreenH; y++)
      for (int x = 0; x < kScreenW / 3; x++) bar += dot.c.at(x, y) != none.c.at(x, y);
    CHECK(bar > 20);
    MenuView mv{};
    mv.updateReady = true;
    ScreenModel menu;
    menu.showMenu(mv, 0);
    Frame mf;
    drawScreen(mf.c, menu.state(), st, 500);
    CHECK_EQ(undrawn(mf), 0);
    save(mf, "update-menu-new-" + pet);
  }
}

TEST(the_update_bars_answer_where_they_say) {
  CHECK(keyAt(Bar::HomeBanner, 120, 40) == Key::Update);
  CHECK(keyAt(Bar::HomeBanner, 120, 150) == Key::Pet);
  CHECK(keyAt(Bar::HomeBanner, 40, 250) == Key::Menu);
  CHECK(keyAt(Bar::Home, 120, 40) == Key::Pet);
  CHECK(keyAt(Bar::Update, 40, 250) == Key::Back);
  CHECK(keyAt(Bar::Update, 200, 250) == Key::Install);
  CHECK(keyAt(Bar::Update, 120, 100) == Key::None);
  CHECK(keyAt(Bar::Updating, 10, 250) == Key::Stop);
  CHECK(keyAt(Bar::Updating, 230, 250) == Key::Stop);
  CHECK(keyAt(Bar::Updating, 120, 100) == Key::None);
  CHECK(keyAt(Bar::UpdateOk, 10, 250) == Key::Back);  // OK, all across
  CHECK(keyAt(Bar::UpdateOk, 230, 250) == Key::Back);
  CHECK(keyAt(Bar::UpdateOk, 120, 100) == Key::None);
}

// ---------------------------------------------------------------- the update test hook

TEST(the_test_hook_reads_its_commands) {
  using K = HookCommand::Kind;
  CHECK(parseHookCommand("").kind == K::None);
  CHECK(parseHookCommand("   ").kind == K::None);
  CHECK(parseHookCommand("state").kind == K::State);
  CHECK(parseHookCommand("screen").kind == K::Screen);
  CHECK(parseHookCommand("restart").kind == K::Restart);
  CHECK(parseHookCommand("crash").kind == K::Crash);
  HookCommand t = parseHookCommand("tap 200 250");
  CHECK(t.kind == K::Tap);
  CHECK_EQ(t.a, 200);
  CHECK_EQ(t.b, 250);
  HookCommand p = parseHookCommand("press pwr 1200");
  CHECK(p.kind == K::Press);
  CHECK(p.pwr);
  CHECK_EQ(p.a, 1200);
  CHECK(!parseHookCommand("press boot 100").pwr);
  HookCommand w = parseHookCommand("wifi off");
  CHECK(w.kind == K::Wifi);
  CHECK(!w.on);
  CHECK(parseHookCommand("wifi on").on);
  HookCommand b = parseHookCommand("battery 40");
  CHECK(b.kind == K::Battery);
  CHECK_EQ(b.a, 40);
  CHECK(!b.on);
  CHECK(parseHookCommand("battery 40 charging").on);
  CHECK_EQ(parseHookCommand("battery real").a, -1);
  // Anything else does nothing.
  for (const char* bad : {"tap 240 10", "tap 10", "tap -1 5", "tap 1 2 3", "press boot 0", "press both 100",
                          "wifi", "wifi maybe", "battery 101", "battery 40 full", "battery", "state now", "dump"})
    CHECK(parseHookCommand(bad).kind == K::Unknown);
}

TEST(injected_presses_and_taps_last_as_long_as_asked) {
  InjectedInput in;
  in.press(false, 100, 1000);
  in.tap(120, 40, 1000);
  Inputs a{false, false};
  in.apply(a, 1050);
  CHECK(a.bootDown);
  CHECK(!a.pwrDown);
  CHECK(a.touch.down);
  CHECK_EQ(a.touch.x, 120);
  Inputs b{false, false};
  in.apply(b, 1090);
  CHECK(b.bootDown);
  CHECK(!b.touch.down);  // a tap is 80 ms
  Inputs c{false, false};
  in.apply(c, 1100);
  CHECK(!c.bootDown);
  // The real buttons still count.
  Inputs d{false, true};
  in.apply(d, 2000);
  CHECK(d.pwrDown);
}

TEST(base64_and_fnv1a_are_the_standard_ones) {
  const char* plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
  const char* coded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
  for (int i = 0; i < 7; i++) {
    char out[16];
    base64(reinterpret_cast<const uint8_t*>(plain[i]), strlen(plain[i]), out);
    CHECK_EQ(std::string(out), std::string(coded[i]));
  }
  CHECK_EQ(fnv1a(reinterpret_cast<const uint8_t*>("a"), 1), 0xe40c292cu);
  CHECK_EQ(fnv1a(nullptr, 0), 2166136261u);
}

TEST(wifi_cut_mid_download_reconnects_once_it_is_back) {
  Rig r;
  r.cuttable = true;
  r.boot();
  const std::string file = firmwareFile(1536 * 1024);
  r.offered(file);
  r.net.msPerRead = 20;
  r.tap(kBanner);
  r.tap(kRight);  // UPDATE
  r.runUntilStage(UpdateStage::Downloading);
  for (int i = 0; i < 500 && r.ui.update.done < 300 * 1024; i++) r.run(10);
  r.cut->cut(true);
  CHECK(!r.net.connected);  // the radio went off at once
  r.runUntilStage(UpdateStage::Reconnecting);
  CHECK(r.ui.update.stage == UpdateStage::Reconnecting);
  r.cut->cut(false);
  r.runUntilStage(UpdateStage::Restarting, 120000);
  CHECK(r.ui.update.stage == UpdateStage::Restarting);
  CHECK(memcmp(r.slot.spare.data(), file.data(), file.size()) == 0);
  CHECK(r.net.opens.back().second > 0);  // carried on, not from the start
}

TEST(wifi_cut_for_good_pauses_the_update) {
  Rig r;
  r.cuttable = true;
  r.boot();
  r.offered(firmwareFile(1536 * 1024));
  r.net.msPerRead = 20;
  r.tap(kBanner);
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Downloading);
  r.cut->cut(true);
  r.runUntil(Mode::Update, App::kReconnectTries * (App::kReconnectMs + 5000) + 60000);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::NoWifi);
  CHECK(r.ui.update.report == UpdateReport::None);  // paused, not failed
}

TEST(the_test_battery_moves_only_the_update_page_and_download) {
  Rig r;
  r.board.battery = 90;
  r.boot();
  r.offered(firmwareFile(2 * 1024 * 1024));
  r.tap(kBanner);
  CHECK(r.ui.update.power == UpdatePower::Ok);
  r.app->fakeBattery(40, false);
  CHECK(r.ui.update.power == UpdatePower::Low);  // the page follows at once
  CHECK_EQ(r.ui.update.batteryPct, 40);
  r.app->fakeBattery(20, false);
  CHECK(r.ui.update.power == UpdatePower::TooLow);
  r.tap(kRight);  // UPDATE does nothing
  CHECK(r.mode() == Mode::Update);
  r.app->fakeBattery(20, true);
  CHECK(r.ui.update.power == UpdatePower::Plugged);
  r.app->fakeBattery(-1, false);
  CHECK(r.ui.update.power == UpdatePower::Ok);
  CHECK_EQ(r.ui.update.batteryPct, 90);
  // Mid-download, on battery at 10 %: paused.
  r.net.msPerRead = 40;
  r.tap(kRight);
  r.runUntilStage(UpdateStage::Downloading);
  r.app->fakeBattery(10, false);
  r.runUntil(Mode::Update);
  CHECK(r.ui.update.stage == UpdateStage::Stopped);
  CHECK(r.ui.update.error == OtaError::Battery);
}

TEST(the_state_line_says_where_the_update_is) {
  Rig r;
  OtaState st;
  st.installBuild = 412;
  st.installFrom = 300;
  r.storage.saveOta(st);
  r.boot();
  HookInfo info;
  info.device = "dogtama-7f3a";
  info.build = 300;
  info.variant = "test";
  info.slots = "running app1 \"x\"";
  info.ms = 1234;
  JsonDocument d;
  CHECK(deserializeJson(d, hookState(*r.app, r.app->updateView(), info)) == DeserializationError::Ok);
  CHECK_EQ(std::string(d["mode"].as<const char*>()), std::string("update"));
  CHECK_EQ(std::string(d["stage"].as<const char*>()), std::string("undone"));
  CHECK_EQ(std::string(d["error"].as<const char*>()), std::string("rolled_back"));
  CHECK_EQ(std::string(d["report"].as<const char*>()), std::string("sent"));
  CHECK_EQ(d["build"].as<int>(), 300);
  CHECK_EQ(std::string(d["device"].as<const char*>()), std::string("dogtama-7f3a"));
  CHECK_EQ(std::string(d["pet"].as<const char*>()), std::string("dog"));
  CHECK_EQ(std::string(d["variant"].as<const char*>()), std::string("test"));
  CHECK_EQ(std::string(d["slots"].as<const char*>()), std::string("running app1 \"x\""));
  CHECK_EQ(std::string(d["sync"].as<const char*>()), std::string("ok"));
  CHECK_EQ(d["syncs"].as<int>(), 1);  // the failure's report
  CHECK(d["lit"].as<bool>());
  CHECK(!d["wifi_cut"].as<bool>());
  CHECK_EQ(d["ms"].as<int>(), 1234);
  CHECK(!d["checking"].as<bool>());
}

TEST(a_test_build_reads_the_number_stamped_into_it) {
  char stamp[] = "OTA TEST BUILD NUMBER 0000000000";
  CHECK_EQ(sizeof(stamp) - 1, sizeof(kBuildStampTag) - 1 + kBuildStampDigits);
  CHECK_EQ(stampedBuild(stamp, 7), 7u);  // not stamped: the compile's FIRMWARE_BUILD
  memcpy(stamp + sizeof(kBuildStampTag) - 1, "0000900012", kBuildStampDigits);
  CHECK_EQ(stampedBuild(stamp, 7), 900012u);
  memcpy(stamp + sizeof(kBuildStampTag) - 1, "4294967295", kBuildStampDigits);
  CHECK_EQ(stampedBuild(stamp, 7), 4294967295u);
  memcpy(stamp + sizeof(kBuildStampTag) - 1, "4294967296", kBuildStampDigits);
  CHECK_EQ(stampedBuild(stamp, 7), 7u);  // too big for a build number
  memcpy(stamp + sizeof(kBuildStampTag) - 1, "00009x0012", kBuildStampDigits);
  CHECK_EQ(stampedBuild(stamp, 7), 7u);
  char other[] = "OTA TEST BUILD NUMBEX 0000900012";
  CHECK_EQ(stampedBuild(other, 7), 7u);
}
