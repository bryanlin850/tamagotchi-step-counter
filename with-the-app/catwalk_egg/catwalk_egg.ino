// lunagotchi.ino
// Lunagotchi firmware for the Waveshare ESP32-S3-Touch-LCD-1.69 (board revision V2.1).
//
// Hold BOOT one second to start a walk and again to end it. The QMI8658 buffers accelerometer
// samples while the processor light-sleeps, and the egg counts the steps in them every 2 s
// (src/core/step_detector); distance is steps x stride. Each finished walk is saved to flash,
// then the egg spends at most 20 s on Wi-Fi uploading the queue to the backend's /ingest function
// and picking up config (stride, time zone) and internet time. Hold PWR to sync without a walk.
// The Wi-Fi networks, the upload token and the settings are kept in flash, not in the build.
//
// That is the dog. The same firmware makes a cat egg when the app says so: a step tracker for a
// person, counting all day towards a daily goal and syncing every 2 hours, switched off by holding
// PWR 5 s (src/core/app.h, docs/cat-variant-plan.md).
//
// An egg without an upload token starts in setup mode: the phone app pairs it and gives it a Wi-Fi
// network over Bluetooth (src/core/pairing, src/hw/ble_setup). PAIR on the INFO screen starts it too.
//
// The screen shows the pet (src/core/screens, drawn as mock/lunagotchi-screens.html shows it) and
// its touch bar: STATS, PET and INFO. A task of its own keeps the pet moving (src/hw/screen_ui);
// every screen is also printed over USB serial (src/hw/serial_ui).
//
// The logic lives in src/core (plain C++, unit-tested on a computer: see firmware/test), the
// board-specific parts in src/hw.
//
// Arduino IDE 2 settings ("esp32 by Espressif Systems" boards package, 3.x):
//   Board: ESP32S3 Dev Module
//   USB CDC On Boot: Enabled      (otherwise nothing prints over the USB-C port)
//   USB Mode: Hardware CDC and JTAG (the default; the sketch needs this Serial)
//   Flash Size: 16MB (128Mb)
//   PSRAM: OPI PSRAM
//   Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)   (partitions.csv overrides its table: two 6 MB slots)
// Libraries: ArduinoJson (7.x), SensorLib (0.5.x), GFX Library for Arduino (1.6.x).
//
// secrets.h is optional: copy secrets.h.example to it to put Wi-Fi networks and an upload token on
// an egg for development.
//
// Updates over Wi-Fi (docs/ota.md): the backend offers a newer build at a sync, the egg shows UPDATE
// READY, and the owner installs it from the screen. It downloads into the spare app slot
// (src/hw/firmware_slot) and boots it on probation until a sync confirms it, else the chip goes
// back to this one. An egg flashed over USB with the old one-slot table needs one USB flash of
// partitions.csv's two slots first.
//
// DRIVE_LOG=1 (config.h) makes the drive-log build: a cat egg's DRIVE key marks drives, and USB
// serial takes three commands, a line each: "drives" lists them, "dump" (or "dump 3") sends their
// recordings, "forget drives" deletes them all. tools/drive-log/fetch_drives.py sends them.
//
// OTA_TEST=1 makes a test build for updates over Wi-Fi (docs/ota-testing.md): USB serial takes the
// update test hook's commands (src/core/test_hook.h), so tools/ota/test_run.py can read the update's
// state, press the screen's keys, cut Wi-Fi, set the battery and take screenshots. Never a release.

#include <Wire.h>
#include <esp_core_dump.h>
#include <esp_mac.h>
#include <esp_system.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#include "config.h"
#include "src/core/app.h"
#include "src/core/tee_ui.h"
#include "src/core/test_hook.h"
#include "src/core/walk.h"
#include "src/hw/ble_setup.h"
#include "src/hw/board.h"
#include "src/hw/firmware_slot.h"
#include "src/hw/imu_steps.h"
#include "src/hw/motion_recorder.h"
#include "src/hw/nvs_storage.h"
#include "src/hw/rtc_clock.h"
#include "src/hw/screen_ui.h"
#include "src/hw/serial_ui.h"
#include "src/hw/touch_panel.h"
#include "src/hw/wifi_net.h"

