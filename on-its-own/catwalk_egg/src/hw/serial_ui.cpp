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
  if (v.unhatched) {
    Serial.printf("[idle] egg, battery %s, %u%% shaken to hatch\n", batteryText(v.batteryPct, v.charging, battery),
                  static_cast<unsigned>(v.hatch));
    return;
  }
  if (v.catHatching) {
    Serial.printf("[idle] hatching, %d%% drawn\n", v.catPct);
    return;
  }
  if (v.refresh && v.stepsToday == lastSteps_ && v.charging == lastCharging_) return;
  lastSteps_ = v.stepsToday;
  lastCharging_ = v.charging;
  Serial.printf("[idle] battery %s%s, %lu of %lu steps today%s, %s%s\n", batteryText(v.batteryPct, v.charging, battery),
                v.clockValid ? "" : ", CLOCK NOT SET", static_cast<unsigned long>(v.stepsToday),
                static_cast<unsigned long>(v.stepGoal), v.moving ? ", moving" : "",
                v.mood == luna::Mood::Restless ? "hungry" : luna::moodName(v.mood), v.fed ? ", FED!" : "");
}

void SerialUi::showStats(const luna::StatsView& v) {
  Serial.printf("[stats] today %lu steps, streak %lu (best %lu), %lu day(s) met, all time %lu steps\n",
                static_cast<unsigned long>(v.daySteps[luna::DeviceStats::kDays - 1]),
                static_cast<unsigned long>(v.streak), static_cast<unsigned long>(v.bestStreak),
                static_cast<unsigned long>(v.daysMet), static_cast<unsigned long>(v.totalSteps));
}

void SerialUi::showInfo(const luna::InfoView& v) {
  char battery[16];
  if (v.resetAsk) {
    Serial.println("[info] reset the egg?");
    return;
  }
  Serial.printf("[info] firmware %s, battery %s, %s, %lu steps\n", v.firmware,
                batteryText(v.batteryPct, v.charging, battery), v.hatched ? "hatched" : "not hatched",
                static_cast<unsigned long>(v.totalSteps));
}

void SerialUi::showSetup(const luna::SetupView& v) {
  switch (v.page) {
    case luna::SetupPage::Meet:
      Serial.printf("[setup] meet your cat: %u frame(s) drawn, %d reroll(s) left\n",
                    static_cast<unsigned>(v.cat.frame_count), v.rerollsLeft);
      return;
    case luna::SetupPage::AskReroll: Serial.println("[setup] reroll?"); return;
    case luna::SetupPage::AskKeep: Serial.println("[setup] keep this cat?"); return;
    case luna::SetupPage::Bow: Serial.printf("[setup] bow tie %d\n", v.bow); return;
    case luna::SetupPage::Height:
      if (v.metric) Serial.printf("[setup] height %u cm\n", static_cast<unsigned>(v.heightCm));
      else Serial.printf("[setup] height %u ft %u in\n", static_cast<unsigned>(v.feet), static_cast<unsigned>(v.inches));
      return;
    case luna::SetupPage::Date:
      Serial.printf("[setup] date %04u-%02u-%02u\n", static_cast<unsigned>(v.year), static_cast<unsigned>(v.month),
                    static_cast<unsigned>(v.day));
      return;
    case luna::SetupPage::Time:
      Serial.printf("[setup] time %02u:%02u\n", static_cast<unsigned>(v.hour), static_cast<unsigned>(v.minute));
      return;
  }
}

void SerialUi::showPowerOff() { Serial.println("[off] bye"); }
void SerialUi::showSwitchingOff() {
  Serial.println("[off] switching off");
}

void SerialUi::showMenu(const luna::MenuView& v) {
  switch (v.page) {
    case luna::MenuPage::Localization:
      Serial.println("[menu] localization");
      return;
    case luna::MenuPage::Menu:
      Serial.printf("[menu] sound %s\n", v.sound ? "on" : "off");
      return;
    case luna::MenuPage::Reminders:
      Serial.printf("[menu] reminders: food %s (%u), litter %s (%u)\n", v.on[1] ? "on" : "off",
                    static_cast<unsigned>(v.count[1]), v.on[2] ? "on" : "off", static_cast<unsigned>(v.count[2]));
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

void SerialUi::showRing(const luna::RingView& v) {
  Serial.printf("[ring] %s reminder\n", luna::remindName(v.group));
}

void SerialUi::setStyle(const luna::ScreenStyle& st) {
  pet_ = st.pet;
  Serial.printf("[style] %s, distances in %s\n", st.pet == luna::Pet::Cat ? "a cat" : "an egg", st.miles ? "miles" : "km");
}

void SerialUi::keyPressed(luna::Key k) {
  static const char* const names[] = {
      "none", "stats", "pet", "info", "back", "page", "units",
      "menu", "care", "reminders", "goal", "sound", "treasures", "feed", "clean litter", "fetch", "play",
      "walk reminders", "food reminders", "litter reminders", "on/off", "-", "+", "previous time", "next time",
      "add a time", "remove the time",
      "clump 1", "clump 2", "clump 3",
      "toys",
      "previous page", "next page",
      "later",
      "trade",
      "reroll", "keep", "yes", "bow tie", "next", "height units", "up 1", "up 2", "up 3", "down 1", "down 2", "down 3",
      "reset egg",
      "time",
      "height", "localization", "English", "Slovak", "12-hour", "24-hour"};
  static_assert(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(luna::Key::Clock24h) + 1,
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
