#pragma once

#include <cstdint>

namespace sleep_keys {

enum class Display : uint8_t { Off, Clock, Tech, Anime, Minimal, Album };
enum class Action : uint8_t { None, Wake, ShowClock, ShowWeather };

constexpr Action action(bool power, bool boot, bool key) {
  if (power) return Action::Wake;
  if (key) return Action::ShowWeather;
  return boot ? Action::ShowClock : Action::None;
}

constexpr bool isAnalog(Display display) {
  return display >= Display::Tech && display <= Display::Minimal;
}

constexpr Display nextAnalog(Display display) {
  return display == Display::Tech ? Display::Anime :
         display == Display::Anime ? Display::Minimal :
         display == Display::Minimal ? Display::Album : Display::Off;
}

constexpr uint32_t clockDelay(Display display, bool reminders, uint8_t second) {
  if (display == Display::Clock || isAnalog(display)) return 1000;
  return (reminders || display == Display::Album) ? (60U - second) * 1000U : 0;
}

} // namespace sleep_keys
