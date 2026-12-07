// hal.h
// What the app logic needs from the board, as small interfaces. src/hw/ implements them on the
// ESP32; test/fakes.h implements them on a computer so the logic can be tested without a board.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <string>

#include "care.h"
#include "credentials.h"
#include "device_config.h"
#include "drive_log.h"
#include "finds.h"
#include "networks.h"
#include "toys.h"
#include "ota.h"
#include "pairing.h"
#include "sha256.h"
#include "stats.h"
#include "step_log.h"
#include "walk.h"
#include "walk_queue.h"

namespace luna {

class Clock {
 public:
  virtual ~Clock() = default;
  virtual uint32_t nowUtc() = 0;  // epoch seconds from the PCF85063, or the ESP32's own clock without it
  // False when neither the clock chip (backup cell flat or missing) nor a restart that kept the
  // ESP32's own clock had the time at boot, and no sync has set it since.
  virtual bool valid() = 0;
  virtual void setUtc(uint32_t epoch) = 0;
  virtual void setTimezone(const char* posixTz) = 0;
  virtual int32_t utcOffsetS(uint32_t epoch) = 0;  // local minus UTC at that instant
};

class StepCounter {
 public:
  virtual ~StepCounter() = default;
  virtual void startWalk() = 0;      // accelerometer on, count from zero
  // As startWalk(), tuned for a person carrying the egg all day (a cat egg): a longer run of
  // steps before any count, and only steps that keep a walking beat, so fidgeting, a car or a bag
  // on a seat don't add up.
  virtual void startAllDay() = 0;
  virtual uint32_t steps() = 0;      // count since startWalk() or startAllDay()
  virtual void stopWalk() = 0;       // accelerometer off
  // The time from one step to the next lately, in ms (StepDetector::stepGapSamples), for the
  // walking dog to keep step. 0 while it isn't known yet.
  virtual uint32_t stepMs() { return 0; }

  // A drive-log build's (drive_log.h). What the count since startAllDay() would be without the
  // beat check, and the accelerometer recorded to flash from startRecording() to stopRecording(),
  // which says how many samples went in. Nothing of it on a build without the drive log.
  virtual uint32_t stepsWithoutBeat() { return steps(); }
  virtual void startRecording(uint32_t /*number*/, uint32_t /*startUtc*/) {}
  virtual uint32_t recordedSamples() { return 0; }
  virtual uint32_t stopRecording() { return 0; }

  // FEED (shake_detector.h): from startShakes() the accelerometer counts shakes, not steps, until
  // stopShakes(). It is switched on for it if it was off (a dog egg between walks) and back off
  // after; a cat's count for the day goes on from where it was. startWalk() or startAllDay() ends it.
  virtual void startShakes() {}
  virtual uint32_t shakes() { return 0; }  // jolts since startShakes()
  virtual void stopShakes() {}
};

class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool loadQueue(WalkQueue& q) = 0;
  virtual bool saveQueue(const WalkQueue& q) = 0;
  virtual bool loadStats(DeviceStats& s) = 0;
  virtual bool saveStats(const DeviceStats& s) = 0;
  virtual bool loadConfig(DeviceConfig& c) = 0;
  virtual bool saveConfig(const DeviceConfig& c) = 0;
  // UTC epoch of the last sync that reached the backend; 0 when there is none on record.
  virtual uint32_t loadLastCheckIn() = 0;
  virtual bool saveLastCheckIn(uint32_t epoch) = 0;
  virtual bool loadNetworks(NetworkList& n) = 0;
  virtual bool saveNetworks(const NetworkList& n) = 0;
  // The upload token; "" when the egg has none.
  virtual void loadToken(char out[kTokenMax]) = 0;
  virtual bool saveToken(const char* token) = 0;
  // seedMark() of the secrets.h last copied in; 0 when none was.
  virtual uint32_t loadSeedMark() = 0;
  virtual bool saveSeedMark(uint32_t mark) = 0;
  // A cat's step log (step_log.h): today's row on its own, saved often, and the rest.
  virtual bool loadStepLog(StepLog& log) = 0;
  virtual bool saveStepToday(const StepLog& log) = 0;
  virtual bool saveStepLog(const StepLog& log) = 0;  // the rest, then today
  // A drive-log build's marked drives (drive_log.h).
  virtual bool loadDriveLog(DriveLog& log) = 0;
  virtual bool saveDriveLog(const DriveLog& log) = 0;
  // The reminder groups, their changes on the egg and the check-offs to send (care.h).
  virtual bool loadCare(CareState& care) = 0;
  virtual bool saveCare(const CareState& care) = 0;
  // What the pet has found, and the finds waiting to go up (finds.h).
  virtual bool loadFinds(FindLog& log) = 0;
  virtual bool saveFinds(const FindLog& log) = 0;
  // A cat's toys used and traded, the day's game hearts, and the uses to send (toys.h).
  virtual bool loadToys(ToyBox& box) = 0;
  virtual bool saveToys(const ToyBox& box) = 0;
  // What the egg knows about updates: the offer, a download's progress, an install (ota.h).
  virtual bool loadOta(OtaState& st) = 0;
  virtual bool saveOta(const OtaState& st) = 0;

