// credentials.h
// The egg's upload token, and a shortcut for development: secrets.h can still carry Wi-Fi
// networks and a token. They go into the egg's flash on the first boot after a flash that changed
// them, and never again, so a network removed later stays removed; the token only goes in when the
// egg has none.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "networks.h"

namespace luna {

constexpr size_t kTokenMax = 65;  // 64 hex digits, as provision_device issues them, plus the terminator
bool tokenIsValid(const char* token);

struct SeedNetwork {
  const char* ssid;
  const char* pass;
};

struct BuildSeed {
  const SeedNetwork* networks = nullptr;
  size_t networkCount = 0;
  const char* token = nullptr;  // nullptr or not valid = keep the egg's own
};

// A fingerprint of what the build carries; 0 when it carries nothing.
uint32_t seedMark(const BuildSeed& seed);

// What a seed did, for the boot log.
struct SeedResult {
  size_t networks = 0;  // added, or given the build's password
  size_t skipped = 0;   // not valid, or no room left
  bool tokenTaken = false;
  bool tokenKept = false;  // the egg has a token of its own, so the build's was ignored
  bool changed() const { return networks || tokenTaken; }
};

// Adds the build's networks (a name already saved gets the build's password) and takes its token
// if it is valid and the egg has none. A token the egg already has, from pairing or an earlier
// build, is never replaced: a development build flashed onto a paired egg can't unpair it.
SeedResult applySeed(const BuildSeed& seed, NetworkList& nets, char token[kTokenMax]);

}  // namespace luna
