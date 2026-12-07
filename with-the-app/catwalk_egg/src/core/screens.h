// screens.h
// The screens from mock/lunagotchi-screens.html, drawn in plain C++: the pet on its scene with a
// status line and the touch bar (idle), walking, the walk summary, stats, info and setup. A cat
// (ScreenStyle::pet) has its own idle and stats screens, art and colours, and an egg that doesn't
// know its pet yet shows an unhatched egg; nothing of the dog shows on either.
//
// ScreenModel keeps what the screen shows as the app's Ui calls arrive, with the time each one
// came in. drawScreen() turns that into the picture at any moment, so the screen task can animate
// the pet between the app's updates, and tells it when the picture next changes by itself.
#pragma once

#include <stdint.h>

#include "canvas.h"
#include "ui.h"

namespace luna {

// Menu and Care are drawn by care_screens.cpp, Game, Find, Treasures and Toys by game_screens.cpp, Update
// by update_screens.cpp, Ring by care_screens.cpp.
enum class Screen { Blank, Idle, Walking, Summary, Stats, Info, Setup, SwitchingOff, Menu, Care, Game, Find, Treasures,
                    Toys, Update, Ring };

struct ScreenState {
  enum class Sync { None, Running, Done };

  Screen screen = Screen::Blank;
  uint32_t sinceMs = 0;  // when this screen came up; the summary's clip starts there
  uint32_t shownMs = 0;  // when the latest view arrived; the idle clock runs on from it
  IdleView idle{};
  WalkingView walking{};
  SummaryView summary{};
  StatsView stats{};
  InfoView info{};
  SetupView setup{};
  MenuView menu{};
  CareView care{};
  uint32_t careDoneMs = 0;  // FEED from its full bowl, CLEAN LITTER from its last clump: the happy ending
  // FEED: a handful of kibble falls from above the screen into the bowl each time the shakes fill
  // it more; the heap grows as each lands. The last kDrops handfuls, oldest first from drops[0]
  // once there are more.
  struct Drop {
    uint32_t ms = 0;            // when it started falling
    uint8_t from = 0, to = 0;   // the bowl (percent) before and after it lands
  };
  static constexpr int kDrops = 8;
  Drop drops[kDrops]{};
  uint32_t dropCount = 0;  // handfuls on this page so far; the latest is drops[(dropCount - 1) % kDrops]
  UpdateView update{};
  RingView ring{};

  Sync sync = Sync::None;  // the badge on the ground line, over the touch bar
  SyncOutcome syncOutcome = SyncOutcome::Never;
  uint32_t syncDoneMs = 0;  // when the result came in; idle shows it for kSyncResultMs

  Key pressed = Key::None;  // flashes on the touch bar
  uint32_t pressedUntilMs = 0;
  bool petting = false;  // the happy scene and the petting clip, from petSinceMs to petUntilMs
  uint32_t petSinceMs = 0;
  uint32_t petUntilMs = 0;
  bool holding = false;  // BOOT held: a bar fills along the top of the touch bar
  uint32_t holdSinceMs = 0;
  bool offHolding = false;  // PWR held: its bar, and from a second its prompt over the touch bar
  uint32_t offHoldSinceMs = 0;
  bool fed = false;  // a cat's goal met: FED! and the happy clip from fedSinceMs, for kFedShowMs
  uint32_t fedSinceMs = 0;
  // A cat's care just done (IdleView::gain): +1 by him and the petting clip from gainSinceMs, for
  // kGainShowMs; the kind and whether it counted are idle's until then.
  bool gain = false;
  CatCare gainKind = CatCare::Fetch;
  uint8_t gainHearts = 0;
  uint8_t gainBlink = 0;
  Toy gainToy{};
  int16_t gainLeft = 0;
  uint32_t gainSinceMs = 0;
  uint32_t hatchShookMs = 0;  // an unhatched egg's shakes last cracked it further: it rocks kHatchRockMs
  // The walking pet's own clock (walkClock()): the time in the walking dog's clip and the grass's,
  // or the trotting cat's and the wall's, which runs faster or slower than the real one to keep step
  // with the owner. It read walkClockMs at walkClockAtMs and runs at walkRate / kWalkRateOne of real
  // time.
  uint32_t walkClockAtMs = 0;
  uint32_t walkClockMs = 0;
  uint32_t walkRate = 0;
  // CARE's games, a find and TREASURES (game_screens.cpp).
  GameView game{};
  FindView find{};
  TreasuresView treasures{};
  ToysView toys{};
};

// A clip at its own speed: the dog's walk 40 ms a frame, the cat's trot 100 ms.
constexpr uint32_t kWalkRateOne = 1024;

// Every call returns true when the picture changed.
class ScreenModel {
 public:
  static constexpr uint32_t kPressFlashMs = 160;
  static constexpr uint32_t kSyncResultMs = 5000;
  static constexpr uint32_t kHatchRockMs = 450;  // an unhatched egg rocks this long when its shakes add up
  static uint32_t petMs();  // one play of the petting clip

