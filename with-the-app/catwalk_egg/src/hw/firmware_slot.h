// firmware_slot.h
// The egg's two app slots (partitions.csv) for updates over Wi-Fi (src/core/ota.h, docs/ota.md):
// the spare one an update is written into, and the chip's boot choice between them.
//
// A new build starts on probation (the bootloader's rollback, which esp32 core 3.x builds in): the
// sketch's verifyRollbackLater() leaves the decision to the app, which confirms the build once a
// sync has reached the backend. Until then any restart, a crash included, boots the firmware before,
// and so does a deadline: a build that hasn't confirmed itself within kProbationMs (it hangs, or
// can't reach Wi-Fi) is given up on.
//
// The crash guard covers a build that confirmed and then went bad: three crash or watchdog resets in
// a row, each within kSteadyMs of the start before it, boot the other slot again. It only acts for
// a build that came over the air and confirmed itself (never a USB flash, never the firmware it went
// back to), at most once, and leaves the build it went back from for fellBackFrom(), which the app
// reports to the backend as "crashed".
#pragma once

#include <esp_partition.h>
#include <esp_timer.h>

#include "../core/hal.h"

class EspFirmwareSlot : public luna::FirmwareSlot {
 public:
  static constexpr uint32_t kProbationMs = 4 * 60 * 1000;  // to confirm, or back to the build before
  static constexpr uint32_t kSteadyMs = 10 * 60 * 1000;    // running this long ends a run of crashes
  static constexpr uint32_t kCrashesToFallBack = 3;

  explicit EspFirmwareSlot(uint32_t build) : build_(build) {}

  // First thing in setup(): finds the slots, starts the probation deadline, and runs the crash
  // guard (which may restart into the other slot here and now).
  void begin();
  // For the log: "app0 (running), app1 spare: 3072 KB", and the probation or fall-back, if any.
  void describe(char* out, size_t cap) const;

  uint32_t spareBytes() override { return spare_ ? spare_->size : 0; }
  uint8_t spareIndex() override;
  bool erase(uint32_t offset, uint32_t len) override;
  bool write(uint32_t offset, const uint8_t* data, size_t len) override;
  bool read(uint32_t offset, uint8_t* data, size_t len) override;
  bool activate() override;
  void restart() override;
  bool unconfirmed() override { return unconfirmed_; }
  void confirm() override;
  void rollBack() override;
  uint32_t fellBackFrom() override;

 private:
  void guardCrashes();

  uint32_t build_;
  const esp_partition_t* running_ = nullptr;
  const esp_partition_t* spare_ = nullptr;
  bool unconfirmed_ = false;
  uint32_t fellFrom_ = 0;
  bool fellReported_ = false;
  esp_timer_handle_t deadline_ = nullptr;
  esp_timer_handle_t steady_ = nullptr;
};
