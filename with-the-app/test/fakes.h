// fakes.h
// In-memory stand-ins for the board, so the app logic runs on a computer. One FakeTime drives
// both millis() and the clock chip, so a test can walk the egg through minutes in microseconds.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/hal.h"
#include "../catwalk_egg/src/core/sha256.h"
#include "../catwalk_egg/src/core/ui.h"

namespace fake {

struct FakeTime {
  uint32_t ms = 1000;
  uint32_t epoch = 1793000000;  // 2026-10-26T07:33:20Z, a Monday
  void advance(uint32_t deltaMs) {
    uint32_t before = ms / 1000;
    ms += deltaMs;
    epoch += ms / 1000 - before;
  }
};

class Clock : public luna::Clock {
 public:
  explicit Clock(FakeTime& t) : t_(t) {}
  uint32_t nowUtc() override { return t_.epoch; }
  bool valid() override { return isValid; }
  void setUtc(uint32_t e) override {
    t_.epoch = e;
    isValid = true;
    sets++;
  }
  void setTimezone(const char* tz) override { this->tz = tz; }
  int32_t utcOffsetS(uint32_t) override { return offsetS; }

  bool isValid = true;
  int32_t offsetS = -7 * 3600;
  std::string tz;
  int sets = 0;

 private:
  FakeTime& t_;
};

class Steps : public luna::StepCounter {
 public:
  void startWalk() override {
    running = true;
    allDay = false;
    count = 0;
    shaking = shakeOnly = false;
  }
  void startAllDay() override {
    running = allDay = true;
    count = oldCount = 0;
    shaking = shakeOnly = false;
  }
  uint32_t steps() override { return count; }
  void stopWalk() override { running = allDay = shaking = shakeOnly = false; }
  uint32_t stepMs() override { return pace; }
  // A drive-log build's: the count without the beat check, and the recording.
  uint32_t stepsWithoutBeat() override { return oldCount; }
  void startRecording(uint32_t number, uint32_t startUtc) override {
    recording = true;
    recordNumber = number;
    recordStartUtc = startUtc;
    samples = 0;
  }
  uint32_t recordedSamples() override { return samples; }
  uint32_t stopRecording() override {
    recording = false;
    return samples;
  }
  // FEED: as the egg does it, the accelerometer goes on for the shakes if it was off.
  void startShakes() override {
    shaking = true;
    shakeOnly = !running;
    running = true;
    shakeCount = 0;
  }
  uint32_t shakes() override { return shaking ? shakeCount : 0; }
  void stopShakes() override {
    if (!shaking) return;
    shaking = false;
    if (shakeOnly) running = false;
    shakeOnly = false;
  }
  bool shaking = false;
  bool shakeOnly = false;  // switched on just for the shakes
  uint32_t shakeCount = 0;
  bool running = false;
  bool allDay = false;  // started with the person's settings
  uint32_t count = 0;
  uint32_t pace = 0;  // stepMs()
  uint32_t oldCount = 0;
  bool recording = false;
  uint32_t recordNumber = 0, recordStartUtc = 0, samples = 0;
};

// Keeps the queue as the serialized blob, so every test also exercises the flash format.
class Storage : public luna::Storage {
 public:
  bool loadQueue(luna::WalkQueue& q) override { return !queueBlob.empty() && q.deserialize(queueBlob.data(), queueBlob.size()); }
  bool saveQueue(const luna::WalkQueue& q) override {
    queueBlob.resize(luna::WalkQueue::kMaxBlobBytes);
    queueBlob.resize(q.serialize(queueBlob.data(), queueBlob.size()));
    queueSaves++;
    return true;
  }
  bool loadStats(luna::DeviceStats& s) override {
    if (!hasStats) return false;
    s = stats;
    return true;
  }
  bool saveStats(const luna::DeviceStats& s) override {
    stats = s;
    hasStats = true;
    return true;
  }
  bool loadConfig(luna::DeviceConfig& c) override {
    if (!hasConfig) return false;
    c = config;
    return true;
  }
  bool saveConfig(const luna::DeviceConfig& c) override {
    config = c;
    hasConfig = true;
    configSaves++;
    return true;
  }
  uint32_t loadLastCheckIn() override { return lastCheckIn; }
  bool saveLastCheckIn(uint32_t epoch) override {
    lastCheckIn = epoch;
    return true;
  }
  // The network list as its serialized blob too, like the queue.
  bool loadNetworks(luna::NetworkList& n) override {
    return !networksBlob.empty() && n.deserialize(networksBlob.data(), networksBlob.size());
  }
  bool saveNetworks(const luna::NetworkList& n) override {
    networksBlob.resize(luna::NetworkList::kMaxBlobBytes);
    networksBlob.resize(n.serialize(networksBlob.data(), networksBlob.size()));
    networkSaves++;
    return true;
  }
  void loadToken(char out[luna::kTokenMax]) override {
    strncpy(out, token.c_str(), luna::kTokenMax);
    out[luna::kTokenMax - 1] = '\0';
  }
  bool saveToken(const char* t) override {
    token = t;
    tokenSaves++;
    return true;
  }
  uint32_t loadSeedMark() override { return seedMark; }
  bool saveSeedMark(uint32_t mark) override {
    seedMark = mark;
    return true;
  }
  // The step log as its two blobs, as flash keeps them.
  bool loadStepLog(luna::StepLog& log) override {
    log.clear();
    bool any = !logBlob.empty() && log.deserializeLog(logBlob.data(), logBlob.size());
    return (!todayBlob.empty() && log.deserializeToday(todayBlob.data(), todayBlob.size())) || any;
  }
  bool saveStepToday(const luna::StepLog& log) override {
    todayBlob.resize(luna::StepLog::kTodayBlobBytes);
    todayBlob.resize(log.serializeToday(todayBlob.data(), todayBlob.size()));
    todaySaves++;
    return true;
  }
  bool saveStepLog(const luna::StepLog& log) override {
    logBlob.resize(luna::StepLog::kMaxLogBlobBytes);
    logBlob.resize(log.serializeLog(logBlob.data(), logBlob.size()));
    logSaves++;
    return saveStepToday(log);
  }
  bool loadDriveLog(luna::DriveLog& log) override { return !driveBlob.empty() && log.deserialize(driveBlob.data(), driveBlob.size()); }
  bool saveDriveLog(const luna::DriveLog& log) override {
    driveBlob.resize(luna::DriveLog::kBlobBytes);
    driveBlob.resize(log.serialize(driveBlob.data(), driveBlob.size()));
    driveSaves++;
    return true;
  }
  bool loadCare(luna::CareState& care) override { return !careBlob.empty() && care.deserialize(careBlob.data(), careBlob.size()); }
  bool saveCare(const luna::CareState& care) override {
    careBlob.resize(luna::CareState::kBlobBytes);
    careBlob.resize(care.serialize(careBlob.data(), careBlob.size()));
    careSaves++;
    return true;
  }
  bool loadToys(luna::ToyBox& box) override { return !toysBlob.empty() && box.deserialize(toysBlob.data(), toysBlob.size()); }
  bool saveToys(const luna::ToyBox& box) override {
    toysBlob.resize(luna::ToyBox::kMaxBlobBytes);
    toysBlob.resize(box.serialize(toysBlob.data(), toysBlob.size()));
    toysSaves++;
    return !toysBlob.empty();
  }
  bool loadFinds(luna::FindLog& log) override { return !findsBlob.empty() && log.deserialize(findsBlob.data(), findsBlob.size()); }
  bool saveFinds(const luna::FindLog& log) override {
    findsBlob.resize(luna::FindLog::kMaxBlobBytes);
    findsBlob.resize(log.serialize(findsBlob.data(), findsBlob.size()));
    findsSaves++;
    return true;
  }
  bool loadOta(luna::OtaState& st) override { return !otaBlob.empty() && st.deserialize(otaBlob.data(), otaBlob.size()); }
  bool saveOta(const luna::OtaState& st) override {
    otaBlob.resize(luna::OtaState::kBlobBytes);
    otaBlob.resize(st.serialize(otaBlob.data(), otaBlob.size()));
    otaSaves++;
    return true;
  }
  luna::OtaState ota() const {
    luna::OtaState st;
    if (!otaBlob.empty()) st.deserialize(otaBlob.data(), otaBlob.size());
    return st;
  }
  // A hatched cat's pack, as FAT keeps it, and the pack the backend wants.
  uint8_t* loadCatPack(size_t& len, uint8_t sha[luna::kSha256Bytes]) override {
    len = 0;
    if (catPack.empty() || !catHeldSaved || catUnreadable) return nullptr;
    len = catPack.size();
    memcpy(sha, catHeld, sizeof(catHeld));
    uint8_t* b = static_cast<uint8_t*>(malloc(len));
    memcpy(b, catPack.data(), len);
    return b;
  }
  bool saveCatPack(const uint8_t* b, size_t len, const uint8_t sha[luna::kSha256Bytes]) override {
    catPackSaves++;
    if (onCatPackSave) onCatPackSave();
    catHeldSaved = false;
    if (fatFull) return false;
    catPack.assign(reinterpret_cast<const char*>(b), len);
    memcpy(catHeld, sha, sizeof(catHeld));
    catHeldSaved = true;
    return true;
  }
  void removeCatPack() override {
    catPack.clear();
    catHeldSaved = false;
    catPackRemoves++;
  }
  // A pack in "flash" as an egg that saved it before this boot keeps it: the file and its hash.
  void keepCatPack(const std::string& pack) {
    catPack = pack;
    luna::sha256(reinterpret_cast<const uint8_t*>(pack.data()), pack.size(), catHeld);
    catHeldSaved = true;
  }
  bool loadCatWant(uint8_t sha[luna::kSha256Bytes], uint32_t& size) override {
    size = catWantSize;
    memcpy(sha, catWant, sizeof(catWant));
    return catWantSize != 0;
  }
  bool saveCatWant(const uint8_t sha[luna::kSha256Bytes], uint32_t size) override {
    memcpy(catWant, sha, sizeof(catWant));
    catWantSize = size;
    catWantSaves++;
    return true;
  }
  // Every reminder group off, as an owner who switched them off in the app (a dog egg then switches
  // itself off when idle). Not counted in careSaves.
  void remindersOff() {
    luna::CareState c;
    for (int g = 0; g < luna::kRemindGroups; g++) c.edit(static_cast<luna::Remind>(g)).on = false;
    saveCare(c);
    careSaves--;
  }
  // A dog egg's settings, as an egg that was paired as Luna keeps them after an unpairing.
  void makeDog() {
    config.pet = luna::Pet::Dog;
    hasConfig = true;
  }
  // A cat egg, as the app made it at pairing.
  void makeCat() {
    config.pet = luna::Pet::Cat;
    strcpy(config.petName, "Waymond");
    hasConfig = true;
  }
  // Puts networks and a token in "flash", as an egg paired before this boot has them.
  void pair(std::initializer_list<luna::SeedNetwork> nets = {{"Home", "password1"}},
            const char* t = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") {
    luna::NetworkList n;
    for (const luna::SeedNetwork& s : nets) n.add(s.ssid, s.pass);
    saveNetworks(n);
    token = t;
    networkSaves = 0;
  }

