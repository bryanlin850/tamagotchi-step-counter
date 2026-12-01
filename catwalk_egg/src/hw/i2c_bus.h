// i2c_bus.h
// The clock chip, the IMU and the touch panel share one I2C bus. Wire locks each of its calls,
// not a whole read: requestFrom() fills Wire's one buffer and lets go, and read() takes the bytes
// out after. The IMU's drain task runs a step above the loop on the same core, so it can take
// the bus right then and empty the buffer with its own read, leaving the loop's with none of its
// bytes. SensorLib then decodes whatever was in its own buffer: a clock read that went that way
// is the likely reason Waymond's day moved onto a date long gone on 2026-10-29.
//
// Hold a BusLock across every exchange on the bus, from the first write to the last byte read.
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class BusLock {
 public:
  BusLock() { xSemaphoreTakeRecursive(mutex(), portMAX_DELAY); }
  ~BusLock() { xSemaphoreGiveRecursive(mutex()); }
  BusLock(const BusLock&) = delete;
  BusLock& operator=(const BusLock&) = delete;

 private:
  static SemaphoreHandle_t mutex() {
    static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();  // first taken in setup(), before the IMU's task
    return m;
  }
};
