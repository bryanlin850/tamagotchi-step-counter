#include "studio_task.h"

#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t kIdlePollMs = 20;  // nothing to paint: look again this often
constexpr uint32_t kStackBytes = 32768;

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

// The painter's helper (CatStudio::help()), on core 1 under Arduino's loop(): it paints every other
// frame of a pack, in the time loop() rests between its turns, so a cat hatches in half the time.
void helperMain(void* arg) {
  luna::CatStudio& studio = *static_cast<luna::CatStudio*>(arg);
  for (;;)
    if (!studio.help()) vTaskDelay(pdMS_TO_TICKS(kIdlePollMs));
}

}  // namespace

bool startStudioTask(luna::CatStudio& studio) {
  // Core 0, where Arduino's loop() isn't, at the screen task's priority so the two share the core
  // evenly. Sharing it, core 0's idle task can go minutes without a turn while the hatching screen
  // animates, so the watchdog stops waiting on it (it bit, 1.0.0) and watches the painter instead:
  // a frame that hangs still restarts the egg.
  const esp_task_wdt_config_t wdt = {CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000u, 0, true};  // no idle task watched
  // If the idle task can't be let off, the painter takes only what the idle task leaves: slow, but
  // never a restart.
  const UBaseType_t priority = esp_task_wdt_reconfigure(&wdt) == ESP_OK ? 1 : tskIDLE_PRIORITY;
  if (xTaskCreatePinnedToCore(studioMain, "studio", kStackBytes, &studio, priority, nullptr, 0) != pdPASS) return false;
  // At the idle task's priority, so loop() always comes first; without it the studio paints alone.
  if (xTaskCreatePinnedToCore(helperMain, "studio2", kStackBytes, &studio, tskIDLE_PRIORITY, nullptr, 1) == pdPASS)
    studio.useHelper();
  return true;
}
