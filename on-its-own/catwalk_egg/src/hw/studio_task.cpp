#include "studio_task.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>

namespace {

constexpr uint32_t kIdlePollMs = 20;  // nothing to paint: look again this often
constexpr uint32_t kStackBytes = 32768;
// A frame takes about 2 s on one core, longer while both cores paint and share the PSRAM; one that
// hangs for this long restarts the egg.
constexpr uint32_t kWatchdogMs = 20000;
// Left in the PSRAM even with both cores' frames at their largest; and the largest block free, so
// a frame's arrays still find room when what is free comes in pieces.
constexpr size_t kSpareBytes = 256u << 10;
constexpr size_t kBlockBytes = 256u << 10;
constexpr uint32_t kRoomWaitMs = 20;  // no room for core 1's frame yet: look again after this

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
// For the serial log, a clip at a time: frames core 1 fitted, times it was held back for room, and
// the least PSRAM free when it asked.
std::atomic<uint32_t> helperFrames{0}, helperHeld{0};
std::atomic<size_t> leastFree{SIZE_MAX}, askedBytes{0};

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
// Then a line for the clip on the serial log.
void helperWait(void*) {
  while (xSemaphoreTake(helperDone, pdMS_TO_TICKS(500)) != pdTRUE) esp_task_wdt_reset();
  const size_t least = leastFree.exchange(SIZE_MAX);
  Serial.printf("[studio] clip: core 1 fitted %lu frame(s), held back %lu time(s); %u KB free at least, %u KB asked\n",
                static_cast<unsigned long>(helperFrames.exchange(0)), static_cast<unsigned long>(helperHeld.exchange(0)),
                least == SIZE_MAX ? 0u : static_cast<unsigned>(least >> 10), static_cast<unsigned>(askedBytes.load() >> 10));
}

// On the helper, after each frame: its watchdog fed, and a tick for the loop and the rest of core 1.
void helperTick(void*) {
  helperFrames++;
  esp_task_wdt_reset();
  vTaskDelay(1);
}

// On the helper, before each frame: room in the PSRAM for its frame and core 0's at their largest
// (`bytes`), with some to spare? A frame that found none would end the egg (1.0.4 did, with the
// cat before still in memory). If not, a moment's wait first.
int helperRoom(void*, size_t bytes) {
  const size_t freeNow = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  askedBytes = bytes;
  if (freeNow < leastFree.load()) leastFree = freeNow;
  if (freeNow >= bytes + kSpareBytes && heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) >= kBlockBytes) return 1;
  helperHeld++;
  esp_task_wdt_reset();
  vTaskDelay(pdMS_TO_TICKS(kRoomWaitMs));
  return 0;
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
      studio.setHelper(cp_helper{helperRun, helperWait, helperTick, helperRoom, nullptr});
  }
  const UBaseType_t priority = letOff ? 1 : tskIDLE_PRIORITY;
  return xTaskCreatePinnedToCore(studioMain, "studio", kStackBytes, &studio, priority, nullptr, 0) == pdPASS;
}