  std::vector<uint8_t> queueBlob;
  luna::DeviceStats stats;
  bool hasStats = false;
  luna::DeviceConfig config;
  bool hasConfig = false;
  uint32_t lastCheckIn = 0;
  std::vector<uint8_t> networksBlob;
  std::string token;
  uint32_t seedMark = 0;
  std::vector<uint8_t> todayBlob, logBlob, driveBlob, careBlob, findsBlob, toysBlob, otaBlob;
  int careSaves = 0, findsSaves = 0, toysSaves = 0, otaSaves = 0;
  std::string catPack;
  uint8_t catHeld[luna::kSha256Bytes] = {};  // the kept pack's hash, as it was saved
  bool catHeldSaved = false;
  bool catUnreadable = false;  // the read fails (no PSRAM, FAT trouble): the file is still there
  uint8_t catWant[luna::kSha256Bytes] = {};
  uint32_t catWantSize = 0;
  bool fatFull = false;
  int catPackSaves = 0, catPackRemoves = 0, catWantSaves = 0;
  std::function<void()> onCatPackSave;  // as a save starts: what was on screen then, say
  int queueSaves = 0, configSaves = 0, networkSaves = 0, tokenSaves = 0, todaySaves = 0, logSaves = 0, driveSaves = 0;
};

class Network : public luna::Network {
 public:
  struct Reply {
    int status;
    std::string body;
    uint32_t takesMs;
  };

