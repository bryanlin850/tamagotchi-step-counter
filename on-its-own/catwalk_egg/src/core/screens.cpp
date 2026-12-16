#include "screens.h"

#include "screen_kit.h"
#include "civil_time.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "../art/pet_cat.h"
#include "../art/pet_cat_bunny_kick.h"
#include "../art/pet_cat_carry.h"
#include "../art/pet_cat_drop.h"
#include "../art/pet_cat_eating.h"
#include "../art/pet_cat_fed.h"
#include "../art/pet_cat_find.h"
#include "../art/pet_cat_happy.h"
#include "../art/pet_cat_hungry.h"
#include "../art/pet_cat_litter.h"
#include "../art/pet_cat_petting.h"
#include "../art/pet_cat_pounce.h"
#include "../art/pet_cat_present.h"
#include "../art/pet_cat_run.h"
#include "../art/pet_cat_sad.h"
#include "../art/pet_cat_sleeping.h"
#include "../art/pet_cat_sniff_box.h"
#include "../art/pet_cat_stalk.h"
#include "../art/pet_cat_swipe.h"
#include "../art/pet_cat_trot.h"
#include "../art/pet_dog.h"
#include "../art/pet_dog_happy.h"
#include "../art/pet_dog_petting.h"
#include "../art/pet_dog_walk.h"
#include "../art/scene_cat_happy.h"
#include "../art/scene_cat_idle.h"
#include "../art/scene_cat_sleep.h"
#include "../art/scene_cat_trot.h"
#include "../art/scene_egg.h"
#include "../art/scene_happy.h"
#include "../art/scene_idle.h"
#include "../art/scene_walk.h"
#include "game_screens.h"

