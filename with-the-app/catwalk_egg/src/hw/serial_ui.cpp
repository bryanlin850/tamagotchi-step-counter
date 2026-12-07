#include "serial_ui.h"

#include <Arduino.h>

namespace {

// "72%", or "charging": on the charger the percentage reads high.
const char* batteryText(int pct, bool charging, char (&out)[16]) {
  if (charging) return "charging";
  snprintf(out, sizeof(out), "%d%%", pct);
  return out;
}

}  // namespace

void SerialUi::showIdle(const luna::IdleView& v) {
  char battery[16];
  if (pet_ == luna::Pet::Cat) {
    if (v.refresh && v.stepsToday == lastSteps_ && v.charging == lastCharging_) return;
    lastSteps_ = v.stepsToday;
    lastCharging_ = v.charging;
    Serial.printf("[idle] battery %s, last sync %s%s, %lu of %lu steps today%s, %s%s\n",
                  batteryText(v.batteryPct, v.charging, battery),
                  luna::syncOutcomeName(v.lastSync), v.clockValid ? "" : ", CLOCK NOT SET",
                  static_cast<unsigned long>(v.stepsToday), static_cast<unsigned long>(v.stepGoal),
                  v.moving ? ", moving" : "", v.mood == luna::Mood::Restless ? "hungry" : luna::moodName(v.mood),
                  v.fed ? ", FED!" : "");
    return;
  }
  Serial.printf("[idle] battery %s, %u walk(s) queued, last sync %s%s", batteryText(v.batteryPct, v.charging, battery),
                static_cast<unsigned>(v.queued), luna::syncOutcomeName(v.lastSync), v.clockValid ? "" : ", CLOCK NOT SET");
  if (v.sinceLastWalkS != UINT32_MAX) Serial.printf(", last walk %lu min ago", v.sinceLastWalkS / 60);
  Serial.printf(", %s\n", luna::moodName(v.mood));
}

void SerialUi::showWalking(const luna::WalkingView& v) {
  Serial.printf("[walking] %lu:%02lu  %lu steps  %.0f m%s\n", v.elapsedS / 60, v.elapsedS % 60, v.steps, v.distanceM,
                v.moving ? "" : "  (standing)");
}

void SerialUi::showSummary(const luna::SummaryView& v) {
  if (v.noStepsMin) Serial.printf("[summary] no step for %lu min: the walk ended itself, at its last step\n", v.noStepsMin);
  if (!v.saved) {
    Serial.printf("[summary] %lu s is too short for a walk; not saved\n", v.durationS);
    return;
  }
  Serial.printf("[summary] %lu min, %lu steps, %.0f m\n", v.durationS / 60, v.steps, v.distanceM);
}

void SerialUi::showStats(const luna::StatsView& v) {
  if (pet_ != luna::Pet::Dog) {
    Serial.printf("[stats] today %lu steps, streak %lu (best %lu), %lu day(s) met, all time %lu steps, %u day(s) to upload\n",
                  static_cast<unsigned long>(v.daySteps[luna::DeviceStats::kDays - 1]),
                  static_cast<unsigned long>(v.streak), static_cast<unsigned long>(v.bestStreak),
                  static_cast<unsigned long>(v.daysMet), static_cast<unsigned long>(v.totalSteps),
                  static_cast<unsigned>(v.daysQueued));
    return;
  }
  Serial.printf("[stats] today %lu walk(s) %.0f m, 7 days %lu walk(s) %.0f m, all time %lu walk(s) %.1f km, %u queued\n",
                v.today.walks, v.today.distanceM, v.week.walks, v.week.distanceM, v.allTime.walks,
                v.allTime.distanceM / 1000.0f, static_cast<unsigned>(v.queued));
}

void SerialUi::showInfo(const luna::InfoView& v) {
  char battery[16];
  Serial.printf("[info] %s, firmware %s, battery %s, last sync %s, %u queued, %u network(s) saved, last used \"%s\"\n",
                v.deviceId, v.firmware, batteryText(v.batteryPct, v.charging, battery), luna::syncOutcomeName(v.lastSync),
                static_cast<unsigned>(v.queued), static_cast<unsigned>(v.savedNetworks), v.lastNetwork);
}

void SerialUi::showSetup(const luna::SetupView& v) {
  static const char* const steps[] = {"waiting for a phone", "phone connected", "joining", "checking the internet from",
                                      "could not join", "joined", "paired"};
  Serial.printf("[setup] code %s on Bluetooth as %s: %s", v.code, v.radioName, steps[static_cast<int>(v.step)]);
  if (v.network[0]) Serial.printf(" \"%s\"", v.network);
  if (v.step == luna::SetupStep::JoinFailed)
    Serial.print(v.notFound ? " (not found)" : v.noAnswer ? " (no answer)" : v.noInternet ? " (no internet)" : " (wrong password)");
  if (v.wrongCode) Serial.print(", a phone tried a wrong code");
  if (v.counting) Serial.printf(", %lu s left\n", static_cast<unsigned long>(v.msLeft / 1000));
  else Serial.println(v.step == luna::SetupStep::Paired ? "" : ", no time limit while a phone is connected");
}

