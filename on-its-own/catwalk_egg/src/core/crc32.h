// crc32.h
// The CRC-32 (IEEE) every record the egg keeps in flash ends with, so a torn or changed one is
// never read back as data.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

}  // namespace luna
