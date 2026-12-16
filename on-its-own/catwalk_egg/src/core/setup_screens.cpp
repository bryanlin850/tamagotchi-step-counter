// Hatching's own pages (MEET YOUR CAT, its two questions, the bow tie) and HEIGHT, DATE and TIME,
// which hatching shows and MENU opens again later (Screen::Setup). DAILY GOAL and REMINDERS are
// MENU's pages (care_screens.cpp).
#include <stdio.h>
#include <string.h>

#include "cat_roller.h"
#include "screen_kit.h"

namespace luna {
namespace kit {

namespace {

const char* const kBowTieRows[] = {"##.....##", "####.####", "#########", "####.####", "##.....##"};
const char* const kDiceRows[] = {"#########", "#.......#", "#.##.##.#", "#.##.##.#", "#.......#",
                                 "#.##.##.#", "#.##.##.#", "#.......#", "#########"};
const char* const kBlankRows[] = {"."};
const char* const kMinusRows[] = {"#######", "#######"};
const char* const kPlusRows[] = {"..###..", "..###..", "#######", "#######", "#######", "..###..", "..###.."};
const Icon kBowIcon = makeIcon(kBowTieRows), kDiceIcon = makeIcon(kDiceRows), kBlankIcon = makeIcon(kBlankRows),
           kMinusIcon = makeIcon(kMinusRows), kPlusIcon = makeIcon(kPlusRows);

bool flashing(const ScreenState& s, Key k, uint32_t t, Next& next) {
  if (s.pressed != k || !before(t, s.pressedUntilMs)) return false;
  next.at(t, s.pressedUntilMs);
  return true;
}

// Text centred on the scene, in the cat's ground-line colours.
void sceneText(Canvas& c, const Theme& th, int y, const char* str) {
  outlinedText(c, W / 2 - c.measureText(kSmall, 2, str) / 2, y, str, th.mint, th.text);
}

// The cat on his sunny ground: as far as he is drawn, or the egg he comes out of until his first
// frame is in.
void catOnScene(Canvas& c, const SetupView& v, uint32_t t, Next& next) {
  drawScene(c, art(Art::SceneCatIdle), t, next);
  if (v.cat.frame_count > 0) {
    drawPet(c, v.cat, t, next);
  } else {
    eggShell(c, kPetFeet, 0, 100);
  }
}

void drawMeet(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  catOnScene(c, v, t, next);
  sceneText(c, th, 30, "MEET YOUR CAT");
  char line[24];
  if (v.rerollsLeft == 1) snprintf(line, sizeof(line), "1 REROLL LEFT");
  else if (v.rerollsLeft > 0) snprintf(line, sizeof(line), c.tr("%d REROLLS LEFT"), v.rerollsLeft);
  else snprintf(line, sizeof(line), "NO REROLLS LEFT");
  groundText(c, th, W / 2 - c.measureText(kSmall, 2, line) / 2, line, th.mint);
  const bool can = v.rerollsLeft > 0;
  const BarKey keys[] = {{Key::Reroll, kDiceIcon, "REROLL", can ? th.accent : th.faint},
                         {Key::Keep, kCheckIcon, "KEEP", th.green}};
  bar(c, th, s, keys, 2, t, next);
}

// ARE YOU SURE? before a reroll or keeping him.
void drawAsk(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  const bool reroll = v.page == SetupPage::AskReroll;
  c.fill(th.sky);
  c.text(kBig, 2, W / 2, 56, "ARE YOU SURE?", th.text, Align::Center);
  if (reroll) {
    c.text(kSmall, 2, W / 2, 100, "THIS CAT WILL", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 120, "BE GONE.", th.text, Align::Center);
    char left[24];
    if (v.rerollsLeft == 1) snprintf(left, sizeof(left), "LAST REROLL");
    else snprintf(left, sizeof(left), c.tr("%d REROLLS LEFT"), v.rerollsLeft);
    c.text(kSmall, 2, W / 2, 156, left, th.dim, Align::Center);
  } else {
    c.text(kSmall, 2, W / 2, 100, "KEEP THIS CAT?", th.text, Align::Center);
    c.text(kSmall, 2, W / 2, 140, "YOU CAN'T CHANGE", th.dim, Align::Center);
    c.text(kSmall, 2, W / 2, 160, "THIS LATER.", th.dim, Align::Center);
  }
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text},
                         reroll ? BarKey{Key::Yes, kDiceIcon, "REROLL", th.accent}
                                : BarKey{Key::Yes, kCheckIcon, "KEEP", th.green}};
  bar(c, th, s, keys, 2, t, next);
}

// The bow tie page: him in the one picked, its name on the ground line; the bow ties in the bar's
// left two thirds, NEXT in its last third.
void drawBow(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  catOnScene(c, v, t, next);
  sceneText(c, th, 30, "PICK A BOW TIE");
  const char* name = bowName(v.bow);
  char shown[24];
  shownText(name ? name : "", shown, sizeof(shown) - 1);
  groundText(c, th, W / 2 - c.measureText(kSmall, 2, shown) / 2, shown, th.mint);

  const BarKey keys[] = {{Key::BowTie, kBlankIcon, "", th.text}, {Key::Next, kPlayIcon, "NEXT", th.accent}};
  bar(c, th, s, keys, 2, t, next, kBowAreaW);  // NEXT's half is the last third, drawn over below
  c.rect(kBowAreaW, BAR_Y + 2, W - kBowAreaW, H - BAR_Y - 2, th.panel);
  const bool nextLit = flashing(s, Key::Next, t, next);
  if (nextLit) c.rect(kBowAreaW, BAR_Y + 2, W - kBowAreaW, H - BAR_Y - 2, th.face);
  c.rect(kBowAreaW, BAR_Y + 14, 1, 50, th.faint);
  const int nx = kBowAreaW + (W - kBowAreaW) / 2;
  c.icon(kPlayIcon, nx - kPlayIcon.w, BAR_Y + 18, th.accent);
  c.text(kSmall, 2, nx, 262, "NEXT", th.text, Align::Center);

  const int cellW = kBowAreaW / kBowCols, cellH = (H - BAR_Y) / kBowRows;
  const int n = std::min(bowCount(), kBowCols * kBowRows);
  for (int i = 0; i < n; i++) {
    const int x = i % kBowCols * cellW, y = BAR_Y + i / kBowCols * cellH;
    if (i == v.bow) {
      c.roundRect(x + 2, y + 4, cellW - 4, cellH - 6, 6, th.hi);
      c.roundRect(x + 4, y + 6, cellW - 8, cellH - 10, 4, th.face);
    }
    const int ix = x + cellW / 2 - kBowIcon.w * 3 / 2, iy = y + 2 + cellH / 2 - kBowIcon.h * 3 / 2;
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++)
        if (dx || dy) c.icon(kBowIcon, ix + dx, iy + dy, th.text, 3);
    c.icon(kBowIcon, ix, iy, bowSwatch(i), 3);
  }
}

