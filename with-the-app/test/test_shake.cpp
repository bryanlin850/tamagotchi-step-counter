// Shakes for FEED: a shake in any direction fills the bowl in about four seconds, while holding
// the egg, walking with it in a pocket or driving puts nothing in it.
#include <math.h>

#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/shake_detector.h"
#include "check.h"
#include "recordings.h"

using namespace luna;

namespace {

constexpr float kHz = 31.25f;
constexpr float kPi = 3.14159265f;

// The egg held still with gravity along `down`, moved back and forth along `axis` at `hz` with a
// peak acceleration of `peakMg`, for `seconds`.
std::vector<Sample> shaken(float hz, float peakMg, float seconds, Sample down = {0, 0, 1000}, Sample axis = {1, 0, 0}) {
  std::vector<Sample> out;
  for (int i = 0; i < static_cast<int>(seconds * kHz); i++) {
    float a = peakMg * sinf(2 * kPi * hz * i / kHz);
    out.push_back({down.x + a * axis.x, down.y + a * axis.y, down.z + a * axis.z});
  }
  return out;
}

// The egg moved round in a flat circle at `hz`, with a peak acceleration of `peakMg`.
std::vector<Sample> circled(float hz, float peakMg, float seconds) {
  std::vector<Sample> out;
  for (int i = 0; i < static_cast<int>(seconds * kHz); i++) {
    float t = 2 * kPi * hz * i / kHz;
    out.push_back({peakMg * cosf(t), peakMg * sinf(t), 1000});
  }
  return out;
}

uint32_t jolts(const std::vector<Sample>& samples) {
  ShakeDetector d;
  for (const Sample& s : samples) d.add(s.x, s.y, s.z);
  return d.jolts();
}

}  // namespace

TEST(an_egg_held_still_or_swaying_gently_makes_no_jolts) {
  CHECK_EQ(jolts(shaken(1, 0, 10)), 0u);
  CHECK_EQ(jolts(shaken(1.5f, 400, 10)), 0u);   // swinging on its leash
  CHECK_EQ(jolts(shaken(3, 1100, 10)), 0u);     // a quick wiggle, not a shake
}

TEST(a_shake_any_way_fills_the_bowl_in_about_four_seconds) {
  const Sample flat{0, 0, 1000}, upright{0, 1000, 0};
  // A brisk shake, three and a half times a second: side to side, up and down, and with the egg
  // on its side. Three seconds isn't enough; four and a half is.
  for (Sample axis : {Sample{1, 0, 0}, Sample{0, 0, 1}}) {
    CHECK(jolts(shaken(3.5f, 2000, 3, flat, axis)) < App::kFeedJolts);
    CHECK(jolts(shaken(3.5f, 2000, 4.5f, flat, axis)) >= App::kFeedJolts);
  }
  CHECK(jolts(shaken(3.5f, 2000, 4.5f, upright, {0, 0, 1})) >= App::kFeedJolts);
  // Faster is a little quicker, slower a little longer; round in a circle works too.
  CHECK(jolts(shaken(4, 2000, 4, flat, {1, 0, 0})) >= App::kFeedJolts);
  CHECK(jolts(shaken(3, 2500, 5, flat, {0, 1, 0})) >= App::kFeedJolts);
  CHECK(jolts(circled(3, 2000, 5.5f)) >= App::kFeedJolts);
  // One jolt each way, never more.
  CHECK(jolts(shaken(3.5f, 2000, 2)) <= 2 * 7u);
}

TEST(a_shake_counts_once_it_has_gone_on_a_moment) {
  // Three or four jolts, as a knock or a stumble gives, put nothing in.
  CHECK_EQ(jolts(shaken(3.5f, 2000, 0.5f)), 0u);
  // A pause starts again, but what's in the bowl stays.
  std::vector<Sample> s = shaken(3.5f, 2000, 1.5f);
  const uint32_t first = jolts(s);
  CHECK(first >= ShakeDetector::kRunJolts);
  std::vector<Sample> still = shaken(1, 0, 1);
  s.insert(s.end(), still.begin(), still.end());
  std::vector<Sample> half = shaken(3.5f, 2000, 0.5f);
  s.insert(s.end(), half.begin(), half.end());
  CHECK_EQ(jolts(s), first);
}

