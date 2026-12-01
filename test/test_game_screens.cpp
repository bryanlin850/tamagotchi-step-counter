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


// Plays a scripted game through the model, drawing every frame; `finger` says where the finger is
// at each time (ms from the start), or down = false.
struct Script {
  struct Touch {
    bool down;
    int x, y;
  };
  std::function<Touch(uint32_t)> finger;
};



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

