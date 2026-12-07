#include "imu_steps.h"

#include <Arduino.h>

#include "i2c_bus.h"

namespace {

// QMI8658A registers and commands, from its datasheet (Rev A, 2022).
constexpr uint8_t kWhoAmI = 0x00, kCtrl1 = 0x02, kCtrl2 = 0x03, kCtrl7 = 0x08, kCtrl8 = 0x09, kCtrl9 = 0x0A;
constexpr uint8_t kFifoWatermark = 0x13, kFifoCtrl = 0x14, kFifoCount = 0x15, kFifoData = 0x17;  // status is 0x16
constexpr uint8_t kStatusInt = 0x2D, kResetDone = 0x4D, kReset = 0x60;
constexpr uint8_t kCmdAck = 0x00, kCmdResetFifo = 0x04, kCmdReadFifo = 0x05;
constexpr uint8_t kChipId = 0x05;

constexpr uint8_t kAccel4g31Hz = 0x18;     // CTRL2: +-4 g, 31.25 Hz, accelerometer only
constexpr uint8_t kFifoStream128 = 0x0E;   // FIFO_CTRL: 128 samples, stream mode (oldest dropped)
constexpr uint16_t kFifoBytes = 128 * 6;   // never read more than the FIFO can hold
constexpr float kMgPerLsb = 1000.0f / 8192.0f;
constexpr uint8_t kChunk = 126;            // 21 samples: whole samples within Wire's 128-byte buffer
constexpr uint32_t kRateAfterMs = 10000;    // the IMU's own rate is measured from this far into a walk
constexpr uint32_t kDrainEveryMs = 500;    // at most this often, from the loop or the task
constexpr uint32_t kTaskEveryMs = 1000;    // the task's beat: a quarter of what the FIFO holds

class Lock {
 public:
  explicit Lock(SemaphoreHandle_t m) : m_(m) { xSemaphoreTake(m_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(m_); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  SemaphoreHandle_t m_;
};

}  // namespace

bool ImuSteps::begin(TwoWire& wire) {
  wire_ = &wire;
  lock_ = xSemaphoreCreateMutex();
  if (!lock_) return false;
  for (uint8_t a : {0x6B, 0x6A}) {  // SA0 high on this board; the other address just in case
    addr_ = a;
    if (read(kWhoAmI) == kChipId) {
      found_ = true;
      break;
    }
  }
  if (!found_) return false;
  write(kReset, 0xB0);
  delay(20);  // at most 15 ms
  if (read(kResetDone) != 0x80) Serial.println("QMI8658: soft reset not confirmed");
  found_ = write(kCtrl1, 0x40)     // register auto-increment, little-endian, oscillator on
           && write(kCtrl7, 0x00)  // sensors off between walks
           && write(kCtrl8, 0x80);  // CTRL9 commands handshake on STATUSINT.bit7
  // Core 1 with the loop, one step above it: a drain takes a few milliseconds of a TLS handshake.
  if (found_ && xTaskCreatePinnedToCore(taskMain, "imu", 4096, this, 2, &task_, 1) != pdPASS) task_ = nullptr;
  return found_;
}

void ImuSteps::taskMain(void* self) {
  ImuSteps* imu = static_cast<ImuSteps*>(self);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kTaskEveryMs));
    imu->service();
  }
}

void ImuSteps::startWalk() { start(luna::StepDetector::kEntrySteps, false); }

// A person all day: a longer run, and only steps that keep a walking beat, so a drive adds nothing.
void ImuSteps::startAllDay() { start(luna::StepDetector::kPersonEntrySteps, true); }

void ImuSteps::start(uint32_t entrySteps, bool needsRhythm) {
  if (!lock_) return;
  Lock l(lock_);
  detector_.setEntrySteps(entrySteps);
  detector_.setNeedsRhythm(needsRhythm);
  detector_.reset();
  withoutBeat_.setEntrySteps(entrySteps);
  withoutBeat_.setNeedsRhythm(false);
  withoutBeat_.reset();
  samples_ = 0;
  overflowed_ = false;
  shaking_ = shakeOnly_ = false;
  sensorOn();
}

void ImuSteps::sensorOn() {
  if (!found_) return;
  write(kCtrl7, 0x00);
  write(kCtrl2, kAccel4g31Hz);
  write(kFifoWatermark, 0);
  write(kFifoCtrl, kFifoStream128);
  command(kCmdResetFifo);
  write(kCtrl7, 0x01);  // accelerometer on: samples start filling the FIFO
  walking_ = true;
  lastDrainMs_ = startMs_ = millis();
}

void ImuSteps::sensorOff() {
  walking_ = false;
  if (!found_) return;
  write(kCtrl7, 0x00);
  write(kFifoCtrl, 0x00);
}

// FEED. A cat's steps so far go to the step detector first; from here on the samples are shakes.
void ImuSteps::startShakes() {
  if (!lock_) return;
  Lock l(lock_);
  drain();
  shake_.reset();
  shaking_ = true;
  shakeOnly_ = !walking_;
  if (shakeOnly_) sensorOn();
}

uint32_t ImuSteps::shakes() {
  if (!lock_) return 0;
  Lock l(lock_);
  drain();
  return shaking_ ? shake_.jolts() : 0;
}

void ImuSteps::stopShakes() {
  if (!lock_) return;
  Lock l(lock_);
  drain();  // the last shakes stay out of the steps
  if (!shaking_) return;
  shaking_ = false;
  if (shakeOnly_) sensorOff();
  shakeOnly_ = false;
}

uint32_t ImuSteps::steps() {
  if (!lock_) return 0;
  Lock l(lock_);
  drain();
  return detector_.steps();
}