  explicit Network(FakeTime& t) : t_(t) {}
  uint32_t ms() override { return t_.ms; }
  void waitMs(uint32_t ms) override { t_.advance(ms); }
  bool connect(const luna::NetworkList& nets, uint32_t timeoutMs, size_t& joined) override {
    connects++;
    savedAtConnect = nets.size();
    connected = wifiUp && connectMs <= timeoutMs;
    t_.advance(connected ? connectMs : timeoutMs);
    if (connected) joined = joins;
    return connected;
  }
  int rssi() override { return connected ? signal : 0; }
  void startTimeSync() override { ntpStartedAtMs = t_.ms; }
  bool timeSynced(uint32_t& epoch) override {
    if (ntpAfterMs < 0 || t_.ms - ntpStartedAtMs < static_cast<uint32_t>(ntpAfterMs)) return false;
    epoch = ntpEpoch;
    return true;
  }
  int postIngest(const std::string& body, const char* token, uint32_t, std::string& response) override {
    if (onPost) onPost();
    bodies.push_back(body);
    tokens.emplace_back(token);
    if (replies.empty()) {
      // As today's backend answers: finds and toys, when the request had some, get "rejected_finds"
      // and "rejected_toys".
      response = R"({"accepted":[],"rejected":[],)";
      if (body.find("\"finds\":") != std::string::npos) response += R"("rejected_finds":[],)";
      if (body.find("\"toys\":") != std::string::npos) response += R"("rejected_toys":[],)";
      response += R"("config":{"stride_m":0.7,"tz":"America/Los_Angeles"}})";
      return 200;
    }
    Reply r = replies.front();
    replies.pop_front();
    t_.advance(r.takesMs);
    response = r.body;
    return r.status;
  }
  void disconnect() override {
    closeDownload();
    connected = false;
    disconnects++;
  }
  bool reach(uint32_t) override {
    reaches++;
    t_.advance(reachMs);
    if (duringReach) duringReach();  // what happens while the egg is asking (the phone leaves)
    return reachOk;
  }