  // A hatched cat (cat_pack.h): its pack, kept in FAT, and the pack the backend last said the egg
  // should hold (size 0: none). The defaults keep nothing, as a board without FAT.
  // A buffer for a pack, in PSRAM on the egg; freed with free().
  virtual uint8_t* catBuffer(size_t len) { return static_cast<uint8_t*>(malloc(len)); }
  // The pack kept, in a catBuffer(), and the hash it was saved with; nullptr when there is none.
  // The hash is kept apart from the pack, so a pack that changed in flash no longer matches it.
  virtual uint8_t* loadCatPack(size_t& len, uint8_t /*sha*/[kSha256Bytes]) {
    len = 0;
    return nullptr;
  }
  virtual bool saveCatPack(const uint8_t* /*bytes*/, size_t /*len*/, const uint8_t /*sha*/[kSha256Bytes]) {
    return false;
  }
  // Whether or not one is kept.
  virtual void removeCatPack() {}
  virtual bool loadCatWant(uint8_t /*sha*/[kSha256Bytes], uint32_t& size) {
    size = 0;
    return false;
  }
  virtual bool saveCatWant(const uint8_t /*sha*/[kSha256Bytes], uint32_t /*size*/) { return false; }
};

class Network {
 public:
  virtual ~Network() = default;
  virtual uint32_t ms() = 0;  // millis(), here so tests can run the sync deadline on fake time
  virtual void waitMs(uint32_t ms) = 0;
  // Joins the strongest saved network it can see and sets `joined` to its index. TX power must be
  // set right before every WiFi.begin().
  virtual bool connect(const NetworkList& nets, uint32_t timeoutMs, size_t& joined) = 0;
  virtual int rssi() = 0;  // the joined network's signal in dBm, for the app's LAST USED
  virtual void startTimeSync() = 0;
  virtual bool timeSynced(uint32_t& epoch) = 0;  // non-blocking
  // POSTs the body to /ingest with the upload token. Returns the HTTP status, or < 0 if the request
  // never completed.
  virtual int postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) = 0;
  virtual void disconnect() = 0;  // radio fully off
  // Whether the backend answers from the network the radio is on now: asked in setup mode, once
  // the egg has joined the phone's network and before the pairing is kept, since a network that
  // lets the egg in may still lead nowhere (a sign-in page, a router that is offline). Blocks for
  // up to timeoutMs.
  virtual bool reach(uint32_t /*timeoutMs*/) { return true; }

  // An update's download (ota.h), over the network a sync joined and kept (SyncContext::keepWifi):
  // a GET of `url`, from byte `from` on (a Range request) when that isn't 0. Returns the HTTP status
  // (206 for a range, 200 for the whole file), kNoWifi when Wi-Fi has dropped, or < 0 when there was
  // no answer; sets `length` to the bytes that follow (0 when the server didn't say).
  static constexpr int kNoWifi = -100;
  virtual int openDownload(const char* /*url*/, uint32_t /*from*/, uint32_t /*timeoutMs*/, uint32_t& length) {
    length = 0;
    return -1;
  }
  // What has come since, up to `cap` bytes: how many, 0 when nothing came within waitMs, < 0 once
  // the connection has closed or failed.
  virtual int readDownload(uint8_t* /*buf*/, size_t /*cap*/, uint32_t /*waitMs*/) { return -1; }
  virtual void closeDownload() {}
};

