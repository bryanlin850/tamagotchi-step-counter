// The saved Wi-Fi networks, their flash format, and seeding them from secrets.h.
#include <string.h>

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/credentials.h"
#include "../catwalk_egg/src/core/networks.h"
#include "../catwalk_egg/src/core/walk_queue.h"  // crc32
#include "check.h"

using namespace luna;

namespace {

const char* const kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::vector<uint8_t> blobOf(const NetworkList& n) {
  std::vector<uint8_t> b(NetworkList::kMaxBlobBytes);
  b.resize(n.serialize(b.data(), b.size()));
  return b;
}

}  // namespace

TEST(network_names_and_passwords_follow_wpa2) {
  CHECK(ssidIsValid("Home"));
  CHECK(ssidIsValid("12345678901234567890123456789012"));  // 32 bytes
  CHECK(!ssidIsValid("123456789012345678901234567890123"));
  CHECK(!ssidIsValid(""));
  CHECK(!ssidIsValid(nullptr));
  CHECK(passIsValid(""));  // open network
  CHECK(passIsValid("12345678"));
  CHECK(!passIsValid("1234567"));
  CHECK(passIsValid(std::string(63, 'x').c_str()));
  CHECK(!passIsValid(std::string(64, 'x').c_str()));  // 64 characters must be a hex key
  CHECK(passIsValid(std::string(64, 'a').c_str()));
  CHECK(!passIsValid(std::string(65, 'a').c_str()));
  CHECK(!passIsValid("pass\tword"));
}

TEST(adding_a_saved_name_changes_its_password) {
  NetworkList n;
  CHECK(n.add("Home", "password1"));
  CHECK(n.add("Pat's iPhone", "hotspot99"));
  CHECK(n.add("Home", "password2"));
  CHECK_EQ(n.size(), 2u);
  CHECK_EQ(std::string(n[0].pass), std::string("password2"));
  CHECK(!n.add("Cabin", "short"));
  CHECK_EQ(n.size(), 2u);
  CHECK_EQ(n.find("Pat's iPhone"), 1);
  CHECK_EQ(n.find("Nope"), -1);
}

TEST(the_list_holds_eight) {
  NetworkList n;
  for (int i = 0; i < 8; i++) CHECK(n.add(("Net " + std::to_string(i)).c_str(), "password"));
  CHECK(!n.add("Ninth", "password"));
  CHECK(n.add("Net 3", "changed!"));  // a saved one can still change
  CHECK_EQ(n.size(), 8u);
}

TEST(setup_puts_its_network_first_and_a_full_list_drops_its_last) {
  NetworkList n;
  n.add("Home", "password1");
  n.add("Work", "password2");
  CHECK(n.addNewest("Cafe", "latte1234"));
  CHECK_EQ(std::string(n[0].ssid), std::string("Cafe"));
  CHECK_EQ(std::string(n[1].ssid), std::string("Home"));
  CHECK_EQ(n.size(), 3u);
  // One already saved moves to the front with its new password.
  CHECK(n.addNewest("Work", "password3"));
  CHECK_EQ(n.size(), 3u);
  CHECK_EQ(std::string(n[0].ssid), std::string("Work"));
  CHECK_EQ(std::string(n[0].pass), std::string("password3"));
  CHECK_EQ(std::string(n[1].ssid), std::string("Cafe"));
  CHECK_EQ(std::string(n[2].ssid), std::string("Home"));
  CHECK(!n.addNewest("", "password"));
  CHECK(!n.addNewest("Cabin", "short"));

  NetworkList full;
  for (int i = 0; i < 8; i++) full.add(("Net " + std::to_string(i)).c_str(), "password");
  full.setLastUsed("Net 7");
  CHECK(full.addNewest("Cafe", "latte1234"));
  CHECK_EQ(full.size(), 8u);
  CHECK_EQ(std::string(full[0].ssid), std::string("Cafe"));
  CHECK_EQ(std::string(full[7].ssid), std::string("Net 6"));
  CHECK_EQ(full.find("Net 7"), -1);
  CHECK_EQ(std::string(full.lastUsed()), std::string(""));  // it was the one dropped
  full.setLastUsed("Net 0");
  CHECK(full.addNewest("Net 6", "password9"));  // saved already: nothing dropped
  CHECK_EQ(full.size(), 8u);
  CHECK_EQ(std::string(full.lastUsed()), std::string("Net 0"));
  CHECK_EQ(full.find("Net 5"), 7);
}

