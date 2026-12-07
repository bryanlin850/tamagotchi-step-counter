// The step detector: a recorded walk on the real board, and made-up motion that must not count.
// The made-up drives and pocket walks further down are what a cat egg's beat check was tuned on.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "../catwalk_egg/src/core/step_detector.h"
#include "check.h"
#include "samples.h"

using namespace luna;

namespace {

// data/*.csv: "ms,x,y,z" in mg, with # comment lines. Every `keep`-th sample, to test lower rates.
std::vector<Sample> loadCsv(const char* path, int keep = 1) {
  std::vector<Sample> out;
  FILE* f = fopen(path, "r");
  if (!f) {
    fprintf(stderr, "  cannot open %s (run the tests from firmware/test)\n", path);
    return out;
  }
  char line[128];
  int i = 0;
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#') continue;
    float ms, x, y, z;
    if (sscanf(line, "%f,%f,%f,%f", &ms, &x, &y, &z) == 4 && i++ % keep == 0) out.push_back({x, y, z});
  }
  fclose(f);
  return out;
}

uint32_t count(const std::vector<Sample>& samples, float hz, uint32_t entrySteps = StepDetector::kEntrySteps) {
  StepDetector d(hz);
  d.setEntrySteps(entrySteps);
  for (const Sample& s : samples) d.add(s.x, s.y, s.z);
  return d.steps();
}
constexpr uint32_t kPerson = StepDetector::kPersonEntrySteps;

// As a cat egg counts all day: the person's longer run and, unless `rhythm` is false (how it
// counted before 8 November 2026), the walking beat.
uint32_t countAllDay(const std::vector<Sample>& samples, bool rhythm = true, float hz = 31.25f) {
  StepDetector d(hz);
  d.setEntrySteps(kPerson);
  d.setNeedsRhythm(rhythm);
  for (const Sample& s : samples) d.add(s.x, s.y, s.z);
  return d.steps();
}

// Gravity along z with a little sensor noise, plus a bump of `bumpMg` at each step time.
std::vector<Sample> synthetic(float hz, float seconds, float stepsPerS, float bumpMg, float startS = 0,
                              float stopS = 1e9f) {
  std::vector<Sample> out;
  srand(7);
  for (int i = 0; i < seconds * hz; i++) {
    float t = i / hz;
    float bump = 0;
    if (t >= startS && t < stopS) {
      float phase = fmodf((t - startS) * stepsPerS, 1.0f);
      bump = bumpMg * expf(-powf((phase - 0.3f) / 0.08f, 2.0f));  // a short peak once per step
    }
    float noise = (rand() % 21 - 10) * 0.5f;  // +-5 mg
    out.push_back({noise, -noise, 1000.0f + bump + noise});
  }
  return out;
}


// A small generator of its own, so every machine makes the same made-up motion.
struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed) : s(seed * 2654435761ull + 1) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return static_cast<uint32_t>(s >> 16);
  }
  float uniform() { return (next() & 0xFFFFFF) / 16777216.0f; }  // 0 to 1
  float normal() { return sqrtf(-2 * logf(uniform() + 1e-7f)) * cosf(6.2831853f * uniform()); }
};

// A person walking with the egg in a pocket: `cadence` steps a second, each one a heel strike, a
// push-off and the dip after, about `heightMg` high (give or take a fifth), each timed off the
// beat by `jitter` of a step. Every other step is `otherLeg` as strong: the leg without the egg.
std::vector<Sample> pocketWalk(float seconds, float cadence, float heightMg, float jitter, float otherLeg,
                               uint64_t seed, float hz = 31.25f) {
  Rng r(seed);
  std::vector<float> bumps(static_cast<size_t>(seconds * hz), 0.0f);
  float period = 1 / cadence;
  int k = 0;
  for (float t = period / 2; t < seconds; t += period, k++) {
    float at = t + jitter * period * r.normal();
    float h = heightMg * (1 + 0.2f * r.normal()) * (k % 2 ? otherLeg : 1.0f);
    for (int i = static_cast<int>((at - 0.3f) * hz); i < (at + 0.8f) * hz; i++) {
      if (i < 0 || i >= static_cast<int>(bumps.size())) continue;
      float dt = i / hz - at;
      bumps[i] += h * (expf(-powf(dt / 0.06f, 2)) + 0.6f * expf(-powf((dt - 0.18f) / 0.07f, 2)) -
                       0.5f * expf(-powf((dt - 0.38f) / 0.1f, 2)));
    }
  }
  std::vector<Sample> out;
  for (float b : bumps) {
    float noise = 4 * r.normal();
    out.push_back({noise, -noise, 1000 + b + 4 * r.normal()});
  }
  return out;
}

