#include <algorithm>
// A cat's toys (toys.h): what each gives, copies left, trades, the saved blob and the sync's rows.
#include <ArduinoJson.h>

#include "../catwalk_egg/src/core/ingest.h"
#include "../catwalk_egg/src/core/toys.h"
#include "../catwalk_egg/src/core/ui.h"
#include "check.h"

using namespace luna;

namespace {

constexpr uint32_t kAt = 1795000000;  // late November 2026
constexpr int32_t kDay = 20780;

int item(const char* id) { return itemIndex(Pet::Cat, id); }

FindLog finds(std::initializer_list<std::pair<const char*, int>> have) {
  FindLog log;
  uint32_t at = kAt - 100000;
  for (const auto& h : have)
    for (int i = 0; i < h.second; i++) {
      Find f;
      f.pet = Pet::Cat;
      f.item = static_cast<uint8_t>(item(h.first));
      f.atUtc = at++;
      log.add(f, false);
    }
  return log;
}

Toy plain(const char* id) { return Toy{static_cast<int8_t>(item(id)), false}; }
Toy gold(const char* id) { return Toy{static_cast<int8_t>(item(id)), true}; }

}  // namespace

TEST(toys_hearts_are_the_days_first_treasure_and_the_rest_of_three_for_gold) {
  CHECK_EQ(heartsFor(Toy{}, 0), 0);  // his own
  CHECK_EQ(heartsFor(plain("yarn_ball"), 0), 1);
  CHECK_EQ(heartsFor(plain("yarn_ball"), 1), 0);
  CHECK_EQ(heartsFor(gold("yarn_ball"), 0), 3);
  CHECK_EQ(heartsFor(gold("yarn_ball"), 1), 2);
  CHECK_EQ(heartsFor(gold("yarn_ball"), 2), 1);
  CHECK_EQ(heartsFor(gold("yarn_ball"), 3), 0);
  CHECK_EQ(heartsFor(plain("yarn_ball"), 3), 0);
  CHECK(Toy{} == (Toy{kNoToy, true}));  // his own, whatever the flag
  CHECK(plain("leaf") != gold("leaf"));
}

TEST(toys_copies_left_are_finds_less_uses_and_trades) {
  const FindLog log = finds({{"yarn_ball", 12}, {"leaf", 1}, {"golden_fish", 2}, {"star", 1}});
  ToyBox box;
  CHECK_EQ(box.left(log, item("yarn_ball")), 12);
  CHECK_EQ(box.goldLeft(log, item("yarn_ball")), 0);
  CHECK_EQ(box.left(log, item("fish")), 0);
  CHECK_EQ(box.goldLeft(log, item("fish")), 2);  // the golden fish he found
  CHECK_EQ(box.left(log, item("golden_fish")), 0);  // retired: its copies are the fish's
  CHECK_EQ(box.goldLeft(log, item("golden_fish")), 0);
  CHECK_EQ(box.left(log, item("star")), 0);  // only ever gold
  CHECK_EQ(box.goldLeft(log, item("star")), 1);
  CHECK_EQ(box.count(log, Toy{}), kNoCount);
  CHECK_EQ(box.left(log, -1), 0);
  CHECK_EQ(box.left(log, 99), 0);

  CHECK(!box.canTrade(log, item("leaf")));
  CHECK(!box.trade(log, item("leaf"), kAt, true));
  CHECK(!box.canTrade(log, item("star")));
  CHECK(box.canTrade(log, item("yarn_ball")));
  CHECK(box.trade(log, item("yarn_ball"), kAt, true));
  CHECK_EQ(box.left(log, item("yarn_ball")), 2);
  CHECK_EQ(box.goldLeft(log, item("yarn_ball")), 1);
  CHECK(!box.trade(log, item("yarn_ball"), kAt, true));  // 2 left
  CHECK_EQ(box.pendingCount(), 1u);
  CHECK(box.pending(0).trade);
  CHECK_EQ(box.pending(0).item, item("yarn_ball"));
}

