// 30.16.0: the build section is one film, not three pictures. In headless Chrome, on a desktop and a phone: the blueprint loads
// with all eight parts, its lines are 1.25 px whatever the width (1 px on a phone), the caption is page type and sits out on a phone, the parts slide to where they belong,
// it wipes to the render, the replay button shows and plays it again, and with reduced motion only the render shows.
// Fails if the old pictures come back. Usage: node tools/checks/landing-build-film-check.mjs [dir for frames]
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
const browser = await chromium.launch();
const near = (a, b) => Math.abs(a - b) < 0.15;
try {
  for (const [tag, viewport, mobile] of [['desktop', { width: 1440, height: 900 }, false], ['phone', { width: 390, height: 844 }, true]]) {
    const page = await browser.newPage({ viewport, isMobile: mobile, hasTouch: mobile, deviceScaleFactor: mobile ? 3 : 1 });
    await page.goto(url, { waitUntil: 'domcontentloaded' });
    if (/nimbus-print-(front|parts)\.webp|class="build-family"/.test(await page.content())) fail(`${tag}: the build section shows the old pictures again`);
    const fig = page.locator('.build-film');
    await fig.scrollIntoViewIfNeeded();
    await page.waitForSelector('.build-film.play .bf-print svg', { timeout: 8000 }).catch(() => fail(`${tag}: the blueprint never started`));
    const st = await page.evaluate(() => {
      const f = document.querySelector('.build-film'), p = f.querySelector('.p'), svg = f.querySelector('svg'), cap = f.querySelector('.bf-cap');
      const k = svg.getBoundingClientRect().width / 404;
      return { parts: [...f.querySelectorAll('.p')].map(p => p.dataset.part), line: parseFloat(getComputedStyle(p).strokeWidth) * k, cap: getComputedStyle(cap).display === 'none' ? 13 : parseFloat(getComputedStyle(cap).fontSize), texts: svg.querySelectorAll('text').length };
    });
    if (st.parts.length !== 8) fail(`${tag}: expected 8 parts, got ${st.parts.length}`);
    if (!near(st.line, mobile ? 1 : 1.25)) fail(`${tag}: lines are ${st.line.toFixed(2)} px on screen, not ${mobile ? 1 : 1.25}`);
    if (st.cap < 13 || st.texts) fail(`${tag}: words in the drawing must be page type of 13 px or more (caption ${st.cap} px, ${st.texts} SVG texts)`);
    // frames at exact times: every animation paused and set to the same moment
    if (SHOTS) for (const [i, t] of [0.5, 1.0, 1.6, 2.2, 3.0, 3.5, 3.9, 4.6, 5.4, 5.8, 6.2, 7.0].entries()) {
      await page.evaluate(ms => document.querySelector('.build-film').getAnimations({ subtree: true }).forEach(a => { a.pause(); a.currentTime = ms; }), t * 1000);
      await fig.screenshot({ path: `${SHOTS}/${tag}-${String(i).padStart(2, '0')}.png` });
    }
    await page.evaluate(() => document.querySelector('.build-film').getAnimations({ subtree: true }).forEach(a => a.finish()));
    await page.waitForSelector('.build-film.done', { timeout: 10000 }).catch(() => {});
    await page.waitForTimeout(500);
    const end = await page.evaluate(() => {
      const f = document.querySelector('.build-film'), g = f.querySelector('[data-part="glass"]');
      return { join: getComputedStyle(g).transform, mask: getComputedStyle(f.querySelector('.bf-print')).maskPosition, btn: getComputedStyle(f.querySelector('.bf-replay')).opacity };
    });
    if (end.join === 'none') fail(`${tag}: the parts never moved together`);
    if (!/^0(px|%)? 0(px|%)?$/.test(end.mask)) fail(`${tag}: the blueprint never wiped to the render (mask at ${end.mask})`);
    if (end.btn !== '1') fail(`${tag}: no replay button once it ends`);
    await page.locator('.bf-replay').click();
    await page.waitForTimeout(300);
    const again = await page.evaluate(() => getComputedStyle(document.querySelector('.bf-print')).maskPosition);
    if (/^0(px|%)? 0(px|%)?$/.test(again)) fail(`${tag}: the replay button did not play it again`);
    await page.close();
  }
  const page = await browser.newPage({ viewport: { width: 1440, height: 900 }, reducedMotion: 'reduce' });
  await page.goto(url, { waitUntil: 'domcontentloaded' });
  await page.locator('.build-film').scrollIntoViewIfNeeded(); await page.waitForTimeout(800);
  if (await page.locator('.bf-print svg').count()) fail('reduced motion: the blueprint plays; it should be the render alone');
  if (!process.exitCode) console.log('ok: build film, desktop and phone: 8 parts, 1.25 px lines, page-type caption, joins, wipes to the render, replays; reduced motion shows the render');
} finally { await browser.close(); server.close(); }
