#!/usr/bin/env node
// 15.0.1: "Try it in your browser" zooms into the operating system before the demo loads.
//
// Joshua, 2026-12-02: "landing page 'try it in your browser' should zoom into the operating system (show animation,
// 2-3s.)" The hero card's desktop picture grows to the window, zooms toward the dock, fades to the boot screen and then
// loads ?demo, which opens full screen. Headless Chromium, in-process static server, no network. Proves:
//   1. a plain click on the hero button starts the veil at once, on the card's own box, and does not navigate yet;
//   2. by 1.6 s the veil covers the whole window and the hero words have faded;
//   3. by 2.3 s the boot screen (tree and Booting...) is showing;
//   4. the page moves to ?demo between 2.3 s and 3.5 s after the click, so the whole zoom is 2 to 3 seconds;
//   5. ?demo after the zoom opens full screen, and its Exit button still leaves full screen;
//   6. the nav's Try it and the footer's Try it live zoom too, from the middle when the card is scrolled away;
//   7. reduced motion skips the animation and goes straight to ?demo; a Cmd or Ctrl click is left to the browser;
//   8. a plain visit to ?demo (no zoom) does not open full screen.
// Fails if the zoom script is removed (no veil, instant navigation) or the full-screen hand-off is dropped.
//
// Usage: node tools/checks/landing-zoom-check.mjs   (SHOT_DIR=dir also saves frames at 0.3, 1.0, 1.8 and 2.4 s)
import { chromium } from 'playwright';
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = process.env.LANDING_DIR || path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../landing');
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.svg': 'image/svg+xml', '.webp': 'image/webp', '.jpg': 'image/jpeg', '.png': 'image/png', '.txt': 'text/plain', '.mp4': 'video/mp4', '.woff2': 'font/woff2' };
const server = http.createServer((q, r) => {
  const rel = q.url.split('?')[0];
  const f = path.join(root, rel === '/' ? 'index.html' : decodeURIComponent(rel));
  if (!f.startsWith(root) || !fs.existsSync(f) || fs.statSync(f).isDirectory()) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-type': types[path.extname(f)] || 'application/octet-stream' });
  fs.createReadStream(f).pipe(r);
});
await new Promise(res => server.listen(0, res));
const base = `http://localhost:${server.address().port}/`;
const exe = process.env.CHROMIUM_PATH || process.env.JT_CHROMIUM;
const channel = process.env.JT_CHROME_CHANNEL;   // "chrome" on a Mac whose bundled Chromium will not start
const browser = await chromium.launch({ headless: true, ...(exe ? { executablePath: exe } : {}), ...(channel ? { channel } : {}) });
const fails = [];
const ok = (cond, m) => { console.log((cond ? '  ok:   ' : '  FAIL: ') + m); if (!cond) fails.push(m); return cond; };
const shotDir = process.env.SHOT_DIR;

// Block the emulator and anything off this server: the check is about the page's motion, not the boot.
async function newPage(opts = {}) {
  const ctx = await browser.newContext({ viewport: { width: 1440, height: 900 }, ...opts });
  await ctx.addInitScript(() => localStorage.setItem('jt-built', '1'));   // a second visit: the build film would slow the click being timed
  const page = await ctx.newPage();
  await page.route('**/*', route => {
    const u = route.request().url();
    if (!u.startsWith(base) || /\/v86\/|\.mp4/.test(u)) return route.abort();
    return route.continue();
  });
  return { ctx, page };
}
const veilBox = page => page.evaluate(() => {
  const words = document.querySelector('.hero-card > :not(.hero-shot)');
  const v = document.getElementById('zoom-veil'); if (!v) return null;
  const r = v.getBoundingClientRect(); const b = v.querySelector('.zoom-boot');
  return { x: r.x, y: r.y, w: r.width, h: r.height, boot: b ? +getComputedStyle(b).opacity : 0,
           words: words ? +getComputedStyle(words).opacity : 1, vw: innerWidth, vh: innerHeight };
}).catch(() => null);
async function clickAndTime(page, selector, tag) {
  const card = await page.evaluate(() => { const r = document.querySelector('.hero-shot').getBoundingClientRect(); return { x: r.x, y: r.y, w: r.width, h: r.height }; });
  const nav = page.waitForURL(/\?demo/, { timeout: 8000 }).then(() => Date.now());
  const t0 = Date.now();
  await page.click(selector);
  return { card, nav, t0 };
}

