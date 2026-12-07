#include "screen_ui.h"

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>

#include <algorithm>

#include "../../config.h"
#include "board.h"

namespace {

constexpr uint8_t kSleepIn = 0x10, kSleepOut = 0x11;  // ST7789 SLPIN and SLPOUT
constexpr uint32_t kSleepCmdGapMs = 120;              // the ST7789 needs this long between the two
constexpr uint32_t kMinFrameGapMs = 2;                // after every frame: the idle task runs, or its watchdog bites
constexpr int kBandTop[2] = {0, luna::kBarTop};       // the pet area and the touch bar, pushed apart
constexpr int kBandRows[2] = {luna::kBarTop, luna::kScreenH - luna::kBarTop};

class Lock {
 public:
  explicit Lock(SemaphoreHandle_t m) : m_(m) { xSemaphoreTake(m_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(m_); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  SemaphoreHandle_t m_;
};

uint32_t hashPixels(const uint16_t* px, size_t n) {  // FNV-1a, to see whether a band changed
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) {
    h ^= px[i];
    h *= 16777619u;
  }
  return h;
}

}  // namespace

bool ScreenUi::begin() {
  frame_ = static_cast<uint16_t*>(heap_caps_malloc(sizeof(uint16_t) * luna::kScreenW * luna::kScreenH, MALLOC_CAP_SPIRAM));
  lock_ = xSemaphoreCreateMutex();
  parked_ = xSemaphoreCreateBinary();
  if (!frame_ || !lock_ || !parked_) return false;
  bus_ = new Arduino_ESP32SPI(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_MOSI);
  // The egg's way up (antenna at the bottom) is rotation 2, with the ST7789's 20 hidden rows at
  // both ends of its 320, as firmware/screen_test checked on the board.
  gfx_ = new Arduino_ST7789(bus_, PIN_LCD_RST, 2 /* rotation */, true /* IPS */, luna::kScreenW, luna::kScreenH, 0, 20,
                            0, 20);
  // Core 0, beside Wi-Fi, whose tasks outrank it; the app's loop and its TLS work stay on core 1.
  return xTaskCreatePinnedToCore(taskMain, "screen", 8192, this, 1, &task_, 0) == pdPASS;
}

void ScreenUi::setLit(bool on) {
  if (!task_) return;  // no screen, no light: a panel never set up shows only noise
  bool was;
  {
    Lock l(lock_);
    was = lit_;
    lit_ = on;
    if (!on && backlight_) {
      board_.writeBacklight(false);
      backlight_ = false;
    }
  }
  if (on == was) return;
  if (!on) xSemaphoreTake(parked_, 0);  // drop a give left from an earlier dark spell
  xTaskNotifyGive(task_);
  // The loop may light-sleep as soon as the screen is dark, so wait until the task is off the bus.
  if (!on && xSemaphoreTake(parked_, pdMS_TO_TICKS(500)) != pdTRUE) Serial.println("Screen: task did not park");
}

template <typename Change>
void ScreenUi::change(Change&& c) {
  if (!task_) return;
  bool changed;
  {
    Lock l(lock_);
    changed = c(model_, millis());
  }
  if (changed) xTaskNotifyGive(task_);
}

void ScreenUi::showIdle(const luna::IdleView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showIdle(v, now); });
}
void ScreenUi::showWalking(const luna::WalkingView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showWalking(v, now); });
}
void ScreenUi::showSummary(const luna::SummaryView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showSummary(v, now); });
}
void ScreenUi::showStats(const luna::StatsView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showStats(v, now); });
}
void ScreenUi::showInfo(const luna::InfoView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showInfo(v, now); });
}
void ScreenUi::showSetup(const luna::SetupView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showSetup(v, now); });
}
void ScreenUi::showSyncing() {
  change([](luna::ScreenModel& m, uint32_t) { return m.showSyncing(); });
}
void ScreenUi::showSyncResult(const luna::SyncResult& r) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showSyncResult(r, now); });
}
void ScreenUi::showPowerOff() {
  change([](luna::ScreenModel& m, uint32_t now) { return m.showPowerOff(now); });
}
void ScreenUi::showSwitchingOff() {
  change([](luna::ScreenModel& m, uint32_t now) { return m.showSwitchingOff(now); });
}
void ScreenUi::showMenu(const luna::MenuView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showMenu(v, now); });
}
void ScreenUi::showCare(const luna::CareView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showCare(v, now); });
}
void ScreenUi::showUpdate(const luna::UpdateView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showUpdate(v, now); });
}
void ScreenUi::showRing(const luna::RingView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showRing(v, now); });
}
void ScreenUi::setStyle(const luna::ScreenStyle& st) {
  if (!task_) return;
  {
    Lock l(lock_);
    style_ = st;
  }
  xTaskNotifyGive(task_);
}
void ScreenUi::keyPressed(luna::Key k) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.keyPressed(k, now); });
}
void ScreenUi::showHold(uint32_t heldMs) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showHold(heldMs, now); });
}
void ScreenUi::showOffHold(uint32_t heldMs) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showOffHold(heldMs, now); });
}

