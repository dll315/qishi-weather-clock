#pragma once

namespace switcher_input {

enum class Gesture { None, Open, CloseCard };

constexpr int magnitude(int value) { return value < 0 ? -value : value; }

constexpr Gesture classify(bool open, bool onCard, int startY, int topEdge,
                           int dx, int dy) {
  if (!open && startY <= topEdge && dy >= 60 && dy * 2 >= magnitude(dx) * 3)
    return Gesture::Open;
  if (open && onCard && dx <= -62 && -dx * 2 >= magnitude(dy) * 3)
    return Gesture::CloseCard;
  return Gesture::None;
}

}  // namespace switcher_input
