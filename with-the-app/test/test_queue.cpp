// The walk queue and its flash format.
#include <string.h>

#include <vector>

#include "../catwalk_egg/src/core/walk_queue.h"
#include "check.h"

using namespace luna;

namespace {

Walk walkAt(uint32_t start, uint32_t steps = 1000, uint32_t flags = 0) {
  return Walk{start, start + 1800, steps, steps * 0.7f, flags};
}

std::vector<uint8_t> blobOf(const WalkQueue& q) {
  std::vector<uint8_t> b(WalkQueue::kMaxBlobBytes);
  b.resize(q.serialize(b.data(), b.size()));
  return b;
}

}  // namespace

TEST(crc32_matches_the_standard_check_value) {
  const char* s = "123456789";
  CHECK_EQ(crc32(reinterpret_cast<const uint8_t*>(s), 9), 0xCBF43926u);
}

TEST(queue_is_first_in_first_out) {
  WalkQueue q;
  CHECK(q.empty());
  CHECK(q.push(walkAt(100)));
  CHECK(q.push(walkAt(200)));
  CHECK(q.push(walkAt(300)));
  CHECK_EQ(q.size(), 3u);
  CHECK_EQ(q[0].startEpoch, 100u);
  q.erase(0);
  CHECK_EQ(q[0].startEpoch, 200u);
  CHECK_EQ(q[1].startEpoch, 300u);
}

TEST(a_full_queue_drops_the_oldest_walk) {
  WalkQueue q;
  for (uint32_t i = 0; i < WalkQueue::kCapacity; i++) CHECK(q.push(walkAt(1000 + i)));
  CHECK(q.full());
  CHECK(!q.push(walkAt(5000)));
  CHECK_EQ(q.size(), WalkQueue::kCapacity);
  CHECK_EQ(q[0].startEpoch, 1001u);
  CHECK_EQ(q[q.size() - 1].startEpoch, 5000u);
}

TEST(remove_by_walk_id) {
  WalkQueue q;
  q.push(walkAt(1761062400));
  q.push(walkAt(1761070000));
  CHECK(!q.removeId("dogtama-7f3a", "dogtama-0000-1761062400"));  // another egg's walk
  CHECK(!q.removeId("dogtama-7f3a", "dogtama-7f3a-176106240"));   // prefix of an id is not the id
  CHECK(q.removeId("dogtama-7f3a", "dogtama-7f3a-1761062400"));
  CHECK_EQ(q.size(), 1u);
  CHECK_EQ(q[0].startEpoch, 1761070000u);
  CHECK(!q.removeId("dogtama-7f3a", "dogtama-7f3a-1761062400"));  // already gone
}

TEST(rebase_moves_only_walks_recorded_on_an_unset_clock) {
  WalkQueue q;
  q.push(walkAt(1792000000));
  q.push(walkAt(946700000, 500, kWalkClockUnset));  // the chip thought it was January 2000
  CHECK(q.hasClockUnset());
  int64_t delta = 1792600000LL - 946700000LL;
  CHECK_EQ(q.rebaseClockUnset(delta), 1u);
  CHECK(!q.hasClockUnset());
  CHECK_EQ(q[0].startEpoch, 1792000000u);
  CHECK_EQ(q[1].startEpoch, 1792600000u);
  CHECK_EQ(q[1].durationS(), 1800u);
  CHECK_EQ(q.rebaseClockUnset(delta), 0u);
}

TEST(flash_format_round_trips) {
  WalkQueue q;
  q.push(walkAt(1792000000, 3120));
  q.push(walkAt(1792090000, 4321, kWalkClockUnset));
  std::vector<uint8_t> b = blobOf(q);
  CHECK_EQ(b.size(), WalkQueue::kHeaderBytes + 2 * WalkQueue::kRecordBytes + 4);

  WalkQueue r;
  CHECK(r.deserialize(b.data(), b.size()));
  CHECK_EQ(r.size(), 2u);
  CHECK_EQ(r[0].startEpoch, 1792000000u);
  CHECK_EQ(r[0].endEpoch, 1792001800u);
  CHECK_EQ(r[0].steps, 3120u);
  CHECK_NEAR(r[0].distanceM, 3120 * 0.7f, 1e-3);
  CHECK(!r[0].clockUnset());
  CHECK(r[1].clockUnset());

  WalkQueue empty;
  std::vector<uint8_t> e = blobOf(empty);
  CHECK(r.deserialize(e.data(), e.size()));
  CHECK(r.empty());

  WalkQueue full;
  for (uint32_t i = 0; i < WalkQueue::kCapacity; i++) full.push(walkAt(i));
  std::vector<uint8_t> f = blobOf(full);
  CHECK_EQ(f.size(), WalkQueue::kMaxBlobBytes);
  CHECK(r.deserialize(f.data(), f.size()));
  CHECK_EQ(r.size(), WalkQueue::kCapacity);
}

TEST(a_corrupt_blob_loads_as_an_empty_queue) {
  WalkQueue q;
  q.push(walkAt(1792000000));
  q.push(walkAt(1792090000));
  std::vector<uint8_t> good = blobOf(q);

  WalkQueue r;
  r.push(walkAt(1));
  std::vector<uint8_t> flipped = good;
  flipped[12] ^= 0x01;  // one bit in the first record
  CHECK(!r.deserialize(flipped.data(), flipped.size()));
  CHECK(r.empty());

  CHECK(!r.deserialize(good.data(), good.size() - 1));  // truncated
  std::vector<uint8_t> magic = good;
  magic[3] = 2;  // a future format version
  CHECK(!r.deserialize(magic.data(), magic.size()));
  CHECK(!r.deserialize(nullptr, 0));
  CHECK(r.empty());

  CHECK(r.deserialize(good.data(), good.size()));
  CHECK_EQ(r.size(), 2u);
}

TEST(serialize_refuses_a_small_buffer) {
  WalkQueue q;
  q.push(walkAt(1));
  uint8_t small[16];
  CHECK_EQ(q.serialize(small, sizeof(small)), 0u);
}
