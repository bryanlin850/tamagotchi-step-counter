// config.h
// Pins, radio settings and switches for the Lunagotchi firmware. secrets.h, if there is one, is
// included first and may override INGEST_URL.
#pragma once

#define FIRMWARE_VERSION "1.1.0"
// What updates over Wi-Fi go by (docs/ota.md): a number that only goes up, which tools/ota/release.sh
// sets to the commit count of the build. 0, the default, is a development build: the backend never
// offers it an update, and it says so on UPDATE.
#ifndef FIRMWARE_BUILD
#define FIRMWARE_BUILD 0
#endif
// The device id is this, a dash and the 12 hex digits of the Wi-Fi MAC; an egg from before 1.1.0 keeps
// its id with the last 4 digits only (walk.h).
#define DEVICE_ID_PREFIX "dogtama"

// The backend's upload endpoint (supabase/README.md).
#ifndef INGEST_URL
#define INGEST_URL "https://mruilvbspzizyxpzsull.supabase.co/functions/v1/ingest"
#endif

// Pins for board revision V2.1 (the model number is printed on the PCB), from the schematic.
// Older boards use SYS_EN 35, SYS_OUT 36, buzzer 33 and RTC INT 41 instead.
constexpr int PIN_SYS_EN  = 41;  // power latch: drive HIGH at once, or the board switches off on battery
constexpr int PIN_SYS_OUT = 40;  // PWR button, reads LOW while pressed
constexpr int PIN_BOOT    = 0;   // BOOT button, reads LOW while pressed
constexpr int PIN_LCD_BL  = 15;  // backlight transistor, PWM
constexpr int PIN_BAT_ADC = 1;   // battery through a 200k/100k divider (reads one third)
constexpr int PIN_BUZZER  = 42;  // passive buzzer
constexpr int PIN_I2C_SDA = 11;  // shared by the touch controller, QMI8658 and PCF85063
constexpr int PIN_I2C_SCL = 10;
constexpr int PIN_IMU_INT1 = 38;
constexpr int PIN_RTC_INT  = 39;
constexpr int PIN_LCD_DC   = 4;   // ST7789 screen on SPI
constexpr int PIN_LCD_CS   = 5;
constexpr int PIN_LCD_SCK  = 6;
constexpr int PIN_LCD_MOSI = 7;
constexpr int PIN_LCD_RST  = 8;
constexpr int PIN_TP_RST   = 13;  // CST816T touch chip, on the I2C bus above
constexpr int PIN_TP_INT   = 14;

constexpr int BACKLIGHT_DUTY = 128;  // of 255: the plan's 50 %
// SPI clock for the screen: a full pet frame takes about 20 ms to send at 40 MHz (pet_test).
constexpr int LCD_SPI_HZ = 40000000;

// Transmit power, set right before every WiFi.begin() and when setup mode starts its radio: esp32
// core 3.x resets it whenever the radio is switched off. Not the board's full 19.5 dBm: lying flat
// on a table, the cat egg's board failed every join at 19.5 (the router never answered) and joined
// every time at 15, 11 and 8.5 (2026-10-29). A failed join is tried again at TX_POWER_RETRY, for an
// antenna detuned even more. Setup mode's joins had the full power until 2026-11-15, when a new
// board failed a hundred of them in a row and joined on the first try at 15.
#ifndef TX_POWER
#define TX_POWER WIFI_POWER_15dBm
#endif
#ifndef TX_POWER_RETRY
#define TX_POWER_RETRY WIFI_POWER_8_5dBm
#endif
// For a test session only: each sync takes the next of 19.5, 15, 11 and 8.5 dBm in turn, for both
// tries, so one run of syncs compares them (the "joining" line in the serial log shows the power).
#ifndef TX_POWER_SWEEP
#define TX_POWER_SWEEP 0
#endif

// Light sleep between step-count reads during a walk, and on a cat egg whenever the screen is dark.
// Never while a computer's USB host is there (USB serial drops while the chip sleeps); 0 turns it
// off on battery and chargers too.
#ifndef SLEEP_WHILE_WALKING
#define SLEEP_WHILE_WALKING 1
#endif

// A build for finding out how many steps a cat egg counts on drives (src/core/drive_log.h): a DRIVE
// key on the home screen marks each drive, the accelerometer is recorded while one goes on, and the
// "drives", "dump" and "forget drives" serial commands read them out over USB
// (tools/drive-log/fetch_drives.py). Build with
//   --build-property "compiler.cpp.extra_flags=-DDRIVE_LOG=1"
#ifndef DRIVE_LOG
#define DRIVE_LOG 0
#endif

// A build for testing updates over Wi-Fi on a plugged-in egg (docs/ota-testing.md): USB serial takes
// the commands in src/core/test_hook.h, and the backend offers it only "test" releases, which
// tools/ota/test_run.py puts out for that one egg. Never a release: tools/ota/release.sh refuses one.
//   OTA_TEST_FAULT=1  crashes at start until it is confirmed: the chip should go back (test A11)
//   OTA_TEST_FAULT=2  once confirmed, crashes a minute after every start: the crash guard should go
//                     back (test A12)
// A build that can't reach the backend (test A10) needs no switch: test_run.py gives it a wrong
// INGEST_URL.
#ifndef OTA_TEST
#define OTA_TEST 0
#endif
#ifndef OTA_TEST_FAULT
#define OTA_TEST_FAULT 0
#endif

// A build for seeing how hard the screen's task works on a plugged-in egg (src/hw/screen_ui.h): on
// the FETCH and PLAY screens USB serial gets a line every 2 s (frames drawn and sent, how long each
// took, the longest the task went without a wait, its unused stack), and takes "gap off" and
// "gap on", which switch off and on the wait after every frame. With it off, a finger kept moving on
// PLAY for 5 s trips the idle task's watchdog, as every build did before the gap was a delay of its own.
//   --build-property "compiler.cpp.extra_flags=-DSCREEN_TEST=1"
#ifndef SCREEN_TEST
#define SCREEN_TEST 0
#endif

// A build for running the battery down (Bryan's stress test, 2026-11-24): under 15 % the egg still
// syncs as it does above it (a cat every 2 hours, before reminders, on its goal; a dog's check-in
// before switching off), and at 3 % it doesn't switch itself off, so it runs until the cell can't
// power the board. CHARGE ME! still shows. Each sync reports the battery, so the backend keeps the
// curve. Never a release: steps since the last save (10 minutes at most) are lost when it dies.
//   --build-property "compiler.cpp.extra_flags=-DBATTERY_STRESS=1"
#ifndef BATTERY_STRESS
#define BATTERY_STRESS 0
#endif

// Which builds the backend offers this one: a drive-log build only ever gets drive-log builds.
#if OTA_TEST
#define FIRMWARE_VARIANT "test"
#elif DRIVE_LOG
#define FIRMWARE_VARIANT "drive-log"
#elif BATTERY_STRESS
#define FIRMWARE_VARIANT "battery-stress"
#else
#define FIRMWARE_VARIANT "standard"
#endif