namespace luna {

// ---------------------------------------------------------------- what is on the screen

void ScreenModel::show(Screen screen, uint32_t nowMs) {
  if (screen != s_.screen) {  // as the mock's go(): a new screen starts without leftovers
    s_.pressed = Key::None;
    s_.petting = false;
    s_.fed = false;
    s_.gain = false;
    s_.sinceMs = nowMs;
  }
  s_.screen = screen;
  s_.shownMs = nowMs;
}

namespace {

// The cracks a hatching egg shows (eggShell): all its still screen changes with.
int eggCracks(int pct) { return pct >= kSecondCrackPct ? 2 : pct >= kFirstCrackPct ? 1 : 0; }

}  // namespace

bool ScreenModel::showIdle(const IdleView& v, uint32_t nowMs) {
  // The hatching screen holds still (drawCatHatching): more of him drawn is nothing new to show
  // until the egg cracks further, or the battery has something new to say (on the charger its bolt,
  // not its level).
  if (v.catHatching && s_.screen == Screen::Idle && s_.idle.catHatching &&
      eggCracks(v.catPct) == eggCracks(s_.idle.catPct) && v.charging == s_.idle.charging &&
      (v.charging || v.batteryPct == s_.idle.batteryPct))
    return false;
  bool refresh = v.refresh && s_.screen == Screen::Idle;
  // A cat sets off trotting from his clip's first frame, then keeps step with whoever carries him.
  if (v.moving) pace(trotRateFor(v.stepMs), !(s_.screen == Screen::Idle && s_.idle.moving), nowMs);
  // An unhatched egg cracked a little more by the shakes: it rocks.
  if (v.unhatched && v.hatch > (s_.screen == Screen::Idle ? s_.idle.hatch : 0)) s_.hatchShookMs = nowMs;
  show(Screen::Idle, nowMs);
  s_.idle = v;
  if (v.fed) {
    s_.fed = true;
    s_.fedSinceMs = nowMs;
  } else if (!refresh) {
    s_.fed = false;  // a tap on FED!, or a new idle screen
  }
  if (v.gain) {  // his care just done: +1, and he is petted through it
    s_.gain = true;
    s_.gainKind = v.gainKind;
    s_.gainHearts = v.gainHearts;
    s_.gainBlink = v.gainBlink;
    s_.gainToy = v.gainToy;
    s_.gainLeft = v.gainLeft;
    s_.gainSinceMs = nowMs;
    const uint32_t loop = petMs();
    s_.petting = true;
    s_.petSinceMs = nowMs;
    s_.petUntilMs = nowMs + loop * ((kGainShowMs + loop - 1) / loop);
  }
  return true;
}

// The walking pet's clock: from 0 at rate when it starts, else on from where it is, easing to rate.
void ScreenModel::pace(uint32_t rate, bool start, uint32_t nowMs) {
  if (start) {
    s_.walkClockMs = 0;
    s_.walkRate = rate;
  } else {
    s_.walkClockMs = walkClock(s_, nowMs);
    uint32_t dt = static_cast<int32_t>(nowMs - s_.walkClockAtMs) > 0 ? nowMs - s_.walkClockAtMs : 0;
    if (dt > kPaceEaseMs) dt = kPaceEaseMs;
    int32_t off = static_cast<int32_t>(rate) - static_cast<int32_t>(s_.walkRate);
    s_.walkRate += off * static_cast<int32_t>(dt) / static_cast<int32_t>(kPaceEaseMs);
  }
  s_.walkClockAtMs = nowMs;
}

namespace {

// The rate that plays a clip stored at storedMs a frame, drawn for drawnMs, at the speed for a pace
// of stepMs: the drawing's own speed at kStrollPerMin steps a minute or fewer, topPercent of it at
// kBriskPerMin or more, in a straight line between.
uint32_t rateFor(uint32_t stepMs, uint32_t storedMs, uint32_t drawnMs, uint32_t topPercent) {
  if (stepMs == 0) return kWalkRateOne;
  const uint32_t slow = ScreenModel::kStrollPerMin * 1000, brisk = ScreenModel::kBriskPerMin * 1000;
  uint32_t perMin = std::min(std::max(60000000 / stepMs, slow), brisk);  // thousandths of a step a minute
  uint64_t permille = 1000 + static_cast<uint64_t>(topPercent * 10 - 1000) * (perMin - slow) / (brisk - slow);
  uint64_t den = 1000ull * drawnMs;  // the drawing's speed x permille, as a rate of the stored clip
  return static_cast<uint32_t>((permille * kWalkRateOne * storedMs + den / 2) / den);
}

}  // namespace

uint32_t ScreenModel::walkRateFor(uint32_t stepMs) {
  return rateFor(stepMs, pet_dog_walk.frame_ms[0], kDogDrawnFrameMs, kDogTopPercent);
}

uint32_t ScreenModel::trotRateFor(uint32_t stepMs) {
  const uint16_t ms = kit::art(kit::Art::PetCatTrot).frame_ms[0];
  return rateFor(stepMs, ms, ms, kCatTopPercent);
}

uint32_t walkClipFrameMs(Pet pet) { return pet == Pet::Cat ? kit::art(kit::Art::PetCatTrot).frame_ms[0] : pet_dog_walk.frame_ms[0]; }

uint32_t walkClock(const ScreenState& s, uint32_t nowMs) {
  uint32_t rate = s.walkRate ? s.walkRate : kWalkRateOne;
  uint32_t real = static_cast<int32_t>(nowMs - s.walkClockAtMs) > 0 ? nowMs - s.walkClockAtMs : 0;
  return s.walkClockMs + static_cast<uint32_t>(static_cast<uint64_t>(real) * rate / kWalkRateOne);
}

bool ScreenModel::showStats(const StatsView& v, uint32_t nowMs) {
  show(Screen::Stats, nowMs);
  s_.stats = v;
  return true;
}

bool ScreenModel::showInfo(const InfoView& v, uint32_t nowMs) {
  show(Screen::Info, nowMs);
  s_.info = v;
  return true;
}

bool ScreenModel::showSetup(const SetupView& v, uint32_t nowMs) {
  show(Screen::Setup, nowMs);
  s_.setup = v;
  return true;
}

bool ScreenModel::showPowerOff(uint32_t nowMs) {
  show(Screen::Blank, nowMs);
  return true;
}

bool ScreenModel::showSwitchingOff(uint32_t nowMs) {
  show(Screen::SwitchingOff, nowMs);
  s_.offHolding = false;
  return true;
}

bool ScreenModel::showMenu(const MenuView& v, uint32_t nowMs) {
  show(Screen::Menu, nowMs);
  s_.menu = v;
  return true;
}

bool ScreenModel::showRing(const RingView& v, uint32_t nowMs) {
  show(Screen::Ring, nowMs);
  s_.ring = v;
  return true;
}

bool ScreenModel::showCare(const CareView& v, uint32_t nowMs) {
  bool page = s_.screen == Screen::Care && s_.care.page == v.page;
  if (!page) {
    s_.sinceMs = nowMs;  // each page starts its own clips
    s_.dropCount = 0;
  }
  if (v.done && (!page || !s_.care.done)) s_.careDoneMs = nowMs;
  if (page && v.bowl > s_.care.bowl) s_.drops[s_.dropCount++ % ScreenState::kDrops] = {nowMs, s_.care.bowl, v.bowl};
  show(Screen::Care, nowMs);
  s_.care = v;
  return true;
}

uint32_t ScreenModel::petMs() { return pet_dog_petting.loop_ms; }

bool ScreenModel::keyPressed(Key k, uint32_t nowMs) {
  s_.pressed = k;
  s_.pressedUntilMs = nowMs + kPressFlashMs;
  if (k == Key::Pet && s_.screen == Screen::Idle) {
    // The petting clip plays once from its start. A pat while it plays adds one more time round,
    // so the dog never jumps back to the start mid-clip.
    const uint32_t loop = petMs();
    if (s_.petting && static_cast<int32_t>(s_.petUntilMs - nowMs) > 0) {
      s_.petUntilMs = s_.petSinceMs + loop * ((nowMs - s_.petSinceMs) / loop + 2);
    } else {
      s_.petting = true;
      s_.petSinceMs = nowMs;
      s_.petUntilMs = nowMs + loop;
    }
  }
  return true;
}

bool ScreenModel::showOffHold(uint32_t heldMs, uint32_t nowMs) {
  bool holding = heldMs != 0;
  if (holding == s_.offHolding) return false;
  s_.offHolding = holding;
  s_.offHoldSinceMs = nowMs - heldMs;
  return true;
}

// ---------------------------------------------------------------- drawing

// The shared pieces (screen_kit.h) and every screen of this file, in luna::kit so the screens in
// care_screens.cpp and game_screens.cpp can use the same pieces.
namespace kit {

constexpr Theme kDogTheme{rgb565(0xf8f0d8), rgb565(0x8890c8), rgb565(0x2c3466), rgb565(0x0c1026), rgb565(0x1a2150),
                          rgb565(0x101430), rgb565(0xf8dc88), rgb565(0xf86c90), rgb565(0x60c8d8), rgb565(0x78e0a0),
                          rgb565(0xc0ecd0), rgb565(0x080c18), rgb565(0x0c1026), rgb565(0x101430), rgb565(0xf8dc88),
                          rgb565(0xf84848)};
constexpr Theme kCatTheme{rgb565(0x181830), rgb565(0x305078), rgb565(0x6098c8), rgb565(0xa0d4f0), rgb565(0xf8f0c8),
                          rgb565(0xc0e4f8), rgb565(0xa84000), rgb565(0xb82858), rgb565(0x288c48), rgb565(0x187038),
                          rgb565(0xf8f8e8), rgb565(0x181830), rgb565(0xf8f8e8), rgb565(0xf8f8e8), rgb565(0xf8a830),
                          rgb565(0xe02838)};
constexpr Theme kEggTheme{rgb565(0xf0f0f0), rgb565(0x9a9aa8), rgb565(0x3a3a48), rgb565(0x16161c), rgb565(0x2a2a36),
                          rgb565(0x202028), rgb565(0xe8e8f0), rgb565(0xf86c90), rgb565(0xb0b0c0), rgb565(0x78e0a0),
                          rgb565(0xd8d8e0), rgb565(0x0c0c10), rgb565(0x16161c), rgb565(0x202028), rgb565(0xe8e8f0),
                          rgb565(0xf84848)};

const Theme& themeFor(Pet p) { return p == Pet::Cat ? kCatTheme : p == Pet::Dog ? kDogTheme : kEggTheme; }

namespace {
std::atomic<const CatPack*> gCatPack{nullptr};
}  // namespace

void setCatPack(const CatPack* pack) { gCatPack.store(pack); }

const CatPack* catPack() { return gCatPack.load(); }

const LunaSprite& art(Art a) {
  // A hatched cat's own clips, in the pack's order: Art::PetCat to Art::PetCatPresent.
  const int cat = static_cast<int>(a) - static_cast<int>(Art::PetCat);
  if (cat >= 0 && cat < kCatPackClips) {
    if (const CatPack* pack = gCatPack.load()) return pack->clips[cat];
  }
  return builtInArt(a);
}

const LunaSprite& artFacing(Art a, bool mirrored) {
  const int cat = static_cast<int>(a) - static_cast<int>(Art::PetCat);
  if (cat >= 0 && cat < kCatPackClips) {
    if (const CatPack* pack = gCatPack.load()) {
      return mirrored && pack->hasFarSide[cat] ? pack->farSide[cat] : pack->clips[cat];
    }
  }
  return builtInArt(a);
}

const LunaSprite& builtInArt(Art a) {
  switch (a) {
    case Art::PetDog: return pet_dog;
    case Art::PetDogWalk: return pet_dog_walk;
    case Art::PetDogHappy: return pet_dog_happy;
    case Art::PetDogPetting: return pet_dog_petting;
    case Art::PetCat: return pet_cat;
    case Art::PetCatTrot: return pet_cat_trot;
    case Art::PetCatHappy: return pet_cat_happy;
    case Art::PetCatPetting: return pet_cat_petting;
    case Art::PetCatFed: return pet_cat_fed;
    case Art::PetCatHungry: return pet_cat_hungry;
    case Art::PetCatSad: return pet_cat_sad;
    case Art::PetCatSleeping: return pet_cat_sleeping;
    case Art::PetCatLitter: return pet_cat_litter;
    case Art::PetCatEating: return pet_cat_eating;
    case Art::PetCatSniffBox: return pet_cat_sniff_box;
    case Art::PetCatStalk: return pet_cat_stalk;
    case Art::PetCatRun: return pet_cat_run;
    case Art::PetCatPounce: return pet_cat_pounce;
    case Art::PetCatCarry: return pet_cat_carry;
    case Art::PetCatDrop: return pet_cat_drop;
    case Art::PetCatSwipe: return pet_cat_swipe;
    case Art::PetCatBunnyKick: return pet_cat_bunny_kick;
    case Art::PetCatFind: return pet_cat_find;
    case Art::PetCatPresent: return pet_cat_present;
    case Art::SceneIdle: return scene_idle;
    case Art::SceneHappy: return scene_happy;
    case Art::SceneWalk: return scene_walk;
    case Art::SceneCatIdle: return scene_cat_idle;
    case Art::SceneCatHappy: return scene_cat_happy;
    case Art::SceneCatTrot: return scene_cat_trot;
    case Art::SceneCatSleep: return scene_cat_sleep;
  }
  return pet_dog;
}

const LunaFont& kBig = LunaBig8;
const LunaFont& kSmall = LunaSmall8;

// ---------------------------------------------------------------- icons (1-bit, drawn at 2x)

const char* const kStatsRows[] = {"........##.", "........##.", "....##..##.", "....##..##.", "....##..##.", "##..##..##.",
                                  "##..##..##.", "##..##..##.", "##..##..##.", "##..##..##.", "###########"};
const char* const kHeartRows[] = {".###...###.", "#####.#####", "###########", "###########", "###########",
                                  ".#########.", "..#######..", "...#####...", "....###....", ".....#....."};
const char* const kInfoRows[] = {"...#####...", ".#########.", ".####.####.", "###########", "#####.#####", "#####.#####",
                                 "#####.#####", "#####.#####", ".####.####.", ".#########.", "...#####..."};
const char* const kBackRows[] = {".....#", "....##", "...###", "..####", ".#####", "######",
                                 ".#####", "..####", "...###", "....##", ".....#"};
const char* const kPlayRows[] = {"#.....", "##....", "###...", "####..", "#####.", "######",
                                 "#####.", "####..", "###...", "##....", "#....."};
const char* const kButtonRows[] = {"...#", "..##", ".###", "####", ".###", "..##", "...#"};
const char* const kCheckRows[] = {"........#", ".......##", "#.....##.", "##...##..", ".##.##...", "..###....", "...#....."};
const char* const kPawRows[] = {".##...##.", ".##...##.", ".........", "##.###.##", "##.###.##",
                                "..#####..", ".#######.", ".#######.", "..##.##.."};
const char* const kCalRows[] = {"###########", "#.........#", "###########", "#.#.#.#.#.#", "###########",
                                "#.#.#.#.#.#", "###########", "#.#.#.#...#", "###########"};
const char* const kBowlRows[] = {"#.............#", "#.............#", ".#...........#.",
                                 "..#.........#..", "...#########...", "....#######...."};
const char* const kBoltRows[] = {"...##", "..##.", ".####", "..##.", ".##..", "##..."};
// The unhatched egg: its shell ('#') and a zigzag round its middle ('o'), the crack about to open.
// As an icon the zigzag is left out.
const char* const kEggRows[] = {".....###.....", "...#######...", "..#########..", ".###########.", ".###########.",
                                "#############", "#############", "o###o###o###o", "#o#o#o#o#o#o#", "##o###o###o##",
                                "#############", "#############", ".###########.", ".###########.", "..#########..",
                                "....#####...."};
const Icon kStatsIcon = makeIcon(kStatsRows), kHeartIcon = makeIcon(kHeartRows), kInfoIcon = makeIcon(kInfoRows),
           kBackIcon = makeIcon(kBackRows), kPlayIcon = makeIcon(kPlayRows), kCheckIcon = makeIcon(kCheckRows),
           kPawIcon = makeIcon(kPawRows), kCalIcon = makeIcon(kCalRows), kBowlIcon = makeIcon(kBowlRows),
           kBoltIcon = makeIcon(kBoltRows), kEggIcon = makeIcon(kEggRows), kButtonIcon = makeIcon(kButtonRows);

// ---------------------------------------------------------------- time and formatting

// Real ms from nowMs until the walking pet's clock has run walkMs further than it reads at nowMs.
uint32_t walkWait(const ScreenState& s, uint32_t nowMs, uint32_t walkMs) {
  uint64_t rate = s.walkRate ? s.walkRate : kWalkRateOne;
  uint64_t real = static_cast<int32_t>(nowMs - s.walkClockAtMs) > 0 ? nowMs - s.walkClockAtMs : 0;
  uint64_t target = real * rate / kWalkRateOne + walkMs;   // her ms since walkClockAtMs
  uint64_t at = (target * kWalkRateOne + rate - 1) / rate;  // the first real ms her clock reads it
  return static_cast<uint32_t>(at - real);
}

uint16_t frameAt(const LunaSprite& s, uint32_t t, Next& next) {
  if (s.frame_count < 2 || s.loop_ms == 0) return 0;
  uint32_t at = t % s.loop_ms, end = 0;
  for (uint16_t i = 0; i < s.frame_count; i++) {
    end += s.frame_ms[i];
    if (at < end) {
      next.in(end - at);
      return i;
    }
  }
  next.in(s.loop_ms - at);
  return s.frame_count - 1;
}

void grouped(uint32_t n, char* out, size_t len) {  // 1284 -> "1,284"
  char digits[12];
  int d = snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(n));
  size_t o = 0;
  for (int i = 0; i < d && o + 1 < len; i++) {
    if (i && (d - i) % 3 == 0 && o + 2 < len) out[o++] = ',';
    out[o++] = digits[i];
  }
  out[o] = '\0';
}

double shownDistance(float metres, const ScreenStyle& st) { return st.miles ? metres / 1609.344 : metres / 1000.0; }
const char* unit(const ScreenStyle& st) { return st.miles ? "MI" : "KM"; }

// Imported names before translation: capitals and one ? for each character outside ASCII, at most
// maxChars of them. The bow names are converted to catalog keys here.
void shownText(const char* in, char* out, size_t maxChars) {
  size_t n = 0;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(in); *p && n < maxChars; p++) {
    if ((*p & 0xC0) == 0x80) continue;  // the rest of a UTF-8 character
    out[n++] = *p < 0x80 ? static_cast<char>(toupper(*p)) : '?';
  }
  out[n] = '\0';
}

