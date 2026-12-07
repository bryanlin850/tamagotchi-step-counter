#include "motion_recorder.h"

#include <FFat.h>
#include <esp_heap_caps.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr size_t kRingBytes = 16384;          // about 87 s of samples
constexpr size_t kFlushAtBytes = 2048;        // or every kFlushEveryMs, whichever comes first
constexpr uint32_t kFlushEveryMs = 10000;
constexpr size_t kKeepFreeBytes = 256 * 1024;
constexpr uint32_t kSampleHz100 = 3125;
constexpr uint32_t kMaxSamples = MotionRecorder::kMaxSeconds * kSampleHz100 / 100;

class Lock {
 public:
  explicit Lock(SemaphoreHandle_t m) : m_(m) { xSemaphoreTake(m_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(m_); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  SemaphoreHandle_t m_;
};

void put16(uint8_t* p, uint32_t v) {
  p[0] = v & 0xFF;
  p[1] = (v >> 8) & 0xFF;
}
void put32(uint8_t* p, uint32_t v) {
  put16(p, v & 0xFFFF);
  put16(p + 2, v >> 16);
}

// The same CRC-32 as zlib's crc32() and Python's zlib.crc32(), bit by bit: fast enough for a few MB.
uint32_t crc32(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = crc & 1 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
  }
  return ~crc;
}

// A recording's number from its name ("d0042.bin" is 42), or 0 when it isn't one.
uint32_t numberOf(const char* name) {
  if (name[0] == '/') name++;
  unsigned long n = 0;
  char tail[8] = "";
  if (sscanf(name, "d%lu%7s", &n, tail) != 2 || strcmp(tail, ".bin") != 0) return 0;
  return static_cast<uint32_t>(n);
}

}  // namespace

