// catpaint.c: art/pet/cat_rig.py's paint() and what it calls, line for line where it matters to
// the pixels (numpy's order of operations, Python's rounding). Masks are bytes, 0 or 1, row by row.
#include "catpaint.h"

// The rig's sums as numpy does them, one rounding per operation: no fused multiply-adds.
#ifdef __clang__
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CLIPS 32
// A pack is 1.4 to 1.8 MB: room for the biggest from the start, so the egg never holds two copies
// of it while it grows.
#ifndef CP_PACK_START_BYTES
#define CP_PACK_START_BYTES (2u << 20)
#endif

typedef struct {
  const uint8_t* runs;
  uint32_t len;
  uint8_t size;
} plane_ref;

// What a frame has of the rig's steady layout of its clip's markings (cat_bake.frame_layout).
enum { HAS_FACE = 1, HAS_BOW = 2, HAS_RUMP = 4 };

typedef struct {
  uint16_t tail_length;
  int8_t facing;
  uint8_t eye_count;
  uint8_t has;
  double face[2], bow[2];
  int16_t rump[2];
  double m[4], shift[2];  // the mean head onto this frame, as face_place reads it
  double nose[2], mid[2], up[2], fwd[2];
  plane_ref sym, part, tip, eyes, course, whole, patch;
} frame_ref;

enum { BENDS = 1, LYING = 2 };

typedef struct {
  char name[32];
  uint16_t w, h, frame_count, frame_ms, tallest_eye;
  uint8_t side_on;
  uint8_t flags;
  int8_t facing;  // the head's (cat_rig.head)
  double middle[2], up[2], side_scale, head_back;
  int16_t tail_top;
  double tail_usual;  // his tail's usual length in the clip (cat_rig.tail_usual), which tail_part cuts
  uint16_t set_count;
  const uint8_t* sets;  // the splotches each seed lays out (cat_bake.splotches)
  frame_ref* frames;
} clip_ref;

struct cp_rig {
  int clip_count;
  clip_ref clips[MAX_CLIPS];
  cp_rgb palette[256];
  uint8_t known[256];
  frame_ref* all_frames;
};

// ------------------------------------------------------------------------------------- reading

typedef struct {
  const uint8_t* p;
  const uint8_t* end;
  int bad;
} reader;

static const uint8_t* take(reader* r, size_t n) {
  if (r->bad || (size_t)(r->end - r->p) < n) {
    r->bad = 1;
    return NULL;
  }
  const uint8_t* at = r->p;
  r->p += n;
  return at;
}

static uint32_t u8(reader* r) {
  const uint8_t* p = take(r, 1);
  return p ? p[0] : 0;
}

static uint32_t u16(reader* r) {
  const uint8_t* p = take(r, 2);
  return p ? (uint32_t)(p[0] | p[1] << 8) : 0;
}

static uint32_t u32(reader* r) {
  const uint8_t* p = take(r, 4);
  return p ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 : 0;
}

// A little-endian IEEE double.
static double f64(reader* r) {
  const uint8_t* p = take(r, 8);
  uint64_t bits = 0;
  if (p)
    for (int i = 7; i >= 0; i--) bits = bits << 8 | p[i];
  double v;
  memcpy(&v, &bits, sizeof v);
  return v;
}

static int16_t i16(reader* r) { return (int16_t)u16(r); }

static int read_plane(reader* r, const char* tag, plane_ref* out) {
  const uint8_t* t = take(r, 4);
  if (!t || memcmp(t, tag, 4) != 0) return 0;
  out->size = (uint8_t)u8(r);
  out->len = u32(r);
  out->runs = take(r, out->len);
  return out->runs != NULL && (out->size == 1 || out->size == 2);
}

// A plane's values, as int16 (n of them). 0 when its runs don't add up to n.
static int decode(const plane_ref* pl, int16_t* out, int n) {
  const uint8_t* p = pl->runs;
  const uint8_t* end = p + pl->len;
  int at = 0;
  const int step = 2 + pl->size;
  while (p + step <= end) {
    int count = p[0] | p[1] << 8;
    int v = pl->size == 1 ? p[2] : (int16_t)(p[2] | p[3] << 8);
    if (count > n - at) return 0;
    for (int i = 0; i < count; i++) out[at++] = (int16_t)v;
    p += step;
  }
  return p == end && at == n;
}

static int decode8(const plane_ref* pl, uint8_t* out, int n, int16_t* tmp) {
  if (!decode(pl, tmp, n)) return 0;
  for (int i = 0; i < n; i++) out[i] = (uint8_t)tmp[i];
  return 1;
}

cp_rig* cp_rig_open(const uint8_t* bytes, size_t len) {
  if (!bytes || len < 8 || memcmp(bytes, "LRIG", 4) != 0) return NULL;
  reader r = {bytes + 4, bytes + len, 0};
  if (u16(&r) != 4) return NULL;
  const int clips = (int)u16(&r);
  if (clips < 1 || clips > MAX_CLIPS) return NULL;
  cp_rig* rig = calloc(1, sizeof(cp_rig));
  if (!rig) return NULL;
  const int symbols = (int)u8(&r);
  for (int i = 0; i < symbols; i++) {
    const uint8_t s = (uint8_t)u8(&r);
    rig->palette[s].r = (uint8_t)u8(&r);
    rig->palette[s].g = (uint8_t)u8(&r);
    rig->palette[s].b = (uint8_t)u8(&r);
    rig->known[s] = 1;
  }
  // Two passes: count the frames, then read them into one array.
  const uint8_t* clipsAt = r.p;
  int total = 0;
  for (int pass = 0; pass < 2 && !r.bad; pass++) {
    r.p = clipsAt;
    int f = 0;
    for (int c = 0; c < clips && !r.bad; c++) {
      clip_ref* cl = &rig->clips[c];
      const int n = (int)u8(&r);
      const uint8_t* name = take(&r, (size_t)n);
      if (!name || n >= (int)sizeof(cl->name)) {
        r.bad = 1;
        break;
      }
      memcpy(cl->name, name, (size_t)n);
      cl->name[n] = '\0';
      cl->w = (uint16_t)u16(&r);
      cl->h = (uint16_t)u16(&r);
      cl->frame_count = (uint16_t)u16(&r);
      cl->frame_ms = (uint16_t)u16(&r);
      cl->tallest_eye = (uint16_t)u16(&r);
      cl->side_on = (uint8_t)u8(&r);
      cl->flags = (uint8_t)u8(&r);
      cl->facing = (int8_t)u8(&r);
      for (int i = 0; i < 2; i++) cl->middle[i] = f64(&r);
      for (int i = 0; i < 2; i++) cl->up[i] = f64(&r);
      cl->side_scale = f64(&r);
      cl->head_back = f64(&r);
      cl->tail_top = i16(&r);
      cl->tail_usual = f64(&r);
      if (cl->w < 1 || cl->h < 1 || cl->frame_count < 1) r.bad = 1;
      if (pass == 1) cl->frames = rig->all_frames + f;
      for (int k = 0; k < cl->frame_count && !r.bad; k++, f++) {
        frame_ref tmp;
        frame_ref* fr = pass == 1 ? &rig->all_frames[f] : &tmp;
        fr->tail_length = (uint16_t)u16(&r);
        fr->facing = (int8_t)u8(&r);
        fr->eye_count = (uint8_t)u8(&r);
        fr->has = (uint8_t)u8(&r);
        for (int i = 0; i < 2; i++) fr->face[i] = f64(&r);
        for (int i = 0; i < 2; i++) fr->bow[i] = f64(&r);
        for (int i = 0; i < 2; i++) fr->rump[i] = i16(&r);
        for (int i = 0; i < 4; i++) fr->m[i] = f64(&r);
        double* rest[] = {fr->shift, fr->nose, fr->mid, fr->up, fr->fwd};
        for (int v = 0; v < 5; v++)
          for (int i = 0; i < 2; i++) rest[v][i] = f64(&r);
        if (fr->eye_count > 8 || !read_plane(&r, "sym ", &fr->sym) || !read_plane(&r, "part", &fr->part) ||
            !read_plane(&r, "tip ", &fr->tip) || !read_plane(&r, "eyes", &fr->eyes) ||
            !read_plane(&r, "crse", &fr->course) || !read_plane(&r, "whol", &fr->whole) ||
            !read_plane(&r, "ptch", &fr->patch)) {
          r.bad = 1;
        }
      }
      // The splotches: skipped over here, read where a marking needs them.
      cl->set_count = (uint16_t)u16(&r);
      cl->sets = r.p;
      for (int k = 0; k < cl->set_count && !r.bad; k++) {
        take(&r, 5);
        const int spots = (int)u8(&r);
        take(&r, (size_t)spots * (20 + 4 * (size_t)cl->frame_count));
      }
    }
    if (pass == 0 && !r.bad) {
      total = f;
      rig->all_frames = calloc((size_t)total, sizeof(frame_ref));
      if (!rig->all_frames) r.bad = 1;
    }
  }
  if (r.bad) {
    cp_rig_close(rig);
    return NULL;
  }
  rig->clip_count = clips;
  return rig;
}

void cp_rig_close(cp_rig* rig) {
  if (!rig) return;
  free(rig->all_frames);
  free(rig);
}

int cp_clip_count(const cp_rig* rig) { return rig ? rig->clip_count : 0; }

int cp_clip_info(const cp_rig* rig, int clip, const char** name, int* width, int* height, int* frames) {
  if (!rig || clip < 0 || clip >= rig->clip_count) return 0;
  const clip_ref* c = &rig->clips[clip];
  if (name) *name = c->name;
  if (width) *width = c->w;
  if (height) *height = c->h;
  if (frames) *frames = c->frame_count;
  return 1;
}

int cp_clip_ms(const cp_rig* rig, int clip) {
  if (!rig || clip < 0 || clip >= rig->clip_count) return 0;
  return rig->clips[clip].frame_ms;
}

int cp_symbol_rgb(const cp_rig* rig, char symbol, cp_rgb* out) {
  const uint8_t s = (uint8_t)symbol;
  if (!rig || !rig->known[s]) return 0;
  *out = rig->palette[s];
  return 1;
}

static const char FUR_TONES[] = "DdkmhH";
static const char BOW_TONES[] = "bBrR";
static const char EAR_TONES[] = "qpP";
static const char EYE_TONES[] = "Ww";
#define OUTLINE '#'
#define EMPTY '.'

void cp_waymond(const cp_rig* rig, cp_cat* c) {
  memset(c, 0, sizeof(*c));
  for (int i = 0; i < 6; i++) c->coat[i] = rig->palette[(uint8_t)FUR_TONES[i]];
  c->line = rig->palette[OUTLINE];
  c->eyes[0] = rig->palette['W'];
  c->eyes[1] = rig->palette['w'];
  c->pupil = rig->palette[OUTLINE];
  c->eye_style = CP_EYES_ROUND;
  for (int i = 0; i < 3; i++) c->ears[i] = c->nose[i] = rig->palette[(uint8_t)EAR_TONES[i]];
  for (int i = 0; i < 4; i++) c->bow[i] = rig->palette[(uint8_t)BOW_TONES[i]];
  c->whiskers = rig->palette[OUTLINE];
  c->nose_shine[0] = rig->palette['W'];
  c->nose_shine[1] = rig->palette['w'];
  // lids None: his ear colours, then his eyes'
  c->lids[0] = c->ears[2];
  c->lids[1] = c->ears[1];
  c->lids[2] = c->ears[0];
  c->lids[3] = c->eyes[0];
  c->lids[4] = c->eyes[1];
}

// ------------------------------------------------------------------------------- mask tools

typedef struct {
  int dy, dx;
} step;

