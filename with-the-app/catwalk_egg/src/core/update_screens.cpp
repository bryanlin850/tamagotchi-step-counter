// update_screens.cpp
// UPDATE (ota.h) in each pet's colours: the page with what is on offer and the advice to plug the
// egg in, an install's progress, and how it ended; and the home screen's UPDATE READY banner and the
// dot on MENU when it is put off. Plain words throughout: nothing an owner sees here should sound
// like the egg could break.
#include <stdio.h>
#include <string.h>

#include "screen_kit.h"

namespace luna {
namespace kit {

// An arrow down into a tray.
const char* const kUpdateRows[] = {"....###....", "....###....", "....###....", "....###....", ".#########.",
                                   "..#######..", "...#####...", "....###....", ".....#.....", "#.........#",
                                   "###########"};
const Icon kUpdateIcon = makeIcon(kUpdateRows);

namespace {

// A plug, prongs up, on its cord.
const char* const kPlugRows[] = {"..#...#..", "..#...#..", ".#######.", ".#######.", ".#######.",
                                 "..#####..", "...###...", "....#....", "....#....", "....#...."};
const Icon kPlugIcon = makeIcon(kPlugRows);

// STOP's cross.
const char* const kStopRows[] = {"##...##", ".##.##.", "..###..", ".##.##.", "##...##"};
const Icon kStopIcon = makeIcon(kStopRows);

constexpr int kLineGap = 17;  // between lines of the small font at 2x

// Words in the small font, broken into lines that fit `room` pixels and centred on the screen, from
// baseline y down. At most maxLines; the rest is left out. Returns the baseline after the last.
int wrapped(Canvas& c, const char* text, int y, uint16_t color, int maxLines = 3, int room = W - 24) {
  char line[48];
  const char* p = text;
  for (int n = 0; *p && n < maxLines; n++) {
    while (*p == ' ') p++;
    size_t len = 0, fits = 0;
    for (;;) {
      size_t end = len;
      while (p[end] && p[end] != ' ') end++;  // the next word
      if (end >= sizeof(line)) break;
      memcpy(line, p, end);
      line[end] = '\0';
      if (Canvas::measure(kSmall, 2, line) > room && fits) break;
      fits = end;
      if (!p[end]) break;
      len = end + 1;
    }
    if (!fits) break;
    memcpy(line, p, fits);
    line[fits] = '\0';
    c.text(kSmall, 2, W / 2, y, line, color, Align::Center);
    y += kLineGap;
    p += fits;
  }
  return y;
}

// The version as the screens show it: "0.4.0", or "-" when there is none.
const char* shownVersion(const char* v) { return v && v[0] ? v : "-"; }

void title(Canvas& c, const Theme& th, const Icon& icon, uint16_t iconColor, const char* text, uint16_t color) {
  c.icon(icon, W / 2 - icon.w, 16, iconColor, 2);
  c.text(kBig, 2, W / 2, 60, text, color, Align::Center);
  (void)th;
}

// "1.2 OF 2.6 MB"
void megabytes(uint32_t done, uint32_t size, char* out, size_t cap) {
  snprintf(out, cap, "%.1f OF %.1f MB", done / 1048576.0, size / 1048576.0);
}

void progressBar(Canvas& c, const Theme& th, uint32_t done, uint32_t size, int y, uint16_t color) {
  const int x = 20, w = W - 40, h = 14;
  c.roundRect(x, y, w, h, 4, th.faint);
  c.roundRect(x + 2, y + 2, w - 4, h - 4, 3, th.panel);
  if (size == 0) return;
  const int fill = static_cast<int>(static_cast<uint64_t>(w - 4) * std::min(done, size) / size);
  if (fill > 0) c.roundRect(x + 2, y + 2, std::max(fill, 4), h - 4, 3, color);
}

// "..." that grows, for the steps with no progress to show.
const char* dots(uint32_t t, Next& next) {
  next.period(t, 400);
  static const char* const kDots[] = {".", "..", "..."};
  return kDots[t / 400 % 3];
}

// Why an install ended without installing: "" when the owner stopped it (the title says enough).
const char* whyStopped(OtaError e) {
  switch (e) {
    case OtaError::Stopped: return "";
    case OtaError::NoWifi:
    case OtaError::Download: return "LOST WI-FI.";
    case OtaError::Battery: return "BATTERY LOW. PLUG IN TO KEEP GOING.";
    case OtaError::Withdrawn: return "THIS UPDATE IS NO LONGER AVAILABLE.";
    case OtaError::Verify: return "THE DOWNLOAD FAILED.";
    case OtaError::Flash: return "COULDN'T SAVE THE UPDATE.";
    case OtaError::TooBig:
    case OtaError::Image:
    case OtaError::NoSlot: return "THIS UPDATE WON'T WORK ON THIS EGG.";
    default: return "SOMETHING WENT WRONG.";
  }
}

// Paused (it picks up where it stopped) or failed (it starts over, or can't be tried again).
bool resumable(OtaError e) {
  return e == OtaError::Stopped || e == OtaError::NoWifi || e == OtaError::Download || e == OtaError::Battery;
}

// TRY AGAIN carries on from what is in flash, except after a bad download, which starts over; some
// can't be tried again at all.
bool retryable(OtaError e) {
  return e != OtaError::TooBig && e != OtaError::Image && e != OtaError::NoSlot && e != OtaError::Withdrawn;
}

// The bar while a sync runs with the page up (CHECK's, a failure's report): no keys until it is done.
void waitBar(Canvas& c, const Theme& th) {
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  c.text(kSmall, 2, W / 2, 246, "ONE MOMENT", th.dim, Align::Center);
}

// UPDATE FAILED's last line: the report about it.
void reportLine(Canvas& c, const Theme& th, UpdateReport r) {
  constexpr int y = 182;
  switch (r) {
    case UpdateReport::Sending: c.text(kSmall, 2, W / 2, y, "SENDING A REPORT...", th.dim, Align::Center); return;
    case UpdateReport::Sent: {
      const int tw = Canvas::measure(kSmall, 2, "REPORT SENT"), iw = kCheckIcon.w * 2;
      const int x = W / 2 - (iw + 8 + tw) / 2;
      c.icon(kCheckIcon, x, y - 13, th.green, 2);
      c.text(kSmall, 2, x + iw + 8, y, "REPORT SENT", th.green);
      return;
    }
    case UpdateReport::Later: wrapped(c, "WE'LL SEND A REPORT LATER", y - 8, th.dim, 2); return;
    default: return;
  }
}

void pageBar(Canvas& c, const Theme& th, const ScreenState& s, const UpdateView& v, uint32_t t, Next& next) {
  if (v.report == UpdateReport::Sending) {
    waitBar(c, th);
    return;
  }
  switch (v.stage) {
    case UpdateStage::Offer: {
      const bool blocked = v.power == UpdatePower::TooLow;
      const BarKey keys[] = {{Key::Back, kBackIcon, "LATER", th.text},
                             {Key::Install, blocked ? kPlugIcon : kUpdateIcon, blocked ? "PLUG IN" : "UPDATE",
                              blocked ? th.faint : th.hi}};
      bar(c, th, s, keys, 2, t, next);
      return;
    }
    case UpdateStage::UpToDate: {
      if (v.devBuild) break;
      if (v.checking) {  // the sync runs now
        waitBar(c, th);
        return;
      }
      const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}, {Key::Install, kSyncIcon, "CHECK", th.accent}};
      bar(c, th, s, keys, 2, t, next);
      return;
    }
    case UpdateStage::Stopped: {
      if (!retryable(v.error)) break;
      const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text},
                             {Key::Install, kUpdateIcon, resumable(v.error) ? "RESUME" : "TRY AGAIN", th.hi}};
      bar(c, th, s, keys, 2, t, next);
      return;
    }
    case UpdateStage::Done:
    case UpdateStage::Undone: {
      const BarKey keys[] = {{Key::Back, kCheckIcon, "OK", th.green}};
      bar(c, th, s, keys, 1, t, next);
      return;
    }
    default: break;
  }
  const BarKey keys[] = {{Key::Back, kBackIcon, "BACK", th.text}};
  bar(c, th, s, keys, 1, t, next, W / 3);
}

