// rtc_clock.h
// Time from the PCF85063 clock chip, which keeps running on its backup cell while the board is
// off. Also keeps the ESP32's own clock and TZ in step so localtime() works.
//
// The ESP32's own clock runs on through any restart that doesn't cut the power, such as PWR
// switching the egg back on while it is plugged in. When the chip can't be read at boot, or says
// it lost the time, a time the ESP32 kept is used instead (and written back to the chip).
//
// Every read of the chip is checked (core/chip_time): a bad read never reaches the app as the time.
#pragma once

#include <RtcDrv.hpp>
#include <Wire.h>

#include "../core/chip_time.h"
#include "../core/hal.h"

class RtcClock : public luna::Clock {
 public:
  bool begin(TwoWire& wire, int sda, int scl);
  bool found() const { return found_; }
  bool keptTime() const { return keptTime_; }  // the time came through a restart, not from the chip
  int tries() const { return tries_; }         // how many tries begin() took to find the chip

  uint32_t nowUtc() override;
  bool valid() override;
  void setUtc(uint32_t epoch) override;
  void setTimezone(const char* posixTz) override;
  int32_t utcOffsetS(uint32_t epoch) override;

 private:
  void setSystemTime(uint32_t epoch);

  SensorPCF85063 rtc_;
  bool found_ = false;
  bool lostTime_ = true;  // neither the chip nor a restart had the time at boot, and nothing has set it since
  bool keptTime_ = false;
  int tries_ = 0;
  luna::ChipTime chipTime_;
  uint32_t badReads_ = 0;  // since boot, for the log
  uint32_t badLoggedMs_ = 0;
};
