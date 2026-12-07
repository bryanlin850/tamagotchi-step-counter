// button.h
// Debounced press detector for BOOT and PWR. Hold BOOT one second to start or end a walk, so a
// long press fires while the button is still down (the beep tells you to let go), and a short
// press fires on release.
#pragma once

#include <stdint.h>

namespace luna {

class Button {
 public:
  enum class Event { None, Down, Short, Long };

  static constexpr uint32_t kDebounceMs = 30;
  static constexpr uint32_t kLongMs = 1000;

  // Feed the raw level (true = pressed) every loop. Returns at most one event per call.
  Event update(bool pressed, uint32_t nowMs);

  bool held() const { return stable_; }
  // How long the current press has lasted, while it is still working towards a long press: 0
  // when the button is up, once the long press has fired, and for an ignored press.
  uint32_t holdMs(uint32_t nowMs) const { return stable_ && !ignore_ && !longFired_ ? nowMs - downAtMs_ : 0; }
  // How long the current press has lasted, past its long press too: 0 when the button is up and
  // for an ignored press. (A cat's PWR: let go after a second to sync, hold on to switch off.)
  uint32_t downMs(uint32_t nowMs) const { return stable_ && !ignore_ ? nowMs - downAtMs_ : 0; }
  // The press that just ended had fired its long press. Valid until the next press.
  bool wasLong() const { return longFired_; }
  // The press that powered the board on (PWR) should not count as a press once it is released.
  // Treats the button as already held; if it was in fact released, the next update clears this.
  void ignoreCurrentPress() { ignore_ = stable_ = raw_ = true; }

 private:
  bool stable_ = false;
  bool raw_ = false;
  bool longFired_ = false;
  bool ignore_ = false;
  uint32_t rawSinceMs_ = 0;
  uint32_t downAtMs_ = 0;
};

}  // namespace luna
