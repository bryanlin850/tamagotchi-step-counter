// finds.h
// Found items (docs/v1-sync-contract.md, section 9): the dog finds something after every walk the
// egg keeps (30 s or more), the cat each time the day's steps cross 25, 50, 75 and 100 % of the
// goal. 15 items per pet for now: 8 cute ones, 6 silly ones and one rare golden one. A cute item
// comes two times in three, a silly one most of the rest, a rare one 1 time in 30, and never the
// same item twice running. Each kind's items are equally likely, whatever the pet already has.
//
// The cat's treasures have gold versions (toys.h, Bryan, 26 November 2026): his old rare one, the
// golden fish, is now the fish's gold version and is no longer found (Rarity::Retired: kept in the
// list, so its number and the finds saved under it stay, and counted as gold fish). His rare one is
// the golden star, which only comes in gold. And any of his cute or silly finds is a gold copy of it
// 1 time in kGoldFindOdds (Bryan, 7 December 2026: rarer than the star's 1 in 30).
//
// More items can come later (Bryan, 2026-11-11): each goes on the end of its pet's list, so an
// item's number never changes, and that number is what the egg saves. TREASURES shows the items
// by rarity, 15 to a page, with arrows to the other pages once there are more than 15.
//
// Each item is also a toy, for FETCH or for PLAY, about half each for both pets. A game starts with
// its own toy (the ball; the dog's squeaky bone or the cat's feather) and, once the pet has found
// any of that game's toys, the one picked on its TOYS page.
//
// FindLog keeps, in flash, how many of each item the pet has found (the TREASURES screen), the
// last item (so the next differs), which goal shares the cat has found something for today, the toy
// picked for each game, and the finds waiting to go up with the next sync ("finds" in the request).
// A find made while the clock is unset is counted but never sent: its time would be on the wrong
// timeline.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "device_config.h"

namespace luna {

// Retired: never found again and not on TREASURES; its finds count as another item's gold copies
// (goldSource).
enum class Rarity : uint8_t { Cute, Silly, Rare, Retired };
// The game an item is a toy in: thrown and brought back, or dangled on a string.
enum class Use : uint8_t { Fetch, Play };

struct Item {
  const char* id;     // the backend's name for it: 1-32 lower-case letters, digits and _
  const char* name;   // on the card: "A PINECONE!"
  const char* label;  // on TREASURES, at most 10 characters: "PINECONE"
  Rarity rarity;
  Use use;
};

// Room for each pet's items in what the egg saves, so the saved layout never changes as items
// are added: four TREASURES pages. Past that, more items need a new key in flash.
constexpr int kMaxItems = 60;
// How many items the pet has now: the dog 15, the cat 16 (his golden fish retired, the star added).
int itemCount(Pet pet);
// The pet's items by number, in the order they were added (the art's frame order too), a dog's for
// Pet::Dog and Pet::Unset. An index the pet has no item for gives its first.
const Item& itemAt(Pet pet, int index);
int itemIndex(Pet pet, const char* id);  // -1 when the pet has no such item
// The pet's items in TREASURES order: cute, silly, then rare, each by number; never a retired one.
// Returns how many.
int treasureOrder(Pet pet, int out[kMaxItems]);
// The retired item whose finds count as gold copies of `item` (the cat's golden fish for his fish),
// or -1.
int goldSource(Pet pet, int item);

// A game's toys: kNoToy, its own, then the pet's items for it in TREASURES order. Returns how many
// items went into `out`.
constexpr int kNoToy = -1;
int toysFor(Pet pet, Use use, int out[kMaxItems]);
// The game's own toy, on its TOYS page: "BALL", "SQUEAKY", "FEATHER".
const char* ownToyLabel(Pet pet, Use use);

// The pet's next find from a uniformly random 32-bit number, never `last` (-1 = no last item).
int pickItem(Pet pet, int last, uint32_t random);
// Whether a find of `item` comes gold, from another uniformly random 32-bit number: a cat's cute or
// silly one, 1 time in kGoldFindOdds. Never a dog's, the star (always gold) or a retired item.
constexpr uint32_t kGoldFindOdds = 100;
bool canFindGold(Pet pet, int item);
bool pickGold(Pet pet, int item, uint32_t random);

// The cat's shares of the day's goal, as bits: 25 % is bit 0 ... 100 % bit 3.
constexpr int kGoalShares = 4;
inline uint8_t goalPctOfShare(int share) { return static_cast<uint8_t>(25 * (share + 1)); }
// The shares the day's steps have reached, as bits. 0 with no goal.
uint8_t sharesReached(uint32_t steps, uint32_t goal);

struct Find {
  uint32_t atUtc = 0;      // when, UTC epoch
  uint32_t walkStart = 0;  // a dog's: the walk that found it (its start, so its walk_id); 0 = none
  uint8_t item = 0;
  uint8_t goalPct = 0;     // a cat's: 25, 50, 75 or 100; 0 = none
  Pet pet = Pet::Dog;
  bool gold = false;       // a cat's gold copy of a cute or silly item (pickGold)
};

class FindLog {
 public:
  static constexpr size_t kMaxPending = 50;  // the backend takes up to 50 a request
  // What is saved is one value, in the layout from before gold finds and never bigger than it was
  // then, so a build from before them (after a rollback) reads it whole, and one write saves a find
  // with its gold: a restart in the middle can't keep one without the other. A cat's gold copy of
  // item i is saved as his item kGoldSlot + i, in the counts and in the waiting finds. To a build
  // from before gold finds that is an item it doesn't know: kept, not shown and not sent, for a
  // build that does. So a cat has room for kGoldSlot items, not kMaxItems.
  static constexpr int kGoldSlot = kMaxItems / 2;
  static constexpr size_t kMaxBlobBytes = 4 + 2 * kMaxItems * 2 + 2 + 4 + 1 + 4 + 1 + kMaxPending * 11;

