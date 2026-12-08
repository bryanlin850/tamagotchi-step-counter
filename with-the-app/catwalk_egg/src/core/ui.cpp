#include "ui.h"

namespace luna {

namespace {

const Key kMenuDog[] = {Key::Stats, Key::Reminders, Key::Units, Key::Sound, Key::Treasures, Key::Update};
const Key kMenuCat[] = {Key::Stats, Key::Reminders, Key::Goal, Key::Units, Key::Sound, Key::Treasures, Key::Update,
                        Key::None};
const Key kCareDog[] = {Key::Feed, Key::Fetch, Key::Play, Key::None};
const Key kCareCat[] = {Key::Feed, Key::Litter, Key::Fetch, Key::Play};

const Key* tiles(Bar bar, int& n) {
  switch (bar) {
    case Bar::MenuDog: n = 6; return kMenuDog;
    case Bar::MenuCat: n = 8; return kMenuCat;
    case Bar::CareDog: n = 4; return kCareDog;
    case Bar::CareCat: n = 4; return kCareCat;
    default: n = 0; return nullptr;
  }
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

Key keyAt(Bar bar, int x, int y) {
  if (x < 0 || x >= kScreenW || y < 0 || y >= kScreenH) return Key::None;
  if (bar == Bar::Info && y >= kPairTop && y < kPairBottom) return Key::Pair;
  if (bar == Bar::Game || bar == Bar::GameToys) {
    if (y < kGameBackTop) return Key::None;
    if (x < kGameBackW) return Key::Back;
    return bar == Bar::GameToys && x >= kScreenW - kGameBackW ? Key::Toys : Key::None;
  }
  if (bar == Bar::Find) return Key::Back;
  if (bar == Bar::Picker) {
    if (y < kBarTop) return Key::None;
    return x < kScreenW / 3 ? Key::Back : x >= kScreenW * 2 / 3 ? Key::NextPage : Key::None;
  }
  if (bar == Bar::TradeCard) return y < kBarTop ? Key::None : x < kScreenW / 2 ? Key::Back : Key::Trade;
  // UPDATE READY opens UPDATE; anywhere else on the pet's scene pets it too.
  if (bar == Bar::HomeBanner && y >= kBannerTop && y < kBannerBottom) return Key::Update;
  if (bar == Bar::HomeBanner) bar = Bar::Home;
  if (bar == Bar::Home && y < kBarTop) return Key::Pet;
  // An install: the whole bar is STOP.
  if (bar == Bar::Updating) return y >= kBarTop ? Key::Stop : Key::None;
  if (bar == Bar::UpdateOk) return y >= kBarTop ? Key::Back : Key::None;  // UPDATE DONE or FAILED: OK
  if (bar == Bar::Feed) return Key::Back;  // a tap anywhere ends it
  if (y < kBarTop) {
    if (int rows = tileRows(bar)) return tileAt(bar, y * rows / kBarTop * 2 + x * 2 / kScreenW);
    switch (bar) {
      case Bar::Treasures:  // above the places, as far down as the arrows are drawn
      case Bar::TreasurePairs:  // a cat's pairs start higher
      case Bar::Toys:
        if (y >= (bar == Bar::TreasurePairs ? kGoldPairTop : kTreasureTop)) return Key::None;
        return x < kPageArrowW ? Key::PrevPage : x >= kScreenW - kPageArrowW ? Key::NextPage : Key::None;
      case Bar::RemindersDog: return y < kBarTop / 2 ? Key::RemindWalk : Key::RemindFood;
      case Bar::RemindersCat: return y < kBarTop / 2 ? Key::RemindFood : Key::RemindLitter;
      case Bar::Reminder:
        if (y < kTimeTop) return Key::Toggle;
        if (y < kArrowTop) return x < kStepKeyW ? Key::Minus : x >= kScreenW - kStepKeyW ? Key::Plus : Key::None;
        return x < kScreenW / 3 ? Key::PrevTime : x >= kScreenW * 2 / 3 ? Key::NextTime : Key::None;
      case Bar::Goal:
        if (y < kGoalKeyTop) return Key::None;
        return x < kScreenW / 3 ? Key::Minus : x >= kScreenW * 2 / 3 ? Key::Plus : Key::None;
      case Bar::Litter: {
        static const Key clumps[] = {Key::Clump1, Key::Clump2, Key::Clump3};
        return y >= kLitterTop ? clumps[x * 3 / kScreenW] : Key::None;
      }
      default: return Key::None;
    }
  }
  switch (bar) {
    case Bar::Home: {
      static const Key keys[] = {Key::Menu, Key::Care, Key::Info};
      return keys[x * 3 / kScreenW];
    }
    case Bar::Stats: return x < kScreenW / 2 ? Key::Back : Key::Page;
    case Bar::Update: return x < kScreenW / 2 ? Key::Back : Key::Install;
    case Bar::Info: return x < kScreenW / 2 ? Key::Back : Key::SyncNow;
    case Bar::HomeEgg: return x < kScreenW / 3 ? Key::Info : Key::None;  // SHAKE beside it is no key
    case Bar::Setup: return x < kScreenW / 3 ? Key::Cancel : Key::None;  // CANCEL where BACK is elsewhere
    case Bar::Reminder: {
      static const Key keys[] = {Key::Back, Key::AddTime, Key::RemoveTime};
      return keys[x * 3 / kScreenW];
    }
    case Bar::RingFood: return x < kScreenW / 2 ? Key::Feed : Key::Later;
    case Bar::RingLitter: return x < kScreenW / 2 ? Key::Litter : Key::Later;
    case Bar::RingWalk: return x >= kScreenW / 2 ? Key::Later : Key::None;  // HOLD BOOT TO WALK beside it
    case Bar::Treasures:
    case Bar::TreasurePairs: return x < kScreenW / 3 ? Key::Back : x >= kScreenW * 2 / 3 ? Key::Trade : Key::None;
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

int pairAt(int x, int y) {
  const int gap = kGoldPairPitchX - kGoldPairW;
  if (x < kGoldPairLeft - gap / 2 || y < kGoldPairTop || y >= kBarTop) return -1;
  const int col = (x - kGoldPairLeft + gap / 2) / kGoldPairPitchX, row = (y - kGoldPairTop) / kGoldPairPitchY;
  if (col >= kGoldPairCols || row >= kGoldPairRows) return -1;
  return row * kGoldPairCols + col;
}

bool treasureFound(Pet pet, const TreasuresView& v, int item) {
  if (v.counts[item]) return true;
  const int source = v.cat ? goldSource(pet, item) : -1;
  return source >= 0 && v.counts[source];
}

int treasuresShown(Pet pet, const TreasuresView&, int out[kMaxItems]) { return treasureOrder(pet, out); }

int pickerAt(int x, int y) {
  const int gap = kPickerPitchX - kPickerCell;
  if (x < kPickerLeft - gap / 2 || y < kPickerTop || y >= kBarTop) return -1;
  int col = (x - kPickerLeft + gap / 2) / kPickerPitchX, row = (y - kPickerTop) / kPickerRowPitch;
  if (col >= kPickerCols || row >= kPickerRows) return -1;
  return row * kPickerCols + col;
}

}  // namespace luna
