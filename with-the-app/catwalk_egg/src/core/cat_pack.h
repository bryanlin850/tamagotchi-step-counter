// cat_pack.h
// A hatched cat's clips (docs/v1-sync-contract.md section 11). The cat app rolls a cat from the
// cat rig's menu, draws its 20 clips and uploads them as one pack; the egg downloads it at a sync,
// keeps it in FAT and draws that cat in place of the built-in one (Waymond) everywhere.
//
// The pack is a header, a table of where each clip starts, and the clips, each a LunaSprite
// (lunasprite.h) laid out flat, little-endian:
//
//   "LCAT", version (2 bytes, 1), clip count (2, 20), the pack's length (4), then count offsets (4
//   each, multiples of 4) from the pack's start.
//   A clip: width, height, stored_w, stored_h (2 each), scale (1), 0 (1), frame_count, color_count
//   (2 each), key (2, signed), loop_ms (4); then the palette (2 per colour), frame_ms (2 per frame),
//   zeros to a multiple of 4, frame_offset (4 per frame, into the data), the data's length (4) and
//   the data.
//   Every frame lasts 1 ms or more; stored_w and stored_h are width and height over scale, rounded
//   up; the clips, and each clip's frames, come in order, none starting before the one before ends.
//
// After the last clip a pack may carry the other side of some of its side-on clips, for a cat whose
// two sides differ (a patch over one eye, odd eyes): the games mirror a side-on clip when the cat
// goes the other way, and draw this in its place then, so the side that comes into view is that
// side of the cat. From the next multiple of 4:
//
//   "SIDE", how many (2, 1 to 20), 0 (2), then for each, in the clips' order: which clip (2), 0 (2)
//   and where its other side starts (4, a multiple of 4, after the table and the one before); then
//   those clips, laid out as the 20 are. Each is as wide and tall as its clip, at its scale, with
//   the same frames for the same times. Each is drawn as its clip is (facing the same way), to be
//   mirrored.
//
// Firmware from before this reads the 20 clips and never looks past them. Bytes there that don't
// start with "SIDE" are left alone.
//
// readCatPack() checks all of it, every frame decoded as luna_sprite_draw() will, so a pack that
// would draw garbage or read past its end is refused; the backend checks the same before it stores
// one (supabase/functions/app/cat_pack.ts).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "../art/lunasprite.h"

namespace luna {

// The order of the pack's clips: the egg's Art::PetCat to Art::PetCatPresent.
constexpr int kCatPackClips = 20;
constexpr uint32_t kCatPackMaxBytes = 3u * 1024 * 1024;

// The clips of a pack, pointing into the bytes they were read from: those must outlive it.
struct CatPack {
  LunaSprite clips[kCatPackClips];
  // A side-on clip's other side, to draw mirrored in its place, where hasFarSide says there is one.
  LunaSprite farSide[kCatPackClips];
  bool hasFarSide[kCatPackClips];
};

// False, and `out` as it was, when `bytes` isn't a whole, sound pack. The bytes must be 4-aligned.
bool readCatPack(const uint8_t* bytes, size_t len, CatPack& out);

// A pack of these clips, laid out as readCatPack() reads it: for the tests, and the reference for
// anything else that writes one. farSide: each clip's other side, or nullptr where it has none.
void writeCatPack(const LunaSprite* const clips[kCatPackClips], std::string& out,
                  const LunaSprite* const farSide[kCatPackClips] = nullptr);

}  // namespace luna