void ScreenUi::showGame(const luna::GameView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showGame(v, now); });
}
void ScreenUi::showFind(const luna::FindView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showFind(v, now); });
}
void ScreenUi::showTreasures(const luna::TreasuresView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showTreasures(v, now); });
}
void ScreenUi::showToys(const luna::ToysView& v) {
  change([&](luna::ScreenModel& m, uint32_t now) { return m.showToys(v, now); });
}

bool ScreenUi::snapshot(uint16_t* out) {
  if (!task_) return false;
  luna::ScreenState state;
  luna::ScreenStyle style;
  {
    Lock l(lock_);
    state = model_.state();
    style = style_;
  }
  luna::Canvas canvas(out);
  luna::drawScreen(canvas, state, style, millis());
  return true;
}

void ScreenUi::taskMain(void* self) { static_cast<ScreenUi*>(self)->run(); }

void ScreenUi::run() {
  if (!gfx_->begin(LCD_SPI_HZ)) Serial.println("Screen: the panel did not start");
  panelAwake_ = true;  // begin() resets the panel and wakes it
  lastSleepCmdMs_ = millis();
  bool all = true;  // the panel holds nothing of ours yet
  luna::Canvas canvas(frame_);
  for (;;) {
    luna::ScreenState state;
    luna::ScreenStyle style;
    bool lit;
    {
      Lock l(lock_);
      state = model_.state();
      style = style_;
      lit = lit_;
    }
    if (!lit) {
      if (panelAwake_) sleepPanel(true);
      xSemaphoreGive(parked_);
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }

    uint32_t nowMs = millis(), t0 = micros();
    uint32_t wait = luna::drawScreen(canvas, state, style, nowMs);
    uint32_t t1 = micros();
    bool pet = push(all);  // the panel takes pixels while asleep too, so the picture is ready when it wakes
    uint32_t t2 = micros();
    all = false;
    bool walking = luna::onWalkClock(state, style.pet, nowMs);
    if (walking && pet) {
      uint32_t clock = luna::walkClock(state, nowMs);
      uint32_t frame = clock / luna::walkClipFrameMs(style.pet);  // her frames are all one length
      Lock l(lock_);
      timing_.frames++;
      if (walkTimed_ && clock > lastWalkClock_ && clock - lastWalkClock_ < 1000) {
        // A push inside the frame before (the app's once-a-second numbers in the pet area) shows
        // no new frame of hers.
        if (frame != lastWalkFrame_) timing_.shown++;
        timing_.clipMs += clock - lastWalkClock_;
        timing_.realMs += nowMs - lastWalkMs_;
      }
      timing_.drawUs += t1 - t0;
      timing_.drawMaxUs = std::max(timing_.drawMaxUs, t1 - t0);
      timing_.pushUs += t2 - t1;
      timing_.pushMaxUs = std::max(timing_.pushMaxUs, t2 - t1);
      lastWalkClock_ = clock;
      lastWalkFrame_ = frame;
      lastWalkMs_ = nowMs;
    }
    if (pet || !walking) walkTimed_ = walking;
    if (!panelAwake_) sleepPanel(false);
    {
      Lock l(lock_);
      if (lit_ && !backlight_) {
        board_.writeBacklight(true);
        backlight_ = true;
      }
    }
    // The gap first, as a delay of its own: a notification that is already waiting ends the wait
    // after it at once. A game sends its view every 20 ms, less than a frame of it takes to draw
    // and push, so one always is while the finger keeps the toy moving: the task never waited, the
    // idle task never ran, and after 5 s of that its watchdog restarted the egg.
#if SCREEN_TEST
    const bool gap = gap_;
    uint32_t t3 = micros();
    if (gap) vTaskDelay(pdMS_TO_TICKS(kMinFrameGapMs));
    // Switched off, the wait is as it was before: the gap as its least length, so none at all with a notification waiting.
    const uint32_t left = gap ? wait - std::min(wait, kMinFrameGapMs) : std::max(wait, kMinFrameGapMs);
    ulTaskNotifyTake(pdTRUE, wait == luna::kNever ? portMAX_DELAY : pdMS_TO_TICKS(left));
    uint32_t t4 = micros();
    {
      Lock l(lock_);
      load_.frames++;
      load_.pushes += pet;
      load_.drawUs += t1 - t0;
      load_.drawMaxUs = std::max(load_.drawMaxUs, t1 - t0);
      load_.pushUs += t2 - t1;
      load_.pushMaxUs = std::max(load_.pushMaxUs, t2 - t1);
      if (!busySinceUs_) busySinceUs_ = t0;  // the first frame
      // The stretch of work that ended at t3, where the wait began; the wait itself is no part of it.
      load_.busyMaxMs = std::max(load_.busyMaxMs, (t3 - busySinceUs_) / 1000);
      if (t4 - t3 >= 1000) busySinceUs_ = t4;  // it waited a tick or more: the idle task had its turn
      load_.stackFree = uxTaskGetStackHighWaterMark(nullptr);
    }
#else
    vTaskDelay(pdMS_TO_TICKS(kMinFrameGapMs));
    ulTaskNotifyTake(pdTRUE, wait == luna::kNever ? portMAX_DELAY : pdMS_TO_TICKS(wait - std::min(wait, kMinFrameGapMs)));
#endif
  }
}

