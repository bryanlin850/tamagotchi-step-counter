// Setup mode's pieces: SHA-256, the pairing code, the token, the endpoints' answers and the
// session's steps and deadlines (docs/v1-sync-contract.md, section 1).
#include <string.h>

#include <string>

#include "../catwalk_egg/src/core/pairing.h"
#include "../catwalk_egg/src/core/sha256.h"
#include "check.h"

using namespace luna;

namespace {

std::string sha256Hex(const std::string& s) {
  uint8_t d[kSha256Bytes];
  sha256(reinterpret_cast<const uint8_t*>(s.data()), s.size(), d);
  char out[2 * kSha256Bytes + 1];
  for (size_t i = 0; i < kSha256Bytes; i++) snprintf(out + 2 * i, 3, "%02x", d[i]);
  return out;
}

SetupNews news(SetupNews::Kind kind, const char* ssid = "", const char* pass = "", bool notFound = false,
               bool noAnswer = false) {
  SetupNews n;
  n.kind = kind;
  strncpy(n.ssid, ssid, sizeof(n.ssid) - 1);
  strncpy(n.pass, pass, sizeof(n.pass) - 1);
  n.notFound = notFound;
  n.noAnswer = noAnswer;
  return n;
}

using K = SetupNews::Kind;

}  // namespace

