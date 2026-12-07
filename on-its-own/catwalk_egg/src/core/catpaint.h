// catpaint.h
// The cat rig's redraw (paint() and what it calls), in C: the egg draws a hatched cat's 20 clips
// itself, as one pack (cat_pack.h), from the rig's labelling of Waymond's frames. It reads the rig's labelling of Waymond's frames from the
// file art/pet/cat_bake.py writes, and redraws them as a recipe (cp_cat) says, pixel for pixel as
// the Python does (art/pet/test_cat_paint.py checks it).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// cat_rig.PARTS
enum {
  CP_BACKDROP, CP_BODY, CP_HEAD, CP_EAR, CP_INNER_EAR, CP_TAIL, CP_EYE, CP_PUPIL, CP_NOSE, CP_MOUTH,
  CP_TONGUE, CP_WHISKER, CP_BOW, CP_LID, CP_EYE_RIM
};

// cat_rig.EYE_STYLES
enum { CP_EYES_ROUND, CP_EYES_WIDE, CP_EYES_SLIT, CP_EYES_SPARKLE, CP_EYES_SLEEPY };

typedef struct {
  uint8_t r, g, b;
} cp_rgb;

#define CP_MAX_MARKINGS 12

// A marking: a second coat over part of the fur (cat_rig.marking()), laid out on the cat's own
// shape from the rig's steady layout of each clip (the bake's). a and b: for "tail_top" a reach
// other than the clip's (0 its own), for "tail_part" which of how many lengths, for "splotches"
// the seed and (0 none) the seed whose patches they lie beside.
typedef struct {
  char name[16];
  int32_t a, b;  // the numbers after its colon: "splotches:3" is 3, "tail_band:0/2" is 0 and 2
  cp_rgb tones[6];
} cp_marking;

// cat_rig.Cat, with every colour spelled out.
typedef struct {
  cp_rgb coat[6];  // FUR_TONES, darkest first
  cp_rgb line;
  uint8_t marking_count;
  cp_marking markings[CP_MAX_MARKINGS];
  cp_rgb eyes[2];  // shaded, lit
  uint8_t has_right_eye;
  cp_rgb right_eye[2];
  cp_rgb pupil;
  uint8_t eye_style;
  cp_rgb ears[3];  // EAR_TONES
  cp_rgb nose[3];
  cp_rgb bow[4];  // BOW_TONES
  cp_rgb whiskers;
  uint8_t has_eye_rim;
  cp_rgb eye_rim[3];
  cp_rgb nose_shine[2];
  cp_rgb lids[5];  // "PpqWw"
  int8_t body, tail;
  uint8_t tail_trim;
  uint8_t bow_whole;  // the specks of fur inside the bow made bow (cat_rig.Cat.bow_whole); 0 for Waymond
  // Side on, the side of him the clip doesn't show (cat_rig.Cat.far_side): the half of his face
  // and the eye that come into view when the egg mirrors the clip. cp_pack() sets it itself.
  uint8_t far_side;
} cp_cat;

typedef struct cp_rig cp_rig;

// The baked rig in `bytes`, which must outlive it. NULL when it isn't one.
cp_rig* cp_rig_open(const uint8_t* bytes, size_t len);
void cp_rig_close(cp_rig* rig);

int cp_clip_count(const cp_rig* rig);
// A clip's name (cat_rig's, as jiji.CLIPS orders them), size and frame count. 0 when there's none.
int cp_clip_info(const cp_rig* rig, int clip, const char** name, int* width, int* height, int* frames);
// How long each of a clip's frames shows, in ms (jiji.CLIPS). 0 when there's none.
int cp_clip_ms(const cp_rig* rig, int clip);
// The colour Bryan drew a symbol in (jiji.PALETTE). 0 when it isn't one.
int cp_symbol_rgb(const cp_rig* rig, char symbol, cp_rgb* out);

// Waymond as he is drawn: the recipe that changes nothing (cat_rig.WAYMOND).
void cp_waymond(const cp_rig* rig, cp_cat* out);

// A frame as `cat`: rgb (width x height x 3) and alpha (width x height, 1 where he is), the
// clip's size. coat_of, if given, is which coat each pixel takes once the shape is redrawn (0 his
// own, n the n-th marking), in place of the markings' own layout. 0 on success.
int cp_paint(const cp_rig* rig, int clip, int frame, const cp_cat* cat, const uint8_t* coat_of, uint8_t* rgb,
             uint8_t* alpha);

