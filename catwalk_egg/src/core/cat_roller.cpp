#include "cat_roller.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cat_menu_data.h"

namespace luna {

using namespace menu;

namespace {

template <typename T, size_t N>
constexpr int count(const T (&)[N]) {
  return static_cast<int>(N);
}

bool same(const char* a, const char* b) { return a == b || (a && b && strcmp(a, b) == 0); }

const Pattern* patternNamed(const char* id) {
  for (const Pattern& p : kPatterns)
    if (same(p.id, id)) return &p;
  return nullptr;
}

const CoatMarks* marksFor(const Pattern& p, const char* coat) {
  for (int i = 0; i < p.marksCount; i++)
    if (same(kCoatMarks[p.marksFirst + i].coat, coat)) return &kCoatMarks[p.marksFirst + i];
  return nullptr;
}

const Colour* colourNamed(const char* id) {
  for (const Colour& c : kColours)
    if (same(c.id, id)) return &c;
  return nullptr;
}

const Eye* eyeNamed(const char* id) {
  for (const Eye& e : kEyes)
    if (same(e.id, id)) return &e;
  return nullptr;
}

const Trio* trioNamed(const Trio* list, int n, const char* id) {
  for (int i = 0; i < n; i++)
    if (same(list[i].id, id)) return &list[i];
  return nullptr;
}

// One of the choices, each as likely as its weight says; -1 when none can come up.
template <typename W>
int pick(Rng& rng, const W* list, int n) {
  uint32_t total = 0;
  for (int i = 0; i < n; i++) total += list[i].weight;
  if (!total) return -1;
  uint32_t r = rng.below(total);
  for (int i = 0; i < n; i++) {
    if (r < list[i].weight) return i;
    r -= list[i].weight;
  }
  return -1;
}

// The look's markings in the order they are drawn: each one's index in kMarks.
int markingsOf(const CatLook& look, uint16_t* out, int cap) {
  const Pattern* p = patternNamed(look.pattern);
  const CoatMarks* cm = p ? marksFor(*p, look.coat) : nullptr;
  if (!cm) return 0;
  int n = 0;
  for (int s = 0; s < cm->count; s++) {
    const Slot& slot = kSlots[cm->first + s];
    uint16_t first = slot.first, many = slot.count;
    if (slot.group) {
      many = 0;
      for (int g = 0; g < look.groups; g++) {
        if (!same(look.group[g], slot.group)) continue;
        for (int c = 0; c < slot.count; c++) {
          const Choice& ch = kChoices[slot.first + c];
          if (same(ch.id, look.choice[g])) {
            first = ch.first;
            many = ch.count;
          }
        }
      }
    }
    for (int k = 0; k < many && n < cap; k++) out[n++] = static_cast<uint16_t>(first + k);
  }
  return n;
}

// "splotches" for "splotches:12".
bool isFaceMarking(const char* name) {
  const char* colon = strchr(name, ':');
  const size_t len = colon ? static_cast<size_t>(colon - name) : strlen(name);
  for (const char* f : kFaceMarkings)
    if (strlen(f) == len && strncmp(f, name, len) == 0) return true;
  return false;
}

bool tooClose(const char* colour, const char* eye) {
  for (const TooClose& t : kTooClose)
    if (same(t.colour, colour) && same(t.eye, eye)) return true;
  return false;
}

// The eye colours that stand off the fur round the look's eyes: each kEyes index, in its order.
int goodEyes(const CatLook& look, int* out) {
  const Pattern* p = patternNamed(look.pattern);
  if (p && p->eyes) {
    for (int i = 0; i < count(kEyes); i++)
      if (same(kEyes[i].id, p->eyes)) {
        out[0] = i;
        return 1;
      }
    return 0;
  }
  uint16_t marks[CP_MAX_MARKINGS * 2];
  const int nm = markingsOf(look, marks, CP_MAX_MARKINGS * 2);
  int n = 0;
  for (int i = 0; i < count(kEyes); i++) {
    bool ok = !tooClose(look.coat, kEyes[i].id);
    for (int k = 0; ok && k < nm; k++)
      if (isFaceMarking(kMarks[marks[k]].name) && tooClose(kMarks[marks[k]].colour, kEyes[i].id)) ok = false;
    if (ok) out[n++] = i;
  }
  return n;
}

// Odd eyes come only on a coat of their own with no markings.
bool oddEyesFit(const CatLook& look) {
  const Pattern* p = patternNamed(look.pattern);
  uint16_t marks[CP_MAX_MARKINGS * 2];
  return same(look.coat, kOddEyesCoat) && p && !p->eyes && markingsOf(look, marks, CP_MAX_MARKINGS * 2) == 0;
}

// One draw; false when nothing reads on what was rolled round the eyes.
bool draw(Rng& rng, int bow, CatLook& look) {
  look = CatLook();
  look.bow = bow;
  const int pi = pick(rng, kPatterns, count(kPatterns));
  if (pi < 0) return false;
  const Pattern& p = kPatterns[pi];
  const int ci = pick(rng, kCoats + p.coatFirst, p.coatCount);
  if (ci < 0) return false;
  look.pattern = p.id;
  look.coat = kCoats[p.coatFirst + ci].id;
  if (const CoatMarks* cm = marksFor(p, look.coat)) {
    for (int s = 0; s < cm->count; s++) {
      const Slot& slot = kSlots[cm->first + s];
      if (!slot.group || look.groups >= kMaxLookGroups) continue;
      const int k = pick(rng, kChoices + slot.first, slot.count);
      if (k < 0) return false;
      look.group[look.groups] = slot.group;
      look.choice[look.groups++] = kChoices[slot.first + k].id;
    }
  }
  if (p.seeded) look.seed = kSeedMin + static_cast<int>(rng.below(static_cast<uint32_t>(kSeedMax - kSeedMin + 1)));
  int eyes[count(kEyes)];
  const int ne = goodEyes(look, eyes);
  if (!ne) return false;
  look.eyes = kEyes[eyes[rng.below(static_cast<uint32_t>(ne))]].id;
  if (oddEyesFit(look) && rng.below(2)) {
    look.eyes = kOddEyes[0];
    look.rightEye = kOddEyes[1];
  }
  const int es = pick(rng, kEyeStyles, count(kEyeStyles)), bo = pick(rng, kBodies, count(kBodies)),
            ta = pick(rng, kTails, count(kTails)), tt = pick(rng, kTailTrims, count(kTailTrims));
  if (es < 0 || bo < 0 || ta < 0 || tt < 0) return false;
  look.eyeStyle = kEyeStyles[es].id;
  look.body = kBodies[bo].id;
  look.tail = kTails[ta].id;
  look.tailTrim = kTailTrims[tt].id;
  return true;
}

void put(cp_rgb* out, const uint8_t (*tones)[3], int n) {
  for (int i = 0; i < n; i++) out[i] = cp_rgb{tones[i][0], tones[i][1], tones[i][2]};
}

// "splotches:{seed+7}" with seed 5: "splotches", 12 and 0. "tail_band:0/2": "tail_band", 0 and 2.
bool parseMark(const char* name, int seed, cp_marking& out) {
  const char* colon = strchr(name, ':');
  const size_t len = colon ? static_cast<size_t>(colon - name) : strlen(name);
  if (len >= sizeof(out.name)) return false;
  memcpy(out.name, name, len);
  out.name[len] = '\0';
  out.a = out.b = 0;
  if (!colon) return true;
  const char* at = colon + 1;
  int32_t* slot = &out.a;
  while (*at) {
    long v = 0;
    if (strncmp(at, "{seed", 5) == 0) {
      at += 5;
      long offset = 0;
      if (*at == '+') offset = strtol(at + 1, const_cast<char**>(&at), 10);
      if (*at != '}') return false;
      at++;
      v = seed + offset;
    } else {
      char* end = nullptr;
      v = strtol(at, &end, 10);
      if (end == at) return false;
      at = end;
    }
    *slot = static_cast<int32_t>(v);
    if (*at == '/') {
      if (slot == &out.b) return false;
      slot = &out.b;
      at++;
    } else if (*at) {
      return false;
    }
  }
  return true;
}

}  // namespace

uint64_t Rng::next() {
  state_ += 0x9E3779B97F4A7C15ull;
  uint64_t z = state_;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

uint32_t Rng::below(uint32_t n) { return n ? static_cast<uint32_t>(next() % n) : 0; }

bool CatLook::sameCat(const CatLook& o) const {
  if (!same(pattern, o.pattern) || !same(coat, o.coat) || groups != o.groups || seed != o.seed ||
      !same(eyes, o.eyes) || !same(rightEye, o.rightEye) || !same(eyeStyle, o.eyeStyle) || body != o.body ||
      tail != o.tail || tailTrim != o.tailTrim)
    return false;
  for (int g = 0; g < groups; g++)
    if (!same(group[g], o.group[g]) || !same(choice[g], o.choice[g])) return false;
  return true;
}

int bowCount() { return count(kBows); }
const char* bowName(int i) { return i >= 0 && i < count(kBows) ? kBows[i].id : ""; }
uint16_t bowSwatch(int i) {
  if (i < 0 || i >= count(kBows)) return 0;
  return cp_snap565(kBows[i].tones[2]);
}

CatLook rollCat(Rng& rng, int bow, const CatLook* avoid, int avoidCount) {
  CatLook look;
  for (int tries = 0; tries < 4000; tries++) {
    if (!draw(rng, bow, look)) continue;
    bool seen = false;
    for (int i = 0; i < avoidCount && !seen; i++) seen = look.sameCat(avoid[i]);
    if (!seen) return look;
  }
  return look;  // the menu has thousands of cats: never reached
}

bool recipeFor(const CatLook& look, cp_cat& out) {
  out = cp_cat();
  const Pattern* p = patternNamed(look.pattern);
  const Colour* coat = colourNamed(look.coat);
  const Trio* ears = p ? trioNamed(kEars, count(kEars), p->ears) : nullptr;
  const Trio* nose = p ? trioNamed(kNoses, count(kNoses), p->ears) : nullptr;
  const Eye* eyes = eyeNamed(look.eyes);
  if (!p || !coat || !ears || !nose || !eyes || look.bow < 0 || look.bow >= count(kBows)) return false;
  put(out.coat, coat->tones, 6);
  out.line = cp_rgb{coat->line[0], coat->line[1], coat->line[2]};
  uint16_t marks[CP_MAX_MARKINGS + 1];
  const int nm = markingsOf(look, marks, CP_MAX_MARKINGS + 1);
  if (nm > CP_MAX_MARKINGS) return false;
  for (int k = 0; k < nm; k++) {
    const Colour* c = colourNamed(kMarks[marks[k]].colour);
    if (!c || !parseMark(kMarks[marks[k]].name, look.seed < 0 ? 0 : look.seed, out.markings[k])) return false;
    put(out.markings[k].tones, c->tones, 6);
  }
  out.marking_count = static_cast<uint8_t>(nm);
  put(out.eyes, eyes->tones, 2);
  if (look.rightEye) {
    const Eye* right = eyeNamed(look.rightEye);
    if (!right) return false;
    out.has_right_eye = 1;
    put(out.right_eye, right->tones, 2);
  }
  out.pupil = cp_rgb{kPupil[0], kPupil[1], kPupil[2]};
  static const char* const kStyles[] = {"round", "wide", "slit", "sparkle", "sleepy"};  // CP_EYES_*
  int style = -1;
  for (int i = 0; i < 5; i++)
    if (same(kStyles[i], look.eyeStyle)) style = i;
  if (style < 0) return false;
  out.eye_style = static_cast<uint8_t>(style);
  put(out.ears, ears->tones, 3);
  put(out.nose, nose->tones, 3);
  setBow(out, look.bow);
  out.whiskers = cp_rgb{kWhiskers[0], kWhiskers[1], kWhiskers[2]};
  put(out.nose_shine, kNoseShine, 2);
  // The light arcs of shut, smiling eyes: the ears' tones, lightest first, then the eyes'.
  out.lids[0] = out.ears[2];
  out.lids[1] = out.ears[1];
  out.lids[2] = out.ears[0];
  out.lids[3] = out.eyes[0];
  out.lids[4] = out.eyes[1];
  out.body = static_cast<int8_t>(look.body);
  out.tail = static_cast<int8_t>(look.tail);
  out.tail_trim = static_cast<uint8_t>(look.tailTrim);
  out.bow_whole = 1;  // every rolled cat's; only Waymond as drawn keeps the specks
  return true;
}

void setBow(cp_cat& cat, int bow) {
  if (bow < 0 || bow >= count(kBows)) return;
  put(cat.bow, kBows[bow].tones, 4);
}

bool lookIsValid(const CatLook& look) {
  const Pattern* p = patternNamed(look.pattern);
  if (!p || look.bow < 0 || look.bow >= count(kBows)) return false;
  bool coat = false;
  for (int i = 0; i < p->coatCount; i++) coat |= same(kCoats[p->coatFirst + i].id, look.coat);
  const CoatMarks* cm = marksFor(*p, look.coat);
  if (!coat || !cm) return false;
  int groups = 0;
  for (int s = 0; s < cm->count; s++) {
    const Slot& slot = kSlots[cm->first + s];
    if (!slot.group) continue;
    const char* chosen = nullptr;
    for (int g = 0; g < look.groups; g++)
      if (same(look.group[g], slot.group)) chosen = look.choice[g];
    bool found = false;
    for (int c = 0; chosen && c < slot.count; c++) found |= same(kChoices[slot.first + c].id, chosen);
    if (!found) return false;
    groups++;
  }
  if (groups != look.groups) return false;
  if (p->seeded != (look.seed >= 0)) return false;
  if (p->seeded && (look.seed < kSeedMin || look.seed > kSeedMax)) return false;
  if (look.rightEye) return oddEyesFit(look) && same(look.eyes, kOddEyes[0]) && same(look.rightEye, kOddEyes[1]);
  int eyes[count(kEyes)];
  const int ne = goodEyes(look, eyes);
  for (int i = 0; i < ne; i++)
    if (same(kEyes[eyes[i]].id, look.eyes)) return true;
  return false;
}

namespace {
// A JSON writer into a fixed buffer: false once it no longer fits.
struct Json {
  char* p;
  size_t cap, len = 0;
  bool ok = true;
  void raw(const char* s) {
    for (; *s && ok; s++) put(*s);
  }
  void put(char c) {
    if (len + 1 >= cap) {
      ok = false;
      return;
    }
    p[len++] = c;
  }
  void str(const char* s) {
    if (!s) {
      raw("null");
      return;
    }
    put('"');
    for (; *s && ok; s++) {
      const unsigned char c = static_cast<unsigned char>(*s);
      if (c == '"' || c == '\\') {
        put('\\');
        put(static_cast<char>(c));
      } else if (c < 0x20) {
        char e[8];
        snprintf(e, sizeof(e), "\\u%04x", c);
        raw(e);
      } else {
        put(static_cast<char>(c));
      }
    }
    put('"');
  }
  void num(int v) {
    char n[16];
    snprintf(n, sizeof(n), "%d", v);
    raw(n);
  }
  void key(const char* k, bool first = false) {
    if (!first) put(',');
    str(k);
    put(':');
  }
};
}  // namespace

size_t catLookJson(const CatLook& look, char* out, size_t cap) {
  if (!out || cap == 0) return 0;
  Json j{out, cap};
  j.put('{');
  j.key("v", true);
  j.num(kCatMenuVersion);
  j.key("pattern");
  j.str(look.pattern);
  j.key("coat");
  j.str(look.coat);
  j.key("marks");
  j.put('{');
  for (int i = 0; i < look.groups && i < kMaxLookGroups; i++) {
    j.key(look.group[i], i == 0);
    j.str(look.choice[i]);
  }
  j.put('}');
  j.key("seed");
  if (look.seed < 0) j.raw("null");
  else j.num(look.seed);
  j.key("eyes");
  j.str(look.eyes);
  j.key("right_eye");
  j.str(look.rightEye);
  j.key("eye_style");
  j.str(look.eyeStyle);
  j.key("body");
  j.num(look.body);
  j.key("tail");
  j.num(look.tail);
  j.key("tail_trim");
  j.num(look.tailTrim);
  j.key("bow");
  j.str(bowName(look.bow));
  j.put('}');
  if (!j.ok) {
    out[0] = 0;
    return 0;
  }
  out[j.len] = 0;
  return j.len;
}

}  // namespace luna
