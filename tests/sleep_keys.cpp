#include "../arduino/08_LVGL_Clock/src/personal/sleep_keys.h"

using sleep_keys::Action;
using sleep_keys::action;
using sleep_keys::Display;

static_assert(action(false, false, false) == Action::None);
static_assert(action(true, false, false) == Action::Wake);
static_assert(action(false, true, false) == Action::ShowClock);
static_assert(action(false, false, true) == Action::ShowWeather);
static_assert(action(true, true, true) == Action::Wake);
static_assert(action(false, true, true) == Action::ShowWeather);
static_assert(sleep_keys::clockDelay(Display::Clock, false, 32) == 1000);
static_assert(sleep_keys::clockDelay(Display::Off, true, 32) == 28000);
static_assert(sleep_keys::clockDelay(Display::Off, true, 59) == 1000);
static_assert(sleep_keys::clockDelay(Display::Off, false, 32) == 0);

static_assert(sleep_keys::nextAnalog(Display::Tech) == Display::Anime);
static_assert(sleep_keys::nextAnalog(Display::Anime) == Display::Minimal);
static_assert(sleep_keys::nextAnalog(Display::Minimal) == Display::Album);
static_assert(sleep_keys::nextAnalog(Display::Album) == Display::Off);
static_assert(sleep_keys::clockDelay(Display::Album, false, 35) == 25000);
static_assert(sleep_keys::clockDelay(Display::Tech, false, 32) == 1000);
