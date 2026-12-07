#include "board.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include "../../config.h"
#include "../core/battery.h"
#include "ring_sounds.h"
#include "screen_ui.h"

namespace {

// Set just before stayOff()'s restart, which only happens on USB power (on battery the board is
// off by then). It lasts through a restart, and is noise after a power cut.
RTC_NOINIT_ATTR uint32_t usbRestart;
constexpr uint32_t kUsbRestartMark = 0x55534221;  // "USB!"

// Gets the last lines out before USB goes quiet. Serial never waits otherwise (setTxTimeoutMs(0)
// in setup()), and with no wait flush() would just discard, so allow up to 20 ms here.
void flushSerial() {
  Serial.setTxTimeoutMs(20);
  Serial.flush();
  Serial.setTxTimeoutMs(0);
}

}  // namespace

void EspBoard::holdPower() {
  pinMode(PIN_SYS_EN, OUTPUT);
  digitalWrite(PIN_SYS_EN, HIGH);
  gpio_hold_en(static_cast<gpio_num_t>(PIN_SYS_EN));  // stays high through light sleep
}

void EspBoard::begin() {
  pinMode(PIN_SYS_OUT, INPUT);  // as Waveshare's own demo: the board pulls it up
  pinMode(PIN_BOOT, INPUT_PULLUP);
  ledcAttach(PIN_LCD_BL, 5000, 8);
  ledcWrite(PIN_LCD_BL, 0);
  pinMode(PIN_BUZZER, OUTPUT);
  analogReadResolution(12);
  // The battery's third peaks at 1.41 V (4.24 V on the charger), so it fits the 6 dB range (0 to
  // 1.6 V), where the calibrated reading is good to about 10 mV instead of 11 dB's 50 mV (ESP32-S3
  // datasheet, table 5-6). The global setting: the core's per-pin one leaves the calibration on the
  // global range. Nothing else on the board reads the ADC.
  analogSetAttenuation(ADC_6db);
}

bool EspBoard::bootDown() { return digitalRead(PIN_BOOT) == LOW; }
bool EspBoard::pwrDown() { return digitalRead(PIN_SYS_OUT) == LOW; }

bool EspBoard::startedOnUsb(bool pwrHeld) {
  esp_reset_reason_t why = esp_reset_reason();
  bool restarted = why == ESP_RST_SW && usbRestart == kUsbRestartMark;
  usbRestart = 0;
  return restarted || why == ESP_RST_USB || (why == ESP_RST_POWERON && !pwrHeld);
}

int EspBoard::batteryMv() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_BAT_ADC);
  return static_cast<int>(mv / 8 * 3);
}

float EspBoard::batteryVolts() { return batteryMv() / 1000.0f; }

void EspBoard::setBacklight(bool on) {
  if (screen_) screen_->setLit(on);
}

void EspBoard::writeBacklight(bool on) { ledcWrite(PIN_LCD_BL, on ? BACKLIGHT_DUTY : 0); }

constexpr uint32_t kBeepWaitMs = 600;  // longer than any beep's tones, all queued together

