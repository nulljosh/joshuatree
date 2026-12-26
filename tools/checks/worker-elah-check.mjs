#!/usr/bin/env node
// 30.45.0: the Worker's /api/elah, which Elah on the Pi (user/elah.c) fetches a Bible through. With the real app's file mocked:
// the pieces join back into it byte for byte, each under the whole's size and small enough for a Pi's call, a name or a place
// that is not one never leaves the Worker, and a page or a failure where the file should be is 502.
import { readFileSync } from "node:fs";
import { handleElah, ELAH_STEP } from "../../worker.js";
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
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/elah hands the real app's Bibles out in pieces that join back into the same bytes");
