// cat_roller.h
// Hatching a cat: a look rolled from the cat menu (cat_menu_data.h: every coat, pattern, marking,
// eye colour and shape, size and tail, and how often each comes up), then the recipe the cat painter
// (catpaint.h) draws it from. The egg rolls a whole new cat each time; the bow tie is the owner's
// pick, never rolled.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "catpaint.h"

namespace luna {

namespace menu {
struct Mark {
  const char* name;  // the painter's name, perhaps with "{seed}" or "{seed+N}" for where splotches fall
  const char* colour;
};
struct Choice {
  const char* id;
  uint8_t weight;
  uint16_t first, count;  // its markings, in kMarks
};
struct Slot {
  const char* group;      // nullptr: markings every cat of the pattern has (first, count in kMarks)
  uint16_t first, count;  // else the group's choices, in kChoices
};
struct CoatMarks {
  const char* coat;
  uint16_t first, count;  // its slots, in kSlots, in the order they are drawn
};
struct Weighted {
  const char* id;
  uint8_t weight;
};
struct WeightedInt {
  int id;
  uint8_t weight;
};
struct Pattern {
  const char* id;
  uint8_t weight;
  uint16_t coatFirst, coatCount;    // in kCoats
  uint16_t marksFirst, marksCount;  // in kCoatMarks
  bool seeded;                      // its markings fall where the look's seed puts them
  const char* ears;                 // the colours of its ears and nose (kEars, kNoses)
  const char* eyes;                 // the only eyes it comes with, or nullptr
};
struct Colour {
  const char* id;
  uint8_t tones[6][3];  // darkest first
  uint8_t line[3];
};
struct Eye {
  const char* id;
  uint8_t tones[2][3];
};
struct TooClose {  // an eye colour that doesn't read beside a coat or marking colour
  const char* colour;
  const char* eye;
};
struct Bow {
  const char* id;
  uint8_t tones[4][3];
};
struct Trio {
  const char* id;
  uint8_t tones[3][3];
};
}  // namespace menu

// A small seeded random number generator (SplitMix64).
class Rng {
 public:
  explicit Rng(uint64_t seed) : state_(seed) {}
  uint64_t next();
  uint32_t below(uint32_t n);  // 0 to n - 1
 private:
  uint64_t state_;
};

constexpr int kMaxLookGroups = 8;

// A cat as the menu names it. The names point into the menu's tables.
struct CatLook {
  const char* pattern = nullptr;
  const char* coat = nullptr;
  int groups = 0;  // the pattern's marking groups for the coat, each with the choice rolled
  const char* group[kMaxLookGroups] = {};
  const char* choice[kMaxLookGroups] = {};
  int seed = -1;  // where its splotches fall; -1 for a pattern without
  const char* eyes = nullptr;
  const char* rightEye = nullptr;  // odd eyes: the right one; nullptr when both are `eyes`
  const char* eyeStyle = nullptr;
  int body = 0, tail = 0, tailTrim = 0;
  int bow = 0;  // in bowCount()'s order

  bool sameCat(const CatLook& o) const;  // whatever their bow ties
};

constexpr int kRerolls = 3;  // a hatching's rerolls, as the app has

// The bow ties, in the order the picker shows them.
int bowCount();
const char* bowName(int i);
uint16_t bowSwatch(int i);  // RGB565, its middle tone

// A new cat, never one of `avoid` (the ones already shown), in bow tie `bow`.
CatLook rollCat(Rng& rng, int bow, const CatLook* avoid = nullptr, int avoidCount = 0);
// The cat the look draws; false when the look names something the menu doesn't have.
bool recipeFor(const CatLook& look, cp_cat& out);
// The recipe in another bow tie.
void setBow(cp_cat& cat, int bow);
// The look as the CatWalk app keeps it (devices.cat_look, the app's CatLook.swift): the menu's
// version and picks by name, e.g. {"v":1,"pattern":"Tabby","coat":"Orange","marks":{...},
// "seed":null,"eyes":"Green","right_eye":null,"eye_style":"wide","body":0,"tail":0,
// "tail_trim":0,"bow":"Red"}. Empty if it doesn't fit in `cap` bytes.
constexpr int kCatMenuVersion = 1;
size_t catLookJson(const CatLook& look, char* out, size_t cap);
// The look is one the menu rolls (for the tests).
bool lookIsValid(const CatLook& look);

}  // namespace luna
