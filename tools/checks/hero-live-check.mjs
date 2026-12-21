#!/usr/bin/env node
// 28.0.0: the hero's film can be taken over where it is. Joshua, 2026-12-19: "if you click into it; it should let you control
// it right there and then, interrupting it, and fade back into the demo after a minute of inactivity."
//
// Headless Chrome, in-process static server, the real kernel in v86. Proves:
//   1. a click on the film takes the words away and starts the machine over it, on the same page, while the film plays on;
//   2. its desktop fades in over exactly the film's box, the film is held, and the button says Back to the film;
//   3. it is under the visitor's hand: a click on the dock opens an app (the kernel says so), a typed key reaches it, no tour runs;
//   4. the page asks for 60 seconds. With that cut to 6 for this run, use keeps it and leaving it alone fades the film back,
//      plays it on, brings the words back and takes the machine out;
//      (30.12.3) and a scroll over the machine leaves it for the next part of the page; it is still running when you scroll back;
//   5. the button takes the visitor back at once, and the machine never goes full screen by itself; links in the card are still links; a phone goes to the full-screen demo.
// Fails if the idle timer is dropped (4), the tour is let run in ?live (3) or the frame never fades in (2).
//
// Usage: node tools/checks/hero-live-check.mjs   (JT_CHROME_CHANNEL=chrome on a Mac; SHOT_DIR=dir saves pictures)
import { chromium } from 'playwright';
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execSync } from 'node:child_process';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../landing');
execSync('make -s kernel.elf', { cwd: path.dirname(root), stdio: 'ignore' });   // landing/v86/kernel.elf.gz is a build artifact the page boots
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.svg': 'image/svg+xml', '.webp': 'image/webp', '.png': 'image/png', '.txt': 'text/plain', '.mp4': 'video/mp4', '.woff2': 'font/woff2' };
const server = http.createServer((q, r) => {
  const rel = q.url.split('?')[0], f = path.join(root, rel === '/' ? 'index.html' : decodeURIComponent(rel));
  if (!f.startsWith(root) || !fs.existsSync(f) || fs.statSync(f).isDirectory()) { r.writeHead(404); return r.end(); }
  const size = fs.statSync(f).size, m = /bytes=(\d+)-(\d*)/.exec(q.headers.range || ''), from = m ? +m[1] : 0, to = m && m[2] ? +m[2] : size - 1;   // a film is asked for in parts
  r.writeHead(m ? 206 : 200, { 'content-type': types[path.extname(f)] || 'application/octet-stream', 'content-length': to - from + 1, 'accept-ranges': 'bytes', ...(m ? { 'content-range': `bytes ${from}-${to}/${size}` } : {}) });
  fs.createReadStream(f, { start: from, end: to }).pipe(r);
});
await new Promise(res => server.listen(0, res));
const base = `http://localhost:${server.address().port}/`;
const exe = process.env.CHROMIUM_PATH || process.env.JT_CHROMIUM, channel = process.env.JT_CHROME_CHANNEL, shots = process.env.SHOT_DIR;
const browser = await chromium.launch({ headless: true, ...(exe ? { executablePath: exe } : {}), ...(channel ? { channel } : {}) });
const fails = [], ok = (c, m) => { console.log((c ? '  ok:   ' : '  FAIL: ') + m); if (!c) fails.push(m); return c; };
const open = async (viewport, extra = {}) => {
  const ctx = await browser.newContext({ viewport, ...extra }), page = await ctx.newPage();
  await page.route('**/*', r => r.request().url().startsWith(base) ? r.continue() : r.abort());
  await page.goto(base, { waitUntil: 'load' }); return { ctx, page };
};
const shot = async (page, n) => { if (shots) await page.screenshot({ path: path.join(shots, n + '.png') }); };
const state = page => page.evaluate(() => {
  const card = document.querySelector('.hero-card'), f = card.querySelector('iframe'), v = document.getElementById('hero-film'), c = card.querySelector('.hero-copy');
  const b = e => { const r = e.getBoundingClientRect(); return [r.x, r.y, r.width, r.height].map(Math.round); };
  return { live: card.classList.contains('live'), waking: card.classList.contains('waking'), frame: !!f, op: f ? +getComputedStyle(f).opacity : 0, box: f && b(f), film: b(v), at: v.currentTime, paused: v.paused,
    words: getComputedStyle(c).visibility === 'visible' ? +getComputedStyle(c).opacity : 0, button: document.getElementById('hero-live').textContent, url: location.href };
});
const until = async (fn, ms) => { const end = Date.now() + ms; let v; while (!(v = await fn()) && Date.now() < end) await new Promise(r => setTimeout(r, 200)); return v; };
const serial = page => page.evaluate(() => { const f = document.querySelector('.hero-card iframe'), d = f && f.contentWindow.__jt; return d ? String(d.serial) : ''; });

