// A cat egg's day log, its flash format, and the mood the day's pace gives.
#include <memory>

#include "../catwalk_egg/src/core/civil_time.h"
#include "../catwalk_egg/src/core/mood.h"
#include "../catwalk_egg/src/core/step_log.h"
#include "../catwalk_egg/src/core/walk_queue.h"  // crc32
#include "check.h"

using namespace luna;

namespace {

constexpr int32_t kCentral = -6 * 3600;  // America/Chicago in November

int32_t dayOf(int year, unsigned month, unsigned day) { return static_cast<int32_t>(daysFromCivil(year, month, day)); }

// Local time on a day, as the clock chip and the time zone give it.
LocalNow at(int32_t day, int hour, int minute = 0, int32_t offsetS = kCentral) {
  int64_t local = static_cast<int64_t>(day) * 86400 + hour * 3600 + minute * 60;
  return LocalNow{static_cast<uint32_t>(local - offsetS), offsetS, true};
}

constexpr LocalNow kNoClock{0, 0, false};

uint32_t hoursSum(const StepDay& d) {
  uint32_t sum = 0;
  for (uint16_t h : d.hours) sum += h;
  return sum;
}

// A whole day counted and closed: settle into it, count, and settle into the next.
void day(StepLog& log, int32_t d, uint32_t steps, uint32_t goal = 10000) {
  log.settle(at(d, 12), goal);
  log.add(steps, at(d, 12));
  log.settle(at(d + 1, 0, 1), goal);
}

}  // namespace

TEST(today_counts_by_local_hour_and_closes_at_midnight) {
  StepLog log;
  const int32_t nov3 = dayOf(2026, 11, 3);
  CHECK(!log.settle(at(nov3, 8, 15), 10000));
  log.add(300, at(nov3, 8, 15));
  log.add(500, at(nov3, 9, 10));
  CHECK_EQ(log.today().day, nov3);
  CHECK_EQ(log.today().steps, 800u);
  CHECK_EQ(log.today().goal, 10000u);
  CHECK_EQ(log.today().hours[8], 300);
  CHECK_EQ(log.today().hours[9], 500);
  CHECK_EQ(log.pendingCount(), 0u);

  CHECK(!log.settle(at(nov3, 23, 59), 10000));
  CHECK(log.settle(at(nov3 + 1, 0, 1), 8000));  // a new goal from the app applies from the new day
  CHECK_EQ(log.pendingCount(), 1u);
  CHECK_EQ(log.pending(0).day, nov3);
  CHECK_EQ(log.pending(0).steps, 800u);
  CHECK_EQ(log.pending(0).goal, 10000u);
  CHECK_EQ(log.today().day, nov3 + 1);
  CHECK_EQ(log.today().steps, 0u);
  CHECK_EQ(log.today().goal, 8000u);
  CHECK_EQ(log.totalSteps(), 800u);
  // The finished day stays on the week once it has gone up.
  CHECK(log.removePending(nov3));
  CHECK(!log.removePending(nov3));
  CHECK_EQ(log.onDay(nov3).steps, 800u);
  CHECK_EQ(log.onDay(nov3 + 1).day, nov3 + 1);
  CHECK_EQ(log.onDay(nov3 - 1).day, -1);
}

TEST(steps_with_no_clock_wait_and_join_today_in_no_hour) {
  StepLog log;
  log.settle(kNoClock, 10000);
  log.add(120, kNoClock);
  CHECK_EQ(log.today().day, -1);
  CHECK_EQ(log.undated(), 120u);
  CHECK_EQ(log.shownToday(false), 120u);
  CHECK_EQ(log.totalSteps(), 120u);

  const int32_t nov3 = dayOf(2026, 11, 3);
  log.settle(at(nov3, 10), 10000);
  CHECK_EQ(log.undated(), 0u);
  CHECK_EQ(log.today().steps, 120u);
  CHECK_EQ(hoursSum(log.today()), 0u);  // no telling which hour they were in
  log.add(30, at(nov3, 10, 5));
  CHECK_EQ(log.today().steps, 150u);
  CHECK_EQ(log.shownToday(true), 150u);

  // The clock goes again mid-day: the screen counts from 0, the row keeps what it had.
  log.add(40, kNoClock);
  CHECK_EQ(log.shownToday(false), 40u);
  CHECK_EQ(log.today().steps, 150u);
  log.settle(at(nov3, 11), 10000);
  CHECK_EQ(log.today().steps, 190u);
}

