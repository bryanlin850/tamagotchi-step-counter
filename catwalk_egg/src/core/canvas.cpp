#include "canvas.h"

#include <math.h>

#include <algorithm>

namespace luna {

namespace {

const LunaGlyph& glyph(const LunaFont& f, char ch) {
  unsigned char c = static_cast<unsigned char>(ch);
  if (c < f.first || c > f.last) c = '?';
  return f.glyphs[c - f.first];
}

}  // namespace

void Canvas::fill(uint16_t c) { std::fill(px_, px_ + W * H, c); }

void Canvas::rect(int x, int y, int w, int h, uint16_t c) {
  int x0 = std::max(0, x), y0 = std::max(0, y);
  int x1 = std::min(W, x + w), y1 = std::min(H, y + h);
  if (x0 >= x1) return;  // wholly off the left or right edge
  for (int yy = y0; yy < y1; yy++) std::fill(px_ + yy * W + x0, px_ + yy * W + x1, c);
}

// The shape Arduino_GFX's fillRoundRect makes.
void Canvas::roundRect(int x, int y, int w, int h, int r, uint16_t c) {
  for (int yy = 0; yy < h; yy++) {
    double dy = yy < r ? r - yy - 0.5 : yy >= h - r ? yy - (h - r) + 0.5 : 0;
    int inset = 0;
    if (dy > 0) inset = static_cast<int>(floor(r - sqrt(std::max(0.0, r * r - dy * dy)) + 0.5));
    rect(x + inset, y + yy, w - 2 * inset, 1, c);
  }
}

void Canvas::icon(const Icon& icon, int x, int y, uint16_t c, int scale) {
  for (int j = 0; j < icon.h; j++)
    for (int i = 0; i < icon.w; i++)
      if (icon.rows[j][i] == '#') rect(x + i * scale, y + j * scale, scale, scale, c);
}

void Canvas::sprite(const LunaSprite& s, uint16_t frame, int x, int y) {
  if (x < 0 || y < 0 || x + s.width > W || y + s.height > H) return;
  luna_sprite_draw(&s, frame, px_ + y * W + x, W);
}

int Canvas::text(const LunaFont& f, int size, int x, int y, const char* str, uint16_t c, Align align) {
  int w = measure(f, size, str);
  if (align == Align::Center) x -= w / 2;  // rounds as the mock's Math.round(x - w / 2)
  else if (align == Align::Right) x -= w;
  for (const char* p = str; *p; p++) {
    const LunaGlyph& g = glyph(f, *p);
    const uint8_t* bits = f.bitmap + g.offset;
    for (int n = 0; n < g.w * g.h; n++)
      if (bits[n >> 3] & (0x80 >> (n & 7))) rect(x + (g.xo + n % g.w) * size, y + (g.yo + n / g.w) * size, size, size, c);
    x += g.adv * size;
  }
  return w;
}

int Canvas::measure(const LunaFont& f, int size, const char* str) {
  int w = 0;
  const LunaGlyph* last = nullptr;
  for (const char* p = str; *p; p++) {
    last = &glyph(f, *p);
    w += last->adv;
  }
  if (last && last->w) w -= last->adv - (last->xo + last->w);
  return w * size;
}

}  // namespace luna