// ---------------------------------------------------------------- pieces shared by the screens

void drawScene(Canvas& c, const LunaSprite& scene, uint32_t t, Next& next) { c.sprite(scene, frameAt(scene, t, next), 0, 0); }

// Centred, feet on the grass, t ms into its clip. A clip that leaves the ground (the happy hops)
// has room above the dog for it, so its bottom row is still the grass.
void drawPet(Canvas& c, const LunaSprite& sp, uint32_t t, Next& next) {
  c.sprite(sp, frameAt(sp, t, next), (W - sp.width) / 2, kPetFeet - sp.height);
}

// Pink at lowPct and under; the cat's never empties below a sliver. On the charger the level reads
// high, so a bolt takes the place of the level and the number.
void battery(Canvas& c, const Theme& th, int pct, bool charging, int lowPct, int minFill) {
  const int bx = 194, by = 8, bw = 20, bh = 10;
  c.rect(bx, by, bw, bh, th.text);
  c.rect(bx + 1, by + 1, bw - 2, bh - 2, th.onHi);
  if (charging) {
    c.rect(bx + bw, by + 3, 2, 4, th.text);
    c.icon(kBoltIcon, bx + (bw - kBoltIcon.w) / 2, by + 2, th.green, 1);
    c.icon(kBoltIcon, bx - 6 - kBoltIcon.w * 2, by - 1, th.green, 2);
    return;
  }
  if (pct >= 0)
    c.rect(bx + 2, by + 2, std::max(minFill, ((bw - 4) * std::min(pct, 100) + 50) / 100), bh - 4,
           pct > lowPct ? th.green : th.pink);
  c.rect(bx + bw, by + 3, 2, 4, th.text);
  char s[8];
  if (pct >= 0) snprintf(s, sizeof(s), "%d%%", std::min(pct, 100));
  else snprintf(s, sizeof(s), "--%%");
  c.text(kSmall, 2, bx - 6, 18, s, th.text, Align::Right);
}

void clockLine(Canvas& c, const Theme& th, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  if (s.idle.localTimeS < 0) {
    c.text(kSmall, 2, 24, 18, "--:--", th.dim);
    return;
  }
  uint32_t ms = static_cast<uint32_t>(s.idle.localTimeS) * 1000u + (t - s.shownMs);
  next.in(60000 - ms % 60000);
  uint32_t sec = ms / 1000 % 86400;
  const ClockText clock = formatClockTime(static_cast<uint16_t>(sec / 60), st.clock24);
  int w = c.text(kSmall, 2, 24, 18, clock.hm, th.text);
  if (*clock.period) c.text(kSmall, 2, 24 + w + 6, 18, clock.period, th.dim);
}

// The keys, each kw wide from the left (the whole width shared out when kw is 0).
void bar(Canvas& c, const Theme& th, const ScreenState& s, const BarKey* keys, int n, uint32_t t, Next& next, int kw) {
  if (kw == 0) kw = W / n;
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  bool flash = s.pressed != Key::None && before(t, s.pressedUntilMs);
  if (flash) next.at(t, s.pressedUntilMs);
  for (int i = 0; i < n; i++) {
    const int x0 = i * kw;
    if (flash && s.pressed == keys[i].key) c.rect(x0, BAR_Y + 2, kw, H - BAR_Y - 2, th.face);
    if (i) c.rect(x0, BAR_Y + 14, 1, 50, th.faint);
    c.icon(keys[i].icon, x0 + kw / 2 - keys[i].icon.w, BAR_Y + 18, keys[i].color);
    c.text(kSmall, c.measureText(kSmall, 2, keys[i].label) <= kw - 2 ? 2 : 1, x0 + kw / 2, 262, keys[i].label, th.text, Align::Center);
  }
}

