#include "chip_time.h"

#include "civil_time.h"

namespace luna {

bool decodeChipTime(const uint8_t* regs, uint32_t& epoch) {
  // Masks drop the oscillator-stop flag and the unused bits; regs[4], the weekday, isn't used.
  constexpr uint8_t kMasks[kChipTimeRegs] = {0x7F, 0x7F, 0x3F, 0x3F, 0x07, 0x1F, 0xFF};
  unsigned v[kChipTimeRegs];
  for (size_t i = 0; i < kChipTimeRegs; i++) {
    const uint8_t b = regs[i] & kMasks[i];
    if ((b >> 4) > 9 || (b & 0x0F) > 9) return false;
    v[i] = (b >> 4) * 10u + (b & 0x0Fu);
  }
  const CivilTime t{2000 + static_cast<int>(v[6]), v[5], v[3], v[2], v[1], v[0]};
  if (t.month < 1 || t.month > 12 || t.day < 1 || t.day > 31 || t.hour > 23 || t.minute > 59 || t.second > 59) return false;
  epoch = epochFromCivil(t);
  return civilFromEpoch(epoch).day == t.day;  // 2026-02-30 comes back as March 2
}

}  // namespace luna
