// device_config.h
// The egg's settings, kept in its flash and all set on the egg itself: on the first-time setup
// after it hatches, and later on MENU.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "distance.h"
#include "localization.h"

namespace luna {

// What the egg holds: nothing yet (an egg), or a cat. The dog's code paths are still shared with
// the screens and the games, so the dog stays a value; this egg never becomes one.
enum class Pet : uint8_t { Unset, Dog, Cat };

struct DeviceConfig {
  static constexpr uint32_t kMinStepGoal = 5000, kMaxStepGoal = 30000, kStepGoalStep = 1000;
  static constexpr uint16_t kMinHeightCm = 90, kMaxHeightCm = 240, kDefaultHeightCm = 165;

  Pet pet = Pet::Unset;
  float strideM = kDefaultStrideM;  // from heightCm (strideForHeight)
  uint16_t heightCm = kDefaultHeightCm;
  bool heightMetric = false;  // the height page shows cm, else feet and inches
  bool miles = true;  // MI or KM on its screens
  Language language = Language::English;
  bool clock24 = false;  // 12-hour AM/PM by default; independent of the language
  bool sound = true;  // SOUND on MENU: off mutes every beep and ring
  uint32_t stepGoal = 10000;  // steps a day
};

// A person's stride from their height, as the CatWalk app works it out: 41.4 % of it.
inline float strideForHeight(uint16_t cm) {
  return effectiveStride(static_cast<float>(cm) * 0.414f / 100.0f);
}

}  // namespace luna