// The IMU keeps its own time, a little off the processor's: 30.5 samples a second, not 31.25, on
// dogtama-4b8c. Once a walk has gone on a while its real rate is known, and the pace is in real ms.
// Call steps() first: this takes no samples from the FIFO.
uint32_t ImuSteps::stepMs() {
  if (!lock_) return 0;
  Lock l(lock_);
  float gap = detector_.stepGapSamples();
  if (gap <= 0) return 0;
  float hz = kSampleHz;
  uint32_t ms = lastDrainMs_ - startMs_;  // the samples drained by then are all there were
  if (ms >= kRateAfterMs && samples_ > 0) hz = samples_ * 1000.0f / ms;
  return static_cast<uint32_t>(gap * 1000.0f / hz + 0.5f);
}

uint32_t ImuSteps::stepsWithoutBeat() {
  if (!keepWithoutBeat_) return steps();
  if (!lock_) return 0;
  Lock l(lock_);
  drain();
  return withoutBeat_.steps();
}

void ImuSteps::startRecording(uint32_t number, uint32_t startUtc) {
  if (!recorder_) return;
  if (lock_) {
    Lock l(lock_);
    drain();  // what came before the drive stays out of it
  }
  recorder_->start(number, startUtc);
}

uint32_t ImuSteps::recordedSamples() {
  if (recorder_) recorder_->flush();
  return recorder_ ? recorder_->samples() : 0;
}

uint32_t ImuSteps::stopRecording() {
  if (!recorder_) return 0;
  if (lock_) {
    Lock l(lock_);
    drain();  // the drive's last samples
  }
  return recorder_->stop();
}

void ImuSteps::stopWalk() {
  if (!lock_) return;
  Lock l(lock_);
  drain();
  if (walking_) {
    Serial.printf("IMU: %lu samples, %lu steps%s\n", static_cast<unsigned long>(samples_),
                  static_cast<unsigned long>(detector_.steps()), overflowed_ ? ", FIFO OVERFLOWED (samples lost)" : "");
  }
  shaking_ = shakeOnly_ = false;
  sensorOff();
}

void ImuSteps::service() {
  if (!lock_) return;
  Lock l(lock_);
  if (walking_ && millis() - lastDrainMs_ >= kDrainEveryMs) drain();
}

void ImuSteps::drain() {
  if (!found_ || !walking_) return;
  lastDrainMs_ = millis();
  // Count and status in one read, so a sample landing in between cannot skew the count.
  uint8_t cs[2];
  {
    BusLock bus;
    wire_->beginTransmission(addr_);
    wire_->write(kFifoCount);
    if (wire_->endTransmission(false) != 0 || wire_->requestFrom(addr_, static_cast<uint8_t>(2)) != 2) return;
    cs[0] = wire_->read();  // FIFO_SMPL_CNT
    cs[1] = wire_->read();  // FIFO_STATUS
  }
  if (cs[1] & 0x20) overflowed_ = true;
  uint16_t bytes = 2 * (((cs[1] & 0x03) << 8) | cs[0]);  // the count is in 2-byte words
  if (bytes > kFifoBytes) bytes = kFifoBytes;
  bytes -= bytes % 6;
  if (bytes == 0) return;

  uint8_t buf[kChunk];
  if (!command(kCmdReadFifo)) bytes = 0;  // still leave read mode below, in case it was entered
  while (bytes > 0) {
    uint8_t n = bytes > kChunk ? kChunk : bytes;
    {
      BusLock bus;
      wire_->beginTransmission(addr_);
      wire_->write(kFifoData);
      if (wire_->endTransmission(false) != 0 || wire_->requestFrom(addr_, n) != n) break;
      for (uint8_t i = 0; i < n; i++) buf[i] = wire_->read();
    }
    for (uint8_t i = 0; i < n; i += 6) {
      int16_t x = static_cast<int16_t>(buf[i] | buf[i + 1] << 8);
      int16_t y = static_cast<int16_t>(buf[i + 2] | buf[i + 3] << 8);
      int16_t z = static_cast<int16_t>(buf[i + 4] | buf[i + 5] << 8);
      if (shaking_) {
        shake_.add(x * kMgPerLsb, y * kMgPerLsb, z * kMgPerLsb);
      } else {
        detector_.add(x * kMgPerLsb, y * kMgPerLsb, z * kMgPerLsb);
        if (keepWithoutBeat_) withoutBeat_.add(x * kMgPerLsb, y * kMgPerLsb, z * kMgPerLsb);
      }
      samples_++;
    }
    if (recorder_) recorder_->push(buf, n);  // as the FIFO gave them
    bytes -= n;
  }
  write(kFifoCtrl, kFifoStream128);  // leave read mode, or the FIFO stops filling
}

bool ImuSteps::write(uint8_t reg, uint8_t value) {
  BusLock bus;
  wire_->beginTransmission(addr_);
  wire_->write(reg);
  wire_->write(value);
  return wire_->endTransmission() == 0;
}

uint8_t ImuSteps::read(uint8_t reg) {
  BusLock bus;
  wire_->beginTransmission(addr_);
  wire_->write(reg);
  if (wire_->endTransmission(false) != 0 || wire_->requestFrom(addr_, static_cast<uint8_t>(1)) != 1) return 0xFF;
  return wire_->read();
}

// The CTRL9 protocol: write the command, wait for CmdDone, acknowledge, wait for it to clear.
bool ImuSteps::command(uint8_t cmd) {
  if (!write(kCtrl9, cmd)) return false;
  uint32_t t0 = millis();
  while (!(read(kStatusInt) & 0x80)) {
    if (millis() - t0 > 50) return false;
    delay(1);
  }
  write(kCtrl9, kCmdAck);
  t0 = millis();
  while (read(kStatusInt) & 0x80) {
    if (millis() - t0 > 50) return false;
    delay(1);
  }
  return true;
}