// 1-5: the hero button, frame by frame.
{
  const { ctx, page } = await newPage();
  await page.goto(base, { waitUntil: 'load' });
  const { card, nav, t0 } = await clickAndTime(page, '.hero-cta .boot-btn');
  const at = async ms => { const w = t0 + ms - Date.now(); if (w > 0) await page.waitForTimeout(w); };
  await at(60);
  const v0 = await veilBox(page);
  ok(v0 && page.url() === base, 'hero click: the veil is up at once and the page has not navigated yet');
  ok(v0 && Math.abs(v0.x - card.x) < 40 && Math.abs(v0.w - card.w) < 80, `hero click: the veil starts on the screen's own box (screen ${Math.round(card.w)} wide, veil ${v0 ? Math.round(v0.w) : '-'})`);
  for (const ms of [300, 1000]) { await at(ms); if (shotDir) await page.screenshot({ path: path.join(shotDir, `zoom-${ms}.png`) }); }
  await at(1600);
  const v1 = await veilBox(page);
  ok(v1 && v1.x <= 1 && v1.y <= 1 && v1.w >= v1.vw - 1 && v1.h >= v1.vh - 1, 'by 1.6 s the veil covers the whole window');
  ok(v1 && v1.words < 0.05, 'by 1.6 s the hero words have faded');
  await at(1800); if (shotDir) await page.screenshot({ path: path.join(shotDir, 'zoom-1800.png') });
  await at(2280);
  const v2 = await veilBox(page);
  if (shotDir) await page.screenshot({ path: path.join(shotDir, 'zoom-2300.png') }).catch(() => {});
  ok(v2 && v2.boot > 0.9, `by 2.3 s the boot screen shows (opacity ${v2 ? v2.boot.toFixed(2) : '-'})`);
  const took = (await nav.catch(() => 0)) - t0;
  ok(took >= 2300 && took <= 3500, `the page moves to ?demo ${took} ms after the click (2.3 to 3.5 s)`);
  await page.waitForLoadState('domcontentloaded');
  const full = await page.evaluate(() => document.getElementById('demo-frame').classList.contains('demo-full'));
  ok(full, '?demo after the zoom opens full screen');
  const exit = page.locator('#demo-exit');
  if (await exit.count()) {
    await exit.click({ force: true });
    ok(!(await page.evaluate(() => document.getElementById('demo-frame').classList.contains('demo-full'))), 'Exit leaves full screen');
  } else ok(false, '#demo-exit is on the ?demo page');
  await ctx.close();
}

// 6: the nav pill's Try it near the top, and the footer's Try it live with the card scrolled away.
for (const [tag, sel, scroll] of [['nav Try it', '.localnav-cta', false], ['footer Try it live', 'footer a[href="?demo"]', true]]) {
  const { ctx, page } = await newPage();
  await page.goto(base, { waitUntil: 'load' });
  if (scroll) await page.evaluate(() => window.scrollTo(0, document.body.scrollHeight));
  await page.waitForTimeout(300);
  const { nav, t0 } = await clickAndTime(page, sel);
  await page.waitForTimeout(80);
  const v = await veilBox(page);
  ok(!!v, `${tag}: zooms too`);
  if (scroll && v) ok(v.x > v.vw * 0.1 && v.w < v.vw * 0.8, `${tag}: with the card scrolled away the veil grows from the middle`);
  const took = (await nav.catch(() => 0)) - t0;
  ok(took >= 2300 && took <= 3500, `${tag}: reaches ?demo in ${took} ms`);
  await ctx.close();
}

// 7: reduced motion goes straight there; a Cmd or Ctrl click is the browser's (new tab), so no veil on this page.
{
  const { ctx, page } = await newPage({ reducedMotion: 'reduce' });
  await page.goto(base, { waitUntil: 'load' });
  const { nav, t0 } = await clickAndTime(page, '.hero-cta .boot-btn');
  const took = (await nav.catch(() => 99999)) - t0;
  ok(took < 1500, `reduced motion: no animation, ?demo in ${took} ms`);
  await ctx.close();
}
{
  const { ctx, page } = await newPage();
  await page.goto(base, { waitUntil: 'load' });
  await page.click('.hero-cta .boot-btn', { modifiers: [process.platform === 'darwin' ? 'Meta' : 'Control'] });
  await page.waitForTimeout(200);
  ok(!(await veilBox(page)), 'a Cmd or Ctrl click is left to the browser: no veil on this page');
  await ctx.close();
}

// 8: a plain ?demo visit is not forced full screen.
{
  const { ctx, page } = await newPage();
  await page.goto(base + '?demo', { waitUntil: 'domcontentloaded' });
  ok(!(await page.evaluate(() => document.getElementById('demo-frame').classList.contains('demo-full'))), 'a plain ?demo visit does not open full screen');
  await ctx.close();
}

await browser.close(); server.close();
if (fails.length) { console.log(`FAIL: ${fails.length} problem(s)`); process.exit(1); }
console.log('PASS: Try it zooms into the OS in 2 to 3 s, opens the demo full screen, and leaves modified clicks and reduced motion alone');
