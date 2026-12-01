#include "studio_task.h"

#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t kIdlePollMs = 20;  // nothing to paint: look again this often
constexpr uint32_t kStackBytes = 32768;
// A frame takes about 2 s on one core, longer while both cores paint and share the PSRAM; one that
// hangs for this long restarts the egg.
constexpr uint32_t kWatchdogMs = 20000;

// Between frames: the painter's own watchdog fed, and a tick for everything else on this core.
void yieldTick() {
  esp_task_wdt_reset();
  vTaskDelay(1);
}

void studioMain(void* arg) {
  luna::CatStudio& studio = *static_cast<luna::CatStudio*>(arg);
  esp_task_wdt_add(nullptr);
  for (;;) {
    esp_task_wdt_reset();
    if (!studio.work(yieldTick)) vTaskDelay(pdMS_TO_TICKS(kIdlePollMs));
  }
}

// The second painter, on core 1 beside the app's loop: it fits frames of the clip being packed while
// the studio task fits others on core 0 (catpaint.h's cp_helper), one job at a time.
TaskHandle_t helperTask = nullptr;
SemaphoreHandle_t helperDone = nullptr;
void (*volatile helperFn)(void*) = nullptr;
void* volatile helperArg = nullptr;

void helperMain(void*) {
  esp_task_wdt_add(nullptr);
  for (;;) {
    esp_task_wdt_reset();
    if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000))) continue;  // nothing to paint: its watchdog fed meanwhile
    helperFn(helperArg);
    xSemaphoreGive(helperDone);
  }
}

void helperRun(void*, void (*fn)(void*), void* arg) {
  helperFn = fn;
  helperArg = arg;
  xTaskNotifyGive(helperTask);
}

// On the studio task, while the helper finishes its last frame: its own watchdog fed meanwhile.
void helperWait(void*) {
  while (xSemaphoreTake(helperDone, pdMS_TO_TICKS(500)) != pdTRUE) esp_task_wdt_reset();
}

// On the helper, after each frame: its watchdog fed, and a tick for the loop and the rest of core 1.
void helperTick(void*) {
  esp_task_wdt_reset();
  vTaskDelay(1);
}

}  // namespace

bool startStudioTask(luna::CatStudio& studio) {
  // Core 0, where Arduino's loop() isn't, at the screen task's priority so the two share the core
  // evenly. Sharing it, core 0's idle task can go minutes without a turn, so the watchdog stops
  // waiting on it (it bit, 1.0.0) and watches the painters instead: a frame that hangs still
  // restarts the egg.
  const esp_task_wdt_config_t wdt = {kWatchdogMs, 0, true};  // no idle task watched
  // If the idle task can't be let off, the painter takes only what the idle task leaves: slow, but
  // never a restart. It paints on core 0 alone then.
  const bool letOff = esp_task_wdt_reconfigure(&wdt) == ESP_OK;
  if (letOff) {
    // A helper on core 1 at the loop's priority: the pack's frames on both cores at once (1.0.4).
    // The loop sleeps 10 ms a turn and runs as soon as it wakes; the IMU's task is above both.
    // Without the helper (no room for its task) the studio paints alone.
    helperDone = xSemaphoreCreateBinary();
    if (helperDone && xTaskCreatePinnedToCore(helperMain, "studio2", kStackBytes, nullptr, 1, &helperTask, 1) == pdPASS)
      studio.setHelper(cp_helper{helperRun, helperWait, helperTick, nullptr});
  }
  const UBaseType_t priority = letOff ? 1 : tskIDLE_PRIORITY;
  return xTaskCreatePinnedToCore(studioMain, "studio", kStackBytes, &studio, priority, nullptr, 0) == pdPASS;
}