// The page: what is on offer and the advice to plug in, or that nothing is, or how the last try ended.
void drawPage(Canvas& c, const Theme& th, const ScreenState& s, const UpdateView& v, uint32_t t, Next& next) {
  char text[64];
  switch (v.stage) {
    case UpdateStage::Offer: {
      title(c, th, kUpdateIcon, th.hi, "UPDATE READY", th.text);
      snprintf(text, sizeof(text), "VERSION %s", shownVersion(v.version));
      c.text(kSmall, 2, W / 2, 84, text, th.hi, Align::Center);
      char notes[kOtaNotesMax];
      shownText(v.notes, notes, sizeof(notes) - 1);
      int y = wrapped(c, notes[0] ? notes : "TAKES A MINUTE OR TWO", 104, th.dim, 2);
      // The battery: only a low one asks to plug in.
      y = std::max(y, 128);
      const int pct = std::min(v.batteryPct, 100);
      if (v.power == UpdatePower::Low || v.power == UpdatePower::TooLow) {
        c.roundRect(12, y - 6, W - 24, 196 - y, 8, th.pink);
        c.roundRect(14, y - 4, W - 28, 192 - y, 6, th.face);
        // Lines of 16 characters at most: the box is 170 pixels wide beside the icon.
        c.icon(kPlugIcon, 22, y + 4, th.pink, 2);
        c.text(kSmall, 2, 50, y + 16, "PLUG IN FIRST", th.pink);
        if (v.power == UpdatePower::TooLow) snprintf(text, sizeof(text), "BATTERY TOO LOW");
        else snprintf(text, sizeof(text), "BATTERY %d%%", pct);
        c.text(kSmall, 2, 50, y + 34, text, th.pink);
      } else if (v.power == UpdatePower::Plugged) {
        const int tw = Canvas::measure(kSmall, 2, "PLUGGED IN"), iw = kBoltIcon.w * 2;
        const int x = W / 2 - (iw + 10 + tw) / 2;
        c.icon(kBoltIcon, x, y + 9, th.green, 2);
        c.text(kSmall, 2, x + iw + 10, y + 22, "PLUGGED IN", th.green);
      } else if (v.batteryPct >= 0) {
        snprintf(text, sizeof(text), "BATTERY %d%%", pct);
        c.text(kSmall, 2, W / 2, y + 22, text, th.dim, Align::Center);
      }
      break;
    }
    case UpdateStage::UpToDate: {
      if (v.devBuild) title(c, th, kUpdateIcon, th.faint, "UPDATES", th.text);
      else title(c, th, kCheckIcon, th.green, "UP TO DATE", th.text);
      snprintf(text, sizeof(text), "VERSION %s", shownVersion(v.running));
      c.text(kSmall, 2, W / 2, 84, text, th.hi, Align::Center);
      const char* line = v.devBuild   ? "TEST BUILD: UPDATE IT OVER USB."
                         : v.checking ? "CHECKING FOR UPDATES..."
                         : !v.checked ? ""
                         : v.checkOutcome == SyncOutcome::Ok ? "CHECKED JUST NOW."
                         : v.checkOutcome == SyncOutcome::NoWifi ? "COULDN'T CONNECT TO WI-FI."
                                                                : "COULDN'T CHECK. TRY AGAIN LATER.";
      wrapped(c, line, 120, v.checked && v.checkOutcome != SyncOutcome::Ok ? th.pink : th.dim, 3);
      break;
    }
    case UpdateStage::NoSlot:
      title(c, th, kUpdateIcon, th.faint, "UPDATES", th.text);
      wrapped(c, "THIS EGG NEEDS A USB UPDATE FIRST.", 96, th.dim, 3);
      break;
    case UpdateStage::Done:
      title(c, th, kCheckIcon, th.green, "UPDATED!", th.text);
      snprintf(text, sizeof(text), "NOW ON VERSION %s", shownVersion(v.version));
      c.text(kSmall, 2, W / 2, 84, text, th.hi, Align::Center);
      break;
    case UpdateStage::Stopped: {
      title(c, th, kUpdateIcon, th.pink, resumable(v.error) ? "UPDATE PAUSED" : "UPDATE FAILED", th.text);
      snprintf(text, sizeof(text), "VERSION %s", shownVersion(v.version));
      c.text(kSmall, 2, W / 2, 84, text, th.hi, Align::Center);
      wrapped(c, whyStopped(v.error), 114, th.pink, 3);
      reportLine(c, th, v.report);
      break;
    }
    case UpdateStage::Undone: {
      title(c, th, kUpdateIcon, th.pink, "UPDATE FAILED", th.text);
      int y = wrapped(c,
                      v.error == OtaError::Crashed ? "THE NEW VERSION KEPT CRASHING."
                                                   : "THE NEW VERSION DIDN'T WORK.",
                      92, th.pink, 2);
      snprintf(text, sizeof(text), "YOUR EGG IS BACK ON %s.", shownVersion(v.running));
      wrapped(c, text, y + 4, th.text, 2);
      reportLine(c, th, v.report);
      break;
    }
    default: break;
  }
  pageBar(c, th, s, v, t, next);
}

