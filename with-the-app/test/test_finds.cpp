// Found items (finds.h): the catalogue, the picker's odds, the cat's goal shares, the log's counts,
// its upload queue and its flash blob, and the request's "finds" part.
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "../catwalk_egg/src/core/finds.h"
#include "../catwalk_egg/src/core/ui.h"
#include "check.h"

using luna::Find;
using luna::FindLog;
using luna::Pet;

namespace {

constexpr uint32_t kNoon = 1794326400;  // 2026-11-10T16:00:00Z, a valid clock

Find dogFind(uint8_t item, uint32_t at = kNoon, uint32_t walk = kNoon - 1800) {
  Find f;
  f.pet = Pet::Dog;
  f.item = item;
  f.atUtc = at;
  f.walkStart = walk;
  return f;
}

Find catFind(uint8_t item, uint8_t pct, uint32_t at = kNoon) {
  Find f;
  f.pet = Pet::Cat;
  f.item = item;
  f.atUtc = at;
  f.goalPct = pct;
  return f;
}

}  // namespace

// The dog's 15; the cat's 16, his golden fish retired (the fish's gold version now) and the star on
// the end in its place (toys.h).
TEST(finds_catalogue_has_15_items_each_with_backend_names) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    CHECK_EQ(luna::itemCount(pet), pet == Pet::Cat ? 16 : 15);
    std::set<std::string> ids;
    int cute = 0, silly = 0, rare = 0, retired = 0;
    for (int i = 0; i < luna::itemCount(pet); i++) {
      const luna::Item& it = luna::itemAt(pet, i);
      ids.insert(it.id);
      // ^[a-z][a-z0-9_]{0,31}$, the backend's rule
      size_t n = strlen(it.id);
      CHECK(n >= 1 && n <= 32);
      CHECK(it.id[0] >= 'a' && it.id[0] <= 'z');
      for (size_t k = 0; k < n; k++)
        CHECK((it.id[k] >= 'a' && it.id[k] <= 'z') || (it.id[k] >= '0' && it.id[k] <= '9') || it.id[k] == '_');
      CHECK(strlen(it.label) <= 10);
      CHECK(strlen(it.name) <= 18);
      CHECK_EQ(luna::itemIndex(pet, it.id), i);
      cute += it.rarity == luna::Rarity::Cute;
      silly += it.rarity == luna::Rarity::Silly;
      rare += it.rarity == luna::Rarity::Rare;
      retired += it.rarity == luna::Rarity::Retired;
    }
    CHECK_EQ(ids.size(), static_cast<size_t>(luna::itemCount(pet)));
    CHECK_EQ(cute, 8);
    CHECK_EQ(silly, 6);
    CHECK_EQ(rare, 1);
    CHECK_EQ(retired, pet == Pet::Cat ? 1 : 0);
  }
  CHECK(luna::itemAt(Pet::Cat, luna::itemIndex(Pet::Cat, "golden_fish")).rarity == luna::Rarity::Retired);
  CHECK_EQ(luna::itemIndex(Pet::Cat, "star"), 15);
  CHECK(luna::itemAt(Pet::Cat, 15).rarity == luna::Rarity::Rare);
  CHECK(luna::itemAt(Pet::Cat, 15).use == luna::Use::Fetch);
  CHECK_EQ(luna::goldSource(Pet::Cat, luna::itemIndex(Pet::Cat, "fish")), luna::itemIndex(Pet::Cat, "golden_fish"));
  CHECK_EQ(luna::goldSource(Pet::Cat, luna::itemIndex(Pet::Cat, "yarn_ball")), -1);
  CHECK_EQ(luna::goldSource(Pet::Dog, luna::itemIndex(Pet::Dog, "stick")), -1);
  CHECK_EQ(luna::itemIndex(Pet::Dog, "yarn_ball"), -1);  // the cat's
  CHECK_EQ(std::string(luna::itemAt(Pet::Unset, 0).id), std::string("stick"));  // as a dog
}