void SerialUi::showSyncing() { Serial.println("[sync] syncing..."); }

void SerialUi::showSyncResult(const luna::SyncResult& r) {
  char clockSet[40] = "";
  if (r.clockSet) snprintf(clockSet, sizeof(clockSet), ", clock set (moved %+ld s)", static_cast<long>(r.clockMovedS));
  Serial.printf("[sync] %s (HTTP %d): %u uploaded, %u dropped%s%s%s%s\n", luna::syncOutcomeName(r.outcome),
                r.httpStatus, static_cast<unsigned>(r.uploaded), static_cast<unsigned>(r.dropped), clockSet,
                r.configChanged ? ", new config" : "",
                r.networksReplaced ? ", Wi-Fi networks from the app" : "",
                r.unpaired ? ", UNPAIRED from the app: token and networks forgotten" : "");
  if (r.daysUploaded || r.daysDropped)
    Serial.printf("[sync] %u finished day(s) uploaded, %u dropped\n", static_cast<unsigned>(r.daysUploaded),
                  static_cast<unsigned>(r.daysDropped));
  if (r.settingsSent || r.careSent || r.settingsRejected || r.careRejected)
    Serial.printf("[sync] care: %u setting(s) and %u check-off(s) taken, %u and %u refused\n",
                  static_cast<unsigned>(r.settingsSent), static_cast<unsigned>(r.careSent),
                  static_cast<unsigned>(r.settingsRejected), static_cast<unsigned>(r.careRejected));
  for (const std::string& why : r.refusals) Serial.printf("[sync] refused %s\n", why.c_str());
  if (r.petChanged) Serial.println("[sync] the app made this egg a different pet");
  if (r.hasOffer)
    Serial.printf("[sync] update offered: %s (build %lu, %lu bytes)%s\n", r.offer.version,
                  static_cast<unsigned long>(r.offer.build), static_cast<unsigned long>(r.offer.size),
                  r.downloadUrl.empty() ? "" : ", with its download link");
}

void SerialUi::showPowerOff() { Serial.println("[off] bye"); }
void SerialUi::showSwitchingOff() {
  Serial.println(pet_ == luna::Pet::Cat ? "[off] steps saved, switching off" : "[off] switching off");
}

void SerialUi::showMenu(const luna::MenuView& v) {
  switch (v.page) {
    case luna::MenuPage::Menu:
      Serial.printf("[menu] sound %s\n", v.sound ? "on" : "off");
      return;
    case luna::MenuPage::Reminders:
      Serial.printf("[menu] reminders: walk %s (%u), food %s (%u), litter %s (%u)\n", v.on[0] ? "on" : "off",
                    static_cast<unsigned>(v.count[0]), v.on[1] ? "on" : "off", static_cast<unsigned>(v.count[1]),
                    v.on[2] ? "on" : "off", static_cast<unsigned>(v.count[2]));
      return;
    case luna::MenuPage::Reminder: {
      Serial.printf("[menu] %s reminders %s:", luna::remindName(v.group), v.times.on ? "on" : "off");
      for (int i = 0; i < v.times.count; i++) {
        char hhmm[luna::kHhMmLen];
        luna::formatHhMm(v.times.at[i], hhmm);
        Serial.printf(i == v.index ? " [%s]" : " %s", hhmm);
      }
      Serial.println();
      return;
    }
    case luna::MenuPage::Goal:
      Serial.printf("[menu] daily goal %lu steps\n", static_cast<unsigned long>(v.stepGoal));
      return;
  }
}

void SerialUi::showCare(const luna::CareView& v) {
  switch (v.page) {
    case luna::CarePage::Care: Serial.println("[care]"); return;
    case luna::CarePage::Feed: Serial.println("[care] fed: food checked off"); return;
    case luna::CarePage::Litter:
      if (v.done) Serial.println("[care] litter clean: checked off");
      else Serial.printf("[care] litter: %d clump(s) left\n", __builtin_popcount(v.clumps));
      return;
  }
}

