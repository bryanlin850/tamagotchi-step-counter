// nvs_storage.h
// Settings, the step log, care, finds, toys and the hatched cat in the ESP32's NVS flash
// (Preferences); the cat's pack in the FAT partition (/cat.lcat). NVS writes are wear-levelled and
// survive a power cut mid-write: either the old value or the new one is there.
#pragma once

#include <Preferences.h>

#include "../core/hal.h"

class NvsStorage : public luna::Storage {
 public:
  bool begin();

  bool loadConfig(luna::DeviceConfig& c) override;
  bool saveConfig(const luna::DeviceConfig& c) override;
  bool loadStepLog(luna::StepLog& log) override;
  bool saveStepToday(const luna::StepLog& log) override;
  bool saveStepLog(const luna::StepLog& log) override;
  bool loadCare(luna::CareState& care) override;
  bool saveCare(const luna::CareState& care) override;
  bool loadFinds(luna::FindLog& log) override;
  bool saveFinds(const luna::FindLog& log) override;
  bool loadToys(luna::ToyBox& box) override;
  bool saveToys(const luna::ToyBox& box) override;
  bool loadHatch(luna::HatchSave& h) override;
  bool saveHatch(const luna::HatchSave& h) override;
  uint32_t loadLastTime() override;
  void saveLastTime(uint32_t epoch) override;
  uint8_t* catBuffer(size_t len) override;
  uint8_t* loadCatPack(size_t& len, uint8_t sha[luna::kSha256Bytes]) override;
  bool saveCatPack(const uint8_t* bytes, size_t len, const uint8_t sha[luna::kSha256Bytes]) override;
  void removeCatPack() override;
  void saveCatLook(const char* json) override;
  size_t loadCatLook(char* out, size_t cap) override;

 private:
  bool fat(bool format);

  Preferences prefs_;
  bool open_ = false;
  bool fat_ = false;
  bool fatTried_ = false;  // looked for once and not there
};