TEST(finds_picker_odds_are_two_in_three_cute_and_one_in_thirty_golden) {
  // A simple generator stands in for the chip's random numbers.
  uint32_t state = 12345;
  auto next = [&]() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  };
  int counts[3] = {0, 0, 0};
  int last = -1;
  const int n = 30000;
  for (int i = 0; i < n; i++) {
    int item = luna::pickItem(Pet::Dog, last, next());
    CHECK(item >= 0 && item < luna::itemCount(Pet::Dog));
    CHECK(item != last);  // never twice running
    counts[static_cast<int>(luna::itemAt(Pet::Dog, item).rarity)]++;
    last = item;
  }
  CHECK(counts[0] > n * 62 / 100 && counts[0] < n * 70 / 100);  // 2/3
  CHECK(counts[1] > n * 26 / 100 && counts[1] < n * 34 / 100);  // most of the rest
  CHECK(counts[2] > n * 2 / 100 && counts[2] < n * 5 / 100);    // 1/30 (a little less: never twice)
  // Every item comes up, the cat's too, but never a retired one: his rare is the star now.
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    std::set<int> seen;
    for (int i = 0; i < 3000; i++) seen.insert(luna::pickItem(pet, -1, next()));
    CHECK_EQ(seen.size(), static_cast<size_t>(luna::itemCount(pet) - (pet == Pet::Cat ? 1 : 0)));
    for (int item : seen) CHECK(luna::itemAt(pet, item).rarity != luna::Rarity::Retired);
  }
  // After the golden one, a cute one: a kind with nothing else in it.
  const int golden = luna::itemIndex(Pet::Dog, "golden_bone");
  for (uint32_t m = 0; m < 1000000; m += 9973) {  // rare rolls (under 100 in 3,000), high bits all over
    const uint32_t x = 3000 * m + m % 100;
    CHECK(luna::itemAt(Pet::Dog, luna::pickItem(Pet::Dog, golden, x)).rarity == luna::Rarity::Cute);
    CHECK_EQ(luna::pickItem(Pet::Dog, -1, x), golden);
  }
}

TEST(finds_treasures_order_is_by_rarity_then_number) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    int order[luna::kMaxItems];
    const int n = luna::treasureOrder(pet, order);
    CHECK_EQ(n, luna::itemCount(pet) - (pet == Pet::Cat ? 1 : 0));  // not the golden fish
    std::set<int> each(order, order + n);
    CHECK_EQ(each.size(), static_cast<size_t>(n));
    for (int i = 1; i < n; i++) {
      const luna::Item &a = luna::itemAt(pet, order[i - 1]), &b = luna::itemAt(pet, order[i]);
      CHECK(a.rarity < b.rarity || (a.rarity == b.rarity && order[i - 1] < order[i]));
    }
    CHECK(luna::itemAt(pet, order[n - 1]).rarity == luna::Rarity::Rare);  // the golden one last
    for (int i = 0; i < n; i++) CHECK(luna::itemAt(pet, order[i]).rarity != luna::Rarity::Retired);
    for (int i = 0; i < 14; i++) CHECK_EQ(order[i], i);  // today's are in that order already
  }
  // 10 to a page, a count under each: two pages now, six at the most the egg keeps.
  CHECK_EQ(luna::treasurePages(10), 1);
  CHECK_EQ(luna::treasurePages(11), 2);
  CHECK_EQ(luna::treasurePages(15), 2);
  CHECK_EQ(luna::treasurePages(luna::kMaxItems), 6);
  CHECK_EQ(luna::treasurePages(0), 1);
  // The arrows either side of the title, on TREASURES and on TOYS; the app turns pages only with
  // more than one.
  for (luna::Bar bar : {luna::Bar::Treasures, luna::Bar::Toys}) {
    CHECK(luna::keyAt(bar, 10, 30) == luna::Key::PrevPage);
    CHECK(luna::keyAt(bar, 230, 30) == luna::Key::NextPage);
    CHECK(luna::keyAt(bar, 120, 30) == luna::Key::None);
    CHECK(luna::keyAt(bar, 10, luna::kTreasureTop + 10) == luna::Key::None);  // the first place
    CHECK(luna::keyAt(bar, 10, 250) == luna::Key::Back);
  }
}

