#include "nvs_storage.h"

#include <FFat.h>
#include <esp_heap_caps.h>
#include <nvs.h>
#include <string.h>

#include <algorithm>

#include "../core/cat_pack.h"

namespace {

constexpr const char* kNamespace = "luna";
constexpr const char* kQueueKey = "queue";
constexpr const char* kStatsKey = "stats";
constexpr const char* kStrideKey = "stride";
constexpr const char* kTzKey = "tz";
constexpr const char* kTzPosixKey = "tzposix";
constexpr const char* kWalkEveryKey = "walkh";
constexpr const char* kNameKey = "name";
constexpr const char* kMilesKey = "miles";
constexpr const char* kCheckInKey = "checkin";
constexpr const char* kNetworksKey = "nets";
constexpr const char* kTokenKey = "token";
constexpr const char* kSeedKey = "seed";
constexpr const char* kDeviceIdKey = "id";  // the egg's id, from 1.1.0 on
constexpr const char* kPetKey = "pet";
constexpr const char* kStepGoalKey = "goal";
constexpr const char* kNudgeKey = "nudgeh";
constexpr const char* kPairedAtKey = "pairedat";
constexpr const char* kStepTodayKey = "today";
constexpr const char* kStepLogKey = "days";
constexpr const char* kDriveLogKey = "drives";  // a drive-log build's only
constexpr const char* kSoundKey = "sound";
constexpr const char* kCareKey = "care";  // reminder groups, the goal's change, check-offs (care.h)
constexpr const char* kFindsKey = "finds";
constexpr const char* kToysKey = "toys";  // a cat's toys used and traded, and the day's game hearts (toys.h)
constexpr const char* kOtaKey = "ota";    // the update on offer and a download's progress (ota.h)
constexpr const char* kCatWantKey = "catwant";  // the hatched cat's pack wanted: sha256, then size
constexpr const char* kCatHeldKey = "catheld";  // the sha256 of the pack kept in FAT, as it was saved
// A hatched cat's pack in FAT, and the one being written: renamed over it once whole, so a power cut
// mid-write leaves the old one (or none).
constexpr const char* kCatPath = "/cat.lcat";
constexpr const char* kCatNewPath = "/cat.new";
constexpr size_t kCatChunk = 16384;
constexpr size_t kCatKeepFree = 64 * 1024;  // room left for a drive log
// Room for a longer blob from a later build: after an update is undone, this one reads what it saved.
constexpr size_t kOtaRoom = 256;
static_assert(kOtaRoom >= luna::OtaState::kBlobBytes, "room for the update state");

// The pet as flash keeps it; a key never written reads as Unset.
uint8_t petCode(luna::Pet p) { return static_cast<uint8_t>(p); }
luna::Pet petFromCode(uint8_t c) {
  return c == petCode(luna::Pet::Dog) ? luna::Pet::Dog : c == petCode(luna::Pet::Cat) ? luna::Pet::Cat : luna::Pet::Unset;
}

// Leaves `out` as it is when the key was never written.
void copyString(Preferences& prefs, const char* key, char* out, size_t cap) {
  if (!prefs.isKey(key)) return;
  String v = prefs.getString(key, out);
  strncpy(out, v.c_str(), cap);
  out[cap - 1] = '\0';
}

}  // namespace

bool NvsStorage::begin() {
  open_ = prefs_.begin(kNamespace, false);
  return open_;
}

bool NvsStorage::loadQueue(luna::WalkQueue& q) {
  if (!open_ || !prefs_.isKey(kQueueKey)) return false;
  static uint8_t blob[luna::WalkQueue::kMaxBlobBytes];
  size_t n = prefs_.getBytes(kQueueKey, blob, sizeof(blob));
  return n > 0 && q.deserialize(blob, n);
}

bool NvsStorage::saveQueue(const luna::WalkQueue& q) {
  if (!open_) return false;
  static uint8_t blob[luna::WalkQueue::kMaxBlobBytes];
  size_t n = q.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kQueueKey, blob, n) == n;
}

