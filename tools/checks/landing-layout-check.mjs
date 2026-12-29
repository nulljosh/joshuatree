// Landing grade fixes (LOOP-HANDOFF "Landing fixes from the grade"), held in
// place. At a phone width (390, 360) and a desktop width (1280) it loads
// landing/index.html with no scrolling and asserts:
//   1. The benchmark values (inside the Tech specs accordion, opened first) and labels never overlap each
//      other, and no value spills out of its own cell.
//   2. Every app count the page states (the facts row, the closing line,
//      the progress lede, the progress chart's caption and aria-label) is
//      the same number, and it equals the Pi's apps (arch/arm64/Makefile's
//      UAPPS less the command-line tools).
//   3. The "See the desktop" link has a real theme color, not
//      the browser's default link blue or the body text color. 2.11.1: the hero
//      boots into Samantha by default, so the secondary link under the demo is
//      now "See the desktop" (#desktop-boot-link); same styling rule, new element.
//   4. The key sections are visible (opacity > 0) on load. They used to sit
//      at opacity 0 until a scroll observer fired.
//   5. The "Want one?" section carries the ad video and the Nimbus painting.
// Headless Chromium only, local static server.
import { chromium } from 'playwright';
import { createServer } from 'http';
import { readFile } from 'fs/promises';
import { extname, join } from 'path';

const ROOT = new URL('../../landing/', import.meta.url).pathname;
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.svg': 'image/svg+xml',
                '.wasm': 'application/wasm', '.png': 'image/png', '.jpg': 'image/jpeg',
                '.webp': 'image/webp', '.txt': 'text/plain' };
const server = createServer(async (req, res) => {
  const path = join(ROOT, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+/, '') || 'index.html');
  try {
    const body = await readFile(path);
    res.writeHead(200, { 'content-type': TYPES[extname(path)] || 'application/octet-stream' });
    res.end(body);
  } catch { res.writeHead(404).end('nope'); }
});
await new Promise(r => server.listen(0, r));
const url = `http://127.0.0.1:${server.address().port}/index.html`;

const fail = (msg) => { console.log('FAIL: ' + msg); process.exitCode = 1; };