TEST(finds_goal_shares) {
  CHECK_EQ(luna::sharesReached(0, 10000), 0);
  CHECK_EQ(luna::sharesReached(2499, 10000), 0);
  CHECK_EQ(luna::sharesReached(2500, 10000), 0x1);
  CHECK_EQ(luna::sharesReached(7600, 10000), 0x7);
  CHECK_EQ(luna::sharesReached(10000, 10000), 0xF);
  CHECK_EQ(luna::sharesReached(30000, 10000), 0xF);
  CHECK_EQ(luna::sharesReached(500, 0), 0);  // no goal
  CHECK_EQ(luna::goalPctOfShare(0), 25);
  CHECK_EQ(luna::goalPctOfShare(3), 100);
}

TEST(finds_log_counts_and_queues) {
  FindLog log;
  CHECK_EQ(log.last(Pet::Dog), -1);
  CHECK(log.add(dogFind(2), true));    // the first pinecone: new
  CHECK(!log.add(dogFind(2), true));   // the second isn't
  CHECK(log.add(catFind(2, 25), true));  // the cat's feather is the cat's own
  CHECK_EQ(log.count(Pet::Dog, 2), 2);
  CHECK_EQ(log.count(Pet::Cat, 2), 1);
  CHECK_EQ(log.kinds(Pet::Dog), 1);
  CHECK_EQ(log.last(Pet::Dog), 2);
  CHECK_EQ(log.pendingCount(), static_cast<size_t>(3));
  // With the clock unset it counts, but never goes up.
  log.add(dogFind(5, 1000), false);
  log.add(dogFind(6, 1000), true);  // a time from before the clock was ever set: the same
  CHECK_EQ(log.count(Pet::Dog, 5), 1);
  CHECK_EQ(log.pendingCount(), static_cast<size_t>(3));
  log.dropPending(2);
  CHECK_EQ(log.pendingCount(), static_cast<size_t>(1));
  CHECK_EQ(static_cast<int>(log.pending(0).pet), static_cast<int>(Pet::Cat));
  // A full queue drops its oldest.
  for (uint32_t i = 0; i < FindLog::kMaxPending + 3; i++) log.add(dogFind(1, kNoon + i), true);
  CHECK_EQ(log.pendingCount(), FindLog::kMaxPending);
  CHECK_EQ(log.pending(0).atUtc, kNoon + 3);
}

TEST(finds_log_cat_shares_reset_each_day) {
  FindLog log;
  CHECK_EQ(log.sharesFound(100), 0);
  log.markShares(100, 0x1);
  log.markShares(100, 0x2);
  CHECK_EQ(log.sharesFound(100), 0x3);
  CHECK_EQ(log.sharesFound(101), 0);
  log.markShares(101, 0x1);
  CHECK_EQ(log.sharesFound(101), 0x1);
  CHECK_EQ(log.sharesFound(100), 0);
}

TEST(finds_log_round_trips_through_flash) {
  FindLog log;
  log.add(dogFind(14), true);
  log.add(catFind(9, 75), true);
  log.add(dogFind(3, 1000), false);
  log.markShares(20400, 0x7);
  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  size_t n = log.serialize(blob.data(), blob.size());
  CHECK(n > 0);
  FindLog back;
  CHECK(back.deserialize(blob.data(), n));
  CHECK_EQ(back.count(Pet::Dog, 14), 1);
  CHECK_EQ(back.count(Pet::Dog, 3), 1);
  CHECK_EQ(back.count(Pet::Cat, 9), 1);
  CHECK_EQ(back.last(Pet::Dog), 3);
  CHECK_EQ(back.last(Pet::Cat), 9);
  CHECK_EQ(back.sharesFound(20400), 0x7);
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(2));
  CHECK_EQ(back.pending(1).goalPct, 75);
  CHECK_EQ(back.pending(0).walkStart, kNoon - 1800);
  // Short of its rows, or the wrong magic: refused, and the log is untouched.
  CHECK(!back.deserialize(blob.data(), n - 1));
  blob[0] = 'X';
  CHECK(!back.deserialize(blob.data(), n));
  CHECK_EQ(back.count(Pet::Dog, 14), 1);
  // Too small a buffer writes nothing.
  CHECK_EQ(log.serialize(blob.data(), 10), static_cast<size_t>(0));
}

