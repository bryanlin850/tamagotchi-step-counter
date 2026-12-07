// test_hook.h
// The update test hook: what lets tools/ota/test_run.py take a plugged-in egg through the update
// tests (docs/ota-testing.md) over USB serial, with nobody touching it. Only in a test build
// (OTA_TEST=1 in config.h), which tools/ota/release.sh refuses to put out.
//
// Commands, a line each:
//   state                     "STATE {...}" on one line: the mode, the update page or install,
//                             the battery, the syncs since switch-on (test_run.py has every field)
//   tap <x> <y>               a finger on the screen there for 80 ms (only does anything while lit)
//   press <boot|pwr> <ms>     a button held that long
//   wifi <off|on>             off: Wi-Fi drops at once, and every join fails until on
//   battery <pct> [charging]  what the update page and the download take the battery to be: on
//                             battery at pct, or on the charger at pct; "battery real" ends it
//   screen                    the screen as it is now, "SCREEN 240 280", base64 RGB565 lines,
//                             "SCREEN END <fnv1a>"
//   restart                   a restart, as after an install
//   crash                     a crash, as the crash guard counts them
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "app.h"
#include "hal.h"

namespace luna {

// Wi-Fi that can be cut on command. Cut, it is as if the egg had walked out of range: the open
// download fails, the radio is off, and joins wait out their time and fail.
class CuttableNetwork : public Network {
 public:
  explicit CuttableNetwork(Network& inner) : n_(inner) {}
  void cut(bool off);
  bool isCut() const { return cut_; }

  uint32_t ms() override { return n_.ms(); }
  void waitMs(uint32_t ms) override { n_.waitMs(ms); }
  bool connect(const NetworkList& nets, uint32_t timeoutMs, size_t& joined) override;
  int rssi() override { return cut_ ? 0 : n_.rssi(); }
  void startTimeSync() override {
    if (!cut_) n_.startTimeSync();
  }
  bool timeSynced(uint32_t& epoch) override { return !cut_ && n_.timeSynced(epoch); }
  int postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) override;
  void disconnect() override { n_.disconnect(); }
  bool reach(uint32_t timeoutMs) override { return !cut_ && n_.reach(timeoutMs); }
  int openDownload(const char* url, uint32_t from, uint32_t timeoutMs, uint32_t& length) override;
  int readDownload(uint8_t* buf, size_t cap, uint32_t waitMs) override {
    return cut_ ? -1 : n_.readDownload(buf, cap, waitMs);
  }
  void closeDownload() override { n_.closeDownload(); }

 private:
  Network& n_;
  bool cut_ = false;
};

// Presses and taps from the hook, laid over the real buttons and touch chip.
class InjectedInput {
 public:
  static constexpr uint32_t kTapMs = 80;
  void press(bool pwr, uint32_t holdMs, uint32_t nowMs);
  void tap(int16_t x, int16_t y, uint32_t nowMs);
  // Holds the injected buttons down while they last, and puts the tap in place of the chip's
  // reading while it lasts.
  void apply(Inputs& in, uint32_t nowMs) const;

 private:
  static bool on(bool active, uint32_t until, uint32_t nowMs) {
    return active && static_cast<int32_t>(until - nowMs) > 0;
  }
  bool boot_ = false, pwr_ = false, touch_ = false;
  uint32_t bootUntil_ = 0, pwrUntil_ = 0, touchUntil_ = 0;
  int16_t x_ = 0, y_ = 0;
};

struct HookCommand {
  enum class Kind : uint8_t { None, Unknown, State, Tap, Press, Wifi, Battery, Screen, Restart, Crash };
  Kind kind = Kind::None;
  int a = 0, b = 0;   // tap: x, y; press: hold ms; battery: pct (-1 for "real")
  bool pwr = false;   // press: PWR, not BOOT
  bool on = false;    // wifi on; battery: on the charger
};
// Kind::None for an empty line, Unknown for one that isn't a command or is missing its numbers.
HookCommand parseHookCommand(const char* line);

// What the sketch adds to the STATE line: the build, and the slots as EspFirmwareSlot describes them.
struct HookInfo {
  const char* device = "";
  uint32_t build = 0;
  const char* variant = "";
  const char* slots = "";
  bool wifiCut = false;
  uint32_t ms = 0;
};
// The STATE line's JSON, on one line.
std::string hookState(const App& app, const UpdateView& v, const HookInfo& info);

// A test build's number, stamped into its image after the compile: `stamp` is the sketch's
// kOtaTestStamp, kBuildStampTag and then ten digits, which tools/ota/test_run.py writes over (and then
// mends the image's checksum and hash), so one compile serves every test release. `fallback`
// (FIRMWARE_BUILD) when the digits are still zeros or aren't digits.
constexpr char kBuildStampTag[] = "OTA TEST BUILD NUMBER ";
constexpr size_t kBuildStampDigits = 10;
uint32_t stampedBuild(const volatile char* stamp, uint32_t fallback);

const char* updateStageName(UpdateStage s);
const char* updateReportName(UpdateReport r);
const char* updateNoticeName(UpdateNotice n);

// For the screen dump: standard base64 with padding (out needs 4 * ((n + 2) / 3) + 1 bytes), and
// FNV-1a over the raw bytes, which the SCREEN END line carries.
size_t base64(const uint8_t* in, size_t n, char* out);
uint32_t fnv1a(const uint8_t* data, size_t n, uint32_t h = 2166136261u);

}  // namespace luna