TEST(removing_the_last_used_one_forgets_it) {
  NetworkList n;
  n.add("Home", "password1");
  n.add("Work", "password2");
  CHECK(n.setLastUsed("Work"));
  CHECK(!n.setLastUsed("Work"));
  CHECK(n.remove("Work"));
  CHECK(!n.remove("Work"));
  CHECK_EQ(std::string(n.lastUsed()), std::string(""));
  CHECK_EQ(n.size(), 1u);
  CHECK_EQ(std::string(n[0].ssid), std::string("Home"));
}

TEST(network_list_round_trips_through_flash) {
  NetworkList n;
  n.add("Home", "password1");
  n.add("Open cafe", "");
  n.add("12345678901234567890123456789012", std::string(64, 'f').c_str());
  n.setLastUsed("Home");
  std::vector<uint8_t> b = blobOf(n);
  CHECK(!b.empty());

  NetworkList back;
  CHECK(back.deserialize(b.data(), b.size()));
  CHECK_EQ(back.size(), 3u);
  CHECK_EQ(std::string(back[1].ssid), std::string("Open cafe"));
  CHECK_EQ(std::string(back[1].pass), std::string(""));
  CHECK_EQ(std::string(back[2].pass), std::string(64, 'f'));
  CHECK_EQ(std::string(back.lastUsed()), std::string("Home"));

  // The largest list fits the blob size the storage reserves.
  NetworkList full;
  for (int i = 0; i < 8; i++) full.add((std::to_string(i) + std::string(31, 'n')).c_str(), std::string(64, 'a').c_str());
  full.setLastUsed(full[7].ssid);
  CHECK_EQ(blobOf(full).size(), NetworkList::kMaxBlobBytes);

  NetworkList empty;
  b = blobOf(empty);
  CHECK(back.deserialize(b.data(), b.size()));
  CHECK(back.empty());
}

TEST(the_revision_is_saved_with_the_list_and_clear_resets_it) {
  NetworkList n;
  n.add("Home", "password1");
  n.setRev(0x01020304);
  std::vector<uint8_t> b = blobOf(n);
  NetworkList back;
  CHECK(back.deserialize(b.data(), b.size()));
  CHECK_EQ(back.rev(), 0x01020304u);
  back.clear();
  CHECK_EQ(back.rev(), 0u);
}

TEST(a_list_saved_before_revisions_loads_with_revision_0) {
  // The version 1 format: the same, less the revision.
  NetworkList n;
  n.add("Home", "password1");
  n.setLastUsed("Home");
  n.setRev(9);
  std::vector<uint8_t> b = blobOf(n);
  std::vector<uint8_t> v1(b.begin(), b.end() - 8);  // drop the revision and the CRC
  v1[3] = 1;
  uint32_t crc = crc32(v1.data(), v1.size());
  for (int i = 0; i < 4; i++) v1.push_back((crc >> (8 * i)) & 0xFF);
  NetworkList back;
  CHECK(back.deserialize(v1.data(), v1.size()));
  CHECK_EQ(back.size(), 1u);
  CHECK_EQ(std::string(back.lastUsed()), std::string("Home"));
  CHECK_EQ(back.rev(), 0u);
  // A version from the future doesn't load.
  b[3] = 3;
  crc = crc32(b.data(), b.size() - 4);
  for (int i = 0; i < 4; i++) b[b.size() - 4 + i] = (crc >> (8 * i)) & 0xFF;
  CHECK(!back.deserialize(b.data(), b.size()));
}

TEST(a_damaged_network_blob_loads_as_no_networks) {
  NetworkList n;
  n.add("Home", "password1");
  std::vector<uint8_t> b = blobOf(n);
  NetworkList back;
  for (size_t i = 0; i < b.size(); i++) {
    std::vector<uint8_t> bad = b;
    bad[i] ^= 0x40;
    CHECK(!back.deserialize(bad.data(), bad.size()));
    CHECK(back.empty());
  }
  CHECK(!back.deserialize(b.data(), b.size() - 1));
  CHECK(!back.deserialize(b.data(), 3));
}

