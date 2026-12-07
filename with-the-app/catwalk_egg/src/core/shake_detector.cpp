#include "shake_detector.h"

#include <math.h>

namespace luna {

void ShakeDetector::reset() { *this = ShakeDetector(); }

void ShakeDetector::add(float xMg, float yMg, float zMg) {
  if (!started_) {  // the first sample is the best guess at gravity
    started_ = true;
    gx_ = xMg;
    gy_ = yMg;
    gz_ = zMg;
  }
  const float dx = xMg - gx_, dy = yMg - gy_, dz = zMg - gz_;
  gx_ += kGravityAlpha * dx;
  gy_ += kGravityAlpha * dy;
  gz_ += kGravityAlpha * dz;
  const float moved = sqrtf(dx * dx + dy * dy + dz * dz);
  if (since_ <= kMaxGapSamples) since_++;
  if (armed_ && moved > kJoltMg && since_ >= kMinGapSamples) {
    run_ = since_ > kMaxGapSamples ? 1 : run_ + 1;
    if (run_ == kRunJolts) jolts_ += kRunJolts;  // the run is a shake: its first jolts count too
    else if (run_ > kRunJolts) jolts_++;
    since_ = 0;
    armed_ = false;
    ux_ = dx / moved;
    uy_ = dy / moved;
    uz_ = dz / moved;
  } else if (!armed_ && dx * ux_ + dy * uy_ + dz * uz_ < 0) {
    armed_ = true;  // swung back past the middle
  }
}

}  // namespace luna