TEST(toys_a_play_uses_a_copy_only_when_it_gives_hearts) {
  const FindLog log = finds({{"yarn_ball", 2}, {"leaf", 1}, {"golden_fish", 1}, {"star", 1}});
  ToyBox box;
  CHECK_EQ(box.play(log, Toy{}, GameKind::Play, kDay, kAt, true), 0);  // his own
  CHECK_EQ(box.pendingCount(), 0u);
  CHECK_EQ(box.play(log, plain("yarn_ball"), GameKind::Play, kDay, kAt, true), 1);
  CHECK_EQ(box.left(log, item("yarn_ball")), 1);
  CHECK_EQ(box.hearts(kDay, GameKind::Play), 1);
  CHECK_EQ(box.hearts(kDay, GameKind::Fetch), 0);
  CHECK_EQ(box.worth(plain("leaf"), kDay, GameKind::Play), 0);
  CHECK_EQ(box.play(log, plain("leaf"), GameKind::Play, kDay, kAt + 1, true), 0);  // kept
  CHECK_EQ(box.left(log, item("leaf")), 1);
  CHECK_EQ(box.play(log, gold("fish"), GameKind::Play, kDay, kAt + 2, true), 2);
  CHECK_EQ(box.goldLeft(log, item("fish")), 0);
  CHECK_EQ(box.hearts(kDay, GameKind::Play), 3);
  CHECK_EQ(box.play(log, gold("fish"), GameKind::Play, kDay, kAt + 3, true), 0);  // none left
  // FETCH counts its own; the day's hearts are both games'.
  CHECK_EQ(box.play(log, gold("star"), GameKind::Fetch, kDay, kAt + 4, true), 3);
  CHECK_EQ(box.dayHearts(kDay), 6);
  CHECK_EQ(box.goldLeft(log, item("star")), 0);
  CHECK(box.hadGold(log, item("star")));  // stays on the picker, at x0
  CHECK(!box.hadGold(log, item("leaf")));
  // The next day starts over.
  CHECK_EQ(box.dayHearts(kDay + 1), 0);
  CHECK_EQ(box.play(log, plain("leaf"), GameKind::Play, kDay + 1, kAt + 86400, true), 1);
  CHECK_EQ(box.dayHearts(kDay), 0);
  CHECK_EQ(box.pendingCount(), 4u);
  const ToyUse& u = box.pending(2);
  CHECK_EQ(u.item, item("star"));
  CHECK(u.gold && !u.trade && u.game == GameKind::Fetch);
  CHECK_EQ(u.hearts, 3);
  CHECK_EQ(u.atUtc, kAt + 4);
}

TEST(toys_an_unset_clock_counts_but_sends_nothing_and_a_full_queue_drops_its_oldest) {
  const FindLog log = finds({{"yarn_ball", 60}});
  ToyBox box;
  CHECK_EQ(box.play(log, plain("yarn_ball"), GameKind::Play, -1, 0, false), 1);
  CHECK_EQ(box.left(log, item("yarn_ball")), 59);
  CHECK_EQ(box.pendingCount(), 0u);  // its time would be on the wrong timeline
  for (int d = 0; d < 55; d++) box.play(log, plain("yarn_ball"), GameKind::Play, kDay + d, kAt + 86400 * d, true);
  CHECK_EQ(box.pendingCount(), ToyBox::kMaxPending);
  CHECK_EQ(box.pending(0).atUtc, kAt + 86400 * 5);
  box.dropSent(10);
  CHECK_EQ(box.pendingCount(), ToyBox::kMaxPending - 10);
  CHECK_EQ(box.pending(0).atUtc, kAt + 86400 * 15);
  box.dropSent(100);
  CHECK_EQ(box.pendingCount(), 0u);
}

TEST(toys_two_trades_in_one_second_are_a_second_apart) {
  const FindLog log = finds({{"yarn_ball", 25}});
  ToyBox box;
  CHECK(box.trade(log, item("yarn_ball"), kAt, true));
  CHECK(box.trade(log, item("yarn_ball"), kAt, true));  // TRADE tapped twice in the same second
  CHECK_EQ(box.pendingCount(), 2u);
  CHECK_EQ(box.pending(0).atUtc, kAt);
  CHECK_EQ(box.pending(1).atUtc, kAt + 1);  // the backend keeps both
  box.dropSent(2);
  CHECK(!box.trade(log, item("yarn_ball"), kAt, true));  // 5 left: no third
  CHECK_EQ(box.play(log, plain("yarn_ball"), GameKind::Play, kDay, kAt, true), 1);
  CHECK_EQ(box.pending(0).atUtc, kAt + 2);  // still after the last, though it was sent
}

