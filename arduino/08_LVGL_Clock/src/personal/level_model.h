#pragma once

#include <cmath>

namespace level_app {

constexpr float levelTolerance = 0.5f;

struct Reading {
  bool valid = false;
  float horizontal = 0;
  float vertical = 0;
};

inline Reading reading(float x, float y, float z, unsigned rotation) {
  const float magnitudeSquared = x * x + y * y + z * z;
  if (!(magnitudeSquared >= 0.64f && magnitudeSquared <= 1.44f)) return {};

  switch (rotation) {
    case 1: { const float oldX = x; x = y; y = -oldX; break; }
    case 2: x = -x; y = -y; break;
    case 3: { const float oldX = x; x = -y; y = oldX; break; }
  }
  constexpr float degrees = 57.2957795f;
  const float horizontal = std::atan2(x, std::sqrt(y * y + z * z)) * degrees;
  const float vertical = std::atan2(y, std::sqrt(x * x + z * z)) * degrees;
  return {true, horizontal, vertical};
}

}  // namespace level_app