// An install: what it is doing and how far it has got.
void drawInstall(Canvas& c, const Theme& th, const ScreenState& s, const UpdateView& v, uint32_t t, Next& next) {
  char text[48];
  const uint32_t since = t - s.sinceMs;
  const char* heading = "DOWNLOADING";
  switch (v.stage) {
    case UpdateStage::Checking: heading = "GETTING READY"; break;
    case UpdateStage::Reconnecting: heading = "RECONNECTING"; break;
    case UpdateStage::Verifying: heading = "VERIFYING"; break;
    case UpdateStage::Restarting: heading = "INSTALLING"; break;
    case UpdateStage::Finishing: heading = "FINISHING UP"; break;
    default: break;
  }
  title(c, th, kUpdateIcon, th.hi, heading, th.text);
  snprintf(text, sizeof(text), "VERSION %s", shownVersion(v.version));
  c.text(kSmall, 2, W / 2, 84, text, th.hi, Align::Center);

  const bool counting = v.stage == UpdateStage::Downloading || v.stage == UpdateStage::Reconnecting ||
                        v.stage == UpdateStage::Verifying;
  if (counting) {
    progressBar(c, th, v.done, v.size, 98, v.stage == UpdateStage::Reconnecting ? th.faint : th.hi);
    const unsigned pct = v.size ? static_cast<unsigned>(static_cast<uint64_t>(std::min(v.done, v.size)) * 100 / v.size) : 0;
    snprintf(text, sizeof(text), "%u%%", pct);
    c.text(kBig, 3, W / 2, 146, text, th.text, Align::Center);
    if (v.stage == UpdateStage::Verifying) snprintf(text, sizeof(text), "FINISHING UP");
    else megabytes(v.done, v.size, text, sizeof(text));
    c.text(kSmall, 2, W / 2, 166, text, th.dim, Align::Center);
    if (v.stage == UpdateStage::Reconnecting) wrapped(c, "WAITING FOR WI-FI", 190, th.pink, 1);
    const BarKey keys[] = {{Key::Stop, kStopIcon, "STOP", th.pink}};
    bar(c, th, s, keys, 1, t, next);
    return;
  }
  const char* line = "";
  switch (v.stage) {
    case UpdateStage::Checking: line = "CONNECTING"; break;
    case UpdateStage::Restarting:
    case UpdateStage::Finishing: line = "DON'T TURN OFF OR UNPLUG THE EGG."; break;
    default: break;
  }
  int y = wrapped(c, line, 120, th.text, 2);
  c.text(kBig, 3, W / 2, y + 22, dots(since, next), th.hi, Align::Center);
  c.rect(0, BAR_Y, W, H - BAR_Y, th.panel);
  c.rect(0, BAR_Y, W, 2, th.faint);
  c.text(kSmall, 2, W / 2, 246, v.stage == UpdateStage::Checking ? "KEEP IT NEAR WI-FI" : "ALMOST DONE", th.dim,
         Align::Center);
}

}  // namespace