// Room in flash for 60 items a pet, so adding items never changes what the egg saves. A newer
// build's items (after a rollback to this one) are kept, but not shown or sent.
TEST(finds_log_keeps_room_for_more_items_and_keeps_ones_it_does_not_know) {
  FindLog log;
  log.add(dogFind(1), true);
  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  size_t n = log.serialize(blob.data(), blob.size());
  CHECK_EQ(n, static_cast<size_t>(4 + 2 * luna::kMaxItems * 2 + 2 + 4 + 1 + 4 + 1 + 11));
  // As a newer build with 21 dog items would have saved it: two of item 20, and the find waiting
  // to go up is one of them.
  const size_t counts = 4, head = 4 + 2 * luna::kMaxItems * 2 + 2 + 4 + 1 + 4 + 1;
  blob[counts + 20 * 2] = 2;
  blob[head + 8] = 20;
  FindLog back;
  CHECK(back.deserialize(blob.data(), n));
  CHECK_EQ(back.count(Pet::Dog, 20), 0);  // not one of this build's
  CHECK_EQ(back.kinds(Pet::Dog), 1);
  CHECK(!back.add(dogFind(20), true));
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(1));
  CHECK_EQ(back.sendableCount(Pet::Dog), static_cast<size_t>(0));  // nothing it can name
  // Saved again, it still has them for the newer build.
  std::vector<uint8_t> again(FindLog::kMaxBlobBytes);
  size_t m = back.serialize(again.data(), again.size());
  CHECK_EQ(m, n);
  CHECK(std::equal(blob.begin(), blob.begin() + static_cast<long>(n), again.begin()));
  // One past the room is refused.
  blob[head + 8] = luna::kMaxItems;
  CHECK(!back.deserialize(blob.data(), n));
}

// A cat's cute or silly find comes gold 1 time in 100 (Bryan, 7 December 2026: rarer than the star's
// 1 in 30); never a dog's, the star or the retired golden fish.
TEST(finds_a_gold_find_is_one_in_a_hundred_of_the_cats_treasures) {
  uint32_t state = 99991;
  auto next = [&]() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  };
  const int yarn = luna::itemIndex(Pet::Cat, "yarn_ball"), keys = luna::itemIndex(Pet::Cat, "keys");
  int gold = 0;
  const int n = 100000;
  for (int i = 0; i < n; i++) gold += luna::pickGold(Pet::Cat, i % 2 ? yarn : keys, next()) ? 1 : 0;
  CHECK(gold > n * 8 / 1000 && gold < n * 12 / 1000);
  CHECK(luna::pickGold(Pet::Cat, yarn, 0));
  CHECK(luna::pickGold(Pet::Cat, keys, 300));
  CHECK(!luna::pickGold(Pet::Cat, yarn, 1));
  for (const char* id : {"star", "golden_fish"}) CHECK(!luna::pickGold(Pet::Cat, luna::itemIndex(Pet::Cat, id), 0));
  CHECK(!luna::pickGold(Pet::Dog, 0, 0));
}

