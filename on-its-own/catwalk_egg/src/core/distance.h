// distance.h
// Steps to distance. No GPS: distance = steps x stride, with the stride calibrated per person
// on a known 100 m (stride = 100 / steps) and pushed down from the app as config.stride_m.
#pragma once

#include <math.h>
#include <stdint.h>

namespace luna {

constexpr float kDefaultStrideM = 0.70f;
// Anything outside this is a typo or a bad calibration walk, not a real stride.
constexpr float kMinStrideM = 0.20f;
constexpr float kMaxStrideM = 1.50f;

inline bool strideIsSane(float strideM) {
  return !isnan(strideM) && strideM >= kMinStrideM && strideM <= kMaxStrideM;
}

// The stride to use: the configured one if it is sane, otherwise the default.
inline float effectiveStride(float strideM) { return strideIsSane(strideM) ? strideM : kDefaultStrideM; }

// Metres, rounded to 0.1 m so the uploaded number stays short and stable.
inline float distanceM(uint32_t steps, float strideM) {
  double d = static_cast<double>(steps) * effectiveStride(strideM);
  return static_cast<float>(round(d * 10.0) / 10.0);
}

}  // namespace luna