TEST(a_clock_set_back_a_day_keeps_the_count_as_today) {
  StepLog log;
  const int32_t nov4 = dayOf(2026, 11, 4);
  log.settle(at(nov4, 9), 10000);
  log.add(700, at(nov4, 9));
  CHECK(!log.settle(at(nov4 - 1, 9), 10000));
  CHECK_EQ(log.today().day, nov4 - 1);
  CHECK_EQ(log.today().steps, 700u);
  CHECK_EQ(log.pendingCount(), 0u);
}

// Waymond, 2026-10-29: one read of the clock chip came back as a date from before 2026 while the
// clock still said it knew the time. Today's row moved onto that date, the next good read closed
// it, and the backend refused it, so the egg dropped the day's steps.
TEST(a_bad_clock_read_never_moves_today_onto_a_date_long_gone) {
  StepLog log;
  const int32_t oct29 = dayOf(2026, 10, 29);
  day(log, oct29 - 1, 1574, 8000);
  log.add(11, at(oct29, 10, 30));

  const LocalNow bad{946684800, kCentral, true};  // 2000-01-01, the chip's reset value
  CHECK(!log.settle(bad, 8000));
  log.add(3, bad);  // counted, in no hour
  CHECK_EQ(log.today().day, oct29);
  CHECK_EQ(log.shownToday(true), 14u);

  CHECK(!log.settle(at(oct29, 10, 31), 8000));
  CHECK_EQ(log.today().day, oct29);
  CHECK_EQ(log.today().steps, 14u);
  CHECK_EQ(hoursSum(log.today()), 11u);
  CHECK_EQ(log.pendingCount(), 1u);  // only yesterday
  CHECK_EQ(log.pending(0).day, oct29 - 1);
}

TEST(a_day_and_an_hour_never_overflow) {
  StepLog log;
  const int32_t nov3 = dayOf(2026, 11, 3);
  log.settle(at(nov3, 9), 10000);
  log.add(70000, at(nov3, 9));
  CHECK_EQ(log.today().hours[9], 65535);
  log.add(100000, at(nov3, 10));
  CHECK_EQ(log.today().steps, StepLog::kMaxDaySteps);
  CHECK_EQ(log.today().hours[10], 65535);
  log.add(5, at(nov3, 11));
  CHECK_EQ(log.today().hours[11], 0);  // nothing was added
  log.add(UINT32_MAX, kNoClock);
  log.add(UINT32_MAX, kNoClock);
  CHECK_EQ(log.undated(), StepLog::kMaxDaySteps);
}

TEST(streaks_count_met_days_in_a_row_and_today_joins_once_met) {
  StepLog log;
  const int32_t d0 = dayOf(2026, 11, 1);
  day(log, d0, 10000);
  day(log, d0 + 1, 12000);
  day(log, d0 + 2, 10500);
  day(log, d0 + 3, 9999);  // one short
  day(log, d0 + 4, 11000);
  day(log, d0 + 5, 10000);
  const int32_t today = d0 + 6;
  CHECK_EQ(log.today().day, today);
  CHECK_EQ(log.streak(today), 2u);
  CHECK_EQ(log.bestStreak(today), 3u);
  CHECK_EQ(log.daysMet(), 5u);
  CHECK_EQ(log.totalSteps(), 63499u);
  log.add(10000, at(today, 18));
  CHECK_EQ(log.streak(today), 3u);
  CHECK_EQ(log.daysMet(), 6u);
  log.add(1, at(today, 19));
  CHECK_EQ(log.bestStreak(today), 3u);
  // A day with no row at all ends the streak too.
  log.settle(at(today + 2, 8), 10000);
  CHECK_EQ(log.streak(today + 2), 0u);
  CHECK_EQ(log.bestStreak(today + 2), 3u);
  // The week shows the days it has; the one with no row is empty.
  CHECK_EQ(log.onDay(d0 + 3).steps, 9999u);
  CHECK(!log.onDay(d0 + 3).met());
  CHECK_EQ(log.onDay(d0 + 7).day, -1);
}