// A gold find counts apart from the plain ones, is new the first time either is found, goes up with
// "gold": true, and is saved in the layout a build from before gold finds reads, as an item that
// build doesn't know.
TEST(finds_log_keeps_gold_finds_apart) {
  const int yarn = luna::itemIndex(Pet::Cat, "yarn_ball");
  FindLog log;
  Find g = catFind(static_cast<uint8_t>(yarn), 25);
  g.gold = true;
  CHECK(log.add(g, true));                  // new: the first yarn, gold
  CHECK(!log.add(catFind(static_cast<uint8_t>(yarn), 50, kNoon + 1), true));
  CHECK_EQ(log.count(Pet::Cat, yarn), 1);
  CHECK_EQ(log.goldCount(Pet::Cat, yarn), 1);
  CHECK(log.found(Pet::Cat, yarn));
  CHECK_EQ(log.kinds(Pet::Cat), 1);
  Find star = catFind(static_cast<uint8_t>(luna::itemIndex(Pet::Cat, "star")), 75, kNoon + 2);
  star.gold = true;  // the star is counted as it always was
  log.add(star, true);
  CHECK_EQ(log.count(Pet::Cat, luna::itemIndex(Pet::Cat, "star")), 1);
  CHECK(!log.pending(2).gold);

  std::string json;
  luna::findsJson(log, Pet::Cat, 3, "dogtama-3580", json);
  JsonDocument doc;
  CHECK(!deserializeJson(doc, json));
  CHECK(doc[0]["gold"].as<bool>());
  CHECK(doc[1]["gold"].isNull());
  CHECK(doc[2]["gold"].isNull());

  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  const size_t n = log.serialize(blob.data(), blob.size());
  FindLog back;
  CHECK(back.deserialize(blob.data(), n));
  CHECK_EQ(back.goldCount(Pet::Cat, yarn), 1);
  CHECK_EQ(back.count(Pet::Cat, yarn), 1);
  CHECK(back.pending(0).gold);
  CHECK_EQ(back.pending(0).item, yarn);
  CHECK(!back.pending(1).gold);
  CHECK(!back.pending(2).gold);
  // Saved again, the same bytes.
  std::vector<uint8_t> again(FindLog::kMaxBlobBytes);
  CHECK_EQ(back.serialize(again.data(), again.size()), n);
  CHECK(std::equal(blob.begin(), blob.begin() + static_cast<long>(n), again.begin()));
}

// What is saved is one value no bigger than before gold finds (806 bytes: a build from before them
// reads it into a buffer that size, and Preferences::getBytes refuses a bigger value, which would
// start the egg with no finds at all), however many finds wait and however many are gold. A gold
// find is saved in it as the item kGoldSlot on from its own: to that build an item it doesn't know,
// which it keeps, in the counts and in the queue, and neither shows nor sends.
TEST(finds_log_stays_readable_by_a_build_from_before_gold_finds) {
  const int yarn = luna::itemIndex(Pet::Cat, "yarn_ball"), keys = luna::itemIndex(Pet::Cat, "keys");
  CHECK(luna::itemCount(Pet::Cat) <= FindLog::kGoldSlot);
  FindLog log;
  for (size_t i = 0; i < FindLog::kMaxPending; i++) {
    Find f = catFind(static_cast<uint8_t>(i % 2 ? yarn : keys), 25, kNoon + static_cast<uint32_t>(i));
    f.gold = true;
    log.add(f, true);
  }
  CHECK_EQ(FindLog::kMaxBlobBytes, static_cast<size_t>(806));
  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  CHECK_EQ(log.serialize(blob.data(), blob.size()), FindLog::kMaxBlobBytes);
  // As that build reads it: every count and row an item past the cat's own.
  const size_t counts = 4 + 2 * luna::kMaxItems, head = 4 + 2 * luna::kMaxItems * 2 + 2 + 4 + 1 + 4 + 1;
  CHECK_EQ(blob[counts + 2 * yarn], 0);
  CHECK_EQ(blob[counts + 2 * (FindLog::kGoldSlot + yarn)], 25);
  CHECK_EQ(blob[counts + 2 * (FindLog::kGoldSlot + keys)], 25);
  for (size_t i = 0; i < FindLog::kMaxPending; i++) {
    const uint8_t item = blob[head + i * 11 + 8];
    CHECK(item >= luna::itemCount(Pet::Cat) && item < luna::kMaxItems);
  }
  FindLog back;
  CHECK(back.deserialize(blob.data(), blob.size()));
  CHECK_EQ(back.pendingCount(), FindLog::kMaxPending);
  CHECK_EQ(back.sendableCount(Pet::Cat), FindLog::kMaxPending);
  for (size_t i = 0; i < FindLog::kMaxPending; i++) CHECK(back.pending(i).gold);
  CHECK_EQ(back.goldCount(Pet::Cat, yarn) + back.goldCount(Pet::Cat, keys), 50);
  CHECK_EQ(back.count(Pet::Cat, yarn), 0);
  CHECK_EQ(back.kinds(Pet::Cat), 2);
}