// BACK in its usual third; MENU pages forward with NEXT in the last third. INFO names its link, LANGUAGE.
void localizationBar(Canvas& c, const Theme& th, const ScreenState& s, bool fromMenu, uint32_t t, Next& next) {
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}};
  bar(c, th, s, keys, 1, t, next, W / 3);
  const int x = fromMenu ? W * 2 / 3 : W / 3;
  if (s.pressed == Key::Localization && before(t, s.pressedUntilMs)) {
    c.rect(x, BAR_Y + 2, W - x, H - BAR_Y - 2, th.face);
    next.at(t, s.pressedUntilMs);
  }
  c.rect(W / 3, BAR_Y + 14, 1, 50, th.faint);
  if (fromMenu) {
    // Mirror BACK's icon and third-width key on the far right, leaving the middle empty.
    c.rect(x, BAR_Y + 14, 1, 50, th.faint);
    c.icon(kPlayIcon, x + W / 6 - kPlayIcon.w, BAR_Y + 18, th.text);
    c.text(kSmall, 2, x + W / 6, 262, "NEXT", th.text, Align::Center);
  } else {
    // The icon and the word on BACK's rows, in the middle of the rest of the bar.
    c.icon(kPlayIcon, W * 2 / 3 - kPlayIcon.w, BAR_Y + 18, th.accent);
    c.text(kSmall, 2, W * 2 / 3, 262, "LANGUAGE", th.text, Align::Center);
  }
}

void groundLine(Canvas& c, const char* str, uint16_t color, bool arrow) {
  int w = c.measureText(kSmall, 2, str) + (arrow ? 18 : 0);
  int x = W / 2 - w / 2;
  c.text(kSmall, 2, x, 193, str, color);
  if (arrow) c.icon(kPlayIcon, x + w - 10, 183, color, 1);
}

// Text with a one-pixel outline all round, so it reads on any scene.
int outlinedText(Canvas& c, int x, int y, const char* str, uint16_t color, uint16_t ink) {
  static constexpr int8_t kAround[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
  for (const auto& d : kAround) c.text(kSmall, 2, x + d[0], y + d[1], str, ink);
  return c.text(kSmall, 2, x, y, str, color);
}

// A tag against the left edge, centred on a row: a triangle pointing out at the button and a word.
void buttonTag(Canvas& c, const Theme& th, int row, const char* word, uint16_t border) {
  const int w = 15 + c.measureText(kSmall, 2, word) + 4;  // from the edge: triangle, gap, word, gap
  c.roundRect(-6, row - 8, w + 7, 16, 5, border);
  c.roundRect(-6, row - 7, w + 6, 14, 4, th.face);
  c.icon(kButtonIcon, 3, row - kButtonIcon.h, th.text);
  c.text(kSmall, 2, 15, row + 5, word, th.text);
}

// On the home screen, a tag level with each button naming it (or saying what it does, with
// ScreenStyle::buttonActions): BOOT's on the scene, PWR's on the touch bar above its icons, until
// PWR's own prompt takes the touch bar.
void buttonHints(Canvas& c, const Theme& th, const ScreenStyle& st, const ScreenState& s, uint32_t t,
                 const char* bootDoes, uint16_t sceneBorder) {
  buttonTag(c, th, kBootRow, st.buttonActions ? bootDoes : "BOOT", sceneBorder);
  bool prompting = s.offHolding && t - s.offHoldSinceMs >= kLongPressMs;
  if (!prompting) buttonTag(c, th, kPwrTagRow, st.buttonActions ? "SLEEP" : "PWR", th.faint);
}

// PWR held towards switching off: from a second, the prompt over the touch bar and a bar along its
// top, full at 5 s, when it switches off (the bar animates, so it changes on time).
void holdFeedback(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  if (!s.offHolding || t == s.offHoldSinceMs) return;
  const uint32_t held = std::min(t - s.offHoldSinceMs, kSwitchOffHoldMs);
  if (held >= kLongPressMs) {
    c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
    c.rect(0, BAR_Y, W, 2, th.faint);
    c.text(kBig, 2, W / 2, 238, "KEEP HOLDING", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 262, "TO SWITCH OFF", th.pink, Align::Center);
    c.rect(0, BAR_Y, static_cast<int>((W * held + kSwitchOffHoldMs / 2) / kSwitchOffHoldMs), 2,
           held >= kSwitchOffHoldMs ? th.pink : th.hi);
  }
  if (held < kSwitchOffHoldMs) next.in(held < kLongPressMs ? kLongPressMs - held : 16);
}

// ---------------------------------------------------------------- screens

void homeBar(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  const BarKey keys[] = {{Key::Menu, kMenuIcon, "MENU", th.accent},
                         {Key::Care, kHeartIcon, "CARE", th.pink},
                         {Key::Info, kInfoIcon, "INFO", th.hi}};
  bar(c, th, s, keys, 3, t, next);
  // A food or litter reminder waiting: a small bubble with a "!" on CARE's heart, where FEED and
  // CLEAN LITTER are, drawn like the one over the pet (Bryan's pick, 12 Nov).
  const uint8_t careKinds = 1 << static_cast<int>(Remind::Food) | 1 << static_cast<int>(Remind::Litter);
  if (s.screen == Screen::Idle && (s.idle.careDue & careKinds)) {
    const int x = W / 2 + 9, y = BAR_Y + 4, w = 18, h = 18;
    c.roundRect(x - 2, y - 2, w + 4, h + 4, 7, th.shadow);
    c.roundRect(x, y, w, h, 5, th.mint);
    c.rect(x + w / 2 - 1, y + 3, 3, 8, th.alert);
    c.rect(x + w / 2 - 1, y + 13, 3, 3, th.alert);
  }
}

// ---------------------------------------------------------------- Waymond's day (mock/cat-screens.html)

// Text on the scene's ground: cream inside a one-pixel ink outline, so it reads on grass or bricks.
int groundText(Canvas& c, const Theme& th, int x, const char* str, uint16_t color) {
  return outlinedText(c, x, 193, str, color, th.text);
}

// The bowl, filling with food as the day's steps add up to the goal: four rows of it, heaped once
// the goal is met.
void bowl(Canvas& c, const Theme& th, int x, int y, uint32_t steps, uint32_t goal) {
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++)
      if (dx || dy) c.icon(kBowlIcon, x + dx, y + dy, th.text, 1);
  c.rect(x + 1, y + 1, 13, 1, th.text);
  c.icon(kBowlIcon, x, y, th.mint, 1);
  if (!goal) return;
  int rows = static_cast<int>(std::min<uint64_t>(4, (static_cast<uint64_t>(steps) * 8 + goal) / (2ull * goal)));
  for (int j = 0; j < rows; j++) {
    const char* row = kBowlRows[4 - j];
    int l = static_cast<int>(strchr(row, '#') - row) + 1, r = static_cast<int>(strrchr(row, '#') - row);
    c.rect(x + l, y + 4 - j, std::max(0, r - l), 1, th.kibble);
  }
  if (steps >= goal) {
    static constexpr int8_t kHeap[5][2] = {{4, -1}, {7, -2}, {10, -1}, {6, -1}, {8, -1}};
    for (const auto& p : kHeap) c.rect(x + p[0], y + p[1], 1, 1, th.kibble);
  }
}

// "6,240 / 10,000" by the bowl.
void stepsLine(Canvas& c, const Theme& th, uint32_t steps, uint32_t goal) {
  char now[12], target[12], line[28];
  grouped(std::min<uint32_t>(steps, 99999), now, sizeof(now));
  grouped(goal, target, sizeof(target));
  snprintf(line, sizeof(line), "%s / %s", now, target);
  int w = c.measureText(kSmall, 2, line) + 22;
  int x = W / 2 - w / 2;
  bowl(c, th, x, 184, steps, goal);
  groundText(c, th, x + 22, line, th.mint);
}

// His mood bar's place, under the clock (moodBar below).
constexpr int kMoodBarTop = 25, kMoodBarHigh = 14, kMoodBarShift = 16;

// Off the charger at kLowBatteryPct or under (and until 18 %, App::chargeMeShown): he asks to be charged.
bool lowBattery(const IdleView& v) { return v.chargeMe && !v.charging; }

// CHARGE ME! in a small speech bubble up to his left, under his mood bar, in ink on cream as his
// reminders are said, so it reads at a glance; the steps keep the ground line.
void chargeBubble(Canvas& c, const Theme& th) {
  const int w = 6 + std::max(c.measureText(kSmall, 2, "CHARGE"), c.measureText(kSmall, 2, "ME!")) + 6, h = 38;
  const int x = 6, y = kMoodBarTop + kMoodBarHigh + 5;
  speech(c, th, x, y, w, h, x + w - 20, 1);
  c.text(kSmall, 2, x + w / 2, y + 16, "CHARGE", th.shadow, Align::Center);
  c.text(kSmall, 2, x + w / 2, y + 32, "ME!", th.shadow, Align::Center);
}