bool MotionRecorder::begin() {
  lock_ = xSemaphoreCreateMutex();
  ring_ = static_cast<uint8_t*>(heap_caps_malloc(kRingBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!ring_) ring_ = static_cast<uint8_t*>(malloc(kRingBytes));
  ringBytes_ = kRingBytes;
  ready_ = lock_ && ring_ && FFat.begin(true);
  return ready_;
}

size_t MotionRecorder::freeBytes() { return ready_ ? FFat.freeBytes() : 0; }

bool MotionRecorder::hasRoom() { return FFat.freeBytes() > kKeepFreeBytes; }

void MotionRecorder::path(uint32_t number, char out[16]) {
  snprintf(out, 16, "/d%04lu.bin", static_cast<unsigned long>(number));
}

bool MotionRecorder::start(uint32_t number, uint32_t startUtc) {
  if (!ready_) return false;
  if (recording_) stop();
  char p[16];
  path(number, p);
  if (!hasRoom()) {
    Serial.printf("Drive %lu: NOT RECORDED, the FAT partition is full (forget drives to empty it)\n",
                  static_cast<unsigned long>(number));
    return false;
  }
  File f = FFat.open(p, FILE_WRITE);
  if (!f) return false;
  uint8_t h[kHeaderBytes];
  memcpy(h, "LDRV", 4);
  put16(h + 4, 1);
  put16(h + 6, kSampleHz100);
  put32(h + 8, startUtc);
  put32(h + 12, number);
  bool ok = f.write(h, sizeof(h)) == sizeof(h);
  f.close();
  if (!ok) return false;
  Lock l(lock_);
  head_ = used_ = 0;
  accepted_ = dropped_ = written_ = 0;
  full_ = false;
  number_ = number;
  lastFlushMs_ = millis();
  recording_ = true;
  Serial.printf("Drive %lu: recording to %s\n", static_cast<unsigned long>(number), p);
  return true;
}

void MotionRecorder::push(const uint8_t* bytes, size_t n) {
  if (!recording_) return;
  Lock l(lock_);
  if (!recording_ || full_) return;
  size_t room = ringBytes_ - used_;
  room -= room % kSampleBytes;
  size_t limit = (kMaxSamples - accepted_) * kSampleBytes;
  size_t take = n < room ? n : room;
  if (take > limit) take = limit;
  take -= take % kSampleBytes;
  for (size_t i = 0; i < take; i++) ring_[(head_ + used_ + i) % ringBytes_] = bytes[i];
  used_ += take;
  accepted_ += take / kSampleBytes;
  dropped_ += (n - take) / kSampleBytes;
  if (accepted_ >= kMaxSamples) full_ = true;
}

void MotionRecorder::flush() {
  if (!recording_) return;
  {
    Lock l(lock_);
    if (used_ == 0 || (used_ < kFlushAtBytes && millis() - lastFlushMs_ < kFlushEveryMs)) return;
  }
  lastFlushMs_ = millis();
  char p[16];
  path(number_, p);
  bool room = hasRoom();
  File f;
  if (room) f = FFat.open(p, FILE_APPEND);
  static uint8_t chunk[1024];
  for (;;) {
    size_t n;
    {
      Lock l(lock_);
      n = used_ < sizeof(chunk) ? used_ : sizeof(chunk);
      n -= n % kSampleBytes;
      for (size_t i = 0; i < n; i++) chunk[i] = ring_[(head_ + i) % ringBytes_];
      head_ = (head_ + n) % ringBytes_;
      used_ -= n;
      if (!f) {  // no file to write to: what waits is lost, and nothing more is taken
        used_ = 0;
        full_ = true;
      }
    }
    if (n == 0 || !f) break;
    size_t w = f.write(chunk, n);
    written_ += w / kSampleBytes;
    if (w != n) {
      Lock l(lock_);
      full_ = true;
      used_ = 0;
      break;
    }
  }
  if (f) f.close();
  if (!room && full_) Serial.printf("Drive %lu: recording STOPPED, the FAT partition is down to 256 KB\n",
                                    static_cast<unsigned long>(number_));
}

uint32_t MotionRecorder::stop() {
  if (!recording_) return written_;
  lastFlushMs_ = millis() - kFlushEveryMs;  // write out whatever waits
  flush();
  {
    Lock l(lock_);
    recording_ = false;
  }
  Serial.printf("Drive %lu: %lu samples recorded (%lu s)%s", static_cast<unsigned long>(number_),
                static_cast<unsigned long>(written_), static_cast<unsigned long>(written_ * 100 / kSampleHz100),
                full_ ? ", CUT SHORT (3 h, or the partition filled)" : "");
  if (dropped_) Serial.printf(", %lu LOST (the loop was away too long)", static_cast<unsigned long>(dropped_));
  Serial.println();
  return written_;
}

size_t MotionRecorder::fileBytes(uint32_t number) {
  if (!ready_) return 0;
  char p[16];
  path(number, p);
  if (!FFat.exists(p)) return 0;
  File f = FFat.open(p, FILE_READ);
  size_t n = f ? f.size() : 0;
  if (f) f.close();
  return n;
}

// Lines the fetch script reads (tools/drive-log/fetch_drives.py):
//   FILE d0001.bin 123456
//   <48 bytes a line, as 96 hex digits>
//   END d0001.bin 1a2b3c4d          (the CRC-32 of the file's bytes)
//   DUMP DONE 1
// A write the computer didn't take ends it with DUMP FAILED.
void MotionRecorder::dump(Print& out, uint32_t only) {
  if (!ready_ || recording_) {
    out.println(recording_ ? "DUMP FAILED a drive is going on: STOP it first" : "DUMP FAILED no FAT partition");
    return;
  }
  File root = FFat.open("/");
  uint32_t files = 0;
  static const char kHex[] = "0123456789abcdef";
  static uint8_t buf[48];
  char line[2 * sizeof(buf) + 2];
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    uint32_t number = numberOf(f.name());
    if (f.isDirectory() || number == 0 || (only && number != only)) {
      f.close();
      continue;
    }
    char name[16];
    snprintf(name, sizeof(name), "d%04lu.bin", static_cast<unsigned long>(number));
    out.printf("FILE %s %lu\n", name, static_cast<unsigned long>(f.size()));
    uint32_t crc = 0;
    bool ok = true;
    for (;;) {
      int n = f.read(buf, sizeof(buf));
      if (n <= 0) break;
      crc = crc32(crc, buf, n);
      for (int i = 0; i < n; i++) {
        line[2 * i] = kHex[buf[i] >> 4];
        line[2 * i + 1] = kHex[buf[i] & 0xF];
      }
      line[2 * n] = '\n';
      if (out.write(reinterpret_cast<const uint8_t*>(line), 2 * n + 1) != static_cast<size_t>(2 * n + 1)) {
        ok = false;
        break;
      }
    }
    f.close();
    if (!ok) {
      out.println("\nDUMP FAILED the computer stopped reading");
      root.close();
      return;
    }
    out.printf("END %s %08lx\n", name, static_cast<unsigned long>(crc));
    files++;
  }
  root.close();
  out.printf("DUMP DONE %lu\n", static_cast<unsigned long>(files));
}

uint32_t MotionRecorder::eraseAll() {
  if (!ready_ || recording_) return 0;
  uint32_t n = 0;
  for (bool again = true; again;) {  // one at a time: never delete from a directory being listed
    again = false;
    char p[16] = "";
    File root = FFat.open("/");
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      uint32_t number = numberOf(f.name());
      bool mine = !f.isDirectory() && number != 0;
      f.close();
      if (mine) {
        path(number, p);
        break;
      }
    }
    root.close();
    if (p[0] && FFat.remove(p)) {
      n++;
      again = true;
    }
  }
  return n;
}
