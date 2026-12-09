#!/usr/bin/env node
// 16.3.0: the Worker's /api/trend, which Epiphany's Autopilot tab (user/epiphany.c) reads: the one rule from
// nulljosh/epiphany, hold SSO while SPY is above its 200-day average, else BIL. With Yahoo mocked, the side, the
// average (worked out here a second way), the days on this side, the two fund quotes and the chart lines must be
// right, under the 2 KB syscall body. A short history or a failed fetch: "have 0". Flipping the comparison,
// an off-by-one average or a dropped route fails this.
import { handleTrend } from "../../worker.js";

let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const yahoo = (closes, price, prev) => ({ chart: { result: [{ meta: { regularMarketPrice: price, previousClose: prev },
  indicators: { quote: [{ close: closes }] } }] } });
function mock(spyDollars) {
  globalThis.fetch = async (url) => {
    const u = String(url);
    if (u.includes("/SPY?") && u.includes("range=2y")) return new Response(JSON.stringify(yahoo(spyDollars, spyDollars.at(-1), spyDollars.at(-2))));
    if (u.includes("/SSO?")) return new Response(JSON.stringify(yahoo([114.2], 114.2, 113.1)));
    if (u.includes("/BIL?")) return new Response(JSON.stringify(yahoo([91.55], 91.55, 91.54)));
    return new Response("no", { status: 404 });
  };
}
const read = async () => (await (await handleTrend()).text());
const parse = text => Object.fromEntries(text.trim().split("\n").map(l => { const [k, ...v] = l.split(" "); return [k, v]; }));
const avg200 = cents => Math.round(cents.slice(-200).reduce((a, b) => a + b, 0) / 200);

// 1. 290 rising days, then 10 days well under the average: hold BIL, 10 days on this side, the flip is known.
const fall = [...Array.from({ length: 290 }, (_, i) => 400 + i * 0.1), ...Array(10).fill(300)];
mock(fall);
let text = await read(), w = parse(text);
const cents = fall.map(v => Math.round(v * 100));
check("have 1", w.have?.[0] === "1", w.have);
check("spy is the last close and its 200-day average, in cents", w.spy?.[0] === "30000" && w.spy?.[1] === String(avg200(cents)), [w.spy, avg200(cents)]);
check("under the average: hold BIL", w.side?.[0] === "BIL", w.side);
check("10 trading days on this side, and the flip is inside the history", w.since?.join(" ") === "10 1", w.since);
check("the two funds' price and previous close, in cents", w.sso?.join(" ") === "11420 11310" && w.bil?.join(" ") === "9155 9154", [w.sso, w.bil]);
check("60 closes and 60 averages for the chart, the last ones matching spy", w.c?.length === 60 && w.m?.length === 60 &&
      w.c.at(-1) === w.spy[0] && w.m.at(-1) === w.spy[1], [w.c?.length, w.m?.length]);
check("every average on the chart is the 200 closes before it", w.m.every((m, j) => Number(m) === avg200(cents.slice(0, cents.length - 59 + j))));
check("under the 2 KB syscall body, printable ASCII", text.length < 2048 && [...text].every(c => c === "\n" || (c >= " " && c <= "~")), text.length);

// 2. Always rising: hold SSO, and no flip in the history, so the day count is a floor (exact 0).
const rise = Array.from({ length: 300 }, (_, i) => 400 + i * 0.5);
mock(rise);
w = parse(await read());
check("over the average: hold SSO", w.side?.[0] === "SSO", w.side);
check("no flip in the history: 101 days, exact 0", w.since?.join(" ") === "101 0", w.since);

// 3. Too short for a 200-day average, or Yahoo down: have 0.
mock(rise.slice(0, 150));
check("150 days of history: have 0", (await read()) === "have 0\n");
globalThis.fetch = async () => new Response("down", { status: 503 });
check("Yahoo down: have 0", (await read()) === "have 0\n");

if (failures) { console.log(`FAIL: ${failures} /api/trend checks failed`); process.exit(1); }
console.log("PASS: /api/trend says SSO or BIL by SPY's 200-day average, the days on that side, both funds and the chart, have 0 when it cannot");
