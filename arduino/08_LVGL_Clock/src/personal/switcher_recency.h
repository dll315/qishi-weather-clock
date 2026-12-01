#pragma once

#include <array>
#include <cstdint>

namespace switcher_recency {

constexpr uint8_t maxApps = 3;

constexpr uint8_t limit(uint8_t value) {
  return value == 0 ? 1 : value > maxApps ? maxApps : value;
}

template <std::size_t Count>
constexpr std::size_t oldestExcess(const std::array<uint32_t, Count> &order,
                                   uint8_t capacity, std::size_t foreground) {
  std::size_t oldest = Count;
  std::size_t active = 0;
  for (std::size_t i = 0; i < Count; ++i) {
    if (!order[i]) continue;
    ++active;
    if (i != foreground && (oldest == Count || order[i] < order[oldest])) oldest = i;
  }
  return active > capacity ? oldest : Count;
}

}  // namespace switcher_recency
