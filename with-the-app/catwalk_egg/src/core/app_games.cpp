// app_games.cpp
// The App's games and finds (app.h): FETCH and PLAY from CARE (game.h), what the pet finds after a
// walk or at a share of the day's goal (finds.h), its reveal, and TREASURES on MENU.
//
//   CARE --FETCH or PLAY--> GAME --BACK, or a BOOT or PWR press--> CARE
//   GAME --TOYS (once one of its toys is found)--> TOYS --a found toy, BACK, BOOT or PWR--> GAME
//   a cat's: CARE --FETCH or PLAY--> PICKER --a toy--> GAME --BACK...--> HOME with +N (3 catches with a
//            treasure), else CARE; PICKER --BACK, BOOT or PWR--> CARE
//   MENU --TREASURES--> TREASURES --BACK, or a BOOT or PWR press--> MENU
//   TREASURES (a cat's) --TRADE--> its trade card --TRADE or BACK--> TREASURES
//   SUMMARY (a walk kept) --> FIND (what the dog found) --> SYNC
//   IDLE, lit, with a cat's find not shown yet (after FED!) --> FIND --> IDLE
//
// A game reads the finger on every pass: the touch that opened it is not a throw, and one that lands
// on BACK leaves. The dog's plays with the toy last picked on its TOYS page (finds.h), or its own; a
// cat picks his before each game (toys.h), and a game he leaves after 3 catches with a treasure gives
// its hearts and uses it up, or keeps it when it gives none. Touching keeps the screen lit; 30 s
// without, it goes dark and home, as the other screens do, which leaves the game as BACK does. A find's reveal plays its clips, then its card stays up until a tap (a tap during the
// clips skips to the card); after a walk the card goes on to the sync by itself after 10 s.
#include <string.h>

#include <algorithm>

#include "app.h"

