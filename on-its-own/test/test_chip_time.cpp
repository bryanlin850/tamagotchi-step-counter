// Reads of the clock chip's time registers: what counts as a time, and what happens when a read
// goes wrong (core/chip_time).
#include <string.h>

#include <deque>

#include "../catwalk_egg/src/core/chip_time.h"
#include "../catwalk_egg/src/core/civil_time.h"
#include "check.h"

using namespace luna;

namespace {

// 2026-10-29 16:24:56, a Thursday, as the chip keeps it.
constexpr uint8_t kOct29[kChipTimeRegs] = {0x56, 0x24, 0x16, 0x29, 0x04, 0x10, 0x26};
const uint32_t kOct29Epoch = epochFromCivil({2026, 10, 29, 16, 24, 56});

struct Read {
  bool busOk;
  uint8_t regs[kChipTimeRegs];
};

// The chip, read after read: each answer once, then a bus that fails.
struct FakeChip {
  std::deque<Read> answers;
  int reads = 0;
  bool operator()(uint8_t* regs) {
    reads++;
    if (answers.empty()) return false;
    Read r = answers.front();
    answers.pop_front();
    memcpy(regs, r.regs, kChipTimeRegs);
    return r.busOk;
  }
};

Read good() {
  Read r{true, {}};
  memcpy(r.regs, kOct29, kChipTimeRegs);
  return r;
}

Read with(size_t reg, uint8_t value) {
  Read r = good();
  r.regs[reg] = value;
  return r;
}

}  // namespace

TEST(the_chip_s_registers_decode_to_the_time_they_hold) {
  uint32_t e = 0;
  CHECK(decodeChipTime(kOct29, e));
  CHECK_EQ(e, kOct29Epoch);
  Read stopped = with(0, 0x80 | 0x56);  // the oscillator-stop flag doesn't change the time
  CHECK(decodeChipTime(stopped.regs, e));
  CHECK_EQ(e, kOct29Epoch);
  const uint8_t reset[kChipTimeRegs] = {0x00, 0x00, 0x00, 0x01, 0x06, 0x01, 0x00};  // 2000-01-01, the chip's reset value
  CHECK(decodeChipTime(reset, e));
  CHECK_EQ(e, 946684800u);
}

TEST(registers_that_are_not_a_real_date_and_time_are_refused) {
  uint32_t e = 0;
  CHECK(!decodeChipTime(with(0, 0x5A).regs, e));  // not BCD
  CHECK(!decodeChipTime(with(1, 0x60).regs, e));  // minute 60
  CHECK(!decodeChipTime(with(2, 0x24).regs, e));  // hour 24
  CHECK(!decodeChipTime(with(3, 0x00).regs, e));  // day 0
  CHECK(!decodeChipTime(with(5, 0x00).regs, e));  // month 0
  CHECK(!decodeChipTime(with(5, 0x13).regs, e));  // month 13
  Read feb30 = with(5, 0x02);
  feb30.regs[3] = 0x30;
  CHECK(!decodeChipTime(feb30.regs, e));
  Read sep31 = with(5, 0x09);
  sep31.regs[3] = 0x31;
  CHECK(!decodeChipTime(sep31.regs, e));
}

TEST(a_bad_read_is_tried_again_and_a_good_one_wins) {
  ChipTime t;
  FakeChip chip;
  chip.answers = {Read{false, {}}, with(5, 0x1F), good()};  // the bus fails, then garbage, then the time
  int failed = -1;
  CHECK_EQ(t.now(chip, 5000, failed), kOct29Epoch);
  CHECK_EQ(failed, 2);
  CHECK_EQ(chip.reads, 3);

  chip.answers = {good()};
  CHECK_EQ(t.now(chip, 6000, failed), kOct29Epoch);
  CHECK_EQ(failed, 0);
}

TEST(when_the_chip_never_answers_straight_the_time_goes_on_from_the_last_good_read) {
  ChipTime t;
  FakeChip chip;
  chip.answers = {good()};
  int failed = -1;
  t.now(chip, 10000, failed);

  CHECK_EQ(t.now(chip, 12500, failed), kOct29Epoch + 2);  // three failed reads, 2.5 s later
  CHECK_EQ(failed, ChipTime::kTries);
  CHECK_EQ(chip.reads, 1 + ChipTime::kTries);

  t.set(kOct29Epoch + 3600, 20000);  // a sync set the clock
  CHECK_EQ(t.now(chip, 80000, failed), kOct29Epoch + 3660);
}

TEST(a_chip_that_never_answered_gives_a_time_that_is_never_valid) {
  ChipTime t;
  FakeChip chip;
  int failed = -1;
  CHECK(t.now(chip, 30000, failed) < kEarliestValidEpoch);
  CHECK_EQ(failed, ChipTime::kTries);
}
