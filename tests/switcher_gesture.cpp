#include "../arduino/08_LVGL_Clock/src/personal/switcher_gesture.h"

using switcher_input::classify;
using switcher_input::Gesture;

static_assert(classify(false, false, 23, 72, 15, 101) == Gesture::Open);
static_assert(classify(false, false, 73, 72, 15, 101) == Gesture::None);
static_assert(classify(false, false, 50, 72, 62, 61) == Gesture::None);
static_assert(classify(false, false, 30, 72, 0, 12) == Gesture::None);
static_assert(classify(true, true, 202, 72, -95, 14) == Gesture::CloseCard);
static_assert(classify(true, true, 202, 72, -95, 86) == Gesture::None);
static_assert(classify(true, false, 202, 72, -95, 14) == Gesture::None);
static_assert(classify(true, true, 202, 72, 107, 5) == Gesture::None);
