// A hatched cat on the egg (cat_pack.h; docs/v1-sync-contract.md section 11): every sync says which
// look it holds, a new one is fetched there and then with the egg on screen as HATCHING, checked,
// kept and drawn; none wanted is Waymond as built in, and unpairing forgets it.
#include <ArduinoJson.h>
#include <string.h>

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/cat_pack.h"
#include "../catwalk_egg/src/core/screen_kit.h"
#include "../catwalk_egg/src/core/sha256.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

constexpr const char* kUrl = "https://x.supabase.co/storage/v1/object/sign/cats/dogtama-4b8c/a.lcat?token=t";

// A "rolled" cat: Waymond's clips with one colour of each palette changed (`tint` picks which), as
// a pack, with its sha256 in hex.
struct Look {
  std::string pack;
  std::string sha;
  uint16_t tint = 0;
};

Look look(uint16_t tint) {
  // Copies of the built-in clips, each with its own palette.
  static std::vector<std::vector<uint16_t>> palettes;
  palettes.assign(kCatPackClips, {});
  LunaSprite clips[kCatPackClips];
  const LunaSprite* ptrs[kCatPackClips];
  for (int i = 0; i < kCatPackClips; i++) {
    clips[i] = kit::builtInArt(static_cast<kit::Art>(static_cast<int>(kit::Art::PetCat) + i));
    palettes[i].assign(clips[i].palette, clips[i].palette + clips[i].color_count);
    palettes[i][0] = tint;
    clips[i].palette = palettes[i].data();
    ptrs[i] = &clips[i];
  }
  Look l;
  l.tint = tint;
  writeCatPack(ptrs, l.pack);
  uint8_t sha[kSha256Bytes];
  sha256(reinterpret_cast<const uint8_t*>(l.pack.data()), l.pack.size(), sha);
  char hex[2 * kSha256Bytes + 1];
  sha256Hex(sha, hex);
  l.sha = hex;
  return l;
}

// The backend's answer naming a look, with its link or without.
std::string reply(const Look& l, bool link = true) {
  return std::string(R"({"accepted":[],"config":{"pet":"cat"},"cat_art":{"sha256":")") + l.sha +
         R"(","size":)" + std::to_string(l.pack.size()) + (link ? std::string(R"(,"url":")") + kUrl + "\"" : "") +
         "}}";
}

struct CatRig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  App app{AppDeps{clock, steps, storage, net, radio, board, ui}, Identity{"dogtama-4b8c", "0.2.0", {}, "3c8427e24b8c"}};

  CatRig() {
    net.ntpAfterMs = -1;
    storage.pair();
    storage.makeCat();
    storage.lastCheckIn = t.epoch;
    net.msPerRead = 5;
  }
  void boot() {
    app.begin(t.ms, true);
    run(500);
  }
  void run(uint32_t ms, bool pwrDown = false) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      app.update(t.ms, Inputs{false, pwrDown});
    }
  }
  void sync() {  // PWR held a second and let go
    run(1500, true);
    run(100);
  }
  std::string catArtSent(size_t body) const {
    JsonDocument d;
    deserializeJson(d, net.bodies.at(body));
    if (!d["cat_art"].is<const char*>()) return "(none)";
    return d["cat_art"].as<const char*>();
  }
  // Holding `l` in flash and drawing it, as the screens see it.
  bool shows(const Look& l) const {
    return storage.catPack == l.pack && kit::catPack() != nullptr && kit::catPack()->clips[0].palette[0] == l.tint;
  }
};

}  // namespace

TEST(a_new_cat_hatches_with_the_look_the_backend_names) {
  const Look ginger = look(0xfc00);
  CatRig r;
  r.boot();
  CHECK(kit::catPack() == nullptr);
  CHECK(!r.ui.idle.catHatching);  // no look named yet: Waymond as built in
  r.net.file = ginger.pack;
  r.net.replies.push_back({200, reply(ginger), 300});
  r.sync();
  CHECK_EQ(r.catArtSent(0), std::string(""));  // holds none
  CHECK_EQ(r.net.opens.size(), 1u);
  CHECK_EQ(r.net.opens.at(0).first, std::string(kUrl));
  CHECK(r.shows(ginger));
  CHECK_EQ(r.storage.catWantSize, static_cast<uint32_t>(ginger.pack.size()));
  CHECK(!r.ui.idle.catHatching);
  CHECK(!r.net.connected);  // Wi-Fi off once it came
  // On screen meanwhile: the egg, HATCHING, cracking from 0 to 100 as the bytes came.
  CHECK(r.ui.catPcts.size() > 5);
  CHECK_EQ(r.ui.catPcts.front(), 0);
  CHECK(std::is_sorted(r.ui.catPcts.begin(), r.ui.catPcts.end()));
  // The next sync says it holds it, and nothing is fetched again.
  r.net.replies.push_back({200, reply(ginger, false), 300});
  r.sync();
  CHECK_EQ(r.catArtSent(1), ginger.sha);
  CHECK_EQ(r.net.opens.size(), 1u);
  CHECK(r.shows(ginger));
}

