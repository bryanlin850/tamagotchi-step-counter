// nvs_storage.h
// The walk queue, stats, settings, saved Wi-Fi networks, the upload token and a cat's step log in the ESP32's NVS
// flash (Preferences); a hatched cat's pack in the FAT partition (/cat.lcat). NVS writes are wear-levelled and survive a power cut mid-write: either the
// old value or the new one is there. NVS is not encrypted: anyone with the egg and a USB cable can
// read the Wi-Fi passwords and the token out of it.
#pragma once

#include <Preferences.h>

#include "../core/hal.h"

class NvsStorage : public luna::Storage {
 public:
  bool begin();

  // The egg's id, kept from the first start of 1.1.0 or later on (walk.h); "" when none is kept.
  void loadDeviceId(char out[luna::kDeviceIdMax]);
  bool saveDeviceId(const char* id);
  // Whether anything at all is kept: an egg that has run before. A new one, or one whose flash was
  // erased, keeps nothing until its first save.
  bool usedBefore();

  bool loadQueue(luna::WalkQueue& q) override;
  bool saveQueue(const luna::WalkQueue& q) override;
  bool loadStats(luna::DeviceStats& s) override;
  bool saveStats(const luna::DeviceStats& s) override;
  bool loadConfig(luna::DeviceConfig& c) override;
  bool saveConfig(const luna::DeviceConfig& c) override;
  uint32_t loadLastCheckIn() override;
  bool saveLastCheckIn(uint32_t epoch) override;
  bool loadNetworks(luna::NetworkList& n) override;
  bool saveNetworks(const luna::NetworkList& n) override;
  void loadToken(char out[luna::kTokenMax]) override;
  bool saveToken(const char* token) override;
  uint32_t loadSeedMark() override;
  bool saveSeedMark(uint32_t mark) override;
  bool loadStepLog(luna::StepLog& log) override;
  bool saveStepToday(const luna::StepLog& log) override;
  bool saveStepLog(const luna::StepLog& log) override;
  bool loadDriveLog(luna::DriveLog& log) override;
  bool saveDriveLog(const luna::DriveLog& log) override;
  bool loadCare(luna::CareState& care) override;
  bool saveCare(const luna::CareState& care) override;
  bool loadFinds(luna::FindLog& log) override;
  bool saveFinds(const luna::FindLog& log) override;
  bool loadToys(luna::ToyBox& box) override;
  bool saveToys(const luna::ToyBox& box) override;
  bool loadOta(luna::OtaState& st) override;
  bool saveOta(const luna::OtaState& st) override;
  uint8_t* catBuffer(size_t len) override;
  uint8_t* loadCatPack(size_t& len, uint8_t sha[luna::kSha256Bytes]) override;
  bool saveCatPack(const uint8_t* bytes, size_t len, const uint8_t sha[luna::kSha256Bytes]) override;
  void removeCatPack() override;
  bool loadCatWant(uint8_t sha[luna::kSha256Bytes], uint32_t& size) override;
  bool saveCatWant(const uint8_t sha[luna::kSha256Bytes], uint32_t size) override;

 private:
  bool fat(bool format);

  Preferences prefs_;
  bool open_ = false;
  bool fat_ = false;
  bool fatTried_ = false;  // looked for once and not there
};
