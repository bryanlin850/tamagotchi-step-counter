// step_detector.h
// Counts walking steps from raw accelerometer samples. The QMI8658's built-in pedometer never
// counted a step on this board, however it was set up (firmware/README.md), so the egg counts
// them itself: the IMU buffers samples in its FIFO and the processor feeds them through this
// between light sleeps.
//
// Only the length of the acceleration vector is used, so it works however the egg hangs. Gravity
// is removed with a slow running average, the rest is smoothed, and each bump above an adaptive
// threshold is a step if it comes at a walking pace. Steps are only counted once a few in a row
// have come at that pace, so a jolt or a shake does not count. It cannot tell steps from the egg
// swinging at walking pace while its owner stands still; check that on a real dog-walk recording.
//
// A cat egg rides in its owner's pocket all day, which a walk never does: sitting at a desk, a
// car, a bag on a seat. It needs a longer run of steps before any count (kPersonEntrySteps, near
// what commercial pedometers use), so short bursts of fidgeting add nothing while a real walk
// loses none: the run's first steps count once it qualifies.
//
// A car needs more than that (Bryan, 8 November 2026: Waymond counts steps on drives, and made-up
// drives counted 3,500 to 6,000 an hour). The road shakes the egg with a bump every half second or
// so for as long as the drive lasts, so a run of 10 at walking pace comes easily. What a car can't
// do is walk: steps repeat, each looking much like the one before, while the road's bumps come at
// random. So a cat egg also needs the beat (setNeedsRhythm): the last kRhythmWindowS seconds of
// motion, laid over themselves one step or one stride later, must match closely (kStartRhythm)
// before a run counts, and fairly closely (kKeepRhythm) to keep counting. Losing the beat holds the
// newest steps back (up to kMaxWaitingSteps) instead of dropping them, so a stumble or a knock costs
// nothing once the walk finds its beat again, and the steps of a walk's first seconds count once the
// beat is clear. Tuned on made-up drives and walks (test_steps.cpp); four real drives (8 and 9
// November 2026, 414 to 547 steps each without it) count none with the beat alone (see below for
// the sharp steps of a shop, which let a few through).
//
// The beat lags a walk at both ends, because it is checked on the last 6 s: a walk from a standstill
// takes 15 to 20 steps to show it (so 20 can wait, not 14), and slowing down to stop fades it for
// the last few steps (so a walk that was counting keeps up to kTailSteps that wait when it stops).
// Bryan's marked walks of 9 November 2026 lost 8.5 % of their steps at those edges before this.
//
// Browsing a shop or pottering about at home never keeps a beat (Bryan, 28 November and 2 December
// 2026: the egg showed about 5,200 against the Watch's 7,100 on a day at home, though a treadmill
// walk matched it): a few steps, a turn, a stop, steps 0.4 to 0.8 s apart. Its beat reads about
// 0.3, the same as a drive's, so the beat check dropped nearly all of it: 0 of the 82 steps he
// counted in a shop. What a car can't do is step: each real step jolts the egg sharply (the second
// difference of |a| averaged over kSharpS reads about 300 mg in the middle of a run in his shops
// and on most of his walks, under 80 mg in nine runs out of ten on his four drives), and a leg
// swinging tilts it (about 10 degrees from its average lie against 3 to 4 in a car). So a run may
// also count when both hold (kSharpMg, kTiltDeg), beat or not; the entry steps and the 2 s pause
// still apply. On the three shop visits of 28 to 30 November 2026 (data/2026-11-30) it counts 54,
// 755 and 429 where the egg counted 0, 0 and 36; the four drives count 0 to 50 each (414 to 547
// before the beat check), the cafe's three hours 555 (its four trips were 382 by hand; the rest is
// around the trips and a few fidgets in the chair).
//
// The pace (stepGapSamples): the dog walks in step with her owner (Bryan, 10 November 2026), so the
// detector keeps the last kPaceGaps gaps from one step to the next, never across a pause. A single
// gap is coarse (at 31 Hz, 15 samples is 122 steps a minute and 16 is 114) and now and then one is
// a missed or a doubled step, so a gap two steps long counts as two and the pace is the mean of the
// middle half of them. On Bryan's marked walks of 9 November 2026 it read 114 to 122 steps a minute
// for half of his steady walking.
#pragma once

#include <stdint.h>

namespace luna {

class StepDetector {
 public:
  explicit StepDetector(float sampleHz);

  void reset();  // keeps the entry steps and the beat check
  void add(float xMg, float yMg, float zMg);  // one accelerometer sample, in mg
  void setEntrySteps(uint32_t n) { entrySteps_ = n ? n : 1; }
  void setNeedsRhythm(bool on) { needsRhythm_ = on; }  // a cat egg's: steps must keep a beat
  uint32_t steps() const { return steps_; }
  // How closely the last kRhythmWindowS seconds repeat themselves one step or stride later: about
  // 0.8 to 0.95 for a walk, mostly under 0.6 for a drive, 0 until the window has filled.
  float rhythm() const;
  // The time from one step to the next lately, in samples: from the last kPaceGaps gaps, each one
  // two steps long split in two, the mean of the middle half. 0 until kPaceMinGaps have come since
  // reset(). Every bump taken for a step counts, held back or not: a walk is a walk before it counts.
  float stepGapSamples() const;
  // A cat egg's (setNeedsRhythm): how sharply the egg has been jolted lately, in mg (the second
  // difference of |a|, root mean square over about kSharpS), and how far it has swung from its
  // average lie, in degrees. 0 when the beat isn't checked.
  float sharpness() const;
  float tilt() const;