// Throw: a ball thrown. Fetched: back with it, or a catch. Squeak: the dog's toy caught. Found: a
// find's reveal.
enum class Beep {
  Start, Stop, Ok, Error, Pet, Goal, Throw, Fetched, Squeak, Found,
  // An unhatched egg's chimes (Bryan, 14 November 2026): a soft two notes up as its first crack
  // shows, two higher and a little louder at the second, and four up at full volume as it hatches
  // into the pairing screen.
  FirstCrack, SecondCrack, Hatched,
};
// A reminder's ring (rings.h): a recording of the pet asking, each group its own.
enum class Sound : uint8_t { DogWalk, DogFood, CatFood, CatLitter };

class Board {
 public:
  virtual ~Board() = default;
  virtual void setBacklight(bool on) = 0;
  virtual void beep(Beep b) = 0;
  // Plays a recording through the buzzer, about a second of it, returning when it ends (after any
  // beep still sounding).
  virtual void play(Sound s) = 0;
  // SOUND off on MENU: every beep (and ring) stays quiet until it is on again.
  virtual void setMuted(bool muted) = 0;
  virtual int batteryPct() = 0;  // -1 when there is no sensible reading
  virtual int batteryMv() = 0;   // the battery terminal, which reads high on the charger (battery.h)
  virtual void powerOff() = 0;   // drops the SYS_EN latch; on USB power the board keeps running
  // From the chip's random number generator, which is truly random while Wi-Fi or Bluetooth is on.
  virtual void randomBytes(uint8_t* out, size_t n) = 0;
};

// The flash the egg boots from (src/hw/firmware_slot): two app slots, the one running and the
// spare an update goes into (ota.h).
class FirmwareSlot {
 public:
  virtual ~FirmwareSlot() = default;
  virtual uint32_t spareBytes() = 0;  // the spare slot's size; 0 when there is none
  virtual uint8_t spareIndex() = 0;   // which slot that is, 0 or 1
  virtual bool erase(uint32_t offset, uint32_t len) = 0;  // whole OtaInstaller::kBlock blocks
  virtual bool write(uint32_t offset, const uint8_t* data, size_t len) = 0;
  virtual bool read(uint32_t offset, uint8_t* data, size_t len) = 0;
  // Checks the spare slot holds a firmware image for this chip and makes it boot at the next start,
  // on probation. False leaves the boot slot as it was.
  virtual bool activate() = 0;
  virtual void restart() = 0;
  // This is the first start of an update, on probation: unless confirm() comes first, the next
  // start goes back to the firmware before.
  virtual bool unconfirmed() = 0;
  virtual void confirm() = 0;
  virtual void rollBack() = 0;  // gives up on this firmware at once: back to the one before, restarting
  // The build the crash guard went back from at this start (it kept crashing after it confirmed),
  // or 0. Once: the next call says 0.
  virtual uint32_t fellBackFrom() { return 0; }
};

// Setup mode's radio: Bluetooth LE with ESP-IDF unified provisioning (pairing.h). It uses Wi-Fi to
// join the network the phone sends; nothing else may use Wi-Fi until stop().
class SetupRadio {
 public:
  virtual ~SetupRadio() = default;
  // Starts advertising as `name`, with the pairing code as the proof of possession. False when
  // the radio could not start; then it is off again.
  virtual bool start(const char* name, const char* code) = 0;
  // What luna-info answers from now on.
  virtual void setInfo(const std::string& answer) = 0;
  // The next piece of news, Kind::None when there is none.
  virtual SetupNews poll() = 0;
  // After Kind::Joined: whether the network the egg joined reaches the backend. Online, luna-commit
  // is taken from now on; if not, the egg leaves the network, free to be sent another.
  virtual void confirmJoin(bool online) = 0;
  // Ends the session, after giving an accepted luna-commit's answer time to reach the phone:
  // Bluetooth off, Wi-Fi off, and the network the phone sent wiped from the Wi-Fi driver's own
  // flash (the egg keeps networks in its own list). Fine to call when not started.
  virtual void stop() = 0;
};

}  // namespace luna