// What a spring and damper pass on when the road shakes them at random: a car's body bouncing at
// `hz0` (about 1 to 1.5 Hz in a car, `zeta` 0.2 to 0.4), or the seat buzzing. Scaled to `rmsMg`.
std::vector<float> bounce(float seconds, float hz0, float zeta, float rmsMg, Rng& r, float hz = 31.25f) {
  std::vector<float> out(static_cast<size_t>(seconds * hz), 0.0f);
  const int sub = 20;  // steps of the simulation per sample
  float w = 6.2831853f * hz0, dt = 1 / (hz * sub), x = 0, v = 0;
  double sum = 0;
  for (float& a : out) {
    float push = r.normal() * sqrtf(hz * sub);
    for (int s = 0; s < sub; s++) {
      v += (push - 2 * zeta * w * v - w * w * x) * dt;
      x += v * dt;
    }
    a = w * w * x;
    sum += a * a;
  }
  float scale = rmsMg / sqrtf(static_cast<float>(sum / out.size()));
  for (float& a : out) a *= scale;
  return out;
}

// The egg in a pocket on a drive: the body bouncing on its springs, the seat buzzing, a pothole
// every few seconds, and braking and turning leaning on it a few tenths of a g.
std::vector<Sample> drive(float seconds, float bodyHz, float zeta, float bodyMg, float seatMg, uint64_t seed,
                          float hz = 31.25f) {
  Rng r(seed);
  std::vector<float> body = bounce(seconds, bodyHz, zeta, bodyMg, r, hz);
  std::vector<float> seat = bounce(seconds, 9.0f, 0.3f, seatMg, r, hz);
  std::vector<Sample> out;
  float nextHole = 3 + 10 * r.uniform(), holeAt = -100, holeMg = 0, lean = 0;
  for (size_t i = 0; i < body.size(); i++) {
    float t = i / hz;
    if (t >= nextHole) {
      holeAt = t;
      holeMg = 150 + 350 * r.uniform();
      nextHole = t + 4 + 16 * r.uniform();
    }
    float since = t - holeAt;
    float hole = since < 1.5f ? holeMg * expf(-3 * since) * cosf(6.2831853f * 1.4f * since) : 0;
    lean += (-0.2f * lean + 30 * r.normal()) / hz;
    float noise = 4 * r.normal();
    out.push_back({10 * lean + noise, noise, 1000 + body[i] + seat[i] + hole + 4 * r.normal()});
  }
  return out;
}

struct Road {
  const char* name;
  float bodyHz, zeta, bodyMg, seatMg;
};

}  // namespace

TEST(sixty_steps_walked_in_place_count_as_sixty) {
  std::vector<Sample> full = loadCsv("data/walk_in_place_60.csv");
  CHECK(full.size() > 2000);
  uint32_t atFull = count(full, 62.5f);
  CHECK(atFull >= 57 && atFull <= 63);
  // The firmware samples at 31.25 Hz: every other sample of the same walk.
  uint32_t atHalf = count(loadCsv("data/walk_in_place_60.csv", 2), 31.25f);
  CHECK(atHalf >= 57 && atHalf <= 63);
}

TEST(lying_still_counts_nothing) {
  CHECK_EQ(count(synthetic(31.25f, 60, 2.0f, 0), 31.25f), 0u);
}

TEST(a_steady_walk_counts_every_step) {
  // 30 s at 2 steps a second with 150 mg bumps, like the recorded walk.
  uint32_t n = count(synthetic(31.25f, 30, 2.0f, 150), 31.25f);
  CHECK(n >= 58 && n <= 61);
}

