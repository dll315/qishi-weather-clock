const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const assert = require('node:assert/strict');
const test = require('node:test');

const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8');

test('XiaoZhi is reachable in the launcher, with physical keys and audio arbitration', () => {
  assert.ok(read('clock_app_menu.inc').includes('APP_MENU_XIAOZHI'));
  assert.ok(read('clock_power.inc').includes('xiaozhiTalkKey()'));
  assert.ok(read('clock_music.inc').includes('stopXiaozhiSession()'));
  assert.ok(read('clock_shengyu.inc').includes('xiaozhiAudioOwned()'));
});

test('the XiaoZhi settings form has a device route and omits saved tokens from replies', () => {
  assert.ok(read('web_page.h').includes('/xiaozhi-settings'));
  assert.ok(read('clock_web.inc').includes('/xiaozhi-settings'));
  const reply = read('clock_xiaozhi.inc').split('void sendXiaozhiSettings()')[1].split('void saveXiaozhiSettings()')[0];
  assert.ok(reply.includes('hasToken'));
  assert.equal(reply.includes('jsonEscape(xiaozhiConfig.token)'), false);
});

test('the XiaoZhi codec keeps its Opus symbols isolated from the music decoder', () => {
  const library = resolve(__dirname, '../arduino/libraries/ClockXiaozhiAudio/src/esp32s3/libesp_audio_codec.a');
  const archive = readFileSync(library);
  assert.equal(archive.toString('ascii', 0, 8), '!<arch>\n');
  assert.equal(archive.toString('ascii', 8, 24).trim(), '/');
  // The GNU archive index contains a big-endian symbol count, the corresponding
  // member offsets, then NUL-terminated names of the public definitions.
  const symbolIndexStart = 68;
  const indexSize = Number(archive.toString('ascii', 56, 66).trim());
  const count = archive.readUInt32BE(symbolIndexStart);
  const names = new Set(archive.toString('ascii', symbolIndexStart + 4 * (count + 1),
    symbolIndexStart + indexSize).split('\0'));
  for (const symbol of ['opus_decode', 'celt_decode_with_ec', 'silk_control_SNR']) {
    assert.ok(names.has(`clock_xiao_${symbol}`), `${symbol} has a XiaoZhi-private definition`);
    assert.ok(!names.has(symbol), `${symbol} cannot shadow the music decoder's definition`);
  }
  assert.ok(names.has('esp_opus_enc_process'));
  assert.ok(names.has('esp_opus_dec_decode'));
});
