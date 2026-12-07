#include "device_config.h"

#include <string.h>

namespace luna {

namespace {

struct Zone {
  const char* iana;
  const char* posix;
};

// Add a row when a friend moves. Rules from the tz database's POSIX footers.
constexpr Zone kZones[] = {
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Denver", "MST7MDT,M3.2.0,M11.1.0"},
    {"America/Phoenix", "MST7"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"Pacific/Honolulu", "HST10"},
    {"America/Toronto", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Asia/Tokyo", "JST-9"},
    {"Asia/Taipei", "CST-8"},
    {"Asia/Shanghai", "CST-8"},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"UTC", "UTC0"},
    {"Etc/UTC", "UTC0"},
};

}  // namespace

const char* petText(Pet p) {
  switch (p) {
    case Pet::Dog: return "dog";
    case Pet::Cat: return "cat";
    case Pet::Unset: break;
  }
  return "unset";
}

bool petFromText(const char* text, Pet& out) {
  if (!text) return false;
  if (strcmp(text, "dog") == 0) out = Pet::Dog;
  else if (strcmp(text, "cat") == 0) out = Pet::Cat;
  else return false;
  return true;
}

const char* defaultPetName(Pet p) {
  switch (p) {
    case Pet::Dog: return "Luna";
    case Pet::Cat: return "Waymond";
    case Pet::Unset: break;
  }
  return "";
}

void setPet(DeviceConfig& c, Pet p) {
  if (!c.petName[0] || strcmp(c.petName, defaultPetName(c.pet)) == 0) {
    strncpy(c.petName, defaultPetName(p), sizeof(c.petName) - 1);
    c.petName[sizeof(c.petName) - 1] = '\0';
  }
  c.pet = p;
}

const char* posixTzFor(const char* iana) {
  if (!iana) return nullptr;
  for (const Zone& z : kZones)
    if (strcmp(z.iana, iana) == 0) return z.posix;
  return nullptr;
}

const char* timezoneRule(const DeviceConfig& c) {
  if (c.tzPosix[0]) return c.tzPosix;
  const char* posix = posixTzFor(c.tz);
  return posix ? posix : "UTC0";
}

bool tzPosixIsValid(const char* rule) {
  if (!rule) return false;
  size_t n = strlen(rule);
  if (n == 0 || n >= DeviceConfig::kTzPosixMax) return false;
  for (size_t i = 0; i < n; i++)
    if (rule[i] < 0x21 || rule[i] > 0x7e) return false;
  return true;
}

void fitPetName(const char* in, char out[DeviceConfig::kPetNameMax]) {
  out[0] = '\0';
  if (!in) return;
  size_t n = strlen(in);
  if (n >= DeviceConfig::kPetNameMax) {
    n = DeviceConfig::kPetNameMax - 1;
    while (n > 0 && (static_cast<unsigned char>(in[n]) & 0xC0) == 0x80) n--;  // back to a character's start
  }
  size_t used = 0;  // trailing spaces go too
  for (size_t i = 0; i < n; i++)
    if (in[i] != ' ') used = i + 1;
  memcpy(out, in, used);
  out[used] = '\0';
}

}  // namespace luna