TEST(two_months_with_no_wifi_drop_the_oldest_day) {
  auto log = std::make_unique<StepLog>();
  const int32_t d0 = dayOf(2026, 11, 1);
  for (int32_t i = 0; i < static_cast<int32_t>(StepLog::kPendingMax) + 1; i++) day(*log, d0 + i, 100 + i);
  CHECK_EQ(log->pendingCount(), StepLog::kPendingMax);
  CHECK_EQ(log->pending(0).day, d0 + 1);
  CHECK_EQ(log->pending(StepLog::kPendingMax - 1).day, d0 + static_cast<int32_t>(StepLog::kPendingMax));
}

TEST(the_log_and_today_survive_a_power_cycle) {
  auto log = std::make_unique<StepLog>();
  const int32_t d0 = dayOf(2026, 11, 1);
  day(*log, d0, 10400);
  day(*log, d0 + 1, 3000, 8000);
  log->settle(at(d0 + 2, 7), 8000);
  log->add(250, at(d0 + 2, 7, 30));
  log->add(9, kNoClock);

  uint8_t logBlob[StepLog::kMaxLogBlobBytes], todayBlob[StepLog::kTodayBlobBytes];
  size_t logLen = log->serializeLog(logBlob, sizeof(logBlob));
  size_t todayLen = log->serializeToday(todayBlob, sizeof(todayBlob));
  CHECK(logLen > 0);
  CHECK_EQ(todayLen, StepLog::kTodayBlobBytes);

  auto back = std::make_unique<StepLog>();
  CHECK(back->deserializeLog(logBlob, logLen));
  CHECK(back->deserializeToday(todayBlob, todayLen));
  CHECK_EQ(back->pendingCount(), 2u);
  CHECK_EQ(back->pending(1).goal, 8000u);
  CHECK_EQ(back->today().day, d0 + 2);
  CHECK_EQ(back->today().steps, 250u);
  CHECK_EQ(back->today().hours[7], 250);
  CHECK_EQ(back->undated(), 9u);
  CHECK_EQ(back->totalSteps(), log->totalSteps());
  CHECK_EQ(back->daysMet(), 1u);
  CHECK_EQ(back->bestStreak(d0 + 2), 1u);
  CHECK_EQ(back->onDay(d0 + 1).steps, 3000u);

  // A bad byte or a short blob reads as nothing, never as garbage.
  logBlob[10] ^= 1;
  CHECK(!back->deserializeLog(logBlob, logLen));
  CHECK_EQ(back->pendingCount(), 0u);
  CHECK_EQ(back->totalSteps(), 250u + 9u);  // today's row is apart
  CHECK(!back->deserializeToday(todayBlob, todayLen - 1));
  CHECK_EQ(back->today().day, -1);
  CHECK_EQ(back->undated(), 0u);
}

TEST(a_saved_today_the_log_already_closed_is_dropped_but_its_undated_steps_stay) {
  // Power lost at midnight between the log save and today's: the old today is in the log already.
  auto log = std::make_unique<StepLog>();
  const int32_t d0 = dayOf(2026, 11, 1);
  log->settle(at(d0, 22), 10000);
  log->add(4000, at(d0, 22));
  log->add(6, kNoClock);
  uint8_t oldToday[StepLog::kTodayBlobBytes];
  log->serializeToday(oldToday, sizeof(oldToday));
  log->settle(at(d0 + 1, 0, 1), 10000);
  uint8_t logBlob[StepLog::kMaxLogBlobBytes];
  size_t logLen = log->serializeLog(logBlob, sizeof(logBlob));

  auto back = std::make_unique<StepLog>();
  CHECK(back->deserializeLog(logBlob, logLen));
  CHECK(back->deserializeToday(oldToday, sizeof(oldToday)));
  CHECK_EQ(back->today().day, -1);
  CHECK_EQ(back->undated(), 6u);
  CHECK_EQ(back->pendingCount(), 1u);
  CHECK_EQ(back->totalSteps(), 4006u);
}

