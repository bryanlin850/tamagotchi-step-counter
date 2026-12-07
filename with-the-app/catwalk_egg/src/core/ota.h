// ota.h
// Updates over Wi-Fi (docs/ota.md; the backend's side is section 10 of docs/v1-sync-contract.md).
//
// The egg's flash has two app slots (firmware/lunagotchi/partitions.csv). It runs from one; an
// update goes into the other, the spare, while the running firmware carries on, and only once the
// whole download is in flash and its SHA-256 is the one the backend gave does the egg tell the chip
// to boot it. So nothing a dropped connection, a flat battery or a pulled plug does mid-download can
// leave the egg without working firmware: the running slot is never written. The next try picks up
// where the last one got to, from the progress kept in flash (OtaState), with an HTTP Range request.
//
// The new firmware's first boot is on probation (FirmwareSlot::unconfirmed): it confirms itself
// only once a sync has reached the backend, which proves it can still fetch the update after it.
// If it can't, if it crashes or hangs first, or if the power goes before it confirms, the chip goes
// back to the firmware before at its next start, and that one tells the backend the update was
// undone. A build the egg confirmed and then kept crashing on goes back too (src/hw/firmware_slot).
//
// Every sync tells the backend the egg's build, variant and spare slot size; the backend answers
// with an offer when it has a newer build for that variant that fits. The egg keeps the offer, and
// the home screen shows UPDATE READY until the owner installs it, or minimises it (LATER) for a day.
// Nothing installs by itself: the owner taps UPDATE, and the egg says to plug it in first.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "sha256.h"

namespace luna {

class FirmwareSlot;
class Network;
class Storage;

constexpr size_t kOtaVersionMax = 24;  // "0.4.0"; as kFirmwareVersionMax
constexpr size_t kOtaNotesMax = 48;    // a line or two on the update screen
constexpr size_t kOtaUrlMax = 2048;    // a signed download link

// A firmware the backend offers: a newer build for this egg's variant that fits its spare slot.
struct OtaOffer {
  uint32_t build = 0;  // 0 = none
  char version[kOtaVersionMax] = "";
  uint32_t size = 0;  // bytes
  uint8_t sha256[kSha256Bytes] = {};
  char notes[kOtaNotesMax] = "";  // what's new, as the release says it; may be empty
  bool valid() const { return build != 0 && size != 0 && version[0]; }
  bool sameAs(const OtaOffer& o) const;
};

// Why an update attempt didn't install, for the screen and for the backend (otaErrorCode).
enum class OtaError : uint8_t {
  None,
  NoWifi,      // the check before it couldn't reach the backend
  Withdrawn,   // the backend no longer offers it (or offered no link)
  Download,    // the connection kept dropping; the next try resumes
  Server,      // the download link answered with an error, or with a file of the wrong size
  TooBig,      // bigger than the spare slot
  Flash,       // writing the spare slot failed
  Verify,      // the download's SHA-256 isn't the backend's; the next try starts over
  Image,       // the chip wouldn't take it as a firmware for this board
  Battery,     // the battery got too low on the way
  Stopped,     // the owner stopped it; the next try resumes
  RolledBack,  // the new firmware didn't confirm itself, so the egg went back to this one
  Crashed,     // the new firmware kept crashing after it confirmed, so the egg went back
  NoSlot,      // this egg's flash has one app slot: one more USB flash first (docs/ota.md)
};
// The code a sync reports it under: "rolled_back" and so on; "" for None.
const char* otaErrorCode(OtaError e);
// The failures the egg sends a report about and says so (REPORT SENT): something wrong with a build,
// the egg or the backend, which the backend alerts Bryan about. Not lost Wi-Fi, a low battery, STOP
// or a withdrawn release. firmware_error_reported() in the backend draws the same line.
bool otaReported(OtaError e);

// What the update screen says about the battery before an install.
enum class UpdatePower : uint8_t {
  Plugged,  // charging: go ahead
  Ok,       // kUpdateLowPct or over
  Low,      // under it: PLUG IN FIRST is said in pink; UPDATE still starts it
  TooLow,   // under kUpdateMinPct: plug in to update; UPDATE does nothing
};
constexpr int kUpdateLowPct = 50;
constexpr int kUpdateMinPct = 25;
constexpr int kUpdateAbortPct = 12;  // on battery mid-download: stop (it resumes on the charger)
UpdatePower updatePower(int batteryPct, bool charging);

// What the home screen shows of an offer.
enum class UpdateNotice : uint8_t {
  None,    // nothing newer than this firmware is known
  Banner,  // UPDATE READY across the top of the home screen; a tap opens the update page
  Badge,   // minimised (LATER, or just after an update was undone): a dot on MENU, NEW on its UPDATE
};

// What the egg keeps in flash about updates, as one blob.
struct OtaState {
  static constexpr uint32_t kLaterS = 24 * 3600;  // LATER minimises the banner this long

