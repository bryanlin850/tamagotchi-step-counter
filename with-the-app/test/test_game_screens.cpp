// The games', the finds' and TREASURES' screens (game_screens.h), drawn on a computer from a game
// played by test code. Set LUNA_SCREENS_DIR to also write a few stills there as .ppm, and
// LUNA_GAME_FRAMES_DIR to write whole played games frame by frame (40 ms apart) for previews:
// tools/game-preview/make_gifs.py turns them into GIFs.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <vector>

#include "../catwalk_egg/src/core/finds.h"
#include "../catwalk_egg/src/core/game.h"
#include "../catwalk_egg/src/core/game_screens.h"
#include "../catwalk_egg/src/core/screens.h"
#include "check.h"

using namespace luna;

namespace {

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};

void writePpm(const Frame& f, const std::string& path) {
  FILE* out = fopen(path.c_str(), "wb");
  if (!out) return;
  fprintf(out, "P6\n%d %d\n255\n", kScreenW, kScreenH);
  for (uint16_t c : f.px) {
    int r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    unsigned char rgb[3] = {static_cast<unsigned char>(r << 3 | r >> 2), static_cast<unsigned char>(g << 2 | g >> 4),
                            static_cast<unsigned char>(b << 3 | b >> 2)};
    fwrite(rgb, 1, 3, out);
  }
  fclose(out);
}

void save(const Frame& f, const char* name) {
  const char* dir = getenv("LUNA_SCREENS_DIR");
  if (dir) writePpm(f, std::string(dir) + "/" + name + ".ppm");
}

// A played game's frames, for previews: <dir>/<name>/frame-0001.ppm ...
struct Recorder {
  std::string dir;
  int n = 0;
  explicit Recorder(const char* name) {
    const char* base = getenv("LUNA_GAME_FRAMES_DIR");
    if (!base) return;
    dir = std::string(base) + "/" + name;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) dir.clear();
  }
  bool on() const { return !dir.empty(); }
  void add(const Frame& f) {
    if (!on()) return;
    char name[32];
    snprintf(name, sizeof(name), "/frame-%04d.ppm", ++n);
    writePpm(f, dir + name);
  }
};

ScreenStyle styleFor(Pet pet) {
  ScreenStyle st;
  st.pet = pet;
  strncpy(st.petName, pet == Pet::Cat ? "Waymond" : "Luna", sizeof(st.petName) - 1);
  return st;
}

// Plays a scripted game through the model, drawing every frame; `finger` says where the finger is
// at each time (ms from the start), or down = false.
struct Script {
  struct Touch {
    bool down;
    int x, y;
  };
  std::function<Touch(uint32_t)> finger;
};

uint32_t play(Pet pet, GameKind kind, uint32_t ms, const std::function<Script::Touch(uint32_t)>& finger, Recorder& rec,
              Game* out = nullptr, int toy = kNoToy) {
  Game g;
  ScreenModel m;
  ScreenStyle st = styleFor(pet);
  Frame f;
  const uint32_t t0 = 10000;
  g.start(kind, pet == Pet::Cat, t0);
  g.setToy(toy, toy != kNoToy);
  uint32_t drawn = 0;
  for (uint32_t t = 0; t <= ms; t += 10) {
    Script::Touch to = finger(t);
    g.update(t0 + t, to.down, to.x, to.y);
    m.showGame(g.view(), t0 + t);
    if (t % 40 == 0) {
      drawScreen(f.c, m.state(), st, t0 + t);
      rec.add(f);
      drawn++;
    }
  }
  if (out) *out = g;
  return drawn;
}

// A finger swiping from (x0, y0) to (x1, y1) between `at` and `at + ms`.
std::function<Script::Touch(uint32_t)> swipeAt(uint32_t at, uint32_t ms, int x0, int y0, int x1, int y1,
                                                std::function<Script::Touch(uint32_t)> then = nullptr) {
  return [=](uint32_t t) -> Script::Touch {
    if (t >= at && t <= at + ms) {
      int dt = static_cast<int>(t - at);
      return {true, x0 + (x1 - x0) * dt / static_cast<int>(ms), y0 + (y1 - y0) * dt / static_cast<int>(ms)};
    }
    if (then) return then(t);
    return {false, 0, 0};
  };
}

}  // namespace

