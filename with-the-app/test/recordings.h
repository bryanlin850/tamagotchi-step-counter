// recordings.h
// Accelerometer samples for the motion tests.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vector>

struct Sample {
  float x, y, z;  // mg
};