  OtaOffer offer;            // the backend's latest; build 0 = none
  uint32_t laterUntil = 0;   // UTC: minimised until then
  // The download so far, into the spare slot: this many bytes of this build, of a file whose SHA-256
  // starts with partSha, into slot partSlot. A whole kSaveEvery at a time.
  uint32_t partBuild = 0;
  uint8_t partSha[8] = {};
  uint8_t partSlot = 0xff;
  uint32_t partBytes = 0;
  // An install that restarted the egg: the build it went to and the build it came from. The new
  // firmware clears it once it confirms; the old one, finding itself running again, reports it.
  uint32_t installBuild = 0;
  uint32_t installFrom = 0;
  // Reported with every sync until the backend says it logged it (ota_ok): the build an attempt
  // was for and why it didn't install. Only failures are reported; the backend sees an install as
  // the egg's new build.
  uint32_t failedBuild = 0;
  OtaError failedError = OtaError::None;

  UpdateNotice notice(uint32_t runningBuild, uint32_t nowUtc, bool clockValid) const;
  // Keeps the backend's latest: a new offer replaces the old one (and shows the banner again if
  // it is a newer build); no offer at all forgets it. True when anything changed.
  bool takeOffer(const OtaOffer* offered, uint32_t runningBuild);
  void forgetProgress();

  static constexpr size_t kBlobBytes = 4 + 4 + kOtaVersionMax + 4 + kSha256Bytes + kOtaNotesMax + 4 + 4 + 8 + 1 + 4 +
                                       4 + 4 + 4 + 1;
  size_t serialize(uint8_t* out, size_t cap) const;  // kBlobBytes, or 0 when cap is short
  bool deserialize(const uint8_t* in, size_t len);   // false leaves it as it was
};

// What every sync tells the backend about updates (the request's "ota").
struct OtaReport {
  uint32_t build = 0;         // the running firmware's; 0 = a development build, never offered one
  const char* variant = "standard";
  uint32_t slotBytes = 0;     // the spare slot; 0 = none, so nothing can be offered
  bool install = false;       // the owner tapped UPDATE: send the download link
  uint32_t failedBuild = 0;   // an attempt that didn't install, and why
  OtaError failedError = OtaError::None;
};

// One install: the download into the spare slot, resumed from where flash says it got to, then
// the check of the whole slot against the offer's SHA-256. step() does a little at a time, so the
// app's loop keeps running (the step counter, the screen, the STOP key).
class OtaInstaller {
 public:
  enum class Stage : uint8_t { Idle, Downloading, NeedWifi, Verifying, Ready, Failed };
  static constexpr uint32_t kBlock = 64 * 1024;       // the slot is erased a block at a time, ahead of the writes
  static constexpr uint32_t kSaveEvery = 256 * 1024;  // progress goes to flash this often (a multiple of kBlock)
  static constexpr size_t kChunk = 4096;              // written to the slot a page-aligned chunk at a time
  static constexpr int kMaxTries = 5;                 // connections in a row that bring nothing
  static constexpr uint32_t kRetryMs = 2000;          // between them
  static constexpr uint32_t kOpenMs = 10000;          // for the server to answer
  static constexpr uint32_t kStallMs = 20000;         // no bytes this long: the connection is dead

  // Starts (or resumes) an install of `offer` from `url`. Fails at once when the slot is too small.
  void begin(const OtaOffer& offer, const std::string& url, OtaState& st, FirmwareSlot& slot, Storage& storage,
             uint32_t nowMs);
  // Up to budgetMs of work. batteryOk false stops it (OtaError::Battery), with the progress kept.
  Stage step(Network& net, uint32_t budgetMs, bool batteryOk);
  // After a NeedWifi, once the caller has joined again.
  void wifiBack(uint32_t nowMs);
  // Ends it without installing: the owner's STOP, Wi-Fi that didn't come back, a low battery. What
  // is in flash stays for the next try.
  void stop(Network& net, OtaError why = OtaError::Stopped);

  Stage stage() const { return stage_; }
  OtaError error() const { return error_; }
  uint32_t done() const { return stage_ == Stage::Verifying ? verified_ : written_; }
  uint32_t total() const { return offer_.size; }
  const OtaOffer& offer() const { return offer_; }

 private:
  void fail(Network* net, OtaError e);
  bool flush();                 // the chunk buffer into the slot
  void saveProgress();
  Stage download(Network& net, uint32_t untilMs);
  Stage verify(uint32_t untilMs);

  OtaOffer offer_;
  std::string url_;
  OtaState* st_ = nullptr;
  FirmwareSlot* slot_ = nullptr;
  Storage* storage_ = nullptr;
  Network* net_ = nullptr;
  Stage stage_ = Stage::Idle;
  OtaError error_ = OtaError::None;
  bool open_ = false;          // a download connection is open
  uint32_t written_ = 0;       // bytes in flash
  uint32_t erasedTo_ = 0;      // the slot is erased up to here (from written_ on)
  uint32_t savedAt_ = 0;       // progress in flash
  uint32_t openedAt_ = 0;      // written_ when the connection opened
  int tries_ = 0;              // connections in a row that brought nothing worth keeping
  uint32_t nextTryMs_ = 0;
  uint32_t lastDataMs_ = 0;
  uint32_t nowMs_ = 0;
  uint8_t chunk_[kChunk];
  size_t chunkLen_ = 0;
  Sha256 hash_;
  uint32_t verified_ = 0;
};

// Text helpers for the offer as JSON brings it.
bool parseSha256Hex(const char* hex, uint8_t out[kSha256Bytes]);
void sha256Hex(const uint8_t in[kSha256Bytes], char out[2 * kSha256Bytes + 1]);

}  // namespace luna
