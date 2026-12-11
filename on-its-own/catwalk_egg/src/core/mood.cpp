#include "mood.h"

#include <algorithm>

#include "toys.h"  // kMaxGameHearts

namespace luna {

const char* moodName(Mood m) {
  switch (m) {
    case Mood::Sleeping: return "sleeping";
    case Mood::Happy: return "happy";
    case Mood::Content: return "content";
    case Mood::Restless: return "restless";
    case Mood::Sad: return "sad";
  }
  return "?";
}

Mood moodFor(bool walkedEver, uint32_t sinceLastWalkS, uint8_t walkEveryH) {
  if (!walkedEver) return Mood::Sleeping;
  if (sinceLastWalkS == UINT32_MAX) return Mood::Content;  // the clock lost time: no telling
  uint32_t every = (walkEveryH ? walkEveryH : 8) * 3600u;
  if (sinceLastWalkS < every / 2) return Mood::Happy;
  if (sinceLastWalkS < every) return Mood::Content;
  if (sinceLastWalkS < 2 * every) return Mood::Restless;
  return Mood::Sad;
}

CatFeeling catFeelingFor(int32_t localTimeS, uint32_t stepsToday, uint32_t goal, bool pairedToday, uint8_t careDone,
                         uint8_t gameHearts) {
  const bool met = goal && stepsToday >= goal;
  const bool timed = localTimeS >= 0 && !pairedToday;  // his first day has no pace and no bedtime
  const uint32_t t = timed ? static_cast<uint32_t>(localTimeS) : 0;
  if (timed && !met && (t < kCatDayStartS || t >= kCatBedS)) return {0, Mood::Sleeping, false};

  uint64_t pace = 0;
  if (timed && t >= kCatDayStartS)
    pace = static_cast<uint64_t>(goal) * (std::min(t, kCatDayEndS) - kCatDayStartS) / (kCatDayEndS - kCatDayStartS);
  const bool behind = timed && !met && t >= kCatBehindFromS && stepsToday < pace / kCatBehindDiv;

  int care = gameHearts;
  for (CatCare c : {CatCare::Feed, CatCare::Clean}) care += careDone & careBit(c) ? 1 : 0;
  int steps = kCatMoodBlocks;
  if (!met) {
    const int span = kCatMoodBlocks - kCatMoodStart;
    steps = goal ? kCatMoodStart + static_cast<int>(static_cast<uint64_t>(stepsToday) * span / goal) : kCatMoodStart;
    if (pairedToday) steps = std::max<int>(steps, kCatFirstDayStart);
  }
  if (behind) steps = 0;
  const int blocks = std::min<int>(kCatMoodBlocks, steps + care);
  return {static_cast<uint8_t>(blocks), catMoodOf(blocks), behind};
}

Mood catMoodOf(int blocks) {
  return blocks > 3 * kCatMoodBlocks / 4 ? Mood::Happy
         : blocks > kCatMoodBlocks / 2   ? Mood::Content
         : blocks > kCatMoodBlocks / 4   ? Mood::Restless
                                         : Mood::Sad;
}

bool catKeepsStreak(uint32_t stepsToday, uint32_t goal, uint8_t careDone, uint8_t gameHearts) {
  if (!goal) return false;
  if (stepsToday >= goal) return true;
  const int steps = kCatMoodStart + static_cast<int>(static_cast<uint64_t>(stepsToday) *
                                                     (kCatMoodBlocks - kCatMoodStart) / goal);
  int care = std::min<int>(gameHearts, 2 * kMaxGameHearts);
  for (CatCare c : {CatCare::Feed, CatCare::Clean}) care += careDone & careBit(c) ? 1 : 0;
  return steps + care >= kCatMoodBlocks;
}

Mood catMoodFor(int32_t localTimeS, uint32_t stepsToday, uint32_t goal, bool pairedToday) {
  return catFeelingFor(localTimeS, stepsToday, goal, pairedToday).mood;
}

}  // namespace luna