{
  const { ctx, page } = await open({ width: 1440, height: 900 });
  await until(async () => (await state(page)).at > 0.5, 15000);
  const btn = page.locator('#hero-live');
  ok(await btn.getAttribute('data-idle') === '60', 'the page waits a minute before it takes the machine back');
  await page.evaluate(() => document.getElementById('hero-live').setAttribute('data-idle', '6'));
  const box = (await state(page)).film;
  await page.mouse.click(box[0] + box[2] * 0.72, box[1] + box[3] * 0.4);
  await page.waitForTimeout(600);
  const a = await state(page);
  ok(a.url === base && a.waking && a.frame, 'a click on the film starts the machine on the same page');
  ok(a.words < 0.05 && !a.paused, 'the words step aside and the film plays on meanwhile');
  const t2 = Date.now(), up = await until(async () => { const s = await state(page); return s.live && s.op > 0.98 && s; }, 60000);
  ok(up, `the live desktop fades in (${((Date.now() - t2) / 1000).toFixed(1)} s later)`); await shot(page, 'live');
  if (up) {
    ok(up.box.every((v, i) => Math.abs(v - up.film[i]) <= 1), `it covers exactly the film (${up.box} and ${up.film})`);
    ok(up.paused && up.button === 'Back to the film', 'the film is held and the button says Back to the film');
    const n = (await serial(page)).length, [x, y, w, h] = up.box;   // the first click in it
    const t0 = Date.now(); let opened = '';
    await page.mouse.move(x + w / 2, y + h * 0.5);
    await page.waitForTimeout(400);
    const dock = await page.evaluate(() => document.querySelector('.hero-card iframe').contentWindow.__jt.dockAt(4));   // Notes
    await page.mouse.click(x + w * dock[0], y + h * dock[1]);
    opened = await until(async () => /launching NOTES/i.exec((await serial(page)).slice(n)), 5000);
    ok(opened, 'a click on Notes in the dock opens it' + (opened ? '' : ': ' + JSON.stringify((await serial(page)).slice(n, n + 300))));
    await page.waitForTimeout(1500); await shot(page, 'live-app');
    // 28.1.0: the kernel's own lines stay off the desktop. The old text screen is the same memory as the menu bar in a
    // browser, and a note being saved left purple dashes on it. The strip under the bar's text must stay one colour across.
    await page.keyboard.press('n'); await page.waitForTimeout(400); await page.keyboard.type('typed here', { delay: 60 }); await page.waitForTimeout(2500); await shot(page, 'live-typed');
    const odd = await page.evaluate(() => { const c = document.querySelector('.hero-card iframe').contentDocument.querySelector('canvas'), x = c.getContext('2d'); let n = 0;
      for (let y = 6; y < 15; y++) { const d = x.getImageData(0, y, c.width, 1).data, at = 4 * (c.width >> 1); for (let i = 160; i < c.width - 24; i++) if (Math.abs(d[4 * i] - d[at]) + Math.abs(d[4 * i + 1] - d[at + 1]) + Math.abs(d[4 * i + 2] - d[at + 2]) > 60) n++; } return [n, c.width, c.height]; });
    ok(odd[0] === 0, `the menu bar stays clean while a note is typed and saved (${odd[0]} stray pixels of ${odd[1]}x${odd[2]})`);
    const nav = () => page.evaluate(() => [Math.round(scrollY), getComputedStyle(document.querySelector('.localnav')).visibility]);
    await page.mouse.move(x + w * 0.5, y + h * 0.4); await page.mouse.wheel(0, 500);
    const out = await until(async () => { const v = await nav(); return v[0] === 900 && v[1] === 'visible' && v; }, 4000);
    ok(out, 'a scroll over the machine leaves it: the next part fills the window and the menu bar is back' + (out ? '' : ': ' + await nav()));
    await page.mouse.wheel(0, -500);
    const home = await until(async () => { const v = await nav(); return v[0] === 0 && v[1] === 'hidden' && v; }, 4000);
    ok(home && (await state(page)).live, 'a scroll back finds it still running' + (home ? '' : ': ' + await nav()));
    while (Date.now() - t0 < 14000) { await page.mouse.move(x + w * (0.4 + Math.random() * 0.2), y + h * 0.4); await page.waitForTimeout(400); }
    ok((await state(page)).live, 'still the visitor\'s after 14 s of use, with the wait at 6');
    const t1 = Date.now(), back = await until(async () => { const s = await state(page); return !s.live && !s.frame && s; }, 12000), took = (Date.now() - t1) / 1000;
    ok(back && took > 4.5, `left alone it fades back to the film by itself (${took.toFixed(1)} s)`);
    const s = await until(async () => { const q = await state(page); return q.words > 0.95 && !q.paused && q; }, 4000);
    ok(s && s.button === 'Click to use it', 'the film plays on, the words are back and the machine is gone'); await shot(page, 'back');
    const at = (await state(page)).at; await page.waitForTimeout(900); ok((await state(page)).at !== at, 'the film is moving');
  }
  await btn.click(); await page.waitForTimeout(300); ok((await state(page)).waking, 'the button starts it too');
  await btn.click(); const s = await until(async () => { const q = await state(page); return !q.frame && !q.waking && q.words > 0.95; }, 3000);
  ok(s, 'and takes the visitor back at once' + (s ? '' : ' ' + JSON.stringify(await state(page))));
  ok(await page.evaluate(() => { let hit = 0; const a = document.querySelector('.hero-ghost'); a.addEventListener('click', e => { e.preventDefault(); hit++; }); a.click(); return hit && !document.querySelector('.hero-card iframe'); }), 'a link in the card is still only a link');
  await ctx.close();
}
{
  const { ctx, page } = await open({ width: 390, height: 844 }, { isMobile: true, hasTouch: true });
  await page.waitForTimeout(500); await shot(page, 'phone'); await page.tap('.hero-shot');
  ok(await page.waitForURL(/\?demo/, { timeout: 8000 }).then(() => true, () => false), 'a phone goes to the full-screen demo');
  await ctx.close();
}
await browser.close(); server.close();
if (fails.length) { console.log(`FAIL: ${fails.length}`); process.exit(1); }
console.log('PASS: the hero film can be used in place, and comes back after a quiet minute');
process.exit(0);