  // An update's download of `file`: over the Wi-Fi a sync kept on, from a range when asked (unless
  // ignoreRange), a connection dropping after dropAfter bytes (dropsLeft times; dropWifi takes the
  // Wi-Fi with it), status forcing an answer.
  int openDownload(const char* url, uint32_t from, uint32_t, uint32_t& length) override {
    opens.emplace_back(url, from);
    length = 0;
    open_ = false;
    t_.advance(openMs);
    if (!connected) return kNoWifi;
    if (status) return status;
    if (from >= file.size() && from > 0) return 416;
    pos_ = ignoreRange ? 0 : from;
    sent_ = 0;
    length = static_cast<uint32_t>(file.size() - pos_) + lengthOff;
    open_ = true;
    return pos_ > 0 ? 206 : 200;
  }
  int readDownload(uint8_t* buf, size_t cap, uint32_t waitMs) override {
    if (!open_) return -1;
    if (dropsLeft > 0 && sent_ >= dropAfter) {
      dropsLeft--;
      open_ = false;
      if (dropWifi) connected = false;
      return -1;
    }
    if (stall) {
      t_.advance(waitMs);
      return 0;
    }
    t_.advance(msPerRead);
    size_t n = std::min(cap, file.size() - pos_);
    if (dropsLeft > 0) n = std::min(n, dropAfter - sent_);
    if (n == 0) return -1;  // the server closed it
    memcpy(buf, file.data() + pos_, n);
    pos_ += n;
    sent_ += n;
    downloaded += n;
    return static_cast<int>(n);
  }
  void closeDownload() override {
    if (open_) closes++;
    open_ = false;
  }