// A sync sends only the finds this build can name and takes only those: a newer build's stay queued,
// in order, for it.
TEST(finds_a_sync_takes_only_the_ones_it_can_name) {
  FindLog log;
  log.add(dogFind(1, kNoon), true);
  log.add(dogFind(2, kNoon + 1), true);
  log.add(dogFind(3, kNoon + 2), true);
  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  size_t n = log.serialize(blob.data(), blob.size());
  const size_t head = 4 + 2 * luna::kMaxItems * 2 + 2 + 4 + 1 + 4 + 1;
  blob[head + 8] = 20;  // the oldest is a newer build's item
  FindLog back;
  CHECK(back.deserialize(blob.data(), n));
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(3));
  CHECK_EQ(back.sendableCount(Pet::Dog), static_cast<size_t>(2));
  std::string out;
  luna::findsJson(back, Pet::Dog, 1, "dogtama-3588", out);  // the oldest one it can name
  JsonDocument doc;
  CHECK(!deserializeJson(doc, out));
  CHECK_EQ(doc.as<JsonArray>().size(), static_cast<size_t>(1));
  CHECK_EQ(std::string(doc[0]["item"].as<const char*>()), std::string(luna::itemAt(Pet::Dog, 2).id));
  luna::findsJson(back, Pet::Dog, back.sendableCount(Pet::Dog), "dogtama-3588", out);
  CHECK(!deserializeJson(doc, out));
  CHECK_EQ(doc.as<JsonArray>().size(), static_cast<size_t>(2));
  back.dropSent(Pet::Dog, 1);
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(2));
  CHECK_EQ(back.pending(0).item, 20);  // still there, still first
  CHECK_EQ(back.pending(1).item, 3);
  back.dropSent(Pet::Dog, 5);
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(1));
  CHECK_EQ(back.pending(0).item, 20);
  CHECK_EQ(back.sendableCount(Pet::Dog), static_cast<size_t>(0));
}

TEST(finds_items_are_about_half_fetch_toys_and_half_play_toys) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    int fetch[luna::kMaxItems], play[luna::kMaxItems];
    int nf = luna::toysFor(pet, luna::Use::Fetch, fetch), np = luna::toysFor(pet, luna::Use::Play, play);
    int order[luna::kMaxItems];
    CHECK_EQ(nf + np, luna::treasureOrder(pet, order));
    CHECK(nf >= 7 && nf <= 8);
    CHECK(np >= 7 && np <= 8);
    for (int i = 1; i < nf; i++) CHECK(fetch[i] > fetch[i - 1]);  // in TREASURES order
    for (int i = 0; i < np; i++) CHECK(luna::itemAt(pet, play[i]).use == luna::Use::Play);
  }
  // None is the game's own toy over again: the cat's feather is the wand's.
  CHECK_EQ(luna::itemIndex(Pet::Cat, "feather"), -1);
  CHECK_EQ(std::string(luna::ownToyLabel(Pet::Dog, luna::Use::Fetch)), std::string("BALL"));
  CHECK_EQ(std::string(luna::ownToyLabel(Pet::Dog, luna::Use::Play)), std::string("SQUEAKY"));
  CHECK_EQ(std::string(luna::ownToyLabel(Pet::Cat, luna::Use::Play)), std::string("FEATHER"));
}

