// pairing.h
// Setup mode, the parts that need no radio (docs/v1-sync-contract.md, section 1). The phone talks
// to the egg over Bluetooth with ESP-IDF unified provisioning: it proves it can see the egg's
// screen with the pairing code (the SRP6a password of security 2, so a fake egg can't guess it
// offline), asks luna-info for the egg's id and the hash of a fresh upload token, gives it a
// 2.4 GHz network, pairs it with the backend over its own internet, and sends luna-commit. Only
// then does the egg keep the token and the network.
//
// Here: the pairing code, the token and its hash, the two custom endpoints' answers, and
// SetupSession, which follows the steps and the deadlines. src/hw/ble_setup runs the radio.
//
// luna-commit may carry the pet the app chose, {"v":1,"pet":"cat"}, so the egg becomes it at once;
// the egg lists the luna-pet capability so the app knows it will (docs/v1-sync-contract.md,
// section 7). Every egg advertises as EGG-xxxx: "Luna" is the dog's name, and a cat egg's
// pairing must not show it.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "credentials.h"
#include "device_config.h"
#include "networks.h"

namespace luna {

// No 0/O, 1/I/L: the code is read off a small screen and typed into a phone.
constexpr char kCodeAlphabet[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
constexpr size_t kCodeLen = 6;
constexpr size_t kCodeMax = kCodeLen + 1;
constexpr size_t kRadioNameMax = 16;  // "EGG-3588" and room to spare
constexpr char kSrpUser[] = "wifiprov";  // security 2's username, ESPProvision's default
constexpr size_t kMacTextMax = 13;    // 12 lowercase hex digits

// A pairing code from random bytes. Each byte under 248 (8 x 31) picks a character, so each one is
// equally likely; the others are skipped. False when the bytes ran out first.
bool codeFromBytes(const uint8_t* bytes, size_t n, char out[kCodeMax]);
// The upload token: 32 random bytes as 64 lowercase hex digits, as provision_device made them.
constexpr size_t kTokenBytes = 32;
void tokenFromBytes(const uint8_t bytes[kTokenBytes], char out[kTokenMax]);
// The SHA-256 of the token's 64 characters, as 64 lowercase hex digits: what luna-info shows.
void tokenHash(const char* token, char out[kTokenMax]);
// "EGG-" and the last four characters of the device id: the name the phone lists.
void radioName(const char* deviceId, char out[kRadioNameMax]);
void macText(const uint8_t mac[6], char out[kMacTextMax]);

// luna-info's answer: {"v":1,"device_id":...,"mac":...,"firmware":...,"token_hash":...,"units":"mi"}.
// With `join`, why the last join failed, as "join": the provisioning messages only tell the phone a
// wrong password from a missing network, and the egg knows more (SetupSession::joinFailure). With
// `net`, where the egg stands with the phone's network, as "net" (SetupSession::net): the
// provisioning messages call it joined as soon as it has an address, before the egg has checked that
// the backend answers from there, so the app waits for "online".
std::string infoAnswer(const char* deviceId, const char* mac, const char* firmware, const char* hash, bool miles,
                       const char* join = nullptr, const char* net = nullptr);
// The capabilities the egg lists in proto-ver, for the app.
constexpr const char* kCapabilities[] = {"luna-info", "luna-commit", "luna-pet"};
constexpr size_t kCapabilityCount = sizeof(kCapabilities) / sizeof(kCapabilities[0]);

// luna-commit's answer. `accepted` is true only for {"v":1} after the egg joined the network the
// phone gave it; then the answer is {"ok":true}, and `pet` is the one the request named
// ("dog" or "cat"), or Pet::Unset when it named none. Otherwise {"ok":false,"error":...} with
// "not_joined" or "bad_request" (also for a pet the egg doesn't know).
std::string commitAnswer(const char* request, size_t len, bool joined, bool& accepted, Pet& pet);

// What the radio reports, one piece at a time, in the order it happened.
struct SetupNews {
  enum class Kind : uint8_t {
    None,
    PhoneConnected,  // Bluetooth link up
    PhoneLeft,       // link down
    WrongCode,       // the phone's pairing code didn't match
    CodeOk,          // secure session set up with the right code
    Joining,         // the phone sent a network: ssid and pass
    JoinFailed,      // couldn't join it: notFound, noAnswer, else the password was wrong
    Joined,          // joined it: the egg has an address there (whether it leads anywhere comes next)
    Committed,       // luna-commit, accepted: pet
  };
  Kind kind = Kind::None;
  Pet pet = Pet::Unset;  // Committed: the pet the app chose, Unset when it didn't say
  bool notFound = false;
  // JoinFailed: the router never let the egg in, try after try, and never said why. A router out
  // of the egg's reach does that, and on some WPA3 networks so does a wrong password.
  bool noAnswer = false;
  char ssid[kSsidMax] = "";
  char pass[kPassMax] = "";
};

enum class SetupStep : uint8_t {
  Waiting,     // advertising, the code on screen
  Phone,       // a phone is connected
  Joining,     // trying the network it sent
  Checking,    // on it: asking the backend from there, since a network may lead nowhere
  JoinFailed,  // that didn't work; the phone can send another
  Joined,      // on Wi-Fi and online, waiting for the phone to pair with the backend and commit
  Paired,      // committed: keep the token and the network
};

class SetupSession {
 public:
  // With no phone connected it ends 5 minutes after the last word from one (or from the start).
  // With one connected it waits as long as the owner takes (Bryan, 14 November 2026).
  static constexpr uint32_t kQuietMs = 5 * 60000;
  static constexpr int kMaxWrongCodes = 5;  // then the egg shows a new code

  void begin(uint32_t nowMs);
  // Takes one piece of news. Returns true when what the screen shows changed.
  bool take(const SetupNews& n, uint32_t nowMs);
  // The check of the network just joined (step Checking) is back: online, the egg waits for the
  // commit; if not, the join has failed after all (noInternet). Nothing at any other step.
  void checked(bool online);
  // The time setup mode has left runs only while no phone is connected.
  bool counting() const { return !phone_ && step_ != SetupStep::Paired; }
  uint32_t msLeft(uint32_t nowMs) const;
  bool expired(uint32_t nowMs) const { return counting() && msLeft(nowMs) == 0; }

  SetupStep step() const { return step_; }
  bool wrongCode() const { return wrongCode_; }
  // Phones have tried kMaxWrongCodes wrong codes: someone may be guessing, so start over with a new one.
  bool codeSpent() const { return wrongCodes_ >= kMaxWrongCodes; }
  bool notFound() const { return notFound_; }  // JoinFailed: the network wasn't there
  bool noAnswer() const { return noAnswer_; }  // JoinFailed: the router never let the egg in
  bool noInternet() const { return noInternet_; }  // JoinFailed: joined, but the backend didn't answer from there
  // Why the join failed, for luna-info, while the step is JoinFailed: "wrong_password", "not_found",
  // "no_answer" or "no_internet". Null at every other step.
  const char* joinFailure() const;
  // Where the egg stands with the phone's network, for luna-info: "none" (none sent, or the last
  // one failed), "joining" (trying it, or checking that it leads somewhere) or "online".
  const char* net() const;
  // The network the phone sent, from Joining on ("" before).
  const SavedNetwork& network() const { return network_; }
  // Paired: the pet luna-commit named, Pet::Unset when it named none.
  Pet committedPet() const { return pet_; }
  // Forgets the network's password and the step, as at the end of a session.
  void wipe();

 private:
  SetupStep step_ = SetupStep::Waiting;
  bool wrongCode_ = false, notFound_ = false, noAnswer_ = false, noInternet_ = false;
  bool phone_ = false;  // a phone's Bluetooth link is up
  int wrongCodes_ = 0;
  SavedNetwork network_{};
  Pet pet_ = Pet::Unset;
  uint32_t deadlineMs_ = 0;
};

}  // namespace luna
