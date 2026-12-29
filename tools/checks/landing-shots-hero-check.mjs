// 4.22.0, Joshua's ask: "Remove the demo from the landing page. Just show
// screenshots of all use cases." The default page opens on the desktop shot
// and loads no v86 at all; the live demo is one click away at ?demo, where
// the page is exactly what it was before.
//
// 26.27.1: and the screenshots became one film behind the headline. Fails if the default view shows #demo-frame, requests
// libv86.js or embed.js, has no hero still or film, or the film does not start by itself, say which app is up, stop on the
// button and stay still under reduced motion; or if ?demo stops loading embed.js and showing #v86-embed, or loads the film.
import { chromium } from 'playwright';
import { createServer } from 'http';
import { readFile } from 'fs/promises';
import { extname, join } from 'path';

const ROOT = new URL('../../landing/', import.meta.url).pathname;
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.svg': 'image/svg+xml',
                '.wasm': 'application/wasm', '.png': 'image/png', '.webp': 'image/webp', '.txt': 'text/plain', '.mp4': 'video/mp4' };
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
const browser = await chromium.launch(process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : {});
try {
  for (const [mode, q] of [['default', ''], ['demo', '?demo']]) {
    const page = await browser.newPage({ viewport: { width: 1280, height: 800 } });
    const asked = [];
    page.on('request', r => asked.push(r.url()));
    await page.addInitScript(() => localStorage.setItem('jt-built', '1'));   // the build over the hero holds the film: landing-build-film-check.mjs is its check
    await page.goto(url + q, { waitUntil: 'load' });
    const v86 = asked.some(u => /libv86\.js|embed\.js/.test(u));
    const s = await page.evaluate(() => {
      const shown = (sel) => { const e = document.querySelector(sel); return !!e && getComputedStyle(e).display !== 'none' && e.getBoundingClientRect().height > 0; };
      return { frame: shown('#demo-frame'), embed: shown('#v86-embed'), hero: shown('.hero-shot img'),
               film: !!document.querySelector('#hero-film') };
    });
    console.log(`${mode}: demo-frame=${s.frame} hero=${s.hero} v86=${v86}`);
    if (mode === 'default') {
      if (s.frame) fail('the default page still shows the demo');
      if (v86) fail('the default page loads libv86.js or embed.js');
      if (!s.hero) fail('the default page has no desktop shot hero');
      if (!s.film) { fail('the default page has no hero film'); await page.close(); continue; }
      // Playwright's Chromium has no H.264, so the film is asked for and then driven by hand: the cues and the button are what is checked.
      const want = await page.waitForFunction(() => document.getElementById('hero-film').src, null, { timeout: 8000 }).then(h => h.jsonValue()).catch(() => '');
      if (!/hero\/demo\.mp4/.test(want)) fail('the film never loads by itself: ' + want);
      const said = await page.evaluate(() => {
        const v = document.getElementById('hero-film'), cues = JSON.parse(v.dataset.cues), out = [];
        for (const c of [cues[0], cues[cues.length - 1]]) { Object.defineProperty(v, 'currentTime', { configurable: true, value: c[0] + .5 }); v.dispatchEvent(new Event('timeupdate')); out.push([c[1], document.getElementById('kernel-version').textContent]); }
        return out;
      });
      for (const [cue, shown] of said) if (cue !== shown) fail(`the prompt says "${shown}" while the film shows "${cue}"`);
      if (!await page.evaluate(() => { const b = document.getElementById('hero-pause'), was = b.getAttribute('aria-label'); b.click(); return !b.hidden && b.getAttribute('aria-label') !== was; })) fail('the film has no working pause button');
      const still = await browser.newPage({ viewport: { width: 1280, height: 800 }, reducedMotion: 'reduce' }); await still.goto(url, { waitUntil: 'load' }); await still.waitForTimeout(800);
      if (await still.evaluate(() => !!document.getElementById('hero-film').src)) fail('reduced motion still loads the film');
      if (await still.evaluate(() => document.getElementById('hero-pause').getAttribute('aria-label')) !== 'Play the film') fail('reduced motion offers no Play button');
      await still.close();
    } else {
      if (!s.embed) fail('?demo does not show #v86-embed');
      if (!asked.some(u => /embed\.js/.test(u))) fail('?demo does not load embed.js');
      if (s.hero) fail('?demo still shows the screenshot hero');
      if (asked.some(u => /hero\/demo/.test(u))) fail('?demo loads the hero film');
    }
    await page.close();
  }
} finally {
  await browser.close();
  server.close();
}
if (!process.exitCode) console.log(`PASS: one film by default, live demo at ?demo`);