bool NvsStorage::loadStats(luna::DeviceStats& s) {
  if (!open_ || !prefs_.isKey(kStatsKey) || prefs_.getBytesLength(kStatsKey) != sizeof(s)) return false;
  luna::DeviceStats loaded;
  prefs_.getBytes(kStatsKey, &loaded, sizeof(loaded));
  if (loaded.version != luna::DeviceStats::kVersion) return false;
  s = loaded;
  return true;
}

bool NvsStorage::saveStats(const luna::DeviceStats& s) {
  return open_ && prefs_.putBytes(kStatsKey, &s, sizeof(s)) == sizeof(s);
}

// Each setting on its own key, so one saved before another existed keeps its value and the newer
// ones start from their defaults.
bool NvsStorage::loadConfig(luna::DeviceConfig& c) {
  if (!open_) return false;
  c = luna::DeviceConfig();
  c.strideM = prefs_.getFloat(kStrideKey, c.strideM);
  copyString(prefs_, kTzKey, c.tz, sizeof(c.tz));
  copyString(prefs_, kTzPosixKey, c.tzPosix, sizeof(c.tzPosix));
  copyString(prefs_, kNameKey, c.petName, sizeof(c.petName));
  uint8_t every = prefs_.getUChar(kWalkEveryKey, c.walkEveryH);
  if (every >= luna::DeviceConfig::kMinWalkEveryH && every <= luna::DeviceConfig::kMaxWalkEveryH) c.walkEveryH = every;
  c.miles = prefs_.getBool(kMilesKey, c.miles);
  c.sound = prefs_.getBool(kSoundKey, c.sound);
  // No pet saved: an egg from before pets, or a new one; App::begin tells them apart.
  c.pet = petFromCode(prefs_.getUChar(kPetKey, petCode(luna::Pet::Unset)));
  uint32_t goal = prefs_.getULong(kStepGoalKey, c.stepGoal);
  if (goal >= luna::DeviceConfig::kMinStepGoal && goal <= luna::DeviceConfig::kMaxStepGoal) c.stepGoal = goal;
  uint8_t nudge = prefs_.getUChar(kNudgeKey, c.nudgeHour);
  if (nudge <= 23) c.nudgeHour = nudge;
  c.pairedAtS = prefs_.getULong(kPairedAtKey, c.pairedAtS);
  return true;
}

// Every key is written whatever happens to the others. putString() answers with the length
// written, so an empty string reads as 0 and is fine.
bool NvsStorage::saveConfig(const luna::DeviceConfig& c) {
  if (!open_) return false;
  bool ok = prefs_.putFloat(kStrideKey, c.strideM) > 0;
  ok = prefs_.putString(kTzKey, c.tz) == strlen(c.tz) && ok;
  ok = prefs_.putString(kTzPosixKey, c.tzPosix) == strlen(c.tzPosix) && ok;
  ok = prefs_.putString(kNameKey, c.petName) == strlen(c.petName) && ok;
  ok = prefs_.putUChar(kWalkEveryKey, c.walkEveryH) > 0 && ok;
  ok = prefs_.putBool(kMilesKey, c.miles) > 0 && ok;
  ok = prefs_.putBool(kSoundKey, c.sound) > 0 && ok;
  ok = prefs_.putUChar(kPetKey, petCode(c.pet)) > 0 && ok;
  ok = prefs_.putULong(kStepGoalKey, c.stepGoal) > 0 && ok;
  ok = prefs_.putUChar(kNudgeKey, c.nudgeHour) > 0 && ok;
  ok = prefs_.putULong(kPairedAtKey, c.pairedAtS) > 0 && ok;
  return ok;
}

uint32_t NvsStorage::loadLastCheckIn() { return open_ ? prefs_.getULong(kCheckInKey, 0) : 0; }