TEST(strongest_saved_network_first_then_the_unseen_ones) {
  NetworkList known;
  known.add("Home", "password");
  known.add("Alex iPhone", "password");
  known.add("Pat iPhone", "password");
  known.add("Cabin", "password");
  const SeenNetwork seen[] = {{"Neighbour", -40}, {"Pat iPhone", -70}, {"Home", -62}, {"Home", -55}, {nullptr, -10}};
  size_t order[NetworkList::kCapacity];
  CHECK_EQ(orderNetworks(known, seen, 5, order), 4u);
  CHECK_EQ(order[0], 0u);  // Home at -55, its strongest access point
  CHECK_EQ(order[1], 2u);  // Pat iPhone at -70
  CHECK_EQ(order[2], 1u);  // not seen, list order
  CHECK_EQ(order[3], 3u);
  CHECK_EQ(orderNetworks(NetworkList(), seen, 5, order), 0u);
}

TEST(tokens_are_64_lowercase_hex) {
  CHECK(tokenIsValid(kToken));
  CHECK(!tokenIsValid("paste-the-64-hex-character-token-here"));  // secrets.h.example's placeholder
  CHECK(!tokenIsValid(std::string(64, 'A').c_str()));
  CHECK(!tokenIsValid(std::string(63, 'a').c_str()));
  CHECK(!tokenIsValid(""));
  CHECK(!tokenIsValid(nullptr));
}

TEST(secrets_h_seeds_networks_and_token) {
  const SeedNetwork nets[] = {{"Home", "password1"}, {"Friend", "hotspot99"}};
  BuildSeed seed{nets, 2, kToken};
  NetworkList n;
  char token[kTokenMax] = "";
  SeedResult r = applySeed(seed, n, token);
  CHECK(r.changed());
  CHECK_EQ(r.networks, 2u);
  CHECK(r.tokenTaken);
  CHECK_EQ(n.size(), 2u);
  CHECK_EQ(std::string(token), std::string(kToken));
  CHECK(!applySeed(seed, n, token).changed());  // nothing new the second time

  // A placeholder token leaves the egg's own alone; networks still come in.
  NetworkList m;
  char kept[kTokenMax] = "";
  memcpy(kept, kToken, kTokenMax);
  BuildSeed placeholder{nets, 1, "paste-the-64-hex-character-token-here"};
  r = applySeed(placeholder, m, kept);
  CHECK(r.changed());
  CHECK(!r.tokenTaken && !r.tokenKept);
  CHECK_EQ(std::string(kept), std::string(kToken));
  CHECK_EQ(m.size(), 1u);

  // A network that isn't valid, or doesn't fit, is counted as skipped.
  const SeedNetwork bad[] = {{"Cabin", "short"}};
  r = applySeed(BuildSeed{bad, 1, nullptr}, m, kept);
  CHECK_EQ(r.skipped, 1u);
  CHECK(!r.changed());
}

TEST(a_seed_never_replaces_a_token_the_egg_already_has) {
  const char* const paired = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
  NetworkList n;
  char token[kTokenMax];
  memcpy(token, paired, kTokenMax);
  SeedResult r = applySeed(BuildSeed{nullptr, 0, kToken}, n, token);
  CHECK(r.tokenKept);
  CHECK(!r.tokenTaken);
  CHECK(!r.changed());
  CHECK_EQ(std::string(token), std::string(paired));
}

TEST(the_seed_mark_changes_with_what_secrets_h_carries) {
  const SeedNetwork a[] = {{"Home", "password1"}};
  const SeedNetwork b[] = {{"Home", "password2"}};
  const SeedNetwork c[] = {{"Hom", "epassword1"}};
  CHECK_EQ(seedMark(BuildSeed{}), 0u);
  CHECK_EQ(seedMark(BuildSeed{nullptr, 0, "placeholder"}), 0u);
  uint32_t mark = seedMark(BuildSeed{a, 1, nullptr});
  CHECK(mark != 0);
  CHECK_EQ(seedMark(BuildSeed{a, 1, nullptr}), mark);
  CHECK(seedMark(BuildSeed{b, 1, nullptr}) != mark);
  CHECK(seedMark(BuildSeed{c, 1, nullptr}) != mark);
  CHECK(seedMark(BuildSeed{a, 1, kToken}) != mark);
}