  bool wifiUp = true;
  uint32_t connectMs = 3000;
  // Setup mode's check of a network just joined: whether the backend answers from it, and how long
  // the asking takes.
  bool reachOk = true;
  uint32_t reachMs = 0;
  int reaches = 0;
  std::function<void()> duringReach;
  size_t joins = 0;  // which saved network a connect() joins
  int signal = -42;  // dBm while connected
  size_t savedAtConnect = 0;
  int ntpAfterMs = 500;  // < 0 = NTP never answers
  uint32_t ntpEpoch = 0;
  uint32_t ntpStartedAtMs = 0;
  bool connected = false;
  int connects = 0, disconnects = 0;
  std::deque<Reply> replies;
  std::vector<std::string> bodies;
  std::function<void()> onPost;  // as each request goes up: a look at the rest of the egg mid-sync
  std::vector<std::string> tokens;
  // The download.
  std::string file;
  int status = 0;            // not 0: every open answers this
  bool ignoreRange = false;  // a range asked for gets the whole file, with a 200
  uint32_t lengthOff = 0;    // added to the length the server says
  size_t dropAfter = 0;      // with dropsLeft: a connection drops after this many bytes
  int dropsLeft = 0;
  bool dropWifi = false;     // a drop takes Wi-Fi with it
  bool stall = false;        // the connection stays open and nothing comes
  uint32_t openMs = 200;
  uint32_t msPerRead = 1;    // how slow the link is
  std::vector<std::pair<std::string, uint32_t>> opens;  // url, from
  int closes = 0;
  size_t downloaded = 0;

 private:
  FakeTime& t_;
  bool open_ = false;
  size_t pos_ = 0, sent_ = 0;
};

// The app slots: a spare one in memory that behaves like NOR flash (erase to 0xff, writes only
// clear bits), and the boot choice.
class Slot : public luna::FirmwareSlot {
 public:
  explicit Slot(uint32_t bytes = 3 * 1024 * 1024) : spare(bytes, 0xff) {}
  uint32_t spareBytes() override { return static_cast<uint32_t>(spare.size()); }
  uint8_t spareIndex() override { return index; }
  bool erase(uint32_t offset, uint32_t len) override {
    erases++;
    if (offset % 4096 || len % 4096 || offset + len > spare.size()) {
      badOps++;
      return false;
    }
    std::fill(spare.begin() + offset, spare.begin() + offset + len, 0xff);
    return true;
  }
  bool write(uint32_t offset, const uint8_t* data, size_t len) override {
    writes++;
    if (failWrites || offset + len > spare.size()) return false;
    for (size_t i = 0; i < len; i++) {
      if (spare[offset + i] != 0xff) badOps++;  // not erased first
      spare[offset + i] &= data[i];
    }
    return true;
  }
  bool read(uint32_t offset, uint8_t* data, size_t len) override {
    if (offset + len > spare.size()) return false;
    memcpy(data, spare.data() + offset, len);
    return true;
  }
  bool activate() override {
    activations++;
    return activateOk;
  }
  void restart() override { restarts++; }
  bool unconfirmed() override { return probation; }
  void confirm() override {
    confirms++;
    probation = false;
  }
  void rollBack() override { rollbacks++; }
  uint32_t fellBackFrom() override {
    uint32_t b = fellFrom;
    fellFrom = 0;
    return b;
  }

