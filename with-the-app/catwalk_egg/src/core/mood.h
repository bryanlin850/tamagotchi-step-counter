// mood.h
// The dog's mood from the time since the last walk and the owner's time between walks
// (docs/v1-sync-contract.md, section 2): happy for the first half, content until it, restless
// from it, sad from twice it, and sleeping before the first walk.
//
// The cat's from his mood bar (below): his steps towards the goal and the day's care, with his word
// from his pace through his waking day, 09:00 to 21:00 (docs/cat-variant-plan.md, "The mood bar").
#pragma once

#include <stdint.h>

namespace luna {

enum class Mood : uint8_t { Sleeping, Happy, Content, Restless, Sad };

const char* moodName(Mood m);

// sinceLastWalkS: UINT32_MAX when there has been no walk, or the clock can't tell.
Mood moodFor(bool walkedEver, uint32_t sinceLastWalkS, uint8_t walkEveryH);

// The cat's waking day; tune them here after a few real days (the app's CatFeeling has the same
// numbers).
constexpr uint32_t kCatDayStartS = 9 * 3600, kCatDayEndS = 21 * 3600, kCatBedS = 23 * 3600;

// The cat's mood bar (Bryan, 25 November 2026): sixteen blocks that climb through the day.
//
// Steps: the bar starts the day at kCatMoodStart and gains a block for each twelfth of the goal, the
// goal met filling it, so walking alone fills the bar.
// Care: the day's first FEED and CLEAN each add a block for the rest of that day (CatCare, a bit
// each in `careDone`), and FETCH and PLAY add the hearts their toys gave today (toys.h, up to 3
// each: `gameHearts`). His own toy gives none (Bryan, 26 November 2026).
// Behind: from kCatBehindFromS, with fewer steps than half of an even pace from 09:00 to 21:00, the
// steps' part is 0 and only the day's care shows. At noon half of pace is an eighth of the goal.
// Asleep (23:00 to 09:00 unless the goal is met) the bar is empty. On the day the egg is paired he
// is never asleep or behind and his steps' part starts at kCatFirstDayStart, content (Bryan, 14
// November: someone who hatches him at 10 pm doesn't meet him sad or asleep). With the clock unset
// there is no telling the hour, so he is neither asleep nor behind.
//
// His word and clip are the bar's height in quarters: 1 to 4 sad (and an empty bar while awake), 5 to
// 8 bored (Restless: the clip that was "hungry"), 9 to 12 content, 13 to 16 happy.
constexpr uint8_t kCatMoodBlocks = 16;
constexpr uint8_t kCatMoodStart = 4;
constexpr uint8_t kCatFirstDayStart = 9;
constexpr uint32_t kCatBehindFromS = 12 * 3600;
constexpr uint32_t kCatBehindDiv = 2;  // under half of pace

enum class CatCare : uint8_t { Fetch, Play, Feed, Clean };
constexpr int kCatCares = 4;
constexpr uint8_t careBit(CatCare c) { return static_cast<uint8_t>(1u << static_cast<int>(c)); }

struct CatFeeling {
  uint8_t blocks;  // 0 to kCatMoodBlocks; 0 asleep, or behind with no care done
  Mood mood;       // Sleeping only while asleep, else catMoodOf(blocks)
  bool behind;
};

// localTimeS: seconds since local midnight, -1 when the clock is not set. pairedToday: the egg was
// paired on this local day (DeviceConfig::pairedAtS). careDone: the day's care, a careBit each (only
// FEED's and CLEAN's count); gameHearts: what FETCH and PLAY gave today.
CatFeeling catFeelingFor(int32_t localTimeS, uint32_t stepsToday, uint32_t goal, bool pairedToday = false,
                         uint8_t careDone = 0, uint8_t gameHearts = 0);
Mood catMoodFor(int32_t localTimeS, uint32_t stepsToday, uint32_t goal, bool pairedToday = false);
Mood catMoodOf(int blocks);  // awake

// Whether the day keeps his streak (Bryan, 10 December 2026): the goal met, or his mood bar full from
// what the day earned: the morning's kCatMoodStart, a block for each twelfth of the goal, the day's
// FEED and CLEAN and his games' hearts. Never the head start of his first day (kCatFirstDayStart),
// and never whether he is behind or asleep, so a day once kept stays kept. The backend
// (cat_keeps_streak) and the app (CatFeeling.keepsStreak) count it the same.
bool catKeepsStreak(uint32_t stepsToday, uint32_t goal, uint8_t careDone, uint8_t gameHearts);

}  // namespace luna