TEST(days_print_and_parse_as_the_backend_writes_them) {
  char text[kDayTextLen];
  formatDay(dayOf(2026, 11, 3), text);
  CHECK_EQ(std::string(text), std::string("2026-11-03"));
  formatDay(dayOf(2028, 2, 29), text);
  CHECK_EQ(std::string(text), std::string("2028-02-29"));
  int32_t d = 0;
  CHECK(parseDay("2026-11-03", d));
  CHECK_EQ(d, dayOf(2026, 11, 3));
  CHECK(parseDay("2028-02-29", d));
  for (const char* bad : {"2026-02-30", "2026-13-01", "2026-1-03", "2026-11-3", "abcd-ef-gh", "1969-12-31",
                          "2026/11/03", "", "2026-11-030"})
    CHECK(!parseDay(bad, d));
  CHECK(!parseDay(nullptr, d));
}

TEST(the_cats_mood_bar_climbs_with_his_steps_from_four_to_sixteen) {
  const uint32_t goal = 10000;
  auto h = [](int hour, int minute = 0) { return hour * 3600 + minute * 60; };
  auto blocks = [&](int32_t at, uint32_t steps, uint8_t care = 0) { return catFeelingFor(at, steps, goal, false, care).blocks; };
  // He wakes at 4, and each twelfth of the goal is a block.
  CHECK_EQ(blocks(h(9), 0), 4);
  CHECK_EQ(blocks(h(9), 833), 4);
  CHECK_EQ(blocks(h(9), 834), 5);
  CHECK_EQ(blocks(h(11), 4166), 8);
  CHECK_EQ(blocks(h(11), 4167), 9);
  CHECK_EQ(blocks(h(15), 7500), 13);
  CHECK_EQ(blocks(h(15), 9999), 15);
  CHECK_EQ(blocks(h(15), 10000), 16);
  CHECK_EQ(blocks(h(15), 12000), 16);
  CHECK_EQ(blocks(h(8, 59), 9000), 0);  // asleep: an empty bar
  CHECK_EQ(blocks(h(23), 9000), 0);
  CHECK_EQ(blocks(h(23), 10000), 16);  // fed, whatever the hour
  CHECK_EQ(blocks(h(3), 12000), 16);
  CHECK_EQ(blocks(-1, 0), 4);  // no clock: no telling the hour, so awake and not behind
  CHECK_EQ(blocks(-1, 5000), 10);
  CHECK_EQ(catFeelingFor(h(12), 0, 0).blocks, 4);  // no goal
  // Whole steps: the share rounds down, as in the app.
  CHECK_EQ(catFeelingFor(h(10), 83, 1001).blocks, 4);
  CHECK_EQ(catFeelingFor(h(10), 84, 1001).blocks, 5);
}

TEST(the_cats_mood_is_his_bars_height_in_quarters) {
  const uint32_t goal = 10000;
  const int32_t ten = 10 * 3600;
  CHECK(catMoodOf(0) == Mood::Sad);
  CHECK(catMoodOf(4) == Mood::Sad);
  CHECK(catMoodOf(5) == Mood::Restless);
  CHECK(catMoodOf(8) == Mood::Restless);
  CHECK(catMoodOf(9) == Mood::Content);
  CHECK(catMoodOf(12) == Mood::Content);
  CHECK(catMoodOf(13) == Mood::Happy);
  CHECK(catMoodOf(16) == Mood::Happy);
  CHECK(catMoodFor(ten, 0, goal) == Mood::Sad);  // every morning, until he has walked a little
  CHECK(catMoodFor(ten, 834, goal) == Mood::Restless);
  CHECK(catMoodFor(ten, 4167, goal) == Mood::Content);
  CHECK(catMoodFor(ten, 7500, goal) == Mood::Happy);
  CHECK(catMoodFor(8 * 3600, 0, goal) == Mood::Sleeping);
  CHECK(catMoodFor(23 * 3600, 10000, goal) == Mood::Happy);
  CHECK(catMoodFor(11 * 3600, 47, 8000) == Mood::Sad);  // Waymond on 11 Nov 2026
}