void EspBoard::beep(luna::Beep b) {
  if (muted_) return;
  // An unhatched egg's chimes (hal.h): C and D softly, E and F a little louder, then C E G C at
  // full volume, in the octave the buzzer sounds best in.
  static constexpr Note kFirstCrack[] = {{2093, 90, 16}, {2349, 130, 16}};
  static constexpr Note kSecondCrack[] = {{2637, 90, 36}, {2794, 130, 36}};
  static constexpr Note kHatched[] = {{2093, 100, 128}, {2637, 100, 128}, {3136, 100, 128}, {4186, 260, 128}};
  switch (b) {
    case luna::Beep::FirstCrack: return chime(kFirstCrack, 2);
    case luna::Beep::SecondCrack: return chime(kSecondCrack, 2);
    case luna::Beep::Hatched: return chime(kHatched, 4);
    default: break;
  }
  waitChime();
  beepUntilMs_ = millis() + kBeepWaitMs;  // a ring waits for it to end
  toneUsed_ = true;
  switch (b) {
    case luna::Beep::Start: tone(PIN_BUZZER, 1800, 120); break;
    case luna::Beep::Stop: tone(PIN_BUZZER, 1200, 250); break;
    case luna::Beep::Ok: tone(PIN_BUZZER, 2000, 80); break;
    case luna::Beep::Error: tone(PIN_BUZZER, 400, 400); break;
    case luna::Beep::Pet: tone(PIN_BUZZER, 2600, 60); break;
    case luna::Beep::Goal:  // a chirp: the tone task plays queued tones one after the other
      tone(PIN_BUZZER, 2200, 70);
      tone(PIN_BUZZER, 3000, 110);
      break;
    // The games' and finds' stand-ins until the recorded sounds are in.
    case luna::Beep::Throw:  // a whoosh, falling away
      tone(PIN_BUZZER, 1600, 40);
      tone(PIN_BUZZER, 1200, 40);
      tone(PIN_BUZZER, 900, 50);
      break;
    case luna::Beep::Fetched:  // a happy two-note yip
      tone(PIN_BUZZER, 1900, 60);
      tone(PIN_BUZZER, 2500, 90);
      break;
    case luna::Beep::Squeak:  // the squeaky toy
      tone(PIN_BUZZER, 3200, 50);
      tone(PIN_BUZZER, 3600, 70);
      break;
    case luna::Beep::Found:  // ta-da, rising
      tone(PIN_BUZZER, 1800, 70);
      tone(PIN_BUZZER, 2400, 70);
      tone(PIN_BUZZER, 3000, 140);
      break;
    default: break;
  }
}

// A beep's tones may still be sounding: let them end, then have the tone task let go of the pin,
// which it attached at its own frequency. The wait is never longer than a beep, so a deadline from
// weeks ago (one millis() has since wrapped past) can't hold things up.
void EspBoard::takeBuzzer() {
  if (!toneUsed_) return;
  const int32_t left = static_cast<int32_t>(beepUntilMs_ - millis());
  if (left > 0 && left <= static_cast<int32_t>(kBeepWaitMs)) delay(left);
  noTone(PIN_BUZZER);
  toneUsed_ = false;
  delay(10);
}

// Notes that ring and fade, as a bell's do, where a beep's tone is flat: each at its pitch on the
// buzzer's own PWM, its duty (its loudness) falling to half as it rings, a breath of quiet between.
// The notes are kept in static arrays, so they outlast the call.
void EspBoard::chime(const Note* notes, size_t n) {
  waitChime();
  takeBuzzer();
  chimeNotes_ = notes;
  chimeCount_ = n;
  chiming_ = true;
  // Above the loop's priority so the notes keep time; it sleeps between its steps.
  if (xTaskCreate(chimeTask, "chime", 2048, this, 2, nullptr) != pdPASS) chiming_ = false;
}

void EspBoard::chimeTask(void* board) {
  auto* b = static_cast<EspBoard*>(board);
  const Note* notes = b->chimeNotes_;
  const size_t n = b->chimeCount_;
  if (ledcAttach(PIN_BUZZER, notes[0].hz, 8)) {
    constexpr uint32_t kStepMs = 5, kGapMs = 12;
    for (size_t i = 0; i < n; i++) {
      const Note& note = notes[i];
      ledcChangeFrequency(PIN_BUZZER, note.hz, 8);
      for (uint32_t t = 0; t < note.ms; t += kStepMs) {
        ledcWrite(PIN_BUZZER, note.duty - note.duty / 2 * t / note.ms);
        delay(kStepMs);
      }
      ledcWrite(PIN_BUZZER, 0);
      if (i + 1 < n) delay(kGapMs);
    }
    ledcDetach(PIN_BUZZER);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);
  }
  b->chiming_ = false;
  vTaskDelete(nullptr);
}

// The longest chime is about 0.6 s: never wait more than a second for one.
void EspBoard::waitChime() {
  for (int i = 0; chiming_ && i < 200; i++) delay(5);
}

