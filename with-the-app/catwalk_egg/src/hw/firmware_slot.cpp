#include "firmware_slot.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_system.h>

namespace {

// Kept apart from NvsStorage's "luna" namespace: these belong to the slots, not the app.
constexpr const char* kNamespace = "lunaota";
constexpr const char* kArmedKey = "armed";  // the build the crash guard watches: one that came over the air and confirmed
constexpr const char* kFellKey = "fell";    // the build the guard went back from, until the app has heard

// Survives a crash or a watchdog reset (not a power cut): the run of crashes so far, and whose.
constexpr uint32_t kCrashMagic = 0x4c43524fu;  // "LCRO"
RTC_NOINIT_ATTR uint32_t gCrashMagic;
RTC_NOINIT_ATTR uint32_t gCrashBuild;
RTC_NOINIT_ATTR uint32_t gCrashCount;

bool crashReset(esp_reset_reason_t why) {
  return why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
}

uint32_t readU32(const char* key) {
  Preferences p;
  if (!p.begin(kNamespace, true)) return 0;
  uint32_t v = p.isKey(key) ? p.getUInt(key, 0) : 0;
  p.end();
  return v;
}

void writeU32(const char* key, uint32_t v) {
  Preferences p;
  if (!p.begin(kNamespace, false)) return;
  if (v) p.putUInt(key, v);
  else if (p.isKey(key)) p.remove(key);
  p.end();
}

// The probation ran out: give the build up. The chip boots the firmware before.
void onDeadline(void*) {
  Serial.println("update: not confirmed in time: going back to the firmware before");
  if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();  // a restart rolls it back too
}

void onSteady(void*) { gCrashCount = 0; }

}  // namespace

void EspFirmwareSlot::begin() {
  running_ = esp_ota_get_running_partition();
  spare_ = esp_ota_get_next_update_partition(nullptr);
  if (spare_ == running_) spare_ = nullptr;  // one app slot: no updates over the air
  esp_ota_img_states_t state;
  unconfirmed_ = running_ && esp_ota_get_state_partition(running_, &state) == ESP_OK &&
                 state == ESP_OTA_IMG_PENDING_VERIFY;
  fellFrom_ = readU32(kFellKey);
  if (fellFrom_ && unconfirmed_) {
    // The guard went back here: this is the firmware that ran fine before the update, so it is
    // trusted at once rather than put on probation again.
    esp_ota_mark_app_valid_cancel_rollback();
    unconfirmed_ = false;
  }
  if (unconfirmed_) {
    esp_timer_create_args_t args = {};
    args.callback = onDeadline;
    args.name = "ota-deadline";
    if (esp_timer_create(&args, &deadline_) == ESP_OK)
      esp_timer_start_once(deadline_, static_cast<uint64_t>(kProbationMs) * 1000);
  }
  guardCrashes();
}

void EspFirmwareSlot::guardCrashes() {
  if (gCrashMagic != kCrashMagic || gCrashBuild != build_) {
    gCrashMagic = kCrashMagic;
    gCrashBuild = build_;
    gCrashCount = 0;
  }
  gCrashCount = crashReset(esp_reset_reason()) ? gCrashCount + 1 : 0;
  esp_timer_create_args_t args = {};
  args.callback = onSteady;
  args.name = "ota-steady";
  if (esp_timer_create(&args, &steady_) == ESP_OK) esp_timer_start_once(steady_, static_cast<uint64_t>(kSteadyMs) * 1000);

  if (gCrashCount < kCrashesToFallBack || unconfirmed_ || !spare_ || build_ == 0) return;
  if (readU32(kArmedKey) != build_) return;  // a USB flash, or the firmware the guard already went back to
  writeU32(kArmedKey, 0);
  writeU32(kFellKey, build_);
  // Checks the other slot holds a firmware for this chip before choosing it.
  if (esp_ota_set_boot_partition(spare_) != ESP_OK) {
    writeU32(kFellKey, 0);
    return;
  }
  gCrashCount = 0;
  esp_restart();
}

void EspFirmwareSlot::describe(char* out, size_t cap) const {
  if (!running_) {
    snprintf(out, cap, "no app slot found");
    return;
  }
  int at = snprintf(out, cap, "%s (running)", running_->label);
  if (spare_ && at >= 0 && static_cast<size_t>(at) < cap)
    at += snprintf(out + at, cap - at, ", %s spare: %lu KB", spare_->label, static_cast<unsigned long>(spare_->size / 1024));
  else if (at >= 0 && static_cast<size_t>(at) < cap)
    at += snprintf(out + at, cap - at, ", NO SPARE SLOT: one USB flash of the two-slot table first");
  if (unconfirmed_ && at >= 0 && static_cast<size_t>(at) < cap)
    at += snprintf(out + at, cap - at, ", ON PROBATION until a sync confirms it");
  if (fellFrom_ && at >= 0 && static_cast<size_t>(at) < cap)
    snprintf(out + at, cap - at, ", WENT BACK from build %lu, which kept crashing", static_cast<unsigned long>(fellFrom_));
}

uint8_t EspFirmwareSlot::spareIndex() {
  if (!spare_) return 0xff;
  return static_cast<uint8_t>(spare_->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0);
}

bool EspFirmwareSlot::erase(uint32_t offset, uint32_t len) {
  return spare_ && esp_partition_erase_range(spare_, offset, len) == ESP_OK;
}

bool EspFirmwareSlot::write(uint32_t offset, const uint8_t* data, size_t len) {
  return spare_ && esp_partition_write(spare_, offset, data, len) == ESP_OK;
}

bool EspFirmwareSlot::read(uint32_t offset, uint8_t* data, size_t len) {
  return spare_ && esp_partition_read(spare_, offset, data, len) == ESP_OK;
}

// esp_ota_set_boot_partition() checks the image (its header, segments and appended hash, and that
// it is for this chip) before it writes the choice, which the bootloader takes as a new build.
bool EspFirmwareSlot::activate() {
  if (!spare_) return false;
  esp_err_t err = esp_ota_set_boot_partition(spare_);
  if (err != ESP_OK) Serial.printf("update: the chip won't boot the download (%s)\n", esp_err_to_name(err));
  return err == ESP_OK;
}

void EspFirmwareSlot::restart() {
  Serial.flush();
  delay(50);
  esp_restart();
}

void EspFirmwareSlot::confirm() {
  if (!unconfirmed_) return;
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) return;
  unconfirmed_ = false;
  if (deadline_) esp_timer_stop(deadline_);
  writeU32(kArmedKey, build_);  // the crash guard watches it from now on
}

void EspFirmwareSlot::rollBack() {
  Serial.flush();
  // Fails only when there is nothing valid to go back to: then this build stays.
  if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) confirm();
}

uint32_t EspFirmwareSlot::fellBackFrom() {
  if (!fellFrom_ || fellReported_) return 0;
  fellReported_ = true;
  writeU32(kFellKey, 0);
  return fellFrom_;
}
