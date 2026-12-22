#!/usr/bin/env node
// 30.29.0: the Worker's /api/deals, Scrounger's live list (user/curbfind.c). Scrounger's ranked search grew to about
// nine seconds, past the eight this waited: the fetch threw, nothing caught it and the route answered 500, so the app
// fell back to its samples. With the search and the cache mocked: a search that throws or refuses is a 502 and never a
// throw, the wait is long enough, a good list is kept and served again without a second search, an old list is served
// at once and ranked again behind the answer (once, not once per asker), and an unknown city falls back to Vancouver.
import { handleDeals } from "../../worker.js";

let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const store = new Map();
globalThis.caches = { default: {
  async match(req) { const hit = store.get(req.url); return hit ? new Response(hit.body, { headers: hit.headers }) : undefined; },
  async put(req, res) { store.set(req.url, { body: await res.text(), headers: Object.fromEntries(res.headers) }); },
} };
const item = (title, price, dealScore, location = "Kitsilano") => ({ title, price, dealScore, location });
const good = { items: [item("Road bike | 54 cm", 120, 0.83), item("Free couch", 0, 0.9), item("Desk", 40, 0.5, "caf\u00e9 strip"),
  ...Array.from({ length: 20 }, (_, i) => item("Thing " + i, 30 + i, 0.4)), item("No score", 60, undefined)] };
let calls = [], mode = "good";
globalThis.fetch = async url => {
  const city = new URL(String(url)).searchParams.get("city"); calls.push(city);
  if (mode === "throw") throw new DOMException("The operation was aborted due to timeout", "TimeoutError");
  if (mode === "refuse") return new Response("no", { status: 502 });
  if (mode === "junk") return new Response("<html>", { status: 200 });
  if (mode === "onlyvancouver" && city !== "vancouver") return new Response("{}", { status: 404 });
  return new Response(JSON.stringify(good));
};
const ask = async (city, ctx) => { const res = await handleDeals({ cf: { city } }, ctx); return { status: res.status, text: await res.text() }; };
const ctxOf = () => { const jobs = []; return { jobs, waitUntil(p) { jobs.push(p); } }; };

// 1. the bug: a search that times out must be an answer, not a throw
mode = "throw";
let r, threw = false;
try { r = await ask("Vancouver", ctxOf()); } catch { threw = true; }
check("a search that times out is a 502, never a throw", !threw && r?.status === 502 && r.text === "", [threw, r]);
mode = "refuse"; r = await ask("Vancouver", ctxOf());
check("a search that refuses is a 502", r.status === 502);
mode = "junk"; threw = false;
try { r = await ask("Vancouver", ctxOf()); } catch { threw = true; }
check("a reply that is not JSON is a 502", !threw && r.status === 502);
check("nothing was kept from the failures", store.size === 0, [...store.keys()]);

// 2. a good list: the wire, kept, and not searched for again
mode = "good"; calls = [];
let ctx = ctxOf(); r = await ask("Vancouver", ctx);
const lines = r.text.trim().split("\n");
check("the first line is the city, then score|price|neighbourhood|title rows", r.status === 200 && lines[0] === "Vancouver" && lines[1] === "8|$120|Kitsilano|Road bike   54 cm", lines.slice(0, 3));
check("free and cheap things are left out, and 14 rows at most", lines.length === 15 && !r.text.includes("Free couch"), lines.length);
check("a field keeps only ASCII and never a pipe", lines.every(l => /^[\x20-\x7e]*$/.test(l)) && lines.slice(1).every(l => l.split("|").length === 4), lines[2]);
check("the search runs under the Worker's waitUntil, so it is kept even if the asker gives up", ctx.jobs.length === 1);
calls = []; r = await ask("Vancouver", ctxOf());
check("asked again, the kept list is served with no second search", r.status === 200 && r.text.trim().split("\n").length === 15 && calls.length === 0, calls);
mode = "throw"; r = await ask("Vancouver", ctxOf());
check("and it is still served while Scrounger is down", r.status === 200 && calls.length === 0);

// 3. an old list: served at once, ranked again behind the answer, once
const key = [...store.keys()].find(k => k.includes("/list/vancouver"));
store.get(key).headers["x-made"] = String(Date.now() - 31 * 60 * 1000);
mode = "good"; calls = []; ctx = ctxOf(); const ctx2 = ctxOf();
r = await ask("Vancouver", ctx); const r2 = await ask("Vancouver", ctx2);
check("an old list is served at once", r.status === 200 && r2.status === 200);
await Promise.all([...ctx.jobs, ...ctx2.jobs]);
check("and ranked again behind the answer, once for two askers", calls.length === 1 && ctx.jobs.length === 1 && ctx2.jobs.length === 0, [calls, ctx.jobs.length, ctx2.jobs.length]);
check("the fresh list replaced the old one", Date.now() - Number(store.get(key).headers["x-made"]) < 5000);

// 4. a city Scrounger does not know falls back to Vancouver; the wait really is long
store.clear(); mode = "onlyvancouver"; calls = [];
r = await ask("Tofino", ctxOf());
check("an unknown city falls back to Vancouver", r.status === 200 && r.text.startsWith("Vancouver\n") && calls.join() === "tofino,vancouver", calls);
store.clear(); mode = "good"; let waited = 0; const realTimeout = AbortSignal.timeout;
AbortSignal.timeout = ms => { waited = ms; return realTimeout.call(AbortSignal, ms); };
await ask("Vancouver", ctxOf()); AbortSignal.timeout = realTimeout;
check("the search is given 20 seconds or more", waited >= 20000, waited);
r = await handleDeals({ cf: {} }); 
check("with no city and no context it still answers from the kept list", r.status === 200);

if (failures) { console.log(`FAIL: ${failures} check(s)`); process.exit(1); }
console.log("PASS: /api/deals answers a 502 when Scrounger fails, waits long enough, keeps a city's list and serves it at once, ranks an old one again behind the answer, and falls back to Vancouver");
