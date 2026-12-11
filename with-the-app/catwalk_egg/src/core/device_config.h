// device_config.h
// The egg's settings, kept in its flash. The app owns most of them and the backend sends them
// down in every /ingest response; the distance unit and the sound are set on the egg itself, and
// the phone's own unit setting never reaches it. The reminders, which both can change, are in
// care.h.
//
// The pet decides what the egg is (docs/cat-variant-plan.md): a dog counts walks started with
// BOOT and switches itself off when idle; a cat counts a person's steps all day towards a daily
// goal. A new egg doesn't know yet: the app tells it when it pairs (luna-commit) and at every sync.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "distance.h"

namespace luna {

enum class Pet : uint8_t { Unset, Dog, Cat };

// "dog", "cat", or "unset".
const char* petText(Pet p);
// "dog" or "cat" as the backend and the app send them; false for anything else.
bool petFromText(const char* text, Pet& out);
// What the egg calls its pet until the app names it: Luna, Waymond, and no name for an egg that
// doesn't know its pet yet.
const char* defaultPetName(Pet p);

struct DeviceConfig {
  static constexpr size_t kTzMax = 48;
  static constexpr size_t kTzPosixMax = 64;  // the contract's 63 characters
  static constexpr size_t kPetNameMax = 41;  // 40 bytes, as the app allows; the info screen shows 10
  static constexpr uint8_t kMinWalkEveryH = 1, kMaxWalkEveryH = 72;
  static constexpr uint32_t kMinStepGoal = 1000, kMaxStepGoal = 50000;

  // An egg with nothing in flash starts as Pet::Unset (App::begin); these are the dog's defaults,
  // as every egg had them before there were cats.
  Pet pet = Pet::Dog;

  float strideM = kDefaultStrideM;
  char tz[kTzMax] = "America/Chicago";  // IANA name, as the app stores it
  // The backend's POSIX rule for tz; "" = none sent, use the table below.
  char tzPosix[kTzPosixMax] = "";
  char petName[kPetNameMax] = "Luna";
  uint8_t walkEveryH = 8;  // hours between walks, for the pet's mood (mood.h)
  bool miles = true;  // set on the egg: MI or KM on its screens
  bool sound = true;  // set on the egg: SOUND on MENU, off mutes every beep and ring
  uint32_t stepGoal = 10000;  // a cat's steps a day
  // The local hour the backend may nudge about a hungry cat; the egg syncs just before it.
  uint8_t nudgeHour = 18;  // 6 PM (Bryan, 10 December 2026; was 7 PM)
  // When the egg was last paired, in UTC seconds, as the backend's devices.paired_at: on that local
  // day a cat starts content and is never behind or asleep (catFeelingFor). 0 = never; kPairedBeforeClock = paired
  // while the clock wasn't set yet. The sync just after pairing puts in the time it got from the
  // network, which also puts right a clock that was a little off.
  static constexpr uint32_t kPairedBeforeClock = 1;
  uint32_t pairedAtS = 0;
};

// Changes the pet. A name that is still the old pet's default (or none) becomes the new one's.
void setPet(DeviceConfig& c, Pet p);

// The egg has no time zone database, so it maps the IANA names people will actually pick to the
// POSIX rule strings newlib understands. Unknown names return nullptr.
const char* posixTzFor(const char* iana);
// The rule the clock uses: the backend's, else the table's, else UTC.
const char* timezoneRule(const DeviceConfig& c);
// 1 to 63 printable ASCII characters.
bool tzPosixIsValid(const char* rule);

// A pet's name from the app, cut to fit petName without splitting a UTF-8 character. "" when the
// name is empty or only spaces, so the caller can use its default.
void fitPetName(const char* in, char out[DeviceConfig::kPetNameMax]);

}  // namespace luna