TEST(from_noon_a_cat_under_half_of_pace_is_behind_and_his_steps_count_for_nothing) {
  const uint32_t goal = 10000;
  auto h = [](int hour, int minute = 0) { return hour * 3600 + minute * 60; };
  auto feel = [&](int32_t at, uint32_t steps, uint8_t care = 0) { return catFeelingFor(at, steps, goal, false, care); };
  // At noon the pace is a quarter of the goal, so half of it is an eighth.
  CHECK(!feel(h(11, 59), 0).behind);  // the morning's grace
  CHECK_EQ(feel(h(11, 59), 0).blocks, 4);
  CHECK(feel(h(12), 0).behind);
  CHECK_EQ(feel(h(12), 0).blocks, 0);
  CHECK(feel(h(12), 0).mood == Mood::Sad);  // awake with an empty bar: sad, not asleep
  CHECK(feel(h(12), 1249).behind);
  CHECK(!feel(h(12), 1250).behind);
  CHECK_EQ(feel(h(12), 1250).blocks, 5);
  CHECK(feel(h(15), 2499).behind);  // pace 5,000
  CHECK(!feel(h(15), 2500).behind);
  CHECK(feel(h(21), 4999).behind);  // the pace stops at the goal at 9 pm
  CHECK(feel(h(22, 30), 4999).behind);
  CHECK(!feel(h(22, 30), 5000).behind);
  CHECK(!feel(h(23), 0).behind);  // asleep
  CHECK(!feel(-1, 0).behind);     // no clock
  CHECK(!catFeelingFor(h(12), 0, 0).behind);
  // What he was given today still shows.
  CHECK_EQ(feel(h(15), 0, careBit(CatCare::Feed) | careBit(CatCare::Clean)).blocks, 2);
  CHECK_EQ(catFeelingFor(h(15), 0, 10000, false, 0xF, 2).blocks, 4);  // and the games' hearts
  CHECK(catFeelingFor(h(15), 0, 10000, false, 0xF, 2).mood == Mood::Sad);  // four at most: behind is always sad
}

// The day's first FEED and CLEAN add a block each; FETCH and PLAY add the hearts their toys gave
// (toys.h), and their care bits alone add nothing (Bryan, 26 November 2026).
TEST(the_days_first_feed_and_clean_and_the_games_hearts_add_blocks) {
  const uint32_t goal = 10000;
  const int32_t ten = 10 * 3600;
  auto blocks = [&](uint32_t steps, uint8_t care, uint8_t hearts = 0, int32_t at = 10 * 3600) {
    return catFeelingFor(at, steps, goal, false, care, hearts).blocks;
  };
  CHECK_EQ(blocks(0, careBit(CatCare::Fetch)), 4);
  CHECK_EQ(blocks(0, careBit(CatCare::Play)), 4);
  CHECK_EQ(blocks(0, careBit(CatCare::Feed)), 5);
  CHECK_EQ(blocks(0, careBit(CatCare::Clean)), 5);
  CHECK_EQ(blocks(0, 0xF), 6);
  CHECK_EQ(blocks(0, 0xFF), 6);  // only FEED and CLEAN count
  CHECK_EQ(blocks(0, 0, 1), 5);
  CHECK_EQ(blocks(0, 0, 6), 10);  // both games' 3
  CHECK_EQ(blocks(0, 0xF, 6), 12);
  CHECK(catFeelingFor(ten, 0, goal, false, 0xF, 6).mood == Mood::Content);
  CHECK(catFeelingFor(ten, 0, goal, false, 0xF).mood == Mood::Restless);
  CHECK_EQ(blocks(6666, 0xF, 3), 16);  // 11 from his steps, 2 and 3
  CHECK_EQ(blocks(6666, 0xF, 2), 15);
  CHECK(catFeelingFor(ten, 6666, goal, false, 0xF, 3).mood == Mood::Happy);
  CHECK_EQ(blocks(10000, 0xF, 6), 16);  // never past full
  CHECK_EQ(blocks(0, 0xF, 6, 23 * 3600), 0);  // asleep whatever happened
}

