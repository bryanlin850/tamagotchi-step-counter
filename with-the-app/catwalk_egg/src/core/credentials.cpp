#include "credentials.h"

#include <string.h>

namespace luna {

namespace {

uint32_t fnv1a(uint32_t h, const char* s) {
  for (; s && *s; s++) {
    h ^= static_cast<uint8_t>(*s);
    h *= 16777619u;
  }
  h ^= 0xff;  // a separator, so "ab" + "c" and "a" + "bc" differ
  return h * 16777619u;
}

}  // namespace

bool tokenIsValid(const char* token) {
  if (!token || strlen(token) != kTokenMax - 1) return false;
  for (const char* p = token; *p; p++)
    if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))) return false;
  return true;
}

uint32_t seedMark(const BuildSeed& seed) {
  bool token = tokenIsValid(seed.token);
  if (seed.networkCount == 0 && !token) return 0;
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < seed.networkCount; i++) h = fnv1a(fnv1a(h, seed.networks[i].ssid), seed.networks[i].pass);
  h = fnv1a(h, token ? seed.token : "");
  return h ? h : 1;
}

SeedResult applySeed(const BuildSeed& seed, NetworkList& nets, char token[kTokenMax]) {
  SeedResult r;
  for (size_t i = 0; i < seed.networkCount; i++) {
    const SeedNetwork& s = seed.networks[i];
    int at = nets.find(s.ssid);
    if (at >= 0 && strcmp(nets[at].pass, s.pass) == 0) continue;
    if (nets.add(s.ssid, s.pass)) r.networks++;
    else r.skipped++;
  }
  if (tokenIsValid(seed.token) && strcmp(token, seed.token) != 0) {
    if (token[0]) {
      r.tokenKept = true;
    } else {
      memcpy(token, seed.token, kTokenMax);
      r.tokenTaken = true;
    }
  }
  return r;
}

}  // namespace luna
