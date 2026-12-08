#include "finds.h"

#include <ArduinoJson.h>
#include <string.h>

#include "civil_time.h"
#include "walk.h"

namespace luna {

namespace {

// By number, the art's frame order (art/items/items.py): 8 cute, 6 silly, 1 rare to start with. A
// new item goes on the end, whatever its rarity, so no item's number changes. About half of each
// pet's are fetch toys (things to carry back) and half play toys (things that dangle well from a
// string).
constexpr Item kDogItems[] = {
    {"stick", "A STICK!", "STICK", Rarity::Cute, Use::Fetch},
    {"bone", "A BONE!", "BONE", Rarity::Cute, Use::Fetch},
    {"pinecone", "A PINECONE!", "PINECONE", Rarity::Cute, Use::Fetch},
    {"acorn", "AN ACORN!", "ACORN", Rarity::Cute, Use::Fetch},
    {"autumn_leaf", "A LEAF!", "LEAF", Rarity::Cute, Use::Play},
    {"feather", "A FEATHER!", "FEATHER", Rarity::Cute, Use::Play},
    {"daisy", "A DAISY!", "DAISY", Rarity::Cute, Use::Play},
    {"squeaky_duck", "A SQUEAKY DUCK!", "DUCK", Rarity::Cute, Use::Play},
    {"lost_sock", "A LOST SOCK!", "SOCK", Rarity::Silly, Use::Play},
    {"sneaker", "A SNEAKER!", "SNEAKER", Rarity::Silly, Use::Fetch},
    {"pizza_slice", "PIZZA!", "PIZZA", Rarity::Silly, Use::Fetch},
    {"tv_remote", "THE TV REMOTE!", "REMOTE", Rarity::Silly, Use::Fetch},
    {"rubber_chicken", "A RUBBER CHICKEN!", "CHICKEN", Rarity::Silly, Use::Play},
    {"mitten", "A MITTEN!", "MITTEN", Rarity::Silly, Use::Play},
    {"golden_bone", "THE GOLDEN BONE!", "GOLD BONE", Rarity::Rare, Use::Fetch},
};

constexpr Item kCatItems[] = {
    {"yarn_ball", "A BALL OF YARN!", "YARN", Rarity::Cute, Use::Play},
    {"toy_mouse", "A TOY MOUSE!", "MOUSE", Rarity::Cute, Use::Fetch},
    {"butterfly", "A BUTTERFLY!", "BUTTERFLY", Rarity::Cute, Use::Play},
    {"hair_tie", "A HAIR TIE!", "HAIR TIE", Rarity::Cute, Use::Fetch},
    {"bottle_cap", "A BOTTLE CAP!", "CAP", Rarity::Cute, Use::Fetch},
    {"jingle_bell", "A JINGLE BELL!", "BELL", Rarity::Cute, Use::Play},
    {"leaf", "A LEAF!", "LEAF", Rarity::Cute, Use::Play},
    {"catnip", "CATNIP!", "CATNIP", Rarity::Cute, Use::Play},
    {"lost_sock", "A LOST SOCK!", "SOCK", Rarity::Silly, Use::Play},
    {"fish", "A WHOLE FISH!", "FISH", Rarity::Silly, Use::Play},
    {"keys", "YOUR KEYS!", "KEYS", Rarity::Silly, Use::Fetch},
    {"pen_cap", "A PEN CAP!", "PEN CAP", Rarity::Silly, Use::Fetch},
    {"receipt", "AN OLD RECEIPT!", "RECEIPT", Rarity::Silly, Use::Fetch},
    {"earbud", "AN EARBUD!", "EARBUD", Rarity::Silly, Use::Fetch},
    {"golden_fish", "THE GOLDEN FISH!", "GOLD FISH", Rarity::Retired, Use::Play},  // the fish's gold now
    {"star", "THE GOLDEN STAR!", "STAR", Rarity::Rare, Use::Fetch},              // only ever gold
};

constexpr int kDogCount = sizeof(kDogItems) / sizeof(kDogItems[0]);
constexpr int kCatCount = sizeof(kCatItems) / sizeof(kCatItems[0]);
static_assert(kDogCount <= kMaxItems && kCatCount <= FindLog::kGoldSlot, "more items than the saved layout has room for");
constexpr uint8_t kMagic[4] = {'L', 'F', 'D', 2};  // the last byte is the format version
constexpr size_t kRowBytes = 11;


int petSlot(Pet p) { return p == Pet::Cat ? 1 : 0; }

void put32(uint8_t*& p, uint32_t v) {
  for (int i = 0; i < 4; i++) *p++ = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t get32(const uint8_t*& p) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(*p++) << (8 * i);
  return v;
}
void put16(uint8_t*& p, uint16_t v) {
  *p++ = static_cast<uint8_t>(v);
  *p++ = static_cast<uint8_t>(v >> 8);
}
uint16_t get16(const uint8_t*& p) {
  uint16_t v = static_cast<uint16_t>(p[0] | p[1] << 8);
  p += 2;
  return v;
}

}  // namespace

int itemCount(Pet pet) { return pet == Pet::Cat ? kCatCount : kDogCount; }

const Item& itemAt(Pet pet, int index) {
  if (index < 0 || index >= itemCount(pet)) index = 0;
  return pet == Pet::Cat ? kCatItems[index] : kDogItems[index];
}

int itemIndex(Pet pet, const char* id) {
  for (int i = 0; i < itemCount(pet); i++)
    if (strcmp(itemAt(pet, i).id, id) == 0) return i;
  return -1;
}

int treasureOrder(Pet pet, int out[kMaxItems]) {
  int n = 0;
  for (Rarity r : {Rarity::Cute, Rarity::Silly, Rarity::Rare})
    for (int i = 0; i < itemCount(pet); i++)
      if (itemAt(pet, i).rarity == r) out[n++] = i;
  return n;
}

int goldSource(Pet pet, int item) {
  if (pet != Pet::Cat || item != itemIndex(Pet::Cat, "fish")) return -1;
  return itemIndex(Pet::Cat, "golden_fish");
}

int toysFor(Pet pet, Use use, int out[kMaxItems]) {
  int order[kMaxItems];
  int all = treasureOrder(pet, order), n = 0;
  for (int i = 0; i < all; i++)
    if (itemAt(pet, order[i]).use == use) out[n++] = order[i];
  return n;
}

const char* ownToyLabel(Pet pet, Use use) {
  if (use == Use::Fetch) return "BALL";
  return pet == Pet::Cat ? "FEATHER" : "SQUEAKY";
}

int pickItem(Pet pet, int last, uint32_t random) {
  // The low bits pick the kind (out of 3,000: 100 rare, 2,000 cute, 900 silly), the high bits the
  // item within it, by number and never `last`. A kind with nothing else in it (the golden one just
  // found) gives a cute one. A retired item is never found.
  const uint32_t roll = random % 3000;
  const Rarity kind = roll < 100 ? Rarity::Rare : roll < 2100 ? Rarity::Cute : Rarity::Silly;
  int pool[kMaxItems];
  auto gather = [&](Rarity r) {
    int n = 0;
    for (int i = 0; i < itemCount(pet); i++)
      if (itemAt(pet, i).rarity == r && i != last) pool[n++] = i;
    return n;
  };
  int n = gather(kind);
  if (n == 0) n = gather(Rarity::Cute);
  if (n == 0) return 0;
  return pool[(random >> 16) % static_cast<uint32_t>(n)];
}

bool canFindGold(Pet pet, int item) {
  if (pet != Pet::Cat || item < 0 || item >= itemCount(pet)) return false;
  const Rarity r = itemAt(pet, item).rarity;
  return r == Rarity::Cute || r == Rarity::Silly;
}

bool pickGold(Pet pet, int item, uint32_t random) { return canFindGold(pet, item) && random % kGoldFindOdds == 0; }

uint8_t sharesReached(uint32_t steps, uint32_t goal) {
  if (goal == 0) return 0;
  uint8_t bits = 0;
  for (int s = 0; s < kGoalShares; s++)
    if (static_cast<uint64_t>(steps) * 100 >= static_cast<uint64_t>(goal) * goalPctOfShare(s)) bits |= 1 << s;
  return bits;
}

void FindLog::clear() { *this = FindLog(); }

bool FindLog::add(const Find& f, bool clockValid) {
  if (f.item >= itemCount(f.pet)) return false;
  int slot = petSlot(f.pet);
  const bool gold = f.gold && canFindGold(f.pet, f.item);
  bool first = !found(f.pet, f.item);
  uint16_t& n = counts_[slot][gold ? kGoldSlot + f.item : f.item];
  if (n < UINT16_MAX) n++;
  last_[slot] = static_cast<int8_t>(f.item);
  if (clockValid && f.atUtc >= kEarliestValidEpoch) {
    if (pending_ == kMaxPending) dropPending(1);
    queue_[pending_] = f;
    queue_[pending_++].gold = gold;
  }
  return first;
}

uint16_t FindLog::count(Pet pet, int item) const {
  return item >= 0 && item < itemCount(pet) ? counts_[petSlot(pet)][item] : 0;
}

uint16_t FindLog::goldCount(Pet pet, int item) const {
  return pet == Pet::Cat && item >= 0 && item < itemCount(pet) ? counts_[petSlot(pet)][kGoldSlot + item] : 0;
}

bool FindLog::found(Pet pet, int item) const {
  return count(pet, item) || goldCount(pet, item) || count(pet, goldSource(pet, item));
}

int FindLog::kinds(Pet pet) const {
  int order[kMaxItems];
  const int items = treasureOrder(pet, order);
  int n = 0;
  for (int i = 0; i < items; i++) n += found(pet, order[i]) ? 1 : 0;
  return n;
}

int FindLog::last(Pet pet) const { return last_[petSlot(pet)]; }

int FindLog::toy(Pet pet, Use use) const {
  int t = toys_[petSlot(pet)][static_cast<int>(use)];
  return t >= 0 && t < itemCount(pet) && itemAt(pet, t).use == use && count(pet, t) ? t : kNoToy;
}

bool FindLog::setToy(Pet pet, Use use, int item) {
  if (item != kNoToy && (item < 0 || item >= itemCount(pet) || itemAt(pet, item).use != use || !count(pet, item)))
    return false;
  toys_[petSlot(pet)][static_cast<int>(use)] = static_cast<int8_t>(item);
  return true;
}

bool FindLog::hasToys(Pet pet, Use use) const {
  for (int i = 0; i < itemCount(pet); i++)
    if (itemAt(pet, i).use == use && count(pet, i)) return true;
  return false;
}

void FindLog::markShares(int32_t day, uint8_t shares) {
  if (day != shareDay_) {
    shareDay_ = day;
    shares_ = 0;
  }
  shares_ |= shares;
}

void FindLog::dropPending(size_t n) {
  if (n >= pending_) {
    pending_ = 0;
    return;
  }
  memmove(queue_, queue_ + n, (pending_ - n) * sizeof(Find));
  pending_ -= n;
}

static bool sendable(const Find& f, Pet pet) { return f.pet == pet && f.item < itemCount(f.pet); }

size_t FindLog::sendableCount(Pet pet) const {
  size_t n = 0;
  for (size_t i = 0; i < pending_; i++) n += sendable(queue_[i], pet) ? 1 : 0;
  return n;
}

void FindLog::dropSent(Pet pet, size_t n) {
  size_t kept = 0;
  for (size_t i = 0; i < pending_; i++) {
    if (n && sendable(queue_[i], pet)) {
      n--;
      continue;
    }
    queue_[kept++] = queue_[i];
  }
  pending_ = kept;
}

size_t FindLog::serialize(uint8_t* out, size_t cap) const {
  if (cap < kMaxBlobBytes) return 0;
  uint8_t* p = out;
  memcpy(p, kMagic, 4);
  p += 4;
  for (const auto& pet : counts_)
    for (uint16_t c : pet) put16(p, c);
  *p++ = static_cast<uint8_t>(last_[0]);
  *p++ = static_cast<uint8_t>(last_[1]);
  put32(p, static_cast<uint32_t>(shareDay_));
  *p++ = shares_;
  for (const auto& pet : toys_)
    for (int8_t t : pet) *p++ = static_cast<uint8_t>(t);
  *p++ = static_cast<uint8_t>(pending_);
  for (size_t i = 0; i < pending_; i++) {
    const Find& f = queue_[i];
    put32(p, f.atUtc);
    put32(p, f.walkStart);
    *p++ = static_cast<uint8_t>(f.gold ? kGoldSlot + f.item : f.item);  // a gold one: finds.h
    *p++ = f.goalPct;
    *p++ = static_cast<uint8_t>(f.pet);
  }
  return static_cast<size_t>(p - out);
}

bool FindLog::deserialize(const uint8_t* in, size_t len) {
  const size_t head = 4 + 2 * kMaxItems * 2 + 2 + 4 + 1 + 4 + 1;
  if (len < head || memcmp(in, kMagic, 4) != 0) return false;
  size_t n = in[head - 1];
  if (n > kMaxPending || len < head + n * kRowBytes) return false;
  FindLog l;
  const uint8_t* p = in + 4;
  for (auto& pet : l.counts_)
    for (uint16_t& c : pet) c = get16(p);
  for (int8_t& last : l.last_) {
    last = static_cast<int8_t>(*p++);
    if (last < -1 || last >= kMaxItems) last = -1;
  }
  l.shareDay_ = static_cast<int32_t>(get32(p));
  l.shares_ = *p++;
  for (auto& pet : l.toys_)
    for (int8_t& t : pet) {
      t = static_cast<int8_t>(*p++);
      if (t < kNoToy || t >= kMaxItems) t = kNoToy;  // toy() checks the rest
    }
  p++;  // the count, read above
  for (size_t i = 0; i < n; i++) {
    Find& f = l.queue_[i];
    f.atUtc = get32(p);
    f.walkStart = get32(p);
    f.item = *p++;
    f.goalPct = *p++;
    uint8_t pet = *p++;
    // An item this build doesn't know (saved by a newer build, before a rollback) reads back all the
    // same; findsJson leaves it out.
    if (f.item >= kMaxItems || pet > static_cast<uint8_t>(Pet::Cat)) return false;
    f.pet = static_cast<Pet>(pet);
    // A cat's gold copy, saved as the item kGoldSlot on from its own. One of an item this build
    // doesn't know stays as it was saved, for a build that does.
    if (f.pet == Pet::Cat && f.item >= kGoldSlot && f.item - kGoldSlot < itemCount(Pet::Cat)) {
      f.item = static_cast<uint8_t>(f.item - kGoldSlot);
      f.gold = true;
    }
  }
  l.pending_ = n;
  *this = l;
  return true;
}

void findsJson(const FindLog& log, Pet pet, size_t n, const char* deviceId, std::string& out) {
  JsonDocument doc;
  JsonArray finds = doc.to<JsonArray>();
  for (size_t i = 0; n && i < log.pendingCount(); i++) {
    const Find& f = log.pending(i);
    if (!sendable(f, pet)) continue;  // the other pet's, or one this build has no name for
    n--;
    char at[kIsoTimeLen];
    formatIsoUtc(f.atUtc, at);
    JsonObject o = finds.add<JsonObject>();
    o["item"] = itemAt(f.pet, f.item).id;
    o["at"] = at;
    if (f.walkStart) {
      char id[kWalkIdMax];
      formatWalkId(deviceId, f.walkStart, id);
      o["walk_id"] = id;
    }
    if (f.goalPct) o["goal_pct"] = f.goalPct;
    if (f.gold) o["gold"] = true;
  }
  out.clear();
  serializeJson(doc, out);
}

}  // namespace luna
