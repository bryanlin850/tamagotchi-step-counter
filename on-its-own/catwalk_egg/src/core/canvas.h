// canvas.h
// Drawing into a 240 x 280 RGB565 frame: rectangles, rounded boxes, 1-bit icons, the two pixel
// fonts and petconv sprites. A port of the FB class in mock/screens.template.html, so the egg
// draws exactly what the mock page shows. Colours are native-endian RGB565, as Arduino_GFX takes
// them.
#pragma once

#include <stdint.h>

#include "../art/luna_fonts.h"
#include "../art/lunasprite.h"
#include "ui.h"

namespace luna {

constexpr uint16_t rgb565(uint32_t rgb) {
  return static_cast<uint16_t>(((rgb >> 19 & 0x1F) << 11) | ((rgb >> 10 & 0x3F) << 5) | (rgb >> 3 & 0x1F));
}

// A 1-bit picture as rows of '#' (drawn) and '.' (left alone).
struct Icon {
  const char* const* rows;
  uint8_t w, h;
};

enum class Align { Left, Center, Right };

class Canvas {
 public:
  static constexpr int W = kScreenW, H = kScreenH;

  explicit Canvas(uint16_t* px) : px_(px) {}
  uint16_t* pixels() { return px_; }
  void setLanguage(Language language) { language_ = language; }
  Language language() const { return language_; }
  // Exact display strings are localized once; interpolated strings use tr() for their formats.
  const char* tr(const char* str) const { return translate(language_, str); }
  int measureText(const LunaFont& f, int size, const char* str) const { return measure(f, size, tr(str)); }
  uint16_t at(int x, int y) const { return px_[y * W + x]; }

  void fill(uint16_t c);
  void rect(int x, int y, int w, int h, uint16_t c);  // clipped to the frame
  void roundRect(int x, int y, int w, int h, int r, uint16_t c);
  void icon(const Icon& icon, int x, int y, uint16_t c, int scale = 2);
  // A sprite frame with its top-left corner at (x, y); one that would not fit is not drawn.
  void sprite(const LunaSprite& s, uint16_t frame, int x, int y);
  // y is the baseline. Returns the width, as measure().
  int text(const LunaFont& f, int size, int x, int y, const char* str, uint16_t c, Align align = Align::Left);
  // Raw UTF-8 advance width, less the last glyph's trailing gap. Use measureText for display text.
  static int measure(const LunaFont& f, int size, const char* str);

 private:
  uint16_t* px_;
  Language language_ = Language::English;
};

}  // namespace luna
