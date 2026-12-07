// motion_recorder.h
// A drive-log build's (DRIVE_LOG in config.h): the accelerometer during a marked drive, written to
// the board's FAT partition ("ffat", 9.9 MB) so the drive can be played back through the step
// detector on a computer. One file a drive, /dNNNN.bin, NNNN its number in the drive log
// (src/core/drive_log.h):
//
//   16-byte header: "LDRV", version (u16, 1), samples a second x 100 (u16, 3125), the drive's
//                   start (u32 UTC seconds, 0 = unknown), the drive's number (u32)
//   then each sample as the QMI8658's FIFO gives it: x, y, z as int16, 8192 to 1 g (+-4 g)
//
// All little-endian. 187.5 bytes a second, so a 3-hour drive is about 2 MB; a recording stops
// there, or when the partition is down to its last 256 KB, and the drive goes on without it.
//
// The IMU's drain (its own task, or the loop) hands samples over with push(); they wait in RAM
// until the loop calls flush(), which writes them out. The RAM holds 85 s of them, so a sync
// blocking the loop for 20 s loses none.
//
// Read out over USB with the "drives" and "dump" serial commands (lunagotchi.ino), which
// tools/drive-log/fetch_drives.py sends.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class MotionRecorder {
 public:
  static constexpr uint32_t kMaxSeconds = 3 * 3600;
  static constexpr uint32_t kHeaderBytes = 16;
  static constexpr uint32_t kSampleBytes = 6;

  // Mounts the partition, formatting it if it holds no FAT yet (a second or two, the first time).
  bool begin();
  bool ready() const { return ready_; }
  size_t freeBytes();

  // Starts /dNNNN.bin. False if it could not, and then nothing is recorded.
  bool start(uint32_t number, uint32_t startUtc);
  bool recording() const { return recording_; }
  // `bytes` of FIFO data, whole samples. From any task.
  void push(const uint8_t* bytes, size_t n);
  // Writes out what push() gave so far. From the loop.
  void flush();
  uint32_t samples() const { return accepted_; }  // since start(), written or about to be
  // Writes out the rest and closes the file. The samples in it.
  uint32_t stop();

  // For the serial commands, which the loop runs. Neither while a drive is being recorded.
  // Every recording, or only drive `only`'s: its name and size, its bytes as hex, and a CRC-32.
  void dump(Print& out, uint32_t only);
  size_t fileBytes(uint32_t number);  // 0 when there is no such file
  uint32_t eraseAll();               // the files deleted

 private:
  static void path(uint32_t number, char out[16]);
  bool hasRoom();

  SemaphoreHandle_t lock_ = nullptr;
  uint8_t* ring_ = nullptr;
  size_t ringBytes_ = 0;
  size_t head_ = 0, used_ = 0;  // bytes waiting, from ring_[head_]
  bool ready_ = false;
  volatile bool recording_ = false;
  bool full_ = false;  // stopped writing: the time limit, or the partition filled
  uint32_t number_ = 0;
  uint32_t accepted_ = 0;
  uint32_t dropped_ = 0;   // the RAM was full: the loop was away too long
  uint32_t written_ = 0;   // samples in the file
  uint32_t lastFlushMs_ = 0;
};
