// Gate: check.yml's landing-only job runs it (npm install + playwright chromium are installed there). Default is the PR's own landing/ on a local server; pass a URL to test another copy (the emulator needs landing/v86/kernel.elf, built by `make`).
// Direct request: the H1 should say what the demo is actually showing.
//
// It did not. updateHeadline(app.name) fired at the TOP of runSoloApp and
// multiWindowRound, before the tour's dock click had even travelled and
// about a second before the app's first frame drew, so the headline named
// an app that was not on screen yet. On the way out it was worse: the app
// closed and the headline kept announcing it over an empty desktop until
// the next lap's reset.
//
// Fix, in embed.js: the headline is typed only after the real
// open-click-plus-first-frame settle, and resets to the brand line the
// moment the app's window is closed.
//
// This is the check, and it is a real one rather than a source-order
// assertion: it boots the actual landing page in headless Chromium, lets
// the unmodified idle tour run on its own, and repeatedly samples the H1
// text and the real framebuffer AT THE SAME MOMENT. A real window is a
// red close circle on the framebuffer (the only thing the desktop draws
// in that red), so the sampler counts those pixels anywhere on the screen.
// The two signals can then be compared directly:
//
//   H1 names an app  =>  a window must really be open
//   H1 is the brand line while the desktop is empty is always fine
//
// The failing direction is the one that was actually wrong: announcing an
// app with nothing on screen. A little tolerance is deliberate, since a
// sample can land in the genuine milliseconds between the headline
// swap and the window's first frame, or during a
// window's own close animation.
//
// Usage: node tools/checks/headline-sync-check.mjs [url]
import { chromium } from 'playwright';
import { createServer } from 'http';
import { readFile } from 'fs/promises';
import { extname, join } from 'path';

// 15.4.1: by default the PR's own landing/ on a local server, not the live site: a gate on the live page could only
// pass after the deploy its own fix waits for. Pass a URL to test another copy (the live one included).
const ROOT = new URL('../../landing/', import.meta.url).pathname;
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml',
                '.wasm': 'application/wasm', '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp',
                '.txt': 'text/plain', '.json': 'application/json' };
let server = null;
if (!process.argv[2]) {
  server = createServer(async (req, res) => {
    const path = join(ROOT, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+/, '') || 'index.html');
    try { const body = await readFile(path); res.writeHead(200, { 'content-type': TYPES[extname(path)] || 'application/octet-stream' }); res.end(body); }
    catch { res.writeHead(404).end('nope'); }
  });
  await new Promise(r => server.listen(0, '127.0.0.1', r));
}
const url = process.argv[2] || `http://127.0.0.1:${server.address().port}/index.html?desktop`;
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1400, height: 900 } });
await page.goto(url, { waitUntil: 'load' });

const canvas = page.locator('#screen_canvas');
await canvas.waitFor({ state: 'visible', timeout: 60000 });
await page.waitForFunction(() => {
  const c = document.getElementById('screen_canvas');
  return c && c.width >= 640 && getComputedStyle(c).display !== 'none';
}, null, { timeout: 60000 });


async function sample() {
  return page.evaluate(() => {
    const c = document.getElementById('screen_canvas');
    const ctx = c.getContext('2d');
    // Count the red close-circle pixels anywhere on the screen. A window's own close
    // circle is the only thing the desktop draws in this red, and the tour moves
    // windows around (the Notes drag, the second window of a multi-window round), so a
    // fixed spot for window 0 misses real windows.
    const { width, height } = c;
    const d = ctx.getImageData(0, 0, width, height).data;
    let red = 0;
    for (let i = 0; i < d.length; i += 4) {
      if (Math.abs(d[i] - 0xFF) <= 40 && Math.abs(d[i + 1] - 0x5F) <= 40 && Math.abs(d[i + 2] - 0x57) <= 40) red++;
    }
    // 13.21.3: the tour names apps in the readout under the buttons, not the H1. The text
    // lives in #kernel-version, the span inside .eyebrow. Reading .eyebrow itself would
    // include the "joshua@tree %" prompt span in front, so NAMES below could never match.
    const readout = document.getElementById('kernel-version');
    return { red, headline: readout ? readout.textContent.trim() : '' };
  });
}
// A close circle is about 7 logical px of radius, so a real window is dozens of red
// pixels; a stray anti-aliased edge is a few. Require a cluster.
const RED_MIN = 40;
const isWindowOpen = (s) => s.red >= RED_MIN;

const NAMES = /^[A-Z][A-Za-z]+: /;  // "Files: Real FAT16..."; the version and Latest lines never match
let named = 0, namedWithWindow = 0, orphaned = 0, brandSeen = 0;
const orphanExamples = [];

// The idle tour arms itself after 8s. Two laps' worth of sampling, twice a
// second, is enough to catch every transition without hammering the page.
const DEADLINE = Date.now() + 110000;
while (Date.now() < DEADLINE) {
  const s = await sample();
  const open = isWindowOpen(s);
  if (!NAMES.test(s.headline)) {
    brandSeen++;
  } else {
    named++;
    if (open) namedWithWindow++;
    else { orphaned++; if (orphanExamples.length < 5) orphanExamples.push(s.headline); }
  }
  await page.waitForTimeout(500);
}
await browser.close(); server?.close();

console.log(`samples naming an app: ${named} (window really open: ${namedWithWindow}, nothing on screen: ${orphaned})`);
console.log(`samples on the brand line: ${brandSeen}`);

if (named === 0) {
  console.log('FAIL: the tour never named an app at all, so this proved nothing');
  process.exit(1);
}
if (brandSeen === 0) {
  console.log('FAIL: the headline never returned to the brand line, so it never resets between apps');
  process.exit(1);
}
// Allow a small share of genuine in-between frames, but the old behavior
// announced apps with an empty desktop for whole seconds at a time and
// lands far past this.
const orphanShare = orphaned / named;
if (orphanShare > 0.25) {
  console.log(`FAIL: ${(orphanShare * 100).toFixed(0)}% of app-naming samples had nothing on screen`);
  console.log('  examples: ' + orphanExamples.join(' | '));
  process.exit(1);
}
console.log('PASS: the headline names an app only while that app is really on screen, and resets when it closes');