// Every clip of a pack drawn: on the host, a pack freed while the screens may still draw from it
// fails here (address sanitizer).
void drawAll(const CatPack& p) {
  std::vector<uint16_t> px(240 * 200);
  for (const LunaSprite& s : p.clips) CHECK_EQ(luna_sprite_draw(&s, 0, px.data(), s.width), 0);
}

TEST(a_new_bow_tie_swaps_the_look_with_the_cat_on_screen) {
  const Look looks[3] = {look(0xfc00), look(0x001f), look(0x07e0)};
  CatRig r;
  r.boot();
  r.net.file = looks[0].pack;
  r.net.replies.push_back({200, reply(looks[0]), 300});
  r.sync();
  CHECK(r.shows(looks[0]));
  for (int i = 1; i < 3; i++) {
    const CatPack* drawing = kit::catPack();  // the screen task mid-frame with it
    const size_t pcts = r.ui.catPcts.size();
    r.net.file = looks[i].pack;
    r.net.replies.push_back({200, reply(looks[i]), 300});
    r.sync();
    CHECK_EQ(r.catArtSent(i), looks[i - 1].sha);
    CHECK(r.shows(looks[i]));
    CHECK_EQ(r.ui.catPcts.size(), pcts);  // no egg meanwhile: the cat as he was
    CHECK(!r.ui.idle.catHatching);
    drawAll(*drawing);  // still there until the next swap
    drawAll(*kit::catPack());
  }
  CHECK_EQ(r.net.opens.size(), 3u);
}

TEST(a_dropped_download_picks_up_where_it_got_to) {
  const Look l = look(0x07e0);
  CatRig r;
  r.boot();
  r.net.file = l.pack;
  r.net.dropAfter = 300000;
  r.net.dropsLeft = 3;
  r.net.replies.push_back({200, reply(l), 300});
  r.sync();
  CHECK_EQ(r.net.opens.size(), 4u);
  CHECK_EQ(r.net.opens.at(1).second, 300000u);
  CHECK_EQ(r.net.opens.at(3).second, 900000u);
  CHECK_EQ(r.net.downloaded, l.pack.size());  // nothing fetched twice
  CHECK(r.shows(l));
}

TEST(a_download_that_isnt_the_named_pack_is_thrown_away_and_tried_again_next_sync) {
  const Look named = look(0x001f), other = look(0xffe0);
  CatRig r;
  r.boot();
  r.net.file = other.pack;  // the link brings another pack (same size)
  r.net.replies.push_back({200, reply(named), 300});
  r.sync();
  CHECK(r.storage.catPack.empty());
  CHECK(kit::catPack() == nullptr);
  CHECK(r.ui.idle.catHatching);  // still the egg, HATCHING
  CHECK_EQ(r.ui.idle.catPct, -1);
  CHECK_EQ(r.storage.catWantSize, static_cast<uint32_t>(named.pack.size()));
  CHECK(!r.net.connected);
  // A server that keeps failing, then one that stalls: given up within the time, Wi-Fi off.
  r.net.file = named.pack;
  r.net.status = 500;
  r.net.replies.push_back({200, reply(named), 300});
  r.sync();
  CHECK(kit::catPack() == nullptr);
  CHECK(!r.net.connected);
  r.net.status = 0;
  r.net.stall = true;
  const uint32_t before = r.t.ms;
  r.net.replies.push_back({200, reply(named), 300});
  r.sync();
  CHECK(r.t.ms - before < App::kCatFetchMs + 30000);
  CHECK(kit::catPack() == nullptr);
  // The next sync that brings it whole hatches him.
  r.net.stall = false;
  r.net.replies.push_back({200, reply(named), 300});
  r.sync();
  CHECK(r.shows(named));
  CHECK(!r.ui.idle.catHatching);
}