TEST(finds_log_keeps_the_toy_picked_for_each_game) {
  const int stick = luna::itemIndex(Pet::Dog, "stick"), duck = luna::itemIndex(Pet::Dog, "squeaky_duck");
  const int yarn = luna::itemIndex(Pet::Cat, "yarn_ball");
  FindLog log;
  CHECK_EQ(log.toy(Pet::Dog, luna::Use::Fetch), luna::kNoToy);
  CHECK(!log.hasToys(Pet::Dog, luna::Use::Fetch));
  CHECK(!log.setToy(Pet::Dog, luna::Use::Fetch, stick));  // not found yet
  log.add(dogFind(stick), true);
  log.add(dogFind(duck), true);
  log.add(catFind(yarn, 25), true);
  CHECK(log.hasToys(Pet::Dog, luna::Use::Fetch));
  CHECK(!log.setToy(Pet::Dog, luna::Use::Fetch, duck));  // a play toy
  CHECK(!log.setToy(Pet::Dog, luna::Use::Play, 99));
  CHECK(log.setToy(Pet::Dog, luna::Use::Fetch, stick));
  CHECK(log.setToy(Pet::Dog, luna::Use::Play, duck));
  CHECK(log.setToy(Pet::Cat, luna::Use::Play, yarn));
  CHECK_EQ(log.toy(Pet::Dog, luna::Use::Fetch), stick);
  CHECK_EQ(log.toy(Pet::Cat, luna::Use::Fetch), luna::kNoToy);
  std::vector<uint8_t> blob(FindLog::kMaxBlobBytes);
  size_t n = log.serialize(blob.data(), blob.size());
  FindLog back;
  CHECK(back.deserialize(blob.data(), n));
  CHECK_EQ(back.toy(Pet::Dog, luna::Use::Fetch), stick);
  CHECK_EQ(back.toy(Pet::Dog, luna::Use::Play), duck);
  CHECK_EQ(back.toy(Pet::Cat, luna::Use::Play), yarn);
  CHECK_EQ(back.toy(Pet::Cat, luna::Use::Fetch), luna::kNoToy);
  CHECK(back.setToy(Pet::Dog, luna::Use::Fetch, luna::kNoToy));  // back to the ball
  CHECK_EQ(back.toy(Pet::Dog, luna::Use::Fetch), luna::kNoToy);
  CHECK_EQ(back.pendingCount(), static_cast<size_t>(3));  // the queue reads on after the toys
}

TEST(finds_json_has_walk_id_or_goal_pct) {
  FindLog log;
  log.add(dogFind(2, kNoon, kNoon - 1800), true);
  log.add(catFind(0, 50, kNoon + 60), true);
  std::string out;
  log.add(dogFind(3, kNoon + 120, kNoon + 60), true);
  luna::findsJson(log, Pet::Dog, 5, "dogtama-3588", out);  // only the dog's
  JsonDocument doc;
  CHECK(!deserializeJson(doc, out));
  JsonArray a = doc.as<JsonArray>();
  CHECK_EQ(a.size(), static_cast<size_t>(2));
  CHECK_EQ(std::string(a[0]["item"].as<const char*>()), std::string("pinecone"));
  CHECK_EQ(std::string(a[0]["at"].as<const char*>()), std::string("2026-11-10T16:00:00Z"));
  CHECK_EQ(std::string(a[0]["walk_id"].as<const char*>()), std::string("dogtama-3588-1794324600"));
  CHECK(a[0]["goal_pct"].isNull());
  luna::findsJson(log, Pet::Cat, 5, "dogtama-3588", out);
  CHECK(!deserializeJson(doc, out));
  a = doc.as<JsonArray>();
  CHECK_EQ(a.size(), static_cast<size_t>(1));
  CHECK_EQ(std::string(a[0]["item"].as<const char*>()), std::string("yarn_ball"));
  CHECK_EQ(a[0]["goal_pct"].as<int>(), 50);
  CHECK(a[0]["walk_id"].isNull());
  luna::findsJson(log, Pet::Dog, 1, "dogtama-3588", out);  // only the oldest n
  CHECK(!deserializeJson(doc, out));
  CHECK_EQ(doc.as<JsonArray>().size(), static_cast<size_t>(1));
  // A sync as the dog takes the dog's and leaves the cat's, in order.
  CHECK_EQ(log.sendableCount(Pet::Dog), static_cast<size_t>(2));
  log.dropSent(Pet::Dog, 2);
  CHECK_EQ(log.pendingCount(), static_cast<size_t>(1));
  CHECK(log.pending(0).pet == Pet::Cat);
  CHECK_EQ(log.sendableCount(Pet::Cat), static_cast<size_t>(1));
}

