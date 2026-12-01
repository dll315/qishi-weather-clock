const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');

const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8');

test('the birthday gift participates in the launcher, app switcher and sleep restoration', () => {
  assert.match(read('clock_app_menu.inc'), /APP_MENU_BIRTHDAY_GIFT[\s\S]*showBirthdayGiftPage\(\)/);
  assert.match(read('clock_switcher.inc'), /SwitcherApp::BirthdayGift: hideBirthdayGiftPage\(false\)/);
  assert.match(read('clock_power.inc'), /LowPowerRestoreApp::BirthdayGift: showBirthdayGiftPage\(\)/);
  assert.match(read('08_LVGL_Clock.ino'), /serviceBirthdayGift\(\);/);
});

test('launcher, wake restore and hardware navigation include the daily quote page', () => {
  const menu = read('clock_app_menu.inc');
  assert.match(menu, /APP_MENU_QUOTE/);
  assert.match(menu, /quotePageVisible[\s\S]{0,160}stepDailyQuote\(direction\)/);
  assert.match(read('clock_power.inc'), /LowPowerRestoreApp::Quote:\s*showQuotePage\(/);
});

test('the management page and device register the same custom settings routes', () => {
  const web = read('web_page.h');
  const server = read('clock_web.inc');
  for (const route of ['/birthday-records', '/quote-settings', '/quote-refresh']) {
    assert.ok(web.includes(route), `web UI uses ${route}`);
    assert.ok(server.includes(route), `firmware registers ${route}`);
  }
});

test('music synchronization uses accepted sample frames and same-name lyrics', () => {
  const music = read('clock_music.inc');
  assert.match(music, /AudioOutputI2S::ConsumeSample\(sample\)/);
  assert.ok(read('clock_shengyu.inc').includes('musicOutput->trackPositionMs()'));
  assert.match(music, /loadMusicLyrics\(musicTracks\[musicTrackIndex\]\)/);
});

test('the gift photos are directly drawable RGB565 with one alpha byte per pixel', () => {
  const assets = read('src/personal/birthday_gift_art.h');
  for (const name of ['Cake', 'Flowers']) {
    const pixels = assets.match(new RegExp('gift' + name + 'Pixels\\[\\] = \\{([\\s\\S]*?)\\n\\};'));
    const image = assets.match(new RegExp('gift' + name + 'Image = \\{\\s*\\.header = \\{\\.cf = LV_IMG_CF_TRUE_COLOR_ALPHA[^\\n]*\\.w = (\\d+), \\.h = (\\d+)'));
    assert.ok(pixels && image);
    assert.equal(pixels[1].match(/0x[0-9a-f]{2}/g).length, Number(image[1]) * Number(image[2]) * 3);
  }
});