TEST(toys_round_trip_through_flash) {
  const FindLog log = finds({{"yarn_ball", 20}, {"golden_fish", 2}});
  ToyBox box;
  box.trade(log, item("yarn_ball"), kAt, true);
  box.play(log, plain("yarn_ball"), GameKind::Play, kDay, kAt + 1, true);
  box.play(log, gold("fish"), GameKind::Play, kDay, kAt + 2, true);
  box.play(log, gold("yarn_ball"), GameKind::Fetch, kDay, kAt + 3, true);
  uint8_t blob[ToyBox::kMaxBlobBytes];
  CHECK_EQ(box.serialize(blob, sizeof(blob) - 1), 0u);  // too small
  const size_t n = box.serialize(blob, sizeof(blob));
  CHECK_EQ(n, ToyBox::kHeadBytes + 4 * ToyBox::kRowBytes);
  ToyBox back;
  CHECK(back.deserialize(blob, n));
  CHECK_EQ(back.left(log, item("yarn_ball")), 9);
  CHECK_EQ(back.goldLeft(log, item("yarn_ball")), 0);
  CHECK_EQ(back.goldLeft(log, item("fish")), 1);
  CHECK_EQ(back.hearts(kDay, GameKind::Play), 3);
  CHECK_EQ(back.hearts(kDay, GameKind::Fetch), 3);
  CHECK_EQ(back.pendingCount(), 4u);
  for (size_t i = 0; i < 4; i++) {
    CHECK_EQ(back.pending(i).atUtc, box.pending(i).atUtc);
    CHECK_EQ(back.pending(i).item, box.pending(i).item);
    CHECK_EQ(back.pending(i).gold, box.pending(i).gold);
    CHECK_EQ(back.pending(i).trade, box.pending(i).trade);
    CHECK(back.pending(i).game == box.pending(i).game);
    CHECK_EQ(back.pending(i).hearts, box.pending(i).hearts);
  }
  // Bad blobs leave it as it was.
  ToyBox kept = back;
  CHECK(!kept.deserialize(blob, n - 1));
  blob[0] = 'X';
  CHECK(!kept.deserialize(blob, n));
  CHECK_EQ(kept.pendingCount(), 4u);
  ToyBox empty;
  const size_t e = empty.serialize(blob, sizeof(blob));
  CHECK_EQ(e, ToyBox::kHeadBytes);
  CHECK(back.deserialize(blob, e));
  CHECK_EQ(back.pendingCount(), 0u);
  CHECK_EQ(back.hearts(kDay, GameKind::Play), 0);
}

TEST(toys_picker_is_his_own_then_gold_then_the_games_treasures) {
  const FindLog log = finds({{"yarn_ball", 11}, {"leaf", 1}, {"keys", 1}, {"golden_fish", 1}, {"star", 1}});
  ToyBox box;
  box.trade(log, item("yarn_ball"), kAt, true);
  Toy out[kMaxItems * 2 + 1];
  int n = pickerToys(log, box, Use::Play, out, kMaxItems * 2 + 1);
  CHECK_EQ(n, 5);
  CHECK(out[0] == Toy{});
  CHECK(out[1] == gold("yarn_ball"));
  CHECK(out[2] == gold("fish"));
  CHECK(out[3] == plain("yarn_ball"));
  CHECK(out[4] == plain("leaf"));
  n = pickerToys(log, box, Use::Fetch, out, kMaxItems * 2 + 1);
  CHECK_EQ(n, 3);
  CHECK(out[1] == gold("star"));
  CHECK(out[2] == plain("keys"));
  // Never the golden fish itself, and never more than there is room for.
  for (Use use : {Use::Fetch, Use::Play}) {
    n = pickerToys(log, box, use, out, kMaxItems * 2 + 1);
    for (int i = 0; i < n; i++) CHECK(out[i].item != item("golden_fish"));
  }
  CHECK_EQ(pickerToys(log, box, Use::Play, out, 2), 2);
}

// A gold find is a gold copy, as a trade's is, and leaves the plain ones as they were.
TEST(toys_a_gold_find_is_a_gold_copy) {
  FindLog log = finds({{"toy_mouse", 2}});
  Find f;
  f.pet = Pet::Cat;
  f.item = static_cast<uint8_t>(item("toy_mouse"));
  f.atUtc = kAt;
  f.goalPct = 25;
  f.gold = true;
  log.add(f, true);
  ToyBox box;
  CHECK_EQ(box.left(log, item("toy_mouse")), 2);
  CHECK_EQ(box.goldLeft(log, item("toy_mouse")), 1);
  CHECK_EQ(box.play(log, gold("toy_mouse"), GameKind::Fetch, kDay, kAt + 10, true), 3);
  CHECK_EQ(box.goldLeft(log, item("toy_mouse")), 0);
  CHECK(box.hadGold(log, item("toy_mouse")));
}

// After his toys, a ? for each of the game's treasures he hasn't found at all, plain or gold.
TEST(toys_picker_misses_the_games_treasures_not_found_yet) {
  FindLog log = finds({{"yarn_ball", 1}, {"golden_fish", 1}});
  Find f;
  f.pet = Pet::Cat;
  f.item = static_cast<uint8_t>(item("butterfly"));
  f.atUtc = kAt;
  f.goalPct = 25;
  f.gold = true;
  log.add(f, true);
  int out[kMaxItems];
  int toys[kMaxItems];
  const int all = toysFor(Pet::Cat, Use::Play, toys);
  const int n = pickerMissing(log, Use::Play, out, kMaxItems);
  CHECK_EQ(n, all - 3);  // not the yarn, the butterfly (gold) or the fish (its golden fish)
  for (int i = 0; i < n; i++) {
    CHECK(out[i] != item("yarn_ball") && out[i] != item("butterfly") && out[i] != item("fish"));
    CHECK(out[i] != item("golden_fish"));
  }
  CHECK_EQ(pickerMissing(log, Use::Fetch, out, kMaxItems), toysFor(Pet::Cat, Use::Fetch, toys));  // the star too
  CHECK_EQ(pickerMissing(log, Use::Play, out, 2), 2);
}

