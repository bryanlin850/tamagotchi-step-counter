#include "walk.h"

#include <stdio.h>
#include <string.h>

namespace luna {

bool deviceIdIsValid(const char* id) {
  if (!id) return false;
  size_t n = strlen(id);
  if (n < 3 || n > 40) return false;
  for (size_t i = 0; i < n; i++) {
    char c = id[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && i > 0);
    if (!ok) return false;
  }
  return true;
}

void makeDeviceId(const char* prefix, const uint8_t mac[6], char out[kDeviceIdMax]) {
  snprintf(out, kDeviceIdMax, "%s-%02x%02x", prefix, mac[4], mac[5]);
}

void makeFullDeviceId(const char* prefix, const uint8_t wifiMac[6], char out[kDeviceIdMax]) {
  snprintf(out, kDeviceIdMax, "%s-%02x%02x%02x%02x%02x%02x", prefix, wifiMac[0], wifiMac[1], wifiMac[2], wifiMac[3],
           wifiMac[4], wifiMac[5]);
}

void firstDeviceId(const char* prefix, const uint8_t chipMac[6], const uint8_t wifiMac[6], bool usedBefore,
                   char out[kDeviceIdMax]) {
  if (usedBefore) makeDeviceId(prefix, chipMac, out);
  else makeFullDeviceId(prefix, wifiMac, out);
}

void formatWalkId(const char* deviceId, uint32_t startEpoch, char out[kWalkIdMax]) {
  snprintf(out, kWalkIdMax, "%s-%lu", deviceId, static_cast<unsigned long>(startEpoch));
}

}  // namespace luna
