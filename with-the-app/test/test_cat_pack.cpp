// A hatched cat's pack (cat_pack.h): read back exactly as written, every way of breaking one
// refused, and the screens drawing its clips in place of the built-in cat's.
#include <string.h>

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/canvas.h"
#include "../catwalk_egg/src/core/cat_pack.h"
#include "../catwalk_egg/src/core/game.h"
#include "../catwalk_egg/src/core/game_screens.h"
#include "../catwalk_egg/src/core/screen_kit.h"
#include "../catwalk_egg/src/core/screens.h"
#include "check.h"

using namespace luna;

namespace {

// The pack's bytes, 4-aligned as a download into the egg's memory is.
struct Bytes {
  std::vector<uint32_t> words;
  size_t len = 0;
  explicit Bytes(const std::string& s) : words((s.size() + 3) / 4), len(s.size()) { memcpy(words.data(), s.data(), len); }
  uint8_t* data() { return reinterpret_cast<uint8_t*>(words.data()); }
};

// Waymond as built in, all 20 clips, as a pack.
std::string builtInPack() {
  const LunaSprite* clips[kCatPackClips];
  for (int i = 0; i < kCatPackClips; i++) {
    clips[i] = &kit::builtInArt(static_cast<kit::Art>(static_cast<int>(kit::Art::PetCat) + i));
  }
  std::string out;
  writeCatPack(clips, out);
  return out;
}

std::vector<uint16_t> drawn(const LunaSprite& s, uint16_t frame) {
  std::vector<uint16_t> px(static_cast<size_t>(s.width) * s.height, 0x1234);
  CHECK_EQ(luna_sprite_draw(&s, frame, px.data(), s.width), 0);
  return px;
}

uint32_t u32At(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }

}  // namespace

TEST(a_pack_reads_back_as_the_clips_it_was_written_from) {
  Bytes b(builtInPack());
  CHECK(b.len > 1000000 && b.len < kCatPackMaxBytes);  // Waymond's 20 clips: about 1.5 MB
  CHECK_EQ(b.len % 4, 0u);
  CHECK(memcmp(b.data(), "LCAT", 4) == 0);
  CatPack pack;
  CHECK(readCatPack(b.data(), b.len, pack));
  for (int i = 0; i < kCatPackClips; i++) {
    const LunaSprite& want = kit::builtInArt(static_cast<kit::Art>(static_cast<int>(kit::Art::PetCat) + i));
    const LunaSprite& got = pack.clips[i];
    CHECK_EQ(got.width, want.width);
    CHECK_EQ(got.height, want.height);
    CHECK_EQ(got.frame_count, want.frame_count);
    CHECK_EQ(got.loop_ms, want.loop_ms);
    CHECK_EQ(got.key, want.key);
    CHECK(memcmp(got.palette, want.palette, 2u * want.color_count) == 0);
    for (uint16_t f = 0; f < want.frame_count; f++) {
      CHECK_EQ(got.frame_ms[f], want.frame_ms[f]);
      CHECK(drawn(got, f) == drawn(want, f));
    }
  }
}