TEST(power_on_draws_the_kept_look_and_never_a_broken_one) {
  const Look l = look(0xf81f);
  {
    CatRig r;
    r.storage.keepCatPack(l.pack);
    uint8_t sha[kSha256Bytes];
    CHECK(parseSha256Hex(l.sha.c_str(), sha));
    r.storage.saveCatWant(sha, static_cast<uint32_t>(l.pack.size()));
    r.boot();
    CHECK(r.shows(l));
    CHECK(!r.ui.idle.catHatching);
  }
  CHECK(kit::catPack() == nullptr);  // the app that drew it is gone: so is the pack
  {
    CatRig r;
    r.storage.keepCatPack(l.pack);
    r.storage.catPack[200] ^= 0x55;  // flash went bad: not drawn, fetched again at the next sync
    uint8_t sha[kSha256Bytes];
    CHECK(parseSha256Hex(l.sha.c_str(), sha));
    r.storage.saveCatWant(sha, static_cast<uint32_t>(l.pack.size()));
    r.boot();
    CHECK(kit::catPack() == nullptr);
    CHECK(r.ui.idle.catHatching);
    r.net.file = l.pack;
    r.net.replies.push_back({200, reply(l), 300});
    r.sync();
    CHECK_EQ(r.catArtSent(0), std::string(""));
    CHECK(r.shows(l));
  }
}

// A changed colour still reads as a sound pack, so only the hash kept beside it tells. And a pack
// waiting to be swapped for a new bow tie is checked against its own hash, not the wanted one's.
TEST(power_on_never_draws_a_kept_look_that_changed_in_flash) {
  const Look l = look(0xf81f), next = look(0x07e0);
  uint8_t want[kSha256Bytes];
  CHECK(parseSha256Hex(next.sha.c_str(), want));
  // Where the first clip's palette is: the first colour's low byte.
  const uint8_t* p = reinterpret_cast<const uint8_t*>(l.pack.data());
  const size_t colour = (p[12] | p[13] << 8 | p[14] << 16 | static_cast<size_t>(p[15]) << 24) + 20;
  {
    CatRig r;
    r.storage.keepCatPack(l.pack);
    r.storage.saveCatWant(want, static_cast<uint32_t>(next.pack.size()));  // a new bow tie, not fetched yet
    r.boot();
    CHECK(r.shows(l));  // the kept one is whole: drawn until the new one comes
    CHECK(!r.ui.idle.catHatching);
  }
  {
    CatRig r;
    r.storage.keepCatPack(l.pack);
    r.storage.catPack[colour] ^= 0x01;
    std::vector<uint32_t> changed((r.storage.catPack.size() + 3) / 4);  // 4-aligned, as the reader wants
    memcpy(changed.data(), r.storage.catPack.data(), r.storage.catPack.size());
    CatPack pack;
    CHECK(readCatPack(reinterpret_cast<const uint8_t*>(changed.data()), r.storage.catPack.size(), pack));  // sound to the reader
    uint8_t sha[kSha256Bytes];
    CHECK(parseSha256Hex(l.sha.c_str(), sha));
    r.storage.saveCatWant(sha, static_cast<uint32_t>(l.pack.size()));
    r.boot();
    CHECK(kit::catPack() == nullptr);
    CHECK(r.ui.idle.catHatching);
    r.net.file = l.pack;
    r.net.replies.push_back({200, reply(l), 300});
    r.sync();
    CHECK_EQ(r.catArtSent(0), std::string(""));  // it says it holds none, so the link comes
    CHECK(r.shows(l));
  }
  {
    // A file whose save never finished has no hash beside it: not drawn either.
    CatRig r;
    r.storage.catPack = l.pack;
    r.boot();
    CHECK(kit::catPack() == nullptr);
  }
}

TEST(no_look_named_is_waymond_as_built_in) {
  const Look l = look(0x7bef);
  CatRig r;
  r.boot();
  r.net.file = l.pack;
  r.net.replies.push_back({200, reply(l), 300});
  r.sync();
  CHECK(r.shows(l));
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat"},"cat_art":null})", 300});
  r.sync();
  CHECK(kit::catPack() == nullptr);
  CHECK(r.storage.catPack.empty());
  CHECK_EQ(r.storage.catWantSize, 0u);
  CHECK(!r.ui.idle.catHatching);
  // A backend from before hatched cats says nothing: the egg keeps what it has.
  r.net.replies.push_back({200, reply(l), 300});
  r.sync();
  CHECK(r.shows(l));
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat"}})", 300});
  r.sync();
  CHECK(r.shows(l));
}

TEST(unpairing_forgets_the_hatched_look) {
  const Look l = look(0x03ef);
  CatRig r;
  r.boot();
  r.net.file = l.pack;
  r.net.replies.push_back({200, reply(l), 300});
  r.sync();
  CHECK(r.shows(l));
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat"},"paired":false,"cat_art":null})", 300});
  r.sync();
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK(kit::catPack() == nullptr);
  CHECK(r.storage.catPack.empty());
  CHECK_EQ(r.storage.catWantSize, 0u);
  CHECK(r.ui.idle.unhatched);
}

