#!/usr/bin/env node
// 30.47.0: the Worker's /api/cartons, which Cartons on the Pi (user/cartons.c) reads. With the real app's route and the edge cache mocked:
// the first ask says "wait" at once and starts one reading, asks while it runs start no other, the answer is then there as plain rows, a
// number UPS cannot find is "none", anything else that goes wrong is "down", and only a real UPS number is ever looked up.
import { readFileSync } from "node:fs";
import { handleCartons } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const kept = new Map(), age = {};
globalThis.caches = {default: {match: async k => kept.has(k) ? new Response(kept.get(k)) : undefined, put: async (k, r) => { age[k] = r.headers.get("Cache-Control"); kept.set(k, await r.text()); }}};
let asks = [], reply, going = [];
globalThis.fetch = async u => { asks.push(String(u)); await new Promise(r => setTimeout(r, 20)); return reply(); };
const ctx = {waitUntil: p => going.push(p)}, N = "1Z999AA10123456784";
const ask = async (n = N) => { const r = await handleCartons(new URL("https://x/api/cartons?n=" + encodeURIComponent(n)), ctx); return r.ok ? r.text() : r.status; };
const fresh = async (f) => { kept.clear(); reply = f; await ask(); await Promise.all(going); return ask(); };
const good = {number: N, delivered: false, etaDate: "2026-12-29", status: "On the Way", lastLocation: "Montr\u00e9al|QC\ns 1", service: "UPS Express Saver\u00ae", shipTo: "VANCOUVER CA", steps: [{name: "Label Created", state: "completed"}, {name: "On the Way", state: "active"}, {name: "Delivery", state: "inactive"}]};
reply = () => Response.json(good);
const first = await Promise.all([ask(), ask().then(() => ask())]), n1 = asks.length;
check("the first ask says wait at once", first[0] === "have 1\nwait\n" && first[1] === "have 1\nwait\n", first);
await Promise.all(going); const text = await ask(), lines = text.split("\n");
check("then the answer is there, and asks in between started no reading of their own", n1 <= 2 && asks.length === n1 && asks[0] === "https://cartons.jaybulb.com/api/track/" + N, asks);
check("as plain rows, a pipe or a newline making no new field", lines[1].startsWith(`s 0|${Date.UTC(2026, 11, 29) / 864e5}|Tuesday, December 29|On the Way|Montreal/QC s 1|UPS Express Saver`) && lines[1].split("|").length === 7 && lines.slice(2).join() === "p 2|Label Created,p 1|On the Way,p 0|Delivery,", lines);
check("ASCII only, and kept fifteen minutes", /^[\x20-\x7e\n]*$/.test(text) && Object.values(age).at(-1) === "max-age=900", age);
check("no date yet is day 0", (await fresh(() => Response.json({...good, etaDate: null}))).startsWith("have 1\ns 0|0||On the Way|"));
check("a number UPS cannot find is none", await fresh(() => new Response("{}", {status: 404})) === "have 1\nnone\n");
for (const [what, f] of [["an error", () => new Response("", {status: 502})], ["a page", () => new Response("<html>")], ["another number's answer", () => Response.json({...good, number: "1Z999AA10000000001"})], ["no network", () => { throw new Error("down"); }]])
  check(what + " is down", await fresh(f) === "have 1\ndown\n");
const big = await fresh(() => Response.json({...good, status: "x".repeat(9000), lastLocation: {a: 1}, steps: Array(99).fill({name: "y".repeat(999), state: "active"})}));
check("a flood is cut under the Pi's 2 KB", big.length < 1000 && (big.match(/^p /gm) || []).length === 8, big.length);
asks = []; const bad = await Promise.all(["", "1Z", "1z999aa10123456784", N + "9", "../../x", "1Z999AA1012345678/"].map(ask));
check("anything but a UPS number is 400 and looks nothing up", bad.every(s => s === 400) && !asks.length, bad);
check("both routes answer", (readFileSync(new URL("../../worker.js", import.meta.url), "utf8").match(/pathname === "\/api\/cartons"\) return handleCartons\((targetUrl|url), ctx\)/g) || []).length === 2);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/cartons answers at once, reads UPS once and sends plain rows");