TEST(a_pack_that_would_draw_garbage_or_read_past_its_end_is_refused) {
  const std::string good = builtInPack();
  CatPack pack;
  auto refused = [&](std::string s) {
    Bytes b(s);
    return !readCatPack(b.data(), b.len, pack);
  };
  auto broken = [&](size_t at, uint8_t v) {
    std::string s = good;
    s[at] = static_cast<char>(v);
    return s;
  };
  CHECK(!refused(good));
  CHECK(refused(broken(0, 'M')));                     // not LCAT
  CHECK(refused(broken(4, 2)));                       // version 2
  CHECK(refused(broken(6, 19)));                      // 19 clips
  CHECK(refused(good.substr(0, good.size() - 4)));    // cut short: the length is no longer its own
  CHECK(refused(good + std::string(4, '\0')));        // or longer
  Bytes g(good);
  const size_t clip = u32At(g.data() + 12);           // the first clip
  CHECK(refused(broken(12, static_cast<uint8_t>(clip + 2))));  // a clip not on a multiple of 4
  CHECK(refused(broken(clip, 0xf1)));                 // wider than 240 (0xf1 = 241)
  CHECK(refused(broken(clip + 8, 0)));                // scale 0
  CHECK(refused(broken(clip + 9, 1)));                // the byte after scale
  CHECK(refused(broken(clip + 16, 1)));               // loop_ms not the sum of frame_ms
  // The first frame's first byte: a run that crosses its row, then an index past the palette.
  const LunaSprite& idle = kit::builtInArt(kit::Art::PetCat);
  size_t at = clip + 20 + 2u * idle.color_count + 2u * idle.frame_count;
  while (at % 4) at++;
  const size_t data = at + 4u * idle.frame_count + 4;
  std::string narrow = good;                          // rows 1 pixel wide: the first run crosses
  narrow[clip + 4] = 1;
  narrow[clip + 5] = 0;
  CHECK(idle.stored_w > 1);
  CHECK(refused(narrow));
  std::string bad = good;
  bad[data] = 0;                                      // copy one index...
  bad[data + 1] = static_cast<char>(idle.color_count + 1);  // ...that is no colour and not the key
  CHECK(refused(bad));
  // A frame that lasts no time, with the loop's length still the frames' sum: the screens divide by it.
  CHECK(idle.frame_count > 1);
  const size_t ms = clip + 20 + 2u * idle.color_count;
  const uint16_t two = static_cast<uint16_t>(idle.frame_ms[0] + idle.frame_ms[1]);
  std::string still = good;
  still[ms] = still[ms + 1] = 0;
  still[ms + 2] = static_cast<char>(two & 0xff);
  still[ms + 3] = static_cast<char>(two >> 8);
  CHECK(refused(still));
  // Stored rows that aren't the height over the scale: one row fewer still decodes.
  CHECK(idle.stored_h > 1 && idle.stored_h < 256);
  CHECK(refused(broken(clip + 6, static_cast<uint8_t>(idle.stored_h - 1))));
  // Offsets that send the reader over the same bytes again, which a small pack could use to keep
  // it busy: the same clip twice, and the same frame twice.
  std::string twice = good;
  twice.replace(16, 4, good, 12, 4);
  CHECK(refused(twice));
  const size_t offsets = data - 4 - 4u * idle.frame_count;
  std::string again = good;
  again.replace(offsets + 4, 4, good, offsets, 4);
  CHECK(refused(again));
  // Not 4-aligned in memory: the egg reads the tables in place.
  std::vector<uint8_t> shifted(good.size() + 1);
  memcpy(shifted.data() + 1, good.data(), good.size());
  CHECK(!readCatPack(shifted.data() + 1, good.size(), pack));
  CHECK(!readCatPack(nullptr, 0, pack));
}

TEST(the_screens_draw_a_hatched_cats_clips_in_place_of_waymonds) {
  // A "hatched" cat: Waymond's pack with one colour of the idle clip's palette changed.
  std::string s = builtInPack();
  Bytes b(s);
  const size_t clip = u32At(b.data() + 12);
  const LunaSprite& idle = kit::builtInArt(kit::Art::PetCat);
  // The idle clip's most used colour that isn't the key: recoloured to a pink no screen uses.
  std::vector<int> uses(idle.color_count, 0);
  for (uint16_t px : drawn(idle, 0))
    for (int i = 0; i < idle.color_count; i++) uses[i] += px == idle.palette[i];
  int most = 0;
  for (int i = 1; i < idle.color_count; i++)
    if (uses[i] > uses[most]) most = i;
  const uint16_t pink = 0xf81f;
  b.data()[clip + 20 + 2 * most] = pink & 0xff;
  b.data()[clip + 20 + 2 * most + 1] = pink >> 8;
  CatPack pack;
  CHECK(readCatPack(b.data(), b.len, pack));

  ScreenModel m;
  ScreenStyle st{"", false};
  st.pet = Pet::Cat;
  IdleView v{};
  v.batteryPct = 80;
  v.localTimeS = -1;
  v.mood = Mood::Content;
  m.showIdle(v, 0);
  std::vector<uint16_t> px(kScreenW * kScreenH);
  Canvas c(px.data());
  auto pinks = [&] {
    drawScreen(c, m.state(), st, 0);
    int n = 0;
    for (uint16_t p : px) n += p == pink;
    return n;
  };
  CHECK_EQ(pinks(), 0);
  kit::setCatPack(&pack);
  CHECK(&kit::art(kit::Art::PetCat) == &pack.clips[0]);
  CHECK(&kit::art(kit::Art::SceneCatIdle) == &kit::builtInArt(kit::Art::SceneCatIdle));  // scenes stay
  CHECK(&kit::art(kit::Art::PetDog) == &kit::builtInArt(kit::Art::PetDog));
  CHECK(pinks() > 100);
  kit::setCatPack(nullptr);
  CHECK_EQ(pinks(), 0);
}