TEST(on_the_day_he_is_paired_the_cat_starts_content_whatever_the_hour) {
  const uint32_t goal = 10000;
  auto h = [](int hour, int minute = 0) { return hour * 3600 + minute * 60; };
  CHECK(catMoodFor(h(22), 0, goal, true) == Mood::Content);  // hatched at 10 pm: not sad
  CHECK_EQ(catFeelingFor(h(22), 0, goal, true).blocks, 9);
  CHECK(catMoodFor(h(23, 30), 0, goal, true) == Mood::Content);  // nor asleep
  CHECK(catMoodFor(h(7), 0, goal, true) == Mood::Content);
  CHECK(!catFeelingFor(h(15), 0, goal, true).behind);  // nor behind
  CHECK_EQ(catFeelingFor(h(15), 5000, goal, true).blocks, 10);  // his steps count once they pass it
  CHECK_EQ(catFeelingFor(h(15), 0, goal, true, careBit(CatCare::Feed)).blocks, 10);
  CHECK(catMoodFor(h(23, 30), 10000, goal, true) == Mood::Happy);  // fed once the goal is met
  CHECK(catMoodFor(-1, 0, goal, true) == Mood::Content);
  CHECK(catMoodFor(h(22), 0, goal) == Mood::Sad);  // any other day
}

// Streaks (Bryan, 10 December 2026): a day keeps the streak at its goal or with his mood bar full.
TEST(a_full_bar_keeps_the_streak_like_the_goal_and_stays) {
  StepLog log;
  const int32_t d0 = dayOf(2026, 12, 1);
  day(log, d0, 10000);
  log.settle(at(d0 + 1, 12), 10000);
  log.add(7000, at(d0 + 1, 12));
  CHECK_EQ(log.streak(d0 + 1), 1u);  // yesterday's
  CHECK(log.markFull());
  CHECK(!log.markFull());  // once
  CHECK(log.today().kept() && !log.today().met());
  CHECK_EQ(log.streak(d0 + 1), 2u);
  log.settle(at(d0 + 2, 0, 1), 10000);
  CHECK(!log.today().full);  // a new day starts empty
  CHECK(log.pending(1).full);
  CHECK_EQ(log.streak(d0 + 2), 2u);
  CHECK_EQ(log.daysMet(), 1u);  // days fed are still the goal's
  day(log, d0 + 2, 500);
  CHECK_EQ(log.streak(d0 + 3), 0u);
  CHECK_EQ(log.bestStreak(d0 + 3), 2u);
}

TEST(the_rule_counts_the_bar_from_what_the_day_earned) {
  const uint8_t feedClean = careBit(CatCare::Feed) | careBit(CatCare::Clean);
  CHECK(catKeepsStreak(12000, 12000, 0, 0));
  CHECK(!catKeepsStreak(11999, 12000, 0, 0));
  // 4 + 8 twelfths + FEED, CLEAN and a treasure in each game.
  CHECK(catKeepsStreak(8000, 12000, feedClean, 2));
  CHECK(!catKeepsStreak(7999, 12000, feedClean, 2));
  // Gold toys: 3 a game, so a third of the goal.
  CHECK(catKeepsStreak(4000, 12000, feedClean, 6));
  CHECK(!catKeepsStreak(3999, 12000, feedClean, 6));
  CHECK(!catKeepsStreak(3999, 12000, feedClean, 200));  // no more than 6 hearts count
  CHECK(!catKeepsStreak(0, 12000, feedClean, 6));
  // FETCH and PLAY's own marks add nothing: their hearts do.
  CHECK(!catKeepsStreak(8000, 12000, feedClean | careBit(CatCare::Fetch) | careBit(CatCare::Play), 0));
  CHECK(!catKeepsStreak(100, 0, feedClean, 6));
  // The bar he shows on his first day starts higher; the streak doesn't.
  CHECK_EQ(catFeelingFor(10 * 3600, 0, 12000, true, feedClean, 6).blocks, 16);
  CHECK(!catKeepsStreak(0, 12000, feedClean, 6));
}