TEST(game_cat_moves_last_as_long_as_his_clips) {
  // The game's and the reveal's timings are Waymond's clips' lengths, and a clip measured for where
  // he holds things has a spot for each of its frames.
  using kit::Art;
  CHECK_EQ(Game::kCatPickupMs, kit::art(Art::PetCatPounce).loop_ms);
  CHECK_EQ(Game::kPounceMs, kit::art(Art::PetCatPounce).loop_ms);
  CHECK_EQ(Game::kCatDropMs, kit::art(Art::PetCatDrop).loop_ms);
  CHECK_EQ(Game::kSwipeMs, kit::art(Art::PetCatSwipe).loop_ms);
  CHECK_EQ(findClipMs(Pet::Cat), kit::art(Art::PetCatFind).loop_ms);
  CHECK_EQ(kPresentClipMs, kit::art(Art::PetCatPresent).loop_ms);
  int measured = 0;
  for (int m = 0; m <= static_cast<int>(PetMove::Hold); m++) {
    const PetClip& clip = petClip(Pet::Cat, static_cast<PetMove>(m));
    if (!clip.held) continue;
    measured++;
    CHECK_EQ(static_cast<int>(clip.heldFrames), static_cast<int>(kit::art(clip.art).frame_count));
  }
  CHECK_EQ(measured, 3);  // the pickup, the carry and the drop
}

TEST(game_screen_draws_every_move_for_both_pets) {
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    for (int m = 0; m <= static_cast<int>(PetMove::Hold); m++) {
      ScreenModel model;
      GameView v;
      v.kind = m >= static_cast<int>(PetMove::Watch) ? GameKind::Play : GameKind::Fetch;
      v.move = static_cast<PetMove>(m);
      v.moveSinceMs = 100;
      v.petX = 120;
      v.petY = 244;
      v.petScale = Game::kHomeScale;
      v.ballX = 160;
      v.ballY = 200;
      v.faceLeft = m % 2;
      model.showGame(v, 1000);
      Frame f;
      uint32_t next = drawScreen(f.c, model.state(), styleFor(pet), 1500);
      CHECK(next != kNever);  // it animates
      for (uint16_t px : f.px) CHECK(px != 0x1234);  // every pixel drawn
      const PetClip& clip = petClip(pet, static_cast<PetMove>(m));
      CHECK(clip.mouthX <= 100 && clip.mouthY <= 100);
      CHECK(clip.speedPct > 0);
    }
  }
}

TEST(game_screen_survives_the_pet_and_ball_off_the_edges) {
  ScreenModel model;
  GameView v;
  v.move = PetMove::Run;
  v.petX = 400;  // well off the right
  v.petY = 290;
  v.petScale = 300;
  v.ballX = -90;
  v.ballY = 5;
  v.ballZ = 200;
  v.ballScale = 40;
  model.showGame(v, 0);
  Frame f;
  drawScreen(f.c, model.state(), styleFor(Pet::Dog), 100);
  v.ballHeld = true;
  v.petX = -150;
  model.showGame(v, 0);
  drawScreen(f.c, model.state(), styleFor(Pet::Cat), 100);
  CHECK(true);  // ASan would have stopped it
}

TEST(game_screen_ball_is_where_the_game_says) {
  Game g;
  g.start(GameKind::Fetch, false, 0);
  ScreenModel model;
  model.showGame(g.view(), 0);
  Frame f;
  drawScreen(f.c, model.state(), styleFor(Pet::Dog), 0);
  save(f, "game-fetch-dog");
  // The tennis ball at its spot at the bottom, yellow-green.
  uint16_t ball = f.c.at(Game::kHomeX - 2, Game::kBallRestY - 1);
  int r = ball >> 11, gr = ball >> 5 & 63, b = ball & 31;
  CHECK(r > 20 && gr > 40 && b < 16);
  // BACK in the corner, and the count.
  CHECK(keyAt(Bar::Game, 30, 258) == Key::Back);
  CHECK(keyAt(Bar::Game, 120, 258) == Key::None);
  CHECK(keyAt(Bar::Game, 30, 100) == Key::None);
}

