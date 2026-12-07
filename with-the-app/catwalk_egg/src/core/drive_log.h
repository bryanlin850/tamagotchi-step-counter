// drive_log.h
// A drive-log build's (DRIVE_LOG in config.h): the drives a cat egg's owner marked with the DRIVE
// key, kept in flash so they can be read out later over USB (the "drives" serial command, and
// tools/drive-log/fetch_drives.py on a computer). Each says when it started, how long it went on,
// the steps the egg counted while it did, and the steps the counter from before the beat check
// (PR #70) would have counted, which a drive should leave at or near zero. The accelerometer is
// recorded too, to the board's FAT partition (src/hw/motion_recorder), so a drive can be played
// back through the step detector on a computer; `samples` says how much of it there is.
//
// Bryan, 8 November 2026: the cat egg counted steps on drives; marking them shows how many.
//
// On a dog egg every walk goes into the log the same way, from the BOOT hold that starts it to the
// one that ends it, with its steps in both counts (a dog's walk has no beat check): recordings of
// walks with the egg on the leash, for the pace the walking dog keeps step with (10 November 2026).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace luna {

struct Drive {
  uint32_t number = 0;    // 1, 2, 3 ... for the egg's life (until the log is forgotten); names its recording
  uint32_t startUtc = 0;  // 0 when the clock didn't know the time
  uint32_t seconds = 0;   // how long it went on (so far, while it goes on)
  uint32_t steps = 0;     // counted into the day meanwhile
  uint32_t oldSteps = 0;  // what the counter without the beat check counted meanwhile
  uint32_t samples = 0;   // accelerometer samples recorded, at 31.25 Hz
};

class DriveLog {
 public:
  static constexpr size_t kMax = 40;  // then the oldest go
  static constexpr size_t kRowBytes = 24;
  static constexpr size_t kBlobBytes = 10 + kMax * kRowBytes;

  // A new drive, open until end(). Ends one still open first.
  Drive& start(uint32_t startUtc);
  bool open() const { return open_; }
  Drive& current() { return rows_[count_ - 1]; }  // the open one, or the last
  void end() { open_ = false; }

  size_t size() const { return count_; }
  const Drive& at(size_t i) const { return rows_[i]; }  // oldest first
  void clear();  // numbers carry on from where they were, so a recording is never overwritten

  size_t serialize(uint8_t* out, size_t cap) const;
  bool deserialize(const uint8_t* in, size_t len);

 private:
  Drive rows_[kMax];
  size_t count_ = 0;
  bool open_ = false;
  uint32_t nextNumber_ = 1;
};

}  // namespace luna
