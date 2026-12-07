// recordings.h
// Accelerometer samples for the motion tests, and the real recordings in data/.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vector>

struct Sample {
  float x, y, z;  // mg
};

// data/*.bin: a drive-log build's recording (motion_recorder.h): a 16-byte header, then x, y, z as
// int16 at 8192 to 1 g, little-endian.
inline std::vector<Sample> loadRecording(const char* path) {
  std::vector<Sample> out;
  FILE* f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "  cannot open %s (run the tests from test)\n", path);
    return out;
  }
  unsigned char header[16], s[6];
  if (fread(header, 1, sizeof(header), f) == sizeof(header) && memcmp(header, "LDRV", 4) == 0) {
    while (fread(s, 1, sizeof(s), f) == sizeof(s)) {
      auto mg = [&](int i) { return static_cast<int16_t>(s[i] | s[i + 1] << 8) * (1000.0f / 8192.0f); };
      out.push_back({mg(0), mg(2), mg(4)});
    }
  }
  fclose(f);
  return out;
}
