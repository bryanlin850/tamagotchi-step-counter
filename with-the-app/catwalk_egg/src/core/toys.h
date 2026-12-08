// toys.h
// The cat's treasures as toys that get used up (Bryan, 26 November 2026; docs/v1-sync-contract.md,
// section 9). FETCH and PLAY start with a picker: his own toy (the ball, or the feather), which never
// runs out and gives no hearts, then the gold toys he has, then each of the game's treasures he has
// found, with how many are left (x0 once used up).
//
// A game is worth hearts on his mood bar once he has caught the toy (or brought it back) at least
// kMinCatches times; left sooner, nothing is used and nothing given. Each game gives at most
// kMaxGameHearts a day: the day's first treasure +1, a gold toy +3 (+2 after a treasure's +1), and
// everything after that +0. A toy that gives hearts is used up, one copy; one that gives +0 is kept.
//
// Every treasure has a gold version: 10 copies of it trade for one gold copy on TREASURES, free, and
// a find comes gold 1 time in 100 (finds.h's pickGold). The cat's star only comes in gold (it is
// found that way), and the golden fish he found before is a gold fish now (finds.h's goldSource).
//
// ToyBox keeps, in flash under a key of its own, how many of each item have been used and traded and
// how many gold copies used, the hearts each game has given today, and the uses and trades waiting to
// go up with the next sync ("toys" in the request). Copies left are worked out from FindLog's counts:
// what was found, less what was used, less 10 for each trade. Only a cat's: the dog's games are as
// they were.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "finds.h"
#include "game.h"

namespace luna {

constexpr int kMinCatches = 3;          // catches (or balls brought back) before a game counts
constexpr uint8_t kMaxGameHearts = 3;   // a game's hearts a day
constexpr int kTradeCopies = 10;        // treasures for one gold copy
constexpr uint8_t kGoldHearts = 3;      // a gold toy, the day's first in its game
constexpr int kNoCount = -1;            // his own toy: never runs out

// A toy for a game: his own (item kNoToy), or one of his items, plain or gold.
struct Toy {
  int8_t item = kNoToy;
  bool gold = false;
  bool own() const { return item < 0; }
  bool operator==(const Toy& o) const { return item == o.item && (item < 0 || gold == o.gold); }
  bool operator!=(const Toy& o) const { return !(*this == o); }
};

// What playing with `t` gives when the game has given `earned` hearts today: his own toy 0, gold the
// rest of the day's 3, a treasure 1 if it is the day's first.
uint8_t heartsFor(const Toy& t, uint8_t earned);

// A use or a trade, to go up with a sync.
struct ToyUse {
  uint32_t atUtc = 0;
  uint8_t item = 0;
  bool gold = false;
  bool trade = false;  // else played with
  GameKind game = GameKind::Fetch;
  uint8_t hearts = 0;
};

class ToyBox {
 public:
  static constexpr size_t kMaxPending = 50;  // the backend takes up to 50 a request
  static constexpr size_t kRowBytes = 7;
  static constexpr size_t kHeadBytes = 4 + 3 * kMaxItems * 2 + 4 + 2 + 1;
  static constexpr size_t kMaxBlobBytes = kHeadBytes + kMaxPending * kRowBytes;

  void clear() { *this = ToyBox(); }

  // Copies left: of a treasure (none of the star, which only comes in gold), and gold ones.
  int left(const FindLog& finds, int item) const;
  int goldLeft(const FindLog& finds, int item) const;
  // Has had a gold copy of it, used up or not: it stays on the picker, at x0.
  bool hadGold(const FindLog& finds, int item) const;
  // Of a toy: kNoCount for his own.
  int count(const FindLog& finds, const Toy& t) const;

  // Hearts the game has given on `day` (another day: none), and what `t` would give now.
  uint8_t hearts(int32_t day, GameKind game) const;
  uint8_t worth(const Toy& t, int32_t day, GameKind game) const { return heartsFor(t, hearts(day, game)); }
  // Both games' hearts on `day`, for his mood bar.
  uint8_t dayHearts(int32_t day) const { return hearts(day, GameKind::Fetch) + hearts(day, GameKind::Play); }

  // A game played to kMinCatches with `t`, ended at `atUtc` on `day`: the hearts it gave, its copy
  // used up when that is more than 0. Queued to go up when the clock is valid (a full queue drops
  // its oldest). 0, and nothing changes, for his own toy or one he has none of.
  uint8_t play(const FindLog& finds, const Toy& t, GameKind game, int32_t day, uint32_t atUtc, bool clockValid);

  // 10 copies of a treasure for one gold copy, when he has that many (tradable).
  bool canTrade(const FindLog& finds, int item) const;
  bool trade(const FindLog& finds, int item, uint32_t atUtc, bool clockValid);

  size_t pendingCount() const { return pending_; }
  const ToyUse& pending(size_t i) const { return queue_[i]; }
  void dropSent(size_t n);  // the oldest n, taken by a sync

  size_t serialize(uint8_t* out, size_t cap) const;
  bool deserialize(const uint8_t* in, size_t len);

 private:
  void queue(ToyUse u, bool clockValid);

  uint16_t used_[kMaxItems] = {};      // treasures played with, by item number
  uint16_t traded_[kMaxItems] = {};    // trades made, kTradeCopies each
  uint16_t goldUsed_[kMaxItems] = {};  // gold copies played with
  int32_t heartDay_ = -1;
  uint8_t hearts_[2] = {};             // [game] on heartDay_
  ToyUse queue_[kMaxPending];
  size_t pending_ = 0;
  uint32_t lastAtUtc_ = 0;           // the last use's time: each is a second after it (not saved)
};

// A treasure with a gold version to trade for: the cat's cute and silly ones. TREASURES shows its
// TRADE once he has found it, greyed until he has 10.
inline bool tradable(Pet pet, int item) { return canFindGold(pet, item); }

// The picker's toys for a game, in order: his own, the gold ones he has had, then each of the game's
// treasures he has found (one used up stays, at x0). Returns how many went into `out`.
int pickerToys(const FindLog& finds, const ToyBox& box, Use use, Toy out[], int cap);
// The game's treasures he hasn't found yet, plain or gold, in TREASURES order: the picker shows each
// as a ? after his toys, so he can see how many are left to find. Returns how many went into `out`.
int pickerMissing(const FindLog& finds, Use use, int out[], int cap);

// The request's "toys" part as JSON text, the oldest `n` waiting: [{"item", "gold", "use" ("play"
// or "trade"), "game" and "hearts" for a play, "at"}].
void toysJson(const ToyBox& box, size_t n, std::string& out);

}  // namespace luna
