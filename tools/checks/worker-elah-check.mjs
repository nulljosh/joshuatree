#!/usr/bin/env node
// 30.45.0: the Worker's /api/elah, which Elah on the Pi (user/elah.c) fetches a Bible through. With the real app's file mocked:
// the pieces join back into it byte for byte, each under the whole's size and small enough for a Pi's call, a name or a place
// that is not one never leaves the Worker, and a page or a failure where the file should be is 502.
import { readFileSync } from "node:fs";
import { handleElah, handleElahPlate, ELAH_STEP } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const file = Buffer.from('[{"name":"Genesis","chapters":[["' + "In the beginning\u2014 ".repeat(9000) + '"]]}]');
let asked = [];
globalThis.fetch = async (u) => { asked.push(String(u)); return new Response(file); };
const go = (q) => handleElah(new URL("https://x/api/elah?" + q));
const parts = [];
for (let o = 0; o < file.length; o += ELAH_STEP) {
  const b = Buffer.from(await (await go("v=kjv&o=" + o)).arrayBuffer()), head = `size ${file.length}\n`;
  check(`the piece at ${o} says the whole's size and fits a call`, b.subarray(0, head.length).toString() === head && b.length <= 65536, b.length);
  parts.push(b.subarray(head.length));
}
check("the pieces are the file, byte for byte", parts.length > 2 && Buffer.concat(parts).equals(file), parts.length);
check("it asks the real app", asked.every(u => u === "https://elah.jaybulb.com/v/kjv.json"), asked[0]);
check("past the end is 400", (await go("v=kjv&o=" + ELAH_STEP * 100)).status === 400);
asked = [];
for (const q of ["", "v=kjv", "o=0", "v=niv&o=0", "v=../x&o=0", "v=KJV&o=0", "v=kjv&o=1", "v=kjv&o=-60000", "v=kjv&o=6e4", "v=kjv&o=600000000000"]) check(`refused ${q}`, (await go(q)).status === 400);
check("and none of those left the Worker", asked.length === 0, asked);
for (const f of [async () => new Response("no", {status: 503}), async () => { throw new Error("down"); }, async () => new Response("<!doctype html>"), async () => new Response("")]) { globalThis.fetch = f; check("a failed file is 502", (await go("v=bsb&o=0")).status === 502); }
check("both routes answer", (readFileSync(new URL("../../worker.js", import.meta.url), "utf8").match(/pathname === "\/api\/elah"\) return handleElah\(/g) || []).length === 2);
// The engravings: only a plate's own id leaves, and it comes back made small, on black.
asked = []; globalThis.fetch = async (u) => { asked.push(String(u)); return new Response("png"); };
let how; const IMAGES = { input: () => ({ transform(t) { how = t; return this; }, output() { return this; }, response: () => new Response("jpg") }) };
const plate = (id) => handleElahPlate(new URL("https://x/api/elah/plate?id=" + id), { IMAGES });
check("an engraving is the app's own file, small and on black", await (await plate("041a")).text() === "jpg" && asked[0] === "https://elah.jaybulb.com/v/plates/plate-041a.png" && how.width === 480 && how.background === "#000000", asked);
asked = [];
for (const id of ["", "1", "0001", "../a", "001.png"]) check(`refused plate ${id}`, (await plate(id)).status === 400);
check("and none of those left the Worker either", asked.length === 0, asked);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/elah hands the real app's Bibles out in pieces that join back into the same bytes");

// 30.69.0: worker.js routes twice (the guest's own fetch, and the site's address the Pi calls). A route in only the
// first answered 404 live (/api/elah/plate, 30.68.0).
const source = (await import("node:fs")).readFileSync(new URL("../../worker.js", import.meta.url), "utf8");
const routes = (name) => [...source.matchAll(new RegExp(name + '\\.pathname === "(/api/[^"]+)"', "g"))].map((m) => m[1]);
const lost = routes("targetUrl").filter((r) => !routes("url").includes(r));
if (lost.length) { console.log("FAIL: the site does not route " + lost.join(", ")); process.exit(1); }
console.log("PASS: every guest route is routed at the site's address too");