  std::vector<uint8_t> spare;
  uint8_t index = 1;
  bool activateOk = true;
  bool failWrites = false;
  bool probation = false;
  uint32_t fellFrom = 0;
  int erases = 0, writes = 0, badOps = 0, activations = 0, restarts = 0, confirms = 0, rollbacks = 0;
};

class Board : public luna::Board {
 public:
  void setBacklight(bool on) override { backlight = on; }
  void beep(luna::Beep b) override {
    if (!muted) beeps.push_back(b);
  }
  void setMuted(bool m) override { muted = m; }
  void play(luna::Sound s) override {
    if (!muted) plays.push_back(s);
  }
  int batteryPct() override { return battery; }
  int batteryMv() override { return mv; }
  void powerOff() override { poweredOff = true; }
  // Counts up from `random`, so tests know which code and token come out.
  void randomBytes(uint8_t* out, size_t n) override {
    for (size_t i = 0; i < n; i++) out[i] = random++;
  }
  uint8_t random = 0;
  bool backlight = false;
  int battery = 72;
  int mv = 3900;  // what ChargeWatch reads; tests move it to plug in and unplug
  bool poweredOff = false;
  bool muted = false;
  std::vector<luna::Beep> beeps;  // the ones heard: none while muted
  std::vector<luna::Sound> plays;  // the same for the rings' recordings
};

// Setup mode's radio: tests queue the phone's side with news().
class SetupRadio : public luna::SetupRadio {
 public:
  bool start(const char* n, const char* c) override {
    starts++;
    if (!startOk) return false;
    on = true;
    name = n;
    code = c;
    return true;
  }
  void setInfo(const std::string& answer) override {
    info = answer;
    infos.push_back(answer);
  }
  // As the real radio: after Joined it takes no luna-commit until the egg has said the network is
  // online, so a commit waits for that; a network that isn't never gets its commit. Everything
  // else comes through as it happens, a phone that leaves during the check included.
  void confirmJoin(bool online) override {
    confirms.push_back(online);
    unconfirmed = false;
    if (!online)
      while (!queue.empty() && queue.front().kind == luna::SetupNews::Kind::Committed) queue.pop_front();
  }
  luna::SetupNews poll() override {
    if (!on || queue.empty()) return luna::SetupNews();
    if (unconfirmed && queue.front().kind == luna::SetupNews::Kind::Committed) return luna::SetupNews();
    luna::SetupNews n = queue.front();
    queue.pop_front();
    if (n.kind == luna::SetupNews::Kind::Joined) unconfirmed = true;
    return n;
  }
  void stop() override {
    if (on) stops++;
    on = false;
    unconfirmed = false;
    queue.clear();
  }

  void news(luna::SetupNews::Kind kind, const char* ssid = "", const char* pass = "", bool notFound = false,
            bool noAnswer = false) {
    luna::SetupNews n;
    n.kind = kind;
    strncpy(n.ssid, ssid, sizeof(n.ssid) - 1);
    strncpy(n.pass, pass, sizeof(n.pass) - 1);
    n.notFound = notFound;
    n.noAnswer = noAnswer;
    queue.push_back(n);
  }
  // A phone that goes all the way: code, network, joined, committed (with the pet it chose).
  void phonePairs(const char* ssid = "Cafe", const char* pass = "latte1234", luna::Pet pet = luna::Pet::Unset) {
    news(luna::SetupNews::Kind::PhoneConnected);
    news(luna::SetupNews::Kind::CodeOk);
    news(luna::SetupNews::Kind::Joining, ssid, pass);
    news(luna::SetupNews::Kind::Joined);
    news(luna::SetupNews::Kind::Committed);
    queue.back().pet = pet;
  }