bool NvsStorage::saveLastCheckIn(uint32_t epoch) { return open_ && prefs_.putULong(kCheckInKey, epoch) > 0; }

bool NvsStorage::loadNetworks(luna::NetworkList& n) {
  if (!open_ || !prefs_.isKey(kNetworksKey)) return false;
  uint8_t blob[luna::NetworkList::kMaxBlobBytes];
  size_t len = prefs_.getBytes(kNetworksKey, blob, sizeof(blob));
  bool ok = len > 0 && n.deserialize(blob, len);
  memset(blob, 0, sizeof(blob));  // passwords
  return ok;
}

bool NvsStorage::saveNetworks(const luna::NetworkList& n) {
  if (!open_) return false;
  uint8_t blob[luna::NetworkList::kMaxBlobBytes];
  size_t len = n.serialize(blob, sizeof(blob));
  bool ok = len > 0 && prefs_.putBytes(kNetworksKey, blob, len) == len;
  memset(blob, 0, sizeof(blob));
  return ok;
}

void NvsStorage::loadToken(char out[luna::kTokenMax]) {
  out[0] = '\0';
  if (open_) copyString(prefs_, kTokenKey, out, luna::kTokenMax);
}

bool NvsStorage::saveToken(const char* token) {
  if (!open_) return false;
  if (!token[0]) return !prefs_.isKey(kTokenKey) || prefs_.remove(kTokenKey);
  return prefs_.putString(kTokenKey, token) > 0;
}

void NvsStorage::loadDeviceId(char out[luna::kDeviceIdMax]) {
  out[0] = '\0';
  if (open_) copyString(prefs_, kDeviceIdKey, out, luna::kDeviceIdMax);
}

bool NvsStorage::saveDeviceId(const char* id) { return open_ && prefs_.putString(kDeviceIdKey, id) > 0; }

bool NvsStorage::usedBefore() {
  nvs_iterator_t it = nullptr;
  bool any = nvs_entry_find(NVS_DEFAULT_PART_NAME, kNamespace, NVS_TYPE_ANY, &it) == ESP_OK;
  nvs_release_iterator(it);
  return any;
}

uint32_t NvsStorage::loadSeedMark() { return open_ ? prefs_.getULong(kSeedKey, 0) : 0; }

bool NvsStorage::saveSeedMark(uint32_t mark) { return open_ && prefs_.putULong(kSeedKey, mark) > 0; }

// The log first, as StepLog::deserializeToday() needs it.
bool NvsStorage::loadStepLog(luna::StepLog& log) {
  log.clear();
  if (!open_) return false;
  static uint8_t blob[luna::StepLog::kMaxLogBlobBytes];
  bool any = false;
  if (prefs_.isKey(kStepLogKey)) {
    size_t n = prefs_.getBytes(kStepLogKey, blob, sizeof(blob));
    any = n > 0 && log.deserializeLog(blob, n);
  }
  if (prefs_.isKey(kStepTodayKey)) {
    size_t n = prefs_.getBytes(kStepTodayKey, blob, luna::StepLog::kTodayBlobBytes);
    any = (n > 0 && log.deserializeToday(blob, n)) || any;
  }
  return any;
}

bool NvsStorage::saveStepToday(const luna::StepLog& log) {
  if (!open_) return false;
  uint8_t blob[luna::StepLog::kTodayBlobBytes];
  size_t n = log.serializeToday(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kStepTodayKey, blob, n) == n;
}

bool NvsStorage::saveStepLog(const luna::StepLog& log) {
  if (!open_) return false;
  static uint8_t blob[luna::StepLog::kMaxLogBlobBytes];
  size_t n = log.serializeLog(blob, sizeof(blob));
  bool ok = n > 0 && prefs_.putBytes(kStepLogKey, blob, n) == n;
  return saveStepToday(log) && ok;
}

