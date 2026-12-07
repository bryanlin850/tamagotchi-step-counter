// imu_steps.h
// Step counting from the QMI8658's accelerometer. Its built-in pedometer never counted on this
// board, so during a walk (or all day, on a cat egg) the accelerometer streams into the chip's
// FIFO (128 samples, about 4 s at 31.25 Hz) and drains into a StepDetector. The processor can
// light-sleep in between, as long as the loop calls service() at least every kMaxSleepMs. While
// FEED is open the samples go to a ShakeDetector instead, the sensor switched on for it if it was off.
//
// A task of its own drains the FIFO too, every second, so steps keep counting while the loop is
// stuck in something long: a sync blocks it for up to 20 s. Its reads and the loop's share a
// lock; hold it with SleepGuard around a light sleep, so the sleep never cuts a transfer short.
// Each exchange on the bus also holds a BusLock (i2c_bus.h), as the touch and clock chips do.
#pragma once

#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "../core/hal.h"
#include "../core/shake_detector.h"
#include "../core/step_detector.h"
#include "motion_recorder.h"

class ImuSteps : public luna::StepCounter {
 public:
  static constexpr float kSampleHz = 31.25f;
  static constexpr uint32_t kMaxSleepMs = 2000;  // half the FIFO, so no sample is ever lost

  ImuSteps() : detector_(kSampleHz), withoutBeat_(kSampleHz) {}

  bool begin(TwoWire& wire);
  bool found() const { return found_; }

  void startWalk() override;
  void startAllDay() override;
  uint32_t steps() override;
  void stopWalk() override;
  uint32_t stepMs() override;

  // A drive-log build's (DRIVE_LOG in config.h). A second detector, counting all day as before the
  // beat check, and the raw samples handed to `recorder` while it records.
  void keepCountWithoutBeat() { keepWithoutBeat_ = true; }
  void setRecorder(MotionRecorder* recorder) { recorder_ = recorder; }
  uint32_t stepsWithoutBeat() override;
  void startShakes() override;
  uint32_t shakes() override;
  void stopShakes() override;
  void startRecording(uint32_t number, uint32_t startUtc) override;
  uint32_t recordedSamples() override;
  uint32_t stopRecording() override;

  // Feeds whatever the FIFO holds to the detector. Cheap to call often; does nothing when not counting.
  void service();
  uint32_t samples() const { return samples_; }  // read since the start, about kSampleHz a second

  // Keeps the drain task off the bus for as long as it lives.
  class SleepGuard {
   public:
    explicit SleepGuard(ImuSteps& imu) : lock_(imu.lock_) {
      if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
    }
    ~SleepGuard() {
      if (lock_) xSemaphoreGive(lock_);
    }
    SleepGuard(const SleepGuard&) = delete;
    SleepGuard& operator=(const SleepGuard&) = delete;

   private:
    SemaphoreHandle_t lock_;
  };

 private:
  static void taskMain(void* self);
  void start(uint32_t entrySteps, bool needsRhythm);
  void sensorOn();   // with lock_ held
  void sensorOff();  // with lock_ held
  bool write(uint8_t reg, uint8_t value);
  uint8_t read(uint8_t reg);
  bool command(uint8_t cmd);
  void drain();  // with lock_ held

  SemaphoreHandle_t lock_ = nullptr;
  TaskHandle_t task_ = nullptr;
  TwoWire* wire_ = nullptr;
  uint8_t addr_ = 0;
  bool found_ = false;
  bool walking_ = false;
  uint32_t lastDrainMs_ = 0;
  uint32_t startMs_ = 0;  // when the accelerometer started, for its real rate (stepMs)
  uint32_t samples_ = 0;
  bool overflowed_ = false;
  luna::StepDetector detector_;
  bool keepWithoutBeat_ = false;
  luna::StepDetector withoutBeat_;
  bool shaking_ = false;    // the samples go to shake_, not the steps
  bool shakeOnly_ = false;  // the sensor was switched on just for the shakes
  luna::ShakeDetector shake_;
  MotionRecorder* recorder_ = nullptr;
};
