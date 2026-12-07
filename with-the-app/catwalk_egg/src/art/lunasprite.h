// lunasprite.h
// Decoder for pet animations made by tools/petconv/petconv.py. Plain C/C++, no library needed.
//
// A sprite is a list of frames that share one RGB565 palette (up to 256 colours). Each
// frame is stored row by row, every row run-length coded on its own (PackBits style):
//
//   control byte 0x00-0x7F: copy the next (control + 1) palette indices as they are
//   control byte 0x80-0xFF: repeat the next palette index ((control & 0x7F) + 2) times
//
// Pixel art can be stored at a fraction of its screen size: with scale 4, a 60 x 50 frame
// fills the 240 x 200 pet area, each stored pixel drawn as a 4 x 4 block. Frames are
// independent, so any frame can be drawn at any time.
//
// Typical use with Arduino_GFX and a 240 x 200 buffer in PSRAM: a full-size scene, then a
// smaller pet with transparency drawn over it at (x, y).
//
//   #include "lunasprite.h"
//   #include "scene_idle.h"
//   #include "pet_dog.h"
//   uint16_t *buf = (uint16_t *)ps_malloc(240 * 200 * 2);
//   uint32_t t = millis();
//   luna_sprite_draw(&scene_idle, luna_sprite_frame_at(&scene_idle, t), buf, 240);
//   luna_sprite_draw(&pet_dog, luna_sprite_frame_at(&pet_dog, t), buf + y * 240 + x, 240);
//   gfx->draw16bitRGBBitmap(0, 0, buf, 240, 200);
//
// The palette is native-endian RGB565, which is what Arduino_GFX's draw16bitRGBBitmap and
// Arduino_Canvas expect; the library swaps bytes for the ST7789 itself.

#pragma once

#include <stdint.h>
#include <string.h>

#ifndef LUNA_SPRITE_MAX_STORED_W
#define LUNA_SPRITE_MAX_STORED_W 480  // widest stored row the decoder accepts
#endif

typedef struct {
  uint16_t width, height;          // size on screen, after scaling
  uint16_t stored_w, stored_h;     // size of the stored frames
  uint8_t scale;                   // each stored pixel covers scale x scale screen pixels
  uint16_t frame_count;
  uint16_t color_count;
  int16_t key;                     // palette index left undrawn (transparent), or -1 for none
  const uint16_t *palette;         // RGB565, color_count entries
  const uint16_t *frame_ms;        // how long each frame stays up
  const uint32_t *frame_offset;    // where each frame starts in data
  const uint8_t *data;
  uint32_t loop_ms;                // sum of frame_ms
} LunaSprite;

// Which frame to show at time t (milliseconds, any clock), looping forever.
static inline uint16_t luna_sprite_frame_at(const LunaSprite *s, uint32_t t) {
  if (s->loop_ms == 0) return 0;
  uint32_t at = t % s->loop_ms;
  for (uint16_t i = 0; i < s->frame_count; i++) {
    if (at < s->frame_ms[i]) return i;
    at -= s->frame_ms[i];
  }
  return s->frame_count - 1;
}

// Draw one frame into an RGB565 buffer. dst is the buffer's top-left pixel for the sprite
// and stride is the buffer's width in pixels, so a sprite can land anywhere in a larger
// framebuffer. Transparent pixels (key) leave what is already in the buffer.
// Returns 0 on success, -1 if the frame number or the data is bad.
static inline int luna_sprite_draw(const LunaSprite *s, uint16_t frame, uint16_t *dst, int stride) {
  if (frame >= s->frame_count || s->stored_w > LUNA_SPRITE_MAX_STORED_W || s->scale == 0) return -1;
  uint8_t line[LUNA_SPRITE_MAX_STORED_W];
  const uint8_t *p = s->data + s->frame_offset[frame];
  const int sc = s->scale;
  for (int sy = 0; sy < s->stored_h; sy++) {
    int x = 0;
    while (x < s->stored_w) {
      uint8_t c = *p++;
      int n = (c & 0x80) ? (c & 0x7F) + 2 : c + 1;
      if (n > s->stored_w - x) return -1;  // a run never crosses a row
      if (c & 0x80) memset(line + x, *p++, n);
      else { memcpy(line + x, p, n); p += n; }
      x += n;
    }
    const int y0 = sy * sc;
    if (y0 >= s->height) break;
    uint16_t *out = dst + (int32_t)y0 * stride;
    int X = 0;
    for (int sx = 0; sx < s->stored_w && X < s->width; sx++) {
      const uint8_t v = line[sx];
      if (v == s->key) { X += sc; continue; }
      const uint16_t px = s->palette[v];
      for (int k = 0; k < sc && X < s->width; k++) out[X++] = px;
    }
    for (int r = 1; r < sc && y0 + r < s->height; r++) {
      uint16_t *o2 = out + (int32_t)r * stride;
      if (s->key < 0) {
        memcpy(o2, out, (size_t)s->width * 2);
      } else {
        for (int i = 0; i < s->width; i++)
          if (line[i / sc] != s->key) o2[i] = out[i];
      }
    }
  }
  return 0;
}