  // A walk's pace (Bryan, 10 November 2026: the dog walks as fast as her owner; 11 November: the
  // cat's trot too). People walk faster mostly with longer strides, not quicker steps: outdoors a
  // usual pace is about 117 steps a minute and a fast one about 127 (Murtagh et al. 2021), and
  // Bryan's walks run 105 to 131. Played in step (a head bob a step) that whole range was a 1.25x
  // change, too little to see (Bryan, 12 November 2026). So the scale is stretched: kStrollPerMin
  // steps a minute or fewer play the pet's drawing at its own speed, kBriskPerMin or more at the
  // pet's top speed, in a straight line between (100 and 130 are moderate and vigorous walking in
  // the CADENCE-Adults studies). The dog's top is 1.6x her drawing's 50 ms a frame (31.25 ms), the
  // cat's 2x his 100 ms (50 ms): his frames come half as often. Until the pace is known (the first
  // few steps) the clip plays at its own speed: hers 40 ms a frame, his 100 ms (he trots only once
  // his steps count, by when it is known). A new pace is taken up over about kPaceEaseMs, so a
  // stride that reads quick or slow doesn't jolt them.
  static constexpr uint32_t kStrollPerMin = 100;
  static constexpr uint32_t kBriskPerMin = 130;
  static constexpr uint32_t kDogTopPercent = 160;  // of her drawing's speed: a frame every 31.25 ms
  static constexpr uint32_t kCatTopPercent = 200;  // of his: a frame every 50 ms
  static constexpr uint32_t kDogDrawnFrameMs = 50;  // Bryan's drawing; her clip is stored at 40
  static constexpr uint32_t kPaceEaseMs = 2000;
  static uint32_t walkRateFor(uint32_t stepMs);  // the dog's walk; kWalkRateOne when stepMs is 0
  static uint32_t trotRateFor(uint32_t stepMs);  // the cat's trot; the same

  bool showIdle(const IdleView& v, uint32_t nowMs);
  bool showWalking(const WalkingView& v, uint32_t nowMs);
  bool showSummary(const SummaryView& v, uint32_t nowMs);
  bool showStats(const StatsView& v, uint32_t nowMs);
  bool showInfo(const InfoView& v, uint32_t nowMs);
  bool showSetup(const SetupView& v, uint32_t nowMs);
  bool showSyncing();
  bool showSyncResult(const SyncResult& r, uint32_t nowMs);
  bool showPowerOff(uint32_t nowMs);
  bool keyPressed(Key k, uint32_t nowMs);
  bool showHold(uint32_t heldMs, uint32_t nowMs);
  bool showOffHold(uint32_t heldMs, uint32_t nowMs);
  bool showSwitchingOff(uint32_t nowMs);
  bool showMenu(const MenuView& v, uint32_t nowMs);
  bool showCare(const CareView& v, uint32_t nowMs);
  bool showGame(const GameView& v, uint32_t nowMs);  // these three in game_screens.cpp
  bool showFind(const FindView& v, uint32_t nowMs);
  bool showTreasures(const TreasuresView& v, uint32_t nowMs);
  bool showToys(const ToysView& v, uint32_t nowMs);
  bool showUpdate(const UpdateView& v, uint32_t nowMs);
  bool showRing(const RingView& v, uint32_t nowMs);

  const ScreenState& state() const { return s_; }

 private:
  void show(Screen screen, uint32_t nowMs);
  void pace(uint32_t rate, bool start, uint32_t nowMs);
  ScreenState s_;
};

// The walking pet's clock at nowMs: ms into the dog's clip and the grass's since the walk screen
// came up, or the cat's and the wall's since he set off.
uint32_t walkClock(const ScreenState& s, uint32_t nowMs);
uint32_t walkClipFrameMs(Pet pet);  // a frame of the pet's clip on that clock: the dog's 40, the cat's 100
// Whether the screen shows a pet walking on that clock at nowMs: the dog on her walk, the cat trotting.
bool onWalkClock(const ScreenState& s, Pet pet, uint32_t nowMs);

// Draws the screen as it looks at nowMs. Returns how many ms until it next changes by itself (an
// animation frame, the clock's minute), or kNever.
constexpr uint32_t kNever = UINT32_MAX;
uint32_t drawScreen(Canvas& c, const ScreenState& s, const ScreenStyle& style, uint32_t nowMs);

}  // namespace luna