// What secrets.h carries, copied into flash on the first boot after it changes (credentials.h).
#ifdef WIFI_NETWORKS
static const luna::SeedNetwork kSeedNetworks[] = WIFI_NETWORKS;
static constexpr size_t kSeedNetworkCount = sizeof(kSeedNetworks) / sizeof(kSeedNetworks[0]);
#else
static const luna::SeedNetwork* const kSeedNetworks = nullptr;
static constexpr size_t kSeedNetworkCount = 0;
#endif
#ifdef DEVICE_TOKEN
static const char* const kSeedToken = DEVICE_TOKEN;
#else
static const char* const kSeedToken = nullptr;
#endif

#if OTA_TEST
// A test build's number is stamped into the image: tools/ota/test_run.py compiles each kind of test
// build once and writes each test release's number over these zeros (test_hook.h).
extern "C" __attribute__((used)) const volatile char kOtaTestStamp[] = "OTA TEST BUILD NUMBER 0000000000";
static const uint32_t kBuild = luna::stampedBuild(kOtaTestStamp, FIRMWARE_BUILD);
#else
static constexpr uint32_t kBuild = FIRMWARE_BUILD;
#endif

static EspBoard board;
static EspFirmwareSlot slot(kBuild);
static RtcClock rtcClock;
static ImuSteps imuSteps;
static NvsStorage storage;
static WifiNetwork net(INGEST_URL, TX_POWER, TX_POWER_RETRY, TX_POWER_SWEEP);
#if OTA_TEST
static luna::CuttableNetwork appNet(net);  // "wifi off" cuts it
static luna::InjectedInput injected;       // "tap" and "press"
#else
static WifiNetwork& appNet = net;
#endif
static BleSetup bleSetup(TX_POWER, TX_POWER_RETRY);
static ScreenUi screen(board);
static SerialUi serialUi;
static luna::TeeUi ui(screen, serialUi);
static TouchPanel touch;
static char deviceId[luna::kDeviceIdMax];
static char staMac[luna::kMacTextMax];  // for luna-info
static luna::App app(luna::AppDeps{rtcClock, imuSteps, storage, appNet, bleSetup, board, ui, &slot},
                     luna::Identity{deviceId, FIRMWARE_VERSION, {kSeedNetworks, kSeedNetworkCount, kSeedToken}, staMac,
                                    DRIVE_LOG != 0, kBuild, FIRMWARE_VARIANT, BATTERY_STRESS != 0});

// A new build starts on probation, and the app decides whether it stays (EspFirmwareSlot): the
// core's own check at start-up, which would confirm it before anything ran, is left out.
extern "C" bool verifyRollbackLater() { return true; }
#if DRIVE_LOG
static MotionRecorder recorder;
#endif

static void chooseDeviceId() {
  uint8_t sta[6];
  esp_read_mac(sta, ESP_MAC_WIFI_STA);
  luna::macText(sta, staMac);
#ifdef DEVICE_ID
  strncpy(deviceId, DEVICE_ID, sizeof(deviceId));
  deviceId[sizeof(deviceId) - 1] = '\0';
#else
  // Kept once chosen, so an update never changes it: an egg from before 1.1.0 stays "dogtama-7f3a",
  // the id its row and token are under, and a new egg takes the full one (walk.h).
  storage.loadDeviceId(deviceId);
  if (luna::deviceIdIsValid(deviceId)) return;
  uint8_t mac[6];
  esp_efuse_mac_get_default(mac);
  luna::firstDeviceId(DEVICE_ID_PREFIX, mac, sta, storage.usedBefore(), deviceId);
  if (!storage.saveDeviceId(deviceId)) Serial.println("Device id: NOT SAVED.");
#endif
}