bool NvsStorage::loadDriveLog(luna::DriveLog& log) {
  if (!open_ || !prefs_.isKey(kDriveLogKey)) return false;
  static uint8_t blob[luna::DriveLog::kBlobBytes];
  size_t n = prefs_.getBytes(kDriveLogKey, blob, sizeof(blob));
  return n > 0 && log.deserialize(blob, n);
}

bool NvsStorage::saveDriveLog(const luna::DriveLog& log) {
  if (!open_) return false;
  static uint8_t blob[luna::DriveLog::kBlobBytes];
  size_t n = log.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kDriveLogKey, blob, n) == n;
}

bool NvsStorage::loadCare(luna::CareState& care) {
  if (!open_ || !prefs_.isKey(kCareKey)) return false;
  static uint8_t blob[luna::CareState::kBlobBytes];
  size_t n = prefs_.getBytes(kCareKey, blob, sizeof(blob));
  return n > 0 && care.deserialize(blob, n);
}

bool NvsStorage::saveCare(const luna::CareState& care) {
  if (!open_) return false;
  static uint8_t blob[luna::CareState::kBlobBytes];
  size_t n = care.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kCareKey, blob, n) == n;
}

bool NvsStorage::loadFinds(luna::FindLog& log) {
  if (!open_ || !prefs_.isKey(kFindsKey)) return false;
  static uint8_t blob[luna::FindLog::kMaxBlobBytes];
  size_t n = prefs_.getBytes(kFindsKey, blob, sizeof(blob));
  return n > 0 && log.deserialize(blob, n);
}

bool NvsStorage::saveFinds(const luna::FindLog& log) {
  if (!open_) return false;
  static uint8_t blob[luna::FindLog::kMaxBlobBytes];
  size_t n = log.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kFindsKey, blob, n) == n;
}

bool NvsStorage::loadToys(luna::ToyBox& box) {
  if (!open_ || !prefs_.isKey(kToysKey)) return false;
  static uint8_t blob[luna::ToyBox::kMaxBlobBytes];
  size_t n = prefs_.getBytes(kToysKey, blob, sizeof(blob));
  return n > 0 && box.deserialize(blob, n);
}

bool NvsStorage::saveToys(const luna::ToyBox& box) {
  if (!open_) return false;
  static uint8_t blob[luna::ToyBox::kMaxBlobBytes];
  size_t n = box.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kToysKey, blob, n) == n;
}

bool NvsStorage::loadOta(luna::OtaState& st) {
  if (!open_ || !prefs_.isKey(kOtaKey)) return false;
  static uint8_t blob[kOtaRoom];
  size_t len = prefs_.getBytesLength(kOtaKey);
  if (len == 0 || len > sizeof(blob)) return false;
  size_t n = prefs_.getBytes(kOtaKey, blob, len);
  return n == len && st.deserialize(blob, n);
}

bool NvsStorage::saveOta(const luna::OtaState& st) {
  if (!open_) return false;
  static uint8_t blob[luna::OtaState::kBlobBytes];
  size_t n = st.serialize(blob, sizeof(blob));
  return n > 0 && prefs_.putBytes(kOtaKey, blob, n) == n;
}

// FAT, mounted the first time a pack is wanted. Formatted only to save one, if it never was (nothing
// else there yet), so a power-on never waits for that.
bool NvsStorage::fat(bool format) {
  if (fat_) return true;
  if (!format && fatTried_) return false;  // not there at the last look: only a save makes it
  fat_ = FFat.begin(format);
  fatTried_ = true;
  return fat_;
}

