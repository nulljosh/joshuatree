#!/usr/bin/env node
// 30.42.0: the Worker's /api/eponym, which Eponym on the Pi (user/eponym.c) reads. With the real app's API mocked: meanings and
// old forms come through in order, ASCII only, a pipe or a newline in a field cannot make a second one, the caps hold, a word it
// does not have is "have 0", a failed feed is 502, and a word that is not one never leaves the Worker.
import { readFileSync } from "node:fs";
import { eponymText, eponymWire, handleEponym } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const WATER = {word: "water", definitions: [{pos: "Noun", definitions: ["A clear liquid.", "A serving of it.", "Three", "a fourth, cut"]}, {pos: "Verb", definitions: ["To wet."]}],
  etymology: [{relation: "inherited", langCode: "ang", ancestor: "w\u00e6ter"}, {relation: "inherited", langCode: "gem-pro", ancestor: "*wat\u014dr"}, {relation: "borrowed", langCode: "grc", ancestor: "\u1f55\u03b4\u03c9\u03c1"}, {relation: "derived", langCode: "ru", ancestor: "\u0432\u043e\u0434\u0430"}]};
const want = "have 1\nword water\nd Noun|A clear liquid.\nd Noun|A serving of it.\nd Noun|Three\nd Verb|To wet.\no Old English|waeter|inherited\no Proto-Germanic|*wator|inherited\no Ancient Greek|ydor|borrowed\n";
check("a word's meanings and old forms, spelled in ASCII, one it cannot spell left out", eponymWire(WATER) === want, eponymWire(WATER));
const bad = eponymWire({word: "x", definitions: [{pos: "No|un\n", definitions: ["a|b\nd Verb|forged"]}], etymology: [{langCode: "la", ancestor: "a|b\no x", relation: "evil|"}]});
check("a pipe or a newline makes no new field or row", bad.split("\n").length === 5 && bad.split("\n").slice(2, 4).join("").split("|").length === 4 && !/evil/.test(bad), bad);
const big = eponymWire({word: "w".repeat(99), definitions: Array.from({length: 20}, () => ({pos: "Noun", definitions: Array(9).fill("long ".repeat(99))})), etymology: Array(40).fill({langCode: "la", ancestor: "aqua", relation: "derived"})});
check("the caps hold", big.length < 3000 && big.match(/^d /gm).length === 8 && big.match(/^o /gm).length === 10, big.length);
for (const v of [null, {}, {word: "zzz", definitions: [], etymology: []}, {word: 5}]) check(`have 0 for ${JSON.stringify(v)}`, eponymWire(v) === "have 0\n");
check("only ASCII comes out", /^[\x20-\x7e]*$/.test(eponymText("\u0432\u043e\u0434\u0430 \u6c34 \u0000\u001b[31m caf\u00e9", 99)));
let asked = [];
globalThis.fetch = async (u) => { asked.push(String(u)); return Response.json(WATER); };
const go = (w) => handleEponym(new URL("https://x/api/eponym?w=" + w));
check("the route asks the real app", await (await go("Water")).text() === want && asked[0] === "https://eponym.jaybulb.com/api/word/water", asked);
await go("ice+cream"); check("two words", asked[1].endsWith("/ice%20cream"), asked);
asked = [];
for (const w of ["", "..%2F..%2Fmcp", "a%0Ab", "a%7Cb", "9", "a".repeat(41), "%C3%A9"]) check(`refused ${w.slice(0, 20)}`, (await go(w)).status === 400);
check("and none of those left the Worker", asked.length === 0, asked);
for (const f of [async () => new Response("no", {status: 503}), async () => { throw new Error("down"); }, async () => new Response("<html>")]) { globalThis.fetch = f; check("a failed feed is 502", (await go("water")).status === 502); }
check("both routes answer", (readFileSync(new URL("../../worker.js", import.meta.url), "utf8").match(/pathname === "\/api\/eponym"\) return handleEponym\(/g) || []).length === 2);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/eponym carries a word's meanings and origins from the real app, in ASCII");
