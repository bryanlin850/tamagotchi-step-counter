// screen_kit.h
// The pieces the screens are drawn with, shared by every file that draws one: screens.cpp (home,
// walking, stats, info, setup), care_screens.cpp (MENU, CARE and their pages) and game_screens.cpp
// (fetch, play, found items). Each pet's colours, the fonts and icons, the touch bar, the status
// line, and Next, which says when the picture next changes by itself.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <algorithm>

#include "canvas.h"
#include "cat_pack.h"
#include "screens.h"

namespace luna {
namespace kit {

constexpr int W = kScreenW, H = kScreenH, BAR_Y = kBarTop;
constexpr int kPetFeet = 176;  // the row under the pet's feet, on the grass
constexpr uint32_t kLongPressMs = 1000;
constexpr uint16_t kOff = 0;

// Each pet's colours, so nothing of one shows on the other's screens: the dog's moonlit night
// (mock/screens.template.html), the cat's sunny day (mock/cat-screens.html), and greys for an egg
// that doesn't know its pet yet.
struct Theme {
  uint16_t text, dim, faint, panel, face, sky;
  uint16_t hi;      // the dog's moon, the cat's sun: big numbers, today's bar, the PAIR box
  uint16_t pink;    // PET, low battery, failures
  uint16_t accent;  // the dog's teal, the cat's leaf: STATS, the week's bars
  uint16_t green;   // synced, a full battery
  uint16_t mint;    // the ground line (the cat's cream, in an ink outline)
  uint16_t shadow;  // under the dog's WALK DONE!
  uint16_t box;     // inside the PAIR and pairing code boxes
  uint16_t onHi;    // text on a lit unit, and the battery's inside
  uint16_t kibble;  // the food in the cat's bowl
  uint16_t alert;   // the "!" in the bubble on CARE while food or the litter box waits
};
const Theme& themeFor(Pet p);

extern const LunaFont& kBig;
extern const LunaFont& kSmall;

// 1-bit icons as rows of '#' and '.', drawn at 2x unless said otherwise.
constexpr uint8_t rowLen(const char* r) { return *r ? 1 + rowLen(r + 1) : 0; }
template <size_t N>
constexpr Icon makeIcon(const char* const (&rows)[N]) {
  return Icon{rows, rowLen(rows[0]), static_cast<uint8_t>(N)};
}
extern const Icon kStatsIcon, kHeartIcon, kInfoIcon, kBackIcon, kPlayIcon, kCheckIcon, kPawIcon, kCalIcon, kBowlIcon,
    kBoltIcon, kEggIcon, kButtonIcon;
extern const Icon kMenuIcon;  // the home bar's MENU (care_screens.cpp); CARE is kHeartIcon

// The pet and scene clips. The art headers define their arrays static, so only screens.cpp
// includes them (a second file would put a second copy in flash); the other screens ask here.
enum class Art : uint8_t {
  PetDog,
  PetDogWalk,
  PetDogHappy,
  PetDogPetting,
  PetCat,
  PetCatTrot,
  PetCatHappy,
  PetCatPetting,
  PetCatFed,
  PetCatHungry,
  PetCatSad,
  PetCatSleeping,
  // Waymond's care clips (art/pet/waymond_care.py).
  PetCatLitter,     // the litter box wants scooping
  PetCatEating,     // FEED, once the bowl is full
  PetCatSniffBox,   // CLEAN LITTER, all clean
  PetCatStalk,      // the games: crouched, side on
  PetCatRun,
  PetCatPounce,
  PetCatCarry,      // fetch: the ball in his mouth
  PetCatDrop,       // ... and dropped at the start, facing us
  PetCatSwipe,
  PetCatBunnyKick,  // play: the toy caught, on his back
  PetCatFind,       // a find: digging for it
  PetCatPresent,    // ... and holding it up
  SceneIdle,
  SceneHappy,
  SceneWalk,
  SceneCatIdle,
  SceneCatHappy,
  SceneCatTrot,
  SceneCatSleep,
};
const LunaSprite& art(Art a);
// The clip to draw for a pet facing the way it is drawn, or mirrored: mirrored, a hatched cat's
// other side where its pack has one (cat_pack.h), so mirroring shows that side of the cat.
const LunaSprite& artFacing(Art a, bool mirrored);
const LunaSprite& builtInArt(Art a);  // as built in, whatever cat has hatched
// A hatched cat's own clips (cat_pack.h) in place of the built-in cat's, or nullptr for Waymond as
// built in. The pack and its bytes must stay as they are until another has replaced it and the
// screen has drawn a frame since (App keeps the one before for that).
void setCatPack(const CatPack* pack);
const CatPack* catPack();

inline bool before(uint32_t nowMs, uint32_t untilMs) { return static_cast<int32_t>(untilMs - nowMs) > 0; }

// The soonest moment the picture changes by itself, as ms from now.
struct Next {
  uint32_t ms = kNever;
  void in(uint32_t d) { ms = std::min(ms, d); }
  void at(uint32_t nowMs, uint32_t whenMs) {
    if (before(nowMs, whenMs)) in(whenMs - nowMs);
  }
  void period(uint32_t t, uint32_t every) { in(every - t % every); }
};

// The frame of a clip t ms into it, looping; tells `next` when the frame changes.
uint16_t frameAt(const LunaSprite& s, uint32_t t, Next& next);

void grouped(uint32_t n, char* out, size_t len);  // 1284 -> "1,284"
double shownDistance(float metres, const ScreenStyle& st);
const char* unit(const ScreenStyle& st);  // "MI" or "KM"
// Text from the app or a network name, for the pixel fonts: capitals, one ? for each character
// outside ASCII, at most maxChars of them.
void shownText(const char* in, char* out, size_t maxChars);
// Cuts text in the small font down to `room` pixels, ending it with ".." when something was cut.
void fitText(char* text, size_t cap, int room);

void drawScene(Canvas& c, const LunaSprite& scene, uint32_t t, Next& next);
// Centred, feet on the grass, t ms into its clip.
void drawPet(Canvas& c, const LunaSprite& sp, uint32_t t, Next& next);
// The status line's battery (pink at lowPct and under) and clock.
void battery(Canvas& c, const Theme& th, int pct, bool charging, int lowPct = 20, int minFill = 0);
void clockLine(Canvas& c, const Theme& th, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
// Text with a one-pixel outline all round, so it reads on any scene.
int outlinedText(Canvas& c, int x, int y, const char* str, uint16_t color, uint16_t ink);
// A line on the dog's ground, centred, with a play arrow after it when `arrow`.
void groundLine(Canvas& c, const char* str, uint16_t color, bool arrow);
// The cat's ground line: cream in an ink outline.
int groundText(Canvas& c, const Theme& th, int x, const char* str, uint16_t color);
// A key value row, as on INFO.
void row(Canvas& c, const Theme& th, int i, int top, const char* key, const char* value, uint16_t color);
void row(Canvas& c, const Theme& th, int i, int top, const char* key, const char* value);

struct BarKey {
  Key key;
  const Icon& icon;
  const char* label;
  uint16_t color;
};
// The touch bar: the keys, each kw wide from the left (the whole width shared out when kw is 0),
// the tapped one flashing.
void bar(Canvas& c, const Theme& th, const ScreenState& s, const BarKey* keys, int n, uint32_t t, Next& next, int kw = 0);
// The home screen's bar: MENU, CARE, INFO.
void homeBar(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next);
// BOOT and PWR held: the bars along the top of the touch bar and PWR's prompt.
void holdFeedback(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next);
// The buttons on the egg's left edge, BOOT above PWR, as the screen rows level with them: from
// case/board.scad, where the 280 rows span 32.63 mm from 16.56 mm above the board's middle, BOOT
// is 0.63 mm above it and PWR 8.18 mm below. PWR's tag sits a little higher, on the touch bar's top
// edge, clear of the STATS icon under it.
constexpr int kBootRow = 137, kPwrRow = 212, kPwrTagRow = kPwrRow - 5;
// A tag against the left edge, centred on a row: a triangle pointing out at the button and a word.
void buttonTag(Canvas& c, const Theme& th, int row, const char* word, uint16_t border);

// SHAKE! beside an egg tipping one way then the other, in a bar's right two thirds (FEED, and an
// unhatched egg). `lined` draws the unhatched egg's own, white with its blue zigzag; else it is the
// plain egg in the theme's text colour.
void shakeHint(Canvas& c, const Theme& th, uint32_t t, Next& next, bool lined);

// The screens drawn in other files.
// care_screens.cpp: MENU and its pages (Screen::Menu), CARE and its actions (Screen::Care).
void localizationBar(Canvas& c, const Theme& th, const ScreenState& s, bool fromMenu, uint32_t t, Next& next);
void drawMenu(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
void drawCare(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
// A reminder ringing (Screen::Ring), and the bubble over the pet on the home screen while one waits.
void drawRing(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
void speech(Canvas& c, const Theme& th, int x, int y, int w, int h, int tailX, int dir);
void careBubble(Canvas& c, const Theme& th, uint8_t careDue, uint32_t t, Next& next, int top = 32);
// game_screens.cpp: fetch and play (Screen::Game), a found item (Screen::Find), TREASURES, a game's TOYS.
void drawGame(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
void drawFind(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
void drawTreasures(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
// A cat's toy in a box 40 pixels square, its top-left at (x, y), gold with its sparkle and shine: the
// home screen's, as his game's +N shows what it used.
void drawGainToy(Canvas& c, const ScreenStyle& st, const Toy& toy, int x, int y, uint32_t t, Next& next);
void drawToys(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
// setup_screens.cpp: hatching's pages, and HEIGHT, DATE and TIME (Screen::Setup).
void drawSetup(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next);
// The unhatched egg, 6 screen pixels to its own, its bottom at row `bottom`, cracked `cracked`
// percent of the way (screens.cpp).
void eggShell(Canvas& c, int bottom, int tilt, int cracked);

}  // namespace kit
}  // namespace luna
