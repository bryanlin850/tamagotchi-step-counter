// A drive-log build's drives (DRIVE_LOG in config.h): the log's flash format, the DRIVE key on a
// cat egg, and its screens.
#include <stdlib.h>

#include <string>
#include <vector>

#include "../catwalk_egg/src/core/app.h"
#include "../catwalk_egg/src/core/drive_log.h"
#include "../catwalk_egg/src/core/screens.h"
#include "check.h"
#include "fakes.h"

using namespace luna;

namespace {

struct DriveRig {
  fake::FakeTime t;
  fake::Clock clock{t};
  fake::Steps steps;
  fake::Storage storage;
  fake::Network net{t};
  fake::SetupRadio radio;
  fake::Board board;
  fake::Ui ui;
  App app;

  explicit DriveRig(bool driveLog = true, bool cat = true)
      : app(AppDeps{clock, steps, storage, net, radio, board, ui},
            Identity{"dogtama-4b8c", "0.2.0", {}, "3c8427e24b8c", driveLog}) {
    net.ntpAfterMs = -1;
    storage.pair();
    if (cat) storage.makeCat();
    else storage.makeDog();
    storage.lastCheckIn = t.epoch;
  }
  void boot() {
    app.begin(t.ms, true);
    run(500);
  }
  void run(uint32_t ms, bool pwrDown = false, Touch touch = {}) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t.advance(10);
      Inputs in{false, pwrDown};
      if (app.touchActive()) in.touch = touch;
      app.update(t.ms, in);
    }
  }
  void idle(uint32_t ms) {  // a second a loop, nothing pressed
    for (uint32_t i = 0; i < ms; i += 1000) {
      t.advance(1000);
      app.update(t.ms, Inputs{false, false});
    }
  }
  void tap(int x, int y) {
    run(80, false, Touch{true, static_cast<int16_t>(x), static_cast<int16_t>(y)});
    run(100);
  }
  void tapDrive() {  // CARE, the home bar's middle key, then its DRIVE tile
    tap(120, 250);
    tap(60, 166);
  }
  // Lights the screen with a PWR press, which does nothing else on a dark screen.
  void light() {
    run(100, true);
    run(100);
  }
};

}  // namespace

TEST(the_drive_log_keeps_its_drives_through_flash) {
  DriveLog log;
  Drive& d = log.start(1793000000);
  d.seconds = 1500;
  d.steps = 12;
  d.oldSteps = 1840;
  d.samples = 46875;
  log.end();
  log.start(0).steps = 3;  // still going, with no clock
  uint8_t blob[DriveLog::kBlobBytes];
  size_t n = log.serialize(blob, sizeof(blob));
  CHECK(n > 0);
  DriveLog back;
  CHECK(back.deserialize(blob, n));
  CHECK_EQ(back.size(), 2u);
  CHECK(back.open());
  CHECK_EQ(back.at(0).number, 1u);
  CHECK_EQ(back.at(0).startUtc, 1793000000u);
  CHECK_EQ(back.at(0).seconds, 1500u);
  CHECK_EQ(back.at(0).oldSteps, 1840u);
  CHECK_EQ(back.at(0).samples, 46875u);
  CHECK_EQ(back.at(1).number, 2u);
  CHECK_EQ(back.at(1).steps, 3u);
  back.end();
  CHECK_EQ(back.start(5).number, 3u);  // the numbering carries on
  // Not a drive log, or cut short: nothing taken.
  DriveLog other;
  CHECK(!other.deserialize(blob, 9));
  blob[0] = 'X';
  CHECK(!other.deserialize(blob, n));
  CHECK_EQ(other.size(), 0u);
}