uint8_t* NvsStorage::catBuffer(size_t len) {
  return static_cast<uint8_t*>(heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

uint8_t* NvsStorage::loadCatPack(size_t& len, uint8_t sha[luna::kSha256Bytes]) {
  len = 0;
  // No hash kept: the save never finished, so the file isn't one to draw.
  if (!open_ || !prefs_.isKey(kCatHeldKey) || prefs_.getBytesLength(kCatHeldKey) != luna::kSha256Bytes) return nullptr;
  prefs_.getBytes(kCatHeldKey, sha, luna::kSha256Bytes);
  if (!fat(false) || !FFat.exists(kCatPath)) return nullptr;
  File f = FFat.open(kCatPath, FILE_READ);
  if (!f) return nullptr;
  const size_t size = f.size();
  uint8_t* buf = size > 0 && size <= luna::kCatPackMaxBytes ? catBuffer(size) : nullptr;
  size_t got = 0;
  while (buf && got < size) {
    const size_t n = f.read(buf + got, std::min(kCatChunk, size - got));
    if (n == 0) break;
    got += n;
  }
  f.close();
  if (!buf || got != size) {
    free(buf);
    return nullptr;
  }
  len = size;
  return buf;
}

bool NvsStorage::saveCatPack(const uint8_t* bytes, size_t len, const uint8_t sha[luna::kSha256Bytes]) {
  if (!open_) return false;
  // The old pack's hash goes first and the new one's comes last: a power cut in between leaves a
  // file with no hash, which isn't drawn and is fetched again.
  if (prefs_.isKey(kCatHeldKey)) prefs_.remove(kCatHeldKey);
  if (!fat(true)) return false;
  FFat.remove(kCatNewPath);
  size_t old = 0;
  if (FFat.exists(kCatPath)) {
    File f = FFat.open(kCatPath, FILE_READ);
    if (f) old = f.size();
    f.close();
  }
  const size_t freeBytes = FFat.freeBytes();
  if (freeBytes < len + kCatKeepFree) {
    // No room for both: the old one goes first (a power cut now leaves none, fetched again).
    if (freeBytes + old < len + kCatKeepFree) return false;
    FFat.remove(kCatPath);
  }
  File f = FFat.open(kCatNewPath, FILE_WRITE);
  if (!f) return false;
  size_t put = 0;
  while (put < len) {
    const size_t n = f.write(bytes + put, std::min(kCatChunk, len - put));
    if (n == 0) break;
    put += n;
  }
  f.close();
  if (put != len) {
    FFat.remove(kCatNewPath);
    return false;
  }
  FFat.remove(kCatPath);
  if (!FFat.rename(kCatNewPath, kCatPath)) return false;
  return prefs_.putBytes(kCatHeldKey, sha, luna::kSha256Bytes) == luna::kSha256Bytes;
}

void NvsStorage::removeCatPack() {
  if (open_ && prefs_.isKey(kCatHeldKey)) prefs_.remove(kCatHeldKey);
  if (!fat(false)) return;
  if (FFat.exists(kCatNewPath)) FFat.remove(kCatNewPath);
  if (FFat.exists(kCatPath)) FFat.remove(kCatPath);
}

bool NvsStorage::loadCatWant(uint8_t sha[luna::kSha256Bytes], uint32_t& size) {
  size = 0;
  uint8_t blob[luna::kSha256Bytes + 4];
  if (!open_ || !prefs_.isKey(kCatWantKey) || prefs_.getBytesLength(kCatWantKey) != sizeof(blob)) return false;
  prefs_.getBytes(kCatWantKey, blob, sizeof(blob));
  memcpy(sha, blob, luna::kSha256Bytes);
  const uint8_t* p = blob + luna::kSha256Bytes;
  size = p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
  return size > 0;
}

bool NvsStorage::saveCatWant(const uint8_t sha[luna::kSha256Bytes], uint32_t size) {
  if (!open_) return false;
  if (size == 0) {
    if (prefs_.isKey(kCatWantKey)) prefs_.remove(kCatWantKey);
    return true;
  }
  uint8_t blob[luna::kSha256Bytes + 4];
  memcpy(blob, sha, luna::kSha256Bytes);
  for (int i = 0; i < 4; i++) blob[luna::kSha256Bytes + i] = static_cast<uint8_t>(size >> (8 * i));
  return prefs_.putBytes(kCatWantKey, blob, sizeof(blob)) == sizeof(blob);
}
