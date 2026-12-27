#!/usr/bin/env node
// 30.55.0: the Worker's /api/atlin, which Atlin on the Pi (user/atlin.c) reads. With Atlin's own API mocked: homes come ranked as Atlin
// ranks them, a pipe or a line end makes no new field or row, a flood is cut, and only a well formed place is ever asked about.
import { handleAtlin, atlinWire } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const home = (o, i = 1) => ({id: "cl-" + i, currency: "CAD", price: 2000, beds: 2, sqft: 800, listedDaysAgo: 4, type: "condo", source: "Craigslist", address: "1 Main St", neighborhood: "Langley", url: "https://secret.example/x", lat: 49.1, ...o});
check("a home is one row, without its link or position", atlinWire([home({})]) === "have 1\nn 2000|CAD|2|800|0|4|condo|Craigslist|1 Main St|Langley|cl-1\n", atlinWire([home({})]));
const three = atlinWire([home({price: 2000}, 1), home({price: 1500}, 2), home({price: 2500}, 3), home({price: 100, address: "Room for rent"}, 4)]).split("\n");
check("under the typical price comes first, and a room is never a find", three[1].startsWith("n 1500|CAD|2|800|14|") && three.some((l) => /^n 100\|.*\|0\|4\|condo\|Craigslist\|Room/.test(l)), three);
const forged = atlinWire([home({address: "a|b\nn 9|9", neighborhood: "c\r\nd|e", source: "x|y", type: "p\n", id: "i|d\n"})]).split("\n");
check("a pipe or a line end makes no new field or row", forged.length === 3 && forged[1].split("|").length === 11, forged);
check("no price or no address stays out", atlinWire([home({price: 0}), home({address: ""}), null, 7]) === "have 1\n" && atlinWire("x") === "have 1\n");
const big = atlinWire(Array.from({length: 200}, (_, i) => home({address: "word ".repeat(90)}, i)));
check("a flood stays at sixty and under 16 KB", (big.match(/^n /gm) || []).length === 60 && big.length < 16000 && /^[\x20-\x7e\n]*$/.test(big), big.length);
let got = [], reply = () => Response.json({listings: [home({})]});
globalThis.fetch = async (u) => { got.push(String(u)); return reply(); };
const ask = (q) => { got = []; return handleAtlin(new URL("https://x/api/atlin?" + q)); };
let r = await ask("at=49.1,-122.66&cc=CA&city=Langley&mode=rent");
check("a good place asks Atlin once, for that place", r.status === 200 && (await r.text()).includes("\nn 2000|") && got.length === 1 && got[0] === "https://atlin.jaybulb.com/api/listings?lat=49.1000&lng=-122.6600&country=CA&city=Langley&mode=rent", got);
for (const q of ["", "at=91,0&cc=CA&city=X&mode=rent", "at=1&cc=CA&city=X&mode=rent", "at=1,1&cc=ca&city=X&mode=rent", "at=1,1&cc=CA&city=X%26zillowProbe%3D1&mode=rent", "at=1,1&cc=CA&city=&mode=rent", "at=1,1&cc=CA&city=X&mode=buy"]) {
  r = await ask(q); check(`refused without asking: ${q || "nothing"}`, r.status === 400 && !got.length, [r.status, got]);
}
reply = () => new Response("no", {status: 500});
check("Atlin failing is a 502", (await ask("at=1,1&cc=CA&city=X&mode=sale")).status === 502);
if (failures) process.exit(1);
console.log("PASS: /api/atlin ranks, trims and only asks about a well formed place");