// The markings' layout, as cp_paint() makes it: which coat each pixel takes (width x height). 0 on
// success.
int cp_coat_of(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* coat_of);

// The shape alone, as paint() redraws it before colouring: the symbol and part of every pixel.
int cp_shape(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* sym, uint8_t* part);

// The egg's 20 cat clips in the pack's order (Art::PetCat to Art::PetCatPresent), by the rig's names.
#define CP_PACK_CLIPS 20
extern const char* const cp_pack_clips[CP_PACK_CLIPS];

// Whether the cat's two sides differ (cat_rig.two_sided): odd eyes, or a marking on one side.
int cp_two_sided(const cp_cat* cat);
// The clips the egg's games mirror, as places in cp_pack_clips, in order (cat_pack.FAR_SIDE_CLIPS).
#define CP_FAR_SIDE_CLIPS 6
extern const int cp_far_side_clips[CP_FAR_SIDE_CLIPS];

// A frame as the egg keeps it: cp_paint()'s cut to the built-in clip's canvas (2 pixels in all
// round), any fur that reached past it ending in an outline at the edge. rgb and alpha are
// (width - 4) x (height - 4).
int cp_fit(const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* rgb, uint8_t* alpha);

// Told how many of the pack's frames are drawn; a non-zero answer stops cp_pack.
typedef int (*cp_progress)(void* ctx, int done, int total);

// The cat's pack, as the egg reads it (cat_pack.h; writeCatPack() lays it out the same): each clip's frames fitted, their colours as the panel shows
// them in one palette per clip, the backdrop its key, rows PackBits as lunasprite.h reads them. For
// Waymond it is the egg's built-in clips byte for byte. A cat whose two sides differ
// (cp_two_sided) has the other side of the clips the egg mirrors after the 20 (cp_far_side_clips,
// the pack's "SIDE"). *out is malloc'd (free() it); 0 on success.
int cp_pack(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx);

// A second core for cp_pack_on() to fit frames on beside the caller's (the egg's other core). run()
// starts fn(arg) there and returns at once; wait() returns once fn has returned; tick(), if given,
// is called there after each frame (the egg feeds that task's watchdog). room(), if given, is asked
// there before each frame with the most the two cores' frames could take at once (CP_FIT_BYTES a
// pixel of the clip's canvas each): nonzero if there is that much memory to spare now. Zero holds
// the helper back, and it asks again while frames are left, so room() should wait a moment first.
typedef struct {
  void (*run)(void* ctx, void (*fn)(void* arg), void* arg);
  void (*wait)(void* ctx);
  void (*tick)(void* ctx);
  int (*room)(void* ctx, size_t bytes);
  void* ctx;
} cp_helper;

// The most fitting one frame takes for a while, a pixel of its clip's canvas (cp_paint()'s working
// arrays, markings and all): up to 82 over 120 rolled cats on a computer, rounded up.
#define CP_FIT_BYTES 88

// cp_pack(), each clip's frames fitted on the caller's core and the helper's at once (NULL: the
// caller's alone). The same bytes either way. progress is only called on the caller's core.
int cp_pack_on(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx,
               const cp_helper* helper);

// cp_pack_on() in two goes, so he can hatch sooner. CP_PACK_NOW draws every clip but the last
// CP_LATER_CLIPS (find and present, only needed once he finds a treasure), which hold a copy of his
// idle clip meanwhile. CP_PACK_LATER, given that pack as `now`, draws only those two and keeps the
// rest as `now` has them: the same bytes as CP_PACK_ALL, which draws them all in one go.
#define CP_LATER_CLIPS 2
enum { CP_PACK_ALL = 0, CP_PACK_NOW = 1, CP_PACK_LATER = 2 };
int cp_pack_staged(const cp_rig* rig, const cp_cat* cat, uint8_t** out, size_t* len, cp_progress progress, void* ctx,
                   const cp_helper* helper, int stage, const uint8_t* now, size_t now_len);
// 1 when a pack's later clips are still his idle clip's stand-ins (a CP_PACK_NOW pack), else 0.
int cp_pack_owes_later(const uint8_t* pack, size_t len);

// The nearest colour the panel shows, as RGB565.
uint16_t cp_snap565(const uint8_t* rgb);

#ifdef __cplusplus
}
#endif
