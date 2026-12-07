#include "button.h"

namespace luna {

Button::Event Button::update(bool pressed, uint32_t nowMs) {
  if (pressed != raw_) {
    raw_ = pressed;
    rawSinceMs_ = nowMs;
  }
  if (raw_ != stable_ && nowMs - rawSinceMs_ >= kDebounceMs) {
    stable_ = raw_;
    if (stable_) {
      downAtMs_ = nowMs;
      longFired_ = false;
      if (!ignore_) return Event::Down;
    } else {
      bool wasIgnored = ignore_;
      ignore_ = false;
      if (!wasIgnored && !longFired_) return Event::Short;
    }
    return Event::None;
  }
  if (stable_ && !ignore_ && !longFired_ && nowMs - downAtMs_ >= kLongMs) {
    longFired_ = true;
    return Event::Long;
  }
  return Event::None;
}

}  // namespace luna