TEST(toys_json_is_the_requests_toys) {
  const FindLog log = finds({{"yarn_ball", 11}, {"star", 1}});
  ToyBox box;
  box.trade(log, item("yarn_ball"), 1795000000, true);
  box.play(log, gold("star"), GameKind::Fetch, kDay, 1795000060, true);
  std::string out;
  toysJson(box, box.pendingCount(), out);
  JsonDocument d;
  CHECK(deserializeJson(d, out) == DeserializationError::Ok);
  CHECK_EQ(d.size(), 2u);
  CHECK_EQ(d[0]["item"].as<std::string>(), std::string("yarn_ball"));
  CHECK(!d[0]["gold"].as<bool>());
  CHECK_EQ(d[0]["use"].as<std::string>(), std::string("trade"));
  CHECK(d[0]["game"].isNull());
  CHECK(d[0]["hearts"].isNull());
  CHECK_EQ(d[0]["at"].as<std::string>(), std::string("2026-11-18T11:06:40Z"));
  CHECK_EQ(d[1]["item"].as<std::string>(), std::string("star"));
  CHECK(d[1]["gold"].as<bool>());
  CHECK_EQ(d[1]["use"].as<std::string>(), std::string("play"));
  CHECK_EQ(d[1]["game"].as<std::string>(), std::string("fetch"));
  CHECK_EQ(d[1]["hearts"].as<int>(), 3);
  toysJson(box, 1, out);
  CHECK(deserializeJson(d, out) == DeserializationError::Ok);
  CHECK_EQ(d.size(), 1u);
  toysJson(ToyBox(), 50, out);
  CHECK_EQ(out, std::string("[]"));
}

TEST(toys_go_in_the_request_and_their_answer_is_read) {
  std::string body;
  IngestRequest req{"dogtama-4b8c", "0.3.2", -1, nullptr, 0};
  req.toys = R"([{"item":"yarn_ball","gold":false,"use":"trade","at":"2026-11-18T11:06:40Z"}])";
  buildIngestBody(req, body);
  JsonDocument d;
  CHECK(deserializeJson(d, body) == DeserializationError::Ok);
  CHECK_EQ(d["toys"].size(), 1u);
  CHECK_EQ(d["toys"][0]["use"].as<std::string>(), std::string("trade"));
  req.toys.clear();
  buildIngestBody(req, body);
  CHECK(body.find("\"toys\"") == std::string::npos);

  IngestResponse r;
  CHECK(parseIngestResponse(R"({"accepted":[],"rejected":[],"rejected_toys":[{"index":0,"reason":"unknown item"}]})", r));
  CHECK(r.toysAnswered);
  CHECK_EQ(r.rejectedToys, 1u);
  CHECK(parseIngestResponse(R"({"accepted":[],"rejected":[]})", r));
  CHECK(!r.toysAnswered);  // an older backend: they stay on the egg
}

TEST(a_cats_treasures_stay_in_the_usual_order) {
  // In treasureOrder, whatever he has of each (Bryan, 8 December 2026: not most to least after all);
  // the dog's too.
  const int yarn = itemIndex(Pet::Cat, "yarn_ball"), leaf = itemIndex(Pet::Cat, "leaf"),
            star = itemIndex(Pet::Cat, "star");
  TreasuresView v;
  v.cat = true;
  v.counts[yarn] = 3, v.left[yarn] = 2, v.gold[yarn] = 1;
  v.counts[leaf] = 5, v.left[leaf] = 5;
  v.counts[star] = 1, v.gold[star] = 3;
  int order[kMaxItems], base[kMaxItems];
  const int n = treasuresShown(Pet::Cat, v, order);
  CHECK_EQ(n, treasureOrder(Pet::Cat, base));
  for (int k = 0; k < n; k++) CHECK_EQ(order[k], base[k]);
  TreasuresView dog;
  dog.counts[2] = 9;
  const int dogs = treasuresShown(Pet::Dog, dog, order);
  CHECK_EQ(dogs, treasureOrder(Pet::Dog, base));
  for (int k = 0; k < dogs; k++) CHECK_EQ(order[k], base[k]);
}