// A cat whose clips (cat_pack.h) are still being drawn: on his sunny ground, the white egg he
// hatches from, cracking as the drawing gets on, and HATCHING; the touch bar is empty meanwhile.
// It holds still (Bryan, 1 December 2026): the ground on its first frame and no clock ticking over,
// so the screen is drawn again only as the egg cracks further (ScreenModel::showIdle) and both
// cores paint him.
void drawCatHatching(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(Pet::Cat);
  const IdleView& v = s.idle;
  Next still;  // what would move it, left unasked
  drawScene(c, art(Art::SceneCatIdle), 0, still);
  eggShell(c, kPetFeet, 0, v.catPct < 0 ? 0 : v.catPct);
  clockLine(c, th, s, st, t, still);
  battery(c, th, v.batteryPct, v.charging, kLowBatteryPct, 1);
  groundText(c, th, W / 2 - c.measureText(kSmall, 2, "HATCHING") / 2, "HATCHING", th.mint);
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  (void)st;
  (void)next;
}

// His mood bar (mood.h), centred under the clock.
const char* const kMoodHeartRows[] = {".##.##.", "#######", "#######", ".#####.", "..###..", "...#..."};
const char* const kMoodSleepRows[] = {"#####", "...#.", "..#..", ".#...", "#####"};
const Icon kMoodHeartIcon = makeIcon(kMoodHeartRows), kMoodSleepIcon = makeIcon(kMoodSleepRows);
constexpr uint16_t kMoodHappy = rgb565(0x88d878), kMoodContent = rgb565(0xf8d838), kMoodBored = rgb565(0xf8a830),
                   kMoodSad = rgb565(0xe86080), kMoodEmpty = rgb565(0xd8e8f4), kMoodHeart = rgb565(0xe84070);

// His care's +1 moment (ScreenState::gain) is still on.
bool gaining(const ScreenState& s, uint32_t t) { return s.gain && before(t, s.gainSinceMs + kGainShowMs); }

// A heart and sixteen blocks, in his mood's colour; asleep a Z and no blocks. The block his care
// just added blinks before it stays.
void moodBar(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  const IdleView& v = s.idle;
  constexpr int kBlock = 6, kGap = 2, kHigh = kMoodBarHigh, kLead = 20, kTop = kMoodBarTop;
  constexpr int kWide = kLead + kCatMoodBlocks * (kBlock + kGap) + kGap;
  const int x = W / 2 - kWide / 2 - kMoodBarShift;
  const bool asleep = v.mood == Mood::Sleeping;
  const Icon& icon = asleep ? kMoodSleepIcon : kMoodHeartIcon;
  const int iy = kTop + (kHigh - icon.h * 2) / 2;
  for (int dy = -2; dy <= 2; dy += 2)
    for (int dx = -2; dx <= 2; dx += 2)
      if (dx || dy) c.icon(icon, x + dx, iy + dy, th.text);
  c.icon(icon, x, iy, asleep ? th.mint : kMoodHeart);
  const uint16_t lit = v.mood == Mood::Happy ? kMoodHappy : v.mood == Mood::Content ? kMoodContent
                       : v.mood == Mood::Restless ? kMoodBored : kMoodSad;
  int lits = asleep ? 0 : v.moodBlocks;
  if (gaining(s, t) && s.gainBlink && lits > 0 && before(t, s.gainSinceMs + kGainBlinkMs)) {
    next.period(t - s.gainSinceMs, kGainBlinkStepMs);
    // Off first, so they are seen to arrive.
    if ((t - s.gainSinceMs) / kGainBlinkStepMs % 2 == 0) lits -= std::min<int>(lits, s.gainBlink);
  }
  c.rect(x + kLead, kTop, kWide - kLead, kHigh, th.text);
  for (int i = 0; i < kCatMoodBlocks; i++)
    c.rect(x + kLead + kGap + i * (kBlock + kGap), kTop + kGap, kBlock, kHigh - 2 * kGap, i < lits ? lit : kMoodEmpty);
}

// What his care was worth, in a small speech bubble up to his left, under his mood bar: +1 (a game's toy up to +3) and the bar's heart, or +0 for one he already had today.
// Under it, a game's toy, with how many are left of it: -1 by it when it was used up, KEPT when not.
constexpr int kGainBubbleH = 30;
// His streak, right of his mood bar: a flame and the days in a row. From 6 PM with today not kept yet,
// a "!" on the flame.
const char* const kFlameRows[] = {"...#...", "..##...", "..###..", ".#####.", ".#####.", "#######", "#######", ".#####."};
const char* const kFlameCoreRows[] = {".......", ".......", ".......", ".......", "....#..", "..###..", "..###..", "..###.."};
const Icon kFlameIcon = makeIcon(kFlameRows), kFlameCoreIcon = makeIcon(kFlameCoreRows);
constexpr uint16_t kFlame = rgb565(0xf88830), kFlameCore = rgb565(0xf8d838);
// The "!": a red badge with a white mark, in the screen's own pixel, on the flame's top right.
const char* const kAlertInkRows[] = {"....######....", "..##########..", ".############.", ".############.", "##############", "##############", "##############", "##############", "##############", "##############", ".############.", ".############.", "..##########..", "....######...."};
const char* const kAlertRows[] = {"............", "...######...", "..########..", ".##########.", ".##########.", ".##########.", ".##########.", ".##########.", ".##########.", "..########..", "...######...", "............"};
const char* const kAlertMarkRows[] = {"............", "............", ".....##.....", ".....##.....", ".....##.....", ".....##.....", ".....##.....", "............", ".....##.....", ".....##.....", "............", "............"};
const Icon kAlertInk = makeIcon(kAlertInkRows), kAlert = makeIcon(kAlertRows), kAlertMark = makeIcon(kAlertMarkRows);
constexpr uint16_t kAlertRed = rgb565(0xe83040);

void streakBadge(Canvas& c, const Theme& th, const IdleView& v) {
  char text[12];
  snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(std::min<uint32_t>(v.streak, 999)));
  constexpr int kBarRight = W / 2 + (20 + kCatMoodBlocks * 8 + 2) / 2 - kMoodBarShift;
  const int x = kBarRight + 6, y = kMoodBarTop - 1;
  for (int dy = -2; dy <= 2; dy += 2)
    for (int dx = -2; dx <= 2; dx += 2)
      if (dx || dy) c.icon(kFlameIcon, x + dx, y + dy, th.text);
  c.icon(kFlameIcon, x, y, kFlame);
  c.icon(kFlameCoreIcon, x, y, kFlameCore);
  if (v.streakAtRisk) {
    c.icon(kAlertInk, x + 4, y - 6, th.text, 1);
    c.icon(kAlert, x + 5, y - 5, kAlertRed, 1);
    c.icon(kAlertMark, x + 5, y - 5, rgb565(0xffffff), 1);
  }
  c.text(kSmall, 2, x + 19, kMoodBarTop + kMoodBarHigh - 1, text, th.text);
}

int gainBubbleTop(const ScreenState&) { return kMoodBarTop + kMoodBarHigh + 5; }

void gainToy(Canvas& c, const Theme& th, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  if (s.gainToy.own()) return;
  const int x = 8, y = gainBubbleTop(s) + kGainBubbleH + 10;
  drawGainToy(c, st, s.gainToy, x, y, t, next);
  char left[8];
  snprintf(left, sizeof(left), "x%d", std::min<int>(s.gainLeft, 999));
  const int w = c.measureText(kSmall, 2, left) + 8;
  c.rect(x + 44, y + 22, w, 16, th.text);
  c.rect(x + 45, y + 23, w - 2, 14, rgb565(0xffffff));
  c.text(kSmall, 2, x + 48, y + 35, left, th.text);
  if (s.gainHearts) {
    outlinedText(c, x + 44, y + 14, "-1", kMoodHeart, th.text);
  } else {
    const int kw = c.measureText(kSmall, 2, "KEPT") + 8;
    c.rect(x + 44, y + 2, kw, 16, th.text);
    c.rect(x + 45, y + 3, kw - 2, 14, kMoodHappy);
    c.text(kSmall, 2, x + 48, y + 15, "KEPT", th.text);
  }
}