  void clear();

  // A find: counted, remembered as the last, and queued to go up when the clock is valid (a full
  // queue drops its oldest). True the first time this item is found, plain or gold.
  bool add(const Find& f, bool clockValid);
  uint16_t count(Pet pet, int item) const;      // plain ones
  uint16_t goldCount(Pet pet, int item) const;  // gold ones (pickGold): the cat's only
  // Found at all: plain, gold, or (the fish) its gold source.
  bool found(Pet pet, int item) const;
  // How many of TREASURES' items it has found: an item counts once it or its gold source is found.
  int kinds(Pet pet) const;
  int last(Pet pet) const;   // -1 = none yet

  // The toy picked for a game: kNoToy for its own, or an item of that game's the pet has found.
  int toy(Pet pet, Use use) const;
  // False, and nothing changes, for an item that isn't one of the game's or hasn't been found.
  bool setToy(Pet pet, Use use, int item);
  bool hasToys(Pet pet, Use use) const;  // any of the game's found yet

  // The cat's day: the shares found so far today. Another day has none.
  uint8_t sharesFound(int32_t day) const { return day == shareDay_ ? shares_ : 0; }
  void markShares(int32_t day, uint8_t shares);

  size_t pendingCount() const { return pending_; }
  const Find& pending(size_t i) const { return queue_[i]; }
  void dropPending(size_t n);  // the oldest n
  // The ones a sync sends: the pet's (the egg's pet now), of items this build can name. The others
  // wait, in order, for the egg to be that pet again or for a newer build.
  size_t sendableCount(Pet pet) const;
  void dropSent(Pet pet, size_t n);  // the oldest n of those, taken by a sync

  size_t serialize(uint8_t* out, size_t cap) const;
  bool deserialize(const uint8_t* in, size_t len);

 private:
  // By item number; ones this build doesn't know are kept. The cat's from kGoldSlot on are his gold
  // finds of the item that many before.
  uint16_t counts_[2][kMaxItems] = {};
  int8_t last_[2] = {-1, -1};
  int32_t shareDay_ = -1;
  uint8_t shares_ = 0;
  int8_t toys_[2][2] = {{kNoToy, kNoToy}, {kNoToy, kNoToy}};  // [pet][use]
  Find queue_[kMaxPending];
  size_t pending_ = 0;
};

// A find's reveal on the screen (game_screens.cpp): the find clip, then the present clip, then the
// card, which stays until a tap. The dog's are stand-ins; the cat's are Waymond's, and his find clip
// is twice as long: he digs for it, then holds it up from the start of his present clip.
constexpr uint32_t kFindClipMs = 1440;     // 16 frames x 90 ms
constexpr uint32_t kFindHeldFromMs = 990;  // the item is in its mouth from frame 12
constexpr uint32_t kCatFindClipMs = 2880;  // 32 frames x 90 ms
constexpr uint32_t kPresentClipMs = 1440;  // 12 frames x 120 ms
constexpr uint32_t kFindCardMs = kFindClipMs + kPresentClipMs;
constexpr uint32_t findClipMs(Pet p) { return p == Pet::Cat ? kCatFindClipMs : kFindClipMs; }
constexpr uint32_t findHeldFromMs(Pet p) { return p == Pet::Cat ? kCatFindClipMs : kFindHeldFromMs; }
constexpr uint32_t findCardMs(Pet p) { return findClipMs(p) + kPresentClipMs; }

// The request's "finds" part as JSON text, the oldest `n` of the pet's sendable finds: [{"item",
// "at", and "walk_id" or "goal_pct", and "gold": true for a gold one}]. The caller puts it in the body.
void findsJson(const FindLog& log, Pet pet, size_t n, const char* deviceId, std::string& out);

}  // namespace luna