  bool startOk = true;
  bool on = false;
  bool unconfirmed = false;  // Joined has gone out and confirmJoin hasn't come back
  int starts = 0, stops = 0;
  std::string name, code, info;
  std::vector<std::string> infos;  // every luna-info answer set, in order
  std::vector<bool> confirms;      // every confirmJoin, in order
  std::deque<luna::SetupNews> queue;
};

class Ui : public luna::Ui {
 public:
  void showIdle(const luna::IdleView& v) override {
    last = "idle";
    log.push_back(last);
    idle = v;
    if (v.gain) gains.push_back(v);
    idleHatching.push_back(v.catHatching);
    if (v.catHatching) catPcts.push_back(v.catPct);
  }
  void showWalking(const luna::WalkingView& v) override {
    last = "walking";
    log.push_back(last);
    walking = v;
  }
  void showSummary(const luna::SummaryView& v) override {
    last = "summary";
    log.push_back(last);
    summary = v;
  }
  void showStats(const luna::StatsView& v) override {
    last = "stats";
    log.push_back(last);
    stats = v;
  }
  void showInfo(const luna::InfoView& v) override {
    last = "info";
    log.push_back(last);
    info = v;
  }
  void showSetup(const luna::SetupView& v) override {
    last = "setup";
    log.push_back(last);
    setup = v;
    setups.push_back(v);
  }
  void showSyncing() override {
    last = "syncing";
    log.push_back(last);
  }
  void showSyncResult(const luna::SyncResult& r) override {
    last = "sync-result";
    log.push_back(last);
    syncResult = r;
  }
  void showPowerOff() override {
    last = "off";
    log.push_back(last);
  }
  void showSwitchingOff() override {
    last = "switching-off";
    log.push_back(last);
  }
  // Named by the page: "menu", "reminders", "reminder", "goal".
  void showMenu(const luna::MenuView& v) override {
    static const char* const pages[] = {"menu", "reminders", "reminder", "goal"};
    last = pages[static_cast<int>(v.page)];
    log.push_back(last);
    menu = v;
  }
  // "care", "feed", "litter".
  void showCare(const luna::CareView& v) override {
    static const char* const pages[] = {"care", "feed", "litter"};
    last = pages[static_cast<int>(v.page)];
    log.push_back(last);
    care = v;
  }
  void showGame(const luna::GameView& v) override {
    if (last != "game") log.push_back("game");  // it comes on every pass: once in the log
    last = "game";
    game = v;
    games++;
  }
  void showFind(const luna::FindView& v) override {
    last = "find";
    log.push_back(last);
    find = v;
  }
  void showTreasures(const luna::TreasuresView& v) override {
    last = "treasures";
    log.push_back(last);
    treasures = v;
  }
  void showToys(const luna::ToysView& v) override {
    last = "toys";
    log.push_back(last);
    toys = v;
  }
  void showUpdate(const luna::UpdateView& v) override {
    last = "update";
    log.push_back(last);
    update = v;
  }
  void showRing(const luna::RingView& v) override {
    last = "ring";
    log.push_back(last);
    ring = v;
  }
  void setStyle(const luna::ScreenStyle& st) override {
    style = st;
    styles++;
  }
  void keyPressed(luna::Key k) override { keys.push_back(k); }
  void showHold(uint32_t ms) override { holds.push_back(ms); }
  void showOffHold(uint32_t ms) override { offHolds.push_back(ms); }

  std::string last;
  std::vector<std::string> log;  // every screen shown, in order
  luna::IdleView idle{};
  std::vector<int> catPcts;  // each HATCHING view, how far its download had got (-1: none going on)
  std::vector<bool> idleHatching;  // each idle view's catHatching, in order
  std::vector<luna::IdleView> gains;  // each idle view with a care's +1 moment, in order
  luna::WalkingView walking{};
  luna::SummaryView summary{};
  luna::StatsView stats{};
  luna::InfoView info{};
  luna::SetupView setup{};
  std::vector<luna::SetupView> setups;  // every setup screen shown, in order
  luna::GameView game{};
  int games = 0;
  luna::FindView find{};
  luna::TreasuresView treasures{};
  luna::ToysView toys{};
  luna::SyncResult syncResult{};
  luna::MenuView menu{};
  luna::CareView care{};
  luna::UpdateView update{};
  luna::RingView ring{};
  luna::ScreenStyle style{};
  int styles = 0;
  std::vector<luna::Key> keys;
  std::vector<uint32_t> holds;
  std::vector<uint32_t> offHolds;
};

}  // namespace fake