TEST(a_full_drive_log_drops_its_oldest_and_never_reuses_a_number) {
  DriveLog log;
  for (size_t i = 0; i < DriveLog::kMax + 5; i++) {
    log.start(static_cast<uint32_t>(1000 + i));
    log.end();
  }
  CHECK_EQ(log.size(), DriveLog::kMax);
  CHECK_EQ(log.at(0).number, 6u);
  CHECK_EQ(log.at(DriveLog::kMax - 1).number, static_cast<uint32_t>(DriveLog::kMax + 5));
  log.clear();
  CHECK_EQ(log.size(), 0u);
  CHECK_EQ(log.start(1).number, static_cast<uint32_t>(DriveLog::kMax + 6));  // so no recording is overwritten
}

TEST(only_a_drive_log_builds_cat_has_the_drive_key) {
  {
    DriveRig r;
    r.boot();
    CHECK(r.ui.style.driveKey);
  }
  {
    DriveRig r(false);  // the build everyone gets
    r.boot();
    CHECK(!r.ui.style.driveKey);
    r.tapDrive();
    CHECK(r.ui.keys.back() == Key::Fetch);  // CARE has no DRIVE tile there
    CHECK_EQ(r.storage.driveSaves, 0);
  }
  {
    DriveRig r(true, false);  // a dog
    r.boot();
    CHECK(!r.ui.style.driveKey);
  }
}

// A drive-log build's dog records each walk, from the BOOT hold that starts it to the one that ends
// it; the build everyone gets records nothing.
TEST(a_drive_log_builds_dog_records_every_walk) {
  for (bool driveLog : {true, false}) {
    DriveRig r(driveLog, false);
    r.boot();
    auto holdBoot = [&] {
      for (uint32_t i = 0; i < 1200; i += 10) {
        r.t.advance(10);
        r.app.update(r.t.ms, Inputs{true, false});
      }
      r.run(100);
    };
    holdBoot();
    CHECK(r.app.mode() == Mode::Walking);
    CHECK_EQ(r.steps.recording, driveLog);
    if (driveLog) {
      CHECK_EQ(r.steps.recordNumber, 1u);
      CHECK(r.app.drives().open());
    }
    for (int m = 0; m < 3; m++) {
      r.run(60000);
      r.steps.count += 110;
      r.steps.samples += 1830;
    }
    r.run(1000);
    holdBoot();
    CHECK(r.app.mode() != Mode::Walking);
    CHECK(!r.steps.recording);
    if (!driveLog) {
      CHECK_EQ(r.app.drives().size(), 0u);
      CHECK_EQ(r.storage.driveSaves, 0);
      continue;
    }
    CHECK(!r.app.drives().open());
    const Drive& d = r.app.drives().at(0);
    CHECK_EQ(d.steps, 330u);
    CHECK_EQ(d.oldSteps, 330u);
    CHECK_EQ(d.samples, 3u * 1830u);
    CHECK(d.seconds >= 180 && d.seconds <= 185);
    DriveLog saved;
    CHECK(saved.deserialize(r.storage.driveBlob.data(), r.storage.driveBlob.size()));
    CHECK_EQ(saved.size(), 1u);
    CHECK(!saved.open());
  }
}

