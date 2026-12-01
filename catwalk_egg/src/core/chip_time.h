// chip_time.h
// The time from the PCF85063's registers, checked. A read that fails on the bus, or brings back
// anything but a real date and time, is tried again; if the chip still doesn't answer straight,
// the time goes on from its last good reading. RtcClock does the reading (src/hw/rtc_clock).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

// Seconds, Minutes, Hours, Days, Weekdays, Months and Years: registers 0x04 to 0x0A, in BCD.
constexpr size_t kChipTimeRegs = 7;

// The time the registers hold; false when they aren't BCD or don't make a real date and time.
// The oscillator-stop flag and the weekday don't count.
bool decodeChipTime(const uint8_t* regs, uint32_t& epoch);

class ChipTime {
 public:
  static constexpr int kTries = 3;

  // The chip's time, from `read(regs)`, which fills the registers and says whether the bus read
  // worked. `failed` is how many tries went wrong.
  template <typename Read>
  uint32_t now(Read&& read, uint32_t nowMs, int& failed) {
    uint8_t regs[kChipTimeRegs];
    for (failed = 0; failed < kTries; failed++) {
      uint32_t epoch;
      if (read(regs) && decodeChipTime(regs, epoch)) {
        set(epoch, nowMs);
        return epoch;
      }
    }
    // Near 1970, so never valid, when nothing good has been read or set since boot.
    return lastGood_ + (nowMs - lastGoodMs_) / 1000;
  }

  // A time read or written just now, to go on from.
  void set(uint32_t epoch, uint32_t nowMs) {
    lastGood_ = epoch;
    lastGoodMs_ = nowMs;
  }

 private:
  uint32_t lastGood_ = 0;
  uint32_t lastGoodMs_ = 0;
};

}  // namespace luna
