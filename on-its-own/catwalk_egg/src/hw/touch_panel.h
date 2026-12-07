// touch_panel.h
// The CST816T touch chip, read in the egg's orientation: it reports in Waveshare's, turned 180°
// from ours, so both axes flip (firmware/screen_test).
#pragma once

#include <Wire.h>

#include "../core/app.h"

class TouchPanel {
 public:
  // After Wire.begin(); shares the bus with the clock and motion chips.
  bool begin(TwoWire& wire);
  luna::Touch read();

 private:
  bool ok_ = false;
};