namespace {

const int kRun = static_cast<int>(kit::Art::PetCatRun) - static_cast<int>(kit::Art::PetCat);
const int kKick = static_cast<int>(kit::Art::PetCatBunnyKick) - static_cast<int>(kit::Art::PetCat);

// Waymond's pack with other sides for the run and the kick: the same clips, their own copies.
std::string twoSidedPack() {
  const LunaSprite* clips[kCatPackClips];
  const LunaSprite* far[kCatPackClips] = {};
  for (int i = 0; i < kCatPackClips; i++) {
    clips[i] = &kit::builtInArt(static_cast<kit::Art>(static_cast<int>(kit::Art::PetCat) + i));
  }
  far[kRun] = clips[kRun];
  far[kKick] = clips[kKick];
  std::string out;
  writeCatPack(clips, out, far);
  return out;
}

}  // namespace

TEST(a_pack_can_carry_the_other_side_of_its_side_on_clips) {
  const std::string plain = builtInPack(), sided = twoSidedPack();
  CHECK(sided.size() > plain.size());
  CHECK(sided.compare(12, plain.size() - 12, plain, 12, plain.size() - 12) == 0);  // the 20 clips as they were
  CHECK(memcmp(sided.data() + plain.size(), "SIDE", 4) == 0);
  Bytes p(plain);
  CatPack pack;
  CHECK(readCatPack(p.data(), p.len, pack));
  for (int i = 0; i < kCatPackClips; i++) CHECK(!pack.hasFarSide[i]);
  Bytes b(sided);
  CHECK(readCatPack(b.data(), b.len, pack));
  for (int i = 0; i < kCatPackClips; i++) CHECK_EQ(pack.hasFarSide[i], i == kRun || i == kKick);
  for (int i : {kRun, kKick}) {
    const LunaSprite& want = pack.clips[i];
    const LunaSprite& got = pack.farSide[i];
    CHECK(got.data != want.data);  // its own copy, after the 20
    CHECK(got.data > b.data() + plain.size());
    CHECK_EQ(got.frame_count, want.frame_count);
    for (uint16_t f = 0; f < want.frame_count; f++) CHECK(drawn(got, f) == drawn(want, f));
  }
  // Drawn mirrored in its clip's place, and only then; the built-in cat has no other side.
  kit::setCatPack(&pack);
  CHECK(&kit::artFacing(kit::Art::PetCatRun, false) == &pack.clips[kRun]);
  CHECK(&kit::artFacing(kit::Art::PetCatRun, true) == &pack.farSide[kRun]);
  CHECK(&kit::artFacing(kit::Art::PetCatBunnyKick, true) == &pack.farSide[kKick]);
  CHECK(&kit::artFacing(kit::Art::PetCatStalk, true) == &kit::art(kit::Art::PetCatStalk));
  CHECK(&kit::artFacing(kit::Art::PetDogWalk, true) == &kit::builtInArt(kit::Art::PetDogWalk));
  kit::setCatPack(nullptr);
  CHECK(&kit::artFacing(kit::Art::PetCatRun, true) == &kit::builtInArt(kit::Art::PetCatRun));
}