TEST(a_few_jolts_do_not_count) {
  // Three knocks in a row, then nothing: fewer than the steps a run needs before it counts.
  CHECK_EQ(count(synthetic(31.25f, 20, 2.0f, 400, 1.0f, 2.5f), 31.25f), 0u);
}

TEST(a_pause_ends_a_run_and_the_next_run_counts_too) {
  std::vector<Sample> a = synthetic(31.25f, 10, 2.0f, 150, 0, 10);  // 20 steps
  std::vector<Sample> pause = synthetic(31.25f, 5, 2.0f, 0);
  std::vector<Sample> b = synthetic(31.25f, 10, 2.0f, 150, 0, 10);  // 20 more
  std::vector<Sample> all = a;
  all.insert(all.end(), pause.begin(), pause.end());
  all.insert(all.end(), b.begin(), b.end());
  uint32_t n = count(all, 31.25f);
  CHECK(n >= 38 && n <= 41);
}

TEST(a_knock_mid_walk_does_not_stop_the_count) {
  // 40 s at 2 steps a second, and the egg hits something hard 10 s in.
  std::vector<Sample> walk = synthetic(31.25f, 40, 2.0f, 150);
  walk[static_cast<size_t>(10.0f * 31.25f)].z += 1500;
  uint32_t n = count(walk, 31.25f);
  CHECK(n >= 75 && n <= 81);
}

TEST(a_jolt_before_the_first_step_does_not_silence_the_walk) {
  // Hold BOOT, the egg drops onto the leash (2 g), a second of rest, then 119 gentle steps.
  std::vector<Sample> walk = synthetic(31.25f, 61, 2.0f, 150, 1.5f);
  walk[static_cast<size_t>(0.5f * 31.25f)].z += 2000;
  uint32_t n = count(walk, 31.25f);
  CHECK(n >= 110 && n <= 120);
}

TEST(gentler_steps_after_brisk_ones_still_count) {
  std::vector<Sample> all = synthetic(31.25f, 20, 2.0f, 300);  // 40 brisk steps
  std::vector<Sample> gentle = synthetic(31.25f, 20, 2.0f, 110);  // then 40 half as strong
  all.insert(all.end(), gentle.begin(), gentle.end());
  uint32_t n = count(all, 31.25f);
  CHECK(n >= 74 && n <= 81);
}

TEST(steps_too_fast_to_be_walking_are_not_doubled) {
  // Bumps 5 a second: some are dropped as too close to the one before, never counted twice.
  uint32_t n = count(synthetic(31.25f, 20, 5.0f, 150), 31.25f);
  CHECK(n <= 100);
}

TEST(reset_starts_the_count_again) {
  StepDetector d(31.25f);
  for (const Sample& s : synthetic(31.25f, 10, 2.0f, 150)) d.add(s.x, s.y, s.z);
  CHECK(d.steps() > 0);
  d.reset();
  CHECK_EQ(d.steps(), 0u);
  for (const Sample& s : synthetic(31.25f, 10, 2.0f, 0)) d.add(s.x, s.y, s.z);
  CHECK_EQ(d.steps(), 0u);
}

TEST(a_person_all_day_needs_a_longer_run_but_loses_no_steps_of_a_walk) {
  // The recorded walk and a made-up one count the same with a cat egg's settings.
  uint32_t walked = countAllDay(loadCsv("data/walk_in_place_60.csv", 2));
  CHECK(walked >= 57 && walked <= 63);
  uint32_t n = countAllDay(synthetic(31.25f, 30, 2.0f, 150));
  CHECK(n >= 58 && n <= 61);
  // Fidgeting in a chair: eight steps' worth of bumps, then a long rest. A dog's walk counts them.
  std::vector<Sample> fidget = synthetic(31.25f, 20, 2.0f, 150, 1.0f, 5.0f);
  CHECK(count(fidget, 31.25f) >= 7);
  CHECK_EQ(countAllDay(fidget), 0u);
  CHECK_EQ(countAllDay(fidget, false), 0u);  // the longer run alone was enough for this
  // Bursts of them all day still add nothing.
  std::vector<Sample> day;
  for (int i = 0; i < 6; i++) day.insert(day.end(), fidget.begin(), fidget.end());
  CHECK_EQ(countAllDay(day), 0u);
}