// Why the chip started, for the log. The RST button reads as power-on.
static const char* resetText(esp_reset_reason_t why) {
  switch (why) {
    case ESP_RST_POWERON: return "power-on or RST";
    case ESP_RST_SW: return "a restart";
    case ESP_RST_USB: return "USB";
    case ESP_RST_PANIC: return "A CRASH";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "A WATCHDOG";
    case ESP_RST_BROWNOUT: return "A BROWNOUT";
    default: return "something else";
  }
}

// After a crash or a watchdog: what the chip saved of it in flash as it went down (the core dump
// partition), for the log. The task that was running, why it stopped, and the addresses of the calls
// it was in, innermost first:
//   xtensa-esp32s3-elf-addr2line -pfiaC -e <the build's .elf> <the addresses>
// names them. The save stays until the next crash writes over it.
static void printLastCrash() {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
  if (esp_core_dump_image_check() != ESP_OK) {
    Serial.println("Last crash: nothing saved.");
    return;
  }
  esp_core_dump_summary_t* dump = static_cast<esp_core_dump_summary_t*>(malloc(sizeof(esp_core_dump_summary_t)));
  if (dump && esp_core_dump_get_summary(dump) == ESP_OK) {
    Serial.printf("Last crash: in task \"%s\" at 0x%08lx, cause %lu, address 0x%08lx%s. Calls:", dump->exc_task,
                  static_cast<unsigned long>(dump->exc_pc), static_cast<unsigned long>(dump->ex_info.exc_cause),
                  static_cast<unsigned long>(dump->ex_info.exc_vaddr), dump->exc_bt_info.corrupted ? " (calls cut short)" : "");
    for (uint32_t i = 0; i < dump->exc_bt_info.depth; i++)
      Serial.printf(" 0x%08lx", static_cast<unsigned long>(dump->exc_bt_info.bt[i]));
    Serial.println();
  } else {
    Serial.println("Last crash: saved, but it could not be read.");
  }
  free(dump);
#else
  Serial.println("Last crash: this core saves none.");
#endif
}

static bool crashed(esp_reset_reason_t why) {
  return why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
}

void setup() {
  board.holdPower();  // before anything slow
  slot.begin();       // the crash guard may go back to the other slot from here
  bool pwrHeld = board.pwrDown();
  bool onUsb = board.startedOnUsb(pwrHeld);
  board.begin();
  bool screenOk = screen.begin();  // the panel starts in the background while the rest comes up
  if (screenOk) board.attachScreen(screen);

  Serial.setTxBufferSize(2048);  // room for a burst of lines to reach an open monitor
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // plugged into a computer with no monitor open: drop output, don't stall
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 300) delay(10);  // a moment for USB, without delaying a battery boot

  // The egg keeps its networks in its own list; the Wi-Fi driver's flash copy would outlive a removal.
  WiFi.persistent(false);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setTimeout(10);  // bytes a read didn't bring never come later: don't let SensorLib wait 1 s for them
  bool rtcOk = rtcClock.begin(Wire, PIN_I2C_SDA, PIN_I2C_SCL);
  bool imuOk = imuSteps.begin(Wire);
  bool touchOk = touch.begin(Wire);
  Wire.setClock(400000);  // empties the IMU's FIFO well within one sample period
  bool nvsOk = storage.begin();
  chooseDeviceId();
#if DRIVE_LOG
  bool fatOk = recorder.begin();  // before the app, which may end a drive a restart cut off
  imuSteps.keepCountWithoutBeat();
  imuSteps.setRecorder(&recorder);