void gainBubble(Canvas& c, const Theme& th, const ScreenState& s) {
  char text[8];
  snprintf(text, sizeof(text), "+%u", s.gainHearts);
  const int tw = c.measureText(kBig, 2, text), hw = kMoodHeartIcon.w * 2, w = 10 + tw + 6 + hw + 10, h = kGainBubbleH;
  const int x = 6, y = gainBubbleTop(s);
  speech(c, th, x, y, w, h, x + w - 20, 1);
  c.text(kBig, 2, x + 10, y + h / 2 + 8, text, th.shadow);
  // A +0's heart is pale, as on the toy picker's badge.
  c.icon(kMoodHeartIcon, x + 10 + tw + 6, y + h / 2 - kMoodHeartIcon.h, s.gainHearts ? kMoodHeart : th.faint, 2);
}

// On the ground line, where his steps are, as a game's toy is used up: "YARN USED, 3 LEFT".
void usedLine(Canvas& c, const Theme& th, const ScreenState& s) {
  const Item& it = itemAt(Pet::Cat, s.gainToy.item);
  char line[40];
  snprintf(line, sizeof(line), c.tr("%s%s USED, %d LEFT"), s.gainToy.gold ? c.tr("GOLD ") : "", c.tr(it.label), s.gainLeft);
  if (c.measureText(kSmall, 2, line) > W - 8) snprintf(line, sizeof(line), c.tr("%s%s USED"), s.gainToy.gold ? c.tr("GOLD ") : "", c.tr(it.label));
  groundText(c, th, W / 2 - c.measureText(kSmall, 2, line) / 2, line, th.mint);
}

// On the ground line for a care he already had today, where his steps are. His name doesn't fit
// beside it at this size.
void alreadyLine(Canvas& c, const Theme& th, CatCare kind) {
  const char* line = kind == CatCare::Fetch  ? "ALREADY FETCHED TODAY"
                     : kind == CatCare::Play ? "ALREADY PLAYED TODAY"
                     : kind == CatCare::Feed ? "ALREADY ATE TODAY"
                                             : "LITTER ALREADY CLEAN";
  groundText(c, th, W / 2 - c.measureText(kSmall, 2, line) / 2, line, th.mint);
}

// What he does: the petting clip, trotting while steps come in, else his mood (the dog's restless
// is his hungry).
void drawCatIdle(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const IdleView& v = s.idle;
  if (v.catHatching) {
    drawCatHatching(c, s, st, t, next);
    return;
  }
  if (s.petting && before(t, s.petUntilMs)) {
    next.at(t, s.petUntilMs);
    drawScene(c, scene_cat_happy, t, next);
    drawPet(c, art(Art::PetCatPetting), t - s.petSinceMs, next);
  } else {
    const LunaSprite* scene = &scene_cat_idle;
    const LunaSprite* pet = &art(Art::PetCat);
    if (v.moving) {
      // His trot and the wall under his paws run on his own clock, which keeps step with whoever
      // carries him (the wall a screen pixel a frame of his), so the screen redraws once a frame.
      uint32_t w = walkClock(s, t);
      Next nw;
      drawScene(c, scene_cat_trot, w, nw);
      drawPet(c, art(Art::PetCatTrot), w, nw);
      if (nw.ms != kNever) next.in(walkWait(s, t, nw.ms));
    } else {
      switch (v.mood) {
        case Mood::Sleeping: scene = &scene_cat_sleep, pet = &art(Art::PetCatSleeping); break;
        case Mood::Happy: scene = &scene_cat_happy, pet = &art(Art::PetCatFed); break;  // the hops are FED!'s
        case Mood::Restless: pet = &art(Art::PetCatHungry); break;
        case Mood::Sad: pet = &art(Art::PetCatSad); break;
        case Mood::Content: break;
      }
      drawScene(c, *scene, t, next);
      drawPet(c, *pet, t, next);
    }
    // The waiting bubble sits under the mood bar: two icons wide, it would reach under the bar.
    if (v.careDue)
      careBubble(c, th, v.careDue, t, next, kMoodBarTop + kMoodBarHigh + 5);
  }
  moodBar(c, th, s, t, next);
  streakBadge(c, th, v);
  const bool gain = gaining(s, t);
  if (gain) {  // his +1 moment has CHARGE ME!'s place for its few seconds
    next.at(t, s.gainSinceMs + kGainShowMs);
    gainBubble(c, th, s);
    gainToy(c, th, s, st, t, next);
  } else if (lowBattery(v)) {
    chargeBubble(c, th);
  }
  clockLine(c, th, s, st, t, next);
  battery(c, th, v.batteryPct, v.charging, kLowBatteryPct, 1);
  if (gain && !s.gainHearts) alreadyLine(c, th, s.gainKind);
  else if (gain && !s.gainToy.own()) usedLine(c, th, s);
  else stepsLine(c, th, v.stepsToday, v.stepGoal);
  homeBar(c, th, s, t, next);
  buttonHints(c, th, st, s, t, "MENU", th.text);
  holdFeedback(c, th, s, t, next);
}

// The goal reached: two happy hops, a full bowl, and the day in the bar where the keys were (a tap
// anywhere goes back to idle).
void drawFed(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const IdleView& v = s.idle;
  next.at(t, s.fedSinceMs + kFedShowMs);
  drawScene(c, scene_cat_happy, t, next);
  drawPet(c, art(Art::PetCatHappy), t - s.fedSinceMs, next);
  stepsLine(c, th, std::max(v.stepsToday, v.stepGoal), v.stepGoal);
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  c.text(kBig, 3, 16, 236, "FED!", th.hi);
  char text[16];
  snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(v.streak));
  int nw = c.text(kBig, 2, 224, 236, text, th.text, Align::Right);
  c.text(kSmall, 2, 224 - nw - 8, 236, "STREAK", th.dim, Align::Right);
  // The steps are on the ground line above; the bar adds how far, and when he was fed.
  snprintf(text, sizeof(text), "%.1f", shownDistance(v.todayM, st));
  int dw = c.text(kBig, 2, 16, 264, text, th.text);
  c.text(kSmall, 2, 16 + dw + 6, 264, unit(st), th.dim);
  if (v.fedAtS >= 0) {
    const ClockText clock = formatClockTime(static_cast<uint16_t>(v.fedAtS / 60 % 1440), st.clock24);
    snprintf(text, sizeof(text), "%s%s%s", clock.hm, *clock.period ? " " : "", clock.period);
    c.text(kSmall, 2, 224, 264, text, th.dim, Align::Right);
  }
  holdFeedback(c, th, s, t, next);
}

// The unhatched egg's colours, whatever the pet will be (Bryan, 14 November 2026): a white shell, its
// zigzag and its cracks blue.
constexpr uint16_t kEggShell = rgb565(0xf8f8f8), kEggLine = rgb565(0x3868d0);

// The egg, `px` screen pixels to each of its own, its top left at (x0, y0). `tilt` leans it sideways
// (in screen pixels), the top further than the middle and the bottom band still.
void drawEgg(Canvas& c, int x0, int y0, int px, uint16_t shell, uint16_t line, bool lined, int tilt) {
  const int bands[3][2] = {{0, 6}, {6, 11}, {11, kEggIcon.h}};
  for (int b = 0; b < 3; b++) {
    const int dx = tilt * (2 - b) / 2;
    for (int r = bands[b][0]; r < bands[b][1]; r++)
      for (int col = 0; col < kEggIcon.w; col++) {
        const char ch = kEggIcon.rows[r][col];
        if (ch == '#' || (lined && ch == 'o'))
          c.rect(x0 + dx + col * px, y0 + r * px, px, px, ch == '#' ? shell : line);
      }
  }
}