// The rings' recordings, by fast PWM as PR #62's sound test plays its bark: a carrier far above
// hearing whose duty follows the samples, 128 being silence. The loop task waits on each sample with
// its priority raised over the IMU task's (whose FIFO holds 4 s, so a second's wait loses nothing),
// so nothing on this core makes the clip stutter.
void EspBoard::play(luna::Sound s) {
  if (muted_) return;
  const uint8_t* data = kDogWalk;
  uint32_t n = sizeof(kDogWalk);
  switch (s) {
    case luna::Sound::DogWalk: break;
    case luna::Sound::DogFood: data = kDogFood, n = sizeof(kDogFood); break;
    case luna::Sound::CatFood: data = kCatFood, n = sizeof(kCatFood); break;
    case luna::Sound::CatLitter: data = kCatLitter, n = sizeof(kCatLitter); break;
  }
  waitChime();
  takeBuzzer();
  constexpr uint32_t kCarrierHz = 78125;  // 80 MHz / 256 levels / 4
  if (!ledcAttach(PIN_BUZZER, kCarrierHz, 8)) return;
  const UBaseType_t priority = uxTaskPriorityGet(nullptr);
  vTaskPrioritySet(nullptr, 3);
  for (int d = 0; d <= 128; d += 8) {  // up to silence and back down after, so neither end clicks
    ledcWrite(PIN_BUZZER, d);
    delayMicroseconds(600);
  }
  const uint32_t period = 1000000 / kRingSoundRate;
  uint32_t next = micros();
  for (uint32_t i = 0; i < n; i++) {
    ledcWrite(PIN_BUZZER, data[i]);
    next += period;
    while (static_cast<int32_t>(micros() - next) < 0) {
    }
  }
  for (int d = 128; d >= 0; d -= 8) {
    ledcWrite(PIN_BUZZER, d);
    delayMicroseconds(600);
  }
  vTaskPrioritySet(nullptr, priority);
  ledcDetach(PIN_BUZZER);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
}

int EspBoard::batteryPct() { return luna::batteryPercent(batteryVolts()); }

void EspBoard::randomBytes(uint8_t* out, size_t n) { esp_fill_random(out, n); }

void EspBoard::powerOff() {
  pwrArmed_ = !pwrDown();  // a cat switches off by holding PWR: only a fresh press starts it again
  Serial.println("Powering off.");
  flushSerial();
  gpio_hold_dis(static_cast<gpio_num_t>(PIN_SYS_EN));
  digitalWrite(PIN_SYS_EN, LOW);
  delay(500);  // on battery the lights go out somewhere in here
}

void EspBoard::stayOff() {
  if (!pwrDown()) {
    pwrArmed_ = true;
  } else if (pwrArmed_) {
    delay(50);
    if (pwrDown()) {
      usbRestart = kUsbRestartMark;
      ESP.restart();  // setup() sees PWR held and ignores this press
    }
  }
  delay(20);
}

bool EspBoard::onComputer() {
  // Gone after 2 s of misses in a row, and at least 20 checks: a sync blocks loop() for up to
  // 20 s, so time alone could count one miss before or after it as the host leaving.
  constexpr uint32_t kHostGoneMs = 2000;
  constexpr uint32_t kMinMisses = 20;
  if (HWCDC::isPlugged()) {  // start-of-frame packets from the host, every 1 ms while it's there
    hostSeen_ = true;
    misses_ = 0;
  } else if (hostSeen_ && misses_++ == 0) {
    firstMissMs_ = millis();
  } else if (hostSeen_ && misses_ >= kMinMisses && millis() - firstMissMs_ >= kHostGoneMs) {
    hostSeen_ = false;
  }
  return hostSeen_;
}

void EspBoard::lightSleep(uint32_t ms) {
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(ms) * 1000ULL);
  gpio_wakeup_enable(static_cast<gpio_num_t>(PIN_BOOT), GPIO_INTR_LOW_LEVEL);
  gpio_wakeup_enable(static_cast<gpio_num_t>(PIN_SYS_OUT), GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  flushSerial();
  esp_light_sleep_start();
  gpio_wakeup_disable(static_cast<gpio_num_t>(PIN_BOOT));
  gpio_wakeup_disable(static_cast<gpio_num_t>(PIN_SYS_OUT));
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
}
