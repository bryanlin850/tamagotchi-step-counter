#include "toys.h"

#include <ArduinoJson.h>
#include <string.h>

#include <algorithm>

#include "civil_time.h"

namespace luna {

namespace {

constexpr uint8_t kMagic[4] = {'L', 'T', 'Y', 1};  // the last byte is the format version
constexpr uint8_t kGold = 1, kTrade = 2, kPlayGame = 4;

int slot(GameKind g) { return g == GameKind::Fetch ? 0 : 1; }

bool known(int item) { return item >= 0 && item < itemCount(Pet::Cat); }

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
void bump(uint16_t& n) {
  if (n < UINT16_MAX) n++;
}

}  // namespace

uint8_t heartsFor(const Toy& t, uint8_t earned) {
  if (t.own() || earned >= kMaxGameHearts) return 0;
  if (t.gold) return static_cast<uint8_t>(std::min<int>(kGoldHearts, kMaxGameHearts - earned));
  return earned == 0 ? 1 : 0;
}

int ToyBox::left(const FindLog& finds, int item) const {
  if (!known(item)) return 0;
  const Rarity r = itemAt(Pet::Cat, item).rarity;
  if (r != Rarity::Cute && r != Rarity::Silly) return 0;
  const int n = finds.count(Pet::Cat, item) - used_[item] - kTradeCopies * traded_[item];
  return std::max(0, n);
}

int ToyBox::goldLeft(const FindLog& finds, int item) const {
  if (!known(item)) return 0;
  const Rarity r = itemAt(Pet::Cat, item).rarity;
  if (r == Rarity::Retired) return 0;  // its copies are another's (goldSource)
  int n = r == Rarity::Rare ? finds.count(Pet::Cat, item)
                            : traded_[item] + finds.goldCount(Pet::Cat, item) + finds.count(Pet::Cat, goldSource(Pet::Cat, item));
  return std::max(0, n - goldUsed_[item]);
}

bool ToyBox::hadGold(const FindLog& finds, int item) const {
  return goldLeft(finds, item) > 0 || (known(item) && itemAt(Pet::Cat, item).rarity != Rarity::Retired && goldUsed_[item] > 0);
}

int ToyBox::count(const FindLog& finds, const Toy& t) const {
  if (t.own()) return kNoCount;
  return t.gold ? goldLeft(finds, t.item) : left(finds, t.item);
}

uint8_t ToyBox::hearts(int32_t day, GameKind game) const { return day == heartDay_ ? hearts_[slot(game)] : 0; }

uint8_t ToyBox::play(const FindLog& finds, const Toy& t, GameKind game, int32_t day, uint32_t atUtc, bool clockValid) {
  if (t.own() || count(finds, t) <= 0) return 0;
  const uint8_t h = worth(t, day, game);
  if (h == 0) return 0;  // kept
  if (day != heartDay_) {
    heartDay_ = day;
    hearts_[0] = hearts_[1] = 0;
  }
  hearts_[slot(game)] = static_cast<uint8_t>(hearts_[slot(game)] + h);
  bump(t.gold ? goldUsed_[t.item] : used_[t.item]);
  ToyUse u;
  u.atUtc = atUtc;
  u.item = static_cast<uint8_t>(t.item);
  u.gold = t.gold;
  u.game = game;
  u.hearts = h;
  queue(u, clockValid);
  return h;
}

bool ToyBox::canTrade(const FindLog& finds, int item) const { return left(finds, item) >= kTradeCopies; }

bool ToyBox::trade(const FindLog& finds, int item, uint32_t atUtc, bool clockValid) {
  if (!canTrade(finds, item)) return false;
  bump(traded_[item]);
  ToyUse u;
  u.atUtc = atUtc;
  u.item = static_cast<uint8_t>(item);
  u.trade = true;
  queue(u, clockValid);
  return true;
}

void ToyBox::queue(ToyUse u, bool clockValid) {
  if (!clockValid || u.atUtc < kEarliestValidEpoch) return;  // its time would be on the wrong timeline
  // The backend keeps one use per second of an item (a sync sent again is no second use): two
  // trades in the same second would be one, so each use comes at least a second after the last.
  uint32_t last = lastAtUtc_;
  if (pending_ && queue_[pending_ - 1].atUtc > last) last = queue_[pending_ - 1].atUtc;
  if (last && u.atUtc <= last) u.atUtc = last + 1;
  lastAtUtc_ = u.atUtc;
  if (pending_ == kMaxPending) dropSent(1);
  queue_[pending_++] = u;
}

void ToyBox::dropSent(size_t n) {
  if (n >= pending_) {
    pending_ = 0;
    return;
  }
  memmove(queue_, queue_ + n, (pending_ - n) * sizeof(ToyUse));
  pending_ -= n;
}

size_t ToyBox::serialize(uint8_t* out, size_t cap) const {
  if (cap < kMaxBlobBytes) return 0;
  uint8_t* p = out;
  memcpy(p, kMagic, 4);
  p += 4;
  for (const uint16_t* counts : {used_, traded_, goldUsed_})
    for (int i = 0; i < kMaxItems; i++) put16(p, counts[i]);
  put32(p, static_cast<uint32_t>(heartDay_));
  *p++ = hearts_[0];
  *p++ = hearts_[1];
  *p++ = static_cast<uint8_t>(pending_);
  for (size_t i = 0; i < pending_; i++) {
    const ToyUse& u = queue_[i];
    put32(p, u.atUtc);
    *p++ = u.item;
    *p++ = static_cast<uint8_t>((u.gold ? kGold : 0) | (u.trade ? kTrade : 0) | (u.game == GameKind::Play ? kPlayGame : 0));
    *p++ = u.hearts;
  }
  return static_cast<size_t>(p - out);
}

bool ToyBox::deserialize(const uint8_t* in, size_t len) {
  if (len < kHeadBytes || memcmp(in, kMagic, 4) != 0) return false;
  const size_t n = in[kHeadBytes - 1];
  if (n > kMaxPending || len < kHeadBytes + n * kRowBytes) return false;
  ToyBox b;
  const uint8_t* p = in + 4;
  for (uint16_t* counts : {b.used_, b.traded_, b.goldUsed_})
    for (int i = 0; i < kMaxItems; i++) counts[i] = get16(p);
  b.heartDay_ = static_cast<int32_t>(get32(p));
  b.hearts_[0] = std::min(*p++, kMaxGameHearts);
  b.hearts_[1] = std::min(*p++, kMaxGameHearts);
  p++;  // the count, read above
  for (size_t i = 0; i < n; i++) {
    ToyUse& u = b.queue_[i];
    u.atUtc = get32(p);
    u.item = *p++;
    const uint8_t flags = *p++;
    u.hearts = *p++;
    // An item this build doesn't know (saved by a newer build, before a rollback) reads back all the
    // same; toysJson leaves it out, and the sync that takes it drops it.
    if (u.item >= kMaxItems || u.hearts > kMaxGameHearts) return false;
    u.gold = flags & kGold;
    u.trade = flags & kTrade;
    u.game = flags & kPlayGame ? GameKind::Play : GameKind::Fetch;
  }
  b.pending_ = n;
  *this = b;
  return true;
}

int pickerToys(const FindLog& finds, const ToyBox& box, Use use, Toy out[], int cap) {
  int order[kMaxItems];
  const int items = toysFor(Pet::Cat, use, order);
  int n = 0;
  auto add = [&](int item, bool gold) {
    if (n < cap) out[n++] = Toy{static_cast<int8_t>(item), gold};
  };
  add(kNoToy, false);
  for (int i = 0; i < items; i++)
    if (box.hadGold(finds, order[i])) add(order[i], true);
  for (int i = 0; i < items; i++) {
    const Rarity r = itemAt(Pet::Cat, order[i]).rarity;
    if ((r == Rarity::Cute || r == Rarity::Silly) && finds.count(Pet::Cat, order[i]) > 0) add(order[i], false);
  }
  return n;
}

int pickerMissing(const FindLog& finds, Use use, int out[], int cap) {
  int order[kMaxItems];
  const int items = toysFor(Pet::Cat, use, order);
  int n = 0;
  for (int i = 0; i < items && n < cap; i++)
    if (!finds.found(Pet::Cat, order[i])) out[n++] = order[i];
  return n;
}

void toysJson(const ToyBox& box, size_t n, std::string& out) {
  JsonDocument doc;
  JsonArray toys = doc.to<JsonArray>();
  for (size_t i = 0; i < n && i < box.pendingCount(); i++) {
    const ToyUse& u = box.pending(i);
    if (!known(u.item)) continue;  // one this build has no name for
    char at[kIsoTimeLen];
    formatIsoUtc(u.atUtc, at);
    JsonObject o = toys.add<JsonObject>();
    o["item"] = itemAt(Pet::Cat, u.item).id;
    o["gold"] = u.gold;
    o["use"] = u.trade ? "trade" : "play";
    if (!u.trade) {
      o["game"] = u.game == GameKind::Fetch ? "fetch" : "play";
      o["hearts"] = u.hearts;
    }
    o["at"] = at;
  }
  out.clear();
  serializeJson(doc, out);
}

}  // namespace luna