TEST(a_reset_keeps_the_entry_steps_and_the_beat_check) {
  StepDetector d(31.25f);
  d.setEntrySteps(kPerson);
  d.setNeedsRhythm(true);
  for (const Sample& s : pocketWalk(30, 1.8f, 180, 0.04f, 1, 1)) d.add(s.x, s.y, s.z);
  CHECK(d.rhythm() > 0.75f);
  d.reset();
  CHECK_EQ(d.rhythm(), 0.0f);  // nothing heard since
  for (const Sample& s : synthetic(31.25f, 20, 2.0f, 150, 1.0f, 5.0f)) d.add(s.x, s.y, s.z);
  CHECK_EQ(d.steps(), 0u);
  for (const Sample& s : drive(120, 1.3f, 0.3f, 60, 25, 1)) d.add(s.x, s.y, s.z);
  CHECK_EQ(d.steps(), 0u);
}

// ---------------------------------------------------------------- a cat egg on a drive

// Bryan, 8 November 2026: Waymond over-counts on drives. Made-up drives on roads from smooth to
// rough counted thousands of steps an hour without the beat check, and count none with it.
TEST(a_drive_adds_no_steps_to_a_cat_egg) {
  const Road roads[] = {{"highway", 1.3f, 0.3f, 30, 15},
                        {"town", 1.3f, 0.3f, 60, 25},
                        {"rough road", 1.3f, 0.3f, 120, 40},
                        {"stiff springs", 1.8f, 0.4f, 100, 40}};
  uint32_t before = 0;
  for (const Road& road : roads) {
    for (uint64_t seed = 1; seed <= 2; seed++) {
      std::vector<Sample> tenMinutes = drive(600, road.bodyHz, road.zeta, road.bodyMg, road.seatMg, seed);
      uint32_t n = countAllDay(tenMinutes);
      if (n > 5) fprintf(stderr, "  %s, drive %d: %u steps\n", road.name, static_cast<int>(seed), n);
      CHECK(n <= 5);
      before += countAllDay(tenMinutes, false);
    }
  }
  CHECK(before > 2000);  // the drives are bumpy enough to have counted, before
}




// Worn shocks bounce on at the spring's own beat, which comes close to a walk's. Some of that
// still counts: a fiftieth to a twentieth of what did.
TEST(a_car_bouncing_at_a_walking_pace_counts_a_tenth_at_most) {
  const Road roads[] = {{"bouncy", 1.6f, 0.15f, 80, 25}, {"worn shocks", 2.0f, 0.1f, 80, 25}};
  for (const Road& road : roads) {
    uint32_t now = 0, before = 0;
    for (uint64_t seed = 1; seed <= 3; seed++) {
      std::vector<Sample> tenMinutes = drive(600, road.bodyHz, road.zeta, road.bodyMg, road.seatMg, seed);
      now += countAllDay(tenMinutes);
      before += countAllDay(tenMinutes, false);
    }
    if (now * 10 > before) fprintf(stderr, "  %s: %u steps, %u before\n", road.name, now, before);
    CHECK(before > 1000);
    CHECK(now * 10 <= before);
  }
}

// What the beat check must not cost: every kind of walk counts as it did without it, or nearly. A
// very uneven pace (each step 8 % off the beat) can lose a few percent.
TEST(a_walk_in_a_pocket_counts_as_it_did_before_the_beat_check) {
  struct Walk {
    const char* name;
    float cadence, heightMg, jitter, otherLeg;
  } walks[] = {{"steady", 2.0f, 150, 0.03f, 1},  {"slow", 1.4f, 120, 0.04f, 1},
               {"brisk", 2.3f, 250, 0.03f, 1},   {"uneven pace", 1.8f, 180, 0.08f, 1},
               {"limping", 1.9f, 220, 0.04f, 0.5f}, {"gentle", 1.8f, 90, 0.04f, 1}};
  for (const Walk& w : walks) {
    uint32_t now = 0, before = 0;
    for (uint64_t seed = 1; seed <= 4; seed++) {
      std::vector<Sample> minute = pocketWalk(60, w.cadence, w.heightMg, w.jitter, w.otherLeg, seed);
      now += countAllDay(minute);
      before += countAllDay(minute, false);
    }
    if (now * 100 < before * 94) fprintf(stderr, "  %s: %u steps, %u before\n", w.name, now, before);
    CHECK(now * 100 >= before * 94);
    CHECK(now <= before);
  }
}

