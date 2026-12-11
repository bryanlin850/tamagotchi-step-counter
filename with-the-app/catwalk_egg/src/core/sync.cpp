#include "sync.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "civil_time.h"
#include "ingest.h"

namespace luna {

namespace {

// The scan, a full try at the strongest network and a second one when that fails
// (src/hw/wifi_net.cpp), with 4 s left for the upload.
constexpr uint32_t kConnectMaxMs = 16000;
// Walks recorded on an unset clock wait for real time; give NTP this long before the first POST.
constexpr uint32_t kTimeWaitMs = 4000;
// Not worth starting a TLS request with less than this left.
constexpr uint32_t kMinRequestMs = 2500;

template <size_t N>
bool setText(char (&field)[N], const char* value) {
  if (strcmp(field, value) == 0) return false;
  strncpy(field, value, N - 1);
  field[N - 1] = '\0';
  return true;
}

// keepGoal: the owner changed the goal on the egg and this reply isn't the one that took it.
bool applyConfig(const IngestResponse& r, DeviceConfig& config, bool& petChanged, bool keepGoal) {
  bool changed = false;
  // The pet first: a name the app left blank is the new pet's default.
  if (r.hasPet && r.pet != config.pet) {
    setPet(config, r.pet);
    changed = petChanged = true;
  }
  if (r.hasStride && strideIsSane(r.strideM) && fabsf(r.strideM - config.strideM) > 0.0005f) {
    config.strideM = r.strideM;
    changed = true;
  }
  if (r.hasTz && !r.tz.empty() && r.tz.size() < DeviceConfig::kTzMax) {
    changed |= setText(config.tz, r.tz.c_str());
    // The backend's rule for that zone, or none: then the egg's own table, then UTC.
    const char* rule = r.hasTzPosix && tzPosixIsValid(r.tzPosix.c_str()) ? r.tzPosix.c_str() : "";
    changed |= setText(config.tzPosix, rule);
  }
  if (r.hasName) {
    char name[DeviceConfig::kPetNameMax];
    fitPetName(r.name.c_str(), name);
    changed |= setText(config.petName, name[0] ? name : defaultPetName(config.pet));  // null or blank: the default
  }
  if (r.hasWalkEvery && r.walkEveryH >= DeviceConfig::kMinWalkEveryH && r.walkEveryH <= DeviceConfig::kMaxWalkEveryH &&
      r.walkEveryH != config.walkEveryH) {
    config.walkEveryH = static_cast<uint8_t>(r.walkEveryH);
    changed = true;
  }
  if (!keepGoal && r.hasStepGoal && r.stepGoal >= static_cast<int>(DeviceConfig::kMinStepGoal) &&
      r.stepGoal <= static_cast<int>(DeviceConfig::kMaxStepGoal) && static_cast<uint32_t>(r.stepGoal) != config.stepGoal) {
    config.stepGoal = static_cast<uint32_t>(r.stepGoal);
    changed = true;
  }
  if (r.hasNudgeHour && r.nudgeHour >= 0 && r.nudgeHour <= 23 && r.nudgeHour != config.nudgeHour) {
    config.nudgeHour = static_cast<uint8_t>(r.nudgeHour);
    changed = true;
  }
  return changed;
}

// The app's list replaces the egg's, in its order (newest first), with the revision it came with.
// The last used network stays marked if the list still has it.
void replaceNetworks(NetworkList& networks, const std::vector<SavedNetwork>& list, uint32_t rev) {
  NetworkList next;
  for (const SavedNetwork& n : list) next.add(n.ssid, n.pass);  // past eight, the oldest are left out
  if (next.find(networks.lastUsed()) >= 0) next.setLastUsed(networks.lastUsed());
  next.setRev(rev);
  networks = next;
  next.clear();
}

// What the first request carries of the egg's care, and what its 200 does with it.
struct CareSent {
  bool group[kRemindGroups] = {};
  bool goal = false;
  std::vector<CheckOff> checkOffs;
};

void addCare(IngestRequest& req, const CareState& care, const DeviceConfig& config, CareSent& sent,
             std::vector<const CheckOff*>& checkOffs) {
  const bool cat = config.pet == Pet::Cat;
  for (int i = 0; i < kRemindGroups; i++) {
    Remind g = static_cast<Remind>(i);
    // Walks are a dog's, the litter box a cat's.
    if (!care.isChanged(g) || (g == Remind::Walk && cat) || (g == Remind::Litter && !cat)) continue;
    req.groups[i] = &care.group(g);
    req.groupAt[i] = care.changedAt(g);
    sent.group[i] = true;
  }
  if (cat && care.isGoalChanged()) {
    req.sendGoal = sent.goal = true;
    req.goal = config.stepGoal;
    req.goalAt = care.goalChangedAt();
  }
  for (size_t i = 0; i < care.outboxSize(); i++) {
    const CheckOff& c = care.outbox(i);
    if (c.undated || (c.kind == CareKind::Litter && !cat)) continue;  // a dog's litter would only come back refused
    checkOffs.push_back(&c);
    sent.checkOffs.push_back(c);
  }
  req.care = checkOffs.data();
  req.careCount = checkOffs.size();
}

// The first request's 200.
void takeCare(const IngestResponse& r, CareState& care, const CareSent& sent, SyncResult& out) {
  for (int i = 0; i < kRemindGroups; i++) {
    Remind g = static_cast<Remind>(i);
    if (!r.hasGroup[i]) continue;  // a backend from before section 9: what changed stays waiting
    if (sent.group[i]) {
      care.taken(g);
      out.careChanged = true;
      out.settingsSent++;
    }
    if (!care.isChanged(g) && care.apply(g, r.group[i])) out.careChanged = true;
  }
  if (sent.goal && r.hasGroup[static_cast<int>(Remind::Food)]) {
    care.goalTaken();
    out.careChanged = true;
    out.settingsSent++;
  }
  // A backend from before section 9 ignores the check-offs: they stay for the next sync.
  if (r.careAnswered)
    for (const CheckOff& c : sent.checkOffs)
      if (care.remove(c)) {
        out.careChanged = true;
        out.careSent++;
      }
  for (int k = 0; k < kCareKinds; k++)
    if (r.hasCare[k] && care.heardCare(static_cast<CareKind>(k), r.care[k])) out.careChanged = true;
  out.settingsRejected = r.rejectedSettings;
  out.careRejected = r.rejectedCare;
  out.refusals = r.refusals;
}

void wipe(std::vector<SavedNetwork>& list) {
  if (!list.empty()) memset(list.data(), 0, list.size() * sizeof(SavedNetwork));
  list.clear();
}

void wipe(std::string& s) {
  if (!s.empty()) memset(&s[0], 0, s.size());
  s.clear();
}

}  // namespace

const char* syncOutcomeName(SyncOutcome o) {
  switch (o) {
    case SyncOutcome::Never: return "never";
    case SyncOutcome::Ok: return "ok";
    case SyncOutcome::NoWifi: return "no wifi";
    case SyncOutcome::NotPaired: return "not paired";
    case SyncOutcome::AuthFailed: return "bad token";
    case SyncOutcome::ServerError: return "server error";
    case SyncOutcome::OutOfTime: return "out of time";
  }
  return "?";
}

SyncResult runSync(Network& net, Clock& clock, WalkQueue& queue, DeviceConfig& config, NetworkList& networks,
                   const SyncContext& ctx) {
  SyncResult r;
  if (!ctx.token || !ctx.token[0]) {
    r.outcome = SyncOutcome::NotPaired;
    return r;
  }
  if (networks.empty()) {
    r.outcome = SyncOutcome::NoWifi;
    return r;
  }
  const uint32_t start = net.ms();
  auto left = [&]() -> uint32_t {
    uint32_t used = net.ms() - start;
    return used < ctx.budgetMs ? ctx.budgetMs - used : 0;
  };

  size_t joined = 0;
  if (!net.connect(networks, std::min(left(), kConnectMaxMs), joined)) {
    net.disconnect();
    r.outcome = SyncOutcome::NoWifi;
    return r;
  }
  char joinedSsid[kSsidMax] = "";
  if (joined < networks.size()) {
    memcpy(joinedSsid, networks[joined].ssid, kSsidMax);
    if (networks.setLastUsed(joinedSsid)) r.networksChanged = true;
  }
  const int rssi = net.rssi();
  net.startTimeSync();

  bool timeKnown = false;
  // Real time arrived: shift walks recorded on an unset clock onto it, then set the clock chip.
  auto useRealTime = [&](uint32_t realNow) {
    int64_t delta = static_cast<int64_t>(realNow) - static_cast<int64_t>(clock.nowUtc());
    if (queue.rebaseClockUnset(delta) > 0) r.queueChanged = true;
    if (ctx.care && ctx.care->rebase(delta) > 0) r.careChanged = true;
    clock.setUtc(realNow);
    r.clockSet = true;
    r.clockMovedS = static_cast<int32_t>(std::max<int64_t>(INT32_MIN, std::min<int64_t>(INT32_MAX, delta)));
    timeKnown = true;
  };
  auto pollTime = [&]() {
    uint32_t epoch;
    if (!timeKnown && net.timeSynced(epoch)) useRealTime(epoch);
  };

  StepLog* const days = ctx.days;
  // Steps counted with no clock join today, which only goes up once the clock has a date for it.
  const bool needTime = !clock.valid() || queue.hasClockUnset() || (days && days->undated()) ||
                        (ctx.care && ctx.care->hasUndated());
  if (needTime) {
    // Never so long that the first request can't start: its response brings the server's time too.
    const uint32_t l = left();
    const uint32_t wait = l > kMinRequestMs ? std::min({kTimeWaitMs, l / 2, l - kMinRequestMs}) : 0;
    const uint32_t waitUntil = net.ms() + wait;
    while (!timeKnown) {
      const int32_t rest = static_cast<int32_t>(waitUntil - net.ms());
      if (rest <= 0) break;
      pollTime();
      if (!timeKnown) net.waitMs(std::min<uint32_t>(100, rest));  // never past waitUntil
    }
  }

  std::vector<std::string> attempted;
  std::vector<int32_t> attemptedDays;
  std::string body, response;
  bool first = true;
  bool retried = false;
  bool todaySent = false;
  // The app's network list, when a response brings one; applied once the last request is done.
  bool listCame = false;
  uint32_t listRev = 0;
  std::vector<SavedNetwork> list;
  CareSent careSent;
  std::vector<const CheckOff*> checkOffs;
  for (;;) {
    pollTime();

    std::vector<const Walk*> batch;
    for (size_t i = 0; i < queue.size() && batch.size() < kWalksPerRequest; i++) {
      const Walk& w = queue[i];
      if (w.clockUnset()) continue;  // never upload a timestamp from the wrong timeline
      char id[kWalkIdMax];
      formatWalkId(ctx.deviceId, w.startEpoch, id);
      if (std::find(attempted.begin(), attempted.end(), id) != attempted.end()) continue;
      batch.push_back(&w);
    }
    // Today's row once, as soon as it has a date (after the first response, when that brought the
    // time), then the finished days not tried yet.
    std::vector<const StepDay*> dayBatch;
    if (days) {
      uint32_t now = clock.nowUtc();
      if (days->settle(LocalNow{now, clock.utcOffsetS(now), clock.valid()}, config.stepGoal)) r.daysChanged = true;
      if (!todaySent && days->today().day >= 0) {
        dayBatch.push_back(&days->today());
        todaySent = true;
      }
      for (size_t i = 0; i < days->pendingCount() && dayBatch.size() < kDaysPerRequest; i++) {
        const StepDay& d = days->pending(i);
        if (std::find(attemptedDays.begin(), attemptedDays.end(), d.day) == attemptedDays.end()) dayBatch.push_back(&d);
      }
    }
    // The first request goes out even when empty: it reports battery and fetches config and time.
    if (!first && batch.empty() && dayBatch.empty()) break;
    if (left() < kMinRequestMs) {
      if (first) r.outcome = SyncOutcome::OutOfTime;
      break;
    }

    std::vector<std::string> batchIds;
    for (const Walk* w : batch) {
      char id[kWalkIdMax];
      formatWalkId(ctx.deviceId, w->startEpoch, id);
      batchIds.emplace_back(id);
    }
    IngestRequest req{ctx.deviceId, ctx.firmware, ctx.batteryPct, batch.data(), batch.size()};
    req.networksRev = networks.rev();
    req.wifiSsid = joinedSsid;
    req.wifiRssi = rssi;
    req.miles = config.miles;
    req.onScreen = ctx.onScreen && first;  // one notification for the sync, however many requests
    req.sendDays = days != nullptr;
    req.days = dayBatch.data();
    req.dayCount = dayBatch.size();
    if (first && ctx.care) addCare(req, *ctx.care, config, careSent, checkOffs);
    if (first) req.ota = ctx.ota;  // the reply's offer is read from the first response only
    if (first) req.catArt = ctx.catArt;  // and so is its cat_art
    std::vector<int32_t> batchDays;
    for (const StepDay* d : dayBatch)
      if (d != &days->today()) batchDays.push_back(d->day);
    // What the pet found, with the first request only: a 200 takes them all. Only this pet's: an egg
    // paired again as the other pet keeps the old one's.
    size_t findsInBody = 0;
    const Pet findsPet = config.pet;
    if (first && ctx.finds && ctx.finds->sendableCount(findsPet)) {
      findsInBody = std::min(ctx.finds->sendableCount(findsPet), FindLog::kMaxPending);
      findsJson(*ctx.finds, findsPet, findsInBody, ctx.deviceId, req.finds);
    }
    // A cat's toys used and traded, the same way, while the egg is a cat.
    size_t toysInBody = 0;
    if (first && ctx.toys && findsPet == Pet::Cat && ctx.toys->pendingCount()) {
      toysInBody = std::min(ctx.toys->pendingCount(), ToyBox::kMaxPending);
      toysJson(*ctx.toys, toysInBody, req.toys);
    }
    buildIngestBody(req, body);
    response.clear();
    int status = net.postIngest(body, ctx.token, left(), response);
    // The request never completed (no connection, or no answer in time): once a sync, again.
    if (status < 0 && !retried && left() >= kMinRequestMs) {
      retried = true;
      response.clear();
      status = net.postIngest(body, ctx.token, left(), response);
    }
    r.httpStatus = status;

    IngestResponse parsed;
    if (status == 401) {
      r.outcome = SyncOutcome::AuthFailed;
      break;
    }
    bool ok = status == 200 && parseIngestResponse(response, parsed);
    wipe(response);  // it may carry the networks' passwords
    if (!ok) {
      r.outcome = SyncOutcome::ServerError;
      break;
    }
    r.outcome = SyncOutcome::Ok;
    // A backend from before section 9 ignores the finds, as it does check-offs: they stay for the
    // next sync. So do ones the backend refused because the egg is another pet there now (the
    // config below brings that pet): they wait for the egg to be their pet again.
    const bool otherPet = parsed.hasPet && parsed.pet != findsPet;
    if (findsInBody && parsed.findsAnswered && !otherPet) {
      ctx.finds->dropSent(findsPet, findsInBody);
      r.findsSent = findsInBody;
      r.findsChanged = true;
    }
    // Stored or refused for good, they are done with; a backend that couldn't store them, or is
    // from before them, leaves "rejected_toys" out, and they stay for the next sync.
    if (toysInBody && parsed.toysAnswered && !otherPet) {
      ctx.toys->dropSent(toysInBody);
      r.toysSent = toysInBody;
      r.toysChanged = true;
    }
    if (parsed.unpaired) r.unpaired = true;  // keep going: the backend still takes the walks
    // A revision only ever goes with a list applied, or the egg would never ask for it again.
    if (parsed.hasNetworks && parsed.hasNetworksRev) {
      wipe(list);
      list.swap(parsed.networks);
      listRev = parsed.networksRev;
      listCame = true;
    }
    wipe(parsed.networks);

    for (const std::string& id : parsed.accepted)
      if (queue.removeId(ctx.deviceId, id.c_str())) r.uploaded++;
    for (const std::string& id : parsed.rejected)
      if (queue.removeId(ctx.deviceId, id.c_str())) r.dropped++;
    if (r.uploaded || r.dropped) r.queueChanged = true;
    attempted.insert(attempted.end(), batchIds.begin(), batchIds.end());
    if (days) {
      // Today stays whichever list it is in: it goes up again at the next sync.
      for (int32_t day : parsed.acceptedDays)
        if (day != days->today().day && days->removePending(day)) r.daysUploaded++;
      for (int32_t day : parsed.rejectedDays)
        if (day != days->today().day && days->removePending(day)) r.daysDropped++;
      if (r.daysUploaded || r.daysDropped) r.daysChanged = true;
      if (parsed.hasStreak && days->adoptStreak(parsed.streakDay, parsed.streakDays)) r.daysChanged = true;
      attemptedDays.insert(attemptedDays.end(), batchDays.begin(), batchDays.end());
    }

    if (first) {
      // The goal changed on the egg comes back from a backend that took it, as the later change.
      const bool keepGoal = ctx.care && ctx.care->isGoalChanged() &&
                            !(careSent.goal && parsed.hasGroup[static_cast<int>(Remind::Food)]);
      if (applyConfig(parsed, config, r.petChanged, keepGoal)) r.configChanged = true;
      if (ctx.care) takeCare(parsed, *ctx.care, careSent, r);
      if (parsed.otaOk) r.otaOk = true;
      if (parsed.hasOffer) {
        r.hasOffer = true;
        r.offer = parsed.offer;
        r.downloadUrl.swap(parsed.downloadUrl);
      }
      if (parsed.hasCatArt) {
        r.hasCatArt = true;
        r.catArtNone = parsed.catArtNone;
        memcpy(r.catArtSha, parsed.catArtSha, sizeof(r.catArtSha));
        r.catArtSize = parsed.catArtSize;
        r.catArtUrl.swap(parsed.catArtUrl);
      }
      // NTP blocked or slow: the server's clock is good to a second or two, which beats a walk
      // stuck in the queue forever.
      if (!timeKnown && needTime && parsed.serverEpoch >= kEarliestValidEpoch) useRealTime(parsed.serverEpoch);
    }
    first = false;
  }

  // The clock chip gets internet time on every sync; give a slow NTP answer a moment if there is
  // budget left.
  if (r.outcome == SyncOutcome::Ok) {
    uint32_t waitUntil = net.ms() + std::min(kTimeWaitMs / 2, left());
    while (!timeKnown && static_cast<int32_t>(waitUntil - net.ms()) > 0) {
      pollTime();
      if (!timeKnown) net.waitMs(100);
    }
  }
  if (!(ctx.keepWifi && r.outcome == SyncOutcome::Ok)) net.disconnect();
  // An unpaired egg forgets its networks anyway (the caller does that, with the token).
  if (listCame && !r.unpaired) {
    replaceNetworks(networks, list, listRev);
    r.networksReplaced = r.networksChanged = true;
  }
  wipe(list);
  return r;
}

}  // namespace luna