TEST(sha256_matches_the_standard_vectors) {
  CHECK_EQ(sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  CHECK_EQ(sha256Hex(std::string(1000000, 'a')),
           std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

TEST(sha256_pads_at_every_block_edge) {
  // 55 bytes fit one block with the length; 56 to 63 need a second; 64, a token's length, is a whole block.
  CHECK_EQ(sha256Hex(std::string(55, 'a')), std::string("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
  CHECK_EQ(sha256Hex(std::string(56, 'a')), std::string("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"));
  CHECK_EQ(sha256Hex(std::string(63, 'a')), std::string("7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"));
  CHECK_EQ(sha256Hex(std::string(64, 'a')), std::string("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
  CHECK_EQ(sha256Hex(std::string(65, 'a')), std::string("635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"));
}

TEST(pairing_codes_use_31_easy_characters_equally) {
  CHECK_EQ(strlen(kCodeAlphabet), 31u);
  for (const char* p = kCodeAlphabet; *p; p++) CHECK(!strchr("01ILO", *p));
  const uint8_t bytes[] = {0, 1, 2, 3, 4, 30};
  char code[kCodeMax];
  CHECK(codeFromBytes(bytes, sizeof(bytes), code));
  CHECK_EQ(std::string(code), std::string("ABCDE9"));
  // 0 to 247 give each character 8 times; 248 to 255 are skipped.
  int seen[31] = {};
  for (int b = 0; b < 248; b++) {
    uint8_t one[6] = {static_cast<uint8_t>(b), 0, 0, 0, 0, 0};
    CHECK(codeFromBytes(one, 6, code));
    seen[strchr(kCodeAlphabet, code[0]) - kCodeAlphabet]++;
  }
  for (int n : seen) CHECK_EQ(n, 8);
  const uint8_t skipped[] = {248, 255, 7, 7, 7, 7, 7, 250, 7};
  CHECK(codeFromBytes(skipped, sizeof(skipped), code));
  CHECK_EQ(std::string(code), std::string("HHHHHH"));
  CHECK(!codeFromBytes(skipped, 6, code));  // only four usable bytes
}

TEST(the_token_is_64_hex_digits_and_luna_info_shows_only_its_hash) {
  uint8_t bytes[kTokenBytes];
  for (size_t i = 0; i < kTokenBytes; i++) bytes[i] = static_cast<uint8_t>(i);
  char token[kTokenMax], hash[kTokenMax];
  tokenFromBytes(bytes, token);
  CHECK_EQ(std::string(token), std::string("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"));
  CHECK(tokenIsValid(token));
  tokenHash(token, hash);
  CHECK_EQ(std::string(hash), std::string("6c86c6aac5fb24bcf5d9939cb7d7d5645ce39418f449e03b262dd4fa14b4b92b"));
  CHECK_EQ(infoAnswer("dogtama-3588", "3c8427e13588", "0.2.0", hash, true),
           std::string(R"({"v":1,"device_id":"dogtama-3588","mac":"3c8427e13588","firmware":"0.2.0",)"
                       R"("token_hash":"6c86c6aac5fb24bcf5d9939cb7d7d5645ce39418f449e03b262dd4fa14b4b92b","units":"mi"})"));
  CHECK(infoAnswer("x", "y", "z", hash, false).find(R"("units":"km")") != std::string::npos);
  // Why a join failed goes in only when there is one to tell.
  CHECK(infoAnswer("x", "y", "z", hash, false).find("join") == std::string::npos);
  CHECK(infoAnswer("x", "y", "z", hash, false, "no_answer").find(R"("join":"no_answer")") != std::string::npos);
}

TEST(names_and_macs_as_the_contract_spells_them) {
  char name[kRadioNameMax], mac[kMacTextMax];
  // EGG-, not LUNA-: Luna is the dog's name, and a cat egg's pairing list must not show it.
  radioName("dogtama-3588", name);
  CHECK_EQ(std::string(name), std::string("EGG-3588"));
  radioName("egg", name);
  CHECK_EQ(std::string(name), std::string("EGG-egg"));
  const uint8_t bytes[6] = {0x3c, 0x84, 0x27, 0xe1, 0x35, 0x88};
  macText(bytes, mac);
  CHECK_EQ(std::string(mac), std::string("3c8427e13588"));
}

TEST(luna_commit_is_taken_only_once_the_egg_is_on_wifi) {
  bool accepted = true;
  Pet pet = Pet::Cat;
  auto answer = [&](const char* req, bool joined) { return commitAnswer(req, strlen(req), joined, accepted, pet); };
  CHECK_EQ(answer(R"({"v": 1})", true), std::string(R"({"ok":true})"));
  CHECK(accepted);
  CHECK_EQ(answer(R"({"v":1})", false), std::string(R"({"ok":false,"error":"not_joined"})"));
  CHECK(!accepted);
  for (const char* bad : {R"({"v":2})", R"({})", R"([1])", "", "not json", R"({"v":"1"})"}) {
    accepted = true;
    CHECK_EQ(answer(bad, true), std::string(R"({"ok":false,"error":"bad_request"})"));
    CHECK(!accepted);
  }
}

TEST(luna_commit_can_name_the_pet_and_the_egg_lists_luna_pet) {
  bool accepted = false;
  Pet pet = Pet::Unset;
  auto answer = [&](const char* req) { return commitAnswer(req, strlen(req), true, accepted, pet); };
  CHECK_EQ(answer(R"({"v":1,"pet":"cat"})"), std::string(R"({"ok":true})"));
  CHECK(accepted);
  CHECK(pet == Pet::Cat);
  CHECK_EQ(answer(R"({"v":1,"pet":"dog"})"), std::string(R"({"ok":true})"));
  CHECK(pet == Pet::Dog);
  // Firmware 1.0's request, and a null: no pet named.
  for (const char* none : {R"({"v":1})", R"({"v":1,"pet":null})"}) {
    pet = Pet::Cat;
    CHECK_EQ(answer(none), std::string(R"({"ok":true})"));
    CHECK(accepted);
    CHECK(pet == Pet::Unset);
  }
  // A pet the egg doesn't know is refused, so the app can tell it is talking to the wrong egg.
  for (const char* bad : {R"({"v":1,"pet":"hamster"})", R"({"v":1,"pet":"Cat"})", R"({"v":1,"pet":1})"}) {
    pet = Pet::Cat;
    CHECK_EQ(answer(bad), std::string(R"({"ok":false,"error":"bad_request"})"));
    CHECK(!accepted);
    CHECK(pet == Pet::Unset);
  }
  bool listed = false;
  for (size_t i = 0; i < kCapabilityCount; i++) listed |= std::string(kCapabilities[i]) == "luna-pet";
  CHECK(listed);
}

TEST(a_session_keeps_the_pet_the_commit_named) {
  SetupSession s;
  s.begin(0);
  s.take(news(K::PhoneConnected), 10);
  s.take(news(K::CodeOk), 20);
  s.take(news(K::Joining, "Cafe", "latte1234"), 30);
  s.take(news(K::Joined), 40);
  s.checked(true);
  CHECK(s.committedPet() == Pet::Unset);
  SetupNews n = news(K::Committed);
  n.pet = Pet::Cat;
  CHECK(s.take(n, 50));
  CHECK(s.step() == SetupStep::Paired);
  CHECK(s.committedPet() == Pet::Cat);
  s.wipe();
  CHECK(s.committedPet() == Pet::Unset);
}

TEST(a_session_follows_the_phone_to_paired) {
  SetupSession s;
  s.begin(0);
  CHECK(s.step() == SetupStep::Waiting);
  CHECK_EQ(s.msLeft(0), SetupSession::kQuietMs);
  CHECK(s.take(news(K::PhoneConnected), 1000));
  CHECK(s.step() == SetupStep::Phone);
  CHECK(s.take(news(K::WrongCode), 2000));
  CHECK(s.wrongCode());
  CHECK(s.take(news(K::CodeOk), 3000));
  CHECK(!s.wrongCode());
  CHECK(!s.take(news(K::None), 3000));
  CHECK(s.take(news(K::Joining, "Cafe", "wrongpass"), 4000));
  CHECK(s.step() == SetupStep::Joining);
  CHECK_EQ(std::string(s.network().ssid), std::string("Cafe"));
  CHECK(s.take(news(K::JoinFailed, "", "", false), 5000));
  CHECK(s.step() == SetupStep::JoinFailed);
  CHECK(!s.notFound());
  CHECK(s.take(news(K::Joining, "Cafe", "latte1234"), 6000));
  CHECK_EQ(std::string(s.network().pass), std::string("latte1234"));
  // On the network: it is joined once the backend has answered from there, and a commit before
  // that means nothing.
  CHECK(s.take(news(K::Joined), 7000));
  CHECK(s.step() == SetupStep::Checking);
  CHECK_EQ(std::string(s.net()), std::string("joining"));
  CHECK(!s.take(news(K::Committed), 7100));
  CHECK(s.step() == SetupStep::Checking);
  s.checked(true);
  CHECK(s.step() == SetupStep::Joined);
  CHECK_EQ(std::string(s.net()), std::string("online"));
  CHECK(s.take(news(K::Committed), 8000));
  CHECK(s.step() == SetupStep::Paired);
  CHECK(!s.expired(8000 + SetupSession::kQuietMs));  // a paired session doesn't run out
  s.wipe();
  CHECK_EQ(std::string(s.network().pass), std::string(""));
  CHECK(s.step() == SetupStep::Waiting);
}

TEST(a_session_runs_out_five_minutes_after_the_phone_last_spoke) {
  SetupSession s;
  s.begin(0);
  CHECK(s.counting());
  CHECK(!s.expired(SetupSession::kQuietMs - 1));
  CHECK(s.expired(SetupSession::kQuietMs));
  // Wraps with millis() like every other deadline.
  s.begin(UINT32_MAX - 1000);
  CHECK(!s.expired(1000));
  CHECK(s.expired(UINT32_MAX - 1000 + SetupSession::kQuietMs));
}

TEST(a_connected_phone_takes_as_long_as_it_likes_and_a_gone_one_has_five_minutes) {
  SetupSession s;
  s.begin(0);
  CHECK(s.take(news(K::PhoneConnected), 60000));
  CHECK(!s.counting());
  CHECK(!s.expired(60000 + 10 * SetupSession::kQuietMs));  // hatching and naming a cat takes a while
  s.take(news(K::Joining, "Cafe", "latte1234"), 1000000);
  s.take(news(K::Joined), 1001000);
  s.checked(true);
  CHECK(!s.expired(1001000 + 10 * SetupSession::kQuietMs));  // and nothing runs out once on Wi-Fi either
  // A phone that drops off after joining starts over like any other, and has 5 minutes to come back.
  CHECK(s.take(news(K::PhoneLeft), 2000000));  // the time left shows again
  CHECK(s.step() == SetupStep::Waiting);
  CHECK(s.counting());
  CHECK_EQ(s.msLeft(2000000), SetupSession::kQuietMs);
  CHECK(!s.expired(2000000 + SetupSession::kQuietMs - 1));
  CHECK(s.expired(2000000 + SetupSession::kQuietMs));
  s.take(news(K::PhoneConnected), 2100000);
  CHECK(s.step() == SetupStep::Phone);
  CHECK(!s.expired(2000000 + SetupSession::kQuietMs));
  s.wipe();
  CHECK(s.counting());
}

TEST(a_phone_that_leaves_a_joined_egg_before_the_commit_starts_over) {
  SetupSession s;
  s.begin(0);
  s.take(news(K::PhoneConnected), 0);
  s.take(news(K::CodeOk), 500);
  s.take(news(K::Joining, "Cafe", "latte1234"), 1000);
  s.take(news(K::Joined), 9000);
  s.checked(true);
  CHECK(s.step() == SetupStep::Joined);
  // The radio takes the egg off the network: nothing of it stays, the password least of all.
  CHECK(s.take(news(K::PhoneLeft), 60000));
  CHECK(s.step() == SetupStep::Waiting);
  CHECK_EQ(std::string(s.network().ssid), std::string(""));
  CHECK_EQ(std::string(s.network().pass), std::string(""));
  // A commit from a phone that comes back means nothing until it has the egg join again.
  s.take(news(K::PhoneConnected), 70000);
  s.take(news(K::CodeOk), 70500);
  CHECK(!s.take(news(K::Committed), 71000));
  CHECK(s.step() == SetupStep::Phone);
  s.take(news(K::Joining, "Home", "password1"), 80000);
  s.take(news(K::Joined), 88000);
  s.checked(true);
  CHECK(s.take(news(K::Committed), 90000));
  CHECK(s.step() == SetupStep::Paired);
  CHECK_EQ(std::string(s.network().ssid), std::string("Home"));
  // Once it is paired, the phone leaving changes nothing: that is how every pairing ends.
  s.take(news(K::PhoneLeft), 91000);
  CHECK(s.step() == SetupStep::Paired);
  CHECK_EQ(std::string(s.network().ssid), std::string("Home"));
}

TEST(a_phone_that_leaves_before_wifi_starts_over_and_odd_news_is_ignored) {
  SetupSession s;
  s.begin(0);
  s.take(news(K::PhoneConnected), 0);
  s.take(news(K::Joining, "Cafe", "latte1234"), 1000);
  CHECK(s.take(news(K::PhoneLeft), 2000));
  CHECK(s.step() == SetupStep::Waiting);
  // A commit or a join result with nothing in progress changes nothing.
  CHECK(!s.take(news(K::Committed), 3000));
  CHECK(!s.take(news(K::Joined), 3000));
  CHECK(!s.take(news(K::JoinFailed), 3000));
  CHECK(s.step() == SetupStep::Waiting);
  s.take(news(K::Joining, "Gone", "password1"), 4000);
  s.take(news(K::JoinFailed, "", "", true), 5000);
  CHECK(s.notFound());
  CHECK(!s.take(news(K::Committed), 6000));  // not joined
  CHECK(s.step() == SetupStep::JoinFailed);
}

TEST(a_join_the_router_never_answered_is_not_called_a_wrong_password) {
  SetupSession s;
  s.begin(0);
  s.take(news(K::PhoneConnected), 0);
  s.take(news(K::Joining, "Cafe", "latte1234"), 1000);
  CHECK(s.joinFailure() == nullptr);  // still trying
  CHECK(s.take(news(K::JoinFailed, "", "", false, true), 40000));
  CHECK(s.step() == SetupStep::JoinFailed);
  CHECK(s.noAnswer());
  CHECK(!s.notFound());
  CHECK_EQ(std::string(s.joinFailure()), std::string("no_answer"));
  // The phone can send the network again, and the next join starts with neither.
  CHECK(s.take(news(K::Joining, "Cafe", "latte1234"), 50000));
  CHECK(!s.noAnswer());
  CHECK(s.joinFailure() == nullptr);
  s.take(news(K::JoinFailed, "", "", false, false), 60000);
  CHECK(!s.noAnswer());  // this time the password was wrong
  CHECK_EQ(std::string(s.joinFailure()), std::string("wrong_password"));
  s.take(news(K::Joining, "Gone", "latte1234"), 70000);
  s.take(news(K::JoinFailed, "", "", true, false), 80000);
  CHECK_EQ(std::string(s.joinFailure()), std::string("not_found"));
  s.take(news(K::Joining, "Cafe", "latte1234"), 90000);
  s.take(news(K::JoinFailed, "", "", false, true), 130000);
  s.wipe();
  CHECK(!s.noAnswer());
  CHECK(s.joinFailure() == nullptr);
}

TEST(a_network_that_leads_nowhere_is_a_failed_join) {
  SetupSession s;
  s.begin(0);
  CHECK_EQ(std::string(s.net()), std::string("none"));
  s.take(news(K::PhoneConnected), 0);
  s.take(news(K::Joining, "Hotel", "room1234"), 1000);
  CHECK_EQ(std::string(s.net()), std::string("joining"));
  s.checked(false);  // nothing to check yet
  CHECK(s.step() == SetupStep::Joining);
  s.take(news(K::Joined), 9000);
  CHECK(s.step() == SetupStep::Checking);
  // The egg has an address there, and the backend doesn't answer: a sign-in page, a router offline.
  s.checked(false);
  CHECK(s.step() == SetupStep::JoinFailed);
  CHECK(s.noInternet());
  CHECK(!s.notFound() && !s.noAnswer());
  CHECK_EQ(std::string(s.joinFailure()), std::string("no_internet"));
  CHECK_EQ(std::string(s.net()), std::string("none"));
  CHECK(!s.take(news(K::Committed), 10000));  // nothing to keep
  // Another network, which does lead somewhere.
  s.take(news(K::Joining, "Home", "password1"), 20000);
  CHECK(!s.noInternet());
  CHECK(s.joinFailure() == nullptr);
  s.take(news(K::Joined), 28000);
  s.checked(true);
  CHECK(s.step() == SetupStep::Joined);
  CHECK(!s.noInternet());
  // A phone that leaves during the check starts over, and the check's answer then means nothing.
  s.take(news(K::PhoneLeft), 30000);
  s.take(news(K::PhoneConnected), 31000);
  s.take(news(K::Joining, "Home", "password1"), 32000);
  s.take(news(K::Joined), 40000);
  s.take(news(K::PhoneLeft), 41000);
  s.checked(true);
  CHECK(s.step() == SetupStep::Waiting);
  CHECK_EQ(std::string(s.net()), std::string("none"));
  s.wipe();
  CHECK(!s.noInternet());
}

TEST(five_wrong_codes_spend_the_code) {
  SetupSession s;
  s.begin(0);
  for (int i = 0; i < SetupSession::kMaxWrongCodes - 1; i++) {
    s.take(news(K::WrongCode), 1000);
    s.take(news(K::CodeOk), 1000);  // a right one in between doesn't reset the count
  }
  CHECK(!s.codeSpent());
  s.take(news(K::WrongCode), 2000);
  CHECK(s.codeSpent());
  s.begin(3000);
  CHECK(!s.codeSpent());
}
