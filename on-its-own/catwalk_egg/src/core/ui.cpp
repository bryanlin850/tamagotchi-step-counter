#include "ui.h"

namespace luna {

namespace {

const Key kMenu[] = {Key::Stats, Key::Treasures, Key::Reminders, Key::Goal,
                     Key::Clock, Key::Height,    Key::Units,     Key::Sound};
const Key kLocalization[] = {Key::Language, Key::ClockFormat, Key::None, Key::None,
                             Key::None, Key::None, Key::None, Key::None};
const Key kCare[] = {Key::Feed, Key::Litter, Key::Fetch, Key::Play};

const Key* tiles(Bar bar, int& n) {
  switch (bar) {
    case Bar::Menu: n = 8; return kMenu;
    case Bar::Localization: n = 8; return kLocalization;
    case Bar::Care: n = 4; return kCare;
    default: n = 0; return nullptr;
  }
}

// A + over each number and a - under it, in `cols` columns across the screen.
Key spinKey(int cols, int x, int y) {
  static const Key up[] = {Key::Up0, Key::Up1, Key::Up2}, down[] = {Key::Down0, Key::Down1, Key::Down2};
  const int col = x * cols / kScreenW;
  if (y >= kSpinUpTop && y < kSpinUpBottom) return up[col];
  if (y >= kSpinDownTop && y < kSpinDownBottom) return down[col];
  return Key::None;
}

}  // namespace

int tileRows(Bar bar) {
  int n;
  tiles(bar, n);
  return n / 2;
}

Key tileAt(Bar bar, int i) {
  int n;
  const Key* t = tiles(bar, n);
  return i >= 0 && i < n ? t[i] : Key::None;
}

int bowAt(int x, int y) {
  if (y < kBarTop || y >= kScreenH || x < 0 || x >= kBowAreaW) return -1;
  return (y - kBarTop) * kBowRows / (kScreenH - kBarTop) * kBowCols + x * kBowCols / kBowAreaW;
}

Key keyAt(Bar bar, int x, int y) {
  if (x < 0 || x >= kScreenW || y < 0 || y >= kScreenH) return Key::None;
  if (bar == Bar::Game || bar == Bar::GameToys) {
    if (y < kGameBackTop) return Key::None;
    if (x < kGameBackW) return Key::Back;
    return bar == Bar::GameToys && x >= kScreenW - kGameBackW ? Key::Toys : Key::None;
  }
  if (bar == Bar::Find) return Key::Back;
  if (bar == Bar::Hatching) return Key::None;
  if (bar == Bar::Picker) {
    if (y < kBarTop) return Key::None;
    return x < kScreenW / 3 ? Key::Back : x >= kScreenW * 2 / 3 ? Key::NextPage : Key::None;
  }
  if (bar == Bar::TradeCard) return y < kBarTop ? Key::None : x < kScreenW / 2 ? Key::Back : Key::Trade;
  if (bar == Bar::Home && y < kBarTop) return Key::Pet;  // a tap on the cat pets him
  if (bar == Bar::Feed) return Key::Back;  // a tap anywhere ends it
  if (y < kBarTop) {
    if (int rows = tileRows(bar)) return tileAt(bar, y * rows / kBarTop * 2 + x * 2 / kScreenW);
    switch (bar) {
      case Bar::Treasures:
      case Bar::Toys:
        if (y >= kTreasureTop) return Key::None;
        return x < kPageArrowW ? Key::PrevPage : x >= kScreenW - kPageArrowW ? Key::NextPage : Key::None;
      case Bar::Reminders:
      case Bar::RemindersSetup:
        if (y < kRemindersTop) return Key::None;  // the title
        return y < (kRemindersTop + kBarTop) / 2 ? Key::RemindFood : Key::RemindLitter;
      case Bar::Reminder:
        if (y < kTimeTop) return Key::Toggle;
        if (y < kArrowTop) return x < kStepKeyW ? Key::Minus : x >= kScreenW - kStepKeyW ? Key::Plus : Key::None;
        return x < kScreenW / 3 ? Key::PrevTime : x >= kScreenW * 2 / 3 ? Key::NextTime : Key::None;
      case Bar::Goal:
      case Bar::GoalSetup:
        if (y < kGoalKeyTop) return Key::None;
        return x < kScreenW / 3 ? Key::Minus : x >= kScreenW * 2 / 3 ? Key::Plus : Key::None;
      case Bar::Litter: {
        static const Key clumps[] = {Key::Clump1, Key::Clump2, Key::Clump3};
        return y >= kLitterTop ? clumps[x * 3 / kScreenW] : Key::None;
      }
      case Bar::HeightFtIn: return y < kUnitsBottom ? Key::HeightUnits : spinKey(2, x, y);
      case Bar::HeightCm: return y < kUnitsBottom ? Key::HeightUnits : spinKey(2, x, y);
      case Bar::Date:
      case Bar::Time: return spinKey(3, x, y);
      case Bar::Time24: return spinKey(2, x, y);
      default: return Key::None;
    }
  }
  switch (bar) {
    case Bar::Home: {
      static const Key keys[] = {Key::Menu, Key::Care, Key::Info};
      return keys[x * 3 / kScreenW];
    }
    case Bar::Menu: return x < kScreenW / 3 ? Key::Back : x >= kScreenW * 2 / 3 ? Key::Localization : Key::None;
    case Bar::InfoEgg: return x < kScreenW / 3 ? Key::Back : Key::Localization;
    case Bar::Localization: return x < kScreenW / 3 ? Key::Back : Key::None;
    case Bar::Stats: return x < kScreenW / 2 ? Key::Back : Key::Page;
    case Bar::Info: return x < kScreenW / 2 ? Key::Back : Key::Reset;
    case Bar::ResetAsk:
    case Bar::Ask: return x < kScreenW / 2 ? Key::Back : Key::Yes;
    case Bar::Meet: return x < kScreenW / 2 ? Key::Reroll : Key::Keep;
    case Bar::Bow: return x < kBowAreaW ? Key::BowTie : Key::Next;
    case Bar::RemindersSetup:
    case Bar::GoalSetup:
    case Bar::HeightFtIn:
    case Bar::HeightCm:
    case Bar::Date:
    case Bar::Time:
    case Bar::Time24: return x < kScreenW / 2 ? Key::Back : Key::Next;
    case Bar::HomeEgg: return x < kScreenW / 3 ? Key::Info : Key::None;  // SHAKE beside it is no key
    case Bar::Reminder: {
      static const Key keys[] = {Key::Back, Key::AddTime, Key::RemoveTime};
      return keys[x * 3 / kScreenW];
    }
    case Bar::RingFood: return x < kScreenW / 2 ? Key::Feed : Key::Later;
    case Bar::RingLitter: return x < kScreenW / 2 ? Key::Litter : Key::Later;
    case Bar::Treasures: return x < kScreenW / 3 ? Key::Back : x >= kScreenW * 2 / 3 ? Key::Trade : Key::None;
    case Bar::None: break;
    default: return x < kScreenW / 3 ? Key::Back : Key::None;  // BACK, with the page's name beside it
  }
  return Key::None;
}

int treasureAt(int x, int y) {
  const int pitch = kTreasureCell + kTreasureGap;
  if (x < kTreasureLeft || y < kTreasureTop) return -1;
  int col = (x - kTreasureLeft) / pitch, row = (y - kTreasureTop) / kTreasureRowPitch;
  if (col >= kTreasureCols || (x - kTreasureLeft) % pitch >= kTreasureCell) return -1;
  if (row >= kTreasureRows || (y - kTreasureTop) % kTreasureRowPitch >= kTreasureRowPitch - 4) return -1;
  return row * kTreasureCols + col;
}

int pickerAt(int x, int y) {
  const int gap = kPickerPitchX - kPickerCell;
  if (x < kPickerLeft - gap / 2 || y < kPickerTop || y >= kBarTop) return -1;
  int col = (x - kPickerLeft + gap / 2) / kPickerPitchX, row = (y - kPickerTop) / kPickerRowPitch;
  if (col >= kPickerCols || row >= kPickerRows) return -1;
  return row * kPickerCols + col;
}

}  // namespace luna