TEST(the_backends_longer_streak_is_taken_up_to_yesterday) {
  StepLog log;
  const int32_t d0 = dayOf(2026, 12, 1);
  day(log, d0, 10000);
  log.settle(at(d0 + 1, 9), 10000);
  CHECK_EQ(log.streak(d0 + 1), 1u);
  CHECK(!log.adoptStreak(d0, 1));         // no longer than the egg's
  CHECK(!log.adoptStreak(d0 + 1, 9));     // never today
  CHECK(!log.adoptStreak(d0 - 1, 9));     // nor a day before yesterday
  CHECK(log.adoptStreak(d0, 12));
  CHECK_EQ(log.streak(d0 + 1), 12u);
  CHECK_EQ(log.bestStreak(d0 + 1), 12u);
  // An egg flashed afresh has no days at all: it takes it too, and today builds on it.
  StepLog fresh;
  fresh.settle(at(d0 + 1, 9), 10000);
  CHECK(fresh.adoptStreak(d0, 5));
  fresh.add(10000, at(d0 + 1, 10));
  CHECK_EQ(fresh.streak(d0 + 1), 6u);
  fresh.settle(at(d0 + 2, 0, 1), 10000);
  CHECK_EQ(fresh.streak(d0 + 2), 6u);
  CHECK_EQ(fresh.pendingCount(), 1u);  // only the day it counted goes up
}

TEST(full_survives_a_power_cycle_and_the_last_format_still_loads) {
  auto log = std::make_unique<StepLog>();
  const int32_t d0 = dayOf(2026, 12, 1);
  log->settle(at(d0, 12), 10000);
  log->add(8000, at(d0, 12));
  log->markFull();
  log->settle(at(d0 + 1, 0, 1), 10000);
  log->add(6000, at(d0 + 1, 9));
  log->markFull();
  uint8_t logBlob[StepLog::kMaxLogBlobBytes], todayBlob[StepLog::kTodayBlobBytes];
  size_t logLen = log->serializeLog(logBlob, sizeof(logBlob));
  size_t todayLen = log->serializeToday(todayBlob, sizeof(todayBlob));
  auto back = std::make_unique<StepLog>();
  CHECK(back->deserializeLog(logBlob, logLen));
  CHECK(back->deserializeToday(todayBlob, todayLen));
  CHECK(back->pending(0).full);
  CHECK(back->today().full);
  CHECK_EQ(back->streak(d0 + 1), 2u);

  // Firmware before streaks wrote version 1: the same, a byte less a day. It loads, nothing full.
  auto v1 = [](const uint8_t* in, size_t len, size_t head, size_t rows, uint8_t* out) {
    size_t n = 0;
    for (size_t i = 0; i < len - 4; i++) {
      const bool fullByte = i >= head && i < head + rows * StepLog::kRowBytes && (i - head) % StepLog::kRowBytes == StepLog::kRowBytes - 1;
      if (!fullByte) out[n++] = in[i];
    }
    out[3] = 1;
    const uint32_t crc = crc32(out, n);
    for (int i = 0; i < 4; i++) out[n++] = static_cast<uint8_t>(crc >> (8 * i));
    return n;
  };
  uint8_t oldLog[StepLog::kMaxLogBlobBytes], oldToday[StepLog::kTodayBlobBytes];
  size_t oldLogLen = v1(logBlob, logLen, 6, back->pendingCount(), oldLog);
  size_t oldTodayLen = v1(todayBlob, todayLen, 4, 1, oldToday);
  CHECK_EQ(oldTodayLen, StepLog::kTodayBlobBytes - 1);
  auto old = std::make_unique<StepLog>();
  CHECK(old->deserializeLog(oldLog, oldLogLen));
  CHECK(old->deserializeToday(oldToday, oldTodayLen));
  CHECK_EQ(old->pendingCount(), 1u);
  CHECK_EQ(old->pending(0).steps, 8000u);
  CHECK(!old->pending(0).full);
  CHECK_EQ(old->today().steps, 6000u);
  CHECK(!old->today().full);
}
