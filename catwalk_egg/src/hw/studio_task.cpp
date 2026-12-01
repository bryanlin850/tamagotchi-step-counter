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
  // Core 0, where Arduino's loop() isn't. At the idle task's priority, below the screen task's, so the
  // screens never wait for the painting: it gets the time the screen and the rest leave over.
  return xTaskCreatePinnedToCore(studioMain, "studio", kStackBytes, &studio, tskIDLE_PRIORITY, nullptr, 0) == pdPASS;
}
