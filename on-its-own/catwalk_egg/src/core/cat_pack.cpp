#include "cat_pack.h"

#include <string.h>

#include <memory>
#include <new>

namespace luna {

namespace {

constexpr char kMagic[4] = {'L', 'C', 'A', 'T'};
constexpr uint16_t kVersion = 1;
constexpr size_t kHeader = 12;
constexpr size_t kClipHeader = 20;
constexpr uint16_t kMaxW = 240, kMaxH = 200, kMaxFrames = 64, kMaxColors = 256;
constexpr uint8_t kMaxScale = 8;
constexpr char kFarSide[4] = {'S', 'I', 'D', 'E'};
constexpr size_t kFarSideHeader = 8, kFarSideEntry = 8;

uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}

// Where frame data starting at `at` ends, decoded as luna_sprite_draw() reads it; 0 when it runs
// past `end`, a run crosses a row, or an index is neither a colour nor the key.
size_t frameEnd(const uint8_t* data, size_t at, size_t end, int w, int h, int colors, int key) {
  for (int y = 0; y < h; y++) {
    int x = 0;
    while (x < w) {
      if (at >= end) return 0;
      const uint8_t c = data[at++];
      const int n = (c & 0x80) ? (c & 0x7F) + 2 : c + 1;
      if (n > w - x) return 0;
      const size_t literal = (c & 0x80) ? 1 : static_cast<size_t>(n);
      if (at + literal > end) return 0;
      for (size_t k = 0; k < literal; k++) {
        const int v = data[at + k];
        if (v >= colors && v != key) return 0;
      }
      at += literal;
      x += n;
    }
  }
  return at;
}

// One clip at `start`, into `s`, and where it ends. False when it isn't sound. Its frames come in
// order, each starting at or after the end of the one before, so no byte of the pack is decoded
// twice and checking it takes time in proportion to its length.
bool readClip(const uint8_t* b, size_t len, size_t start, LunaSprite& s, size_t& end) {
  if (start + kClipHeader > len) return false;
  const uint8_t* h = b + start;
  const uint16_t width = u16(h), height = u16(h + 2), storedW = u16(h + 4), storedH = u16(h + 6);
  const uint8_t scale = h[8];
  const uint16_t frames = u16(h + 10), colors = u16(h + 12);
  const int16_t key = static_cast<int16_t>(u16(h + 14));
  const uint32_t loopMs = u32(h + 16);
  if (width < 1 || width > kMaxW || height < 1 || height > kMaxH) return false;
  if (scale < 1 || scale > kMaxScale || h[9] != 0) return false;
  // Stored at the screen size over the scale, rounded up, as tools/petconv stores it.
  if (storedW != (width + scale - 1) / scale || storedH != (height + scale - 1) / scale) return false;
  if (frames < 1 || frames > kMaxFrames || colors < 1 || colors > kMaxColors) return false;
  if (key < -1 || key > 255) return false;

  size_t at = start + kClipHeader;
  const size_t palette = at;
  at += 2u * colors;
  const size_t frameMs = at;
  at += 2u * frames;
  if (at > len) return false;
  uint32_t sum = 0;
  for (uint16_t f = 0; f < frames; f++) {
    const uint16_t ms = u16(b + frameMs + 2u * f);
    if (ms == 0) return false;  // the screens divide by a frame's time
    sum += ms;
  }
  if (sum != loopMs) return false;
  while (at % 4) {
    if (at >= len || b[at] != 0) return false;
    at++;
  }
  const size_t offsets = at;
  at += 4u * frames;
  if (at + 4 > len) return false;
  const uint32_t dataLen = u32(b + at);
  const size_t data = at + 4;
  if (dataLen > len - data) return false;
  size_t frameStart = 0;  // where the frame before ended
  for (uint16_t f = 0; f < frames; f++) {
    const uint32_t off = u32(b + offsets + 4u * f);
    if (off < frameStart || off >= dataLen) return false;
    frameStart = frameEnd(b + data, off, dataLen, storedW, storedH, colors, key);
    if (frameStart == 0) return false;
  }
  s.width = width;
  s.height = height;
  s.stored_w = storedW;
  s.stored_h = storedH;
  s.scale = scale;
  s.frame_count = frames;
  s.color_count = colors;
  s.key = key;
  // Little-endian and aligned as the layout keeps them: the egg and the host tests read in place.
  s.palette = reinterpret_cast<const uint16_t*>(b + palette);
  s.frame_ms = reinterpret_cast<const uint16_t*>(b + frameMs);
  s.frame_offset = reinterpret_cast<const uint32_t*>(b + offsets);
  s.data = b + data;
  s.loop_ms = loopMs;
  end = data + dataLen;
  return true;
}

// The other sides after the last clip, which ended at `end`: into `read`. False when there is a
// "SIDE" there and it isn't sound. Anything else there is left alone, as before there were any.
bool readFarSides(const uint8_t* b, size_t len, size_t end, CatPack& read) {
  size_t at = (end + 3) & ~static_cast<size_t>(3);
  if (at + 4 > len || memcmp(b + at, kFarSide, 4) != 0) return true;
  if (at + kFarSideHeader > len) return false;  // "SIDE" and no room for how many
  const uint16_t count = u16(b + at + 4);
  if (count < 1 || count > kCatPackClips || u16(b + at + 6) != 0) return false;
  const size_t table = at + kFarSideHeader;
  if (table + kFarSideEntry * count > len) return false;
  end = table + kFarSideEntry * count;
  int before = -1;  // the clip of the entry before: they come in the clips' order, one each
  for (uint16_t k = 0; k < count; k++) {
    const uint8_t* e = b + table + kFarSideEntry * k;
    const int clip = u16(e);
    const uint32_t start = u32(e + 4);
    if (clip <= before || clip >= kCatPackClips || u16(e + 2) != 0) return false;
    before = clip;
    LunaSprite& s = read.farSide[clip];
    if (start % 4 || start < end || start >= len || !readClip(b, len, start, s, end)) return false;
    // Drawn in the clip's place, frame for frame: the same canvas and the same timing.
    const LunaSprite& shown = read.clips[clip];
    if (s.width != shown.width || s.height != shown.height || s.scale != shown.scale ||
        s.frame_count != shown.frame_count || memcmp(s.frame_ms, shown.frame_ms, 2u * s.frame_count) != 0) {
      return false;
    }
    read.hasFarSide[clip] = true;
  }
  return true;
}

void put16(std::string& out, uint16_t v) {
  out.push_back(static_cast<char>(v & 0xff));
  out.push_back(static_cast<char>(v >> 8));
}

void put32(std::string& out, uint32_t v) {
  for (int i = 0; i < 4; i++) out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}

void pad4(std::string& out) {
  while (out.size() % 4) out.push_back('\0');
}

// How long a sprite's data is: the furthest any of its frames reaches.
size_t dataLength(const LunaSprite& s) {
  size_t end = 0;
  for (uint16_t f = 0; f < s.frame_count; f++) {
    size_t e = frameEnd(s.data, s.frame_offset[f], SIZE_MAX, s.stored_w, s.stored_h, s.color_count, s.key);
    if (e > end) end = e;
  }
  return end;
}

void writeClip(const LunaSprite& s, std::string& out) {
  put16(out, s.width);
  put16(out, s.height);
  put16(out, s.stored_w);
  put16(out, s.stored_h);
  out.push_back(static_cast<char>(s.scale));
  out.push_back('\0');
  put16(out, s.frame_count);
  put16(out, s.color_count);
  put16(out, static_cast<uint16_t>(s.key));
  put32(out, s.loop_ms);
  for (uint16_t c = 0; c < s.color_count; c++) put16(out, s.palette[c]);
  for (uint16_t f = 0; f < s.frame_count; f++) put16(out, s.frame_ms[f]);
  pad4(out);
  for (uint16_t f = 0; f < s.frame_count; f++) put32(out, s.frame_offset[f]);
  const size_t n = dataLength(s);
  put32(out, static_cast<uint32_t>(n));
  out.append(reinterpret_cast<const char*>(s.data), n);
}

void set32(std::string& out, size_t at, uint32_t v) {
  for (int k = 0; k < 4; k++) out[at + k] = static_cast<char>((v >> (8 * k)) & 0xff);
}

}  // namespace