TEST(game_screen_previews) {
  // Stills for LUNA_SCREENS_DIR, and whole games for LUNA_GAME_FRAMES_DIR.
  {
    Recorder rec("fetch-dog");
    auto finger = swipeAt(1000, 90, 120, 250, 175, 150, swipeAt(9000, 70, 110, 240, 30, 200));
    CHECK(play(Pet::Dog, GameKind::Fetch, 15000, finger, rec) > 300);
  }
  {
    Recorder rec("fetch-cat");
    auto finger = swipeAt(1000, 110, 120, 250, 60, 150, swipeAt(8000, 80, 100, 240, 230, 230));
    play(Pet::Cat, GameKind::Fetch, 14000, finger, rec);
  }
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    Recorder rec(pet == Pet::Cat ? "play-cat" : "play-dog");
    // Hangs from the top; the finger takes it across the screen, up high, and the pet runs under it
    // and leaps to grab it. The finger stays down through the catch, which starts nothing; lifted and
    // down again, it is game on, and at the end the finger lets the toy go.
    auto finger = [](uint32_t t) -> Script::Touch {
      if (t < 1500) return {false, 0, 0};
      if (t < 5500) return {true, 200, 50};
      if (t < 6000) return {false, 0, 0};
      if (t < 7150) return {true, 60, 90};
      if (t < 7700) return {true, 60 + static_cast<int>((t - 7150) / 4), 60};
      if (t < 11000) return {true, 198, 60};
      if (t < 12500) return {false, 0, 0};
      if (t < 13000) return {true, 120, 40};
      return {false, 0, 0};
    };
    Game g;
    play(pet, GameKind::Play, 15000, finger, rec, &g);
    CHECK(g.view().count >= 2);  // grabbed off the finger in the air
  }
  // A treasure as the toy, with TOYS in the corner.
  {
    Recorder rec("fetch-dog-pinecone");
    auto finger = swipeAt(1000, 90, 120, 250, 175, 150);
    play(Pet::Dog, GameKind::Fetch, 9000, finger, rec, nullptr, itemIndex(Pet::Dog, "pinecone"));
  }
  {
    Recorder rec("play-cat-butterfly");
    auto finger = [](uint32_t t) -> Script::Touch {
      if (t < 1000) return {false, 0, 0};
      if (t < 3000) return {true, 200 - static_cast<int>((t - 1000) / 20), 90 + static_cast<int>((t - 1000) / 40)};
      if (t < 4500) return {true, 160, 140 + static_cast<int>((t - 3000) / 25)};
      if (t < 7500) return {true, 160, 200};
      return {false, 0, 0};
    };
    play(Pet::Cat, GameKind::Play, 9000, finger, rec, nullptr, itemIndex(Pet::Cat, "butterfly"));
  }
  // A find, then its card, for each pet; and TREASURES.
  for (Pet pet : {Pet::Dog, Pet::Cat}) {
    Recorder rec(pet == Pet::Cat ? "find-cat" : "find-dog");
    ScreenModel m;
    FindView v;
    v.pet = pet;
    v.item = pet == Pet::Cat ? 9 : 2;  // the fish, the pinecone
    v.isNew = true;
    v.count = 1;
    v.kinds = 6;
    v.goalPct = pet == Pet::Cat ? 50 : 0;
    m.showFind(v, 1000);
    Frame f;
    for (uint32_t t = 0; t <= 5000; t += 40) {
      drawScreen(f.c, m.state(), styleFor(pet), 1000 + t);
      rec.add(f);
      if (t == (pet == Pet::Cat ? 3080u : 1200u)) save(f, pet == Pet::Cat ? "find-cat-held" : "find-dog-held");
    }
    save(f, pet == Pet::Cat ? "find-cat-card" : "find-dog-card");
    v.item = static_cast<uint8_t>(luna::itemCount(pet) - 1);  // the golden one, not new
    v.isNew = false;
    v.count = 2;
    v.cardNow = true;
    m.showFind(v, 9000);
    drawScreen(f.c, m.state(), styleFor(pet), 9000);
    save(f, pet == Pet::Cat ? "find-cat-golden" : "find-dog-golden");

    TreasuresView tv;
    for (int i = 0; i < luna::itemCount(pet); i++) tv.counts[i] = (i * 7 % 5 == 0) ? 0 : static_cast<uint16_t>(i % 4);
    tv.counts[luna::itemCount(pet) - 1] = 1;
    tv.selected = 2;
    m.showTreasures(tv, 20000);
    uint32_t next = drawScreen(f.c, m.state(), styleFor(pet), 20000);
    CHECK_EQ(next, kNever);
    save(f, pet == Pet::Cat ? "treasures-cat" : "treasures-dog");

    // Each game's TOYS: a few found, one in use, one not found yet tapped.
    for (GameKind kind : {GameKind::Fetch, GameKind::Play}) {
      ToysView yv;
      yv.pet = pet;
      yv.kind = kind;
      int toys[luna::kMaxItems];
      int n = toysFor(pet, kind == GameKind::Fetch ? Use::Fetch : Use::Play, toys);
      for (int i = 0; i < n; i += 2) yv.counts[toys[i]] = 1;
      yv.inUse = kind == GameKind::Fetch ? toys[2] : kNoToy;
      yv.locked = kind == GameKind::Play ? toys[1] : -1;
      m.showToys(yv, 30000);
      CHECK_EQ(drawScreen(f.c, m.state(), styleFor(pet), 30000), kNever);
      for (uint16_t px : f.px) CHECK(px != 0x1234);
      std::string name = std::string("toys-") + (kind == GameKind::Fetch ? "fetch-" : "play-") +
                         (pet == Pet::Cat ? "cat" : "dog");
      save(f, name.c_str());
    }
  }
}

