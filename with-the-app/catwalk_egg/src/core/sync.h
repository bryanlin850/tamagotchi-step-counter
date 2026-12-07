// sync.h
// One sync: Wi-Fi on, internet time, upload the queue in batches, apply the config the backend
// sends back, Wi-Fi off. Everything inside the plan's 20 s radio budget. An egg with no upload
// token or no saved network does not switch the radio on at all.
//
// From V1 (docs/v1-sync-contract.md, section 2) the backend also sends the dog's name, a POSIX
// time zone rule and the time between walks, which go into the config with the rest; the app's
// list of Wi-Fi networks whenever it is newer than the egg's, which replaces the egg's once the
// last request is done; and "paired": false once the egg was unpaired from the app, which the
// caller acts on (it keeps uploading first, as the backend still takes the walks).
//
// Finds waiting to go up (finds.h) go with the first request, up to 50, and leave the queue on its
// 200.
//
// A cat egg passes its step log: today's row goes up with the first request, the finished days
// after it in batches, and each day the backend lists as accepted or rejected leaves the log.
// The config brings the pet and the daily step goal for every egg.
//
// Care (care.h, docs/v1-sync-contract.md section 9): the first request takes the reminder groups
// (and a cat's step goal) the owner changed on the egg, each with when, and the check-offs that have
// a real time. Its 200 makes them the backend's: the check-offs leave the egg, and each group comes
// back in the config as the later change made it, the egg's or the app's; a group the egg hasn't
// changed takes the config's too. A backend from before section 9 sends no groups back: then
// whatever the egg changed stays waiting, the goal too.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "care.h"
#include "device_config.h"
#include "finds.h"
#include "toys.h"
#include "hal.h"
#include "networks.h"
#include "ota.h"
#include "step_log.h"
#include "walk_queue.h"

namespace luna {

constexpr size_t kFirmwareVersionMax = 24;

enum class SyncOutcome {
  Never,        // no sync since power-on
  Ok,           // reached the backend; whatever it accepted is off the queue
  NoWifi,       // no saved network joined in time, or none saved
  NotPaired,    // no upload token yet: nothing to sync with
  AuthFailed,   // 401: the backend does not know the token
  ServerError,  // anything else, including a dropped connection; the queue is kept for next time
  OutOfTime,    // joined Wi-Fi but the budget ran out before a request could start
};

const char* syncOutcomeName(SyncOutcome o);

struct SyncResult {
  SyncOutcome outcome = SyncOutcome::Never;
  int httpStatus = 0;
  size_t uploaded = 0;  // walks the backend accepted
  size_t dropped = 0;   // walks the backend rejected for good
  bool clockSet = false;
  int32_t clockMovedS = 0;  // with clockSet: how far real time moved the clock
  bool queueChanged = false;
  bool configChanged = false;
  bool networksChanged = false;   // the list or the last used network changed: save it
  bool networksReplaced = false;  // the app's list came, and replaced the egg's
  bool unpaired = false;          // the backend says the egg was unpaired from the app
  bool petChanged = false;        // with configChanged: the egg is a different pet now
  size_t daysUploaded = 0;        // finished days the backend accepted
  size_t daysDropped = 0;         // finished days it rejected for good
  bool daysChanged = false;       // the step log changed: save it
  bool careChanged = false;       // the care state changed: save it
  size_t settingsSent = 0;        // reminder groups (and a goal) the backend took
  size_t careSent = 0;            // check-offs the backend took
  size_t settingsRejected = 0, careRejected = 0;
  size_t findsSent = 0;           // finds a 200 took (and that left the log's queue)
  bool findsChanged = false;      // the find log changed: save it
  size_t toysSent = 0;            // toy uses and trades a 200 took
  bool toysChanged = false;       // the toy box changed: save it
  std::vector<std::string> refusals{};  // why, for the log (ingest.h)
  // With Ok: whether the backend took SyncContext::ota (ota_ok, ingest.h), and the update it offers
  // (ota.h), if any, with its download link when the sync asked for one (SyncContext::ota->install).
  bool otaOk = false;
  bool hasOffer = false;
  OtaOffer offer{};
  std::string downloadUrl{};
  // With Ok, to a sync that sent SyncContext::catArt: the hatched cat's pack the egg should hold, or
  // none (catArtNone), as the reply's "cat_art" said (ingest.h); hasCatArt false when it didn't.
  bool hasCatArt = false;
  bool catArtNone = false;
  uint8_t catArtSha[kSha256Bytes] = {};
  uint32_t catArtSize = 0;
  std::string catArtUrl{};
};

struct SyncContext {
  const char* deviceId;
  const char* firmware;
  const char* token;  // "" = not paired
  int batteryPct;
  uint32_t budgetMs = 20000;
  StepLog* days = nullptr;  // a cat's; nullptr for a dog, whose body has no "days"
  FindLog* finds = nullptr;  // what the pet found; the first request takes those waiting
  ToyBox* toys = nullptr;    // a cat's toys used and traded; the first request takes those waiting
  // The egg shows this sync on its screen (after a walk, PWR held, SYNC on INFO, pairing): its first
  // request says "on_screen", so the backend tells the phone it worked. A check-in with the screen
  // dark leaves it out.
  bool onScreen = false;
  CareState* care = nullptr;  // nullptr: no settings or check-offs go up, and the reply's are left
  // What the first request tells the backend about updates (ota.h); nullptr leaves "ota" out.
  const OtaReport* ota = nullptr;
  // Leave Wi-Fi on after a sync that worked, for an update's download right after it.
  bool keepWifi = false;
  // The sha256 in hex of the hatched cat's pack the egg holds, "" for none (cat_pack.h); the first
  // request says it, and the reply which pack the egg should hold. nullptr leaves it out.
  const char* catArt = nullptr;
};

SyncResult runSync(Network& net, Clock& clock, WalkQueue& queue, DeviceConfig& config, NetworkList& networks,
                   const SyncContext& ctx);

}  // namespace luna
