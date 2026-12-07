#include "rtc_clock.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "../core/civil_time.h"
#include "i2c_bus.h"

namespace {

constexpr int kBeginTries = 3;  // the chip has been seen to miss the first try after a reset
constexpr uint32_t kBadLogEveryMs = 60000;
constexpr uint8_t kTimeRegs = 0x04;  // Seconds, then Minutes, Hours, Days, Weekdays, Months, Years

}  // namespace

bool RtcClock::begin(TwoWire& wire, int sda, int scl) {
  BusLock bus;
  const uint32_t kept = static_cast<uint32_t>(time(nullptr));  // from before a restart, else near 0
  for (tries_ = 1;; tries_++) {
    found_ = rtc_.begin(wire, sda, scl);
    if (found_ || tries_ == kBeginTries) break;
    delay(10);
  }
  if (found_ && rtc_.isClockIntegrityGuaranteed() && nowUtc() >= luna::kEarliestValidEpoch) {
    lostTime_ = false;
    setSystemTime(nowUtc());
  } else if (kept >= luna::kEarliestValidEpoch) {
    keptTime_ = true;
    setUtc(kept);
  } else {
    lostTime_ = true;
    if (found_) setSystemTime(nowUtc());
  }
  return found_;
}

uint32_t RtcClock::nowUtc() {
  if (!found_) return static_cast<uint32_t>(time(nullptr));  // counts from 1970 at boot: never valid
  // SensorLib's getDateTime() decodes its buffer whether or not the read worked: read straight.
  auto read = [this](uint8_t* regs) {
    BusLock bus;
    return rtc_.readRegBuff(kTimeRegs, regs, luna::kChipTimeRegs) == 0;
  };
  int failed = 0;
  const uint32_t epoch = chipTime_.now(read, millis(), failed);
  if (failed) {
    badReads_ += failed;
    if (badReads_ == static_cast<uint32_t>(failed) || millis() - badLoggedMs_ >= kBadLogEveryMs) {
      badLoggedMs_ = millis();
      Serial.printf("[clock] %d chip read(s) failed%s, %lu since boot\n", failed,
                    failed == luna::ChipTime::kTries ? ", going on from the last good one" : "",
                    static_cast<unsigned long>(badReads_));
    }
  }
  return epoch;
}

bool RtcClock::valid() { return !lostTime_ && nowUtc() >= luna::kEarliestValidEpoch; }

// Without the chip the ESP32's own clock carries the time until the egg is switched off.
void RtcClock::setUtc(uint32_t epoch) {
  if (found_) {
    luna::CivilTime c = luna::civilFromEpoch(epoch);
    BusLock bus;
    rtc_.setDateTime(RTC_DateTime(c.year, c.month, c.day, c.hour, c.minute, c.second));  // also clears the stop flag
  }
  chipTime_.set(epoch, millis());
  lostTime_ = false;
  setSystemTime(epoch);
}

void RtcClock::setTimezone(const char* posixTz) {
  setenv("TZ", posixTz, 1);
  tzset();
}

int32_t RtcClock::utcOffsetS(uint32_t epoch) {
  time_t t = epoch;
  struct tm lt;
  localtime_r(&t, &lt);
  luna::CivilTime local{lt.tm_year + 1900, static_cast<unsigned>(lt.tm_mon + 1), static_cast<unsigned>(lt.tm_mday),
                        static_cast<unsigned>(lt.tm_hour), static_cast<unsigned>(lt.tm_min),
                        static_cast<unsigned>(lt.tm_sec)};
  return static_cast<int32_t>(static_cast<int64_t>(luna::epochFromCivil(local)) - epoch);
}

void RtcClock::setSystemTime(uint32_t epoch) {
  struct timeval tv = {static_cast<time_t>(epoch), 0};
  settimeofday(&tv, nullptr);
}
