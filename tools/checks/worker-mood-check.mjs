#!/usr/bin/env node
// 30.30.0: the Worker's /api/mood, which Epiphany's fear and greed gauge (user/epiphany.c) reads. The gauge had shown a
// fixed 62 since the app arrived. With the real app's feed mocked: a score comes through rounded, anything that is not
// a number from 0 to 100 is "have 0", and so is a failed or thrown fetch. Also reads the card's source: the words come
// from the real app's bounds and the fixed 62 is only the labelled sample.
import { readFileSync } from "node:fs";
import { moodWire, handleMood } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
check("a score", moodWire({score: 55, rating: "neutral"}) === "have 1\nmood 55\n");
check("rounded", moodWire({score: 31.6}) === "have 1\nmood 32\n");
check("the ends", moodWire({score: 0}) === "have 1\nmood 0\n" && moodWire({score: 100}) === "have 1\nmood 100\n");
for (const bad of [{}, null, {score: "55"}, {score: -1}, {score: 101}, {score: NaN}, {score: null}, {error: "x"}])
  check(`refused ${JSON.stringify(bad)}`, moodWire(bad) === "have 0\n");
let asked = "";
globalThis.fetch = async (u) => { asked = String(u); return new Response(JSON.stringify({score: 18, rating: "extreme fear"})); };
check("the route reads the real app's feed", await (await handleMood()).text() === "have 1\nmood 18\n" && asked === "https://epiphany.jaybulb.com/api/fear-greed", asked);
globalThis.fetch = async () => new Response("no", {status: 502});
check("a failed feed is have 0", await (await handleMood()).text() === "have 0\n");
globalThis.fetch = async () => { throw new Error("down"); };
check("a thrown fetch is have 0", await (await handleMood()).text() === "have 0\n");
globalThis.fetch = async () => new Response("<html>");
check("a reply that is not JSON is have 0", await (await handleMood()).text() === "have 0\n");
const w = readFileSync(new URL("../../worker.js", import.meta.url), "utf8");
check("both routes answer /api/mood", (w.match(/pathname === "\/api\/mood"\) return handleMood\(\)/g) || []).length === 2);
const c = readFileSync(new URL("../../user/epiphany.c", import.meta.url), "utf8");
check("the card works the words out by the real app's bounds", c.includes('v < 25 ? "Extreme fear" : v < 45 ? "Fear" : v <= 55 ? "Neutral" : v < 75 ? "Greed" : "Extreme greed"'));
check("no fixed score is drawn", !c.includes("fg = 62") && !c.includes('"  Greed"') && c.includes("fg = mood"));
check("the sample is labelled until the live score is in", c.includes('if (!mood_live) right("sample"'));
check("a score out of range is refused on the card", c.includes("have != 1 || v < 0 || v > 100"));
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/mood carries the real app's score and the card draws it");
