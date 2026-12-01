const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8')
  .replaceAll('\r\n', '\n');

test('an alarm takes display and audio priority and the power key dismisses it', () => {
  const alarm = read('clock_alarm.inc');
  const power = read('clock_power.inc');
  assert.ok(alarm.includes('alarmAlertVisible = true;\n  if (weatherPageVisible)'));
  assert.ok(read('clock_hardware.inc').includes('!appSwitcherVisible && !alarmAlertVisible'));
  assert.ok(read('clock_weather.inc').includes('!appSwitcherVisible && !alarmAlertVisible'));
  assert.ok(power.includes('if (shortPressed && alarmAlertVisible)'));
});

test('wake checks current-minute alarms and restarts the portal listener without formatting photos', () => {
  const power = read('clock_power.inc');
  const web = read('clock_web.inc');
  assert.ok(power.includes('lowPowerNextClockPollAt = nowMs;'));
  assert.ok(power.includes('anyAlarmEnabled() || sleepBirthdayWakeEnabled()'));
  assert.match(power, /if \(alarmIndex >= 0\) \{\s+exitLowPowerClockMode\(\);\s+showAlarmAlert/);
  assert.ok(power.includes('LittleFS.begin(false)'));
  assert.ok(power.includes('suspendClockNetwork()'));
  assert.ok(power.includes('resumeClockNetwork()'));
  assert.ok(web.includes('if (!webRoutesConfigured)'));
  assert.ok(web.includes('webServerStarted = false;'));
});

test('exiting video cannot release a different audio owner', () => {
  const music = read('clock_music.inc');
  const handler = music.split('void stopVideoAudioPlayback() {')[1].split('bool videoAudioPlaybackActive')[0];
  for (const owner of ['!musicGenerator', '!alarmToneActive', '!birthdayChimeActive', '!xiaozhiAudioOwned()'])
    assert.ok(handler.includes(owner), owner);
});

test('status exposes whether a weather key exists without serializing the key', () => {
  const web = read('clock_web.inc');
  const status = web.split('void handleStatus()')[1].split('bool parseClockMinute')[0];
  assert.ok(status.includes('weather_key_set'));
  assert.ok(!status.includes('jsonEscape(weatherApiKey)'));
  assert.ok(web.includes('WiFi.softAP(apSsid, nullptr,'));
  assert.ok(web.includes('request.requestAuthentication(DIGEST_AUTH'));
  assert.ok(web.includes('mode != DIGEST_AUTH || !username.equalsConstantTime("clock")'));
  assert.ok(web.includes('void handleImageUpload() {\n  if (!managementRequestAllowed(server)) return;'));
});

test('index-based calendar changes are validated against the loaded revision', () => {
  const calendar = read('clock_birthday.inc');
  assert.ok(calendar.includes('server.arg("revision") != String(birthdayBookRevision)'));
  assert.ok(calendar.includes('putUShort("birth_alarm"'));
});

test('quotes from a previous endpoint cannot be restored as the current daily cache', () => {
  const quote = read('clock_quote.inc');
  assert.ok(quote.includes('result.configFingerprint = quoteConfigFingerprint(request->config)'));
  assert.ok(quote.includes('savedQuote.configFingerprint == quoteConfigFingerprint(quoteConfig)'));
});
