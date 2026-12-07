// catwalk_egg.ino
// The CatWalk egg, standalone: a step-counting cat in an egg, with no app and no radio. Firmware for
// the Waveshare ESP32-S3-Touch-LCD-1.69 (board revision V2.1).
//
// Shake the egg to hatch it: the egg paints a random cat of its own (src/core/cat_roller,
// src/core/catpaint.c), shows him, and lets you reroll him up to 3 times, pick his bow tie, and set
// the daily goal, reminders, your height and the time. He then counts your steps all day towards
// the goal, finds treasures on the way, and wants feeding, his litter cleaned and games of FETCH
// and PLAY. INFO resets the egg for a new cat.
//
// The logic lives in src/core (plain C++, unit-tested on a computer: see ../test), the
// board-specific parts in src/hw. The README says how to build and flash it.
//
// Libraries: SensorLib (0.5.x), GFX Library for Arduino (1.6.x). Board package "esp32 by Espressif
// Systems" 3.x, board ESP32S3 Dev Module with USB CDC On Boot enabled, 16MB flash, OPI PSRAM and
// the sketch's own partitions.csv (Partition Scheme: Custom).

#include <Wire.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include "config.h"
#include "src/art/cat_rig_data.h"
#include "src/core/app.h"
#include "src/core/cat_studio.h"
#include "src/core/civil_time.h"
#include "src/core/tee_ui.h"
#include "src/hw/board.h"
#include "src/hw/imu_steps.h"
#include "src/hw/nvs_storage.h"
#include "src/hw/rtc_clock.h"
#include "src/hw/screen_ui.h"
#include "src/hw/serial_ui.h"
#include "src/hw/studio_task.h"
#include "src/hw/touch_panel.h"

// When this was built, as the egg's clock counts (UTC0 here): DATE's first guess on a new egg.
static uint32_t buildTime() {
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* date = __DATE__;  // "Dec  1 2026"
  const char* time = __TIME__;  // "18:30:00"
  char mon[4] = {date[0], date[1], date[2], 0};
  const char* at = strstr(months, mon);
  luna::CivilTime c{};
  c.year = atoi(date + 7);
  c.month = at ? static_cast<unsigned>((at - months) / 3 + 1) : 1;
  c.day = static_cast<unsigned>(atoi(date + 4));
  c.hour = static_cast<unsigned>(atoi(time));
  c.minute = static_cast<unsigned>(atoi(time + 3));
  c.second = static_cast<unsigned>(atoi(time + 6));
  return luna::epochFromCivil(c);
}

