const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8');

test('calendar uses date details and scheduled reminders', () => {
  assert.ok(!read('clock_birthday.inc').includes('birthdayCandle'));
  assert.ok(read('clock_power.inc').includes('birthdayReminderDue(current)'));
});

test('desktop standby, sleep and PMIC shutdown are separate paths', () => {
  assert.ok(read('clock_power.inc').includes('enterDesktopStandby()'));
  assert.ok(read('clock_power.inc').includes('power.shutdown()'));
  assert.ok(read('clock_ui.inc').includes('power.setLongPressPowerOFF()'));
  assert.ok(read('clock_web.inc').includes('/desktop-settings'));
  assert.ok(read('web_page.h').includes('/desktop-settings'));
});

test('analog clock and low-battery policy are linked into the desktop', () => {
  assert.ok(read('clock_app_menu.inc').includes('showAnalogClock()'));
  assert.ok(read('clock_desktop.inc').includes('std::array<DialTheme, 3>'));
  assert.ok(read('clock_desktop.inc').includes('batteryLowSampleCount'));
});

test('sleep shortcuts select seconds or cycle weather and three analog themes', () => {
  const power = read('clock_power.inc');
  assert.match(power, /case sleep_keys::Action::ShowClock:\s*setSleepDisplay\(sleep_keys::Display::Clock\);/);
  assert.match(power, /case sleep_keys::Action::ShowWeather: \{[\s\S]*?nextAnalog\(sleepDisplay\)[\s\S]*?exitLowPowerClockMode\(true\);[\s\S]*?setSleepDisplay\(next\);/);
  assert.match(power, /if \(showWallpaperStandby\) \{[\s\S]*?showWeatherWallpaperPage\(false\);/);
  assert.match(power, /shortPressed && lowPowerWeatherStandby\) \{ leaveLowPowerWeatherStandby\(\);/);
  const display = read('clock_sleep_display.inc');
  assert.match(display, /%02d:%02d:%02d/);
  assert.match(display, /&lv_font_kameron_96/);
  assert.match(read('src/fonts/lv_font_kameron_96.c'), /\.bpp = 4,/);
});
