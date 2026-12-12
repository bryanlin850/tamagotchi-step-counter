#include "canvas.h"

#include <math.h>

#include <algorithm>

namespace luna {

namespace {

const LunaGlyph& glyph(const LunaFont& f, uint32_t c) {
  if (c < f.first || c > f.last) c = '?';
  return f.glyphs[c - f.first];
}

// The screen strings are UTF-8. Invalid/unsupported input takes one fallback glyph, never one
// glyph per byte of a valid Slovak character.
uint32_t readCodepoint(const char*& p) {
  const auto first = static_cast<uint8_t>(*p++);
  if (first < 0x80) return first;
  const int count = first >= 0xC2 && first <= 0xDF ? 1
                    : first >= 0xE0 && first <= 0xEF ? 2
                    : first >= 0xF0 && first <= 0xF4 ? 3 : 0;
  if (count) {
    uint32_t value = first & (0x7F >> (count + 1));
    for (int i = 0; i < count; i++) {
      const auto next = static_cast<uint8_t>(*p);
      if ((next & 0xC0) != 0x80) return '?';
      ++p;
      value = (value << 6) | (next & 0x3F);
    }
    if (value >= (count == 1 ? 0x80u : count == 2 ? 0x800u : 0x10000u)
        && value <= 0x10FFFF && !(value >= 0xD800 && value <= 0xDFFF)) return value;
  }
  return '?';
}

enum class Accent { None, Acute, Caron, Diaeresis, Circumflex };
struct Letter { uint32_t base; Accent mark; };

Letter slovakLetter(uint32_t cp) {
  switch (cp) {
    case U'Á': return {'A', Accent::Acute};
    case U'Ä': return {'A', Accent::Diaeresis};
    case U'Č': return {'C', Accent::Caron};
    case U'Ď': return {'D', Accent::Caron};
    case U'É': return {'E', Accent::Acute};
    case U'Í': return {'I', Accent::Acute};
    case U'Ĺ': return {'L', Accent::Acute};
    case U'Ľ': return {'L', Accent::Caron};
    case U'Ň': return {'N', Accent::Caron};
    case U'Ó': return {'O', Accent::Acute};
    case U'Ô': return {'O', Accent::Circumflex};
    case U'Ŕ': return {'R', Accent::Acute};
    case U'Š': return {'S', Accent::Caron};
    case U'Ť': return {'T', Accent::Caron};
    case U'Ú': return {'U', Accent::Acute};
    case U'Ý': return {'Y', Accent::Acute};
    case U'Ž': return {'Z', Accent::Caron};
    default: return {cp, Accent::None};
  }
}

// The original two pixel fonts deliberately remain unchanged. Draw accents in their own two
// pixel rows just above the uppercase base glyph, so the original letter's advance is retained.
void drawAccent(Canvas& c, Accent mark, int x, int y, int size, uint16_t color) {
  switch (mark) {
    case Accent::Acute:
      c.rect(x + size, y, size, size, color);
      c.rect(x, y + size, size, size, color);
      break;
    case Accent::Caron:
      c.rect(x - size, y, size, size, color);
      c.rect(x + size, y, size, size, color);
      c.rect(x, y + size, size, size, color);
      break;
    case Accent::Diaeresis:
      c.rect(x - size, y + size, size, size, color);
      c.rect(x + size, y + size, size, size, color);
      break;
    case Accent::Circumflex:
      c.rect(x, y, size, size, color);
      c.rect(x - size, y + size, size, size, color);
      c.rect(x + size, y + size, size, size, color);
      break;
    case Accent::None: break;
  }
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
  str = tr(str);
  int w = measure(f, size, str);
  if (align == Align::Center) x -= w / 2;  // rounds as the mock's Math.round(x - w / 2)
  else if (align == Align::Right) x -= w;
  for (const char* p = str; *p;) {
    const Letter letter = slovakLetter(readCodepoint(p));
    const LunaGlyph& g = glyph(f, letter.base);
    const uint8_t* bits = f.bitmap + g.offset;
    for (int n = 0; n < g.w * g.h; n++)
      if (bits[n >> 3] & (0x80 >> (n & 7))) rect(x + (g.xo + n % g.w) * size, y + (g.yo + n / g.w) * size, size, size, c);
    if (letter.mark != Accent::None)
      drawAccent(*this, letter.mark, x + (g.xo + g.w / 2) * size, y + (g.yo - 2) * size, size, c);
    x += g.adv * size;
  }
  return w;
}

int Canvas::measure(const LunaFont& f, int size, const char* str) {
  int w = 0;
  const LunaGlyph* last = nullptr;
  for (const char* p = str; *p;) {
    last = &glyph(f, slovakLetter(readCodepoint(p)).base);
    w += last->adv;
  }
  if (last && last->w) w -= last->adv - (last->xo + last->w);
  return w * size;
}

}  // namespace luna