TEST(game_screen_draws_a_treasure_in_place_of_the_ball_and_toys_in_the_corner) {
  Game g;
  g.start(GameKind::Fetch, false, 0);
  ScreenModel model;
  model.showGame(g.view(), 0);
  Frame plain;
  drawScreen(plain.c, model.state(), styleFor(Pet::Dog), 0);
  g.setToy(itemIndex(Pet::Dog, "pinecone"), true);
  model.showGame(g.view(), 0);
  Frame toy;
  drawScreen(toy.c, model.state(), styleFor(Pet::Dog), 0);
  save(toy, "game-fetch-dog-pinecone");
  // No tennis ball at its spot now, and TOYS drawn in the corner opposite BACK.
  uint16_t at = toy.c.at(Game::kHomeX - 2, Game::kBallRestY - 1);
  int r = at >> 11, gr = at >> 5 & 63, b = at & 31;
  CHECK(!(r > 20 && gr > 40 && b < 16));
  int changed = 0;
  for (int y = kGamePillTop; y < kGamePillTop + kGamePillH; y++)
    for (int x = kScreenW - kGamePillX - kGamePillW; x < kScreenW - kGamePillX; x++)
      changed += toy.c.at(x, y) != plain.c.at(x, y);
  CHECK(changed > 500);
  // Its keys: TOYS only once there are toys to pick.
  CHECK(keyAt(Bar::GameToys, 210, 258) == Key::Toys);
  CHECK(keyAt(Bar::GameToys, 30, 258) == Key::Back);
  CHECK(keyAt(Bar::GameToys, 120, 258) == Key::None);
  CHECK(keyAt(Bar::GameToys, 210, 200) == Key::None);
  CHECK(keyAt(Bar::Game, 210, 258) == Key::None);
  CHECK(keyAt(Bar::Toys, 20, 240) == Key::Back);
  // A treasure on a string, in play, for the cat.
  g.start(GameKind::Play, true, 0);
  g.setToy(itemIndex(Pet::Cat, "butterfly"), true);
  for (uint32_t t = 10; t < 2000; t += 10) g.update(t, true, 150, 150);
  model.showGame(g.view(), 2000);
  drawScreen(toy.c, model.state(), styleFor(Pet::Cat), 2000);
  save(toy, "game-play-cat-butterfly");
}