#endif

  Serial.printf("\n=== Lunagotchi " FIRMWARE_VERSION " (build %lu, %s) ===\n", static_cast<unsigned long>(kBuild),
                FIRMWARE_VARIANT);
  Serial.printf("Device id %s%s. Started by %s.\n", deviceId,
                luna::deviceIdIsValid(deviceId) ? "" : "  <-- NOT VALID: lowercase, digits, dashes, 3-40 chars",
                resetText(esp_reset_reason()));
  if (crashed(esp_reset_reason())) printLastCrash();
  char clock[112];
  int at = snprintf(clock, sizeof(clock), "%s",
                    !rtcOk ? "MISSING" : rtcClock.valid() && !rtcClock.keptTime() ? "ok" : "found but not set");
  if (rtcOk && rtcClock.tries() > 1) at += snprintf(clock + at, sizeof(clock) - at, " (on try %d)", rtcClock.tries());
  if (rtcClock.keptTime()) at += snprintf(clock + at, sizeof(clock) - at, " (time kept through the restart)");
  if (rtcClock.valid()) {  // what it says, so a wrong but valid-looking time shows up in the log
    time_t now = rtcClock.nowUtc();
    struct tm utc;
    gmtime_r(&now, &utc);
    strftime(clock + at, sizeof(clock) - at, ", %Y-%m-%d %H:%M UTC", &utc);
  }
  Serial.printf("Clock chip %s, IMU %s, flash %s, screen %s, touch %s. Battery %.2f V%s.\n", clock, imuOk ? "ok" : "MISSING",
                nvsOk ? "ok" : "FAILED", screenOk ? "ok" : "NO PSRAM", touchOk ? "ok" : "MISSING", board.batteryVolts(),
                onUsb ? ", started on USB power (charging)" : "");

  char slots[160];
  slot.describe(slots, sizeof(slots));
  Serial.printf("Firmware slots: %s.\n", slots);
#if OTA_TEST
  Serial.printf("OTA TEST BUILD, fault %d. Commands: state, tap <x> <y>, press <boot|pwr> <ms>, wifi <off|on>, "
                "battery <pct> [charging], battery real, screen, restart, crash.\n", OTA_TEST_FAULT);
#if OTA_TEST_FAULT == 1
  if (slot.unconfirmed()) {  // A11: the chip should boot the firmware before
    Serial.println("OTA TEST FAULT: crashing before this build confirms itself");
    Serial.flush();
    delay(200);
    abort();
  }
#endif
#endif

  app.begin(millis(), pwrHeld, onUsb);
  const luna::SeedResult& seed = app.seeded();
  if (seed.networks || seed.skipped || seed.tokenTaken || seed.tokenKept)
    Serial.printf("secrets.h: %u network(s) saved, %u skipped (not valid, or 8 already saved); token %s\n",
                  static_cast<unsigned>(seed.networks), static_cast<unsigned>(seed.skipped),
                  seed.tokenTaken ? "saved" : seed.tokenKept ? "IGNORED: this egg has its own from pairing" : "none");
  const luna::NetworkList& nets = app.networks();
  Serial.printf("%u Wi-Fi network(s) saved", static_cast<unsigned>(nets.size()));
  if (nets.lastUsed()[0]) Serial.printf(", last used \"%s\"", nets.lastUsed());
  Serial.printf(" (revision %lu). %s.\n", static_cast<unsigned long>(nets.rev()),
                app.token()[0] ? "Paired: has an upload token" : "NOT PAIRED: no upload token");
  const luna::DeviceConfig& c = app.config();
  Serial.printf("Settings: a %s, \"%s\", %s (%s), a walk every %u h, %lu steps a day, stride %.3f m, %s.\n",
                luna::petText(c.pet), c.petName, c.tz, luna::timezoneRule(c), static_cast<unsigned>(c.walkEveryH),
                static_cast<unsigned long>(c.stepGoal), c.strideM, c.miles ? "miles" : "km");
  if (app.counting())
    Serial.printf("Counting steps all day: %lu today, %u finished day(s) to upload.\n",
                  static_cast<unsigned long>(app.stepLog().today().steps), static_cast<unsigned>(app.stepLog().pendingCount()));
#if SCREEN_TEST
  Serial.println("SCREEN TEST BUILD. Commands: gap off, gap on.");
#endif
#if DRIVE_LOG
  Serial.printf("DRIVE LOG BUILD: %u drive(s) marked, recordings %s (%lu KB free). Commands: drives, dump, forget drives.\n",
                static_cast<unsigned>(app.drives().size()), fatOk ? "ok" : "CANNOT BE SAVED, the FAT partition did not mount",
                static_cast<unsigned long>(recorder.freeBytes() / 1024));