// HEIGHT, DATE and TIME: a + over each number and a - under it, `cols` across.
void spinKey(Canvas& c, const Theme& th, const ScreenState& s, Key k, int col, int cols, bool up, const char* label,
             uint32_t t, Next& next) {
  const int x0 = col * W / cols, x1 = (col + 1) * W / cols;
  const int y0 = up ? kSpinUpTop : kSpinDownTop, y1 = up ? kSpinUpBottom : kSpinDownBottom;
  c.roundRect(x0 + 6, y0 + 2, x1 - x0 - 12, y1 - y0 - 4, 8, flashing(s, k, t, next) ? th.faint : th.face);
  const int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  if (label) {
    c.text(kBig, 2, cx, cy + 8, label, th.text, Align::Center);
  } else {
    const Icon& sign = up ? kPlusIcon : kMinusIcon;
    c.icon(sign, cx - sign.w * 3 / 2, cy - sign.h * 3 / 2, th.text, 3);
  }
}

void spinKeys(Canvas& c, const Theme& th, const ScreenState& s, int cols, uint32_t t, Next& next,
              const char* const* upLabels = nullptr, const char* const* downLabels = nullptr) {
  static const Key up[] = {Key::Up0, Key::Up1, Key::Up2}, down[] = {Key::Down0, Key::Down1, Key::Down2};
  for (int i = 0; i < cols; i++) {
    spinKey(c, th, s, up[i], i, cols, true, upLabels ? upLabels[i] : nullptr, t, next);
    spinKey(c, th, s, down[i], i, cols, false, downLabels ? downLabels[i] : nullptr, t, next);
  }
}

// A number between its keys, with a small word under it.
void spinValue(Canvas& c, const Theme& th, int col, int cols, const char* value, const char* word) {
  const int cx = (2 * col + 1) * W / cols / 2;
  const int size = c.measureText(kBig, 3, value) <= W / cols - 8 ? 3 : 2;
  c.text(kBig, size, cx, word ? 128 : 132, value, th.text, Align::Center);
  if (word) c.text(kSmall, 2, cx, 146, word, th.dim, Align::Center);
}

void title(Canvas& c, const Theme& th, const char* str) { c.text(kSmall, 2, W / 2, 26, str, th.dim, Align::Center); }

// BACK and NEXT while hatching, BACK and SAVE from MENU, and only SET when the clock lost the time.
void setupBar(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  switch (s.setup.from) {
    case SetupFrom::Hatching: {
      const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Next, kPlayIcon, "NEXT", th.accent}};
      bar(c, th, s, keys, 2, t, next);
      break;
    }
    case SetupFrom::Menu: {
      const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Next, kCheckIcon, "SAVE", th.green}};
      bar(c, th, s, keys, 2, t, next);
      break;
    }
    case SetupFrom::ClockLost: {
      const BarKey keys[] = {{Key::None, kBlankIcon, "", th.text}, {Key::Next, kCheckIcon, "SET", th.green}};
      bar(c, th, s, keys, 2, t, next);
      c.rect(0, BAR_Y + 2, W / 2, H - BAR_Y - 2, th.panel);
      break;
    }
  }
}