TEST(other_sides_that_arent_sound_are_refused_and_other_bytes_after_the_clips_left_alone) {
  const std::string plain = builtInPack(), good = twoSidedPack();
  const size_t side = plain.size();  // "SIDE", count, 0, then {clip, 0, start} twice
  CatPack pack;
  auto refused = [&](std::string s) {
    Bytes b(s);
    return !readCatPack(b.data(), b.len, pack);
  };
  auto broken = [&](size_t at, uint8_t v) {
    std::string s = good;
    s[at] = static_cast<char>(v);
    return s;
  };
  auto relength = [](std::string s) {
    for (int k = 0; k < 4; k++) s[8 + k] = static_cast<char>((s.size() >> (8 * k)) & 0xff);
    return s;
  };
  CHECK(!refused(good));
  CHECK(refused(broken(side + 4, 0)));                  // none
  CHECK(refused(broken(side + 4, 3)));                  // more than there are
  CHECK(refused(broken(side + 4, kCatPackClips + 1)));
  CHECK(refused(broken(side + 6, 1)));                  // the zero after the count
  CHECK(refused(broken(side + 8, kCatPackClips)));      // no such clip
  CHECK(refused(broken(side + 8, static_cast<uint8_t>(kKick))));  // the same clip twice
  CHECK(refused(broken(side + 16, static_cast<uint8_t>(kRun))));
  CHECK(refused(broken(side + 10, 1)));                 // the zero after the clip
  CHECK(refused(broken(side + 8, static_cast<uint8_t>(kRun + 1))));  // the pounce's canvas isn't the run's
  Bytes g(good);
  const size_t first = u32At(g.data() + side + 12), second = u32At(g.data() + side + 20);
  CHECK_EQ(first, side + 24);
  CHECK(refused(broken(side + 12, static_cast<uint8_t>(first + 2))));  // not on a multiple of 4
  std::string twice = good;                              // the same bytes read twice
  twice.replace(side + 20, 4, good, side + 12, 4);
  CHECK(refused(twice));
  CHECK(refused(broken(first, 0xf1)));                  // a clip that isn't sound
  // Sound, but its frames' times aren't its clip's (the loop as long): it couldn't take its place.
  const LunaSprite& run = kit::builtInArt(kit::Art::PetCatRun);
  const size_t ms = first + 20 + 2u * run.color_count;
  CHECK(run.frame_count > 1 && run.frame_ms[0] < 255 && run.frame_ms[1] > 1 && run.frame_ms[1] < 256);
  std::string timed = good;
  timed[ms] = static_cast<char>(run.frame_ms[0] + 1);
  timed[ms + 2] = static_cast<char>(run.frame_ms[1] - 1);
  CHECK(refused(timed));
  CHECK(refused(relength(good.substr(0, second + 40)))); // cut short
  // Anything else after the clips is nothing to the egg, as before there were other sides.
  CHECK(!refused(relength(plain + std::string("EDIS\0\0\0\0", 8))));
  CHECK(!refused(relength(plain + "SID")));
  // "SIDE" with its count cut off is other sides that aren't sound.
  CHECK(refused(relength(plain + "SIDE")));
  CHECK(refused(relength(plain + std::string("SIDE\1\0\0", 7))));
  Bytes b(relength(plain + std::string("EDIS\0\0\0\0", 8)));
  CHECK(readCatPack(b.data(), b.len, pack));
  for (int i = 0; i < kCatPackClips; i++) CHECK(!pack.hasFarSide[i]);
}

TEST(the_games_draw_a_cats_other_side_when_it_faces_the_other_way) {
  // A cat whose kick has another side: the kick with one colour of its palette a pink no screen uses.
  std::string s = twoSidedPack();
  Bytes b(s);
  const size_t side = builtInPack().size();
  const size_t kick = u32At(b.data() + side + 20);
  const LunaSprite& built = kit::builtInArt(kit::Art::PetCatBunnyKick);
  std::vector<int> uses(built.color_count, 0);
  for (uint16_t px : drawn(built, 0))
    for (int i = 0; i < built.color_count; i++) uses[i] += px == built.palette[i];
  int most = 0;
  for (int i = 1; i < built.color_count; i++)
    if (uses[i] > uses[most]) most = i;
  const uint16_t pink = 0xf81f;
  b.data()[kick + 20 + 2 * most] = pink & 0xff;
  b.data()[kick + 20 + 2 * most + 1] = pink >> 8;
  CatPack pack;
  CHECK(readCatPack(b.data(), b.len, pack));
  kit::setCatPack(&pack);
  ScreenStyle st{"", false};
  st.pet = Pet::Cat;
  std::vector<uint16_t> px(kScreenW * kScreenH);
  Canvas c(px.data());
  auto pinks = [&](PetMove move, bool faceLeft) {
    ScreenModel m;
    GameView v;
    v.kind = GameKind::Play;
    v.move = move;
    v.moveSinceMs = 100;
    v.petX = 120;
    v.petY = 244;
    v.petScale = Game::kHomeScale;
    v.faceLeft = faceLeft;
    m.showGame(v, 1000);
    drawScreen(c, m.state(), st, 1500);
    int n = 0;
    for (uint16_t p : px) n += p == pink;
    return n;
  };
  CHECK_EQ(pinks(PetMove::Hold, true), 0);   // the kick is drawn facing left: as drawn
  CHECK(pinks(PetMove::Hold, false) > 100);  // facing right it is mirrored: his other side
  CHECK_EQ(pinks(PetMove::Stalk, true), 0);  // a clip with no other side is only mirrored
  kit::setCatPack(nullptr);
  CHECK_EQ(pinks(PetMove::Hold, false), 0);
}