bool readCatPack(const uint8_t* b, size_t len, CatPack& out) {
  if (b == nullptr || reinterpret_cast<uintptr_t>(b) % 4 != 0) return false;
  if (len < kHeader + 4u * kCatPackClips || len > kCatPackMaxBytes) return false;
  if (memcmp(b, kMagic, 4) != 0 || u16(b + 4) != kVersion || u16(b + 6) != kCatPackClips || u32(b + 8) != len) {
    return false;
  }
  // Not on the stack: with the other sides a pack's clips are 2 KB, and the caller holds one too.
  std::unique_ptr<CatPack> held(new (std::nothrow) CatPack{});
  if (!held) return false;
  CatPack& read = *held;
  size_t end = kHeader + 4u * kCatPackClips;  // the table's, then each clip's: the next starts after it
  for (int i = 0; i < kCatPackClips; i++) {
    const uint32_t start = u32(b + kHeader + 4u * i);
    if (start % 4 || start < end || start >= len || !readClip(b, len, start, read.clips[i], end)) return false;
  }
  if (!readFarSides(b, len, end, read)) return false;
  out = read;
  return true;
}

void writeCatPack(const LunaSprite* const clips[kCatPackClips], std::string& out,
                  const LunaSprite* const farSide[kCatPackClips]) {
  out.clear();
  out.append(kMagic, 4);
  put16(out, kVersion);
  put16(out, kCatPackClips);
  put32(out, 0);  // the length, below
  const size_t table = out.size();
  out.append(4u * kCatPackClips, '\0');
  for (int i = 0; i < kCatPackClips; i++) {
    pad4(out);
    set32(out, table + 4u * i, static_cast<uint32_t>(out.size()));
    writeClip(*clips[i], out);
  }
  pad4(out);
  int sides = 0;
  for (int i = 0; farSide && i < kCatPackClips; i++) sides += farSide[i] != nullptr;
  if (sides) {
    out.append(kFarSide, 4);
    put16(out, static_cast<uint16_t>(sides));
    put16(out, 0);
    size_t entry = out.size();
    out.append(kFarSideEntry * sides, '\0');
    for (int i = 0; i < kCatPackClips; i++) {
      if (!farSide[i]) continue;
      out[entry] = static_cast<char>(i);
      set32(out, entry + 4, static_cast<uint32_t>(out.size()));
      entry += kFarSideEntry;
      writeClip(*farSide[i], out);
      pad4(out);
    }
  }
  set32(out, 8, static_cast<uint32_t>(out.size()));
}

}  // namespace luna
