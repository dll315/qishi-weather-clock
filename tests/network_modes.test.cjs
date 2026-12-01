const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const read = name => readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock', name), 'utf8');

test('STA and hotspot settings can be changed independently from the clock or browser', () => {
  const web = read('clock_web.inc');
  const panel = read('clock_control_panel.inc');
  assert.match(web, /preferences\.getBool\("wifi_on", true\)/);
  assert.match(web, /preferences\.getBool\("ap_on", [^\n]+\)/);
  assert.match(web, /WiFi\.enableSTA\(false\)/);
  assert.match(web, /WiFi\.enableAP\(false\)/);
  assert.match(panel, /toggleClockNetworkInterface\(false\)/);
  assert.match(panel, /toggleClockNetworkInterface\(true\)/);
  assert.match(web, /server\.on\("\/network-settings", HTTP_POST, handleNetworkSettings\)/);
  assert.match(read('web_page.h'), /fetch\('\/network-settings'/);
});

test('the open hotspot still limits the LAN management surface to Digest authentication', () => {
  const web = read('clock_web.inc');
  assert.match(web, /WiFi\.softAP\(apSsid, nullptr,/);
  assert.match(web, /WiFi\.softAPConfig\(address, address, HOTSPOT_MASK, leaseStart, address\)/);
  assert.match(web, /"AMOLED-Setup-%06llX"/);
  assert.match(web, /esp_wifi_ap_get_sta_list_with_ip/);
  assert.match(web, /request\.requestAuthentication\(DIGEST_AUTH/);
  assert.match(web, /if \(managementRequestAllowed\(request\)\) return next\(\)/);
});