TEST(game_keys_clear_the_panels_rounded_corners) {
  // The panel's corners are rounded, about 40 px (mock/README.md): BACK and TOYS, each a pill
  // with 8 px corners, keep inside it, all along their outlines.
  constexpr float kPanelR = 40, kPillR = 8;
  auto inside = [&](float x, float y) {
    float cx = std::min(std::max(x, kPanelR), kScreenW - kPanelR);
    float cy = std::min(std::max(y, kPanelR), kScreenH - kPanelR);
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= kPanelR * kPanelR;
  };
  const int lefts[] = {kGamePillX, kScreenW - kGamePillX - kGamePillW};
  for (int left : lefts) {
    const float x0 = left, x1 = left + kGamePillW, y0 = kGamePillTop, y1 = kGamePillTop + kGamePillH;
    for (int i = 0; i <= 90; i++) {
      const float a = static_cast<float>(i) * 3.14159265f / 180.0f;
      const float dx = kPillR * cosf(a), dy = kPillR * sinf(a);
      CHECK(inside(x0 + kPillR - dx, y1 - kPillR + dy));  // its bottom corners
      CHECK(inside(x1 - kPillR + dx, y1 - kPillR + dy));
      CHECK(inside(x0 + kPillR - dx, y0 + kPillR - dy));  // and its top ones
      CHECK(inside(x1 - kPillR + dx, y0 + kPillR - dy));
    }
    CHECK(inside(x0, y1 - kPillR));  // and its straight sides
    CHECK(inside(x1, y1 - kPillR));
  }
}

TEST(treasure_cells_hit_test) {
  CHECK_EQ(treasureAt(kTreasureLeft + 1, kTreasureTop + 1), 0);
  CHECK_EQ(treasureAt(kTreasureLeft + kTreasureCell + kTreasureGap + 3, kTreasureTop + 3), 1);
  CHECK_EQ(treasureAt(kTreasureLeft + kTreasureCell, kTreasureTop + 3), -1);  // the gap
  // Two rows of five, a count under each: the count's place is its cell's.
  CHECK_EQ(treasureAt(kTreasureLeft + 3, kTreasureTop + kTreasureCell + 10), 0);
  int lastX = kTreasureLeft + 4 * (kTreasureCell + kTreasureGap) + 10;
  int lastY = kTreasureTop + kTreasureRowPitch + 10;
  CHECK_EQ(treasureAt(lastX, lastY), 9);
  CHECK_EQ(treasureAt(lastX, lastY + kTreasureRowPitch), -1);  // under the grid
  CHECK_EQ(treasureAt(2, 100), -1);
  CHECK(kTreasureTop + kTreasureRows * kTreasureRowPitch <= kBarTop + 4);
  CHECK(keyAt(Bar::Treasures, 20, 240) == Key::Back);
  CHECK(keyAt(Bar::Treasures, 120, 240) == Key::None);
  CHECK(keyAt(Bar::Treasures, 200, 240) == Key::Trade);  // a cat's, when he has 10 to trade
  CHECK(keyAt(Bar::TradeCard, 40, 240) == Key::Back);
  CHECK(keyAt(Bar::TradeCard, 200, 240) == Key::Trade);
  // A cat's TREASURES: three pairs a row, three rows; either tile of a pair, or its counts, is its
  // place, and the page arrows stay above the first row.
  CHECK_EQ(pairAt(kGoldPairLeft + 2, kGoldPairTop + 2), 0);
  CHECK_EQ(pairAt(kGoldPairLeft + kGoldPairW - 2, kGoldPairTop + kGoldPairCell + 8), 0);
  CHECK_EQ(pairAt(kGoldPairLeft + kGoldPairPitchX + 2, kGoldPairTop + 2), 1);
  CHECK_EQ(pairAt(kGoldPairLeft + 2 * kGoldPairPitchX + kGoldPairW - 2, kGoldPairTop + 2 * kGoldPairPitchY + 2), 8);
  CHECK_EQ(pairAt(100, kBarTop + 2), -1);
  CHECK_EQ(pairAt(100, kGoldPairTop - 1), -1);
  CHECK(kGoldPairLeft >= 0 && kGoldPairLeft + 2 * kGoldPairPitchX + kGoldPairW <= kScreenW);
  CHECK(kGoldPairTop + (kGoldPairRows - 1) * kGoldPairPitchY + kGoldPairCell + 16 <= kBarTop);
  CHECK(keyAt(Bar::TreasurePairs, 10, kGoldPairTop - 4) == Key::PrevPage);
  CHECK(keyAt(Bar::TreasurePairs, 10, kGoldPairTop + 2) == Key::None);
  CHECK(keyAt(Bar::TreasurePairs, 20, 240) == Key::Back);
  CHECK(keyAt(Bar::TreasurePairs, 200, 240) == Key::Trade);
  // A dog's arrows are drawn down to its first row, and a tap anywhere on one turns the page.
  CHECK(kGoldPairTop < kTreasureTop);
  CHECK(keyAt(Bar::Treasures, 10, kTreasureTop - 4) == Key::PrevPage);
  CHECK(keyAt(Bar::Treasures, 230, kTreasureTop - 4) == Key::NextPage);
  CHECK(keyAt(Bar::Treasures, 10, kTreasureTop + 2) == Key::None);
  CHECK_EQ(pairPages(15), 2);
  CHECK_EQ(pairPages(9), 1);
  // A cat's picker: three by two, BACK and the next page in the bar.
  CHECK_EQ(pickerAt(kPickerLeft + 5, kPickerTop + 5), 0);
  CHECK_EQ(pickerAt(kPickerLeft + 2 * kPickerPitchX + 5, kPickerTop + kPickerRowPitch + 5), 5);
  CHECK_EQ(pickerAt(kPickerLeft + 5, kPickerTop - 5), -1);
  CHECK(kPickerTop + kPickerRows * kPickerRowPitch <= kBarTop + 4);
  CHECK(kPickerLeft + 2 * kPickerPitchX + kPickerCell <= kScreenW);
  CHECK(keyAt(Bar::Picker, 20, 240) == Key::Back);
  CHECK(keyAt(Bar::Picker, 120, 240) == Key::None);
  CHECK(keyAt(Bar::Picker, 220, 240) == Key::NextPage);
  CHECK_EQ(pickerPages(6), 1);
  CHECK_EQ(pickerPages(7), 2);
  CHECK(keyAt(Bar::Find, 120, 100) == Key::Back);  // any tap closes a find's card
}