// The unhatched egg, 6 screen pixels to its own, its bottom at row `bottom`. `cracked` (percent of
// the way to hatching) draws cracks across its shell: one from a third of the way, a second from
// two thirds.
void eggShell(Canvas& c, int bottom, int tilt, int cracked) {
  constexpr int kScale = 6;
  const int x0 = W / 2 - kEggIcon.w * kScale / 2, y0 = bottom - kEggIcon.h * kScale;
  drawEgg(c, x0, y0, kScale, kEggShell, kEggLine, true, tilt);
  // Cracks: zigzags 3 px thick, each step one egg pixel down and one across.
  struct Step { int8_t col, row; };
  static constexpr Step kFirst[] = {{8, 1}, {7, 2}, {8, 3}, {7, 4}, {8, 5}, {9, 6}};
  static constexpr Step kSecond[] = {{3, 2}, {4, 3}, {3, 4}, {4, 5}, {5, 6}, {4, 7}};
  auto crack = [&](const Step* steps, int n) {
    for (int i = 0; i + 1 < n; i++) {
      const int r = steps[i].row, dx = tilt * (2 - (r < 6 ? 0 : r < 11 ? 1 : 2)) / 2;
      const int ax = x0 + dx + steps[i].col * kScale + kScale / 2, ay = y0 + r * kScale + kScale / 2;
      const int bx = x0 + dx + steps[i + 1].col * kScale + kScale / 2, by = y0 + steps[i + 1].row * kScale + kScale / 2;
      for (int k = 0; k <= kScale; k++)
        c.rect(ax + (bx - ax) * k / kScale - 1, ay + (by - ay) * k / kScale - 1, 3, 3, kEggLine);
    }
  };
  if (cracked >= kFirstCrackPct) crack(kFirst, sizeof(kFirst) / sizeof(kFirst[0]));
  if (cracked >= kSecondCrackPct) crack(kSecond, sizeof(kSecond) / sizeof(kSecond[0]));
}

// The unhatched egg floating among Luna's stars, with her moon and no ground (Bryan, 14 November
// 2026). It bobs gently up and down in time with the stars' twinkle, so the screen redraws no more
// often than they ask.
void eggScene(Canvas& c, int tilt, int cracked, uint32_t t, Next& next) {
  drawScene(c, scene_egg, t, next);
  // Half way between the status line and SHAKE TO HATCH, give or take the bob: two screen pixels
  // either way over 2.4 s.
  constexpr int kMiddle = 101;
  const int step = static_cast<int>(t / 150 % 16), bob = (step < 8 ? step : 16 - step) / 2 - 2;
  eggShell(c, kMiddle + kEggIcon.h * 6 / 2 + bob, tilt, cracked);
}

// SHAKE! beside the egg tipping one way then the other, a tick either side, the egg's middle level
// with the word's.
void shakeHint(Canvas& c, const Theme& th, uint32_t t, Next& next, bool lined) {
  constexpr uint32_t kWobbleMs = 160;
  // The word's 14 rows end 3 above its baseline, so its middle is 9.5 up; the egg is 32 tall.
  constexpr int kTextBase = 248;
  const int kTop = kTextBase - 9 - kEggIcon.h;
  const int side = (t / kWobbleMs) % 2 ? 1 : -1, ex = 109 + side * 3;
  if (lined) drawEgg(c, ex - kEggIcon.w, kTop, 2, kEggShell, kEggLine, true, 0);
  else c.icon(kEggIcon, ex - kEggIcon.w, kTop, th.text, 2);
  for (int k : {-1, 1}) {
    const int tx = k < 0 ? ex - kEggIcon.w - 9 : ex + kEggIcon.w + 6;
    c.rect(tx, kTop + 7 + (k == side ? -3 : 3), 3, 6, th.dim);
  }
  next.in(kWobbleMs - t % kWobbleMs);
  c.text(kBig, 2, 182, kTextBase, "SHAKE!", th.text, Align::Center);
}

// An unhatched egg's touch bar: INFO, and beside it the egg tipping one way then the other with
// SHAKE!, as FEED's bar shows it.
void hatchBar(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  const BarKey keys[] = {{Key::Info, kInfoIcon, "INFO", th.hi}};
  bar(c, th, s, keys, 1, t, next, W / 3);
  c.rect(W / 3, BAR_Y + 14, 1, 50, th.faint);
  shakeHint(c, th, t, next, true);
}

// PWR held 5 s: the dog sits on under the moon, the cat curls up with his day saved, an unhatched
// egg just waits; then the screen goes dark.
void drawSwitchingOff(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  if (!before(t, s.sinceMs + kSwitchingOffMs)) {
    c.fill(kOff);
    return;
  }
  next.at(t, s.sinceMs + kSwitchingOffMs);
  if (st.pet == Pet::Cat) {
    drawScene(c, scene_cat_sleep, t, next);
    drawPet(c, art(Art::PetCatSleeping), t, next);
    const char* saved = "STEPS SAVED";
    groundText(c, th, W / 2 - c.measureText(kSmall, 2, saved) / 2, saved, th.mint);
  } else {
    eggScene(c, 0, 0, t, next);
  }
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  c.text(kBig, 2, W / 2, 238, "SWITCHING OFF", th.text, Align::Center);
  c.text(kSmall, 2, W / 2, 262, "HOLD PWR TO SWITCH ON", th.dim, Align::Center);
}

// An egg that doesn't know its pet yet: no dog, no cat, until the app pairs it. Unpaired, it asks
// to be shaken (App::updateEgg): it rocks for a moment each time the shakes add up, and cracks as
// they do.
void drawEggIdle(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const IdleView& v = s.idle;
  int tilt = 0;
  if (v.unhatched && v.hatch && before(t, s.hatchShookMs + ScreenModel::kHatchRockMs)) {
    constexpr uint32_t kRockMs = 90;
    const uint32_t since = t - s.hatchShookMs;
    tilt = (since / kRockMs) % 2 ? 4 : -4;
    next.in(kRockMs - since % kRockMs);
  }
  eggScene(c, tilt, v.unhatched ? v.hatch : 0, t, next);
  clockLine(c, th, s, st, t, next);
  battery(c, th, v.batteryPct, v.charging);
  if (v.unhatched) groundLine(c, "SHAKE TO HATCH", th.mint, false);
  if (v.unhatched) hatchBar(c, th, s, t, next);
  else homeBar(c, th, s, t, next);
  holdFeedback(c, th, s, t, next);
}

// A number in the big font with its unit after it, centred as a pair.
void bigNumber(Canvas& c, const Theme& th, const char* number, const char* unitText, int y) {
  int bw = c.measureText(kBig, 3, number), uw = c.measureText(kSmall, 2, unitText);
  int x = W / 2 - (bw + 8 + uw) / 2;
  c.text(kBig, 3, x, y, number, th.text);
  c.text(kSmall, 2, x + bw + 8, y, unitText, th.dim);
}

void row(Canvas& c, const Theme& th, int i, int top, const char* key, const char* value, uint16_t color) {
  int y = top + i * 18;
  c.text(kSmall, 2, 24, y, key, th.dim);
  c.text(kSmall, 2, 216, y, value, color, Align::Right);
}
void row(Canvas& c, const Theme& th, int i, int top, const char* key, const char* value) {
  row(c, th, i, top, key, value, th.text);
}

// A number centred with its unit after it, in the big font at 3x, or 2x when that won't fit.
void stepNumber(Canvas& c, const Theme& th, uint32_t n, const char* unitText, int y) {
  char s[16];
  grouped(n, s, sizeof(s));
  int size = c.measureText(kBig, 3, s) + 8 + c.measureText(kSmall, 2, unitText) <= W - 16 ? 3 : 2;
  int bw = c.measureText(kBig, size, s), uw = c.measureText(kSmall, 2, unitText);
  int x = W / 2 - (bw + 8 + uw) / 2;
  c.text(kBig, size, x, y, s, th.text);
  c.text(kSmall, 2, x + bw + 8, y, unitText, th.dim);
}

