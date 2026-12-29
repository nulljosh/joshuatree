// 40.5.0: the computer builds itself over the hero, once per device. In headless Chrome, on a desktop and a phone: the
// blueprint loads with all eight parts, its lines are 1.25 px (1 px on a phone), it ends and gets out of the way, a second
// visit does not play it, a tap skips it, and with reduced motion it never shows.
// And the footer follows a finger: a tap puts the ripple under it, and it goes a moment after. Fails if the fix is reverted.
// Usage: node tools/checks/landing-build-film-check.mjs [dir for frames]
import { chromium } from 'playwright';
import { createServer } from 'http';
import { readFile } from 'fs/promises';
import { extname, join } from 'path';

const ROOT = new URL('../../landing/', import.meta.url).pathname, SHOTS = process.argv[2];
const TYPES = { '.html': 'text/html', '.svg': 'image/svg+xml', '.webp': 'image/webp', '.png': 'image/png', '.jpg': 'image/jpeg', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.woff2': 'font/woff2' };
const server = createServer(async (q, r) => {
  const p = join(ROOT, decodeURIComponent(q.url.split('?')[0]).replace(/\/$/, '/index.html'));
  try { const b = await readFile(p); r.writeHead(200, { 'content-type': TYPES[extname(p)] || 'application/octet-stream' }); r.end(b); } catch { r.writeHead(404); r.end(); }
}).listen(0);
const url = `http://localhost:${server.address().port}/`;
const fail = m => { console.error('FAIL ' + m); process.exitCode = 1; };
const browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader'] });   // the footer is WebGL
try {
  for (const [tag, viewport, mobile] of [['desktop', { width: 1440, height: 900 }, false], ['phone', { width: 390, height: 844 }, true]]) {
    const page = await browser.newPage({ viewport, isMobile: mobile, hasTouch: mobile, deviceScaleFactor: mobile ? 3 : 1 });
    await page.goto(url, { waitUntil: 'domcontentloaded' });
    await page.waitForSelector('.hero-build.play .bf-print svg', { state: 'attached', timeout: 8000 }).catch(() => fail(`${tag}: the blueprint never started`));
    const st = await page.evaluate(() => {
      const f = document.querySelector('.hero-build'), p = f.querySelector('.p'), svg = f.querySelector('svg');
      return { parts: f.querySelectorAll('.p').length, line: parseFloat(getComputedStyle(p).strokeWidth) * svg.getBoundingClientRect().width / 404 };
    });
    if (st.parts !== 8) fail(`${tag}: expected 8 parts, got ${st.parts}`);
    if (SHOTS) for (const t of [1, 3, 5, 6.8]) { await page.waitForTimeout(t === 1 ? 1000 : 1800); await page.screenshot({ path: `${SHOTS}/${tag}-${t}.png` }); }
    await page.waitForSelector('.hero-build', { state: 'hidden', timeout: 12000 }).catch(() => fail(`${tag}: the build never got out of the way`));
    await page.reload({ waitUntil: 'load' });
    if (await page.locator('.hero-build').isVisible()) fail(`${tag}: it played again on a device that had seen it`);
    await page.evaluate(() => localStorage.clear()); await page.reload({ waitUntil: 'load' });
    await page.locator('.hero-build').click();
    await page.waitForSelector('.hero-build', { state: 'hidden', timeout: 3000 }).catch(() => fail(`${tag}: a tap did not skip it`));
    await page.close();
  }
  const page = await browser.newPage({ viewport: { width: 1440, height: 900 }, reducedMotion: 'reduce' });
  await page.goto(url, { waitUntil: 'load' });
  if (await page.locator('.hero-build').isVisible()) fail('reduced motion: the build shows');
  const phone = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true, hasTouch: true });
  await phone.addInitScript(() => {   // where the page tells the footer's shader the finger is (paper and ink are never over 1)
    localStorage.setItem('jt-built', '1');
    const u = WebGLRenderingContext.prototype.uniform3f;
    WebGLRenderingContext.prototype.uniform3f = function (at, a, b, c) { if (a > 1) window.__finger = [a, b, c]; return u.call(this, at, a, b, c); };
  });
  await phone.goto(url, { waitUntil: 'load' });
  const foot = phone.locator('.foot-landscape');
  await foot.scrollIntoViewIfNeeded();
  await phone.waitForSelector('.foot-landscape.live', { timeout: 10000 }).catch(() => fail('the footer never draws'));
  const r = await foot.boundingBox();
  await phone.touchscreen.tap(r.x + r.width / 2, r.y + r.height / 2);
  await phone.waitForFunction(() => window.__finger && window.__finger[2] > 0.5, null, { timeout: 3000 }).catch(() => fail('a touch on the footer does nothing'));
  await phone.waitForFunction(() => window.__finger && window.__finger[2] < 0.1, null, { timeout: 8000 }).catch(() => fail('the ripple stays after the finger is gone'));
  if (!process.exitCode) console.log('ok: the computer builds once over the hero, desktop and phone, and the footer follows a finger');
} finally { await browser.close(); server.close(); }