// The pace the walking dog keeps step with: the time from one step to the next, in samples.
TEST(the_pace_is_the_time_from_step_to_step) {
  // From a stroll to brisk, steady or uneven (each step 8 % off the beat, which misses one step in
  // ten or so): read once a second, as the app does, from 10 s in, it stays within a tenth (an
  // eighth for the uneven one, when two steps in a row go missing).
  struct Walk {
    float cadence, jitter;
  } walks[] = {{1.25f, 0.03f}, {1.6f, 0.04f}, {2.0f, 0.03f}, {2.0f, 0.08f}};
  for (const Walk& w : walks) {
    std::vector<Sample> minute = pocketWalk(60, w.cadence, 180, w.jitter, 1, 3);
    StepDetector d(31.25f);
    CHECK_EQ(d.stepGapSamples(), 0.0f);
    float want = 31.25f / w.cadence, worst = 0;
    for (size_t i = 0; i < minute.size(); i++) {
      d.add(minute[i].x, minute[i].y, minute[i].z);
      if (i == 31) CHECK_EQ(d.stepGapSamples(), 0.0f);  // a second in: too few steps to tell
      if (i >= 310 && i % 31 == 0) worst = std::max(worst, fabsf(d.stepGapSamples() - want) / want);
    }
    float most = w.jitter > 0.05f ? 0.125f : 0.1f;
    if (worst > most) fprintf(stderr, "  %.2f a second, %.2f off the beat: up to %.0f%% off\n", w.cadence, w.jitter, 100 * worst);
    CHECK(worst <= most);
    d.reset();
    CHECK_EQ(d.stepGapSamples(), 0.0f);
  }
}


TEST(a_few_steps_across_the_room_still_count) {
  // Sitting still, 15 steps to the kitchen, still again.
  for (uint64_t seed = 1; seed <= 4; seed++) {
    std::vector<Sample> walk = pocketWalk(15 / 1.8f, 1.8f, 180, 0.04f, 1, seed);
    std::vector<Sample> still = synthetic(31.25f, 5, 2.0f, 0);
    std::vector<Sample> all = still;
    all.insert(all.end(), walk.begin(), walk.end());
    all.insert(all.end(), still.begin(), still.end());
    uint32_t n = countAllDay(all);
    CHECK(n >= 13 && n <= 15);
  }
}

TEST(a_walk_straight_after_a_drive_counts_only_the_walk) {
  for (uint64_t seed = 1; seed <= 3; seed++) {
    std::vector<Sample> all = drive(120, 1.3f, 0.3f, 60, 25, seed);
    std::vector<Sample> walk = pocketWalk(60, 1.8f, 180, 0.04f, 1, seed);  // 108 steps
    all.insert(all.end(), walk.begin(), walk.end());
    uint32_t n = countAllDay(all);
    CHECK(n >= 100 && n <= 115);
    CHECK(countAllDay(all, false) > 150);
  }
}

TEST(a_knock_or_a_stumble_mid_walk_costs_a_cat_egg_almost_nothing) {
  std::vector<Sample> walk = pocketWalk(60, 1.8f, 180, 0.04f, 1, 5);  // 108 steps
  uint32_t clean = countAllDay(walk);
  for (float at : {15.0f, 30.0f, 45.0f}) walk[static_cast<size_t>(at * 31.25f)].z += 1500;
  uint32_t knocked = countAllDay(walk);
  CHECK(knocked + 4 >= clean && knocked <= clean + 3);
}

