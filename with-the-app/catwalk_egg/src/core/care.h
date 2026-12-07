// care.h
// The care features (docs/v1-sync-contract.md, section 9) as the egg keeps them: the reminder
// groups the owner can change on the egg as well as in the app (a dog's walks, food, a cat's litter
// box), when each was last changed on the egg, the cat's step goal's change, and the FEED and CLEAN
// LITTER check-offs waiting to go up.
//
// Whichever change is later wins: a group changed on the egg goes up whole at the next sync, with
// when the owner changed it, and what comes back in the config is the winner, the egg's or the
// app's. A group the egg hasn't changed simply takes the config's. Check-offs go up once each and
// leave the egg on a 200; the backend's reply also says the latest of each kind from either side.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

// The reminder groups. Walks are a dog's and the litter box a cat's; food is both pets'.
enum class Remind : uint8_t { Walk, Food, Litter };
constexpr int kRemindGroups = 3;
const char* remindName(Remind r);  // the contract's group names: "walk", "food", "litter"

// What FEED and CLEAN LITTER check off.
enum class CareKind : uint8_t { Food, Litter };
constexpr int kCareKinds = 2;
const char* careKindName(CareKind k);  // "food", "litter"

constexpr uint16_t kMinutesPerDay = 24 * 60;
// "HH:MM" from 00:00 to 23:59 as minutes since midnight.
bool parseHhMm(const char* text, uint16_t& minutes);
constexpr size_t kHhMmLen = 6;
void formatHhMm(uint16_t minutes, char out[kHhMmLen]);

// A group's switch and its local times of day, as minutes since midnight in order, each once.
struct ReminderTimes {
  static constexpr int kMax = 12;            // the backend's limit too
  static constexpr uint16_t kStepMin = 30;   // one tap of - or + on the egg
  static constexpr uint16_t kAddGapMin = 60; // ADD A TIME puts the new one this long after the last

  bool on = false;
  uint8_t count = 0;
  uint16_t at[kMax] = {};

  // Takes a list in any order; a repeat counts once. False, leaving it as it was, when a time is
  // past 23:59 or there are more than kMax different ones.
  bool assign(const uint16_t* minutes, size_t n);
  int find(uint16_t minutes) const;  // its index, or -1
  // Moves time i by 30 minutes (dir +1 or -1) round the clock, past any time already taken, and
  // returns where it is in the list now; -1 for no such time.
  int step(int i, int dir);
  // A new time an hour after the last one (`first` in an empty list), the next free half hour if
  // that is taken. Its index, or -1 when the list is full.
  int add(uint16_t first);
  void remove(int i);
  bool operator==(const ReminderTimes& o) const;
  bool operator!=(const ReminderTimes& o) const { return !(*this == o); }
};

// A FEED or CLEAN LITTER on the egg, waiting to go up.
struct CheckOff {
  CareKind kind;
  bool undated;  // made with the clock unset: `at` is on the wrong timeline until a sync sets it
  uint32_t at;   // UTC epoch
};

class CareState {
 public:
  static constexpr size_t kMaxOutbox = 20;  // the newest stay when more pile up
  static constexpr size_t kBlobBytes = 4 + kRemindGroups * 31 + 5 + kCareKinds * 4 + 1 + kMaxOutbox * 6;

  // The backend's defaults (supabase/migrations): walks on at 11:00, 19:00 and 22:00, food off with
  // 8:00 and 18:00, litter off with 20:00. A new egg shows these until its first sync.
  CareState();

  const ReminderTimes& group(Remind r) const { return groups_[static_cast<int>(r)]; }
  // For the egg's own changes: change the group, then call changed().
  ReminderTimes& edit(Remind r) { return groups_[static_cast<int>(r)]; }
  // The owner changed the group on the egg at `epoch` (0 when the clock isn't set: then it counts
  // as made when the backend gets it).
  void changed(Remind r, uint32_t epoch);
  void goalChanged(uint32_t epoch);
  bool isChanged(Remind r) const { return changed_[static_cast<int>(r)]; }
  uint32_t changedAt(Remind r) const { return changedAt_[static_cast<int>(r)]; }
  bool isGoalChanged() const { return goalChanged_; }
  uint32_t goalChangedAt() const { return goalChangedAt_; }
  // A sync took the group (or the goal): it is the backend's to send back from now on.
  void taken(Remind r) { changed_[static_cast<int>(r)] = false; }
  void goalTaken() { goalChanged_ = false; }
  // The config's group, for one the egg hasn't changed (or that a sync just took). True if it differs.
  bool apply(Remind r, const ReminderTimes& t);

  // FEED or CLEAN LITTER now. `valid`: the clock has the real time.
  void checkOff(CareKind k, uint32_t epoch, bool valid);
  size_t outboxSize() const { return outboxCount_; }
  const CheckOff& outbox(size_t i) const { return outbox_[i]; }
  // Takes out the first n (the oldest), or the first one equal to c, which a 200 took.
  void dropOutbox(size_t n);
  bool remove(const CheckOff& c);
  // The real time came, `delta` seconds from the clock's: undated check-offs move onto it. How many moved.
  size_t rebase(int64_t delta);
  bool hasUndated() const;
  // The latest check-off of each kind, the egg's own or the app's (the reply's "care"); 0 = none known.
  uint32_t lastCare(CareKind k) const { return lastCare_[static_cast<int>(k)]; }
  // From the reply: true if it is later than what the egg knew.
  bool heardCare(CareKind k, uint32_t epoch);

  // Something for the backend: a group or the goal changed on the egg, or check-offs to send. A
  // dog sends no litter group and no goal, a cat no walk group.
  bool pending(bool cat) const;

  size_t serialize(uint8_t* out, size_t cap) const;  // kBlobBytes, or 0 when cap is short
  bool deserialize(const uint8_t* in, size_t len);   // false leaves it as it was

 private:
  ReminderTimes groups_[kRemindGroups];
  bool changed_[kRemindGroups] = {};
  uint32_t changedAt_[kRemindGroups] = {};
  bool goalChanged_ = false;
  uint32_t goalChangedAt_ = 0;
  uint32_t lastCare_[kCareKinds] = {};
  CheckOff outbox_[kMaxOutbox] = {};
  size_t outboxCount_ = 0;
};

}  // namespace luna
