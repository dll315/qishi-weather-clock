const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8');

test('pointer reads handle the app switcher using corrected logical coordinates', () => {
  assert.ok(read('clock_hardware.inc').includes('trackSwitcherTouch(true, logicalX, logicalY)'));
  assert.ok(read('clock_hardware.inc').includes('trackSwitcherTouch(false, 0, 0)'));
});

test('closing an app uses its lifecycle and preserves other sessions', () => {
  const code = read('clock_switcher.inc');
  assert.ok(code.includes('forgetSwitcherApp'));
  assert.ok(code.includes('stopMusicPlayback()'));
  assert.ok(code.includes('stopXiaozhiSession()'));
  assert.ok(code.includes('hideWeatherWallpaperPage(false, false)'));
});

test('the switcher has a quick controls shortcut and guards direct video drawing', () => {
  assert.ok(read('clock_switcher.inc').includes('SwitcherAction::Controls'));
  assert.ok(read('clock_hardware.inc').includes('!appSwitcherVisible'));
  assert.ok(read('clock_weather.inc').includes('controlPanelVisible || controlPanelShowRequested || appSwitcherVisible'));
});

test('close and resume have separate non-overlapping controls on each row', () => {
  const code = read('clock_switcher.inc');
  assert.match(code, /card\.row = lv_obj_create\(switcherList\)/);
  assert.match(code, /lv_obj_clear_flag\(card\.row, LV_OBJ_FLAG_SCROLLABLE \| LV_OBJ_FLAG_CLICKABLE\)/);
  assert.match(code, /auto \*resume = lv_btn_create\(card\.row\)/);
  assert.match(code, /lv_obj_add_event_cb\(resume,/);
  assert.match(code, /TABLER_ICON_X, 32/);
});

test('wooden fish always uses its built-in art and sound', () => {
  const code = read('clock_gadgets.inc').split('constexpr uint32_t WOODEN_FISH_SAMPLE_RATE')[1];
  assert.ok(code);
  assert.match(code, /lv_draw_img\(ctx, &style, &area, &woodenFishClassicImage\)/);
  assert.match(code, /woodenFishStrike\[frame\]/);
  assert.doesNotMatch(code, /\/wooden-fish\/|woodenFishCard|mountMusicSd\(/);
});