#endif
}

#if DRIVE_LOG
// "drives": a CSV of the marked drives between DRIVES BEGIN and DRIVES DONE.
static void listDrives() {
  const luna::DriveLog& log = app.drives();
  Serial.printf("DRIVES BEGIN %s\n", deviceId);
  Serial.println("number,start_utc,seconds,steps,old_steps,samples,file_bytes,open");
  for (size_t i = 0; i < log.size(); i++) {
    const luna::Drive& d = log.at(i);
    bool open = log.open() && i + 1 == log.size();
    Serial.printf("%lu,%lu,%lu,%lu,%lu,%lu,%lu,%d\n", static_cast<unsigned long>(d.number),
                  static_cast<unsigned long>(d.startUtc), static_cast<unsigned long>(d.seconds),
                  static_cast<unsigned long>(d.steps), static_cast<unsigned long>(d.oldSteps),
                  static_cast<unsigned long>(d.samples), static_cast<unsigned long>(recorder.fileBytes(d.number)), open ? 1 : 0);
  }
  Serial.printf("DRIVES DONE %u %lu\n", static_cast<unsigned>(log.size()), static_cast<unsigned long>(recorder.freeBytes()));
}

// True when `line` was one of the drive-log commands.
static bool driveCommand(const char* line) {
  unsigned long only = 0;
  if (strcmp(line, "drives") == 0) {
    listDrives();
  } else if (strcmp(line, "dump") == 0 || sscanf(line, "dump %lu", &only) == 1) {
    if (app.drives().open()) {
      Serial.println("DUMP FAILED a drive is going on: STOP it first");
      return true;
    }
    Serial.setTxTimeoutMs(2000);  // wait for the computer rather than drop what it hasn't read yet
    recorder.dump(Serial, only);
    Serial.flush();
    Serial.setTxTimeoutMs(0);
  } else if (strcmp(line, "forget drives") == 0) {
    if (!app.forgetDrives()) {
      Serial.println("FORGET FAILED a drive is going on: STOP it first");
      return true;
    }
    Serial.printf("FORGOT drives, %lu recording(s) deleted, %lu KB free\n", static_cast<unsigned long>(recorder.eraseAll()),
                  static_cast<unsigned long>(recorder.freeBytes() / 1024));
  } else {
    return false;
  }
  return true;
}

#endif

#if OTA_TEST
// "screen": the screen drawn fresh, 4 rows (1920 bytes) a line, then a checksum of the pixels.
static void sendScreen() {
  const size_t bytes = sizeof(uint16_t) * luna::kScreenW * luna::kScreenH;
  uint16_t* px = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
  if (!px || !screen.snapshot(px)) {
    heap_caps_free(px);
    Serial.println("SCREEN FAILED no screen");
    return;
  }
  Serial.setTxTimeoutMs(2000);  // wait for the computer rather than drop what it hasn't read yet
  Serial.printf("SCREEN %d %d\n", luna::kScreenW, luna::kScreenH);
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(px);
  const size_t perLine = 4 * sizeof(uint16_t) * luna::kScreenW;
  static char line[4 * (perLine + 2) / 3 + 2];
  for (size_t at = 0; at < bytes; at += perLine) {
    luna::base64(raw + at, std::min(perLine, bytes - at), line);
    Serial.println(line);
  }
  Serial.printf("SCREEN END %08lx\n", static_cast<unsigned long>(luna::fnv1a(raw, bytes)));
  Serial.flush();
  Serial.setTxTimeoutMs(0);
  heap_caps_free(px);
}