TEST(drive_and_stop_mark_a_drive_with_its_steps_and_the_old_counters) {
  DriveRig r;
  r.boot();
  r.steps.count = 40;  // a walk to the car: before the drive
  r.steps.oldCount = 45;
  r.idle(2000);
  r.light();
  r.tapDrive();
  CHECK(r.ui.keys.back() == Key::Drive);
  CHECK(r.board.beeps.back() == Beep::Start);
  CHECK(r.app.drives().open());
  CHECK(r.steps.recording);
  CHECK_EQ(r.steps.recordNumber, 1u);
  CHECK(r.t.epoch - r.steps.recordStartUtc <= 1);  // just now
  CHECK(r.ui.idle.driving);
  CHECK(r.storage.driveSaves >= 1);
  // 25 minutes on the road: the beat check lets 12 through, the old counter took 1,840.
  for (int i = 0; i < 25; i++) {
    r.steps.count += i == 10 ? 12 : 0;
    r.steps.oldCount += 1840 / 25 + (i < 1840 % 25 ? 1 : 0);
    r.steps.samples += 1875;
    r.idle(60000);
  }
  CHECK_EQ(r.app.stepLog().today().steps, 52u);  // the day keeps counting as it would
  r.light();
  r.idle(1000);
  CHECK(r.ui.idle.driving);
  CHECK(r.ui.idle.driveS >= 25 * 60);
  r.tapDrive();
  CHECK(r.board.beeps.back() == Beep::Stop);
  CHECK(!r.app.drives().open());
  CHECK(!r.steps.recording);
  const Drive& d = r.app.drives().at(0);
  CHECK_EQ(d.steps, 12u);
  CHECK_EQ(d.oldSteps, 1840u);
  CHECK_EQ(d.samples, 25u * 1875u);
  CHECK(d.seconds >= 25 * 60 && d.seconds <= 25 * 60 + 10);
  CHECK(r.ui.idle.driveDone);
  CHECK_EQ(r.ui.idle.driveOldSteps, 1840u);
  // In flash, as it ended.
  DriveLog saved;
  CHECK(saved.deserialize(r.storage.driveBlob.data(), r.storage.driveBlob.size()));
  CHECK(!saved.open());
  CHECK_EQ(saved.at(0).oldSteps, 1840u);
  // Its numbers stay up 10 s, then the keys are back.
  r.run(kDriveDoneMs + 1100);
  CHECK(!r.ui.idle.driveDone);
}

TEST(a_tap_on_a_drives_numbers_only_ends_them) {
  DriveRig r;
  r.boot();
  r.tapDrive();
  r.idle(5000);
  r.light();
  r.tapDrive();
  CHECK(r.ui.idle.driveDone);
  size_t keys = r.ui.keys.size();
  r.tap(120, 250);  // on the numbers, where CARE is: they go, and nothing opens
  CHECK(r.app.mode() == Mode::Idle);
  CHECK(!r.ui.idle.driveDone);
  CHECK(!r.app.drives().open());
  CHECK_EQ(r.ui.keys.size(), keys);
  CHECK_EQ(r.app.drives().size(), 1u);
}

TEST(a_tap_on_the_cat_still_pets_him_in_a_drive_log_build) {
  DriveRig r;
  r.boot();
  r.tap(120, 100);
  CHECK(r.ui.keys.back() == Key::Pet);
  CHECK(r.board.beeps.back() == Beep::Pet);
  CHECK(!r.app.drives().open());
}

// A dog's recorded walk is saved as it goes, so a restart mid-walk keeps its numbers up to the
// last save (Greptile on PR #73), as a cat's drive does.
TEST(a_dog_egg_restarting_mid_walk_keeps_the_walks_recording_to_its_last_save) {
  DriveRig r(true, false);
  r.boot();
  for (uint32_t i = 0; i < 1200; i += 10) {  // BOOT held: a walk
    r.t.advance(10);
    r.app.update(r.t.ms, Inputs{true, false});
  }
  r.run(100);
  CHECK(r.app.mode() == Mode::Walking);
  for (int m = 0; m < 12; m++) {
    r.steps.count += 110;
    r.steps.samples += 1830;
    r.run(60000);
  }
  CHECK(r.app.drives().open());
  // The board restarts with the walk's recording open in flash.
  DriveRig again(true, false);
  again.storage = r.storage;
  again.boot();
  CHECK(!again.app.drives().open());
  CHECK_EQ(again.app.drives().size(), 1u);
  const Drive& d = again.app.drives().at(0);
  CHECK(d.seconds >= 10 * 60);
  CHECK(d.steps >= 10u * 110u);
  CHECK_EQ(d.oldSteps, d.steps);
  CHECK(d.samples >= 10u * 1830u);
}

