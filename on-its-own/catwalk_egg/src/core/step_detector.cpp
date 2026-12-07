#include "step_detector.h"

#include <math.h>

namespace luna {

namespace {

uint32_t samplesIn(float seconds, float sampleHz) { return static_cast<uint32_t>(seconds * sampleHz + 0.5f); }

uint32_t atMost(uint32_t n, uint32_t most) { return n < most ? n : most; }

// The correlation of x[0 .. n-lag) with x[lag .. n): 1 when the signal repeats exactly after lag.
float correlation(const float* x, uint32_t n, uint32_t lag) {
  uint32_t m = n - lag;
  float meanA = 0, meanB = 0;
  for (uint32_t i = 0; i < m; i++) {
    meanA += x[i];
    meanB += x[i + lag];
  }
  meanA /= m;
  meanB /= m;
  float ab = 0, aa = 0, bb = 0;
  for (uint32_t i = 0; i < m; i++) {
    float a = x[i] - meanA, b = x[i + lag] - meanB;
    ab += a * b;
    aa += a * a;
    bb += b * b;
  }
  return aa > 0 && bb > 0 ? ab / sqrtf(aa * bb) : 0;
}

// A handful of values, smallest first.
void sortFew(float* x, uint32_t n) {
  for (uint32_t i = 1; i < n; i++)
    for (uint32_t j = i; j > 0 && x[j - 1] > x[j]; j--) {
      float t = x[j];
      x[j] = x[j - 1];
      x[j - 1] = t;
    }
}

}  // namespace

StepDetector::StepDetector(float sampleHz)
    : baseAlpha_(1.0f / sampleHz),
      smoothAlpha_(1.0f - expf(-2.0f * 3.14159265f * 3.0f / sampleHz)),
      heightDecay_(1.0f / (kHeightDecayS * sampleHz)),
      minGap_(samplesIn(kFastestStepS, sampleHz)),
      maxGap_(samplesIn(kSlowestStepS, sampleHz)),
      window_(atMost(samplesIn(kRhythmWindowS, sampleHz), kMaxWindow)),
      longestLag_(atMost(samplesIn(kLongestBeatS, sampleHz), window_ / 2)),
      sharpAlpha_(1.0f / (kSharpS * sampleHz)),
      swingAlpha_(1.0f - expf(-2.0f * 3.14159265f * kTiltLowHz / sampleHz)),
      lieAlpha_(1.0f / (kLieS * sampleHz)) {}

void StepDetector::reset() {
  started_ = false;
  base_ = smooth_ = peak_ = height_ = 0;
  n_ = peakAt_ = lastStepAt_ = pending_ = steps_ = 0;
  above_ = anyStep_ = counting_ = countedThisRun_ = false;
  recentAt_ = recentFilled_ = steadySteps_ = gapCount_ = 0;
  m1_ = m2_ = sharpSq_ = tiltSq_ = 0;
  for (int i = 0; i < 3; i++) swing_[i] = lie_[i] = 0;
}

void StepDetector::add(float xMg, float yMg, float zMg) {
  float m = sqrtf(xMg * xMg + yMg * yMg + zMg * zMg);
  if (!started_) {
    base_ = m;
    started_ = true;
  }
  base_ += (m - base_) * baseAlpha_;
  smooth_ += ((m - base_) - smooth_) * smoothAlpha_;
  n_++;
  if (needsRhythm_) {
    const float a[3] = {xMg, yMg, zMg};
    if (n_ == 1) {
      m1_ = m2_ = m;
      for (int i = 0; i < 3; i++) swing_[i] = lie_[i] = a[i];
    }
    float d2 = m - 2 * m1_ + m2_;
    m2_ = m1_;
    m1_ = m;
    sharpSq_ += (d2 * d2 - sharpSq_) * sharpAlpha_;
    float dot = 0, ss = 0, ll = 0;
    for (int i = 0; i < 3; i++) {
      swing_[i] += (a[i] - swing_[i]) * swingAlpha_;
      lie_[i] += (swing_[i] - lie_[i]) * lieAlpha_;
      dot += swing_[i] * lie_[i];
      ss += swing_[i] * swing_[i];
      ll += lie_[i] * lie_[i];
    }
    float cosine = ss > 0 && ll > 0 ? dot / sqrtf(ss * ll) : 1;
    if (cosine > 1) cosine = 1;
    if (cosine < -1) cosine = -1;
    float degrees = acosf(cosine) * (180.0f / 3.14159265f);
    tiltSq_ += (degrees * degrees - tiltSq_) * sharpAlpha_;
    recent_[recentAt_] = recent_[recentAt_ + window_] = smooth_;
    if (++recentAt_ == window_) recentAt_ = 0;
    if (recentFilled_ < window_) recentFilled_++;
  }

  float threshold = kThresholdShare * height_;
  if (threshold < kMinThresholdMg) threshold = kMinThresholdMg;
  if (!above_) {
    if (smooth_ > threshold) {
      above_ = true;
      peak_ = smooth_;
      peakAt_ = n_;
    }
  } else {
    if (smooth_ > peak_) {
      peak_ = smooth_;
      peakAt_ = n_;
    }
    if (smooth_ < threshold * 0.3f) {  // back down: the bump is over
      above_ = false;
      candidate(peak_, peakAt_);
    }
  }

  if (anyStep_ && n_ - lastStepAt_ > maxGap_) {  // stopped walking: a new run has to qualify again
    // A walk that counted, then lost its beat as it slowed to a stop: its last steps were real.
    if (countedThisRun_ && pending_ <= kTailSteps) steps_ += pending_;
    countedThisRun_ = false;
    pending_ = 0;
    counting_ = false;
    steadySteps_ = 0;
  }
  height_ -= height_ * heightDecay_;
}

// The best match of the window with itself shifted by anything from the fastest step to the
// longest beat: a walk repeats at its step, or at its stride when one leg's steps look different.
float StepDetector::rhythm() const {
  if (recentFilled_ < window_) return 0;
  const float* x = recent_ + recentAt_;  // the oldest sample first
  float best = 0;
  for (uint32_t lag = minGap_ ? minGap_ : 1; lag <= longestLag_; lag++) {
    float r = correlation(x, window_, lag);
    if (r > best) best = r;
  }
  return best;
}

float StepDetector::stepGapSamples() const {
  uint32_t n = gapCount_ < kPaceGaps ? gapCount_ : kPaceGaps;
  if (n < kPaceMinGaps) return 0;
  float g[kPaceGaps];
  for (uint32_t i = 0; i < n; i++) g[i] = static_cast<float>(gaps_[i]);
  sortFew(g, n);
  // A gap two steps long is a step the detector missed (a soft one, or one off the beat): it counts
  // as two gaps of half.
  float middle = n % 2 ? g[n / 2] : (g[n / 2 - 1] + g[n / 2]) / 2;
  for (uint32_t i = 0; i < n; i++) {
    float steps = floorf(g[i] / middle + 0.5f);
    if (steps >= 2) g[i] /= steps;
  }
  sortFew(g, n);
  uint32_t drop = n / 4;  // then the quickest and the slowest quarter: a doubled step, a stumble
  float sum = 0;
  for (uint32_t i = drop; i < n - drop; i++) sum += g[i];
  return sum / (n - 2 * drop);
}

float StepDetector::sharpness() const { return needsRhythm_ ? sqrtf(sharpSq_) : 0; }

float StepDetector::tilt() const { return needsRhythm_ ? sqrtf(tiltSq_) : 0; }

// Whether this step keeps the beat, or else is plainly a step (sharp, with the egg swinging); true
// always for a dog's walk, which doesn't check it.
bool StepDetector::steady() {
  if (!needsRhythm_) return true;
  bool stepping = sharpness() >= kSharpMg && tilt() >= kTiltDeg;
  bool onBeat = stepping || rhythm() >= (counting_ ? kKeepRhythm : kStartRhythm);
  steadySteps_ = onBeat ? steadySteps_ + 1 : 0;
  return onBeat && (counting_ || steadySteps_ >= kSteadyStepsToStart);
}

void StepDetector::candidate(float peak, uint32_t sample) {
  if (anyStep_ && sample - lastStepAt_ < minGap_) return;  // the second half of the same step
  if (anyStep_ && sample - lastStepAt_ <= maxGap_) gaps_[gapCount_++ % kPaceGaps] = sample - lastStepAt_;
  // The first peak of a walk is often the egg dropping onto the leash after the BOOT hold, so it
  // is held to a typical step height too.
  float h = height_ > 0 ? height_ : kSeedHeightMg;
  if (peak > kPeakClamp * h) peak = kPeakClamp * h;
  height_ = height_ == 0 ? peak : height_ + (peak - height_) * 0.25f;
  lastStepAt_ = sample;
  anyStep_ = true;
  bool onBeat = steady();
  if (!onBeat) counting_ = false;  // a cat egg's run lost its beat: it has to qualify again
  if (counting_) {
    steps_++;
    return;
  }
  uint32_t most = entrySteps_ > kMaxWaitingSteps ? entrySteps_ : kMaxWaitingSteps;
  if (pending_ < most) pending_++;
  if (onBeat && pending_ >= entrySteps_) {
    steps_ += pending_;
    pending_ = 0;
    counting_ = true;
    countedThisRun_ = true;
  }
}

}  // namespace luna
