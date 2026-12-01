// BOOT and PWR press detection.
#include "../catwalk_egg/src/core/button.h"
#include "check.h"

using namespace luna;
using Ev = Button::Event;

namespace {

// Holds the level for `ms`, stepping 10 ms like the main loop, and returns the events seen.
std::string hold(Button& b, bool pressed, uint32_t& now, uint32_t ms) {
  std::string seen;
  for (uint32_t t = 0; t < ms; t += 10) {
    now += 10;
    switch (b.update(pressed, now)) {
      case Ev::Down: seen += "D"; break;
      case Ev::Short: seen += "S"; break;
      case Ev::Long: seen += "L"; break;
      case Ev::None: break;
    }
  }
  return seen;
}

}  // namespace

TEST(short_press_fires_on_release) {
  Button b;
  uint32_t now = 0;
  CHECK_EQ(hold(b, true, now, 200), std::string("D"));
  CHECK(b.held());
  CHECK_EQ(hold(b, false, now, 100), std::string("S"));
  CHECK(!b.held());
}

TEST(long_press_fires_at_one_second_while_held) {
  Button b;
  uint32_t now = 0;
  CHECK_EQ(hold(b, true, now, 1000), std::string("D"));  // not yet: debounce eats the first 30 ms
  CHECK_EQ(hold(b, true, now, 100), std::string("L"));
  CHECK_EQ(hold(b, true, now, 3000), std::string(""));  // only once
  CHECK_EQ(hold(b, false, now, 100), std::string(""));  // and no short press on release
}

TEST(bounces_shorter_than_the_debounce_are_ignored) {
  Button b;
  uint32_t now = 0;
  std::string seen;
  for (int i = 0; i < 10; i++) {
    seen += hold(b, true, now, 10);
    seen += hold(b, false, now, 10);
  }
  CHECK_EQ(seen, std::string(""));
  CHECK(!b.held());
}

TEST(the_power_on_press_is_ignored) {
  Button b;
  b.ignoreCurrentPress();
  uint32_t now = 0;
  CHECK_EQ(hold(b, true, now, 2500), std::string(""));  // no long press either
  CHECK_EQ(hold(b, false, now, 100), std::string(""));
  CHECK_EQ(hold(b, true, now, 100), std::string("D"));  // the next press is a real one
  CHECK_EQ(hold(b, false, now, 100), std::string("S"));
}

TEST(ignoring_a_press_that_already_ended_does_not_eat_the_next_one) {
  Button b;
  b.ignoreCurrentPress();
  uint32_t now = 0;
  CHECK_EQ(hold(b, false, now, 100), std::string(""));
  CHECK_EQ(hold(b, true, now, 100), std::string("D"));
  CHECK_EQ(hold(b, false, now, 100), std::string("S"));
}
