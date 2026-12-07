// shake_detector.h
// FEED fills the pet's bowl as the owner shakes the egg (Bryan, 11 November 2026). This counts the
// shakes from the same accelerometer samples the steps come from.
//
// Gravity is taken out with a quick running average of the acceleration vector, so a shake counts
// whichever way the egg is held or moved: side to side, up and down, or round in a circle. Each
// time what is left jumps past kJoltMg it is one jolt, and the next can't come until the egg has
// swung back past the middle, so a back-and-forth shake gives one jolt each way. Only jolts that
// come quickly one after another count: a run of kRunJolts or more, each within kMaxGapSamples of
// the last. A brisk shake, three or four times a second, fills the bowl in about four seconds.
//
// Steps don't: a step's jolt comes half a second after the one before. On Bryan's marked day of 9
// November 2026 and the drives of 8 November (test/data, the egg in a pocket), not one walk, drive
// or cafe hour put anything in the bowl (test_shake.cpp).
#pragma once

#include <stdint.h>

namespace luna {

class ShakeDetector {
 public:
  void reset();
  void add(float xMg, float yMg, float zMg);  // one accelerometer sample, in mg
  uint32_t jolts() const { return jolts_; }   // the jolts that came in runs, since reset()

  static constexpr float kJoltMg = 1200.0f;        // 1.2 g on top of gravity
  static constexpr uint32_t kMinGapSamples = 3;    // about 0.1 s at 31.25 Hz
  static constexpr uint32_t kMaxGapSamples = 12;   // about 0.4 s: a longer pause starts a new run
  static constexpr uint32_t kRunJolts = 4;         // a run this long counts, all of it
  static constexpr float kGravityAlpha = 1.0f / 16;  // about half a second

 private:
  bool started_ = false;
  float gx_ = 0, gy_ = 0, gz_ = 0;  // gravity, as the running average sees it
  bool armed_ = true;
  float ux_ = 0, uy_ = 0, uz_ = 0;  // the last jolt's way
  uint32_t since_ = kMaxGapSamples + 1;  // samples since the last jolt, up to one past the gap
  uint32_t run_ = 0;
  uint32_t jolts_ = 0;
};

}  // namespace luna