// The real app count, straight from the kernel's own table.
const kernel = await readFile(new URL('../../kernel/kernel.c', import.meta.url), 'utf8');
const table = kernel.match(/struct app APPS\[GUI_APP_COUNT\]\s*=\s*\{([\s\S]*?)\n\};/);
if (!table) { console.log('FAIL: could not find the APPS table in kernel/kernel.c'); process.exit(1); }
const names = [...table[1].matchAll(/\{"([^"]*)",/g)].map(m => m[1]);
const makefile = await readFile(new URL('../../arch/arm64/Makefile', import.meta.url), 'utf8');
const programs = makefile.match(/^UAPPS = (.+)$/m)[1].split(/\s+/).filter(n => !['hello', 'lua', 'qjs', 'pith'].includes(n));
const realApps = programs.length;
console.log(`the Pi has ${realApps} apps`);

const overlap = (a, b) => a.x < b.x + b.w - 0.5 && b.x < a.x + a.w - 0.5 && a.y < b.y + b.h - 0.5 && b.y < a.y + a.h - 0.5;
const KEY = ['Tech specs', 'Protected apps', 'Dev kit waitlist', 'Samantha, offline', 'The trailer'];
const realNames = names.filter(n => !['Apps', 'Trash', 'Settings', 'Compose'].includes(n));

const browser = await chromium.launch(process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : {});
try {
  for (const w of [390, 360, 1280]) {
    const page = await browser.newPage({ viewport: { width: w, height: 844 } });
    await page.goto(url + '?demo&samantha', { waitUntil: 'load' });
    await page.waitForTimeout(700);
    // The benchmarks and chart live in collapsed Tech specs accordions; a
    // collapsed <details> has no measurable boxes, so open every one first.
    await page.evaluate(() => document.querySelectorAll('details').forEach(d => { d.open = true; }));
    await page.waitForTimeout(150);
    const d = await page.evaluate((KEY) => {
      const box = (e) => { const r = e.getBoundingClientRect(); return { x: r.x, y: r.y + scrollY, w: r.width, h: r.height }; };
      const facts = [...document.querySelectorAll('[aria-label="How fast"] .fact')].map(f => ({
        cell: box(f),
        parts: [...f.querySelectorAll('strong, strong > .label, :scope > .label')].map(e => ({ t: e.textContent.trim(), b: box(e) })),
        spill: f.scrollWidth > f.clientWidth + 1,
      }));
      const link = document.getElementById('desktop-boot-link');
      const ls = link && getComputedStyle(link);
      const body = getComputedStyle(document.body).color;
      const text = document.body.innerText + ' ' + document.documentElement.innerHTML;
      const counts = [];
      document.querySelectorAll('[data-fact="apps"]').forEach(e => counts.push(['fact span', e.textContent.trim()]));
      const lede = document.querySelector('.progress-section .sub');
      const lm = lede && lede.textContent.match(/(\d+) apps today/);
      if (lm) counts.push(['progress lede', lm[1]]);
      const chart = document.getElementById('progress-chart-live');
      if (chart) {
        const am = (chart.getAttribute('aria-label') || '').match(/(\d+) apps/);
        if (am) counts.push(['chart aria-label', am[1]]);
        const cap = [...chart.querySelectorAll('text')].map(t => t.textContent.match(/^(\d+) apps\s*\u00b7\s*\d+% documented/)).find(Boolean);
        if (cap) counts.push(['chart caption', cap[1]]);
      }
      const sections = KEY.map(k => {
        const s = document.querySelector(`section[aria-label="${k}"]`);
        return [k, s ? +getComputedStyle(s).opacity : null];
      });
      const want = document.querySelector('section[aria-label="The trailer"]');   // 30.0.1: its own section, big
      return {
        facts, counts, sections,
        linkColor: ls && ls.color, bodyColor: body,
        ad: !!(want && want.querySelector('video source[src^="joshua-tree-ad"][src$=".mp4"]')),
        videos: want ? want.querySelectorAll('video').length : 0,
        scrolled: scrollY,
      };
    }, KEY);
    const tag = `${w}px`;
    console.log(`${tag}: ${d.facts.length} bench facts, counts ${JSON.stringify(d.counts)}, link ${d.linkColor}`);

    if (d.scrolled !== 0) fail(`${tag}: page scrolled on load`);
    // 1. benchmark boxes
    if (d.facts.length < 5) fail(`${tag}: expected 5 benchmark facts, found ${d.facts.length}`);
    const all = d.facts.flatMap((f, i) => f.parts.map(p => ({ i, ...p })));
    for (let a = 0; a < all.length; a++) for (let b = a + 1; b < all.length; b++) {
      // A value and its own unit label nest by design; only compare across facts,
      // or a fact's value against its own caption.
      const same = all[a].i === all[b].i;
      const nested = all[b].b.x >= all[a].b.x - 1 && all[b].b.x + all[b].b.w <= all[a].b.x + all[a].b.w + 1 &&
                     all[b].b.y >= all[a].b.y - 1 && all[b].b.y + all[b].b.h <= all[a].b.y + all[a].b.h + 1;
      if (same && nested) continue;
      if (overlap(all[a].b, all[b].b)) fail(`${tag}: benchmark "${all[a].t}" overlaps "${all[b].t}"`);
    }
    d.facts.forEach((f, i) => {
      if (f.spill) fail(`${tag}: benchmark fact ${i} spills out of its cell`);
    });
    // 2. app counts
    if (d.counts.length < 4) fail(`${tag}: expected 4+ app-count mentions, found ${d.counts.length}`);
    for (const [where, n] of d.counts) if (+n !== realApps) fail(`${tag}: ${where} says ${n} apps, the Pi has ${realApps}`);
    // 3. link styling
    const rgb = d.linkColor;
    if (!rgb || rgb === 'rgb(0, 0, 238)' || rgb === 'rgb(0, 102, 204)' || rgb === d.bodyColor) fail(`${tag}: desktop link is unstyled (color ${rgb}, body ${d.bodyColor})`);
    // 4. visibility without scrolling
    for (const [k, o] of d.sections) {
      if (o === null) fail(`${tag}: section "${k}" missing`);
      else if (!(o > 0)) fail(`${tag}: section "${k}" is invisible on load (opacity ${o})`);
    }
    // 5. The trailer
    if (!d.ad) fail(`${tag}: the trailer section has no joshua-tree-ad video`);
    if (d.videos !== 1) fail(`${tag}: the trailer section should hold exactly one film, found ${d.videos}`);
    // 6. 13.21.3: the local nav stays pinned and links only to real sections.
    const nv = await page.evaluate(() => {
      scrollTo(0, 3000);
      const n = document.querySelector('nav.localnav'), r = n && n.getBoundingClientRect();
      const dead = n ? [...n.querySelectorAll('a[href^="#"]')].map(a => a.getAttribute('href')).filter(h => !document.querySelector(h)) : [];
      const pg = document.querySelector('#pi .tile-grid'), pl = pg && pg.lastElementChild;
      const piHole = pg ? Math.round(pg.getBoundingClientRect().right - pl.getBoundingClientRect().right) : 0;
      scrollTo(0, 0);
      const piStrip = !!pg && pg.scrollWidth > pg.clientWidth + 1 && pg.firstElementChild.offsetTop === pl.offsetTop;
      return { piStrip, piHole, top: r ? Math.round(r.top) : null, dead, bar: r ? [Math.round(r.width), innerWidth, Math.round(r.height)] : null, clock: (document.getElementById('bar-clock') || {}).innerText || '' };
    });
    if (nv.top !== 0) fail(`${tag}: local nav is not pinned to the top after scrolling (top ${nv.top})`);
    // 30.12.2: it is the system's menu bar: the whole width, thin, with the time at its end
    if (!nv.bar || nv.bar[1] - nv.bar[0] > 20 || nv.bar[2] > 46 || !/\d:\d\d [AP]M/.test(nv.clock)) fail(`${tag}: the nav is not a full-width menu bar with a clock (${nv.bar}, "${nv.clock}")`);
    if (nv.dead.length) fail(`${tag}: local nav links to missing sections ${nv.dead.join(', ')}`);
    if (nv.piHole > 2) fail(`${tag}: the Pi tile grid ends with a hole (${nv.piHole}px short)`);
    // 30.60.2: a sideways strip on a phone, a grid on a desktop
    if (nv.piStrip !== (w <= 760)) fail(`${tag}: the Pi tiles are ${nv.piStrip ? '' : 'not '}a sideways strip`);
    await page.close();
  }
  // 6b. 30.12.3: on a big screen every part fills the window, fits in it, and a scroll lands on it; the film is never cut at its left
  for (const [w, h] of [[1440, 900], [1136, 1158]]) {
    const page = await browser.newPage({ viewport: { width: w, height: h } });
    await page.goto(url, { waitUntil: 'load' });
    await page.waitForTimeout(500);
    const v = await page.evaluate(() => ({
      snap: getComputedStyle(document.documentElement).scrollSnapType,
      parts: [...document.querySelectorAll('header.hero, main > section')].map(e => [e.id || e.className.split(' ')[0], Math.round(e.getBoundingClientRect().height), getComputedStyle(e).scrollSnapAlign]),
      film: Math.round(document.querySelector('.hero-shot').getBoundingClientRect().left),
      fade: getComputedStyle(document.querySelector('.hero-shot')).maskImage, tall: innerWidth / innerHeight < 1.84,
    }));
    if (!/y mandatory/.test(v.snap)) fail(`${w}x${h}: scrolling does not go from part to part (${v.snap})`);
    for (const [n, tall, align] of v.parts) if (tall < h - 1 || tall > h + 40 || !/start/.test(align)) fail(`${w}x${h}: "${n}" does not fill the window (${tall}px of ${h}, ${align})`);
    if (v.film < -1) fail(`${w}x${h}: the hero film is cut at its left (${v.film}px)`);
    if (v.tall && v.fade !== 'none') fail(`${w}x${h}: a fade runs over the hero film's top and eats the windows that start there (${v.fade})`);   // 30.16.1
    await page.mouse.move(w / 2, h / 2);
    for (const n of [1, 2]) {   // half a screen of wheel lands on a whole one
      await page.mouse.wheel(0, h * 0.6); await page.waitForTimeout(1300);
      const y = await page.evaluate(() => Math.round(scrollY));
      if (Math.abs(y - n * h) > 2) fail(`${w}x${h}: scroll ${n} stops at ${y}px and not on part ${n + 1} (${n * h}px)`);
    }
    await page.close();
  }
  // 6c. 30.15.1: on a phone Samantha's clip is the tall one, her words under her face; the wide one is 130 px high there
  {
    const page = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true });
    await page.goto(url, { waitUntil: 'load' });
    const c = await page.evaluate(() => { const v = document.querySelector('.sam-grid video'), r = v.getBoundingClientRect(); return [v.getAttribute('src'), v.getAttribute('poster'), Math.round(r.width), Math.round(r.height)]; });
    if (c[0] !== 'samantha-offline-phone.mp4' || c[1] !== 'samantha-offline-phone.webp' || c[3] < c[2]) fail(`phone: Samantha's clip is ${c}`);
    await page.close();
  }
  // 6d. 30.15.2: scrolled past before the hero's film has loaded, the clips below still play; its broken-off play() used to hold them all
  {
    const page = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true });
    await page.route('**/hero/*.mp4*', () => {});   // a film that never arrives
    await page.goto(url, { waitUntil: 'load' });
    await page.waitForTimeout(500);
    for (const q of ['.sam-grid video', 'video[src*=blackcomb]']) {
      await page.evaluate((s) => document.querySelector(s).scrollIntoView({ block: 'center' }), q);
      const ok = await page.waitForFunction((s) => { const v = document.querySelector(s); return !v.paused && v.currentTime > 0; }, q, { timeout: 8000 }).then(() => true, () => false);
      if (!ok) fail(`phone: ${q} does not play once the hero is scrolled past`);
    }
    await page.close();
  }
  // 7. Portfolio on a phone: his face fills the stage right down to the composer,
  //    no black band between them (the OS's 430:760 letterbox left ~80px of it).
  {
    const page = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true });
    await page.goto(url + '?full&portfolio', { waitUntil: 'load' });
    await page.waitForTimeout(1500);
    const g = await page.evaluate(() => {
      const st = document.getElementById('stage-wrap').getBoundingClientRect();
      const co = document.getElementById('demo-composer').getBoundingClientRect();
      return { stageBottom: st.bottom, composerTop: co.top, w: st.width };
    });
    if (g.composerTop - g.stageBottom > 20) fail(`portfolio phone: ${Math.round(g.composerTop - g.stageBottom)}px black band between the face and the composer`);
    if (g.w < 389) fail(`portfolio phone: stage is ${g.w}px wide, not the full 390`);
    await page.close();
  }
  if (!process.exitCode) console.log('PASS: benchmark labels clear, one app count, desktop link styled, sections visible on load');
} finally {
  await browser.close();
  server.close();
}
