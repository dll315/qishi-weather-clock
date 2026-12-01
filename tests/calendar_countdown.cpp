#include "../arduino/08_LVGL_Clock/src/personal/calendar_model.h"

using birthday::Kind;
using birthday::daysUntil;

static_assert(daysUntil({Kind::Event, 2026, 12, 1}, {2026, 12, 1}) == 0);
static_assert(daysUntil({Kind::Event, 2026, 12, 1}, {2026, 12, 2}) == -1);
static_assert(daysUntil({Kind::Event, 2027, 1, 1}, {2026, 12, 31}) == 1);
static_assert(daysUntil({Kind::Solar, 0, 2, 29}, {2026, 2, 28}) == 731);
static_assert(daysUntil({Kind::Lunar, 0, 1, 1}, {2024, 2, 9}) == 1);
static_assert(daysUntil({Kind::Leap, 0, 6, 1}, {2025, 7, 24}) == 1);
static_assert(daysUntil({Kind::Lunar, 0, 1, 1}, {2050, 12, 31}) == -1);