void drawHeight(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  c.fill(th.sky);
  // The units switch along the top: FT/IN or CM, the one in use lit.
  const bool lit = flashing(s, Key::HeightUnits, t, next);
  static const char* const units[] = {"FT / IN", "CM"};
  const int bw = 84, bh = 24, gap = 6, x0 = W / 2 - bw - gap / 2, y = 6;
  for (int i = 0; i < 2; i++) {
    const int x = x0 + i * (bw + gap);
    const bool on = (i == 1) == v.metric;
    c.roundRect(x, y, bw, bh, 5, on ? th.hi : lit ? th.dim : th.faint);
    if (!on) c.roundRect(x + 2, y + 2, bw - 4, bh - 4, 4, th.sky);
    c.text(kSmall, 2, x + bw / 2, y + 18, units[i], on ? th.onHi : th.dim, Align::Center);
  }
  char a[8], b[8];
  if (v.metric) {
    static const char* const ups[] = {"+10", "+1"};
    static const char* const downs[] = {"-10", "-1"};
    spinKeys(c, th, s, 2, t, next, ups, downs);
    snprintf(a, sizeof(a), "%u", static_cast<unsigned>(v.heightCm));
    const int nw = c.measureText(kBig, 3, a), uw = c.measureText(kSmall, 2, "CM");
    const int x = W / 2 - (nw + 8 + uw) / 2;
    c.text(kBig, 3, x, 132, a, th.text);
    c.text(kSmall, 2, x + nw + 8, 132, "CM", th.dim);
  } else {
    spinKeys(c, th, s, 2, t, next);
    snprintf(a, sizeof(a), "%u", static_cast<unsigned>(v.feet));
    snprintf(b, sizeof(b), "%u", static_cast<unsigned>(v.inches));
    spinValue(c, th, 0, 2, a, "FEET");
    spinValue(c, th, 1, 2, b, "INCHES");
  }
  c.text(kSmall, 2, W / 2, 98, "YOUR HEIGHT", th.dim, Align::Center);
  setupBar(c, th, s, t, next);
}

void drawDate(Canvas& c, const ScreenState& s, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  static const char* const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                       "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  c.fill(th.sky);
  title(c, th, "TODAY'S DATE");
  spinKeys(c, th, s, 3, t, next);
  char d[8], m[8], y[8];
  const bool dayFirst = c.language() == Language::Slovak;
  snprintf(d, sizeof(d), dayFirst ? "%02u" : "%u", static_cast<unsigned>(v.day));
  snprintf(m, sizeof(m), "%02u", static_cast<unsigned>(v.month));
  snprintf(y, sizeof(y), "%04u", static_cast<unsigned>(v.year));
  if (dayFirst) {
    spinValue(c, th, 0, 3, d, "DAY");
    spinValue(c, th, 1, 3, m, "MONTH");
    c.text(kSmall, 2, W / 3, 128, "/", th.dim, Align::Center);
    c.text(kSmall, 2, W * 2 / 3, 128, "/", th.dim, Align::Center);
  } else {
    spinValue(c, th, 0, 3, months[(v.month + 11) % 12], "MONTH");
    spinValue(c, th, 1, 3, d, "DAY");
  }
  spinValue(c, th, 2, 3, y, "YEAR");
  setupBar(c, th, s, t, next);
}

void drawTime(Canvas& c, const ScreenState& s, const ScreenStyle& st, const Theme& th, uint32_t t, Next& next) {
  const SetupView& v = s.setup;
  c.fill(th.sky);
  title(c, th, "TIME NOW");
  const int cols = st.clock24 ? 2 : 3;
  spinKeys(c, th, s, cols, t, next);
  char h[8], m[8];
  const unsigned hour = st.clock24 ? v.hour : v.hour % 12 ? v.hour % 12 : 12;
  snprintf(h, sizeof(h), st.clock24 ? "%02u" : "%u", hour);
  snprintf(m, sizeof(m), "%02u", static_cast<unsigned>(v.minute));
  spinValue(c, th, 0, cols, h, "HOUR");
  spinValue(c, th, 1, cols, m, "MIN");
  if (!st.clock24) spinValue(c, th, 2, cols, v.hour < 12 ? "AM" : "PM", nullptr);
  setupBar(c, th, s, t, next);
}

}  // namespace

void drawSetup(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(Pet::Cat);
  switch (s.setup.page) {
    case SetupPage::Meet: drawMeet(c, s, th, t, next); break;
    case SetupPage::AskReroll:
    case SetupPage::AskKeep: drawAsk(c, s, th, t, next); break;
    case SetupPage::Bow: drawBow(c, s, th, t, next); break;
    case SetupPage::Height: drawHeight(c, s, th, t, next); break;
    case SetupPage::Date: drawDate(c, s, th, t, next); break;
    case SetupPage::Time: drawTime(c, s, st, th, t, next); break;
  }
  holdFeedback(c, th, s, t, next);
}

}  // namespace kit
}  // namespace luna