namespace luna {

// ---------------------------------------------------------------- games

namespace {
Use useOf(GameKind k) { return k == GameKind::Fetch ? Use::Fetch : Use::Play; }
}  // namespace

void App::startGame(GameKind kind, uint32_t nowMs) {
  if (cat()) {  // his toy first
    openPicker(kind, nowMs);
    return;
  }
  game_.start(kind, cat(), nowMs);
  giveToy(nowMs);
  gameTouchIgnored_ = touching_;  // the tap on FETCH or PLAY throws nothing
  lastInputMs_ = nowMs;
  setMode(Mode::Game, nowMs);
}

void App::giveToy(uint32_t) {
  const Pet pet = cat() ? Pet::Cat : Pet::Dog;
  const Use use = useOf(game_.view().kind);
  game_.setToy(finds_.toy(pet, use), finds_.hasToys(pet, use));
}

void App::openPicker(GameKind kind, uint32_t nowMs) {
  pickerKind_ = kind;
  pickerPage_ = 0;
  lastInputMs_ = nowMs;
  setMode(Mode::Picker, nowMs);
}

void App::updatePicker(uint32_t nowMs, Event boot, Event pwr, Key key) {
  if (boot == Event::Long) {
    if (walks()) startWalk(nowMs);
    return;
  }
  if (key == Key::Back || boot == Event::Short || pwr == Event::Short) {
    setMode(Mode::Care, nowMs);
    return;
  }
  if (pwr == Event::Long) {
    startSync();
    return;
  }
  Toy toys[kMaxPickerToys];
  const int n = pickerToys(finds_, toys_, useOf(pickerKind_), toys, kMaxPickerToys);
  int missing[kMaxItems];  // after his toys, a ? each: nothing to pick
  const int pages = pickerPages(n + pickerMissing(finds_, useOf(pickerKind_), missing, kMaxItems));
  if (key == Key::NextPage) {
    if (pages > 1) {
      pickerPage_ = (pickerPage_ + 1) % pages;
      render(nowMs);
    }
    return;
  }
  if (!tapNew_) return;
  const int place = pickerAt(tapX_, tapY_);
  const int at = pickerPage_ * kPickerPerPage + place;
  if (place < 0 || at >= n || toys_.count(finds_, toys[at]) == 0) return;  // one used up stays, x0
  playToy(toys[at], nowMs);
}

// The game, with the toy picked on it.
void App::playToy(const Toy& toy, uint32_t nowMs) {
  game_.start(pickerKind_, true, nowMs);
  game_.setToy(toy.item, false, toy.gold);
  game_.setGoal(true);
  gameToy_ = toy;
  gameOn_ = true;
  gameTouchIgnored_ = touching_;  // the tap on the toy throws nothing
  lastInputMs_ = nowMs;
  setMode(Mode::Game, nowMs);
}

// The cat's game is over, however it ended: 3 catches with a treasure give what it is worth, and use
// it up when that is more than 0. Once a game.
bool App::settleGame() {
  if (!gameOn_) return false;
  gameOn_ = false;
  if (game_.view().count < kMinCatches || gameToy_.own()) return false;
  const bool valid = d_.clock.valid();
  const uint8_t hearts = toys_.play(finds_, gameToy_, game_.view().kind, valid ? today() : -1,
                                    valid ? d_.clock.nowUtc() : 0, valid);
  if (hearts) d_.storage.saveToys(toys_);
  gainAtHome(game_.view().kind == GameKind::Fetch ? CatCare::Fetch : CatCare::Play, hearts, nowMs_, gameToy_,
             toys_.count(finds_, gameToy_));
  return true;
}

uint8_t App::gameHeartsToday() { return toys_.dayHearts(d_.clock.valid() ? today() : -1); }

void App::updateGame(uint32_t nowMs, Event boot, Event pwr, Key key) {
  if (boot == Event::Long) {
    if (walks()) startWalk(nowMs);
    return;
  }
  if (key == Key::Back || boot == Event::Short || pwr == Event::Short) {
    backFromGame(nowMs);
    return;
  }
  if (key == Key::Toys) {
    openToys(nowMs);
    return;
  }
  if (pwr == Event::Long) {  // PWR held a second and let go syncs, as on the other screens
    startSync();
    return;
  }
  if (!touching_) gameTouchIgnored_ = false;
  const bool down = touching_ && !gameTouchIgnored_;
  if (down) lastInputMs_ = nowMs;  // playing keeps the screen lit
  uint8_t ev = game_.update(nowMs, down, touchX_, touchY_);
  if (ev & Game::kThrown) beep(Beep::Throw);
  if (ev & Game::kReturned) beep(Beep::Fetched);
  if (ev & Game::kCaught) beep(cat() ? Beep::Fetched : Beep::Squeak);
  if (screenOn_ && (ev || nowMs - gameFrameMs_ >= kGameFrameMs)) render(nowMs);
}

// Back to CARE; a cat whose game counted goes home, where his bar shows what it was worth.
void App::backFromGame(uint32_t nowMs) {
  setMode(settleGame() ? Mode::Idle : Mode::Care, nowMs);
}

// ---------------------------------------------------------------- TREASURES

void App::openTreasures(uint32_t nowMs) {
  treasureSel_ = -1;
  treasurePage_ = 0;
  tradeCard_ = traded_ = false;
  setMode(Mode::Treasures, nowMs);
}

// TRADE on a treasure's card: 10 of it for a gold copy, back on TREASURES with it named. Under 10
// it is greyed, and does nothing.
void App::trade(uint32_t nowMs) {
  if (!toys_.canTrade(finds_, treasureSel_)) return;
  const bool valid = d_.clock.valid();
  tradeCard_ = false;
  if (toys_.trade(finds_, treasureSel_, valid ? d_.clock.nowUtc() : 0, valid)) {
    d_.storage.saveToys(toys_);
    traded_ = true;
    beep(Beep::Found);
  }
  render(nowMs);
}

TreasuresView App::treasuresView() const {
  TreasuresView v;
  const Pet pet = cat() ? Pet::Cat : Pet::Dog;
  v.cat = cat();
  for (int i = 0; i < itemCount(pet); i++) {
    v.counts[i] = finds_.count(pet, i);
    if (v.cat) {
      v.counts[i] = static_cast<uint16_t>(std::min<int>(UINT16_MAX, v.counts[i] + finds_.goldCount(pet, i)));
      v.left[i] = static_cast<uint16_t>(toys_.left(finds_, i));
      v.gold[i] = static_cast<uint16_t>(toys_.goldLeft(finds_, i));
    }
  }
  v.selected = treasureSel_;
  v.page = treasurePage_;
  v.trade = tradeCard_;
  v.traded = traded_;
  return v;
}

// The page before or after, round from the last to the first; false with only one.
static bool turnPage(int& page, int pages, Key key) {
  if (pages < 2 || (key != Key::PrevPage && key != Key::NextPage)) return false;
  page = (page + (key == Key::NextPage ? 1 : pages - 1)) % pages;
  return true;
}

void App::updateTreasures(uint32_t nowMs, Event boot, Event pwr, Key key) {
  if (boot == Event::Long) {
    if (walks()) startWalk(nowMs);
    return;
  }
  if (tradeCard_) {  // a treasure's trade card: TRADE, or back to TREASURES
    if (key == Key::Trade) {
      trade(nowMs);
    } else if (key == Key::Back || boot == Event::Short || pwr == Event::Short) {
      tradeCard_ = false;
      render(nowMs);
    } else if (pwr == Event::Long) {
      startSync();
    }
    return;
  }
  if (key == Key::Back || boot == Event::Short || pwr == Event::Short) {
    backFromTreasures(nowMs);
    return;
  }
  if (pwr == Event::Long) {
    startSync();
    return;
  }
  if (key == Key::Trade) {  // a cat's, of a treasure he has found: the card says what a trade takes
    if (cat() && treasureSel_ >= 0 && tradable(Pet::Cat, treasureSel_) && finds_.found(Pet::Cat, treasureSel_)) {
      tradeCard_ = true;
      render(nowMs);
    }
    return;
  }
  // As drawn: a cat's pairs and the dog's places, in treasureOrder.
  const Pet pet = cat() ? Pet::Cat : Pet::Dog;
  int order[kMaxItems];
  const int items = treasuresShown(pet, treasuresView(), order);
  const int perPage = cat() ? kGoldPairsPerPage : kTreasuresPerPage;
  if (turnPage(treasurePage_, cat() ? pairPages(items) : treasurePages(items), key)) {
    render(nowMs);
    return;
  }
  if (!tapNew_) return;
  const int place = cat() ? pairAt(tapX_, tapY_) : treasureAt(tapX_, tapY_);
  const int at = treasurePage_ * perPage + place;
  if (place < 0 || at >= items) return;
  // A cat's one he has found, but the star: straight to its trade card (Bryan, 8 December 2026).
  const bool card = cat() && tradable(Pet::Cat, order[at]) && finds_.found(Pet::Cat, order[at]);
  if (order[at] != treasureSel_ || traded_ || card) {
    treasureSel_ = order[at];
    traded_ = false;
    tradeCard_ = card;
    render(nowMs);
  }
}

void App::backFromTreasures(uint32_t nowMs) { setMode(Mode::Menu, nowMs); }

// ---------------------------------------------------------------- a game's TOYS

void App::openToys(uint32_t nowMs) {
  toyLocked_ = -1;
  toysPage_ = 0;
  setMode(Mode::Toys, nowMs);
}

ToysView App::toysView() {
  ToysView v;
  v.pet = cat() ? Pet::Cat : Pet::Dog;
  if (mode_ == Mode::Picker) {  // a cat's picker
    v.picker = true;
    v.kind = pickerKind_;
    v.page = pickerPage_;
    v.toyCount = pickerToys(finds_, toys_, useOf(pickerKind_), v.toys, kMaxPickerToys);
    v.missingCount = pickerMissing(finds_, useOf(pickerKind_), v.missing, kMaxItems);
    const int32_t day = d_.clock.valid() ? today() : -1;
    v.gameDone = toys_.hearts(day, pickerKind_) >= kMaxGameHearts;
    for (int i = 0; i < v.toyCount; i++) {
      v.left[i] = static_cast<int16_t>(toys_.count(finds_, v.toys[i]));
      v.worth[i] = toys_.worth(v.toys[i], day, pickerKind_);
    }
    return v;
  }
  v.kind = game_.view().kind;
  v.inUse = game_.view().toy;
  for (int i = 0; i < itemCount(v.pet); i++) v.counts[i] = finds_.count(v.pet, i);
  v.locked = toyLocked_;
  v.page = toysPage_;
  return v;
}

void App::updateToys(uint32_t nowMs, Event boot, Event pwr, Key key) {
  if (boot == Event::Long) {
    if (walks()) startWalk(nowMs);
    return;
  }
  if (key == Key::Back || boot == Event::Short || pwr == Event::Short) {
    backToGame(nowMs);
    return;
  }
  if (pwr == Event::Long) {
    startSync();
    return;
  }
  // Its own toy in the first place, then its treasures in TREASURES order.
  const Pet pet = cat() ? Pet::Cat : Pet::Dog;
  const Use use = useOf(game_.view().kind);
  int toys[kMaxItems];
  const int n = toysFor(pet, use, toys);
  if (turnPage(toysPage_, treasurePages(n + 1), key)) {
    render(nowMs);
    return;
  }
  if (!tapNew_) return;
  const int place = treasureAt(tapX_, tapY_);
  const int at = toysPage_ * kTreasuresPerPage + place;
  if (place < 0 || at > n) return;
  const int item = at == 0 ? kNoToy : toys[at - 1];
  if (finds_.setToy(pet, use, item)) {  // found (or its own): play with it
    d_.storage.saveFinds(finds_);
    backToGame(nowMs);
  } else if (item != toyLocked_) {  // not found yet: say so
    toyLocked_ = item;
    render(nowMs);
  }
}

void App::backToGame(uint32_t nowMs) {
  giveToy(nowMs);
  gameTouchIgnored_ = touching_;  // the tap that picked it throws nothing
  lastInputMs_ = nowMs;
  setMode(Mode::Game, nowMs);
}

// ---------------------------------------------------------------- finds

uint32_t App::random32() {
  uint8_t r[4];
  d_.board.randomBytes(r, sizeof(r));
  return static_cast<uint32_t>(r[0]) | static_cast<uint32_t>(r[1]) << 8 | static_cast<uint32_t>(r[2]) << 16 |
         static_cast<uint32_t>(r[3]) << 24;
}

int App::pickFind(Pet pet) { return pickItem(pet, finds_.last(pet), random32()); }

// Counted and queued to be shown; the caller saves. A find whose clock is unset is counted but never
// sent.
void App::addFind(const Find& f, bool clockValid) {
  FindView v;
  v.isNew = finds_.add(f, clockValid);
  v.pet = f.pet;
  v.item = f.item;
  v.gold = f.gold && canFindGold(f.pet, f.item);
  v.count = finds_.count(f.pet, f.item);
  if (f.pet == Pet::Cat) {  // what he has of it now: a cat's get used up (toys.h)
    const bool gold = v.gold || itemAt(Pet::Cat, f.item).rarity == Rarity::Rare;
    v.count = static_cast<uint16_t>(gold ? toys_.goldLeft(finds_, f.item) : toys_.left(finds_, f.item));
  }
  v.goalPct = f.goalPct;
  v.kinds = finds_.kinds(f.pet);
  if (revealCount_ == kMaxReveals) {  // the oldest goes unshown; it is in TREASURES all the same
    memmove(reveals_, reveals_ + 1, sizeof(reveals_[0]) * (kMaxReveals - 1));
    revealCount_--;
    if (revealsLit_ > 0) revealsLit_--;
  }
  reveals_[revealCount_++] = v;
}

// A dog's walk the egg keeps (30 s or more) finds something; its walk_id is its start.
void App::findAfterWalk(const Walk& w) {
  Find f;
  f.pet = Pet::Dog;
  f.item = static_cast<uint8_t>(pickFind(Pet::Dog));
  f.atUtc = w.endEpoch;
  f.walkStart = w.startEpoch;
  // A walk on an unset clock goes up later with its times moved; its find would name the wrong walk.
  addFind(f, !walkClockUnset_ && d_.clock.valid());
  d_.storage.saveFinds(finds_);
}

// A cat finds something as the day's steps pass 25, 50, 75 and 100 % of its goal, once a day each.
// Only with a clock: steps counted without one have no day yet. Shares passed together find one
// each, a second apart (the backend keeps one of an item a second), saved with their shares at once.
void App::findsForGoal() {
  if (!cat() || !d_.clock.valid()) return;
  const StepDay& today = log_.today();
  if (today.day < 0) return;
  const uint8_t had = finds_.sharesFound(today.day);
  const uint8_t fresh = static_cast<uint8_t>(sharesReached(today.steps, today.goal) & ~had);
  if (!fresh) return;
  uint32_t at = d_.clock.nowUtc();
  if (lastCatFindAt_ >= at && lastCatFindAt_ - at < static_cast<uint32_t>(kGoalShares)) at = lastCatFindAt_ + 1;
  for (int share = 0; share < kGoalShares; share++) {
    if (!(fresh & 1 << share)) continue;
    Find f;
    f.pet = Pet::Cat;
    f.item = static_cast<uint8_t>(pickFind(Pet::Cat));
    f.gold = pickGold(Pet::Cat, f.item, random32());
    f.atUtc = at++;
    f.goalPct = goalPctOfShare(share);
    addFind(f, true);
    lastCatFindAt_ = f.atUtc;
  }
  finds_.markShares(today.day, had | fresh);
  d_.storage.saveFinds(finds_);
}

// A cat's finds wait for someone to look: they show on the home screen once the screen next lights
// (one that came while it was lit waits for the time after), after FED!, with no button down.
bool App::revealDue() const {
  return revealsLit_ > 0 && mode_ == Mode::Idle && screenOn_ && !syncAfterReveals_ && !fedPending_ &&
         !fedUntilMs_ && !boot_.held() && !pwr_.held();
}

// After the keys, each pass: a walk's sync once its find is done with (however that ended), or a
// find to show. True when it started the sync.
bool App::afterKeysForFinds(uint32_t nowMs) {
  if (syncAfterReveals_ && mode_ != Mode::Find) {
    syncAfterReveals_ = false;
    revealCount_ = revealsLit_ = 0;  // the walk's find went unseen (the screen timed out): it is in TREASURES
    startSync();
    return true;
  }
  if (revealDue()) startReveal(nowMs);
  return false;
}

void App::startReveal(uint32_t nowMs) {
  revealing_ = reveals_[0];
  memmove(reveals_, reveals_ + 1, sizeof(reveals_[0]) * (kMaxReveals - 1));
  revealCount_--;
  if (revealsLit_ > 0) revealsLit_--;
  // The ones that show now after this: a walk's, or those waiting when the screen lit.
  revealing_.more = static_cast<uint8_t>(syncAfterReveals_ ? revealCount_ : std::min(revealCount_, revealsLit_));
  revealMs_ = nowMs;
  cardAtMs_ = nowMs + findCardMs(revealing_.pet);
  revealBeeped_ = false;
  if (syncAfterReveals_) lastInputMs_ = nowMs;  // a walk's: lit through its card's wait
  setMode(Mode::Find, nowMs);
}

void App::updateFind(uint32_t nowMs, Event boot, Event pwr, Key key) {
  const bool cardUp = static_cast<int32_t>(nowMs - cardAtMs_) >= 0;
  if (!revealBeeped_ && (cardUp || nowMs - revealMs_ >= findHeldFromMs(revealing_.pet))) {
    revealBeeped_ = true;  // ta-da as the item comes out
    beep(Beep::Found);
  }
  if (pwr == Event::Long) {  // a sync now; a walk's find was on its way to one anyway
    syncAfterReveals_ = false;
    startSync();
    return;
  }
  const bool press = key == Key::Back || boot == Event::Short || pwr == Event::Short;
  if (press && !cardUp) {  // straight to the card
    revealing_.cardNow = true;
    cardAtMs_ = nowMs;
    render(nowMs);
    return;
  }
  const bool waited = syncAfterReveals_ && cardUp && nowMs - cardAtMs_ >= kFindCardWaitMs;
  if (!press && !waited) return;
  if (revealing_.more) {
    startReveal(nowMs);
    revealing_.cardNow = true;  // the next of several: its card at once
    cardAtMs_ = nowMs;
    render(nowMs);
  } else {
    endReveals(nowMs);
  }
}

void App::endReveals(uint32_t nowMs) {
  if (syncAfterReveals_) {
    syncAfterReveals_ = false;
    startSync();
  } else {
    setMode(Mode::Idle, nowMs);
  }
}

}  // namespace luna
