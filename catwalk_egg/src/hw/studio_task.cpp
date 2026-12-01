#include "studio_task.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t kIdlePollMs = 20;  // nothing to paint: look again this often
constexpr uint32_t kStackBytes = 32768;

// Between frames: a tick for everything else on this core, its idle task and watchdog among them.
void yieldTick() { vTaskDelay(1); }

void studioMain(void* arg) {
  luna::CatStudio& studio = *static_cast<luna::CatStudio*>(arg);
  for (;;) {
    if (!studio.work(yieldTick)) vTaskDelay(pdMS_TO_TICKS(kIdlePollMs));
  }
}

}  // namespace

bool startStudioTask(luna::CatStudio& studio) {
  // Core 0: Arduino's loop() runs on core 1.
  return xTaskCreatePinnedToCore(studioMain, "studio", kStackBytes, &studio, 1, nullptr, 0) == pdPASS;
}