  static constexpr float kMinThresholdMg = 35.0f;  // the smallest bump that can be a step
  static constexpr float kThresholdShare = 0.45f;  // of the recent average step height
  static constexpr float kPeakClamp = 2.0f;        // one knock moves the average at most this far
  static constexpr float kSeedHeightMg = 100.0f;   // what the first peak is held against
  static constexpr float kHeightDecayS = 10.0f;    // so gentler steps after brisk ones still count
  static constexpr float kFastestStepS = 0.28f;    // about 3.5 steps a second
  static constexpr float kSlowestStepS = 2.0f;     // a longer pause ends the run of steps
  static constexpr uint32_t kEntrySteps = 4;       // steps in a row before any of them count
  static constexpr uint32_t kPersonEntrySteps = 10;  // the same for a person, all day (a cat egg)

  static constexpr float kRhythmWindowS = 6.0f;   // how much of the recent motion the beat is checked on
  static constexpr float kLongestBeatS = 1.5f;    // a stride (two steps) at a slow walk
  static constexpr float kStartRhythm = 0.75f;    // a run needs rhythm() at least this at two steps in a row
  static constexpr uint32_t kSteadyStepsToStart = 2;
  static constexpr float kKeepRhythm = 0.6f;      // and keeps counting while it stays at least this
  static constexpr uint32_t kMaxWaitingSteps = 20;  // held back while the beat is unclear; older ones drop
  static constexpr uint32_t kTailSteps = 6;  // a counting walk's last steps, held back as it slows, still count
  static constexpr uint32_t kMaxWindow = 384;     // samples: 6 s at up to 64 Hz
  static constexpr float kSharpS = 2.0f;          // how long sharpness() and tilt() average over
  static constexpr float kSharpMg = 150.0f;       // sharp enough to be steps, not a road's bumps
  static constexpr float kTiltDeg = 8.0f;         // and the egg tilting as a leg swings, as in no car
  static constexpr float kTiltLowHz = 1.5f;       // the lie of the egg, smoothed to its swing
  static constexpr float kLieS = 4.0f;            // and its average lie, that the swing is taken from

  static constexpr uint32_t kPaceGaps = 8;     // the pace is taken over this many gaps between steps
  static constexpr uint32_t kPaceMinGaps = 4;  // and is not known before this many

 private:
  void candidate(float peak, uint32_t sample);
  bool steady();

  float baseAlpha_;    // running average of |a|, about 1 s: the gravity part
  float smoothAlpha_;  // low-pass on what is left, about 3 Hz
  float heightDecay_;  // per sample
  uint32_t minGap_;    // in samples
  uint32_t maxGap_;
  uint32_t entrySteps_ = kEntrySteps;
  bool needsRhythm_ = false;
  uint32_t window_;    // samples rhythm() looks at
  uint32_t longestLag_;

  bool started_ = false;
  float base_ = 0;
  float smooth_ = 0;
  uint32_t n_ = 0;
  bool above_ = false;
  float peak_ = 0;
  uint32_t peakAt_ = 0;
  float height_ = 0;  // running average of accepted step heights
  uint32_t lastStepAt_ = 0;
  bool anyStep_ = false;
  uint32_t pending_ = 0;  // steps in the current run, not counted yet
  bool counting_ = false;
  bool countedThisRun_ = false;  // this run of steps has counted: its last few count when it ends
  uint32_t steps_ = 0;
  // The smoothed signal, each sample written twice (at i and i + window_) so the last window_ of
  // them always lie in one piece, from recent_[recentAt_].
  float recent_[2 * kMaxWindow] = {};
  uint32_t recentAt_ = 0;
  uint32_t recentFilled_ = 0;
  uint32_t steadySteps_ = 0;  // candidate steps in a row with the beat
  // Sharpness and tilt (a cat egg's): the last two |a|, the mean square of the second difference,
  // the egg's lie smoothed to its swing and averaged, and the mean square of the angle between them.
  float sharpAlpha_;
  float swingAlpha_;
  float lieAlpha_;
  float m1_ = 0, m2_ = 0;
  float sharpSq_ = 0;
  float swing_[3] = {};
  float lie_[3] = {};
  float tiltSq_ = 0;
  uint32_t gaps_[kPaceGaps] = {};  // samples from each step to the next, the newest at gapCount_ - 1
  uint32_t gapCount_ = 0;          // since reset(); the ring holds the last kPaceGaps
};

}  // namespace luna
