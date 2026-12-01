#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>

#include "../arduino/08_LVGL_Clock/src/personal/level_model.h"
#include "../arduino/08_LVGL_Clock/src/personal/switcher_recency.h"

int main() {
  using level_app::reading;
  const auto flat = reading(0, 0, 1, 0);
  assert(flat.valid && flat.horizontal == 0 && flat.vertical == 0);
  const auto slope = reading(0.5f, 0, 0.8660254f, 0);
  assert(slope.valid && std::fabs(slope.horizontal - 30) < 0.01f);
  const auto rotated = reading(0.5f, 0, 0.8660254f, 1);
  assert(rotated.valid && rotated.horizontal == 0 && std::fabs(rotated.vertical + 30) < 0.01f);
  const auto upsideDown = reading(0, 0, -1, 2);
  assert(upsideDown.valid && upsideDown.horizontal == 0 && upsideDown.vertical == 0);
  assert(!reading(0, 0, 0, 0).valid);
  assert(!reading(1, 1, 1, 0).valid);

  constexpr std::array<uint32_t, 5> orders = {3, 0, 4, 1, 2};
  static_assert(switcher_recency::oldestExcess(orders, 3, 2) == 3);
  static_assert(switcher_recency::oldestExcess(orders, 3, 3) == 4);
  static_assert(switcher_recency::oldestExcess(orders, 4, 2) == orders.size());
  static_assert(switcher_recency::oldestExcess(orders, 1, orders.size()) == 3);
  static_assert(switcher_recency::limit(0) == 1);
  static_assert(switcher_recency::limit(2) == 2);
  static_assert(switcher_recency::limit(9) == 3);
}