#if SCREEN_TEST
void ScreenUi::setFrameGap(bool on) {
  Lock l(lock_);
  gap_ = on;
}

ScreenUi::Load ScreenUi::takeLoad() {
  if (!lock_) return {};
  Lock l(lock_);
  Load w = load_;
  load_ = {};
  load_.stackFree = w.stackFree;
  return w;
}
#endif

bool ScreenUi::push(bool all) {
  bool pet = false;
  for (int b = 0; b < 2; b++) {
    uint16_t* px = frame_ + kBandTop[b] * luna::kScreenW;
    uint32_t h = hashPixels(px, static_cast<size_t>(kBandRows[b]) * luna::kScreenW);
    if (!all && h == pushedHash_[b]) continue;
    gfx_->draw16bitRGBBitmap(0, kBandTop[b], px, luna::kScreenW, kBandRows[b]);
    pushedHash_[b] = h;
    pet |= b == 0;
  }
  return pet;
}

ScreenUi::WalkTiming ScreenUi::takeWalkTiming() {
  if (!lock_) return {};
  Lock l(lock_);
  WalkTiming w = timing_;
  timing_ = {};
  return w;
}

// Sleep keeps the picture in the panel's memory and cuts its draw to microamps.
void ScreenUi::sleepPanel(bool sleep) {
  uint32_t since = millis() - lastSleepCmdMs_;
  if (since < kSleepCmdGapMs) vTaskDelay(pdMS_TO_TICKS(kSleepCmdGapMs - since));
  bus_->sendCommand(sleep ? kSleepIn : kSleepOut);
  lastSleepCmdMs_ = millis();
  vTaskDelay(pdMS_TO_TICKS(sleep ? 5 : 20));  // 5 ms before the next command; a few frames to show
  panelAwake_ = !sleep;
}