void drawUpdate(Canvas& c, const ScreenState& s, const ScreenStyle& st, uint32_t t, Next& next) {
  const Theme& th = themeFor(st.pet);
  const UpdateView& v = s.update;
  c.fill(th.sky);
  if (v.stage >= UpdateStage::Checking) drawInstall(c, th, s, v, t, next);
  else drawPage(c, th, s, v, t, next);
  holdFeedback(c, th, s, t, next);
}

void updateBanner(Canvas& c, const Theme& th, const ScreenState& s, uint32_t t, Next& next) {
  if (s.screen != Screen::Idle || s.idle.update != UpdateNotice::Banner) return;
  const char* label = "UPDATE READY";
  const int tw = Canvas::measure(kSmall, 2, label);
  const int w = 10 + kUpdateIcon.w + 8 + tw + 8 + 6 + 10, h = 24;
  const int x = W / 2 - w / 2, y = kBannerTop + 4;
  const bool pressed = s.pressed == Key::Update && before(t, s.pressedUntilMs);
  if (pressed) next.at(t, s.pressedUntilMs);
  c.roundRect(x - 2, y - 2, w + 4, h + 4, 8, th.hi);
  c.roundRect(x, y, w, h, 6, pressed ? th.face : th.panel);
  c.icon(kUpdateIcon, x + 10, y + (h - kUpdateIcon.h) / 2, th.hi, 1);
  c.text(kSmall, 2, x + 10 + kUpdateIcon.w + 8, y + 17, label, th.text);
  c.icon(kPlayIcon, x + w - 16, y + (h - 6) / 2, th.hi, 1);
}

void updateDot(Canvas& c, const Theme& th, int x, int y) {
  c.roundRect(x - 6, y - 6, 12, 12, 6, th.panel);
  c.roundRect(x - 4, y - 4, 8, 8, 4, th.pink);
}

}  // namespace kit
}  // namespace luna
