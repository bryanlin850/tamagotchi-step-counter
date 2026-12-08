#include "game_screens.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "../art/item_cat.h"
#include "../art/item_cat_gold.h"
#include "../art/item_dog.h"
#include "../art/pet_cat_anchors.h"

namespace luna {

// ---------------------------------------------------------------- what is on the screen

bool ScreenModel::showGame(const GameView& v, uint32_t nowMs) {
  show(Screen::Game, nowMs);
  s_.game = v;
  return true;
}

bool ScreenModel::showFind(const FindView& v, uint32_t nowMs) {
  show(Screen::Find, nowMs);
  s_.sinceMs = nowMs;  // each find's reveal starts over, the next of several too
  s_.find = v;
  return true;
}

bool ScreenModel::showTreasures(const TreasuresView& v, uint32_t nowMs) {
  show(Screen::Treasures, nowMs);
  s_.treasures = v;
  return true;
}

bool ScreenModel::showToys(const ToysView& v, uint32_t nowMs) {
  show(Screen::Toys, nowMs);
  s_.toys = v;
  return true;
}

// ---------------------------------------------------------------- the pets' clips

namespace {

// The dog's are stand-ins until her clips are in: her sitting clip faces us, her walk faces right.
// Mouths measured on their first frames.
constexpr PetClip kDogClips[] = {
    {kit::Art::PetDog, 100, false, 64, 50},         // Ready: sitting, wagging
    {kit::Art::PetDogWalk, 200, true, 86, 47},      // Run: the walk, twice as fast
    {kit::Art::PetDogWalk, 60, true, 86, 47},       // Pickup
    {kit::Art::PetDogWalk, 140, true, 86, 47},      // Carry
    {kit::Art::PetDogHappy, 100, false, 62, 46},    // Drop: her happy hops
    {kit::Art::PetDog, 100, false, 64, 50},         // Watch
    {kit::Art::PetDogWalk, 40, true, 86, 47},       // Stalk: the walk, slow
    {kit::Art::PetDogHappy, 140, false, 62, 46},    // Pounce
    {kit::Art::PetDogHappy, 140, false, 62, 46},    // Swipe: a snap
    {kit::Art::PetDogPetting, 100, false, 62, 50},  // Hold
};
// Waymond's own, as drawn (the game's timings are theirs, game.h). Where he holds the ball was
// measured frame by frame (pet_cat_anchors.h); the mouths here are for the rest.
#define HELD(a) a, static_cast<uint8_t>(sizeof(a) / sizeof(a[0]))
constexpr PetClip kCatClips[] = {
    {kit::Art::PetCatStalk, 100, true, 88, 61},                              // Ready: crouched for the throw
    {kit::Art::PetCatRun, 100, true, 90, 53},                                // Run
    {kit::Art::PetCatPounce, 100, true, 73, 100, HELD(pet_cat_pounce_held)},  // Pickup: under his paws
    {kit::Art::PetCatCarry, 100, true, 90, 53, HELD(pet_cat_carry_held)},     // Carry: in his mouth
    {kit::Art::PetCatDrop, 100, false, 55, 56, HELD(pet_cat_drop_held)},      // Drop: facing us
    {kit::Art::PetCat, 100, false, 50, 45},                                  // Watch: sitting
    {kit::Art::PetCatStalk, 100, true, 88, 61},                              // Stalk
    {kit::Art::PetCatPounce, 100, true, 73, 100},                            // Pounce
    {kit::Art::PetCatSwipe, 100, true, 99, 36},                              // Swipe: his paw's reach
    // Hold: on his back, the toy between his front paws and his kicking feet. Drawn facing left.
    {kit::Art::PetCatBunnyKick, 100, true, 38, 55, nullptr, 0, true},
};
static_assert(sizeof(kDogClips) / sizeof(kDogClips[0]) == static_cast<size_t>(PetMove::Hold) + 1, "a clip a move");
static_assert(sizeof(kCatClips) / sizeof(kCatClips[0]) == static_cast<size_t>(PetMove::Hold) + 1, "a clip a move");

// The reveal's: the find clip, then the present clip with the item in its mouth. The dog's are
// stand-ins (sitting, the item at her mouth); Waymond digs, then holds it up and puts it down.
constexpr PetClip kDogFind = {kit::Art::PetDog, 100, false, 64, 50};
constexpr PetClip kCatFind = {kit::Art::PetCatFind, 100, false, 50, 45};
constexpr PetClip kCatPresent = {kit::Art::PetCatPresent, 100, false, 55, 47, HELD(pet_cat_present_held)};
constexpr PetClip kCatSitting = {kit::Art::PetCat, 100, false, 50, 45};
#undef HELD
constexpr uint8_t kNothingHeld = 255;

}  // namespace

const PetClip& petClip(Pet pet, PetMove move) {
  size_t i = static_cast<size_t>(move);
  if (i > static_cast<size_t>(PetMove::Hold)) i = 0;
  return pet == Pet::Cat ? kCatClips[i] : kDogClips[i];
}

// ---------------------------------------------------------------- drawing

namespace kit {
namespace {

// The colours of the pets' own screens (screens.cpp's Theme) these screens use, and the field's.
struct Look {
  uint16_t text, dim, faint, panel, face, sky, hi, pink;
  uint16_t skyTop, tree, treeDark, grassA, grassB, tuft, shadow, ink;
  uint16_t ball, ballDark, ballLine;  // the dog's tennis ball; the cat's jingle ball
  uint16_t toy, toyDark, string;      // the dog's squeaky toy; the cat's feather
  uint16_t moon;
};
constexpr Look kDogLook{rgb565(0xf8f0d8), rgb565(0x8890c8), rgb565(0x2c3466), rgb565(0x0c1026), rgb565(0x1a2150),
                        rgb565(0x141a40), rgb565(0xf8dc88), rgb565(0xf86c90), rgb565(0x0c1026), rgb565(0x10302c),
                        rgb565(0x0a2420), rgb565(0x285c44), rgb565(0x23523c), rgb565(0x3c7c5c), rgb565(0x183828),
                        rgb565(0x080c18), rgb565(0xd8e850), rgb565(0x98ac30), rgb565(0xf8f8f0), rgb565(0xf86c90),
                        rgb565(0xb03860), rgb565(0xf8f0d8), rgb565(0xf8dc88)};
constexpr Look kCatLook{rgb565(0x181830), rgb565(0x305078), rgb565(0x6098c8), rgb565(0xa0d4f0), rgb565(0xf8f0c8),
                        rgb565(0xc0e4f8), rgb565(0xa84000), rgb565(0xb82858), rgb565(0xa8d8f4), rgb565(0x3c8c4c),
                        rgb565(0x2c703c), rgb565(0x84cc5c), rgb565(0x78c050), rgb565(0x5aa840), rgb565(0x5a9c40),
                        rgb565(0x181830), rgb565(0xf078a8), rgb565(0xc04878), rgb565(0xf8d048), rgb565(0xb070e0),
                        rgb565(0x7040a8), rgb565(0x181830), rgb565(0xf8d048)};

const Look& lookFor(Pet p) { return p == Pet::Cat ? kCatLook : kDogLook; }

// A sprite frame stretched to w x h with its top-left at (x, y), mirrored if asked, clipped to the
// frame. Each screen pixel takes the stored pixel under it, so an exact multiple stays crisp.
void spriteScaled(Canvas& c, const LunaSprite& s, uint16_t frame, int x, int y, int w, int h, bool mirror) {
  if (w <= 0 || h <= 0 || frame >= s.frame_count || s.stored_w > LUNA_SPRITE_MAX_STORED_W) return;
  uint8_t line[LUNA_SPRITE_MAX_STORED_W];
  const uint8_t* p = s.data + s.frame_offset[frame];
  uint16_t* px = c.pixels();
  int dy = 0;
  for (int sy = 0; sy < s.stored_h; sy++) {
    for (int sx = 0; sx < s.stored_w;) {
      uint8_t ctl = *p++;
      int n = (ctl & 0x80) ? (ctl & 0x7F) + 2 : ctl + 1;
      if (n > s.stored_w - sx) return;  // bad data: a run never crosses a row
      if (ctl & 0x80) memset(line + sx, *p++, n);
      else {
        memcpy(line + sx, p, n);
        p += n;
      }
      sx += n;
    }
    int yEnd = (sy + 1) * h / s.stored_h;
    for (; dy < yEnd; dy++) {
      int Y = y + dy;
      if (Y < 0 || Y >= H) continue;
      int x0 = std::max(0, -x), x1 = std::min(w, W - x);
      for (int dx = x0; dx < x1; dx++) {
        int sx = dx * s.stored_w / w;
        uint8_t v = line[mirror ? s.stored_w - 1 - sx : sx];
        if (v != s.key) px[Y * W + x + dx] = s.palette[v];
      }
    }
  }
}

uint16_t frameOf(const LunaSprite& s, uint32_t t) {
  if (s.frame_count < 2 || s.loop_ms == 0) return 0;
  uint32_t at = t % s.loop_ms;
  for (uint16_t i = 0; i < s.frame_count; i++) {
    if (at < s.frame_ms[i]) return i;
    at -= s.frame_ms[i];
  }
  return s.frame_count - 1;
}

const LunaSprite& items(Pet p, bool gold = false) { return p == Pet::Cat ? gold ? item_cat_gold : item_cat : item_dog; }

// A treasure as a game's toy, at the near edge of the field: 2x, so it reads as well as the ball.
constexpr int kToyItemPx = 32;

// An item `size` pixels square, centred on (cx, cy): a treasure in a game, sized for its distance.
void drawItemAt(Canvas& c, Pet pet, int item, int cx, int cy, int size, bool gold = false) {
  const LunaSprite& s = items(pet, gold);
  if (item < 0 || item >= s.frame_count || size <= 0) return;
  spriteScaled(c, s, static_cast<uint16_t>(item), cx - size / 2, cy - size / 2, size, size, false);
}

// An item, its top-left at (x, y), each of its pixels `scale` screen pixels.
void drawItem(Canvas& c, Pet pet, int item, int x, int y, int scale, bool gold = false) {
  const LunaSprite& s = items(pet, gold);
  if (item < 0 || item >= s.frame_count) return;
  spriteScaled(c, s, static_cast<uint16_t>(item), x, y, s.width * scale, s.height * scale, false);
}

void disc(Canvas& c, int cx, int cy, int r, uint16_t color) {
  for (int dy = -r; dy <= r; dy++) {
    int half = static_cast<int>(sqrtf(static_cast<float>(r * r - dy * dy)) + 0.35f);
    c.rect(cx - half, cy + dy, 2 * half + 1, 1, color);
  }
}

void ellipse(Canvas& c, int cx, int cy, int rx, int ry, uint16_t color) {
  if (rx <= 0 || ry <= 0) return;
  for (int dy = -ry; dy <= ry; dy++) {
    float f = 1.0f - static_cast<float>(dy * dy) / static_cast<float>(ry * ry);
    int half = static_cast<int>(rx * sqrtf(std::max(f, 0.0f)) + 0.5f);
    c.rect(cx - half, cy + dy, 2 * half + 1, 1, color);
  }
}

// A disc on a grid of `cell` pixels, like the scenes' chunky art: a cell is drawn when its middle is in.
void chunkyDisc(Canvas& c, int cx, int cy, int r, int cell, uint16_t color) {
  for (int y = cy - r; y <= cy + r; y += cell)
    for (int x = cx - r; x <= cx + r; x += cell) {
      int mx = x + cell / 2 - cx, my = y + cell / 2 - cy;
      if (mx * mx + my * my <= r * r) c.rect(x, y, cell, cell, color);
    }
}

// Text with an outline all round, for the field and the scene.
int inkText(Canvas& c, const LunaFont& f, int size, int x, int y, const char* str, uint16_t color, uint16_t ink,
            Align align = Align::Left) {
  static constexpr int8_t kAround[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
  for (const auto& d : kAround) c.text(f, size, x + d[0] * size / 2 + d[0], y + d[1], str, ink, align);
  return c.text(f, size, x, y, str, color, align);
}

const char* const kStarRows[] = {"...#...", "...#...", ".#.#.#.", "..###..", "#######", "..###..", ".#.#.#.", "...#...",
                                 "...#..."};
const Icon kStarIcon = makeIcon(kStarRows);
// TREASURES' and TOYS' page arrows, as the reminder pages' (care_screens.cpp).
const char* const kPrevPageRows[] = {"....#", "...##", "..###", ".####", "#####", ".####", "..###", "...##", "....#"};
const char* const kNextPageRows[] = {"#....", "##...", "###..", "####.", "#####", "####.", "###..", "##...", "#...."};
const Icon kPrevPageIcon = makeIcon(kPrevPageRows), kNextPageIcon = makeIcon(kNextPageRows);

// The arrows to a page's neighbours either side of its title, with more than one page; lit while tapped.
void pageArrows(Canvas& c, const Look& lk, const ScreenState& s, int pages, uint32_t t, Next& next,
                int top = kTreasureTop) {
  if (pages < 2) return;
  const Key keys[] = {Key::PrevPage, Key::NextPage};
  for (int i = 0; i < 2; i++) {
    const int x = i == 0 ? 0 : W - kPageArrowW;
    if (s.pressed == keys[i] && before(t, s.pressedUntilMs)) {
      c.roundRect(x + 4, 6, kPageArrowW - 8, top - 12, 6, lk.face);
      next.at(t, s.pressedUntilMs);
    }
    const Icon& icon = i == 0 ? kPrevPageIcon : kNextPageIcon;
    c.icon(icon, x + kPageArrowW / 2 - icon.w, top / 2 - icon.h, lk.text, 2);
  }
}

// Where a TREASURES or TOYS page puts its place `place` (0 to kTreasuresPerPage - 1): its count, if
// any, goes under it.
void placeAt(int place, int& x, int& y) {
  x = kTreasureLeft + (place % kTreasureCols) * (kTreasureCell + kTreasureGap);
  y = kTreasureTop + (place / kTreasureCols) * kTreasureRowPitch;
}

// ---------------------------------------------------------------- the field

// Stars and tufts at fixed spots, so the field holds still.
// Clear of the count's line (x 10-150, y 19-31), where one would show between letters.
constexpr uint8_t kStars[][2] = {{14, 41}, {52, 45}, {88, 39}, {122, 46}, {104, 6}, {150, 10}, {170, 32}, {226, 44}, {40, 8}};
constexpr int16_t kTufts[][2] = {{30, 84}, {200, 90}, {80, 104}, {168, 118}, {20, 138}, {214, 150},
                                 {104, 160}, {48, 190}, {186, 204}, {226, 234}, {14, 228}, {136, 276}};

// The cat's sun, as on his home screen (art/scene/make_cat_scenes.py's sun, held on its first
// frame): a square sun, hotter at the top left, darker along its bottom left, with rays.
const char* const kSunRows[] = {
    "........r........", "........r........", "........r........", "...r....s....r...", "....rsssssssr....",
    "....esshsssss....", "....eshhhssss....", "....ehhhhhsss....", "rrresshhhsssssrrr", "....esshsssss....",
    "....essssssss....", "....eesssssss....", "....reeeseeer....", "...r....e....r...", "........r........",
    "........r........", "........r........"};

// The sun at `cell` pixels a pixel, its middle at (cx, cy).
void drawSun(Canvas& c, int cx, int cy, int cell) {
  const int n = static_cast<int>(sizeof(kSunRows) / sizeof(kSunRows[0]));
  for (int y = 0; y < n; y++)
    for (int x = 0; kSunRows[y][x]; x++) {
      uint16_t color;
      switch (kSunRows[y][x]) {
        case 'r': color = rgb565(0xf8e070); break;
        case 's': color = rgb565(0xf8d840); break;
        case 'e': color = rgb565(0xf0a028); break;
        case 'h': color = rgb565(0xf8f0a0); break;
        default: continue;
      }
      c.rect(cx + (x - n / 2) * cell - cell / 2, cy + (y - n / 2) * cell - cell / 2, cell, cell, color);
    }
}

void drawField(Canvas& c, const Look& lk, bool cat) {
  const int horizon = Game::kHorizonY;
  c.rect(0, 0, W, horizon, lk.sky);
  c.rect(0, 0, W, 20, lk.skyTop);
  if (cat) {
    drawSun(c, 204, 23, 2);
    c.roundRect(24, 18, 44, 10, 5, rgb565(0xf8f8f0));
    c.roundRect(34, 12, 22, 10, 5, rgb565(0xf8f8f0));
    c.roundRect(116, 30, 36, 8, 4, rgb565(0xf8f8f0));
  } else {
    for (const auto& s : kStars) c.rect(s[0], s[1], 2, 2, (s[0] + s[1]) % 3 ? lk.dim : lk.text);
    chunkyDisc(c, 200, 22, 12, 2, lk.moon);
    chunkyDisc(c, 206, 18, 11, 2, lk.sky);  // a crescent
  }
  // The tree line along the far edge of the field.
  static constexpr uint8_t kTrees[][2] = {{8, 10}, {26, 13}, {46, 9}, {64, 12}, {86, 14}, {108, 10}, {126, 12},
                                         {148, 15}, {170, 10}, {190, 13}, {212, 11}, {232, 12}};
  for (const auto& t : kTrees) chunkyDisc(c, t[0], horizon - 4, t[1], 4, lk.treeDark);
  for (const auto& t : kTrees) chunkyDisc(c, t[0] + 2, horizon - 2, t[1] - 4, 4, lk.tree);
  c.rect(0, horizon - 4, W, 4, lk.treeDark);
  // Mown stripes, wider the nearer they are.
  const int bands = 9;
  int top = horizon;
  for (int k = 1; k <= bands; k++) {
    float f = static_cast<float>(k) / bands;
    int bottom = horizon + static_cast<int>((H - horizon) * powf(f, 1.6f) + 0.5f);
    c.rect(0, top, W, bottom - top, k % 2 ? lk.grassA : lk.grassB);
    top = bottom;
  }
  for (const auto& t : kTufts) {
    int s = std::max(1, static_cast<int>(Game::scaleAt(t[1])) * 3 / Game::kHomeScale);
    c.rect(t[0], t[1] - 3 * s, s, 3 * s, lk.tuft);
    c.rect(t[0] - 2 * s, t[1] - 2 * s, s, 2 * s, lk.tuft);
    c.rect(t[0] + 2 * s, t[1] - 2 * s, s, 2 * s, lk.tuft);
  }
}

// ---------------------------------------------------------------- the pet, the ball, the toy

struct Drawn {
  int x, y, w, h;  // the clip's box on the screen
  bool mirror;
  const PetClip* clip;
  uint16_t frame;
};

Drawn drawPetAt(Canvas& c, Pet pet, const PetClip& clip, int feetX, int feetY, uint16_t scale, bool faceLeft,
                uint32_t sinceMs, uint32_t t) {
  Drawn d;
  d.mirror = clip.sideOn && faceLeft != clip.drawnFacingLeft;
  // Mirrored, a hatched cat whose sides differ is drawn from its other side (cat_pack.h).
  const LunaSprite& sp = artFacing(clip.art, d.mirror);
  d.w = sp.width * scale / 256;
  d.h = sp.height * scale / 256;
  d.x = feetX - d.w / 2;
  d.y = feetY - d.h;
  d.clip = &clip;
  uint32_t into = static_cast<uint32_t>((static_cast<uint64_t>(t - sinceMs) * clip.speedPct) / 100);
  d.frame = frameOf(sp, into);
  spriteScaled(c, sp, d.frame, d.x, d.y, d.w, d.h, d.mirror);
  (void)pet;
  return d;
}

// Where the drawn clip holds things: its frame's measured spot, else its mouth.
void mouthOf(const Drawn& d, int& x, int& y) {
  const PetClip& clip = *d.clip;
  if (clip.held && d.frame < clip.heldFrames && clip.held[d.frame][0] != kNothingHeld) {
    const LunaSprite& sp = art(clip.art);
    int hx = clip.held[d.frame][0];
    if (d.mirror) hx = sp.width - 1 - hx;
    x = d.x + hx * d.w / sp.width;
    y = d.y + clip.held[d.frame][1] * d.h / sp.height;
    return;
  }
  int mx = clip.mouthX;
  if (d.mirror) mx = 100 - mx;
  x = d.x + d.w * mx / 100;
  y = d.y + d.h * clip.mouthY / 100;
}

void drawBall(Canvas& c, const Look& lk, bool cat, int x, int y, uint16_t scale) {
  int r = std::max(2, 7 * scale / 256);
  disc(c, x, y, r + 1, lk.ink);
  disc(c, x, y, r, lk.ball);
  if (r >= 4) {
    disc(c, x + r / 3, y + r / 3, r / 2, lk.ballDark);  // its shaded side
    disc(c, x, y, r - 2, lk.ball);
    if (cat) {
      c.rect(x - r + 1, y, 2 * r - 1, 1, lk.ballLine);  // the jingle ball's slot
    } else {
      for (int dy = -r + 2; dy <= r - 2; dy++) {  // the tennis ball's seam
        int sx = (dy * dy) / (r + 1);
        c.rect(x - r / 2 + sx - 1, y + dy, 1, 1, lk.ballLine);
      }
    }
  }
  c.rect(x - r / 2, y - r / 2, std::max(1, r / 3), std::max(1, r / 3), rgb565(0xffffff));
}

// The cat's feather on its string, hanging from the bead at the top: lighter on the left, a notch
// halfway down, the quill white.
const char* const kFeatherRows[] = {"....k....", "...kyk...", "...kyk...", "....k....", "...kwk...", "..kvwVk..",
                                    ".kvvwVVk.", ".kvvwVVk.", "kvvvwVVVk", "kvvvwVVVk", ".kvvwVVk.", "kvvvwVVVk",
                                    "kvvvwVVVk", ".kvvwVVk.", ".kvvwVVk.", "..kvwVk..", "...kwk...", "....k...."};
constexpr int kFeatherW = 9, kFeatherH = 18;

// The toy around (x, y), and where its string ties on. Lying on the grass, the feather is turned on
// its side, bead to the left. Small (the TOYS button's) is half the size.
void drawToy(Canvas& c, const Look& lk, bool cat, int x, int y, bool lying, int& tieX, int& tieY, bool small = false) {
  tieX = x;
  tieY = y;
  if (cat) {
    const int sz = small ? 1 : 2;
    const int w = (lying ? kFeatherH : kFeatherW) * sz, h = (lying ? kFeatherW : kFeatherH) * sz;
    const int left = x - w / 2, top = y - h / 2;
    for (int r = 0; r < kFeatherH; r++) {
      for (int col = 0; col < kFeatherW; col++) {
        char ch = kFeatherRows[r][col];
        uint16_t color;
        switch (ch) {
          case 'k': color = lk.ink; break;
          case 'y': color = rgb565(0xf8d048); break;
          case 'w': color = rgb565(0xfaf4ff); break;
          case 'v': color = rgb565(0xc890f0); break;
          case 'V': color = rgb565(0x9058d0); break;
          default: continue;
        }
        int px = lying ? r : col, py = lying ? col : r;
        c.rect(left + px * sz, top + py * sz, sz, sz, color);
      }
    }
    if (lying) tieX = left + 2 * sz;
    else tieY = top + 2 * sz;
  } else if (small) {
    for (int sx : {-4, 4})
      for (int sy : {-2, 2}) disc(c, x + sx, y + sy, 3, lk.ink);
    c.rect(x - 5, y - 2, 10, 5, lk.ink);
    for (int sx : {-4, 4})
      for (int sy : {-2, 2}) disc(c, x + sx, y + sy, 2, lk.toy);
    c.rect(x - 5, y - 1, 10, 3, lk.toy);
  } else {  // a squeaky toy bone
    disc(c, x - 8, y - 3, 5, lk.ink);
    disc(c, x - 8, y + 3, 5, lk.ink);
    disc(c, x + 8, y - 3, 5, lk.ink);
    disc(c, x + 8, y + 3, 5, lk.ink);
    c.rect(x - 9, y - 4, 18, 9, lk.ink);
    disc(c, x - 8, y - 3, 4, lk.toy);
    disc(c, x - 8, y + 3, 4, lk.toy);
    disc(c, x + 8, y - 3, 4, lk.toy);
    disc(c, x + 8, y + 3, 4, lk.toy);
    c.rect(x - 9, y - 3, 18, 7, lk.toy);
    c.rect(x - 6, y + 2, 12, 2, lk.toyDark);
    c.rect(x - 9, y - 6, 2, 2, rgb565(0xffffff));
  }
}

// A thin line, for the toy's string.
void line(Canvas& c, int x0, int y0, int x1, int y1, uint16_t color) {
  int n = std::max(abs(x1 - x0), abs(y1 - y0));
  for (int i = 0; i <= n; i++) {
    int x = n ? x0 + (x1 - x0) * i / n : x0, y = n ? y0 + (y1 - y0) * i / n : y0;
    c.rect(x, y, 1, 1, color);
  }
}

// A pill along the bottom, at x, with its outline: filled lit while pressed.
void pill(Canvas& c, const Look& lk, int x, bool pressed) {
  c.roundRect(x, kGamePillTop, kGamePillW, kGamePillH, 8, lk.ink);
  c.roundRect(x + 1, kGamePillTop + 1, kGamePillW - 2, kGamePillH - 2, 7, pressed ? lk.face : lk.panel);
}

void backPill(Canvas& c, const Look& lk, bool pressed) {
  const int x = kGamePillX, y = kGamePillTop;
  pill(c, lk, x, pressed);
  c.icon(kBackIcon, x + 8, y + 4, lk.text, 2);
  c.text(kSmall, 2, x + 26, y + 22, "BACK", lk.text);
}

// The game's toy as a picture about `px` across, centred on (cx, cy): the treasure picked, or the
// game's own (the ball; the squeaky bone, or the feather on its side).
void toyPicture(Canvas& c, const Look& lk, Pet pet, GameKind kind, int toy, int cx, int cy, int px) {
  if (toy >= 0) {
    drawItemAt(c, pet, toy, cx, cy, px);
    return;
  }
  const bool cat = pet == Pet::Cat;
  if (kind == GameKind::Fetch) {
    drawBall(c, lk, cat, cx, cy, static_cast<uint16_t>((px / 2 - 2) * 256 / 7));
  } else {
    int tieX, tieY;
    drawToy(c, lk, cat, cx, cy, true, tieX, tieY, px < 24);
  }
}

// ---------------------------------------------------------------- a cat's toys (toys.h)

// A gold toy's shine: a white streak across it, at the first mock's speed, twice as often (Bryan, 26
// November 2026): kShineSteps steps kShineStepMs apart, every kShineEveryMs. -1 between sweeps.
constexpr uint32_t kShineEveryMs = 1200, kShineStepMs = 90;
constexpr int kShineSteps = 4;
int shineStep(uint32_t t, Next& next) {
  const uint32_t at = t % kShineEveryMs;
  if (at < kShineSteps * kShineStepMs) {
    next.in(kShineStepMs - at % kShineStepMs);
    return static_cast<int>(at / kShineStepMs);
  }
  next.in(kShineEveryMs - at);
  return -1;
}

// Halfway to white, or to `toward`.
uint16_t blend(uint16_t a, uint16_t b) {
  const int r = ((a >> 11 & 0x1f) + (b >> 11 & 0x1f)) / 2, g = ((a >> 5 & 0x3f) + (b >> 5 & 0x3f)) / 2,
            bl = ((a & 0x1f) + (b & 0x1f)) / 2;
  return static_cast<uint16_t>(r << 11 | g << 5 | bl);
}

// The streak over the sprite's own pixels at `step`: the diagonals x + y (in the item's pixels) in
// a band that crosses it from the top left.
void shine(Canvas& c, const LunaSprite& s, uint16_t frame, int x, int y, int scale, int step) {
  if (step < 0 || frame >= s.frame_count || s.stored_w > LUNA_SPRITE_MAX_STORED_W) return;
  const int mid = 3 + step * (s.stored_w + s.stored_h - 4) / kShineSteps;
  uint8_t line[LUNA_SPRITE_MAX_STORED_W];
  const uint8_t* p = s.data + s.frame_offset[frame];
  uint16_t* px = c.pixels();
  const uint16_t white = rgb565(0xffffff);
  for (int sy = 0; sy < s.stored_h; sy++) {
    for (int sx = 0; sx < s.stored_w;) {
      uint8_t ctl = *p++;
      int n = (ctl & 0x80) ? (ctl & 0x7F) + 2 : ctl + 1;
      if (n > s.stored_w - sx) return;
      if (ctl & 0x80) memset(line + sx, *p++, n);
      else {
        memcpy(line + sx, p, n);
        p += n;
      }
      sx += n;
    }
    for (int sx = 0; sx < s.stored_w; sx++) {
      const int d = sx + sy - mid;
      if (d < -2 || d > 1 || line[sx] == s.key) continue;
      for (int dy = 0; dy < scale; dy++)
        for (int dx = 0; dx < scale; dx++) {
          const int X = x + sx * scale + dx, Y = y + sy * scale + dy;
          if (X >= 0 && X < W && Y >= 0 && Y < H) px[Y * W + X] = blend(px[Y * W + X], white);
        }
    }
  }
}

// Each pixel of a box halfway to `color`: a toy used up, greyed.
void fade(Canvas& c, int x, int y, int w, int h, uint16_t color) {
  uint16_t* px = c.pixels();
  for (int Y = std::max(0, y); Y < std::min(H, y + h); Y++)
    for (int X = std::max(0, x); X < std::min(W, x + w); X++) px[Y * W + X] = blend(px[Y * W + X], color);
}

// A toy 32 pixels square, its top-left at (x, y): his own, a treasure, or its gold version with its
// shine.
void toyArt(Canvas& c, const Look& lk, Pet pet, GameKind kind, const Toy& toy, int x, int y, uint32_t t, Next& next,
            int scale = 2) {
  if (toy.own()) {
    toyPicture(c, lk, pet, kind, kNoToy, x + 8 * scale, y + 8 * scale, 16 * scale);
    return;
  }
  drawItem(c, pet, toy.item, x, y, scale, toy.gold);
  if (toy.gold) shine(c, item_cat_gold, static_cast<uint16_t>(toy.item), x, y, scale, shineStep(t, next));
}

const char* const kInfinityRows[] = {".##...##.", "#..#.#..#", "#...#...#", "#..#.#..#", ".##...##."};
const Icon kInfinityIcon = makeIcon(kInfinityRows);
const char* const kSmallHeartRows[] = {".##.##.", "#######", "#######", ".#####.", "..###..", "...#..."};
const Icon kSmallHeartIcon = makeIcon(kSmallHeartRows);
constexpr uint16_t kGold = rgb565(0xf0c030), kGoldDark = rgb565(0xb88018), kHeartPink = rgb565(0xe84070);

// What a toy gives, in its tile's top-right corner: "+1" and a heart, gold for a gold toy's.
void heartBadge(Canvas& c, const Look& lk, int right, int top, uint8_t hearts, bool gold) {
  char text[8];
  snprintf(text, sizeof(text), "+%u", hearts);
  const int tw = Canvas::measure(kSmall, 2, text), w = 4 + tw + 3 + kSmallHeartIcon.w + 4, h = 15;
  const int x = right - w;
  c.roundRect(x, top, w, h, 4, lk.ink);
  c.roundRect(x + 1, top + 1, w - 2, h - 2, 3, gold && hearts ? kGold : rgb565(0xffffff));
  c.text(kSmall, 2, x + 4, top + h - 3, text, hearts ? lk.ink : lk.dim);
  c.icon(kSmallHeartIcon, x + 4 + tw + 3, top + 4, hearts ? kHeartPink : lk.faint, 1);
}

// TOYS, across the bottom from BACK, with the toy in use.
void toysPill(Canvas& c, const Look& lk, Pet pet, const GameView& v, bool pressed) {
  const int x = W - kGamePillX - kGamePillW, y = kGamePillTop;
  pill(c, lk, x, pressed);
  toyPicture(c, lk, pet, v.kind, v.toy, x + 15, y + kGamePillH / 2, 16);
  c.text(kSmall, 2, x + 27, y + 22, "TOYS", lk.text);
}

}  // namespace

// ---------------------------------------------------------------- the game

void drawGame(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const GameView& v = s.game;
  const bool cat = st.pet == Pet::Cat;
  const Look& lk = lookFor(st.pet);
  drawField(c, lk, cat);

  const PetClip& clip = petClip(st.pet, v.move);
  const LunaSprite& sp = art(clip.art);
  const int petW = sp.width * v.petScale / 256;
  // Shadows on the grass first, then what is farther up the field before what is nearer.
  ellipse(c, v.petX, v.petY - 1, petW * 3 / 10, std::max(2, petW / 20), lk.shadow);
  // A treasure for the ball is drawn sitting on the grass, as the ball sinks into it.
  const int itemPx = std::max(6, kToyItemPx * v.ballScale / 256);
  if (v.kind == GameKind::Fetch && !v.ballHeld) {
    int r = v.toy >= 0 ? itemPx * 2 / 5 : std::max(2, 7 * v.ballScale / 256);
    ellipse(c, v.ballX, v.ballY + 1, r, std::max(1, r / 3), lk.shadow);
  }
  auto ball = [&]() {
    if (v.kind != GameKind::Fetch || v.ballHeld) return;
    if (v.toy >= 0) drawItemAt(c, st.pet, v.toy, v.ballX, v.ballY - v.ballZ - itemPx / 4, itemPx, v.toyGold);
    else drawBall(c, lk, cat, v.ballX, v.ballY - v.ballZ, v.ballScale);
  };
  // A ball in the air is drawn over the pet: hidden behind it, it would vanish for most of a throw.
  bool ballFirst = v.ballY < v.petY && v.ballZ <= 3;
  if (ballFirst) ball();
  Drawn d = drawPetAt(c, st.pet, clip, v.petX, v.petY - v.petZ, v.petScale, v.faceLeft, v.moveSinceMs, t);
  if (!ballFirst) ball();
  if (v.kind == GameKind::Fetch && v.ballHeld) {
    int mx, my;
    mouthOf(d, mx, my);
    const int scale = v.ballScale * v.petScale / Game::kHomeScale;
    if (v.toy >= 0) drawItemAt(c, st.pet, v.toy, mx, my, std::max(6, kToyItemPx * scale / 256), v.toyGold);
    else drawBall(c, lk, cat, mx, my, static_cast<uint16_t>(scale));
  }
  if (v.kind == GameKind::Play) {
    int tx = v.ballX, ty = v.ballY, tieX, tieY;
    if (v.ballHeld) mouthOf(d, tx, ty);
    if (v.toy >= 0) {  // a treasure hangs by its top
      drawItemAt(c, st.pet, v.toy, tx, ty, kToyItemPx, v.toyGold);
      tieX = tx;
      tieY = ty - kToyItemPx / 2 + 2;
    } else {
      // On the grass it lies on its side; the cat holds his across him, the dog hers by an end.
      drawToy(c, lk, cat, tx, ty, v.ballHeld ? cat : ty >= Game::kGroundY - 8, tieX, tieY);
    }
    if (v.string) line(c, v.fingerX, v.fingerY, tieX, tieY, lk.string);
  }

  // How many, the hint or the cheer, and BACK. A cat's counts to kMinCatches first, with a box for
  // each, filled as it comes: CATCHES 2/3.
  char count[24];
  const bool toGoal = v.goal && v.count < kMinCatches;
  if (toGoal) snprintf(count, sizeof(count), "%s %u/%d", v.kind == GameKind::Fetch ? "FETCHES" : "CATCHES", v.count, kMinCatches);
  else snprintf(count, sizeof(count), "%s %u", v.kind == GameKind::Fetch ? "FETCHES" : "CATCHES", v.count);
  // Outlined, light on dark, so it reads over the sky and the grass by night and by day.
  const uint16_t hud = cat ? rgb565(0xffffff) : lk.text, cheerInk = cat ? rgb565(0xf8d048) : lk.hi;
  const int countW = inkText(c, kSmall, 2, 10, 30, count, hud, lk.ink);  // low enough to clear the panel's rounded corner
  if (toGoal) {
    for (int i = 0; i < kMinCatches; i++) {
      const int bx = 10 + countW + 8 + i * 14;
      c.rect(bx, 20, 11, 11, lk.ink);
      c.rect(bx + 1, 21, 9, 9, i < v.count ? lk.pink : rgb565(0xffffff));
    }
  }
  bool cheer = v.cheerSinceMs && before(t, v.cheerSinceMs + Game::kCheerMs);
  if (cheer) {
    const char* word = v.kind == GameKind::Play ? "GOT IT!" : "GOOD ONE!";
    int bob = static_cast<int>((t - v.cheerSinceMs) / 60 % 2);
    inkText(c, kBig, 2, W / 2, 56 - bob, word, cheerInk, lk.ink, Align::Center);
  } else if (v.hint) {
    inkText(c, kSmall, 2, W / 2, 54, v.kind == GameKind::Fetch ? "SWIPE TO THROW" : "MOVE YOUR FINGER", hud, lk.ink,
            Align::Center);
  }
  backPill(c, lk, s.pressed == Key::Back && before(t, s.pressedUntilMs));
  if (v.toys) toysPill(c, lk, st.pet, v, s.pressed == Key::Toys && before(t, s.pressedUntilMs));
  next.in(40);  // the app sends the game on every pass; this is only a floor
}

// ---------------------------------------------------------------- a find

void drawFind(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const FindView& v = s.find;
  const bool cat = st.pet == Pet::Cat;
  const Look& lk = lookFor(st.pet);
  const Item& it = itemAt(st.pet, v.item);
  uint32_t into = t - s.sinceMs;
  const uint32_t findMs = findClipMs(st.pet);
  bool card = v.cardNow || into >= findCardMs(st.pet);
  if (!card) next.in(40);

  // The scene and the pet, finding it and holding it up. The cat's present clip follows his find
  // clip; under the card, he sits.
  const LunaSprite& scene = art(cat ? kit::Art::SceneCatIdle : kit::Art::SceneIdle);
  spriteScaled(c, scene, frameOf(scene, t), 0, 0, scene.width, scene.height, false);
  const bool presenting = cat && into >= findMs;
  const PetClip& clip = !cat ? kDogFind : card ? kCatSitting : presenting ? kCatPresent : kCatFind;
  Drawn d = drawPetAt(c, st.pet, clip, W / 2, 176, 256, false, presenting ? s.sinceMs + findMs : s.sinceMs, t);
  if (!card && into >= findHeldFromMs(st.pet)) {
    int mx, my;
    mouthOf(d, mx, my);
    drawItem(c, st.pet, v.item, mx - 16, my - 12, 2);
  }

  // The touch bar: what is happening, then what to do.
  c.rect(0, kBarTop, W, H - kBarTop, lk.panel);
  c.rect(0, kBarTop, W, 2, lk.faint);
  char line1[32], line2[32];
  if (!card) {
    snprintf(line1, sizeof(line1), "%s", into < findMs ? (cat ? "WHAT'S THAT?" : "SNIFF SNIFF...")
                                                         : (cat ? "LOOK WHAT I FOUND!" : "LOOK!"));
    if (v.goalPct) snprintf(line2, sizeof(line2), "%u%% OF STEP GOAL", v.goalPct);
    else snprintf(line2, sizeof(line2), "AFTER THE WALK");
  } else {
    int order[kMaxItems];  // as TREASURES counts them: never a retired item
    snprintf(line1, sizeof(line1), "%d OF %d FOUND", v.kinds, treasureOrder(st.pet, order));
    snprintf(line2, sizeof(line2), "%s", v.more ? "TAP FOR THE NEXT" : "TAP TO KEEP IT");
  }
  const LunaFont& f1 = Canvas::measure(kBig, 2, line1) <= W - 8 ? kBig : kSmall;  // LOOK WHAT I FOUND! is wide
  c.text(f1, 2, W / 2, 238, line1, card ? lk.text : lk.hi, Align::Center);
  c.text(kSmall, 2, W / 2, 264, line2, lk.dim, Align::Center);
  if (!card) return;

  // The card: a gold find's (pickGold) like the star's, gold and twinkling.
  const bool rare = it.rarity == Rarity::Rare || v.gold;
  c.roundRect(18, 22, W - 36, 170, 12, rare ? lk.hi : lk.ink);
  c.roundRect(21, 25, W - 42, 164, 10, lk.panel);
  c.roundRect(26, 30, W - 52, 154, 8, lk.face);
  disc(c, W / 2, 86, 42, lk.panel);
  if (rare) {  // twinkling
    uint32_t tw = t / 300 % 2;
    c.icon(kStarIcon, 46, 48 + 6 * tw, lk.hi, 2);
    c.icon(kStarIcon, 170, 100 - 6 * tw, lk.hi, 2);
    next.period(t, 300);
  }
  if (v.gold) toyArt(c, lk, st.pet, GameKind::Play, Toy{static_cast<int8_t>(v.item), true}, W / 2 - 32, 54, t, next, 4);
  else drawItem(c, st.pet, v.item, W / 2 - 32, 54, 4);
  int room = W - 60;
  char goldName[32];
  snprintf(goldName, sizeof(goldName), "GOLD %s!", it.label);
  const char* name = v.gold ? goldName : it.name;
  const LunaFont& f = Canvas::measure(kBig, 2, name) <= room ? kBig : kSmall;
  c.text(f, 2, W / 2, 152, name, v.gold ? kGoldDark : lk.text, Align::Center);
  if (v.isNew) {
    c.roundRect(W / 2 - 30, 160, 60, 18, 6, lk.pink);
    c.text(kSmall, 2, W / 2, 175, "NEW!", rgb565(0xffffff), Align::Center);
  } else {
    char have[24];
    snprintf(have, sizeof(have), "YOU HAVE %u", v.count);
    c.text(kSmall, 2, W / 2, 175, have, lk.dim, Align::Center);
  }
}

// ---------------------------------------------------------------- TREASURES

namespace {

// A treasure's trade card: 10 of it for a gold one, BACK and TRADE.
void tradeCard(Canvas& c, const Look& lk, const TreasuresView& v, uint32_t t, Next& next, const ScreenState& s) {
  const Item& it = itemAt(Pet::Cat, v.selected);
  c.fill(lk.sky);
  c.text(kSmall, 2, W / 2, 26, "TRADE", lk.dim, Align::Center);
  const int y = 44, cell = 64;
  const int lx = W / 2 - 18 - cell, rx = W / 2 + 18;
  c.roundRect(lx, y, cell, cell, 8, lk.faint);
  c.roundRect(lx + 2, y + 2, cell - 4, cell - 4, 7, lk.face);
  drawItem(c, Pet::Cat, v.selected, lx + 16, y + 16, 2);
  c.roundRect(rx, y, cell, cell, 8, kGoldDark);
  c.roundRect(rx + 2, y + 2, cell - 4, cell - 4, 7, rgb565(0xfff4c8));
  toyArt(c, lk, Pet::Cat, GameKind::Play, Toy{static_cast<int8_t>(v.selected), true}, rx + 16, y + 16, t, next);
  c.icon(kNextPageIcon, W / 2 - kNextPageIcon.w, y + cell / 2 - kNextPageIcon.h, lk.text, 2);
  char n[16];
  snprintf(n, sizeof(n), "x%d", kTradeCopies);
  c.text(kBig, 2, lx + cell / 2, y + cell + 22, n, lk.text, Align::Center);
  c.text(kBig, 2, rx + cell / 2, y + cell + 22, "x1", lk.text, Align::Center);
  char name[24];
  snprintf(name, sizeof(name), "GOLD %s", it.label);
  const LunaFont& f = Canvas::measure(kBig, 2, name) <= W - 16 ? kBig : kSmall;
  c.text(f, 2, W / 2, 158, name, lk.text, Align::Center);
  char line[32];
  snprintf(line, sizeof(line), "+%u HEARTS IN %s", kGoldHearts, it.use == Use::Fetch ? "FETCH" : "PLAY");
  c.text(kSmall, 2, W / 2, 176, line, lk.dim, Align::Center);
  snprintf(line, sizeof(line), "YOU HAVE %u %s", v.left[v.selected], it.label);
  c.text(kSmall, 2, W / 2, 192, line, lk.dim, Align::Center);

  // The bar: BACK, and TRADE in gold, or greyed with under 10 (a tap on it does nothing).
  const bool can = v.left[v.selected] >= kTradeCopies;
  c.rect(0, kBarTop, W, H - kBarTop, lk.panel);
  c.rect(0, kBarTop, W, 2, lk.faint);
  const bool back = s.pressed == Key::Back && before(t, s.pressedUntilMs);
  const bool trade = s.pressed == Key::Trade && before(t, s.pressedUntilMs);
  if (back) c.rect(0, kBarTop + 2, W / 2, H - kBarTop - 2, lk.face);
  c.icon(kBackIcon, W / 4 - kBackIcon.w, kBarTop + 18, lk.text);
  c.text(kSmall, 2, W / 4, 262, "BACK", lk.text, Align::Center);
  if (can) c.rect(W / 2, kBarTop + 2, W / 2, H - kBarTop - 2, trade ? kGoldDark : kGold);
  else c.rect(W / 2, kBarTop + 14, 1, 50, lk.faint);
  c.text(kBig, 2, W * 3 / 4, 252, "TRADE", can ? lk.ink : lk.faint, Align::Center);
  if (back || (trade && can)) next.at(t, s.pressedUntilMs);
}

// The toy's shape in one flat colour, 32 pixels square, its top-left at (x, y), on `bg`: a gold one
// not found yet, as a dex's shadow of one not caught.
void shadowItem(Canvas& c, Pet pet, int item, int x, int y, uint16_t bg, uint16_t color) {
  c.rect(x, y, kToyItemPx, kToyItemPx, bg);
  drawItem(c, pet, item, x, y, 2);
  uint16_t* px = c.pixels();
  for (int Y = std::max(0, y); Y < std::min(H, y + kToyItemPx); Y++)
    for (int X = std::max(0, x); X < std::min(W, x + kToyItemPx); X++)
      if (px[Y * W + X] != bg) px[Y * W + X] = color;
}

// A cat's TREASURES page (ui.h's pairs): each treasure, then its gold one, with what is left of each
// under it. The gold one he hasn't got is the toy's shadow; the star is only ever gold.
void catPairs(Canvas& c, const Look& lk, const TreasuresView& v, uint32_t t, Next& next) {
  int order[kMaxItems];
  const int items = treasuresShown(Pet::Cat, v, order);
  const int first = v.page * kGoldPairsPerPage, inset = (kGoldPairCell - kToyItemPx) / 2;
  char n[8];
  for (int place = 0; place < kGoldPairsPerPage && first + place < items; place++) {
    const int i = order[first + place];
    const int x = kGoldPairLeft + (place % kGoldPairCols) * kGoldPairPitchX, y = kGoldPairTop + (place / kGoldPairCols) * kGoldPairPitchY;
    const int countY = y + kGoldPairCell + 13;
    const bool have = treasureFound(Pet::Cat, v, i), onlyGold = itemAt(Pet::Cat, i).rarity == Rarity::Rare;
    if (i == v.selected) c.roundRect(x - 2, y - 2, kGoldPairW + 4, kGoldPairCell + 4, 8, lk.text);
    if (!onlyGold) {
      c.roundRect(x, y, kGoldPairCell, kGoldPairCell, 6, i == v.selected ? lk.text : lk.faint);
      c.roundRect(x + 2, y + 2, kGoldPairCell - 4, kGoldPairCell - 4, 5, have && v.left[i] ? lk.face : lk.panel);
      if (have) {
        drawItem(c, Pet::Cat, i, x + inset, y + inset, 2);
        if (!v.left[i]) fade(c, x + 3, y + 3, kGoldPairCell - 6, kGoldPairCell - 6, lk.panel);
        snprintf(n, sizeof(n), "x%u", std::min<unsigned>(v.left[i], 999));
        c.text(kSmall, 2, x + kGoldPairCell / 2, countY, n, v.left[i] ? lk.text : lk.faint, Align::Center);
      } else {
        c.text(kBig, 2, x + kGoldPairCell / 2, y + kGoldPairCell / 2 + 8, "?", lk.faint, Align::Center);
      }
    }
    const int gx = x + kGoldPairCell + kGoldPairGap;
    const bool gold = v.gold[i] > 0;
    c.roundRect(gx, y, kGoldPairCell, kGoldPairCell, 6, gold ? kGoldDark : i == v.selected ? lk.text : lk.faint);
    c.roundRect(gx + 2, y + 2, kGoldPairCell - 4, kGoldPairCell - 4, 5, gold ? rgb565(0xfff4c8) : lk.panel);
    if (gold) {
      toyArt(c, lk, Pet::Cat, GameKind::Play, Toy{static_cast<int8_t>(i), true}, gx + inset, y + inset, t, next);
      snprintf(n, sizeof(n), "x%u", std::min<unsigned>(v.gold[i], 999));
      c.text(kSmall, 2, gx + kGoldPairCell / 2, countY, n, kGoldDark, Align::Center);
    } else if (have) {  // the star too, once his last one is used up
      shadowItem(c, Pet::Cat, i, gx + inset, y + inset, lk.panel, lk.faint);
      c.text(kSmall, 2, gx + kGoldPairCell / 2, countY, "x0", lk.faint, Align::Center);
    } else {
      c.text(kBig, 2, gx + kGoldPairCell / 2, y + kGoldPairCell / 2 + 8, "?", lk.faint, Align::Center);
    }
  }
}

}  // namespace

void drawTreasures(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const TreasuresView& v = s.treasures;
  const Look& lk = lookFor(st.pet);
  if (v.cat && v.trade && v.selected >= 0) {
    tradeCard(c, lk, v, t, next, s);
    return;
  }
  c.fill(lk.sky);
  int order[kMaxItems];
  const int items = treasureOrder(st.pet, order);
  auto found = [&](int i) { return treasureFound(st.pet, v, i); };
  c.text(kBig, 2, W / 2, 30, "TREASURES", lk.text, Align::Center);
  if (v.cat) {  // side by side with the gold ones: no room for the count of kinds
    pageArrows(c, lk, s, pairPages(items), t, next, kGoldPairTop);
    catPairs(c, lk, v, t, next);
  } else {
    int kinds = 0;
    for (int i = 0; i < items; i++) kinds += found(order[i]) ? 1 : 0;
    char line[24];
    snprintf(line, sizeof(line), "%d OF %d FOUND", kinds, items);
    c.text(kSmall, 2, W / 2, 50, line, lk.dim, Align::Center);
    pageArrows(c, lk, s, treasurePages(items), t, next);
  }
  const int first = v.page * kTreasuresPerPage;
  for (int place = 0; !v.cat && place < kTreasuresPerPage && first + place < items; place++) {
    const int i = order[first + place];
    int x, y;
    placeAt(place, x, y);
    const bool have = found(i);
    const bool rare = itemAt(st.pet, i).rarity == Rarity::Rare;
    const uint16_t border = i == v.selected ? lk.text : have && rare ? kGoldDark : lk.faint;
    c.roundRect(x, y, kTreasureCell, kTreasureCell, 7, border);
    if (i == v.selected) c.roundRect(x + 1, y + 1, kTreasureCell - 2, kTreasureCell - 2, 6, border);
    c.roundRect(x + 2, y + 2, kTreasureCell - 4, kTreasureCell - 4, 6, have ? lk.face : lk.panel);
    if (have) {
      drawItem(c, st.pet, i, x + 6, y + 6, 2);
      char n[8];
      snprintf(n, sizeof(n), "x%u", std::min<unsigned>(v.counts[i], 999));
      c.text(kBig, 2, x + kTreasureCell / 2, y + kTreasureCell + 19, n, lk.text, Align::Center);
    } else {
      c.text(kBig, 2, x + kTreasureCell / 2, y + kTreasureCell / 2 + 8, "?", lk.faint, Align::Center);
    }
  }

  // The touch bar: BACK, the item last tapped, and a cat's TRADE when it has 10 to trade.
  c.rect(0, kBarTop, W, H - kBarTop, lk.panel);
  c.rect(0, kBarTop, W, 2, lk.faint);
  bool flash = s.pressed == Key::Back && before(t, s.pressedUntilMs);
  if (flash) c.rect(0, kBarTop + 2, W / 3, H - kBarTop - 2, lk.face);
  c.icon(kBackIcon, W / 6 - kBackIcon.w, kBarTop + 18, lk.text);
  c.text(kSmall, 2, W / 6, 262, "BACK", lk.text, Align::Center);
  c.rect(W / 3, kBarTop + 14, 1, 50, lk.faint);
  // TRADE for any treasure found but the star, greyed with under 10 (the card says what it takes).
  const bool trade = v.cat && v.selected >= 0 && found(v.selected) && tradable(st.pet, v.selected);
  const bool canTrade = trade && v.left[v.selected] >= kTradeCopies;
  const int mid = trade ? W / 2 : W * 2 / 3, room = trade ? W / 3 - 6 : W * 2 / 3 - 8;
  if (v.selected >= 0 && v.selected < itemCount(st.pet)) {
    const Item& it = itemAt(st.pet, v.selected);
    if (found(v.selected)) {
      const LunaFont& f = Canvas::measure(kBig, 2, it.label) <= room ? kBig : kSmall;
      c.text(f, 2, mid, 238, it.label, lk.text, Align::Center);
      char sub[32];
      if (!v.cat) snprintf(sub, sizeof(sub), "A %s TOY", it.use == Use::Fetch ? "FETCH" : "PLAY");
      else if (v.traded) snprintf(sub, sizeof(sub), "+1 GOLD!");
      else if (it.rarity == Rarity::Rare) snprintf(sub, sizeof(sub), "%u GOLD", v.gold[v.selected]);
      else if (v.gold[v.selected] && !canTrade) snprintf(sub, sizeof(sub), "%u LEFT, %u GOLD", v.left[v.selected], v.gold[v.selected]);
      else snprintf(sub, sizeof(sub), "%u LEFT", v.left[v.selected]);
      c.text(kSmall, Canvas::measure(kSmall, 2, sub) <= room ? 2 : 1, mid, 262, sub, v.traded ? kGoldDark : lk.dim,
             Align::Center);
    } else {
      c.text(kBig, 2, mid, 238, "?????", lk.text, Align::Center);
      c.text(kSmall, 2, mid, 262, "NOT FOUND YET", lk.dim, Align::Center);
    }
  } else {
    c.icon(kHeartIcon, mid - kHeartIcon.w, kBarTop + 18, lk.pink);
    c.text(kSmall, 2, mid, 262, "TAP ONE", lk.text, Align::Center);
  }
  if (trade) {  // in the right third: gold, or grey with under 10
    const bool pressed = s.pressed == Key::Trade && before(t, s.pressedUntilMs);
    if (canTrade) c.rect(W * 2 / 3, kBarTop + 2, W - W * 2 / 3, H - kBarTop - 2, pressed ? kGoldDark : kGold);
    else if (pressed) c.rect(W * 2 / 3, kBarTop + 2, W - W * 2 / 3, H - kBarTop - 2, lk.face);
    else c.rect(W * 2 / 3, kBarTop + 14, 1, 50, lk.faint);
    c.text(kSmall, 2, W * 5 / 6, 252, "TRADE", canTrade ? lk.ink : lk.dim, Align::Center);  // the card says 10 for 1
    if (pressed) next.at(t, s.pressedUntilMs);
  }
  if (flash) next.at(t, s.pressedUntilMs);
}

// ---------------------------------------------------------------- a game's TOYS

namespace {

// A cat's picker (toys.h): the game, what to do, his toys 6 to a page with how many are left under
// each and what it gives in its corner, and BACK and the next page.
void drawPicker(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const ToysView& v = s.toys;
  const Look& lk = lookFor(st.pet);
  const bool fetch = v.kind == GameKind::Fetch;
  c.fill(lk.sky);
  c.text(kBig, 2, W / 2, 28, fetch ? "FETCH" : "PLAY", lk.text, Align::Center);
  const char* how = v.gameDone ? (fetch ? "ALREADY FETCHED TODAY" : "ALREADY PLAYED TODAY")
                               : (fetch ? "BRING IT BACK 3 TIMES" : "CATCH IT 3 TIMES");
  c.text(kSmall, 2, W / 2, 46, how, lk.dim, Align::Center);
  const int all = v.toyCount + v.missingCount;
  const int pages = pickerPages(all), first = v.page * kPickerPerPage;
  for (int place = 0; place < kPickerPerPage && first + place < all; place++) {
    const int i = first + place;
    const int x = kPickerLeft + (place % kPickerCols) * kPickerPitchX, y = kPickerTop + (place / kPickerCols) * kPickerRowPitch;
    if (i >= v.toyCount) {  // not found yet: a ?, as on TREASURES
      c.roundRect(x, y, kPickerCell, kPickerCell, 8, lk.faint);
      c.roundRect(x + 2, y + 2, kPickerCell - 4, kPickerCell - 4, 7, lk.panel);
      c.text(kBig, 2, x + kPickerCell / 2, y + kPickerCell / 2 + 8, "?", lk.faint, Align::Center);
      continue;
    }
    const Toy& toy = v.toys[i];
    const bool usedUp = v.left[i] == 0;
    const uint16_t border = toy.gold ? kGoldDark : lk.faint;
    c.roundRect(x, y, kPickerCell, kPickerCell, 8, border);
    c.roundRect(x + 2, y + 2, kPickerCell - 4, kPickerCell - 4, 7,
                usedUp ? lk.panel : toy.gold ? rgb565(0xfff4c8) : toy.own() ? rgb565(0xffffff) : lk.face);
    toyArt(c, lk, st.pet, v.kind, toy, x + (kPickerCell - 32) / 2, y + (kPickerCell - 32) / 2 + 2, t, next);
    if (usedUp) fade(c, x + 3, y + 3, kPickerCell - 6, kPickerCell - 6, lk.panel);
    heartBadge(c, lk, x + kPickerCell + 4, y - 5, v.worth[i], toy.gold);
    if (toy.own()) {
      c.icon(kInfinityIcon, x + kPickerCell / 2 - kInfinityIcon.w, y + kPickerCell + 4, lk.text, 2);
    } else {
      char n[8];
      snprintf(n, sizeof(n), "x%d", std::min<int>(v.left[i], 999));
      c.text(kBig, 2, x + kPickerCell / 2, y + kPickerCell + 16, n, usedUp ? lk.faint : lk.text, Align::Center);
    }
  }

  // The bar: BACK, and the next page when there is one.
  c.rect(0, kBarTop, W, H - kBarTop, lk.panel);
  c.rect(0, kBarTop, W, 2, lk.faint);
  const bool back = s.pressed == Key::Back && before(t, s.pressedUntilMs);
  const bool turn = s.pressed == Key::NextPage && before(t, s.pressedUntilMs) && pages > 1;
  if (back) c.rect(0, kBarTop + 2, W / 3, H - kBarTop - 2, lk.face);
  c.icon(kBackIcon, W / 6 - kBackIcon.w, kBarTop + 18, lk.text);
  c.text(kSmall, 2, W / 6, 262, "BACK", lk.text, Align::Center);
  c.rect(W / 3, kBarTop + 14, 1, 50, lk.faint);
  if (pages > 1) {
    if (turn) c.rect(W * 2 / 3, kBarTop + 2, W - W * 2 / 3, H - kBarTop - 2, lk.face);
    char page[24];
    snprintf(page, sizeof(page), "%d/%d", v.page + 1, pages);
    c.text(kBig, 2, W * 5 / 6 - 8, 252, page, lk.text, Align::Center);
    c.icon(kNextPageIcon, W - 18, 238, lk.text, 2);
  }
  if (back || turn) next.at(t, s.pressedUntilMs);
}

}  // namespace

void drawToys(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  if (s.toys.picker) {
    drawPicker(c, s, st, t, next);
    return;
  }
  const ToysView& v = s.toys;
  const Look& lk = lookFor(st.pet);
  const Use use = v.kind == GameKind::Fetch ? Use::Fetch : Use::Play;
  int toys[kMaxItems];
  const int n = toysFor(st.pet, use, toys);
  int found = 0;
  for (int i = 0; i < n; i++) found += v.counts[toys[i]] ? 1 : 0;
  c.fill(lk.sky);
  c.text(kBig, 2, W / 2, 30, v.kind == GameKind::Fetch ? "FETCH TOYS" : "PLAY TOYS", lk.text, Align::Center);
  char line1[24];
  snprintf(line1, sizeof(line1), "%d OF %d FOUND", found, n);
  c.text(kSmall, 2, W / 2, 50, line1, lk.dim, Align::Center);
  pageArrows(c, lk, s, treasurePages(n + 1), t, next);

  // Its own toy first, then its treasures, where TREASURES has its places.
  const int pitch = kTreasureCell + kTreasureGap;
  const int first = v.page * kTreasuresPerPage;
  const int shown = std::max(0, std::min(kTreasuresPerPage, n + 1 - first));
  for (int place = 0; place < shown; place++) {
    const int item = first + place == 0 ? kNoToy : toys[first + place - 1];
    int x, y;
    placeAt(place, x, y);
    bool have = item == kNoToy || v.counts[item] != 0;
    bool inUse = item == v.inUse, tapped = item >= 0 && item == v.locked;
    uint16_t border = inUse ? lk.hi : tapped ? lk.text : lk.faint;
    c.roundRect(x, y, kTreasureCell, kTreasureCell, 7, border);
    if (inUse) c.roundRect(x + 1, y + 1, kTreasureCell - 2, kTreasureCell - 2, 6, border);
    c.roundRect(x + 2 + inUse, y + 2 + inUse, kTreasureCell - 4 - 2 * inUse, kTreasureCell - 4 - 2 * inUse, 6,
                have ? lk.face : lk.panel);
    if (have) toyPicture(c, lk, st.pet, v.kind, item, x + kTreasureCell / 2, y + kTreasureCell / 2, 32);
    else c.text(kBig, 2, x + kTreasureCell / 2, y + kTreasureCell / 2 + 8, "?", lk.faint, Align::Center);
  }
  // Where more come from, in the third row when the page leaves it empty.
  if (shown <= 2 * kTreasureCols) {
    c.text(kSmall, 2, W / 2, kTreasureTop + 2 * pitch + 22, st.pet == Pet::Cat ? "MORE TURN UP ON THE" : "MORE TURN UP",
           lk.dim, Align::Center);
    c.text(kSmall, 2, W / 2, kTreasureTop + 2 * pitch + 38, st.pet == Pet::Cat ? "WAY TO THE STEP GOAL" : "ON WALKS",
           lk.dim, Align::Center);
  }

  // The touch bar: BACK, and the toy in use (or the one tapped that isn't found yet).
  c.rect(0, kBarTop, W, H - kBarTop, lk.panel);
  c.rect(0, kBarTop, W, 2, lk.faint);
  bool flash = s.pressed == Key::Back && before(t, s.pressedUntilMs);
  if (flash) c.rect(0, kBarTop + 2, W / 3, H - kBarTop - 2, lk.face);
  c.icon(kBackIcon, W / 6 - kBackIcon.w, kBarTop + 18, lk.text);
  c.text(kSmall, 2, W / 6, 262, "BACK", lk.text, Align::Center);
  c.rect(W / 3, kBarTop + 14, 1, 50, lk.faint);
  const int mid = W * 2 / 3;
  if (v.locked >= 0) {
    c.text(kBig, 2, mid, 238, "?????", lk.text, Align::Center);
    c.text(kSmall, 2, mid, 262, "NOT FOUND YET", lk.dim, Align::Center);
  } else {
    const char* label = v.inUse >= 0 ? itemAt(st.pet, v.inUse).label : ownToyLabel(st.pet, use);
    const LunaFont& f = Canvas::measure(kBig, 2, label) <= W * 2 / 3 - 8 ? kBig : kSmall;
    c.text(f, 2, mid, 238, label, lk.text, Align::Center);
    c.text(kSmall, 2, mid, 262, "IN USE", lk.dim, Align::Center);
  }
  if (flash) next.at(t, s.pressedUntilMs);
}

void drawGainToy(Canvas& c, const ScreenStyle& st, const Toy& toy, int x, int y, uint32_t t, Next& next) {
  const Look& lk = lookFor(st.pet);
  const int cell = 40;
  c.roundRect(x, y, cell, cell, 7, toy.gold ? kGoldDark : lk.ink);
  c.roundRect(x + 2, y + 2, cell - 4, cell - 4, 6, toy.gold ? rgb565(0xfff4c8) : lk.face);
  toyArt(c, lk, st.pet, GameKind::Play, toy, x + 4, y + 4, t, next);
}

}  // namespace kit
}  // namespace luna