void SerialUi::showUpdate(const luna::UpdateView& v) {
  using luna::UpdateStage;
  // The progress only every 10 %, and each stage once.
  static UpdateStage last = UpdateStage::UpToDate;
  static int lastTenth = -1;
  const int tenth = v.size ? static_cast<int>(static_cast<uint64_t>(v.done) * 10 / v.size) : 0;
  const bool counting = v.stage == UpdateStage::Downloading || v.stage == UpdateStage::Verifying;
  if (v.stage == last && (!counting || tenth == lastTenth)) return;
  last = v.stage;
  lastTenth = tenth;
  switch (v.stage) {
    case UpdateStage::Offer:
      Serial.printf("[update] %s is ready (running %s), battery %d%%%s\n", v.version, v.running, v.batteryPct,
                    v.power == luna::UpdatePower::Plugged ? ", plugged in"
                    : v.power == luna::UpdatePower::TooLow ? ": too low, plug in"
                    : v.power == luna::UpdatePower::Low    ? ": low, plug in first"
                                                           : "");
      return;
    case UpdateStage::UpToDate:
      Serial.printf("[update] up to date: %s%s\n", v.running, v.devBuild ? " (a development build)" : "");
      return;
    case UpdateStage::NoSlot: Serial.println("[update] this egg's flash has one app slot: one more USB flash first"); return;
    case UpdateStage::Done: Serial.printf("[update] updated to %s\n", v.version); return;
    case UpdateStage::Stopped: Serial.printf("[update] stopped: %s\n", luna::otaErrorCode(v.error)); return;
    case UpdateStage::Undone: Serial.printf("[update] UNDONE (%s): back on %s\n", luna::otaErrorCode(v.error), v.running); return;
    case UpdateStage::Checking: Serial.printf("[update] asking for %s\n", v.version); return;
    case UpdateStage::Downloading:
      Serial.printf("[update] downloading %s: %lu of %lu bytes\n", v.version, static_cast<unsigned long>(v.done),
                    static_cast<unsigned long>(v.size));
      return;
    case UpdateStage::Reconnecting: Serial.println("[update] Wi-Fi dropped: joining again"); return;
    case UpdateStage::Verifying:
      Serial.printf("[update] checking the download: %lu of %lu bytes\n", static_cast<unsigned long>(v.done),
                    static_cast<unsigned long>(v.size));
      return;
    case UpdateStage::Restarting: Serial.printf("[update] %s checks out: restarting into it\n", v.version); return;
    case UpdateStage::Finishing: Serial.printf("[update] %s on probation: a sync to confirm it\n", v.version); return;
  }
}

void SerialUi::showRing(const luna::RingView& v) {
  Serial.printf("[ring] %s reminder\n", luna::remindName(v.group));
}

void SerialUi::setStyle(const luna::ScreenStyle& st) {
  pet_ = st.pet;
  Serial.printf("[style] %s, a %s, distances in %s\n", st.petName, luna::petText(st.pet), st.miles ? "miles" : "km");
}

void SerialUi::keyPressed(luna::Key k) {
  static const char* const names[] = {
      "none",      "stats",       "pet",          "info",        "back",     "page",  "sync now", "units",
      "pair",      "cancel",      "drive",        "menu",        "care",     "reminders", "goal", "sound",
      "treasures", "feed",        "clean litter", "fetch",       "play",     "walk reminders",
      "food reminders", "litter reminders", "on/off", "-", "+", "previous time", "next time", "add a time",
      "remove the time", "clump 1", "clump 2", "clump 3", "toys", "previous page", "next page", "update",
      "install", "stop", "later", "trade"};
  static_assert(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(luna::Key::Trade) + 1,
                "a name for every Key, in its order");
  size_t i = static_cast<size_t>(k);
  Serial.printf("[tap] %s\n", i < sizeof(names) / sizeof(names[0]) ? names[i] : "?");
}

void SerialUi::showGame(const luna::GameView& v) {
  if (v.move == lastMove_ && v.count == lastCount_) return;
  static const char* const moves[] = {"ready", "run", "pickup", "carry", "drop", "watch", "stalk", "pounce", "swipe", "hold"};
  static_assert(sizeof(moves) / sizeof(moves[0]) == static_cast<size_t>(luna::PetMove::Hold) + 1, "a name for every move");
  lastMove_ = v.move;
  lastCount_ = v.count;
  Serial.printf("[%s] %s at %d,%d, %u so far\n", v.kind == luna::GameKind::Fetch ? "fetch" : "play",
                moves[static_cast<size_t>(v.move)], v.petX, v.petY, v.count);
}

void SerialUi::showFind(const luna::FindView& v) {
  const luna::Item& it = luna::itemAt(v.pet, v.item);
  lastCount_ = UINT16_MAX;
  Serial.printf("[find] %s (%s)%s, %u of it, %d of %d kinds%s\n", it.id, it.name, v.isNew ? " NEW" : "", v.count, v.kinds,
                luna::itemCount(v.pet), v.more ? ", more to show" : "");
}

void SerialUi::showTreasures(const luna::TreasuresView& v) {
  int kinds = 0;
  for (int i = 0; i < luna::itemCount(pet_); i++) kinds += v.counts[i] ? 1 : 0;
  Serial.printf("[treasures] %d of %d found, page %d\n", kinds, luna::itemCount(pet_), v.page + 1);
}

void SerialUi::showToys(const luna::ToysView& v) {
  luna::Use use = v.kind == luna::GameKind::Fetch ? luna::Use::Fetch : luna::Use::Play;
  const char* inUse = v.inUse == luna::kNoToy ? luna::ownToyLabel(v.pet, use) : luna::itemAt(v.pet, v.inUse).id;
  Serial.printf("[toys] %s: %s%s\n", v.kind == luna::GameKind::Fetch ? "fetch" : "play", inUse,
                v.locked >= 0 ? ", tapped one not found yet" : "");
}
