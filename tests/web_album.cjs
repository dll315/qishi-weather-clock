const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const { chromium } = require(process.env.CLOCK_PLAYWRIGHT || 'playwright');

const html = readFileSync(resolve(__dirname, '../arduino/08_LVGL_Clock/web_page.h'), 'utf8')
  .match(/R"HTML\(([\s\S]*)\)HTML"/)[1];

async function main() {
  const browser = await chromium.launch({ executablePath: process.env.CLOCK_EDGE || undefined });
  try {
    const page = await browser.newPage({ viewport: { width: 430, height: 880 } });
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    let photos = [{ slot: 5, token: 100, name: '原有照片', current: true }];
    let revision = 10;
    const album = () => ({ photos, revision });
    const colors = new Map([[100, 0xf800], [101, 0x07e0]]);
    let uploadSize = 0;
    await page.route('http://clock.local/**', async route => {
      const request = route.request();
      const url = new URL(request.url());
      if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body: html });
      if (url.pathname === '/status') return route.fulfill({ json: {
        connected: true, ssid: 'test', ip: '127.0.0.1',
        image_count: photos.length, album_revision: revision,
      } });
      if (url.pathname === '/album') {
        if (request.method() === 'GET') return route.fulfill({ json: album() });
        const body = new URLSearchParams(request.postData());
        const match = photos.find(photo => photo.slot === Number(body.get('slot')) &&
          photo.token === Number(body.get('token')));
        if (!match) return route.fulfill({ status: 409, body: '照片已更新，请重试' });
        if (body.get('operation') === 'rename') match.name = body.get('name');
        if (body.get('operation') === 'delete') photos = photos.filter(photo => photo !== match);
        if (body.get('operation') === 'select') {
          for (const photo of photos) photo.current = photo === match;
        }
        ++revision;
        return route.fulfill({ json: album() });
      }
      if (url.pathname === '/album-photo') {
        const token = Number(url.searchParams.get('token'));
        const size = url.searchParams.get('size') === 'thumb' ? 80 : 480;
        const body = Buffer.alloc(size * size * 2);
        for (let i = 0; i < body.length; i += 2) body.writeUInt16LE(colors.get(token) || 0, i);
        return route.fulfill({ contentType: 'application/octet-stream', body });
      }
      if (url.pathname === '/upload') {
        uploadSize = request.postDataBuffer().length;
        for (const photo of photos) photo.current = false;
        photos.unshift({ slot: 7, token: 101, name: url.searchParams.get('name'), current: true });
        ++revision;
        return route.fulfill({ body: 'OK' });
      }
      if (url.pathname === '/clear-image') {
        photos = [];
        ++revision;
        return route.fulfill({ body: '相册已清空' });
      }
      return route.fulfill({ status: 404 });
    });

    await page.goto('http://clock.local/');
    const albumPanel = page.locator('#photoAlbum');
    await albumPanel.locator('summary').click();
    const original = albumPanel.locator('article').filter({ hasText: '原有照片' });
    await original.getByText('当前背景').waitFor();
    const thumbnail = original.locator('canvas[data-loaded]');
    await thumbnail.waitFor();
    assert.deepEqual(await thumbnail.evaluate(canvas =>
      [...canvas.getContext('2d').getImageData(0, 0, 1, 1).data]), [255, 0, 0, 255]);
    await original.getByRole('button', { name: '预览 原有照片' }).click();
    await page.waitForFunction(() => document.querySelector('#photoPreviewMsg').textContent === '');
    assert.deepEqual(await page.locator('#photoPreview').evaluate(canvas =>
      [...canvas.getContext('2d').getImageData(479, 479, 1, 1).data]), [255, 0, 0, 255]);
    await page.getByRole('button', { name: '关闭预览' }).click();

    const png = await page.evaluate(() => {
      const canvas = document.createElement('canvas');
      canvas.width = 10;
      canvas.height = 10;
      return canvas.toDataURL('image/png').split(',')[1];
    });
    await page.locator('#file').setInputFiles({
      name: '海边.png', mimeType: 'image/png', buffer: Buffer.from(png, 'base64'),
    });
    await page.getByRole('button', { name: '上传图片' }).click();
    const uploaded = albumPanel.locator('article').filter({ hasText: '海边' });
    await uploaded.getByText('当前背景').waitFor();
    assert.equal(photos[0].name, '海边');
    assert.ok(uploadSize >= 480 * 480 * 2, 'the existing upload carries a full RGB565 frame');

    await original.getByRole('button', { name: '设为背景' }).click();
    await original.getByText('当前背景').waitFor();
    page.once('dialog', dialog => dialog.accept('<新名称>'));
    await uploaded.getByRole('button', { name: '重命名' }).click();
    const renamed = albumPanel.locator('article').filter({ hasText: '<新名称>' });
    await renamed.waitFor();
    assert.equal(photos[0].name, '<新名称>');

    photos[0].token = 102;
    ++revision;
    page.once('dialog', dialog => dialog.accept());
    await renamed.getByRole('button', { name: '删除' }).click();
    await albumPanel.getByText('照片已更新，请重试').waitFor();
    assert.equal(photos.length, 2, 'the stale delete did not delete a replacement');
    page.once('dialog', dialog => dialog.accept());
    await renamed.getByRole('button', { name: '删除' }).click();
    await renamed.waitFor({ state: 'detached' });
    page.once('dialog', dialog => dialog.accept());
    await albumPanel.getByRole('button', { name: '清空相册' }).click();
    await albumPanel.getByText('相册已清空').waitFor();
    assert.equal(photos.length, 0);
    assert.deepEqual(errors, []);
    console.log('Album browser passed thumbnails, full preview, upload, select, rename, stale delete, and clear.');
  } finally {
    await browser.close();
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