// True when `line` was one of the update test hook's commands (src/core/test_hook.h).
static bool hookCommand(const char* line) {
  using K = luna::HookCommand::Kind;
  const luna::HookCommand c = luna::parseHookCommand(line);
  switch (c.kind) {
    case K::State: {
      char slots[160];
      slot.describe(slots, sizeof(slots));
      luna::HookInfo info;
      info.device = deviceId;
      info.build = kBuild;
      info.variant = FIRMWARE_VARIANT;
      info.slots = slots;
      info.wifiCut = appNet.isCut();
      info.ms = millis();
      Serial.printf("STATE %s\n", luna::hookState(app, app.updateView(), info).c_str());
      return true;
    }
    case K::Tap: injected.tap(c.a, c.b, millis()); break;
    case K::Press: injected.press(c.pwr, c.a, millis()); break;
    case K::Wifi: appNet.cut(!c.on); break;
    case K::Battery: app.fakeBattery(c.a, c.on); break;
    case K::Screen: sendScreen(); return true;
    case K::Restart:
      Serial.println("OK restart");
      Serial.flush();
      esp_restart();
      return true;
    case K::Crash:
      Serial.println("OK crash");
      Serial.flush();
      abort();
      return true;
    default: return false;
  }
  Serial.printf("OK %s\n", line);
  return true;
}
#endif

