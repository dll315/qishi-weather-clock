const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const { chromium } = require(process.env.CLOCK_PLAYWRIGHT || 'playwright');

const html = readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock/web_page.h'), 'utf8')
  .match(/R"HTML\(([\s\S]*)\)HTML"/)[1];

async function main() {
  const browser = await chromium.launch({
    executablePath: process.env.CLOCK_EDGE || undefined,
  });
  try {
    const page = await browser.newPage({ viewport: { width: 430, height: 880 } });
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    const book = { chime: true, reminderMinute: 540, revision: 42, records: [] };
    const weather = { weather_host: 'original.example.test', weather_key_set: true,
      weather_location: '116.41,39.92', weather_auto_location: true };
    const quote = { url: 'https://v1.jinrishici.com/rensheng/lizhi', field: 'content', authorField: 'author', hasToken: false, busy: false,
      status: 0, text: '', author: '' };
    const xiaozhi = { url: '', version: 1, hasToken: false };
    const desktop = { standby: 0, theme: 0, sleepAfter: 10, brightness: 25, appLimit: 3,
      saver: true, percent: 63,
      millivolts: 3970, usb: true, charging: true, status: '正在充电' };
    await page.route('http://clock.local/**', async route => {
      const url = new URL(route.request().url());
      const params = new URLSearchParams(route.request().postData() || '');
      if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body: html });
      if (url.pathname === '/status') return route.fulfill({ json: { connected: true, ...weather } });
      if (url.pathname === '/music-upload') {
        assert.match(route.request().headers()['content-type'], /multipart\/form-data/);
        const match = route.request().postData().match(/filename="(song\.(?:mp3|lrc))"/);
        assert.ok(match);
        return route.fulfill({ status: 200, body: '/music/' + match[1] });
      }
      if (url.pathname === '/video-upload') {
        assert.match(route.request().headers()['content-type'], /multipart\/form-data/);
        const match = route.request().postData().match(/filename="(clip\.(?:mjpeg|wav))"/);
        assert.ok(match);
        return route.fulfill({ status: 200, body: '/video/' + match[1] });
      }
      if (url.pathname === '/wallpaper-upload') {
        assert.equal(url.searchParams.get('scene'), 'rain');
        assert.equal(url.searchParams.get('rotated'), '1');
        assert.match(route.request().headers()['content-type'], /multipart\/form-data/);
        assert.match(route.request().postData(), /filename="test\.jwp"/);
        return route.fulfill({ status: 200, body: '/wallpaper/rotated/rain/test.jwp' });
      }
      if (url.pathname === '/wifi-scan') {
        const busy = route.request().method() === 'POST';
        return route.fulfill({ json: { busy, failed: false, networks: busy ? [] : [
          {ssid: 'Test <AP>', rssi: -47, secured: true},
        ] } });
      }
      if (url.pathname === '/weather-settings') {
        weather.weather_host = params.get('host');
        return route.fulfill({ status: 200, body: '天气配置已保存，正在刷新' });
      }
      if (url.pathname === '/birthday-records') {
        const operation = params.get('operation');
        if (params.has('index') && Number(params.get('revision')) !== book.revision)
          return route.fulfill({ status: 409, body: '记录已被其他操作修改，请重新选择' });
        if (operation === 'sound') {
          book.chime = params.get('enabled') === '1';
          const [hour, minute] = params.get('time').split(':').map(Number);
          book.reminderMinute = hour * 60 + minute;
        }
        if (operation === 'delete') {
          book.records.splice(Number(params.get('index')), 1);
          ++book.revision;
        }
        if (operation === 'save') {
          const record = Object.fromEntries(params);
          for (const key of ['year', 'kind', 'month', 'day']) record[key] = Number(record[key] || 0);
          const index = params.has('index') ? Number(params.get('index')) : book.records.length;
          book.records[index] = record;
          ++book.revision;
        }
        return route.fulfill({ json: book });
      }
      if (url.pathname === '/quote-settings') {
        if (params.has('url')) {
          Object.assign(quote, { url: params.get('url'), field: params.get('field'),
            authorField: params.get('authorField'), hasToken: Boolean(params.get('token')),
            text: '测试语录', author: '作者', status: 200 });
        }
        return route.fulfill({ json: quote });
      }
      if (url.pathname === '/quote-refresh') {
        quote.text = '刷新后的语录';
        return route.fulfill({ json: quote });
      }
      if (url.pathname === '/xiaozhi-settings') {
        if (params.has('url')) {
          xiaozhi.url = params.get('url');
          xiaozhi.version = Number(params.get('version'));
          xiaozhi.hasToken = Boolean(params.get('token')) ||
            (xiaozhi.hasToken && !params.has('clearToken'));
        }
        return route.fulfill({ json: xiaozhi });
      }
      if (url.pathname === '/desktop-settings') {
        if (params.has('standby')) {
          for (const field of ['standby', 'theme', 'sleepAfter', 'brightness', 'appLimit'])
            desktop[field] = Number(params.get(field));
          desktop.saver = params.get('saver') === '1';
        }
        return route.fulfill({ json: desktop });
      }
      return route.fulfill({ status: 404 });
    });

    await page.goto('http://clock.local/');
    await page.getByText('Wi-Fi 与时区', {exact:true}).click();
    await page.getByRole('button',{name:'扫描附近 Wi-Fi'}).click();
    await page.getByText('已发现 1 个网络',{exact:true}).waitFor();
    await page.locator('#nearbyWifi').selectOption('Test <AP>');
    assert.equal(await page.locator('#ssid').inputValue(),'Test <AP>');
    await page.waitForFunction(()=>document.querySelector('#quoteUrl').value==='https://v1.jinrishici.com/rensheng/lizhi');
    await page.waitForFunction(() => document.querySelector('#weatherKey').placeholder.includes('已保存'));
    const key = page.locator('#weatherKey');
    assert.equal(await key.inputValue(), '');
    await page.locator('#weatherHost').fill('updated.example.test');
    await key.fill('weather-test-only');
    await page.evaluate(() => refreshStatus());
    assert.equal(await page.locator('#weatherHost').inputValue(), 'updated.example.test');
    await page.locator('#saveWeather').click();
    await page.getByText('天气配置已保存，正在刷新', { exact: true }).waitFor();
    assert.equal(await key.inputValue(), '');

    await page.locator('#musicUploadFiles').setInputFiles([
      {name: 'song.mp3', mimeType: 'audio/mpeg', buffer: Buffer.from('ID3')},
      {name: 'song.lrc', mimeType: 'text/plain', buffer: Buffer.from('[00:01.00]词')},
    ]);
    await page.getByRole('button', {name: '上传音乐和歌词'}).click();
    await page.getByText('已保存 /music/song.mp3 · 已保存 /music/song.lrc', {exact: true}).waitFor();
    await page.locator('#videoUploadFiles').setInputFiles([
      {name: 'clip.mjpeg', mimeType: 'application/octet-stream', buffer: Buffer.from('MJP1')},
      {name: 'clip.wav', mimeType: 'audio/wav', buffer: Buffer.from('RIFF0000WAVE')},
    ]);
    await page.getByRole('button', {name: '上传视频和音频'}).click();
    await page.getByText('已保存 /video/clip.mjpeg · 已保存 /video/clip.wav', {exact: true}).waitFor();
    await page.locator('#wallpaperScene').selectOption('rain');
    await page.locator('#wallpaperRotated').check();
    await page.locator('#wallpaperFile').setInputFiles({name: 'test.jwp', mimeType: 'application/octet-stream', buffer: Buffer.from('JWP1')});
    await page.getByRole('button', {name: '上传到 TF 卡'}).click();
    await page.getByText('已保存到 /wallpaper/rotated/rain/test.jwp', {exact: true}).waitFor();

    await page.getByText('日历', { exact: true }).click();
    await page.getByLabel('记录类型').selectOption('2');
    assert.equal(await page.locator('#birthdayYear').isVisible(), false);
    await page.locator('#birthdayMonth').fill('8');
    await page.locator('#birthdayDay').fill('15');
    await page.getByLabel('标题或姓名').fill('小满');
    await page.getByLabel('备注', { exact: true }).fill('生日快乐');
    await page.getByRole('button', { name: '添加记录' }).click();
    await page.getByText('8/15 · 农历生日 · 小满', { exact: true }).waitFor();
    await page.getByRole('button', { name: '编辑' }).click();
    assert.equal(await page.getByLabel('备注', { exact: true }).inputValue(), '生日快乐');
    await page.getByLabel('备注', { exact: true }).fill('愿天天开心');
    await page.getByRole('button', { name: '保存修改' }).click();
    await page.waitForFunction(() => document.querySelector('#birthdaySubmit').textContent === '添加记录');
    assert.equal(book.records[0].message, '愿天天开心');
    await page.getByRole('button', { name: '编辑' }).click();
    const concurrentEdit = await page.evaluate(async revision => {
      const body = new URLSearchParams({
        operation: 'save', index: '0', revision, kind: '2', month: '8', day: '15',
        title: '小满（已更新）', message: '另一窗口保存的内容',
      });
      return (await fetch('/birthday-records', { method: 'POST', body })).status;
    }, book.revision);
    assert.equal(concurrentEdit, 200);
    await page.getByLabel('备注', { exact: true }).fill('较旧的内容');
    await page.getByRole('button', { name: '保存修改' }).click();
    await page.getByText('记录已被其他操作修改，请重新选择', { exact: true }).waitFor();
    await page.getByText('8/15 · 农历生日 · 小满（已更新）', { exact: true }).waitFor();
    assert.equal(book.records[0].message, '另一窗口保存的内容');
    assert.equal(await page.getByLabel('备注', { exact: true }).inputValue(), '较旧的内容');
    await page.getByRole('button', { name: '清空表单' }).click();
    await page.getByLabel('生日当天响铃提醒').uncheck();
    await page.getByText('生日提醒已保存', { exact: true }).waitFor();
    assert.equal(book.chime, false);
    const reminderSaved = page.waitForResponse(r => r.url().endsWith('/birthday-records') &&
      r.request().method() === 'POST');
    await page.getByLabel('生日提醒时间').fill('08:35');
    await reminderSaved;
    assert.equal(book.reminderMinute, 515);
    page.once('dialog', dialog => dialog.accept());
    await page.getByRole('button', { name: '删除' }).click();
    await page.getByText('记录已删除', { exact: true }).waitFor();
    assert.equal(book.records.length, 0);

    await page.getByText('每日一言', { exact: true }).click();
    await page.getByLabel('API 地址').fill('https://example.test/quote');
    await page.getByLabel('正文 JSON 字段').fill('data.content');
    await page.getByLabel('Bearer 令牌').fill('test-only');
    await page.getByRole('button', { name: '保存接口' }).click();
    await page.getByText('已更新语录', { exact: true }).waitFor();
    assert.equal(quote.field, 'data.content');
    assert.equal(await page.getByLabel('Bearer 令牌').inputValue(), '');
    await page.getByRole('button', { name: '刷新语录' }).click();
    await page.getByText(/刷新后的语录/).waitFor();

    await page.locator('summary').filter({ hasText: /^小智 AI$/ }).click();
    await page.getByLabel('WebSocket 地址').fill('wss://xiaozhi.example.test/chat');
    await page.getByLabel('WebSocket 协议版本').selectOption('3');
    await page.getByLabel('访问令牌（可选）').fill('test-xiaozhi-only');
    const saveSettings = page.getByRole('button', { name: '保存小智设置' });
    const saved = page.waitForResponse(r => r.url().endsWith('/xiaozhi-settings') &&
      r.request().method() === 'POST');
    await saveSettings.click();
    await saved;
    await page.getByText('小智设置已保存', { exact: true }).waitFor();
    assert.equal(xiaozhi.version, 3);
    assert.equal(xiaozhi.hasToken, true);
    assert.equal(await page.getByLabel('访问令牌（可选）').inputValue(), '');

    await page.getByText('正在充电 · 63% · 3970 mV', { exact: true }).waitFor();
    await page.getByLabel('待机画面').selectOption('2');
    await page.getByLabel('指针表盘主题').selectOption('1');
    await page.locator('#desktopSleepAfter').fill('0');
    await page.locator('#standbyBrightness').fill('60');
    assert.equal(await page.locator('#standbyBrightnessValue').textContent(), '60%');
    await page.getByLabel('低电量自动省电').uncheck();
    await page.getByRole('button', { name: '保存待机和电池设置' }).click();
    await page.getByText('待机和电池设置已保存', { exact: true }).waitFor();
    assert.deepEqual([desktop.standby, desktop.theme, desktop.sleepAfter, desktop.saver],
      [2, 1, 0, false]);
    assert.equal(desktop.brightness, 60);
    assert.deepEqual(errors, []);
    console.log('Web management passed: birthday reminders, daily quote, XiaoZhi, standby, themes, and battery');
  } finally {
    await browser.close();
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