// A step tracker's week: each day's steps, today's goal as a dashed line over the bars, today lit,
// and how many days were `met` (the cat's FED; nullptr for an unhatched egg, which has no goal).
void drawStepWeek(Canvas& c, const Theme& th, const StatsView& v, const char* met) {
  constexpr int n = DeviceStats::kDays;
  const uint32_t goal = v.dayGoal[n - 1];
  uint32_t total = 0, metDays = 0;
  double max = goal * 1.25;
  for (int i = 0; i < n; i++) {
    total += v.daySteps[i];
    max = std::max(max, static_cast<double>(v.daySteps[i]));
    if (v.dayGoal[i] && v.daySteps[i] >= v.dayGoal[i]) metDays++;
  }
  if (max <= 0) max = 1;
  c.text(kSmall, 2, W / 2, 22, "LAST 7 DAYS", th.dim, Align::Center);
  stepNumber(c, th, total, "STEPS", 56);
  const int bwid = 20, gap = 10, span = n * bwid + (n - 1) * gap, x0 = W / 2 - span / 2, base = 160, hmax = 82;
  auto height = [&](uint32_t steps) { return static_cast<int>(floor(hmax * steps / max + 0.5)); };
  c.rect(x0 - 4, base + 1, span + 8, 1, th.faint);
  for (int i = 0; i < n; i++) {
    uint32_t steps = v.daySteps[i];
    int h = steps ? std::max(3, height(steps)) : 1;
    bool today = i == n - 1;
    c.rect(x0 + i * (bwid + gap), base - h + 1, bwid, h, today ? th.hi : th.accent);
  }
  if (goal) {
    int y = base - height(goal);
    for (int x = x0 - 4; x < x0 + span + 4; x += 6) c.rect(x, y, 3, 1, th.text);
  }
  if (v.weekday >= 0) {
    static const char* const en[] = {"S", "M", "T", "W", "T", "F", "S"};
    static const char* const sk[] = {"NE", "PO", "UT", "ST", "ŠT", "PI", "SO"};
    const auto* letters = c.language() == Language::Slovak ? sk : en;
    for (int i = 0; i < n; i++) {
      const char* letter = letters[(v.weekday - (n - 1 - i) + 7 * n) % 7];
      c.text(kSmall, 2, x0 + i * (bwid + gap) + bwid / 2, 176, letter, i == n - 1 ? th.hi : th.dim, Align::Center);
    }
  }
  if (!met) return;  // an unhatched egg has no goal to meet
  char s[24];
  snprintf(s, sizeof(s), c.tr("%lu OF 7 %s"), static_cast<unsigned long>(metDays), c.tr(met));
  c.text(kSmall, 2, 24, 196, s, th.text);
  snprintf(s, sizeof(s), c.tr("STREAK %lu"), static_cast<unsigned long>(v.streak));
  c.text(kSmall, 2, 216, 196, s, th.hi, Align::Right);
}

void drawStepAllTime(Canvas& c, const Theme& th, const StatsView& v, const ScreenStyle& st, const char* met) {
  c.text(kSmall, 2, W / 2, 22, "ALL TIME", th.dim, Align::Center);
  char s[24], key[16];
  grouped(v.totalSteps, s, sizeof(s));
  c.text(kBig, 3, W / 2, 56, s, th.text, Align::Center);
  c.text(kSmall, 2, W / 2, 76, "STEPS", th.dim, Align::Center);
  int i = 0;
  if (met) {
    snprintf(key, sizeof(key), c.tr("DAYS %s"), c.tr(met));
    snprintf(s, sizeof(s), "%lu/%lu", static_cast<unsigned long>(v.daysMet), static_cast<unsigned long>(v.daysCounted));
    row(c, th, i++, 108, key, s);
    snprintf(s, sizeof(s), "%lu", static_cast<unsigned long>(v.bestStreak));
    row(c, th, i++, 108, "BEST STREAK", s, th.hi);
  }
  grouped(v.daysCounted ? static_cast<uint32_t>(floor(static_cast<double>(v.totalSteps) / v.daysCounted + 0.5)) : 0, s,
          sizeof(s));
  row(c, th, i++, 108, "A DAY", s);
  char d[16];
  grouped(static_cast<uint32_t>(floor(shownDistance(v.totalM, st) + 0.5)), d, sizeof(d));
  snprintf(s, sizeof(s), "%s %s", d, unit(st));
  row(c, th, i++, 108, "DISTANCE", s);
}

void drawStats(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  c.fill(th.sky);
  const char* met = st.pet == Pet::Cat ? "FED" : nullptr;  // an unhatched egg has no goal
  if (s.stats.allTimePage) drawStepAllTime(c, th, s.stats, st, met);
  else drawStepWeek(c, th, s.stats, met);
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text},
                         {Key::Page, s.stats.allTimePage ? kStatsIcon : kCalIcon, s.stats.allTimePage ? "7 DAYS" : "ALL TIME", th.accent}};
  bar(c, th, s, keys, 2, t, next);
  holdFeedback(c, th, s, t, next);
}

// Cuts text in the small font down to `room` pixels, ending it with ".." when something was cut.
void fitText(char* text, size_t cap, int room) {
  size_t n = strlen(text);
  if (Canvas::measure(kSmall, 2, text) <= room) return;
  const int dots = Canvas::measure(kSmall, 2, "..");
  do text[--n] = '\0';
  while (n > 1 && Canvas::measure(kSmall, 2, text) + dots > room);
  if (n + 3 <= cap) memcpy(text + n, "..", 3);
}

void drawInfo(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const InfoView& v = s.info;
  c.fill(th.sky);
  if (v.resetAsk) {  // RESET EGG's question
    c.text(kBig, 2, W / 2, 60, "RESET EGG?", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 100, "YOUR CAT AND", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 120, "TREASURES", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 140, "WILL BE GONE.", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 172, "STEPS STAY.", th.dim, Align::Center);
    const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Yes, kEggIcon, "RESET", th.pink}};
    bar(c, th, s, keys, 2, t, next);
    holdFeedback(c, th, s, t, next);
    return;
  }
  c.text(kBig, 2, W / 2, 40, "INFO", th.text, Align::Center);
  char value[24];
  if (v.charging) snprintf(value, sizeof(value), "CHARGING");
  else if (v.batteryPct >= 0) snprintf(value, sizeof(value), "%d%%", std::min(v.batteryPct, 100));
  else snprintf(value, sizeof(value), "--");
  int i = 0;
  row(c, th, i++, 80, "BATTERY", value);
  if (v.hatched) {
    if (!v.ageKnown) snprintf(value, sizeof(value), "--");
    else {
      const char* days = c.tr(v.daysOld == 1 ? "DAY" : "DAYS");
      if (c.language() == Language::Slovak)
        days = v.daysOld == 1 ? "DEŇ" : v.daysOld >= 2 && v.daysOld <= 4 ? "DNI" : "DNÍ";
      snprintf(value, sizeof(value), "%lu %s", static_cast<unsigned long>(v.daysOld), days);
    }
    row(c, th, i++, 80, "CAT'S AGE", value);
  }
  grouped(v.totalSteps, value, sizeof(value));
  row(c, th, i++, 80, "STEPS", value);
  row(c, th, i++, 80, "FIRMWARE", v.firmware ? v.firmware : "");
  // RESET EGG once there is a cat to reset; an unhatched egg can choose its localization.
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Reset, kEggIcon, "RESET EGG", th.pink}};
  if (v.hatched) bar(c, th, s, keys, 2, t, next);
  else localizationBar(c, th, s, false, t, next);
  holdFeedback(c, th, s, t, next);
}

}  // namespace kit

bool onWalkClock(const ScreenState& s, Pet pet, uint32_t nowMs) {
  if (pet != Pet::Cat) return false;
  return s.screen == Screen::Idle && s.idle.moving && !(s.petting && kit::before(nowMs, s.petUntilMs)) &&
         !(s.fed && kit::before(nowMs, s.fedSinceMs + kFedShowMs));
}

uint32_t drawScreen(Canvas& c, const ScreenState& s, const ScreenStyle& style, uint32_t nowMs) {
  using namespace kit;
  c.setLanguage(style.language);
  Next next;
  switch (s.screen) {
    case Screen::Blank: c.fill(kOff); break;
    case Screen::Idle:
      if (style.pet == Pet::Cat && s.fed && before(nowMs, s.fedSinceMs + kFedShowMs)) drawFed(c, s, style, nowMs, next);
      else if (style.pet == Pet::Cat) drawCatIdle(c, s, style, nowMs, next);
      else drawEggIdle(c, s, style, nowMs, next);
      break;
    case Screen::SwitchingOff: drawSwitchingOff(c, s, style, nowMs, next); break;
    case Screen::Stats: drawStats(c, s, style, nowMs, next); break;
    case Screen::Info: drawInfo(c, s, style, nowMs, next); break;
    case Screen::Setup: drawSetup(c, s, style, nowMs, next); break;
    case Screen::Menu: drawMenu(c, s, style, nowMs, next); break;
    case Screen::Care: drawCare(c, s, style, nowMs, next); break;
    case Screen::Game: drawGame(c, s, style, nowMs, next); break;
    case Screen::Find: drawFind(c, s, style, nowMs, next); break;
    case Screen::Ring: drawRing(c, s, style, nowMs, next); break;
    case Screen::Treasures: drawTreasures(c, s, style, nowMs, next); break;
    case Screen::Toys: drawToys(c, s, style, nowMs, next); break;
  }
  return next.ms;
}

}  // namespace luna