// A pack the egg couldn't read at power-on (no memory for it, say) isn't drawn, but is still in
// flash: unpairing removes it all the same, so the next cat paired never starts as the old one.
TEST(unpairing_removes_a_kept_look_the_egg_couldnt_read) {
  const Look l = look(0x03ef);
  CatRig r;
  r.storage.keepCatPack(l.pack);
  r.storage.catUnreadable = true;
  r.boot();
  CHECK(kit::catPack() == nullptr);
  CHECK(!r.storage.catPack.empty());
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat"},"paired":false,"cat_art":null})", 300});
  r.sync();
  CHECK(r.app.config().pet == Pet::Unset);
  CHECK(r.storage.catPack.empty());
  CHECK(!r.storage.catHeldSaved);
  CHECK(r.ui.idle.unhatched);
}

TEST(a_dog_says_nothing_of_cats) {
  CatRig r;
  r.storage.makeDog();
  r.boot();
  r.sync();
  CHECK_EQ(r.catArtSent(0), std::string("(none)"));
  CHECK(kit::catPack() == nullptr);
}

// Bryan, 14 November 2026: a cat just hatched from an unhatched egg showed Waymond until the first
// sync named his look. The egg shows from the commit on, until his look comes.
TEST(a_cat_hatched_from_an_unhatched_egg_shows_the_egg_until_his_look_comes) {
  const Look ginger = look(0xfc00);
  CatRig r;
  r.storage.token.clear();
  r.storage.networksBlob.clear();
  r.storage.config.pet = Pet::Unset;
  r.storage.config.petName[0] = '\0';
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  CHECK(r.app.mode() == Mode::Setup);
  const size_t before = r.ui.idleHatching.size();
  r.net.file = ginger.pack;
  r.net.replies.push_back({200, reply(ginger), 300});
  // Bryan, 15 November 2026: the cat showed while his look was still being saved to flash, and the
  // egg looked stuck until SYNCED. The egg stays up, fully cracked, through the save.
  bool eggAtSave = false;
  int pctAtSave = -1;
  r.storage.onCatPackSave = [&] {
    eggAtSave = r.ui.idle.catHatching;
    pctAtSave = r.ui.idle.catPct;
  };
  r.board.beeps.clear();
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(2000);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(r.shows(ginger));
  CHECK_EQ(r.catArtSent(0), std::string(""));
  CHECK_EQ(r.storage.catPackSaves, 1);
  CHECK(eggAtSave);
  CHECK_EQ(pctAtSave, 100);
  // The chimes an unhatched egg's shakes make: each crack as it shows, then the hatch as he does,
  // and no sync beep on top of it.
  const std::vector<Beep> chimes = {Beep::FirstCrack, Beep::SecondCrack, Beep::Hatched};
  CHECK(r.board.beeps == chimes);
  // Every home screen from the commit until his look came was the egg, then him from then on.
  const std::vector<bool>& seen = r.ui.idleHatching;
  size_t came = before;
  while (came < seen.size() && seen[came]) came++;
  CHECK(came > before);
  CHECK(came < seen.size());
  for (size_t i = came; i < seen.size(); i++) CHECK(!seen[i]);
}

// A new bow tie comes with the cat on screen: nothing hatches, so the sync beeps as any other.
TEST(a_new_look_for_a_cat_on_screen_plays_no_hatching_chimes) {
  const Look ginger = look(0xfc00), tabby = look(0x8410);
  CatRig r;
  r.boot();
  r.net.file = ginger.pack;
  r.net.replies.push_back({200, reply(ginger), 300});
  r.sync();
  CHECK(r.shows(ginger));
  r.board.beeps.clear();
  r.net.file = tabby.pack;
  r.net.replies.push_back({200, reply(tabby), 300});
  r.sync();
  CHECK(r.shows(tabby));
  CHECK(r.board.beeps == std::vector<Beep>{Beep::Ok});
}

TEST(a_cat_hatched_where_the_backend_names_no_look_is_waymond_after_its_first_sync) {
  CatRig r;
  r.storage.token.clear();
  r.storage.networksBlob.clear();
  r.storage.config.pet = Pet::Unset;
  r.storage.config.petName[0] = '\0';
  r.boot();
  r.steps.shakeCount = App::kHatchJolts;
  r.run(App::kShakePollMs + 10);
  CHECK(r.app.mode() == Mode::Setup);
  // An answer with no cat_art at all (a backend from before hatched cats).
  r.net.replies.push_back({200, R"({"accepted":[],"config":{"pet":"cat"}})", 300});
  r.radio.phonePairs("Cafe", "latte1234", Pet::Cat);
  r.run(2000);
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.ui.idle.catHatching);
  CHECK(kit::catPack() == nullptr);
  CHECK_EQ(r.storage.catWantSize, 0u);
  CHECK(r.net.opens.empty());
}