// A cat's toys (toys.h): his picker, TREASURES with what is left and gold, a trade card, and the
// game's CATCHES 2/3. Each draws something everywhere, and the shine schedules its next frame.
TEST(a_cats_picker_treasures_and_trade_card_draw) {
  const Pet cat = Pet::Cat;
  auto idx = [](const char* id) { return static_cast<int8_t>(itemIndex(Pet::Cat, id)); };
  ScreenModel m;
  Frame f;
  ToysView pv;
  pv.pet = cat;
  pv.kind = GameKind::Play;
  pv.picker = true;
  const Toy toys[] = {Toy{}, Toy{idx("fish"), true}, Toy{idx("yarn_ball"), false}, Toy{idx("butterfly"), false},
                      Toy{idx("jingle_bell"), false}, Toy{idx("leaf"), false}, Toy{idx("catnip"), false}};
  const int16_t left[] = {kNoCount, 1, 4, 0, 12, 1, 2};
  const uint8_t worth[] = {0, 3, 1, 1, 1, 1, 1};
  pv.toyCount = 7;
  for (int i = 0; i < pv.toyCount; i++) {
    pv.toys[i] = toys[i];
    pv.left[i] = left[i];
    pv.worth[i] = worth[i];
  }
  // The play treasures not found yet, a ? each after his toys (Bryan, 7 December 2026).
  pv.missingCount = 0;
  for (const char* id : {"lost_sock"}) pv.missing[pv.missingCount++] = idx(id);
  m.showToys(pv, 1000);
  uint32_t next = drawScreen(f.c, m.state(), styleFor(cat), 1000);
  CHECK(next != kNever);  // the gold fish shines
  for (uint16_t px : f.px) CHECK(px != 0x1234);
  save(f, "picker-play-cat");
  drawScreen(f.c, m.state(), styleFor(cat), 1090);
  save(f, "picker-play-cat-shine");
  pv.page = 1;
  m.showToys(pv, 2000);
  drawScreen(f.c, m.state(), styleFor(cat), 2000);
  save(f, "picker-play-cat-page2");
  // The game has given its 3: every toy +0.
  pv.page = 0;
  pv.gameDone = true;
  for (int i = 0; i < pv.toyCount; i++) pv.worth[i] = 0;
  m.showToys(pv, 3000);
  drawScreen(f.c, m.state(), styleFor(cat), 3000);
  save(f, "picker-play-cat-done");

  TreasuresView tv;
  tv.cat = true;
  for (const char* id : {"yarn_ball", "butterfly", "jingle_bell", "leaf", "hair_tie", "fish"}) {
    const int i = itemIndex(cat, id);
    tv.counts[i] = 12;
    tv.left[i] = 12;
  }
  tv.left[idx("butterfly")] = 0;   // used up
  tv.left[idx("jingle_bell")] = 0;  // traded away, gold left
  tv.gold[idx("jingle_bell")] = 1;
  tv.gold[idx("yarn_ball")] = 2;
  tv.counts[idx("golden_fish")] = 1;  // the fish's gold
  tv.gold[idx("fish")] = 1;
  tv.counts[idx("star")] = 1;
  tv.gold[idx("star")] = 1;
  tv.selected = idx("yarn_ball");
  m.showTreasures(tv, 4000);
  next = drawScreen(f.c, m.state(), styleFor(cat), 4000);
  CHECK(next != kNever);
  for (uint16_t px : f.px) CHECK(px != 0x1234);
  save(f, "treasures-cat-toys");
  tv.page = 1;
  m.showTreasures(tv, 5000);
  drawScreen(f.c, m.state(), styleFor(cat), 5000);
  save(f, "treasures-cat-toys-page2");
  tv.page = 0;
  tv.trade = true;
  m.showTreasures(tv, 6000);
  drawScreen(f.c, m.state(), styleFor(cat), 6000);
  for (uint16_t px : f.px) CHECK(px != 0x1234);
  save(f, "treasures-cat-trade");
  tv.trade = false;
  tv.traded = true;
  tv.left[idx("yarn_ball")] = 2;
  tv.gold[idx("yarn_ball")] = 3;
  m.showTreasures(tv, 7000);
  drawScreen(f.c, m.state(), styleFor(cat), 7000);
  save(f, "treasures-cat-traded");
  // One with under 10: TRADE greyed, on TREASURES and on its card.
  tv.traded = false;
  tv.selected = idx("leaf");
  tv.left[idx("leaf")] = 5;
  m.showTreasures(tv, 8000);
  drawScreen(f.c, m.state(), styleFor(cat), 8000);
  save(f, "treasures-cat-trade-greyed");
  tv.trade = true;
  m.showTreasures(tv, 8500);
  drawScreen(f.c, m.state(), styleFor(cat), 8500);
  for (uint16_t px : f.px) CHECK(px != 0x1234);
  save(f, "treasures-cat-trade-card-greyed");
  tv.trade = false;
  // The star with his last one used up keeps its shadow and x0: not the ? of one never found.
  {
    TreasuresView used = tv, never = tv;
    used.selected = never.selected = -1;
    used.gold[idx("star")] = never.gold[idx("star")] = 0;
    never.counts[idx("star")] = 0;
    bool differs = false;
    for (int page = 0; page < pairPages(itemCount(cat)); page++) {
      used.page = never.page = page;
      m.showTreasures(used, 8600);
      drawScreen(f.c, m.state(), styleFor(cat), 8600);
      const std::vector<uint16_t> usedPx(f.px.begin(), f.px.end());
      if (page == 0) save(f, "treasures-cat-star-used");
      m.showTreasures(never, 8600);
      drawScreen(f.c, m.state(), styleFor(cat), 8600);
      differs = differs || !std::equal(usedPx.begin(), usedPx.end(), f.px.begin());
    }
    CHECK(differs);
  }

  // A gold find's card (finds.h's pickGold): the gold toy, shining, and its name in gold.
  FindView fv;
  fv.pet = cat;
  fv.item = static_cast<uint8_t>(idx("toy_mouse"));
  fv.gold = true;
  fv.count = 1;
  fv.kinds = 7;
  fv.goalPct = 75;
  fv.cardNow = true;
  m.showFind(fv, 9000);
  next = drawScreen(f.c, m.state(), styleFor(cat), 9000);
  CHECK(next != kNever);
  save(f, "find-cat-gold-toy");

  Game g;
  g.start(GameKind::Play, true, 0);
  g.setToy(idx("yarn_ball"), false, false);
  g.setGoal(true);
  m.showGame(g.view(), 0);
  drawScreen(f.c, m.state(), styleFor(cat), 0);
  save(f, "game-play-cat-goal");
}
