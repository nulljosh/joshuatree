#!/usr/bin/env node
// "Ask her" on the landing page: the worker's /api/ask bounds the question, limits per address, sends only its own
// prompt plus the question, and the page shows the answer as text. No network and no model: both are stood in.
import fs from 'node:fs';
import { chromium } from 'playwright';
const fail = (m) => { console.log('FAIL: ' + m); process.exit(1); };
const src = fs.readFileSync(new URL('../../worker.js', import.meta.url), 'utf8');
const worker = (await import('data:text/javascript,' + encodeURIComponent(src))).default;
let sent, allow = true;
const env = { AI: { run: async (m, a) => { sent = a; return { response: ' <b>Yes.</b> ' }; } }, DAVEY_RATE_LIMITER: { limit: async () => ({ success: allow }) } };
const ask = (q, e = env, method = 'GET') => worker.fetch(new Request('https://x.test/api/ask?q=' + encodeURIComponent(q), { method }), e, {});
const good = await ask('is it free?');
if (good.status !== 200 || await good.text() !== '<b>Yes.</b>' || sent.messages.length !== 2 || sent.messages[1].content !== 'is it free?') fail('a question is not answered');
for (const [r, want] of [[await ask(''), 400], [await ask('x'.repeat(201)), 400], [await ask('a', env, 'POST'), 405], [await ask('a', {}), 503]]) if (r.status !== want) fail(`expected ${want}, got ${r.status}`);
allow = false; if ((await ask('a')).status !== 429) fail('no limit');

const html = fs.readFileSync(new URL('../../landing/index.html', import.meta.url), 'utf8');
const browser = await chromium.launch();
const page = await browser.newPage();
await page.route('**/*', (r) => {
  const u = new URL(r.request().url());
  if (u.pathname === '/') return r.fulfill({ contentType: 'text/html', body: html });
  if (u.pathname === '/api/ask') return r.fulfill({ contentType: 'text/plain', body: '<b>Yes.</b>' });
  return r.abort();
});
await page.goto('http://x.test/', { waitUntil: 'domcontentloaded' });
await page.fill('#sam-ask input', 'is it free?');
await page.press('#sam-ask input', 'Enter');
await page.waitForFunction(() => document.getElementById('sam-answer').textContent === '<b>Yes.</b>', null, { timeout: 5000 }).catch(() => fail('the page does not show the answer as text'));
await browser.close();
console.log('PASS: Ask her answers, is bounded and limited, and shows the answer as text');