#if SCREEN_TEST
// On the game screens, every 2 s: how hard the screen's task works (ScreenUi::Load).
static void logScreenLoad() {
  static uint32_t sinceMs = 0;
  static bool inGame = false;
  const bool game = app.mode() == luna::Mode::Game;
  if (game && !inGame) {  // a game just opened: what the other screens cost is no part of its report
    screen.takeLoad();
    sinceMs = millis();
  }
  inGame = game;
  if (!game || millis() - sinceMs < 2000) return;
  const uint32_t ms = millis() - sinceMs;
  sinceMs = millis();
  ScreenUi::Load w = screen.takeLoad();
  if (!w.frames) return;
  Serial.printf("Screen load: %.1f frames a second drawn, %.1f sent; draw %.1f ms (longest %.1f), send %.1f ms (longest %.1f); "
                "longest without a wait %lu ms; stack free %lu (screen), %lu (loop)\n",
                w.frames * 1000.0f / ms, w.pushes * 1000.0f / ms, w.drawUs / 1000.0f / w.frames, w.drawMaxUs / 1000.0f,
                w.pushes ? w.pushUs / 1000.0f / w.pushes : 0.0f, w.pushMaxUs / 1000.0f,
                static_cast<unsigned long>(w.busyMaxMs), static_cast<unsigned long>(w.stackFree),
                static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
}

// True when `line` was one of the screen test's commands.
static bool screenCommand(const char* line) {
  const bool on = strcmp(line, "gap on") == 0;
  if (!on && strcmp(line, "gap off") != 0) return false;
  screen.setFrameGap(on);
  Serial.printf("OK the screen's wait after every frame is %s\n", on ? "ON" : "OFF: PLAY with a finger kept moving restarts the egg in 5 s");
  return true;
}
#endif

#if DRIVE_LOG || OTA_TEST || SCREEN_TEST
static void runCommand(const char* line) {
#if SCREEN_TEST
  if (screenCommand(line)) return;
#endif
#if OTA_TEST
  if (hookCommand(line)) return;
#endif
#if DRIVE_LOG
  if (driveCommand(line)) return;
#endif
  if (line[0]) Serial.printf("Unknown command \"%s\".\n", line);
}

// A line at a time from USB serial; the egg is awake whenever a computer is there.
static void readCommands() {
  static char line[32];
  static size_t len = 0;
  while (Serial.available() > 0) {
    int c = Serial.read();
    if (c == '\r' || c == '\n') {
      line[len] = '\0';
      len = 0;
      runCommand(line);
    } else if (len + 1 < sizeof(line)) {
      line[len++] = static_cast<char>(c);
    }
  }
}
#endif

// Each start and end of charging, with the readings it went by, screen lit or not: the first
// charges on an egg are how ChargeWatch's thresholds get checked (src/core/battery.h).
static void logCharge() {
  static uint32_t logged = 0;
  const luna::ChargeWatch::Change& c = app.chargeChange();
  if (c.n == logged) return;
  logged = c.n;
  using Why = luna::ChargeWatch::Why;
  if (c.why == Why::Jump)
    Serial.printf("Charging: battery %d mV, %d mV over the lowest of the last 2 min (%d mV).\n", c.mv, c.mv - c.against,
                  c.against);
  else if (c.why == Why::Drop)
    Serial.printf("Charging ended: battery %d mV, twice %d mV or more under the high of %d mV (unplugged, or done).\n",
                  c.mv, luna::ChargeWatch::kDropMv, c.against);
  else
    Serial.printf("Charging ended: battery %d mV, no %d mV climb in %lu min since %d mV (topping off).\n", c.mv,
                  luna::ChargeWatch::kRiseMv, static_cast<unsigned long>(luna::ChargeWatch::kFlatMs / 60000), c.against);
}

// On a computer's USB, every 10 s of a walk, or of the cat trotting: how the screen keeps up with
// the pet, whose frames come quicker the quicker the owner walks. Fewer frames shown than were due
// means some were skipped: drawing and pushing one took longer than the pace allows.
static void logWalkTiming(bool onComputer) {
  static uint32_t sinceMs = 0;
  bool walking = onComputer && (app.mode() == luna::Mode::Walking ||
                                (app.mode() == luna::Mode::Idle && app.config().pet == luna::Pet::Cat));
  if (!walking || millis() - sinceMs < 10000) {
    if (!walking) sinceMs = millis();
    return;
  }
  sinceMs = millis();
  ScreenUi::WalkTiming w = screen.takeWalkTiming();
  if (!w.shown || !w.clipMs) return;
  float frameMs = luna::walkClipFrameMs(app.config().pet), due = w.clipMs / frameMs;
  Serial.printf("Screen: %s, a frame every %.1f ms, %lu frames shown of %.0f due; draw %.1f ms (longest %.1f), push %.1f ms (longest %.1f)\n",
                app.config().pet == luna::Pet::Cat ? "trotting" : "walking", frameMs * w.realMs / w.clipMs,
                static_cast<unsigned long>(w.shown), due, w.drawUs / 1000.0f / w.frames, w.drawMaxUs / 1000.0f,
                w.pushUs / 1000.0f / w.frames, w.pushMaxUs / 1000.0f);
}

void loop() {
  const bool onComputer = board.onComputer();
  imuSteps.service();  // while counting, feed the IMU's buffered samples to the step detector
  luna::Inputs in{board.bootDown(), board.pwrDown()};
  if (app.touchActive()) in.touch = touch.read();  // only while lit, which also ignores a pocket
#if OTA_TEST
  injected.apply(in, millis());
#endif
  app.update(millis(), in);
  logCharge();
  logWalkTiming(onComputer);
#if DRIVE_LOG
  recorder.flush();  // what the IMU recorded meanwhile, to flash
#endif
#if DRIVE_LOG || OTA_TEST || SCREEN_TEST
  readCommands();
#endif
#if SCREEN_TEST
  logScreenLoad();
#endif
#if OTA_TEST_FAULT == 2
  if (!slot.unconfirmed() && millis() > 60000) {  // A12: the crash guard should go back
    Serial.println("OTA TEST FAULT: crashing a minute after start");
    Serial.flush();
    abort();
  }
#endif

  if (app.mode() == luna::Mode::Off) {
    board.stayOff();  // only reached on USB power; on battery the board is already off
    return;
  }
  // On a computer's USB the egg stays awake: light sleep would drop its serial port until RST.
  if (SLEEP_WHILE_WALKING && app.canSleep() && !onComputer) {
    uint32_t ms = app.sleepBudgetMs(millis());
    // Wake before the FIFO fills, while the IMU counts (a dog kept on for its reminders: it doesn't).
    bool imuOn = app.counting() || app.mode() == luna::Mode::Walking;
    if (imuOn && ms > ImuSteps::kMaxSleepMs) ms = ImuSteps::kMaxSleepMs;
    if (ms > 20) {
      ImuSteps::SleepGuard guard(imuSteps);  // not in the middle of a FIFO read
      board.lightSleep(ms);
      return;
    }
  }
  delay(10);
}
