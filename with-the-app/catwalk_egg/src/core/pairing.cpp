#include "pairing.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

#include "sha256.h"

namespace luna {

namespace {

constexpr size_t kAlphabetLen = sizeof(kCodeAlphabet) - 1;  // 31
constexpr char kHex[] = "0123456789abcdef";

void hex(const uint8_t* bytes, size_t n, char* out) {
  for (size_t i = 0; i < n; i++) {
    out[2 * i] = kHex[bytes[i] >> 4];
    out[2 * i + 1] = kHex[bytes[i] & 0x0F];
  }
  out[2 * n] = '\0';
}

}  // namespace

bool codeFromBytes(const uint8_t* bytes, size_t n, char out[kCodeMax]) {
  size_t got = 0;
  for (size_t i = 0; i < n && got < kCodeLen; i++)
    if (bytes[i] < 256 / kAlphabetLen * kAlphabetLen) out[got++] = kCodeAlphabet[bytes[i] % kAlphabetLen];
  out[got] = '\0';
  return got == kCodeLen;
}

void tokenFromBytes(const uint8_t bytes[kTokenBytes], char out[kTokenMax]) { hex(bytes, kTokenBytes, out); }

void tokenHash(const char* token, char out[kTokenMax]) {
  uint8_t digest[kSha256Bytes];
  sha256(reinterpret_cast<const uint8_t*>(token), strlen(token), digest);
  hex(digest, sizeof(digest), out);
}

void radioName(const char* deviceId, char out[kRadioNameMax]) {
  size_t n = strlen(deviceId);
  snprintf(out, kRadioNameMax, "EGG-%s", deviceId + (n > 4 ? n - 4 : 0));
}

void macText(const uint8_t mac[6], char out[kMacTextMax]) { hex(mac, 6, out); }

std::string infoAnswer(const char* deviceId, const char* mac, const char* firmware, const char* hash, bool miles,
                       const char* join, const char* net) {
  JsonDocument doc;
  doc["v"] = 1;
  doc["device_id"] = deviceId;
  doc["mac"] = mac;
  doc["firmware"] = firmware;
  doc["token_hash"] = hash;
  doc["units"] = miles ? "mi" : "km";
  if (join) doc["join"] = join;
  if (net) doc["net"] = net;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string commitAnswer(const char* request, size_t len, bool joined, bool& accepted, Pet& pet) {
  accepted = false;
  pet = Pet::Unset;
  JsonDocument doc;
  if (deserializeJson(doc, request, len) != DeserializationError::Ok || !doc.is<JsonObject>() ||
      !doc["v"].is<int>() || doc["v"].as<int>() != 1)
    return R"({"ok":false,"error":"bad_request"})";
  Pet named = Pet::Unset;
  if (!doc["pet"].isNull() && !petFromText(doc["pet"] | static_cast<const char*>(nullptr), named))
    return R"({"ok":false,"error":"bad_request"})";
  if (!joined) return R"({"ok":false,"error":"not_joined"})";
  accepted = true;
  pet = named;
  return R"({"ok":true})";
}

void SetupSession::begin(uint32_t nowMs) {
  wipe();
  deadlineMs_ = nowMs + kQuietMs;
}

bool SetupSession::take(const SetupNews& n, uint32_t nowMs) {
  using Kind = SetupNews::Kind;
  if (n.kind == Kind::None) return false;
  SetupStep was = step_;
  bool wasWrong = wrongCode_, wasPhone = phone_;
  switch (n.kind) {
    case Kind::PhoneConnected:
      phone_ = true;
      if (step_ == SetupStep::Waiting) step_ = SetupStep::Phone;
      break;
    case Kind::PhoneLeft:
      // A phone that leaves before luna-commit starts over, wherever it had got to: the radio ends
      // a join in hand and takes a joined egg off its network again, since the next phone begins
      // with the list of networks, which an egg on one can't give (hw/ble_setup).
      phone_ = false;
      if (step_ != SetupStep::Paired) {
        step_ = SetupStep::Waiting;
        memset(&network_, 0, sizeof(network_));  // the password with it
        notFound_ = noAnswer_ = noInternet_ = false;
      }
      break;
    case Kind::WrongCode:
      wrongCode_ = true;
      wrongCodes_++;
      break;
    case Kind::CodeOk:
      wrongCode_ = false;
      if (step_ == SetupStep::Waiting) step_ = SetupStep::Phone;
      break;
    case Kind::Joining:
      if (step_ == SetupStep::Paired) break;
      memset(&network_, 0, sizeof(network_));
      strncpy(network_.ssid, n.ssid, kSsidMax - 1);
      strncpy(network_.pass, n.pass, kPassMax - 1);
      step_ = SetupStep::Joining;
      notFound_ = noAnswer_ = noInternet_ = false;
      break;
    case Kind::JoinFailed:
      if (step_ != SetupStep::Joining) break;
      step_ = SetupStep::JoinFailed;
      notFound_ = n.notFound;
      noAnswer_ = n.noAnswer;
      break;
    case Kind::Joined:
      // On the network; whether it leads to the backend is checked before the egg calls it joined.
      if (step_ != SetupStep::Joining) break;
      step_ = SetupStep::Checking;
      break;
    case Kind::Committed:
      if (step_ != SetupStep::Joined) break;
      step_ = SetupStep::Paired;
      pet_ = n.pet;
      break;
    case Kind::None:
      break;
  }
  // With no phone connected, 5 minutes from its last word; with one, no limit.
  if (!phone_) deadlineMs_ = nowMs + kQuietMs;
  return step_ != was || wrongCode_ != wasWrong || phone_ != wasPhone;
}

void SetupSession::checked(bool online) {
  if (step_ != SetupStep::Checking) return;
  step_ = online ? SetupStep::Joined : SetupStep::JoinFailed;
  noInternet_ = !online;
}

const char* SetupSession::joinFailure() const {
  if (step_ != SetupStep::JoinFailed) return nullptr;
  return notFound_ ? "not_found" : noAnswer_ ? "no_answer" : noInternet_ ? "no_internet" : "wrong_password";
}

const char* SetupSession::net() const {
  switch (step_) {
    case SetupStep::Joining:
    case SetupStep::Checking:
      return "joining";
    case SetupStep::Joined:
    case SetupStep::Paired:
      return "online";
    default:
      return "none";
  }
}

uint32_t SetupSession::msLeft(uint32_t nowMs) const {
  int32_t left = static_cast<int32_t>(deadlineMs_ - nowMs);
  return left > 0 ? static_cast<uint32_t>(left) : 0;
}

void SetupSession::wipe() {
  memset(&network_, 0, sizeof(network_));  // the password with it
  step_ = SetupStep::Waiting;
  wrongCode_ = notFound_ = noAnswer_ = noInternet_ = phone_ = false;
  wrongCodes_ = 0;
  pet_ = Pet::Unset;
}

}  // namespace luna
