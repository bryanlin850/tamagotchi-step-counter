#include "touch_panel.h"

#include <TouchDrvCST.hpp>

#include "../../config.h"
#include "i2c_bus.h"

namespace {

TouchDrvCST816 chip;

}  // namespace

bool TouchPanel::begin(TwoWire& wire) {
  chip.setPins(PIN_TP_RST, PIN_TP_INT);
  BusLock bus;
  ok_ = chip.begin(wire, CST816_SLAVE_ADDRESS, PIN_I2C_SDA, PIN_I2C_SCL);
  return ok_;
}

luna::Touch TouchPanel::read() {
  if (!ok_) return {};
  BusLock bus;
  const TouchPoints& pts = chip.getTouchPoints();
  if (!pts.hasPoints()) return {};
  const TouchPoint& p = pts.getPoint(0);
  int x = luna::kScreenW - 1 - p.x, y = luna::kScreenH - 1 - p.y;
  if (x < 0 || y < 0) return {};  // outside the glass
  return {true, static_cast<int16_t>(x), static_cast<int16_t>(y)};
}