TEST(the_beat_is_clear_on_a_walk_and_not_on_a_drive) {
  StepDetector walking(31.25f), driving(31.25f);
  walking.setNeedsRhythm(true);
  driving.setNeedsRhythm(true);
  std::vector<Sample> walk = loadCsv("data/walk_in_place_60.csv", 2);
  std::vector<Sample> car = drive(walk.size() / 31.25f, 1.3f, 0.3f, 60, 25, 9);
  float walkSum = 0, carSum = 0;
  int checks = 0;
  for (size_t i = 0; i < walk.size(); i++) {
    walking.add(walk[i].x, walk[i].y, walk[i].z);
    driving.add(car[i].x, car[i].y, car[i].z);
    if (i >= 8 * 31.25f && i % 16 == 0) {  // past the first window, twice a second
      walkSum += walking.rhythm();
      carSum += driving.rhythm();
      checks++;
    }
  }
  CHECK(walkSum / checks > 0.8f);
  CHECK(carSum / checks < 0.5f);
  StepDetector dog(31.25f);  // a dog's walk doesn't check the beat, and keeps no window for it
  for (const Sample& s : walk) dog.add(s.x, s.y, s.z);
  CHECK_EQ(dog.rhythm(), 0.0f);
}

// Browsing a shop: a few steps, a turn, a stop to look, the steps 0.4 to 0.8 s apart with no beat to
// them, and the egg on the hip swinging some 10 degrees with each stride. The beat check alone
// dropped nearly all of it (0 of the 82 steps Bryan counted in a shop, 28 November 2026); the steps
// are sharp and the egg tilts with them, as no car's bumps are, so they count now.
std::vector<Sample> browsing(float seconds, uint64_t seed, uint32_t* stepsOut, float swingDeg = 18, float hz = 31.25f) {
  Rng r(seed);
  const size_t n = static_cast<size_t>(seconds * hz);
  std::vector<float> bumps(n, 0.0f), tilt(n, 0.0f);
  uint32_t steps = 0;
  float t = 2;
  while (t < seconds - 6) {
    int burst = 12 + static_cast<int>(r.uniform() * 12);  // a dozen steps or two to the next shelf
    for (int k = 0; k < burst && t < seconds - 2; k++, steps++) {
      float h = 350 * (1 + 0.2f * r.normal());
      for (int i = static_cast<int>((t - 0.3f) * hz); i < (t + 0.8f) * hz; i++) {
        if (i < 0 || i >= static_cast<int>(n)) continue;
        float dt = i / hz - t;
        bumps[i] += h * (1.3f * expf(-powf(dt / 0.02f, 2)) + 0.6f * expf(-powf((dt - 0.18f) / 0.07f, 2)) -
                         0.5f * expf(-powf((dt - 0.38f) / 0.1f, 2)));  // a hard floor: a sharp heel strike
      }
      float gap = 0.4f + 0.4f * r.uniform();
      for (int i = static_cast<int>(t * hz); i < (t + gap) * hz && i < static_cast<int>(n); i++)
        tilt[i] = (k % 2 ? -swingDeg : swingDeg) * sinf(3.14159265f * (i / hz - t) / gap);
      t += gap;
    }
    t += 3 + 3 * r.uniform();  // stop to look
  }
  std::vector<Sample> out;
  for (size_t i = 0; i < n; i++) {
    float a = tilt[i] * (3.14159265f / 180), g = 1000 + bumps[i];
    out.push_back({4 * r.normal(), g * sinf(a) + 4 * r.normal(), g * cosf(a) + 4 * r.normal()});
  }
  *stepsOut = steps;
  return out;
}

TEST(browsing_a_shop_counts_though_it_keeps_no_beat) {
  for (uint64_t seed = 1; seed <= 4; seed++) {
    uint32_t taken = 0;
    std::vector<Sample> visit = browsing(300, seed, &taken);
    uint32_t n = countAllDay(visit), before = countAllDay(visit, false);
    if (n * 100 < taken * 80 || n > taken + 10)
      fprintf(stderr, "  browsing %d: %u steps, %u taken, %u without the beat check\n", static_cast<int>(seed), n, taken, before);
    CHECK(taken > 300);
    CHECK(n * 100 >= taken * 80 && n <= taken + 10);
    // The same jolts with the egg held still (sharp, but not swinging) still need the beat.
    uint32_t held = countAllDay(browsing(300, seed, &taken, 0));
    if (held * 10 > taken) fprintf(stderr, "  browsing %d, held still: %u steps\n", static_cast<int>(seed), held);
    CHECK(held * 10 <= taken);
  }
}