TEST(switching_off_mid_drive_ends_it_and_a_crash_ends_it_at_its_last_save) {
  {
    DriveRig r;
    r.boot();
    r.tapDrive();
    r.steps.oldCount = 300;
    r.idle(3 * 60000);
    r.light();
    r.run(5200, true);  // PWR held 5 s
    CHECK(!r.app.drives().open());
    DriveLog saved;
    CHECK(saved.deserialize(r.storage.driveBlob.data(), r.storage.driveBlob.size()));
    CHECK(!saved.open());
    CHECK_EQ(saved.at(0).oldSteps, 300u);
  }
  {
    DriveRig r;
    r.boot();
    r.tapDrive();
    r.steps.oldCount = 500;
    r.idle(12 * 60000);  // saved after 10 minutes
    // The board restarts with the drive open in flash.
    DriveRig again;
    again.storage = r.storage;
    again.boot();
    CHECK(!again.app.drives().open());
    CHECK_EQ(again.app.drives().size(), 1u);
    CHECK_EQ(again.app.drives().at(0).oldSteps, 500u);
    CHECK(again.app.drives().at(0).seconds >= 10 * 60);
  }
}

TEST(drives_are_forgotten_only_between_drives) {
  DriveRig r;
  r.boot();
  r.tapDrive();
  CHECK(!r.app.forgetDrives());
  CHECK_EQ(r.app.drives().size(), 1u);
  r.tapDrive();
  r.run(kDriveDoneMs + 100);
  CHECK(r.app.forgetDrives());
  CHECK_EQ(r.app.drives().size(), 0u);
  DriveLog saved;
  CHECK(saved.deserialize(r.storage.driveBlob.data(), r.storage.driveBlob.size()));
  CHECK_EQ(saved.size(), 0u);
}

// ---------------------------------------------------------------- the screens

namespace {

struct Frame {
  std::vector<uint16_t> px = std::vector<uint16_t>(kScreenW * kScreenH, 0x1234);
  Canvas c{px.data()};
};

void save(const Frame& f, const std::string& name) {  // as test_cat_screens.cpp, with LUNA_SCREENS_DIR
  const char* dir = getenv("LUNA_SCREENS_DIR");
  if (!dir) return;
  FILE* out = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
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

Frame drawIdle(const IdleView& v, bool driveKey) {
  ScreenStyle st{"Waymond", false};
  st.pet = Pet::Cat;
  st.driveKey = driveKey;
  ScreenModel m;
  m.showIdle(v, 0);
  Frame f;
  drawScreen(f.c, m.state(), st, 0);
  return f;
}

IdleView catIdle() {
  IdleView v{};
  v.batteryPct = 64;
  v.sinceLastWalkS = UINT32_MAX;
  v.clockValid = true;
  v.localTimeS = 17 * 3600 + 40 * 60;
  v.stepsToday = 6240;
  v.stepGoal = 10000;
  v.mood = Mood::Content;
  return v;
}

int differing(const Frame& a, const Frame& b, int top, int bottom) {
  int n = 0;
  for (int y = top; y < bottom; y++)
    for (int x = 0; x < kScreenW; x++) n += a.px[y * kScreenW + x] != b.px[y * kScreenW + x];
  return n;
}

}  // namespace

TEST(the_drive_key_lives_on_care_and_a_drive_takes_the_ground_line) {
  IdleView v = catIdle();
  Frame plain = drawIdle(v, false), keyed = drawIdle(v, true);
  save(keyed, "drive-key");
  CHECK_EQ(differing(plain, keyed, 0, kScreenH), 0);  // home is as it always is: DRIVE is a CARE tile

  v.driving = true;
  v.driveS = 12 * 60 + 30;
  Frame driving = drawIdle(v, true);
  save(driving, "drive-driving");
  CHECK(differing(keyed, driving, 170, kBarTop) > 0);  // DRIVING 12 MIN, not the steps
  CHECK_EQ(differing(keyed, driving, kBarTop, kScreenH), 0);

  v.driving = false;
  v.driveDone = true;
  v.driveS = 25 * 60;
  v.driveSteps = 12;
  v.driveOldSteps = 1840;
  Frame done = drawIdle(v, true);
  save(done, "drive-done");
  CHECK(differing(keyed, done, kBarTop, kScreenH) > 0);
  CHECK_EQ(differing(keyed, done, 0, kBarTop), 0);
}