static EspBoard board;
static RtcClock rtcClock;
static ImuSteps imuSteps;
static NvsStorage storage;
static ScreenUi screen(board);
static SerialUi serialUi;
static luna::TeeUi ui(screen, serialUi);
static TouchPanel touch;
static luna::CatStudio studio(cat_rig, cat_rig_len);
static luna::App app(luna::AppDeps{rtcClock, imuSteps, storage, board, ui, studio},
                     luna::Identity{FIRMWARE_VERSION, buildTime()});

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

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setTimeout(10);  // bytes a read didn't bring never come later: don't let SensorLib wait 1 s for them
  bool rtcOk = rtcClock.begin(Wire, PIN_I2C_SDA, PIN_I2C_SCL);
  bool imuOk = imuSteps.begin(Wire);
  bool touchOk = touch.begin(Wire);
  Wire.setClock(400000);  // empties the IMU's FIFO well within one sample period
  bool nvsOk = storage.begin();
  bool studioOk = startStudioTask(studio);

  Serial.printf("\n=== CatWalk egg " FIRMWARE_VERSION " (standalone) ===\n");
  Serial.printf("Started by %s.\n", resetText(esp_reset_reason()));
  if (crashed(esp_reset_reason())) printLastCrash();
  char clock[112];
  int at = snprintf(clock, sizeof(clock), "%s",
                    !rtcOk ? "MISSING" : rtcClock.valid() && !rtcClock.keptTime() ? "ok" : "found but not set");
  if (rtcOk && rtcClock.tries() > 1) at += snprintf(clock + at, sizeof(clock) - at, " (on try %d)", rtcClock.tries());
  if (rtcClock.keptTime()) at += snprintf(clock + at, sizeof(clock) - at, " (time kept through the restart)");
  if (rtcClock.valid()) {
    time_t now = rtcClock.nowUtc();
    struct tm utc;
    gmtime_r(&now, &utc);
    strftime(clock + at, sizeof(clock) - at, ", %Y-%m-%d %H:%M", &utc);
  }
  Serial.printf("Clock chip %s, IMU %s, flash %s, screen %s, touch %s, painter %s. Battery %.2f V%s.\n", clock,
                imuOk ? "ok" : "MISSING", nvsOk ? "ok" : "FAILED", screenOk ? "ok" : "NO PSRAM",
                touchOk ? "ok" : "MISSING", studioOk ? "ok" : "NOT STARTED", board.batteryVolts(),
                onUsb ? ", started on USB power (charging)" : "");

  app.begin(millis(), pwrHeld, onUsb);
  const luna::DeviceConfig& c = app.config();
  Serial.printf("Settings: %lu steps a day, height %u cm, stride %.3f m, %s, sound %s. %s.\n",
                static_cast<unsigned long>(c.stepGoal), static_cast<unsigned>(c.heightCm), c.strideM,
                c.miles ? "miles" : "km", c.sound ? "on" : "off", app.hatched() ? "Hatched" : "Not hatched yet");
  if (app.counting())
    Serial.printf("Counting steps all day: %lu today.\n", static_cast<unsigned long>(app.stepLog().today().steps));
}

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

// On a computer's USB, every 10 s of the cat trotting: how the screen keeps up with him, whose
// frames come quicker the quicker the owner walks. Fewer frames shown than were due
// means some were skipped: drawing and pushing one took longer than the pace allows.
static void logWalkTiming(bool onComputer) {
  static uint32_t sinceMs = 0;
  bool walking = onComputer && app.mode() == luna::Mode::Idle && app.hatched();
  if (!walking || millis() - sinceMs < 10000) {
    if (!walking) sinceMs = millis();
    return;
  }
  sinceMs = millis();
  ScreenUi::WalkTiming w = screen.takeWalkTiming();
  if (!w.shown || !w.clipMs) return;
  float frameMs = luna::walkClipFrameMs(luna::Pet::Cat), due = w.clipMs / frameMs;
  Serial.printf("Screen: trotting, a frame every %.1f ms, %lu frames shown of %.0f due; draw %.1f ms (longest %.1f), push %.1f ms (longest %.1f)\n",
                frameMs * w.realMs / w.clipMs,
                static_cast<unsigned long>(w.shown), due, w.drawUs / 1000.0f / w.frames, w.drawMaxUs / 1000.0f,
                w.pushUs / 1000.0f / w.frames, w.pushMaxUs / 1000.0f);
}

void loop() {
  const bool onComputer = board.onComputer();
  imuSteps.service();  // while counting, feed the IMU's buffered samples to the step detector
  luna::Inputs in{board.bootDown(), board.pwrDown()};
  if (app.touchActive()) in.touch = touch.read();  // only while lit, which also ignores a pocket
  app.update(millis(), in);
  logCharge();
  logWalkTiming(onComputer);

  if (app.mode() == luna::Mode::Off) {
    board.stayOff();  // only reached on USB power; on battery the board is already off
    return;
  }
  // On a computer's USB the egg stays awake: light sleep would drop its serial port until RST.
  if (SLEEP_WHEN_DARK && app.canSleep() && !onComputer) {
    uint32_t ms = app.sleepBudgetMs(millis());
    if (app.counting() && ms > ImuSteps::kMaxSleepMs) ms = ImuSteps::kMaxSleepMs;  // before the FIFO fills
    if (ms > 20) {
      ImuSteps::SleepGuard guard(imuSteps);  // not in the middle of a FIFO read
      board.lightSleep(ms);
      return;
    }
  }
  delay(10);
}
