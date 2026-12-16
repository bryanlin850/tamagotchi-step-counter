// board.h
// Power latch, buttons, backlight, buzzer, battery and light sleep on the ESP32-S3-Touch-LCD-1.69.
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "../core/hal.h"

class ScreenUi;

class EspBoard : public luna::Board {
 public:
  // Call first thing in setup(): on battery the board switches off as soon as PWR is released
  // unless SYS_EN is already high.
  void holdPower();
  void begin();

  bool bootDown();
  bool pwrDown();
  float batteryVolts();
  // The board started on USB power, so it is on the charger: it powered up with no PWR press (on
  // battery only PWR can start it), the USB host reset it, or stayOff() restarted it. Call once,
  // in setup(), with what pwrDown() said straight after holdPower().
  bool startedOnUsb(bool pwrHeld);

  // The screen lights the backlight itself once its picture is ready, so setBacklight() goes to
  // the attached screen; writeBacklight() is the PWM.
  void attachScreen(ScreenUi& screen) { screen_ = &screen; }
  void setBacklight(bool on) override;
  void writeBacklight(bool on);
  void beep(luna::Beep b) override;
  void setMuted(bool muted) override { muted_ = muted; }
  void play(luna::Sound s) override;
  int batteryPct() override;
  int batteryMv() override;
  void powerOff() override;
  void randomBytes(uint8_t* out, size_t n) override;
  // A task of its own reads the buttons every 10 ms while a sync blocks loop() (hal.h).
  void startWakeWatch() override;
  bool stopWakeWatch() override;

  // After powerOff() on USB power the chip keeps running: wait for a fresh PWR press (not the one
  // that switched it off) and start over.
  void stayOff();
  // Light sleep until a button goes down or `ms` passes. The latch and the IMU's count carry on.
  void lightSleep(uint32_t ms);
  // A computer's USB host is there: seen, and not missed for 2 s since (the check misses now and
  // then on a good link). Call it on every pass of loop().
  bool onComputer();

 private:
  ScreenUi* screen_ = nullptr;
  bool pwrArmed_ = true;
  bool muted_ = false;  // SOUND off on MENU
  // A chime's note: its pitch, how long it rings, and its loudness as the buzzer's duty (128 of
  // 255, half, is the loudest), from which it fades to half as it rings.
  struct Note {
    uint16_t hz, ms;
    uint8_t duty;
  };
  // Plays them one after the other on a task of their own, so the egg's rocking doesn't pause.
  void chime(const Note* notes, size_t n);
  static void chimeTask(void* board);
  void waitChime();   // until a chime has ended
  void takeBuzzer();  // from the tone task, once a beep's tones have ended
  const Note* chimeNotes_ = nullptr;
  size_t chimeCount_ = 0;
  volatile bool chiming_ = false;  // the chime task holds the buzzer pin
  bool toneUsed_ = false;      // the tone task holds the buzzer pin: play() takes it back first
  uint32_t beepUntilMs_ = 0;   // when the last beep ends
  static void watchTask(void* board);
  TaskHandle_t watchTask_ = nullptr;
  SemaphoreHandle_t watchLock_ = nullptr;  // a press lights the screen, or the watch stops: not both
  volatile bool watching_ = false;
  bool watchWoke_ = false;
  bool hostSeen_ = false;
  uint32_t misses_ = 0;  // checks in a row that missed the host
  uint32_t firstMissMs_ = 0;
};