static const step N4[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
static const step N8[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
static const step SIDEWAYS[] = {{0, -1}, {0, 1}};

// cat_rig.disc(r): offsets with dy*dy + dx*dx <= r*r + r/2.
static int disc(int r, step* out) {
  int n = 0;
  for (int dy = -r; dy <= r; dy++)
    for (int dx = -r; dx <= r; dx++)
      if (dy * dy + dx * dx <= r * r + r * 0.5) out[n++] = (step){dy, dx};
  return n;
}

#define DISC_MAX 1024  // (2r+1)^2 for r up to 15

typedef struct {
  int w, h;
} dims;

// out = a | a shifted by each step (numpy: out |= shifted(a, dy, dx), so out[y][x] |= a[y-dy][x-dx]):
// each pixel of a marks the pixels its steps reach.
static void dilate_steps(dims d, const uint8_t* a, uint8_t* out, const step* s, int n) {
  memcpy(out, a, (size_t)d.w * d.h);
  for (int y = 0; y < d.h; y++)
    for (int x = 0; x < d.w; x++) {
      if (!a[y * d.w + x]) continue;
      for (int k = 0; k < n; k++) {
        const int ty = y + s[k].dy, tx = x + s[k].dx;
        if (ty >= 0 && ty < d.h && tx >= 0 && tx < d.w) out[ty * d.w + tx] = 1;
      }
    }
}

static void dilate_r(dims d, const uint8_t* a, uint8_t* out, int r) {
  step s[DISC_MAX];
  dilate_steps(d, a, out, s, disc(r, s));
}

// ~dilate(~a): outside the array counts as in a.
static void erode_steps(dims d, const uint8_t* a, uint8_t* out, const step* s, int n) {
  for (int y = 0; y < d.h; y++)
    for (int x = 0; x < d.w; x++) {
      uint8_t v = a[y * d.w + x];
      for (int k = 0; k < n && v; k++) {
        const int sy = y - s[k].dy, sx = x - s[k].dx;
        if (sy >= 0 && sy < d.h && sx >= 0 && sx < d.w) v = a[sy * d.w + sx];
      }
      out[y * d.w + x] = v;
    }
}

// cat_rig.opening(a, r): padded r + 1 all round with nothing, eroded then dilated by a disc.
static void opening(dims d, const uint8_t* a, uint8_t* out, int r) {
  const int pad = r + 1;
  dims p = {d.w + 2 * pad, d.h + 2 * pad};
  uint8_t* big = calloc((size_t)p.w * p.h, 1);
  uint8_t* er = calloc((size_t)p.w * p.h, 1);
  uint8_t* di = calloc((size_t)p.w * p.h, 1);
  for (int y = 0; y < d.h; y++) memcpy(big + (y + pad) * p.w + pad, a + y * d.w, (size_t)d.w);
  step s[DISC_MAX];
  const int n = disc(r, s);
  erode_steps(p, big, er, s, n);
  dilate_steps(p, er, di, s, n);
  for (int y = 0; y < d.h; y++) memcpy(out + y * d.w, di + (y + pad) * p.w + pad, (size_t)d.w);
  free(big);
  free(er);
  free(di);
}

// cat_rig.depth(mask): how deep in each pixel is, eroding by N4 and N8 in turn (outside the array is
// outside the mask): a pixel the n-th erosion takes is n + 1 deep. Only pixels beside one already
// taken can go, so only those are looked at.
static void depth(dims d, const uint8_t* mask, int32_t* out) {
  const int count = d.w * d.h;
  int32_t* gone = malloc(sizeof(int32_t) * (size_t)count);  // the erosion that took it; -1 never in
  int32_t* cand = malloc(sizeof(int32_t) * (size_t)count);
  int32_t* next = malloc(sizeof(int32_t) * (size_t)count);
  int32_t* took = malloc(sizeof(int32_t) * (size_t)count);
  uint8_t* listed = calloc((size_t)count, 1);
  int ncand = 0;
  for (int i = 0; i < count; i++) gone[i] = mask[i] ? INT32_MAX : -1;
  for (int y = 0; y < d.h; y++)
    for (int x = 0; x < d.w; x++) {
      const int i = y * d.w + x;
      if (!mask[i]) continue;
      for (int k = 0; k < 8; k++) {
        const int ty = y + N8[k].dy, tx = x + N8[k].dx;
        if (ty < 0 || ty >= d.h || tx < 0 || tx >= d.w || !mask[ty * d.w + tx]) {
          cand[ncand++] = i;
          listed[i] = 1;
          break;
        }
      }
    }
  for (int n = 0; ncand > 0; n++) {
    const step* s = n % 2 == 0 ? N4 : N8;
    const int ns = n % 2 == 0 ? 4 : 8;
    int ntook = 0, nnext = 0;
    for (int c = 0; c < ncand; c++) {
      const int i = cand[c], y = i / d.w, x = i % d.w;
      int out_ = 0;
      for (int k = 0; k < ns && !out_; k++) {
        const int ty = y - s[k].dy, tx = x - s[k].dx;
        out_ = ty < 0 || ty >= d.h || tx < 0 || tx >= d.w || gone[ty * d.w + tx] < n;
      }
      if (out_)
        took[ntook++] = i;
      else
        next[nnext++] = i;
    }
    for (int t = 0; t < ntook; t++) {
      gone[took[t]] = n;
      out[took[t]] = n + 1;
    }
    for (int t = 0; t < ntook; t++) {
      const int i = took[t], y = i / d.w, x = i % d.w;
      for (int k = 0; k < 8; k++) {
        const int ty = y + N8[k].dy, tx = x + N8[k].dx;
        if (ty < 0 || ty >= d.h || tx < 0 || tx >= d.w) continue;
        const int j = ty * d.w + tx;
        if (gone[j] == INT32_MAX && !listed[j]) {
          listed[j] = 1;
          next[nnext++] = j;
        }
      }
    }
    int32_t* t = cand;
    cand = next;
    next = t;
    ncand = nnext;
  }
  for (int i = 0; i < count; i++)
    if (!mask[i]) out[i] = 0;
  free(gone);
  free(cand);
  free(next);
  free(took);
  free(listed);
}

static int any(const uint8_t* a, int n) {
  for (int i = 0; i < n; i++)
    if (a[i]) return 1;
  return 0;
}

// cat_rig.nearest_fill(values, want, have), into values: each pixel of want takes the value of
// the nearest pixel of have, growing have a step at a time in N8's order.
static void nearest_fill(dims d, uint8_t* values, const uint8_t* want0, const uint8_t* have0) {
  const int n = d.w * d.h;
  uint8_t* have = malloc((size_t)n);
  uint8_t* want = malloc((size_t)n);
  uint8_t* src = malloc((size_t)n);
  memcpy(have, have0, (size_t)n);
  for (int i = 0; i < n; i++) want[i] = want0[i] && !have[i];
  while (any(want, n) && any(have, n)) {
    int progressed = 0;
    for (int k = 0; k < 8; k++) {
      const int dy = N8[k].dy, dx = N8[k].dx;
      int found = 0;
      for (int y = 0; y < d.h; y++)
        for (int x = 0; x < d.w; x++) {
          const int sy = y - dy, sx = x - dx;
          const int i = y * d.w + x;
          src[i] = want[i] && sy >= 0 && sy < d.h && sx >= 0 && sx < d.w && have[sy * d.w + sx];
          found |= src[i];
        }
      if (!found) continue;
      for (int y = 0; y < d.h; y++)
        for (int x = 0; x < d.w; x++) {
          const int i = y * d.w + x;
          if (!src[i]) continue;
          values[i] = values[(y - dy) * d.w + x - dx];
          have[i] = 1;
          want[i] = 0;
        }
      progressed = 1;
    }
    if (!progressed) break;
  }
  free(have);
  free(want);
  free(src);
}

// cat_rig.nearest_value(values, want, have), into out (a copy of values): each pixel of want takes
// the value at the nearest pixel of have, however far; the first in row order where two tie.
static void nearest_value(dims d, const uint8_t* values, const uint8_t* want, const uint8_t* have, uint8_t* out) {
  const int n = d.w * d.h;
  memcpy(out, values, (size_t)n);
  int count = 0;
  for (int i = 0; i < n; i++) count += have[i] != 0;
  int wanted = 0;
  for (int i = 0; i < n; i++) wanted += want[i] != 0;
  if (!count || !wanted) return;
  int32_t* hy = malloc(sizeof(int32_t) * (size_t)count);
  int32_t* hx = malloc(sizeof(int32_t) * (size_t)count);
  int k = 0;
  for (int i = 0; i < n; i++)
    if (have[i]) {
      hy[k] = i / d.w;
      hx[k] = i % d.w;
      k++;
    }
  for (int i = 0; i < n; i++) {
    if (!want[i]) continue;
    const int y = i / d.w, x = i % d.w;
    long best = -1;
    int pick = 0;
    for (int j = 0; j < count; j++) {
      const long dy = y - hy[j], dx = x - hx[j];
      const long dd = dy * dy + dx * dx;
      if (best < 0 || dd < best) {
        best = dd;
        pick = j;
      }
    }
    out[i] = values[hy[pick] * d.w + hx[pick]];
  }
  free(hy);
  free(hx);
}

static int is_fur_part(uint8_t p) { return p == CP_BODY || p == CP_HEAD || p == CP_EAR || p == CP_TAIL; }

static int tone_of(uint8_t s) {
  for (int i = 0; i < 6; i++)
    if (s == (uint8_t)FUR_TONES[i]) return i;
  return -1;
}

// ------------------------------------------------------------------------------------- shape

typedef struct {
  dims d;
  int n;
  uint8_t* sym;
  uint8_t* part;
  int16_t* tip;
  uint8_t* eyes;  // a bit per eye
  int16_t* course;  // cat_rig.tail_course, in hundredths
  uint8_t* whole;  // the symbol a speck of fur in the bow takes when it's made whole, 0 elsewhere
  uint8_t* patch;  // a tortie's patches on his body (cat_rig.body_patches): 1 patches, 2 big_patches
  int eye_count;
  int tail_length;
  int facing;
  int index;
  const frame_ref* ref;
} frame_data;

static int load_frame(const clip_ref* c, int f, frame_data* out) {
  const frame_ref* fr = &c->frames[f];
  out->d = (dims){c->w, c->h};
  out->n = c->w * c->h;
  const size_t n = (size_t)out->n;
  out->sym = malloc(n);
  out->part = malloc(n);
  out->tip = malloc(sizeof(int16_t) * n);
  out->eyes = malloc(n);
  out->course = malloc(sizeof(int16_t) * n);
  out->whole = malloc(n);
  out->patch = malloc(n);
  int16_t* tmp = malloc(sizeof(int16_t) * n);
  int ok = out->sym && out->part && out->tip && out->eyes && out->course && out->whole && out->patch && tmp &&
           decode8(&fr->sym, out->sym, out->n, tmp) && decode8(&fr->part, out->part, out->n, tmp) &&
           decode(&fr->tip, out->tip, out->n) && decode8(&fr->eyes, out->eyes, out->n, tmp) &&
           decode(&fr->course, out->course, out->n) && decode8(&fr->whole, out->whole, out->n, tmp) &&
           decode8(&fr->patch, out->patch, out->n, tmp);
  free(tmp);
  out->eye_count = fr->eye_count;
  out->tail_length = fr->tail_length;
  out->facing = fr->facing;
  out->index = f;
  out->ref = fr;
  return ok;
}

static void free_frame(frame_data* f) {
  free(f->sym);
  free(f->part);
  free(f->tip);
  free(f->eyes);
  free(f->course);
  free(f->whole);
  free(f->patch);
}

static void eye_mask(const frame_data* f, int e, uint8_t* out) {
  for (int i = 0; i < f->n; i++) out[i] = (f->eyes[i] >> e) & 1;
}

// cat_rig.widen(sym, part, mask, n, steps), in place.
static void widen(dims d, uint8_t* sym, uint8_t* part, const uint8_t* mask, int n, const step* steps, int nsteps) {
  const int count = d.w * d.h;
  const size_t sz = (size_t)count;
  uint8_t* before = malloc(sz);
  memcpy(before, sym, sz);
  int32_t* deep0 = malloc(sizeof(int32_t) * sz);
  int32_t* deep1 = malloc(sizeof(int32_t) * sz);
  uint8_t* sil = calloc(sz, 1);
  for (int i = 0; i < count; i++) sil[i] = sym[i] != EMPTY;
  depth(d, sil, deep0);
  // Where it meets fur of another part it stays as drawn, when it grows (cat_rig.widen's joint).
  uint8_t* joint = calloc(sz, 1);
  if (n > 0) {
    for (int i = 0; i < count; i++) sil[i] = is_fur_part(part[i]) && !mask[i];
    dilate_steps(d, sil, joint, N4, 4);
  }
  uint8_t* now = malloc(sz);
  memcpy(now, mask, sz);
  uint8_t* changed = calloc(sz, 1);
  uint8_t* ring = malloc(sz);
  uint8_t* grown = malloc(sz);
  uint8_t* filled = malloc(sz);
  const int steps_n = n < 0 ? -n : n;
  for (int it = 0; it < steps_n; it++) {
    if (n > 0) {
      dilate_steps(d, now, grown, steps, nsteps);
      for (int i = 0; i < count; i++) ring[i] = grown[i] && sym[i] == EMPTY;
      memcpy(filled, part, sz);
      nearest_fill(d, filled, ring, now);
      for (int i = 0; i < count; i++)
        if (ring[i]) {
          part[i] = filled[i];
          sym[i] = OUTLINE;
          now[i] = 1;
        }
    } else {
      for (int i = 0; i < count; i++) sil[i] = sym[i] == EMPTY;
      dilate_steps(d, sil, grown, steps, nsteps);
      int left = 0;
      for (int i = 0; i < count; i++) {
        ring[i] = now[i] && grown[i];
        left |= now[i] && !ring[i];
      }
      if (!left) break;
      for (int i = 0; i < count; i++)
        if (ring[i]) {
          sym[i] = EMPTY;
          part[i] = 0;
          now[i] = 0;
        }
    }
    for (int i = 0; i < count; i++) changed[i] |= ring[i];
  }
  for (int i = 0; i < count; i++) sil[i] = sym[i] != EMPTY;
  depth(d, sil, deep1);
  uint8_t* zone = malloc(sz);
  dilate_r(d, changed, grown, steps_n + 3);
  for (int i = 0; i < count; i++) zone[i] = now[i] && grown[i] && is_fur_part(part[i]) && !joint[i];
  uint8_t* old = malloc(sz);
  for (int i = 0; i < count; i++) old[i] = mask[i] && (tone_of(before[i]) >= 0 || before[i] == OUTLINE);
  uint8_t* nearby = malloc(sz);
  dilate_r(d, changed, nearby, steps_n + 8);
  uint8_t* want = malloc(sz);
  uint8_t* have = malloc(sz);
  for (int level = 1; level <= 4; level++) {
    for (int i = 0; i < count; i++) {
      if (level < 4) {
        want[i] = zone[i] && deep1[i] == level;
        have[i] = old[i] && deep0[i] == level;
      } else {
        want[i] = zone[i] && deep1[i] >= 4 && (changed[i] || deep0[i] < 4);
        have[i] = old[i] && deep0[i] >= 4 && before[i] != OUTLINE;
      }
      have[i] = have[i] && nearby[i];
    }
    nearest_value(d, before, want, have, filled);
    for (int i = 0; i < count; i++)
      if (want[i]) sym[i] = filled[i];
  }
  free(before);
  free(deep0);
  free(deep1);
  free(sil);
  free(now);
  free(changed);
  free(ring);
  free(grown);
  free(filled);
  free(zone);
  free(joint);
  free(old);
  free(nearby);
  free(want);
  free(have);
}

// cat_rig.body_to_widen(part): his body less each run of it, along a row, of at most SLIVER
// pixels between his tail and the backdrop (the line past a tail lying down his haunch).
#define SLIVER 3
static void body_to_widen(dims d, const uint8_t* part, uint8_t* mask) {
  for (int y = 0; y < d.h; y++) {
    const uint8_t* row = part + y * d.w;
    uint8_t* out = mask + y * d.w;
    for (int x = 0; x < d.w; x++) out[x] = row[x] == CP_BODY;
    for (int x = 0; x < d.w;) {
      if (row[x] != CP_BODY) {
        x++;
        continue;
      }
      int end = x;
      while (end + 1 < d.w && row[end + 1] == CP_BODY) end++;
      const uint8_t before = x > 0 ? row[x - 1] : 0, after = end + 1 < d.w ? row[end + 1] : 0;
      if (end - x + 1 <= SLIVER && ((before == 0 && after == CP_TAIL) || (before == CP_TAIL && after == 0)))
        for (int i = x; i <= end; i++) out[i] = 0;
      x = end + 1;
    }
  }
}

#define POCKET 12       // pixels, at most
#define POCKET_REACH 5  // pixels: a patch of fur boxed in by line this near the other part's is line

// cat_rig.seal_pockets(sym, part), in place: each small patch of body or tail fur (4-connected, at
// most POCKET pixels, never its part's largest) that touches no fur but the other part's, or none,
// and lies within POCKET_REACH of the other part's fur is drawn as line.
static void seal_pockets(dims d, uint8_t* sym, const uint8_t* part) {
  const int count = d.w * d.h;
  const size_t sz = (size_t)count;
  uint8_t* fur = malloc(sz);
  for (int i = 0; i < count; i++) fur[i] = tone_of(sym[i]) >= 0;
  uint8_t* theirs = malloc(sz);
  uint8_t* near = malloc(sz);
  uint8_t* seal = calloc(sz, 1);
  int32_t* label = malloc(sizeof(int32_t) * sz);
  int32_t* stack = malloc(sizeof(int32_t) * sz);
  int* size = malloc(sizeof(int) * (sz + 1));
  int* reach = malloc(sizeof(int) * (sz + 1));  // within POCKET_REACH of the other part's fur
  int* other = malloc(sizeof(int) * (sz + 1));  // touches fur not the other part's
  const uint8_t sides[2][2] = {{CP_BODY, CP_TAIL}, {CP_TAIL, CP_BODY}};
  for (int s = 0; s < 2; s++) {
    const uint8_t mine = sides[s][0], them = sides[s][1];
    int any_theirs = 0;
    for (int i = 0; i < count; i++) {
      theirs[i] = fur[i] && part[i] == them;
      any_theirs |= theirs[i];
    }
    if (!any_theirs) continue;
    dilate_r(d, theirs, near, POCKET_REACH);
    memset(label, 0, sizeof(int32_t) * sz);
    int pieces = 0;
    for (int i = 0; i < count; i++) {
      if (!fur[i] || part[i] != mine || label[i]) continue;
      const int id = ++pieces;
      int top = 0, got = 0;
      reach[id] = other[id] = 0;
      stack[top++] = i;
      label[i] = id;
      while (top) {
        const int at = stack[--top], y = at / d.w, x = at % d.w;
        got++;
        reach[id] |= near[at];
        for (int k = 0; k < 4; k++) {
          const int ty = y + N4[k].dy, tx = x + N4[k].dx;
          if (ty < 0 || ty >= d.h || tx < 0 || tx >= d.w) continue;
          const int j = ty * d.w + tx;
          if (fur[j] && part[j] == mine) {
            if (!label[j]) {
              label[j] = id;
              stack[top++] = j;
            }
          } else if (fur[j] && !theirs[j]) {
            other[id] = 1;
          }
        }
      }
      size[id] = got;
    }
    int largest = 0;  // (the first met of the largest, as Python's stable sort keeps it first)
    for (int id = 1; id <= pieces; id++)
      if (!largest || size[id] > size[largest]) largest = id;
    for (int i = 0; i < count; i++) {
      const int id = label[i];
      if (id && id != largest && size[id] <= POCKET && reach[id] && !other[id]) seal[i] = 1;
    }
  }
  for (int i = 0; i < count; i++)
    if (seal[i]) sym[i] = OUTLINE;
  free(fur);
  free(theirs);
  free(near);
  free(seal);
  free(label);
  free(stack);
  free(size);
  free(reach);
  free(other);
}

#define STRAY 3  // cat_rig.STRAY

// cat_rig.trim_tail(frame, sym, part, n), in place.
static void trim_tail(const frame_data* f, uint8_t* sym, uint8_t* part, int n) {
  const int count = f->n;
  if (count <= 0) return;
  const size_t sz = (size_t)count;
  uint8_t* tail = malloc(sz);
  int has = 0;
  for (int i = 0; i < count; i++) has |= tail[i] = part[i] == CP_TAIL;
  if (!has || n <= 0) {
    free(tail);
    return;
  }
  int room = f->tail_length - 20;
  if (room < 0) room = 0;
  if (n > room) n = room;
  uint8_t* cut = malloc(sz);
  uint8_t* left = malloc(sz);
  uint8_t* near = malloc(sz);
  uint8_t* open = malloc(sz);
  for (int i = 0; i < count; i++) {
    cut[i] = tail[i] && f->tip[i] < n && f->tip[i] >= 0;
    left[i] = tail[i] && !cut[i];
    near[i] = left[i] && f->tip[i] < n + 9;
  }
  opening(f->d, left, open, 4);
  for (int i = 0; i < count; i++) {
    cut[i] = cut[i] || (near[i] && !open[i]);
    left[i] = tail[i] && !cut[i];
  }
  dilate_steps(f->d, cut, open, N8, 8);
  for (int i = 0; i < count; i++)
    if (cut[i]) {
      sym[i] = EMPTY;
      part[i] = 0;
    }
  for (int i = 0; i < count; i++)
    if (left[i] && open[i]) sym[i] = OUTLINE;
  // A piece of line no more than STRAY pixels that the cut stranded goes with it.
  const dims d = f->d;
  for (int i = 0; i < count; i++) {
    if (!open[i] || sym[i] == EMPTY) continue;
    int piece[STRAY + 9], got = 1, at = 0;
    piece[0] = i;
    while (at < got && got <= STRAY) {
      const int y = piece[at] / d.w, x = piece[at] % d.w;
      at++;
      for (int k = 0; k < 8; k++) {
        const int ty = y + N8[k].dy, tx = x + N8[k].dx;
        if (ty < 0 || ty >= d.h || tx < 0 || tx >= d.w) continue;
        const int j = ty * d.w + tx;
        int seen = sym[j] == EMPTY;
        for (int q = 0; q < got && !seen; q++) seen = piece[q] == j;
        if (!seen) piece[got++] = j;
      }
    }
    if (got > STRAY) continue;
    int line = 1;
    for (int q = 0; q < got; q++) line &= sym[piece[q]] == OUTLINE;
    if (line)
      for (int q = 0; q < got; q++) {
        sym[piece[q]] = EMPTY;
        part[piece[q]] = 0;
      }
  }
  free(tail);
  free(cut);
  free(left);
  free(near);
  free(open);
}

static int cmp_int(const void* a, const void* b) { return *(const int*)a - *(const int*)b; }

// cat_rig.restyle_eyes(frame, sym, part, style, tallest), in place.
static void restyle_eyes(const frame_data* f, uint8_t* sym, uint8_t* part, int style, int tallest) {
  if (style == CP_EYES_ROUND) return;
  const dims d = f->d;
  const int count = f->n;
  const size_t sz = (size_t)count;
  uint8_t* fur = malloc(sz);
  for (int i = 0; i < count; i++) fur[i] = is_fur_part(part[i]) && tone_of(sym[i]) >= 0;
  uint8_t* e = malloc(sz);
  uint8_t* pupil = malloc(sz);
  uint8_t* to_fur = malloc(sz);
  uint8_t* whole = malloc(sz);
  uint8_t* keep = malloc(sz);
  uint8_t* near = malloc(sz);
  int* xs = malloc(sizeof(int) * sz);
  for (int k = 0; k < f->eye_count; k++) {
    eye_mask(f, k, e);
    int y0 = d.h, y1 = -1, x0 = d.w, x1 = -1;
    for (int i = 0; i < count; i++)
      if (e[i]) {
        const int y = i / d.w, x = i % d.w;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
      }
    int pupils = 0;
    for (int i = 0; i < count; i++) pupils += pupil[i] = e[i] && part[i] == CP_PUPIL && sym[i] == OUTLINE;
    memset(to_fur, 0, sz);
    if (style == CP_EYES_WIDE && pupils) {
      for (int y = 0; y < d.h; y++)
        for (int x = 0; x < d.w; x++) {
          const int i = y * d.w + x;
          const int g = ((x - 1 >= 0 && pupil[i - 1]) || (x + 1 < d.w && pupil[i + 1])) && e[i];
          near[i] = (uint8_t)g;
        }
      for (int i = 0; i < count; i++)
        if (near[i]) {
          sym[i] = OUTLINE;
          part[i] = CP_PUPIL;
        }
    } else if (style == CP_EYES_SLIT && pupils) {
      int top = d.h, bottom = -1, nx = 0;
      for (int i = 0; i < count; i++) {
        whole[i] = e[i] && part[i] == CP_PUPIL;
        if (whole[i]) {
          const int y = i / d.w;
          if (y < top) top = y;
          if (y > bottom) bottom = y;
        }
        if (pupil[i]) xs[nx++] = i % d.w;
      }
      qsort(xs, (size_t)nx, sizeof(int), cmp_int);
      const int mid = nx % 2 ? xs[nx / 2] : (xs[nx / 2 - 1] + xs[nx / 2]) / 2;  // int(np.median(...))
      int ends = (int)rint((bottom - top + 1) * 0.2);
      if (ends < 1) ends = 1;
      memset(keep, 0, sz);
      for (int y = top; y <= bottom; y++) keep[y * d.w + mid] = 1;
      if (mid + 1 < d.w)
        for (int y = top + ends; y < bottom + 1 - ends; y++) keep[y * d.w + mid + 1] = 1;
      for (int y = 0; y < d.h; y++)
        for (int x = 0; x < d.w; x++) {
          const int i = y * d.w + x;
          const int shiftedWhole = x - 1 >= 0 && whole[i - 1];
          keep[i] = keep[i] && (whole[i] || (shiftedWhole && e[i]));
        }
      for (int i = 0; i < count; i++)
        if (whole[i] && !keep[i]) {
          sym[i] = 'w';
          part[i] = CP_EYE;
        }
      for (int i = 0; i < count; i++)
        if (keep[i]) {
          sym[i] = OUTLINE;
          part[i] = CP_PUPIL;
        }
    } else if (style == CP_EYES_SPARKLE && pupils) {
      int pmin = d.h, pmax = -1;
      for (int i = 0; i < count; i++)
        if (pupil[i]) {
          const int y = i / d.w;
          if (y < pmin) pmin = y;
          if (y > pmax) pmax = y;
        }
      if (pmax - pmin >= 4) {
        for (int dy = 1; dy <= 2; dy++) {
          const int y = pmin + dy;
          for (int x = 0; x < d.w; x++)
            if (pupil[y * d.w + x]) {
              sym[y * d.w + x] = 'w';
              part[y * d.w + x] = CP_EYE;
              break;
            }
        }
      }
    } else if (style == CP_EYES_SLEEPY) {
      const int lid = (int)rint((y0 + y1) / 2.0 - tallest * 0.12);
      if (y0 <= lid && lid < y1) {
        for (int i = 0; i < count; i++) {
          const int y = i / d.w;
          const int on_line = e[i] && y == lid;
          to_fur[i] = e[i] && y <= lid && !on_line;
          if (on_line) {
            sym[i] = OUTLINE;
            part[i] = CP_HEAD;
          }
        }
      }
    }
    if (any(to_fur, count)) {
      dilate_r(d, e, near, 4);
      for (int i = 0; i < count; i++) whole[i] = fur[i] && near[i];
      memcpy(keep, sym, sz);
      nearest_fill(d, keep, to_fur, whole);
      for (int i = 0; i < count; i++)
        if (to_fur[i]) {
          sym[i] = keep[i];
          part[i] = CP_HEAD;
        }
    }
  }
  free(fur);
  free(e);
  free(pupil);
  free(to_fur);
  free(whole);
  free(keep);
  free(near);
  free(xs);
}

static int reshape(const cp_rig* rig, int clip, const frame_data* f, const cp_cat* cat, uint8_t* sym, uint8_t* part) {
  const clip_ref* c = &rig->clips[clip];
  // A local count: sym and part are bytes, so to the compiler a write to them could change f->n.
  const int count = f->n;
  if (count <= 0) return 1;
  memcpy(sym, f->sym, (size_t)count);
  memcpy(part, f->part, (size_t)count);
  // cat_rig.whole_bow(): the specks of his near-black fur drawn inside the bow become the bow's.
  if (cat->bow_whole)
    for (int i = 0; i < count; i++)
      if (f->whole[i]) {
        sym[i] = f->whole[i];
        part[i] = CP_BOW;
      }
  if (cat->tail_trim) trim_tail(f, sym, part, cat->tail_trim);
  uint8_t* mask = malloc((size_t)count);
  if (cat->tail) {
    for (int i = 0; i < count; i++) mask[i] = part[i] == CP_TAIL;
    widen(f->d, sym, part, mask, cat->tail, N4, 4);
  }
  if (cat->body) {
    body_to_widen(f->d, part, mask);
    widen(f->d, sym, part, mask, cat->body, SIDEWAYS, 2);
  }
  if (cat->bow_whole || cat->tail || cat->body) seal_pockets(f->d, sym, part);  // (not Waymond as drawn)
  free(mask);
  restyle_eyes(f, sym, part, cat->eye_style, c->tallest_eye);
  return 1;
}

int cp_shape(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* sym, uint8_t* part) {
  if (!rig || clip < 0 || clip >= rig->clip_count || frame < 0 || frame >= rig->clips[clip].frame_count) return 1;
  frame_data f;
  if (!load_frame(&rig->clips[clip], frame, &f)) {
    free_frame(&f);
    return 1;
  }
  reshape(rig, clip, &f, cat, sym, part);
  free_frame(&f);
  return 0;
}

// ------------------------------------------------------------------------------------- markings
//
// cat_rig.marking(): where each of a cat's markings falls on its own shape (sym and part as
// reshape() redraws them). What the cat doesn't change is the rig's, from the bake: where the face
// sits in each frame (its pose on the clip's mean head), the tail's measure from its tip, where
// the tail leaves him, and the splotches each seed lays out on the clip. The rest is worked out
// here, on the cat's own shape.

#define SHORT_SOCK 8
#define LONG_SOCK 22
#define LEG_WIDTH 15
#define NOSE_MAX 24
#define EAR_RIM 5
#define NECK_BELOW 8
#define NECK_FROM 20
#define PROFILE_REACH 60
#define PI 3.141592653589793  // numpy's pi

// Python's % on integers: the sign of the divisor.
static int pymod(int a, int n) {
  const int m = a % n;
  return m < 0 ? m + n : m;
}

// numpy's round: halves to even.
static int round_even(double v) { return (int)nearbyint(v); }

typedef struct {
  dims d;
  int n;
  const clip_ref* clip;
  const frame_data* f;
  const uint8_t* sym;
  const uint8_t* part;
  // face_place(), worked out the first time a marking needs it
  int placed;
  double *up, *across, *seen, *near_nose;
  uint8_t* face;
  // along_tail() in hundredths, likewise
  int32_t* along;
  // Side on, laid out for the side of his face the clip doesn't show (cp_cat.far_side)
  int far_side;
  // How much shorter his tail is drawn (cp_cat.tail_trim): tail markings count from its new tip
  int trim;
} mark_ctx;

static void free_ctx(mark_ctx* m) {
  free(m->up);
  free(m->across);
  free(m->seen);
  free(m->near_nose);
  free(m->face);
  free(m->along);
}

static int is_head(uint8_t p) { return p == CP_HEAD || p == CP_EAR; }

// cat_rig.components(mask) with N8: its pieces, largest first, ties in the order a row-by-row
// scan meets them. label[i] is the piece's place in that order plus 1 (0 outside the mask); sizes
// and the order are returned. The caller frees *order and *sizes.
static int components(dims d, const uint8_t* mask, int32_t* label, int** order, int** sizes) {
  const int n = d.w * d.h;
  int32_t* stack = malloc(sizeof(int32_t) * (size_t)n);
  int* size = malloc(sizeof(int) * (size_t)(n + 1));
  int count = 0;
  memset(label, 0, sizeof(int32_t) * (size_t)n);
  for (int i = 0; i < n; i++) {
    if (!mask[i] || label[i]) continue;
    const int id = ++count;
    int top = 0, got = 0;
    stack[top++] = i;
    label[i] = id;
    while (top) {
      const int at = stack[--top], y = at / d.w, x = at % d.w;
      got++;
      for (int k = 0; k < 8; k++) {
        const int ty = y + N8[k].dy, tx = x + N8[k].dx;
        if (ty < 0 || ty >= d.h || tx < 0 || tx >= d.w) continue;
        const int j = ty * d.w + tx;
        if (mask[j] && !label[j]) {
          label[j] = id;
          stack[top++] = j;
        }
      }
    }
    size[id] = got;
  }
  // Largest first, a stable sort (Python's sorted) over the order they were met in.
  int* ord = malloc(sizeof(int) * (size_t)(count + 1));
  for (int k = 0; k < count; k++) ord[k] = k + 1;
  for (int a = 1; a < count; a++) {
    const int v = ord[a];
    int b = a - 1;
    while (b >= 0 && size[ord[b]] < size[v]) {
      ord[b + 1] = ord[b];
      b--;
    }
    ord[b + 1] = v;
  }
  free(stack);
  *order = ord;
  *sizes = size;
  return count;
}

// cat_rig.centroid() of the pixels labelled id.
static void centroid_of(dims d, const int32_t* label, int id, double* cy, double* cx) {
  long sy = 0, sx = 0, n = 0;
  for (int i = 0; i < d.w * d.h; i++)
    if (label[i] == id) {
      sy += i / d.w;
      sx += i % d.w;
      n++;
    }
  *cy = n ? (double)sy / (double)n : 0;
  *cx = n ? (double)sx / (double)n : 0;
}

// cat_rig.profile_back(sym, part, fwd): side on, how many steps each pixel is back from the front
// of him, looking along fwd. Whiskers don't count as him.
static void profile_back(dims d, const uint8_t* sym, const uint8_t* part, const double* fwd, int32_t* out) {
  for (int y = 0; y < d.h; y++)
    for (int x = 0; x < d.w; x++) {
      int back = PROFILE_REACH;
      for (int s = 1; s <= PROFILE_REACH; s++) {
        int ty = round_even((double)y + fwd[0] * s), tx = round_even((double)x + fwd[1] * s);
        ty = ty < 0 ? 0 : ty >= d.h ? d.h - 1 : ty;
        tx = tx < 0 ? 0 : tx >= d.w ? d.w - 1 : tx;
        const int j = ty * d.w + tx;
        if (!(sym[j] != EMPTY && part[j] != CP_WHISKER)) {
          back = s - 1;
          break;
        }
      }
      out[y * d.w + x] = back;
    }
}

// cat_rig.face_place(): where each pixel is on his face, steady through the clip.
static int face_place(mark_ctx* m) {
  if (m->placed) return 1;
  const dims d = m->d;
  const int n = m->n;
  const size_t sz = (size_t)n;
  const clip_ref* c = m->clip;
  const frame_ref* fr = m->f->ref;
  const uint8_t* part = m->part;
  m->up = malloc(sizeof(double) * sz);
  m->across = malloc(sizeof(double) * sz);
  m->seen = malloc(sizeof(double) * sz);
  m->near_nose = malloc(sizeof(double) * sz);
  m->face = malloc(sz);
  if (!m->up || !m->across || !m->seen || !m->near_nose || !m->face) return 0;
  for (int y = 0; y < d.h; y++)
    for (int x = 0; x < d.w; x++) {
      const int i = y * d.w + x;
      const double py = (double)y - fr->shift[0], px = (double)x - fr->shift[1];
      const double qy = fr->m[0] * py + fr->m[1] * px - c->middle[0];
      const double qx = fr->m[2] * py + fr->m[3] * px - c->middle[1];
      m->up[i] = qy * c->up[0] + qx * c->up[1];
      m->across[i] = qx * -c->up[0] + qy * c->up[1];
      m->near_nose[i] = hypot(((double)y - fr->nose[0] - 2) / 7.5, ((double)x - fr->nose[1]) / 10.5);
    }
  if (!c->facing) {
    for (int i = 0; i < n; i++) {
      const double up = m->up[i], across = m->across[i];
      m->seen[i] = across;
      m->face[i] = is_head(part[i]) && (part[i] == CP_EAR || (fabs(across) <= 32 && up >= -30 && up <= 46) ||
                                        (fabs(across) <= 46 && up > 0 && up <= 70));
    }
    m->placed = 1;
    return 1;
  }
  // Side on: across as seen from the front, from how far back of his profile a pixel is.
  int32_t* back = malloc(sizeof(int32_t) * sz);
  int32_t* label = malloc(sizeof(int32_t) * sz);
  uint8_t* mask = malloc(sz);
  uint8_t* grown = malloc(sz);
  if (!back || !label || !mask || !grown) {
    free(back);
    free(label);
    free(mask);
    free(grown);
    return 0;
  }
  profile_back(d, m->sym, part, fr->fwd, back);
  for (int i = 0; i < n; i++) m->seen[i] = (double)(-c->facing * back[i]) * c->side_scale;
  // His far ear, the one further forward: its fur round its pink, from where the pink starts.
  for (int i = 0; i < n; i++) mask[i] = part[i] == CP_INNER_EAR;
  int *order, *sizes;
  const int count = components(d, mask, label, &order, &sizes);
  int inner[2], got = 0;
  for (int k = 0; k < count && got < 2; k++)
    if (sizes[order[k]] > NOSE_MAX) inner[got++] = order[k];
  if (got == 2) {
    double cy[2], cx[2];
    for (int k = 0; k < 2; k++) centroid_of(d, label, inner[k], &cy[k], &cx[k]);
    const double ahead0 = cy[0] * fr->fwd[0] + cx[0] * fr->fwd[1], ahead1 = cy[1] * fr->fwd[0] + cx[1] * fr->fwd[1];
    const int k = ahead1 > ahead0 ? 1 : 0;
    const int far = inner[k];
    double lowest = INFINITY;
    for (int i = 0; i < n; i++) {
      mask[i] = label[i] == far;
      if (mask[i] && m->up[i] < lowest) lowest = m->up[i];
    }
    dilate_r(d, mask, grown, 4);
    for (int y = 0; y < d.h; y++)
      for (int x = 0; x < d.w; x++) {
        const int i = y * d.w + x;
        const int tip = part[i] == CP_EAR && hypot(y - cy[k], x - cx[k]) < hypot(y - cy[1 - k], x - cx[1 - k]);
        if (((grown[i] && is_head(part[i])) || tip) && m->up[i] >= lowest) m->seen[i] = c->facing * 20.0;
      }
  }
  free(order);
  free(sizes);
  for (int i = 0; i < n; i++) mask[i] = part[i] == CP_INNER_EAR;
  dilate_r(d, mask, grown, EAR_RIM);
  for (int i = 0; i < n; i++) {
    const double up = m->up[i], across = m->across[i];
    const int hd = is_head(part[i]);
    int face = hd && (part[i] == CP_EAR || (fabs(across) <= 32 && up >= -30 && up <= 70));
    face = face && (part[i] == CP_EAR || across * c->facing >= 0 || hypot(across, up) <= c->head_back + 1);
    m->face[i] = face || (hd && grown[i] && up > 0);
  }
  if (m->far_side)
    for (int i = 0; i < n; i++) m->seen[i] = -m->seen[i];
  free(back);
  free(label);
  free(mask);
  free(grown);
  m->placed = 1;
  return 1;
}

// cat_rig.along_tail(): the frame's tail measure on the cat's tail (a thicker tail's new pixels
// take the nearest's), in hundredths; -100 off the tail.
static int along_tail(mark_ctx* m) {
  if (m->along) return 1;
  const int n = m->n;
  m->along = malloc(sizeof(int32_t) * (size_t)n);
  if (!m->along) return 0;
  int any_course = 0;
  for (int i = 0; i < n; i++) any_course |= m->f->course[i] >= 0;
  int lost = 0, have = 0;
  for (int i = 0; i < n; i++) {
    m->along[i] = !any_course || m->part[i] != CP_TAIL ? -100 : m->f->course[i];
    lost += m->part[i] == CP_TAIL && m->along[i] < 0;
    have += m->along[i] >= 0;
  }
  if (!any_course || !lost || !have) {
    // With nothing to take from, a lost pixel keeps nearest_value's fill: 0.
    if (any_course)
      for (int i = 0; i < n; i++)
        if (m->part[i] == CP_TAIL && m->along[i] < 0) m->along[i] = 0;
    return 1;
  }
  int32_t* hy = malloc(sizeof(int32_t) * (size_t)have);
  int32_t* hx = malloc(sizeof(int32_t) * (size_t)have);
  int32_t* hv = malloc(sizeof(int32_t) * (size_t)have);
  if (!hy || !hx || !hv) {
    free(hy);
    free(hx);
    free(hv);
    return 0;
  }
  int k = 0;
  for (int i = 0; i < n; i++)
    if (m->along[i] >= 0) {
      hy[k] = i / m->d.w;
      hx[k] = i % m->d.w;
      hv[k] = m->along[i];
      k++;
    }
  for (int i = 0; i < n; i++) {
    if (m->part[i] != CP_TAIL || m->along[i] >= 0) continue;
    const long y = i / m->d.w, x = i % m->d.w;
    long best = -1;
    int pick = 0;
    for (int j = 0; j < have; j++) {
      const long dy = y - hy[j], dx = x - hx[j], dd = dy * dy + dx * dx;
      if (best < 0 || dd < best) {
        best = dd;
        pick = j;
      }
    }
    m->along[i] = hv[pick];
  }
  free(hy);
  free(hx);
  free(hv);
  return 1;
}

// cat_rig.fur_of(): where a patch on his body may lie.
static void fur_of(const mark_ctx* m, uint8_t* out) {
  const clip_ref* c = m->clip;
  const frame_ref* fr = m->f->ref;
  for (int y = 0; y < m->d.h; y++)
    for (int x = 0; x < m->d.w; x++) {
      const int i = y * m->d.w + x;
      const uint8_t p = m->part[i];
      if (p == CP_BODY || !(c->flags & BENDS)) {
        out[i] = p == CP_BODY;
        continue;
      }
      const double dy = (double)y - fr->mid[0], dx = (double)x - fr->mid[1];
      const double rise = dy * fr->up[0] + dx * fr->up[1];
      const double ahead = (dx * -fr->up[0] + dy * fr->up[1]) * c->facing;
      out[i] = p == CP_HEAD && rise < -NECK_BELOW && ahead < 5 && hypot(dy, dx) > NECK_FROM;
    }
}

// cat_rig.hashed(seed, k, n).
static double hashed(int64_t seed, int64_t k, int64_t n) {
  uint32_t v = (uint32_t)(k * 374761393 + seed * 668265263 + n * 1442695041 + 12345);
  v = (v ^ (v >> 13)) * 1274126177u;
  return (double)((v ^ (v >> 16)) & 0xFFFF) / 0xFFFF;
}

// A splotch's patch (cat_rig.spot_shape), marked round (cy, cx).
static void put_spot(dims d, double r, double turn, int form, int cy, int cx, uint8_t* out) {
  const int reach = (int)ceil(r * 1.6) + 1;
  double ay[3], ax[3], rr[3];
  for (int k = 0; k < 3; k++) {
    const double a = turn + k * 2.1 + (hashed(form, k, 7) - 0.5) * 1.2;
    const double dist = 0.55 + 0.3 * hashed(form, k, 8), rad = 0.45 + 0.3 * hashed(form, k, 9);
    ay[k] = sin(a) * r * dist;
    ax[k] = cos(a) * r * dist;
    rr[k] = (r * rad) * (r * rad);
  }
  for (int dy = -reach; dy <= reach; dy++)
    for (int dx = -reach; dx <= reach; dx++) {
      int in = (double)(dy * dy + dx * dx) <= r * r;
      for (int k = 0; k < 3 && !in; k++) {
        const double ey = dy - ay[k], ex = dx - ax[k];
        in = ey * ey + ex * ex <= rr[k];
      }
      const int y = cy + dy, x = cx + dx;
      if (in && y >= 0 && y < d.h && x >= 0 && x < d.w) out[y * d.w + x] = 1;
    }
}

// cat_rig.spots_on(): the patches the bake holds for this seed, where they fall in this frame.
static void spots_on(const mark_ctx* m, int kind, int seed, int beside, uint8_t* out) {
  memset(out, 0, (size_t)m->n);
  const clip_ref* c = m->clip;
  const uint8_t* p = c->sets;
  const size_t each = 20 + 4 * (size_t)c->frame_count;
  for (int s = 0; s < c->set_count; s++) {
    const int k = p[0], sd = (int16_t)(p[1] | p[2] << 8), bs = (int16_t)(p[3] | p[4] << 8), count = p[5];
    p += 6;
    if (k == kind && sd == seed && bs == beside) {
      for (int j = 0; j < count; j++) {
        reader r = {p + j * each, p + (j + 1) * each, 0};
        const double radius = f64(&r), turn = f64(&r);
        const int form = (int)u32(&r);
        take(&r, 4 * (size_t)m->f->index);
        const int cy = i16(&r), cx = i16(&r);
        put_spot(m->d, radius, turn, form, cy, cx, out);
      }
      return;
    }
    p += (size_t)count * each;
  }
}

// cat_rig.lattice(u, v, cell, seed)'s knot, and the noise itself at (u, v).
static double knot(int64_t i, int64_t j, int64_t seed) {
  uint32_t v = (uint32_t)(i * 374761393 + j * 668265263 + seed * 1442695041);
  v = (v ^ (v >> 13)) * 1274126177u;
  return (double)((v ^ (v >> 16)) & 0xFFFF) / 0xFFFF;
}

static double lattice(double u, double v, int cell, long seed) {
  const long iu = (long)floor(u / cell), iv = (long)floor(v / cell);
  double fu = u / cell - (double)iu, fv = v / cell - (double)iv;
  fu = fu * fu * (3 - 2 * fu);
  fv = fv * fv * (3 - 2 * fv);
  return ((knot(iu, iv, seed) * (1 - fu) + knot(iu + 1, iv, seed) * fu) * (1 - fv) +
          (knot(iu, iv + 1, seed) * (1 - fu) + knot(iu + 1, iv + 1, seed) * fu) * fv);
}

// cat_rig.splotches(dy, dx, cell, seed, small, large, keep) for face_spots: blobs scattered over
// the plane (up, across seen), each where it falls. Only pixels with want set are worked out.
static void scattered(const mark_ctx* m, const double* dyv, const double* dxv, int cell, long seed, double small,
                      double large, double keep, const uint8_t* want, uint8_t* out) {
  const int n = m->n;
  double lo_y = INFINITY, hi_y = -INFINITY, lo_x = INFINITY, hi_x = -INFINITY;
  for (int i = 0; i < n; i++) {
    lo_y = fmin(lo_y, dyv[i]);
    hi_y = fmax(hi_y, dyv[i]);
    lo_x = fmin(lo_x, dxv[i]);
    hi_x = fmax(hi_x, dxv[i]);
  }
  memset(out, 0, (size_t)n);
  const double reach = large * 2;
  const long i0 = (long)floor((lo_y - reach) / cell), i1 = (long)floor((hi_y + reach) / cell);
  const long j0 = (long)floor((lo_x - reach) / cell), j1 = (long)floor((hi_x + reach) / cell);
#define SKNOT(i, j, k) knot((i), (j), seed * 31 + (k))
  for (long i = i0; i <= i1; i++)
    for (long j = j0; j <= j1; j++) {
      if (SKNOT(i, j, 0) >= keep) continue;
      const double cy = (i + 0.2 + 0.6 * SKNOT(i, j, 1)) * cell, cx = (j + 0.2 + 0.6 * SKNOT(i, j, 2)) * cell;
      const double r = small + (large - small) * SKNOT(i, j, 3);
      const double turn = SKNOT(i, j, 4) * 2 * PI;
      const double oy = sin(turn) * r * 0.8, ox = cos(turn) * r * 0.8, r2 = (r * 0.72) * (r * 0.72);
      for (int p = 0; p < n; p++) {
        if (!want[p] || out[p]) continue;
        const double ay = dyv[p] - cy, ax = dxv[p] - cx;
        const double by = dyv[p] - cy - oy, bx = dxv[p] - cx - ox;
        out[p] = ay * ay + ax * ax <= r * r || by * by + bx * bx <= r2;
      }
    }
#undef SKNOT
}

// cat_rig.edge_runs(inside): sideways, the nearer of the runs left and right; and up.
static void edge_runs(dims d, const uint8_t* inside, int32_t* side, int32_t* above) {
  for (int y = 0; y < d.h; y++) {
    int run = 0;
    for (int x = 0; x < d.w; x++) {
      run = inside[y * d.w + x] ? run + 1 : 0;
      side[y * d.w + x] = run;
    }
    run = 0;
    for (int x = d.w - 1; x >= 0; x--) {
      run = inside[y * d.w + x] ? run + 1 : 0;
      if (run < side[y * d.w + x]) side[y * d.w + x] = run;
    }
  }
  for (int x = 0; x < d.w; x++) {
    int run = 0;
    for (int y = 0; y < d.h; y++) {
      run = inside[y * d.w + x] ? run + 1 : 0;
      above[y * d.w + x] = run;
    }
  }
}

// cat_rig.edge_runs_lr(inside): the width of the run along its row that each pixel is in.
static void row_runs(dims d, const uint8_t* inside, int32_t* width) {
  for (int y = 0; y < d.h; y++) {
    int x = 0;
    while (x < d.w) {
      if (!inside[y * d.w + x]) {
        width[y * d.w + x++] = 0;
        continue;
      }
      int end = x;
      while (end < d.w && inside[y * d.w + end]) end++;
      for (int k = x; k < end; k++) width[y * d.w + k] = end - x;
      x = end;
    }
  }
}

static int named(const cp_marking* mk, const char* name) { return strcmp(mk->name, name) == 0; }

// Where the marking falls: out (a mask the frame's size); nothing for a name the rig doesn't have.
// 0 when memory ran out.
static int marking(mark_ctx* m, const cp_marking* mk, uint8_t* out) {
  const dims d = m->d;
  const int n = m->n;
  const size_t sz = (size_t)n;
  const uint8_t* sym = m->sym;
  const uint8_t* part = m->part;
  const frame_ref* fr = m->f->ref;
  memset(out, 0, sz);
  if (named(mk, "socks") || named(mk, "long_socks")) {
    int ground = -1;
    for (int i = 0; i < n; i++)
      if (part[i] == CP_BODY) ground = i / d.w;
    if (ground < 0 || (m->clip->flags & LYING)) return 1;
    for (int i = 0; i < n; i++) out[i] = part[i] == CP_BODY && i / d.w > ground - SHORT_SOCK;
    if (named(mk, "socks")) return 1;
    // Long socks climb his legs, not his haunches: only where he is leg-wide, on him as drawn
    // (a wider cat's legs run together); the fur a wider cat gains beside a leg is the leg's.
    const uint8_t* dsym = m->f->sym;
    const uint8_t* dpart = m->f->part;
    uint8_t* fur = malloc(sz);
    uint8_t* legs = malloc(sz);
    uint8_t* open = malloc(sz);
    int32_t* width = malloc(sizeof(int32_t) * sz);
    if (!fur || !legs || !open || !width) {
      free(fur);
      free(legs);
      free(open);
      free(width);
      return 0;
    }
    for (int i = 0; i < n; i++) fur[i] = dpart[i] == CP_BODY && dsym[i] != OUTLINE;
    row_runs(d, fur, width);
    for (int i = 0; i < n; i++) legs[i] = dpart[i] == CP_BODY && i / d.w > ground - LONG_SOCK && width[i] <= LEG_WIDTH;
    opening(d, legs, open, 2);
    for (int i = 0; i < n; i++) legs[i] = legs[i] && open[i];
    for (int more = 1; more;) {  // along the row, through all the fur he grew there
      more = 0;
      memcpy(open, legs, sz);
      for (int i = 0; i < n; i++) {
        const int x = i % d.w;
        if (!open[i] && part[i] == CP_BODY && dpart[i] != CP_BODY &&
            ((x > 0 && open[i - 1]) || (x < d.w - 1 && open[i + 1]))) {
          legs[i] = 1;
          more = 1;
        }
      }
    }
    for (int i = 0; i < n; i++) out[i] = out[i] || (part[i] == CP_BODY && legs[i]);
    // cat_rig.fill_down(): body between two sock pixels in a column, all body, is sock too.
    for (int x = 0; x < d.w; x++) {
      int last = -1;  // the last sock pixel met down this stretch of body
      for (int y = 0; y < d.h; y++) {
        const int i = y * d.w + x;
        if (part[i] != CP_BODY) {
          last = -1;
        } else if (out[i]) {
          for (int k = last + 1; last >= 0 && k < y; k++) out[k * d.w + x] = 1;
          last = y;
        }
      }
    }
    free(fur);
    free(legs);
    free(open);
    free(width);
    return 1;
  }
  if (named(mk, "tail_top") || named(mk, "tail_band") || named(mk, "tail_part") || named(mk, "tail_tip") ||
      named(mk, "rings")) {
    if (!along_tail(m)) return 0;
    // cat_rig.trim_shift(): a short tail is measured from its new tip (in hundredths).
    const int left = m->f->tail_length - 20 > 0 ? m->f->tail_length - 20 : 0;
    const int shift = m->trim > 0 ? (m->trim < left ? m->trim : left) * 100 : 0;
    int32_t* along = malloc(sizeof(int32_t) * sz);
    if (!along) return 0;
    for (int i = 0; i < n; i++)
      along[i] = shift && m->along[i] >= 0 ? (m->along[i] - shift > 0 ? m->along[i] - shift : 0) : m->along[i];
    if (named(mk, "tail_top")) {
      const int top = mk->a ? mk->a : m->clip->tail_top;
      // the same share of what is left of a short tail
      const int scaled = m->trim && m->clip->tail_usual > 0;
      const double share = scaled ? (double)top * (m->clip->tail_usual - m->trim) / m->clip->tail_usual : top;
      for (int i = 0; i < n; i++)
        out[i] = part[i] == CP_TAIL && along[i] >= 0 && (scaled ? along[i] / 100.0 < share : along[i] < top * 100);
    } else if (named(mk, "tail_band")) {
      if (mk->b < 1) {
        free(along);
        return 1;
      }
      int reach = INT_MIN;
      for (int i = 0; i < n; i++)
        if (along[i] > reach) reach = along[i];
      const int last = reach >= 0 ? reach / 1000 : -1;
      const int join = last >= 1 && reach - last * 1000 < 500;
      for (int i = 0; i < n; i++) {
        int band = along[i] >= 0 ? along[i] / 1000 : 0;
        if (join && along[i] >= last * 1000) band = last - 1;
        if (along[i] < 0) band = -1;
        out[i] = part[i] == CP_TAIL && pymod(band, mk->b) == mk->a;
      }
    } else if (named(mk, "tail_part")) {
      // The a-th of b equal lengths of his tail from the tip, cut off its usual length in the clip;
      // the last runs to wherever its root is.
      if (mk->b < 1) {
        free(along);
        return 1;
      }
      const double cut = (m->clip->tail_usual - m->trim) / mk->b;
      for (int i = 0; i < n; i++) {
        if (part[i] != CP_TAIL || along[i] < 0) continue;
        double k = floor((double)along[i] / 100.0 / (cut > 1 ? cut : 1));
        if (k > mk->b - 1) k = mk->b - 1;
        out[i] = k == mk->a;
      }
    } else if (named(mk, "tail_tip")) {
      for (int i = 0; i < n; i++) out[i] = part[i] == CP_TAIL && along[i] >= 0 && along[i] < 1100;
    } else {
      for (int i = 0; i < n; i++) out[i] = part[i] == CP_TAIL && along[i] >= 0 && (along[i] + 900) % 1200 < 400;
    }
    free(along);
    return 1;
  }
  if (named(mk, "rump")) {
    if (!(fr->has & HAS_RUMP)) return 1;
    for (int i = 0; i < n; i++) {
      const int dy = i / d.w - fr->rump[0], dx = i % d.w - fr->rump[1];
      out[i] = part[i] == CP_BODY && dy * dy + dx * dx <= 225;
    }
    return 1;
  }
  if (named(mk, "bib")) {
    if (!(fr->has & HAS_BOW)) return 1;
    const double cy = fr->bow[0] + 9, cx = fr->bow[1] - 2 * m->f->facing;
    for (int i = 0; i < n; i++) {
      const double ty = ((double)(i / d.w) - cy) / 13, tx = ((double)(i % d.w) - cx) / 9;
      out[i] = part[i] == CP_BODY && ty * ty + tx * tx <= 1;
    }
    return 1;
  }
  if (named(mk, "tail")) {
    for (int i = 0; i < n; i++) out[i] = part[i] == CP_TAIL;
    return 1;
  }
  if (named(mk, "ears")) {
    for (int i = 0; i < n; i++) out[i] = part[i] == CP_EAR;
    return 1;
  }
  if (!(fr->has & HAS_FACE)) return 1;
  if (!face_place(m)) return 0;
  const double *up = m->up, *across = m->across, *seen = m->seen, *near_nose = m->near_nose;
  const uint8_t* face = m->face;
  if (named(mk, "muzzle")) {
    for (int i = 0; i < n; i++) out[i] = is_head(part[i]) && near_nose[i] <= 1;
    return 1;
  }
  if (named(mk, "blaze")) {
    for (int i = 0; i < n; i++)
      out[i] = is_head(part[i]) &&
               ((fabs(across[i]) <= 1.6 + fmax(up[i], 0) * 0.12 && up[i] > -8) || near_nose[i] <= 0.8);
    return 1;
  }
  if (named(mk, "mask")) {
    for (int i = 0; i < n; i++) out[i] = is_head(part[i]) && hypot(up[i] + 5, across[i] * 0.75) <= 11.5;
    return 1;
  }
  if (named(mk, "cap")) {
    for (int i = 0; i < n; i++) {
      const int wedge = fabs(seen[i]) <= 7.5 * (1 - (up[i] + 3) / 21) && up[i] < 18;
      out[i] = face[i] && up[i] > -3 && !wedge;
    }
    return 1;
  }
  if (named(mk, "face_left") || named(mk, "face_right")) {
    const double gap = m->clip->facing ? 0 : 3;
    const int left = named(mk, "face_left");
    for (int i = 0; i < n; i++) out[i] = face[i] && up[i] > -2 && (left ? seen[i] < -gap : seen[i] > gap);
    return 1;
  }
  if (named(mk, "eye_patch")) {
    for (int i = 0; i < n; i++) out[i] = is_head(part[i]) && hypot(up[i] - 3, seen[i] + 13) <= 11;
    return 1;
  }
  int32_t* side = malloc(sizeof(int32_t) * sz);
  int32_t* above = malloc(sizeof(int32_t) * sz);
  uint8_t* tmp = malloc(sz);
  uint8_t* tmp2 = malloc(sz);
  int ok = side && above && tmp && tmp2;
  if (ok) {
    for (int i = 0; i < n; i++) tmp[i] = sym[i] != EMPTY;
    edge_runs(d, tmp, side, above);
  }
  // A cartoon tabby's stripes: short bars in from his edge, square to it and tapering.
  if (ok && named(mk, "forehead")) {
    for (int i = 0; i < n; i++) {
      if (!is_head(part[i])) continue;
      const int brow = up[i] > 12 && up[i] < 24 && fabs(across[i]) < 9 && pymod(round_even(across[i]), 5) < 2;
      const int cheek = side[i] <= 8 && up[i] < 5 && up[i] > -9 &&
                        abs(pymod(round_even(up[i]) + 9, 6) - 1) <= 1.4 * (1 - (side[i] - 1) / 8.0) + 0.2;
      out[i] = brow || cheek;
    }
    goto done;
  }
  int anchor[2];
  if (fr->has & HAS_BOW) {
    anchor[0] = round_even(fr->bow[0]);
    anchor[1] = round_even(fr->bow[1]);
  } else {
    anchor[0] = round_even(fr->face[0] + 26);
    anchor[1] = round_even(fr->face[1] + 0);
  }
  if (ok && named(mk, "bars")) {
    const int reach = 15;
    for (int i = 0; i < n; i++) {
      if (part[i] != CP_BODY) continue;
      const int y = i / d.w, x = i % d.w;
      const int from_side = side[i] <= above[i] && side[i] <= reach;
      const int from_top = above[i] < side[i] && above[i] <= reach;
      const int across_bar = abs(pymod(y - anchor[0], 11) - 3) <= 2.2 * (1 - (side[i] - 1) / (double)reach) + 0.3;
      const int down_bar = abs(pymod(x - anchor[1], 12) - 3) <= 2.2 * (1 - (above[i] - 1) / (double)reach) + 0.3;
      out[i] = (from_side && across_bar) || (from_top && down_bar);
    }
    goto done;
  }
  const int seed = mk->a ? mk->a : 1;
  if (ok && (named(mk, "splotches") || named(mk, "arm_spots"))) {
    // Round patches on the thick of his body, never his legs or paws.
    fur_of(m, tmp);
    if (named(mk, "splotches"))
      spots_on(m, 0, seed, mk->b ? mk->b : -1, tmp2);
    else
      spots_on(m, 1, seed, -1, tmp2);
    for (int i = 0; i < n; i++) out[i] = tmp[i] && sym[i] != OUTLINE && tmp2[i];
    goto done;
  }
  if (ok && named(mk, "face_spots")) {
    double* ru = malloc(sizeof(double) * sz);
    double* rs = malloc(sizeof(double) * sz);
    if (!ru || !rs) {
      ok = 0;
    } else {
      for (int i = 0; i < n; i++) {
        ru[i] = nearbyint(up[i]);
        rs[i] = nearbyint(seen[i]);
        tmp[i] = face[i] && up[i] > 0;
      }
      scattered(m, ru, rs, 20, seed + 100, 6, 9, 0.55, tmp, out);
      for (int i = 0; i < n; i++) out[i] = out[i] && tmp[i];
    }
    free(ru);
    free(rs);
    goto done;
  }
  if (ok && (named(mk, "patches") || named(mk, "big_patches"))) {
    const int big = named(mk, "big_patches");
    const int cell = big ? 26 : 15;
    const double level = big ? 0.5 : 0.52;
    for (int i = 0; i < n; i++) {
      if (part[i] == CP_BODY)  // stickers on his body, from the bake
        out[i] = (m->f->patch[i] >> big) & 1;
      else if (is_head(part[i]))
        out[i] = lattice(nearbyint(up[i]), nearbyint(across[i]), cell, 3) > level;
      else if (part[i] == CP_TAIL)
        out[i] = lattice((double)m->f->tip[i], (double)(m->f->tip[i] * 0), cell, 5) > level;
    }
    goto done;
  }
  // (Not a marking the rig has: nothing.)
done:
  free(side);
  free(above);
  free(tmp);
  free(tmp2);
  return ok;
}

// Which coat each pixel takes (0 his own, n the n-th marking's, later ones on top), as paint()
// lays the markings out on the cat's shape. 0 when memory ran out.
static int coat_layout(const cp_rig* rig, int clip, const frame_data* f, const cp_cat* cat, const uint8_t* sym,
                       const uint8_t* part, uint8_t* coat_of) {
  mark_ctx m = {f->d, f->n, &rig->clips[clip], f, sym, part, 0, NULL, NULL, NULL, NULL, NULL, NULL, cat->far_side != 0, cat->tail_trim};
  memset(coat_of, 0, (size_t)f->n);
  uint8_t* mask = malloc((size_t)f->n);
  int ok = mask != NULL;
  for (int k = 0; ok && k < cat->marking_count && k < CP_MAX_MARKINGS; k++) {
    ok = marking(&m, &cat->markings[k], mask);
    for (int i = 0; ok && i < f->n; i++)
      if (mask[i]) coat_of[i] = (uint8_t)(k + 1);
  }
  free(mask);
  free_ctx(&m);
  return ok;
}

int cp_coat_of(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* coat_of) {
  if (!rig || clip < 0 || clip >= rig->clip_count || frame < 0 || frame >= rig->clips[clip].frame_count) return 1;
  frame_data f;
  if (!load_frame(&rig->clips[clip], frame, &f)) {
    free_frame(&f);
    return 1;
  }
  uint8_t* sym = malloc((size_t)f.n);
  uint8_t* part = malloc((size_t)f.n);
  int err = !sym || !part;
  if (!err) {
    reshape(rig, clip, &f, cat, sym, part);
    err = !coat_layout(rig, clip, &f, cat, sym, part, coat_of);
  }
  free(sym);
  free(part);
  free_frame(&f);
  return err;
}

// ------------------------------------------------------------------------------------- colour

static void put(uint8_t* rgb, int i, cp_rgb c) {
  rgb[3 * i] = c.r;
  rgb[3 * i + 1] = c.g;
  rgb[3 * i + 2] = c.b;
}

static int index_of(const char* tones, uint8_t s) {
  for (int i = 0; tones[i]; i++)
    if ((uint8_t)tones[i] == s) return i;
  return -1;
}

int cp_paint(const cp_rig* rig, int clip, int frame, const cp_cat* cat, const uint8_t* coat_of, uint8_t* rgb,
             uint8_t* alpha) {
  if (!rig || clip < 0 || clip >= rig->clip_count || frame < 0 || frame >= rig->clips[clip].frame_count) return 1;
  const clip_ref* c = &rig->clips[clip];
  frame_data f;
  if (!load_frame(c, frame, &f)) {
    free_frame(&f);
    return 1;
  }
  const int count = f.n;
  const size_t sz = (size_t)count;
  uint8_t* sym = malloc(sz);
  uint8_t* part = malloc(sz);
  uint8_t* laid = NULL;
  reshape(rig, clip, &f, cat, sym, part);
  if (!coat_of && cat->marking_count) {
    laid = malloc(sz);
    if (!laid || !coat_layout(rig, clip, &f, cat, sym, part, laid)) {
      free(laid);
      free(sym);
      free(part);
      free_frame(&f);
      return 1;
    }
    coat_of = laid;
  }

  // He starts as drawn, so whatever no rule below paints (a stray pixel of another colour inside a
  // part) stays his, and a colour that is pure black (a black bow) is kept.
  memset(rgb, 0, 3 * sz);
  for (int i = 0; i < count; i++)
    if (sym[i] != EMPTY) put(rgb, i, rig->palette[sym[i]]);
  for (int i = 0; i < count; i++) {
    if (!is_fur_part(part[i])) continue;
    const int t = tone_of(sym[i]);
    const int which = coat_of ? coat_of[i] : 0;
    if (t >= 0) {
      if (which == 0)
        put(rgb, i, cat->coat[t]);
      else if (which <= cat->marking_count)
        put(rgb, i, cat->markings[which - 1].tones[t]);
    }
  }
  for (int i = 0; i < count; i++)
    if (is_fur_part(part[i]) && sym[i] == OUTLINE) put(rgb, i, cat->line);
  for (int i = 0; i < count; i++) {
    const int t = index_of(EAR_TONES, sym[i]);
    if (t >= 0 && part[i] == CP_INNER_EAR) put(rgb, i, cat->ears[t]);
  }
  for (int i = 0; i < count; i++) {
    const int t = index_of(EAR_TONES, sym[i]);
    if (t >= 0 && part[i] == CP_NOSE) put(rgb, i, cat->nose[t]);
  }
  for (int i = 0; i < count; i++) {
    const int t = index_of(BOW_TONES, sym[i]);
    if (t >= 0 && part[i] == CP_BOW) put(rgb, i, cat->bow[t]);
  }
  // Eyes: each drawn eye and a pixel round it; side on, the one that shows is the one on the side
  // of his face the clip shows, or with far_side the other (cat_rig.shown_eye).
  const int shown_eye = c->facing != 0 && (c->facing < 0) != (cat->far_side != 0);
  // ...and with it any of an eye this frame doesn't count as one, and the eye's colour under a lid.
  const cp_rgb* shown = (cat->has_right_eye && c->side_on && shown_eye) ? cat->right_eye : cat->eyes;
  uint8_t* e = malloc(sz);
  uint8_t* mine = malloc(sz);
  uint8_t* near_any = calloc(sz, 1);
  for (int k = 0; k < f.eye_count; k++) {
    eye_mask(&f, k, e);
    dilate_r(f.d, e, mine, 1);
    for (int i = 0; i < count; i++) near_any[i] |= mine[i];
    const int both = f.eye_count > 1 && !c->side_on;  // facing us: his first eye, then his other
    const cp_rgb* colours = !both ? shown : (k == 1 && cat->has_right_eye) ? cat->right_eye : cat->eyes;
    for (int i = 0; i < count; i++) {
      if (!mine[i] || part[i] != CP_EYE) continue;
      if (sym[i] == 'W') put(rgb, i, colours[0]);
      if (sym[i] == 'w') put(rgb, i, colours[1]);
    }
  }
  for (int i = 0; i < count; i++) {
    if (part[i] != CP_EYE || near_any[i]) continue;
    if (sym[i] == 'W') put(rgb, i, shown[0]);
    if (sym[i] == 'w') put(rgb, i, shown[1]);
  }
  for (int i = 0; i < count; i++)
    if (part[i] == CP_PUPIL && sym[i] == OUTLINE) put(rgb, i, cat->pupil);
  const cp_rgb* rim = cat->has_eye_rim ? cat->eye_rim : cat->ears;
  for (int i = 0; i < count; i++) {
    const int t = index_of(EAR_TONES, sym[i]);
    if (t >= 0 && part[i] == CP_EYE_RIM) put(rgb, i, rim[t]);
  }
  for (int i = 0; i < count; i++) {
    const int t = index_of(EYE_TONES, sym[i]);
    if (t >= 0 && part[i] == CP_NOSE) put(rgb, i, cat->nose_shine[t]);
  }
  // A lid's last two tones are the eye's colours unless the recipe gave it its own: the shown eye's.
  const int own_lids = memcmp(&cat->lids[3], cat->eyes, 2 * sizeof(cp_rgb)) != 0;
  for (int i = 0; i < count; i++) {
    const int t = index_of("PpqWw", sym[i]);
    if (t >= 0 && part[i] == CP_LID) put(rgb, i, (t >= 3 && !own_lids) ? shown[t - 3] : cat->lids[t]);
  }
  for (int i = 0; i < count; i++) {
    if (part[i] == CP_MOUTH) put(rgb, i, rig->palette['o']);
    if (part[i] == CP_TONGUE) put(rgb, i, rig->palette['t']);
    if (part[i] == CP_WHISKER) put(rgb, i, cat->whiskers);
  }
  for (int i = 0; i < count; i++) alpha[i] = sym[i] != EMPTY;
  free(e);
  free(mine);
  free(near_any);
  free(laid);
  free(sym);
  free(part);
  free_frame(&f);
  return 0;
}

// ------------------------------------------------------------------------------------- the pack

const char* const cp_pack_clips[CP_PACK_CLIPS] = {
    "idle",  "trot",  "happy",     "petting", "fed",  "hungry", "sad",   "sleeping",   "litter", "eating",
    "sniff_box", "stalk", "run", "pounce", "carry", "drop", "swipe", "bunny_kick", "find", "present",
};

#define MARGIN 2

int cp_fit(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* rgb, uint8_t* alpha) {
  if (!rig || clip < 0 || clip >= rig->clip_count) return 1;
  const clip_ref* c = &rig->clips[clip];
  const dims big = {c->w, c->h};
  const dims d = {c->w - 2 * MARGIN, c->h - 2 * MARGIN};
  if (d.w < 1 || d.h < 1) return 1;
  const size_t n = (size_t)big.w * big.h;
  uint8_t* brgb = malloc(3 * n);
  uint8_t* ba = malloc(n);
  uint8_t* spill = malloc(n);
  uint8_t* near = malloc(n);
  int err = !brgb || !ba || !spill || !near || cp_paint(rig, clip, frame, cat, NULL, brgb, ba);
  if (!err) {
    // What lies past the canvas, and the canvas pixels beside it (cat_pack.fit in art/pet).
    for (int y = 0; y < big.h; y++)
      for (int x = 0; x < big.w; x++) {
        const int inside = y >= MARGIN && y < big.h - MARGIN && x >= MARGIN && x < big.w - MARGIN;
        spill[y * big.w + x] = ba[y * big.w + x] && !inside;
      }
    dilate_r(big, spill, near, 1);
    for (int y = 0; y < d.h; y++)
      for (int x = 0; x < d.w; x++) {
        const int i = (y + MARGIN) * big.w + x + MARGIN, o = y * d.w + x;
        alpha[o] = ba[i];
        if (ba[i] && near[i]) {
          rgb[3 * o] = cat->line.r;
          rgb[3 * o + 1] = cat->line.g;
          rgb[3 * o + 2] = cat->line.b;
        } else {
          memcpy(rgb + 3 * o, brgb + 3 * i, 3);
        }
      }
  }
  free(brgb);
  free(ba);
  free(spill);
  free(near);
  return err;
}

// petconv.snap565 then rgb565: the nearest colour the panel shows.
uint16_t cp_snap565(const uint8_t* p) {
  const int r = (p[0] * 31 + 127) / 255, g = (p[1] * 63 + 127) / 255, b = (p[2] * 31 + 127) / 255;
  return (uint16_t)(r << 11 | g << 5 | b);
}

// petconv.packbits_row
static size_t packbits_row(const uint8_t* row, int n, uint8_t* out) {
  size_t o = 0;
  int i = 0;
  while (i < n) {
    int j = i + 1;
    while (j < n && row[j] == row[i] && j - i < 129) j++;
    if (j - i >= 2) {
      out[o++] = (uint8_t)(0x80 | (j - i - 2));
      out[o++] = row[i];
      i = j;
      continue;
    }
    const int start = i;
    while (i < n && i - start < 128) {
      if (i + 2 < n && row[i] == row[i + 1] && row[i + 1] == row[i + 2]) break;
      i++;
    }
    out[o++] = (uint8_t)(i - start - 1);
    memcpy(out + o, row + start, (size_t)(i - start));
    o += (size_t)(i - start);
  }
  return o;
}

typedef struct {
  uint8_t* p;
  size_t len, cap;
  int bad;
} buf;

static void grow(buf* b, size_t more) {
  if (b->bad || b->len + more <= b->cap) return;
  size_t cap = b->cap ? b->cap : CP_PACK_START_BYTES;
  while (cap < b->len + more) cap *= 2;
  uint8_t* p = realloc(b->p, cap);
  if (!p) {
    b->bad = 1;
    return;
  }
  b->p = p;
  b->cap = cap;
}

static void put_bytes(buf* b, const void* v, size_t n) {
  grow(b, n);
  if (b->bad) return;
  memcpy(b->p + b->len, v, n);
  b->len += n;
}

static void put16(buf* b, uint32_t v) {
  const uint8_t x[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
  put_bytes(b, x, 2);
}

static void put32(buf* b, uint32_t v) {
  const uint8_t x[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
  put_bytes(b, x, 4);
}

static void pad4(buf* b) {
  static const uint8_t zero[4] = {0};
  put_bytes(b, zero, (4 - b->len % 4) % 4);
}

static void set32(buf* b, size_t at, uint32_t v) {
  if (b->bad) return;
  for (int k = 0; k < 4; k++) b->p[at + k] = (uint8_t)(v >> (8 * k));
}

static int find_clip(const cp_rig* rig, const char* name) {
  for (int i = 0; i < rig->clip_count; i++)
    if (strcmp(rig->clips[i].name, name) == 0) return i;
  return -1;
}

static int cmp_u16(const void* a, const void* b) { return (int)*(const uint16_t*)a - (int)*(const uint16_t*)b; }

const int cp_far_side_clips[CP_FAR_SIDE_CLIPS] = {11, 12, 13, 14, 16, 17};  // stalk, run, pounce, carry, swipe, bunny_kick

int cp_two_sided(const cp_cat* cat) {
  static const char* const sided[] = {"face_left", "face_right", "eye_patch", "face_spots"};  // cat_rig.SIDED_MARKINGS
  if (cat->has_right_eye) return 1;
  for (int k = 0; k < cat->marking_count && k < CP_MAX_MARKINGS; k++)
    for (size_t j = 0; j < sizeof(sided) / sizeof(sided[0]); j++)
      if (strcmp(cat->markings[k].name, sided[j]) == 0) return 1;
  return 0;
}

// One fitted frame kept as pack_clip keeps them: its panel colours in col (n to a frame), a bit in
// there where he is, and each colour it shows marked in seen.
static void keep_frame(size_t n, int f, const uint8_t* rgb, const uint8_t* alpha, uint16_t* col, uint8_t* there,
                       uint8_t* seen) {
  for (size_t k = 0; k < n; k++) {
    const size_t at = n * (size_t)f + k;
    if (!alpha[k]) continue;
    const uint16_t v = cp_snap565(rgb + 3 * k);
    col[at] = v;
    there[at >> 3] |= (uint8_t)(1u << (at & 7));
    seen[v >> 3] |= (uint8_t)(1u << (v & 7));
  }
}

// The key's colour: the edge's commonest opaque colour in the first frame, as petconv's
// border_color() reads it (never drawn). 0 on success.
static int key_colour(int w, int h, const uint8_t* rgb, const uint8_t* alpha, uint32_t* best) {
  uint32_t bestCount = 0;
  int edges = 0;
  uint32_t* edge = malloc(sizeof(uint32_t) * (size_t)(2 * w + 2 * h));
  if (!edge) return 1;
  for (int pass = 0; pass < 4; pass++) {
    const int len2 = pass < 2 ? w : h;
    for (int k = 0; k < len2; k++) {
      const int y = pass == 0 ? 0 : pass == 1 ? h - 1 : k, x = pass < 2 ? k : (pass == 2 ? 0 : w - 1);
      const size_t at = (size_t)y * w + x;
      if (!alpha[at]) continue;
      edge[edges++] = (uint32_t)rgb[3 * at] << 16 | (uint32_t)rgb[3 * at + 1] << 8 | rgb[3 * at + 2];
    }
  }
  for (int k = 0; k < edges; k++) {
    uint32_t count = 0;
    for (int j = 0; j < edges; j++) count += edge[j] == edge[k];
    if (count > bestCount || (count == bestCount && edge[k] < *best)) {
      *best = edge[k];
      bestCount = count;
    }
  }
  free(edge);
  return 0;
}

// A clip's frames shared out between the caller's core and a helper's (cp_pack_on): each fits the
// next frame neither has taken. The helper keeps its bits and colours apart (one byte of `there` can
// hold the end of one frame and the start of the next) and they are or'd in once it has finished.
// The pack comes out the same whichever core fitted which frame.
typedef struct {
  const cp_rig* rig;
  int clip;
  const cp_cat* cat;
  int frames;
  size_t n;
  uint16_t* col;    // every frame's, shared: each frame its own n
  uint8_t* fitted;  // a byte a frame, shared: kept, by either core
  uint8_t* rgb;     // the helper's own frame,
  uint8_t* alpha;
  uint8_t* there;   // its own bits where he is,
  uint8_t* seen;    // and its own colours shown
  size_t both;      // the most its frame and the caller's could take at once
  const cp_helper* helper;
  atomic_int next;  // the next frame to take
  atomic_int stop;  // take no more
  atomic_int kept;  // frames the helper has kept
} frame_share;

static int take_frame(frame_share* s) {
  if (atomic_load(&s->stop)) return -1;
  const int f = atomic_fetch_add(&s->next, 1);
  return f < s->frames ? f : -1;
}

// The helper's side: frames until none are left, each only once there is room for it beside the
// caller's. One it can't fit is left for the caller's core.
static void helper_frames(void* arg) {
  frame_share* s = arg;
  const cp_helper* h = s->helper;
  while (!atomic_load(&s->stop) && atomic_load(&s->next) < s->frames) {
    if (h->room && !h->room(h->ctx, s->both)) continue;
    const int f = take_frame(s);
    if (f < 0) break;
    if (cp_fit(s->rig, s->clip, f, s->cat, s->rgb, s->alpha) == 0) {
      keep_frame(s->n, f, s->rgb, s->alpha, s->col, s->there, s->seen);
      s->fitted[f] = 1;
      atomic_fetch_add(&s->kept, 1);
    }
    if (h->tick) h->tick(h->ctx);
  }
}

// One clip's frames as the cat, written at the end of b as the pack lays a clip out (cat_pack.sprite
// in art/pet). Which frames only hold the one before longer is worked out from the frames and, if
// `same` is given, put there frame by frame; or, given `like`, taken from it: a clip's other side
// keeps its clip's frames and times.
//
// The app's version keeps every frame's colours and indices at once (7 bytes a pixel, 5 MB for the
// find clip); the egg has 8 MB of PSRAM in all, so this one keeps each pixel's panel colour (2 bytes)
// and whether he is there (a bit), and works the rest out from those, byte for byte the same pack.
static int pack_clip(const cp_rig* rig, int clip, const cp_cat* cat, buf* b, uint8_t* same, const uint8_t* like,
                     cp_progress progress, void* ctx, int* done, int total, const cp_helper* helper) {
  const clip_ref* c = &rig->clips[clip];
  const int w = c->w - 2 * MARGIN, h = c->h - 2 * MARGIN, frames = c->frame_count;
  const size_t n = (size_t)w * h;
  uint8_t* rgb = malloc(3 * n);  // one frame at a time
  uint8_t* alpha = malloc(n);
  uint16_t* col = malloc(sizeof(uint16_t) * n * (size_t)frames);  // every frame's, as the panel shows it
  uint8_t* there = calloc((n * (size_t)frames + 7) / 8, 1);       // a bit a pixel: he is there
  uint8_t* seen = calloc(65536 / 8, 1);                           // the colours shown, a bit each
  uint8_t* lookup = malloc(65536);                                // a colour's place in the palette
  uint8_t* index = malloc(2 * n);                                 // a frame's indices, and the kept one before
  uint8_t* packed = malloc(n * 2 + (size_t)h * 2 + 16);
  uint16_t* ms = malloc(sizeof(uint16_t) * (size_t)frames);
  uint8_t* keptFrame = malloc((size_t)frames);  // which frames are kept, not held
  int err = !rgb || !alpha || !col || !there || !seen || !lookup || !index || !packed || !ms || !keptFrame;
  uint32_t best = 0;  // the key's colour
  uint8_t* fitted = calloc(frames > 0 ? (size_t)frames : 1, 1);  // a byte a frame: kept, by either core
  if (!fitted) err = 1;
  const size_t bits = (n * (size_t)frames + 7) / 8;
  frame_share share = {.rig = rig, .clip = clip, .cat = cat, .frames = frames, .n = n, .col = col, .fitted = fitted,
                       .both = 2 * (size_t)c->w * (size_t)c->h * CP_FIT_BYTES, .helper = helper};
  atomic_init(&share.next, 1);  // frame 0 is this core's: its edge gives the key's colour
  atomic_init(&share.stop, 0);
  atomic_init(&share.kept, 0);
  int helping = 0;
  if (!err && helper && frames > 1) {
    share.rgb = malloc(3 * n);
    share.alpha = malloc(n);
    share.there = calloc(bits, 1);
    share.seen = calloc(65536 / 8, 1);
    helping = share.rgb && share.alpha && share.there && share.seen;  // else this core fits them all
    if (helping) helper->run(helper->ctx, helper_frames, &share);
  }
  int mine = 0;
  for (int f = frames > 0 ? 0 : -1; f >= 0 && !err; f = take_frame(&share)) {
    err = cp_fit(rig, clip, f, cat, rgb, alpha);
    if (err) break;
    keep_frame(n, f, rgb, alpha, col, there, seen);
    fitted[f] = 1;
    mine++;
    if (f == 0) err = key_colour(w, h, rgb, alpha, &best);
    if (!err && progress && progress(ctx, *done + mine + atomic_load(&share.kept), total)) err = 2;
  }
  if (helping) {
    atomic_store(&share.stop, 1);  // a stop here (cancelled, or a frame that failed) stops it too
    helper->wait(helper->ctx);
    for (size_t k = 0; k < bits; k++) there[k] |= share.there[k];
    for (size_t k = 0; k < 65536 / 8; k++) seen[k] |= share.seen[k];
  }
  const int theirs = atomic_load(&share.kept);
  // The helper's last frames counted in too.
  if (helping && !err && progress && progress(ctx, *done + mine + theirs, total)) err = 2;
  // A frame the helper couldn't fit (short of memory there) is fitted here.
  for (int f = 0; f < frames && !err; f++) {
    if (fitted[f]) continue;
    err = cp_fit(rig, clip, f, cat, rgb, alpha);
    if (err) break;
    keep_frame(n, f, rgb, alpha, col, there, seen);
    fitted[f] = 1;
    mine++;
    if (progress && progress(ctx, *done + mine + theirs, total)) err = 2;
  }
  *done += mine + theirs;
  free(fitted);
  free(share.rgb);
  free(share.alpha);
  free(share.there);
  free(share.seen);
  // One palette for the clip: every colour shown, in order (petconv's unique() of the snapped
  // colours), and the backdrop's key after them.
  uint16_t palette[256];
  int colors = 0;
  for (uint32_t v = 0; v < 65536 && !err; v++) {
    if (!(seen[v >> 3] & (1u << (v & 7)))) continue;
    if (colors == 255) {
      err = 1;
      break;
    }
    lookup[v] = (uint8_t)colors;
    palette[colors++] = (uint16_t)v;
  }
  if (!err) {
    const uint32_t r = best >> 16 & 0xff, g = best >> 8 & 0xff, bl = best & 0xff;
    palette[colors] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (bl >> 3));
    const int key = colors;
    // A frame as palette indices.
#define CP_INDICES(f, ix)                                                         \
  for (size_t k = 0; k < n; k++) {                                                \
    const size_t at = n * (size_t)(f) + k;                                        \
    (ix)[k] = (there[at >> 3] & (1u << (at & 7))) ? lookup[col[at]] : (uint8_t)key; \
  }
    // One the same as the frame kept before it only holds that one longer (as the GIFs the
    // built-in clips come from have it).
    int kept = 0;
    uint8_t* now = index;
    uint8_t* before = index + n;
    for (int f = 0; f < frames; f++) {
      CP_INDICES(f, now);
      const int hold = like ? (f > 0 && like[f]) : (kept && memcmp(now, before, n) == 0);
      if (same) same[f] = (uint8_t)hold;
      keptFrame[f] = (uint8_t)!hold;
      if (hold) {
        ms[kept - 1] = (uint16_t)(ms[kept - 1] + c->frame_ms);
      } else {
        ms[kept++] = c->frame_ms;
        uint8_t* t = before;
        before = now;
        now = t;
      }
    }
    put16(b, (uint32_t)w);
    put16(b, (uint32_t)h);
    put16(b, (uint32_t)w);
    put16(b, (uint32_t)h);
    const uint8_t scale[2] = {1, 0};
    put_bytes(b, scale, 2);
    put16(b, (uint32_t)kept);
    put16(b, (uint32_t)colors + 1);
    put16(b, (uint32_t)(uint16_t)key);
    put32(b, (uint32_t)c->frame_ms * (uint32_t)frames);
    for (int k = 0; k <= colors; k++) put16(b, palette[k]);
    for (int k = 0; k < kept; k++) put16(b, ms[k]);
    pad4(b);
    const size_t offsets = b->len;
    for (int k = 0; k < kept; k++) put32(b, 0);
    const size_t dataLen = b->len;
    put32(b, 0);
    const size_t data = b->len;
    int k = 0;
    for (int f = 0; f < frames && !b->bad; f++) {
      if (!keptFrame[f]) continue;
      set32(b, offsets + 4u * (size_t)k++, (uint32_t)(b->len - data));
      CP_INDICES(f, index);
      for (int y = 0; y < h; y++) {
        const size_t m = packbits_row(index + (size_t)y * w, w, packed);
        put_bytes(b, packed, m);
      }
    }
#undef CP_INDICES
    set32(b, dataLen, (uint32_t)(b->len - data));
  }
  free(rgb);
  free(alpha);
  free(col);
  free(there);
  free(seen);
  free(lookup);
  free(index);
  free(packed);
  free(ms);
  free(keptFrame);
  return err;
}

int cp_pack(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx) {
  return cp_pack_on(rig, cat, out, len, progress, ctx, NULL);
}

int cp_pack_on(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx,
               const cp_helper* helper) {
  return cp_pack_staged(rig, cat, out, len, progress, ctx, helper, CP_PACK_ALL, NULL, 0);
}

static uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int is_later(int i) { return i >= CP_PACK_CLIPS - CP_LATER_CLIPS; }

int cp_pack_owes_later(const uint8_t* pack, size_t len) {
  const size_t table = 12;
  if (!pack || len < table + 4u * CP_PACK_CLIPS || memcmp(pack, "LCAT", 4) != 0) return 0;
  const uint32_t idle_at = get32(pack + table), idle_end = get32(pack + table + 4);
  if (idle_end <= idle_at || idle_end > len) return 0;
  const uint32_t idle_n = idle_end - idle_at;
  for (int i = CP_PACK_CLIPS - CP_LATER_CLIPS; i < CP_PACK_CLIPS; i++) {
    const uint32_t at = get32(pack + table + 4u * (size_t)i);
    if (at >= len || idle_n > len - at || memcmp(pack + at, pack + idle_at, idle_n) != 0) return 0;
  }
  return 1;
}

// CP_PACK_LATER, given a NOW pack already checked (kept: where its stand-ins start; sides_at: where
// its other sides start): find and present drawn first, each into a buffer of its own, while the
// only other pack is the NOW one he is shown in; then the whole pack made at its exact size from the
// NOW pack's bytes and theirs. The same bytes as drawing them into it (1.0.7), with about 2 MB less
// held while the biggest clip is drawn (1.0.7's 2 MB pack buffer: down to 767 KB free on the egg).
static int pack_later(const cp_rig* rig, const cp_cat* shown, const int* idx, int total, cp_progress progress, void* ctx,
                      const cp_helper* helper, const uint8_t* now, size_t now_len, size_t kept, size_t sides_at, int sided,
                      uint8_t** out, size_t* len) {
  const size_t table = 12;
  buf clip[CP_LATER_CLIPS];
  memset(clip, 0, sizeof(clip));
  int err = 0, done = 0;
  for (int j = 0; j < CP_LATER_CLIPS && !err; j++) {
    const clip_ref* c = &rig->clips[idx[CP_PACK_CLIPS - CP_LATER_CLIPS + j]];
    const size_t guess = (size_t)c->w * (size_t)c->h * (size_t)c->frame_count / 4 + 4096;  // grows if more
    clip[j].p = malloc(guess);
    clip[j].cap = clip[j].p ? guess : 0;
    err = pack_clip(rig, idx[CP_PACK_CLIPS - CP_LATER_CLIPS + j], shown, &clip[j], NULL, NULL, progress, ctx, &done, total,
                    helper);
    if (!err && clip[j].bad) err = 1;
  }
  // Laid out as one go lays them: the clips before (header and table too), each later clip from a
  // 4-byte boundary, then the other sides.
  size_t whole = kept;
  for (int j = 0; j < CP_LATER_CLIPS; j++) whole += (clip[j].len + 3) / 4 * 4;
  if (sided) whole += now_len - sides_at;
  buf b = {0};
  if (!err) {
    b.p = malloc(whole);
    b.cap = whole;
    if (!b.p) err = 1;
  }
  if (!err) {
    put_bytes(&b, now, kept);
    for (int j = 0; j < CP_LATER_CLIPS; j++) {
      pad4(&b);
      set32(&b, table + 4u * (size_t)(CP_PACK_CLIPS - CP_LATER_CLIPS + j), (uint32_t)b.len);
      put_bytes(&b, clip[j].p, clip[j].len);
    }
    pad4(&b);
    if (sided && !b.bad) {
      // His other sides as the NOW pack has them, each place moved on by as much as the clips before.
      const size_t sides = b.len;
      put_bytes(&b, now + sides_at, now_len - sides_at);
      for (int k = 0; k < CP_FAR_SIDE_CLIPS && !b.bad; k++) {
        const size_t at = sides + 8u + 8u * (size_t)k + 4u;
        set32(&b, at, (uint32_t)(get32(b.p + at) - sides_at + sides));
      }
    }
  }
  for (int j = 0; j < CP_LATER_CLIPS; j++) free(clip[j].p);
  if (err || b.bad) {
    free(b.p);
    return err ? err : 1;
  }
  set32(&b, 8, (uint32_t)b.len);
  *out = b.p;
  *len = b.len;
  return 0;
}

int cp_pack_staged(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx,
                   const cp_helper* helper, int stage, const uint8_t* now, size_t now_len) {
  *out = NULL;
  *len = 0;
  if (!rig || stage < CP_PACK_ALL || stage > CP_PACK_LATER) return 1;
  cp_cat shown = *cat, far = *cat;  // the side each clip shows, and his other side
  shown.far_side = 0;
  far.far_side = 1;
  const int sided = cp_two_sided(cat);
  int total = 0, done = 0, idx[CP_PACK_CLIPS], most = 0;
  for (int i = 0; i < CP_PACK_CLIPS; i++) {
    idx[i] = find_clip(rig, cp_pack_clips[i]);
    if (idx[i] < 0) return 1;
    const int n = rig->clips[idx[i]].frame_count;
    if (stage == CP_PACK_ALL || (stage == CP_PACK_NOW) != is_later(i)) total += n;
    if (n > most) most = n;
  }
  for (int k = 0; sided && stage != CP_PACK_LATER && k < CP_FAR_SIDE_CLIPS; k++)
    total += rig->clips[idx[cp_far_side_clips[k]]].frame_count;
  const size_t table = 12;  // "LCAT", version, count, length
  // LATER: the NOW pack's clips before the later ones (the same bytes, at the same places), the
  // place its idle stand-ins end (each idle's bytes again), and its other sides after them.
  size_t kept = 0, sides_at = 0;
  if (stage == CP_PACK_LATER) {
    // A NOW pack (its stand-ins idle's bytes, each inside it), of its own length.
    if (!cp_pack_owes_later(now, now_len) || get32(now + 8) != now_len) return 1;
    const uint32_t idle_at = get32(now + table), idle_end = get32(now + table + 4);
    kept = get32(now + table + 4u * (CP_PACK_CLIPS - CP_LATER_CLIPS));
    sides_at = kept + (size_t)CP_LATER_CLIPS * (idle_end - idle_at);
    if (idle_at != table + 4u * CP_PACK_CLIPS || kept < idle_end || kept % 4 || sides_at > now_len) return 1;
    for (int i = 1; i <= CP_LATER_CLIPS; i++)  // the stand-ins one after another from `kept`, as NOW lays them
      if (get32(now + table + 4u * (size_t)(CP_PACK_CLIPS - CP_LATER_CLIPS + i - 1)) != kept + (size_t)(i - 1) * (idle_end - idle_at)) return 1;
    if ((sides_at < now_len) != (sided != 0)) return 1;
    if (sided && now_len - sides_at < 8u + 8u * CP_FAR_SIDE_CLIPS) return 1;
  }
  if (stage == CP_PACK_LATER)
    return pack_later(rig, &shown, idx, total, progress, ctx, helper, now, now_len, kept, sides_at, sided, out, len);
  // Which frames of each mirrored clip only hold the one before: its other side's are the same.
  uint8_t* same = calloc((size_t)CP_FAR_SIDE_CLIPS * (size_t)(most > 0 ? most : 1), 1);
  if (!same) return 1;
  buf b = {0};
  put_bytes(&b, "LCAT", 4);
  put16(&b, 1);
  put16(&b, CP_PACK_CLIPS);
  put32(&b, 0);  // the length, at the end
  for (int i = 0; i < CP_PACK_CLIPS; i++) put32(&b, 0);
  int err = 0;
  for (int i = 0; i < CP_PACK_CLIPS && !err && !b.bad; i++) {
    uint8_t* mine = NULL;
    for (int k = 0; k < CP_FAR_SIDE_CLIPS; k++)
      if (cp_far_side_clips[k] == i) mine = same + (size_t)k * (size_t)most;
    pad4(&b);
    set32(&b, table + 4u * (size_t)i, (uint32_t)b.len);
    if (stage == CP_PACK_NOW && is_later(i)) {  // stands in as his idle clip, for now
      const size_t at = get32(b.p + table), n = get32(b.p + table + 4) - at;
      grow(&b, n);  // first: b.p may move
      if (!b.bad) {
        memcpy(b.p + b.len, b.p + at, n);
        b.len += n;
      }
    } else {
      err = pack_clip(rig, idx[i], &shown, &b, mine, NULL, progress, ctx, &done, total, helper);
    }
  }
  pad4(&b);
  if (sided && !err && !b.bad) {
    // His other side in the clips the egg mirrors (cat_pack.h's "SIDE"): which clip and where.
    put_bytes(&b, "SIDE", 4);
    put16(&b, CP_FAR_SIDE_CLIPS);
    put16(&b, 0);
    const size_t sides = b.len;
    for (int k = 0; k < CP_FAR_SIDE_CLIPS; k++) {
      put16(&b, (uint32_t)cp_far_side_clips[k]);
      put16(&b, 0);
      put32(&b, 0);
    }
    for (int k = 0; k < CP_FAR_SIDE_CLIPS && !err && !b.bad; k++) {
      set32(&b, sides + 8u * (size_t)k + 4, (uint32_t)b.len);
      err = pack_clip(rig, idx[cp_far_side_clips[k]], &far, &b, NULL, same + (size_t)k * (size_t)most, progress, ctx,
                      &done, total, helper);
      pad4(&b);
    }
  }
  free(same);
  if (err || b.bad) {
    free(b.p);
    return err ? err : 1;
  }
  set32(&b, 8, (uint32_t)b.len);
  *out = b.p;
  *len = b.len;
  return 0;
}
