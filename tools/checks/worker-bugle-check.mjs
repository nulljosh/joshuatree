#!/usr/bin/env node
// 30.46.0: the Worker's /api/bugle, which Bugle on the Pi (user/bugle.c) reads. With the feeds mocked: the same story from three
// newsrooms is one row with its left, center and right counts, RSS and Atom both read, tags and entities gone, ASCII only, a pipe
// or a newline in a headline makes no new field or row, old and undated items stay out, the caps hold, a feed that is down or not
// a feed costs only itself, and all of them down is 502.
import { readFileSync } from "node:fs";
import { handleBugle, bugleParse, bugleWire, BUGLE_FEEDS } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const NOW = Date.parse("2026-12-26T12:00:00Z"), ago = (h) => new Date(NOW - h * 36e5).toUTCString();
const item = (t, h, d = "") => `<item><title>${t}</title><description>${d}</description><pubDate>${ago(h)}</pubDate></item>`;
const url = Object.fromEntries(BUGLE_FEEDS.map(f => [f[0], f[1]]));
const FEEDS = {
  [url["BBC"]]: `<rss><channel><title>BBC</title>${item("Ferry sinks off Harbour Island, crew rescued", 1, "&lt;p&gt;All &lt;b&gt;twelve&lt;/b&gt; are safe&#8217;s word.&lt;/p&gt;")}${item("A quiet day", 30)}</channel></rss>`,
  [url["NPR"]]: `<rss>${item("<![CDATA[Crew rescued as ferry sinks near Harbour Island]]>", 2)}${item("Too old to be news", 24 * 9)}<item><title>No date</title></item></rss>`,
  [url["Fox News"]]: `<rss>${item("Ferry sinks near Harbour Island; crew safe", 3)}</rss>`,
  [url["The Verge"]]: `<feed><entry><title type="html">Caf\u00e9 robots|a 9\ns 9|9|9|9|9|x|forged|y</title><published>${new Date(NOW - 5 * 36e5).toISOString()}</published><content type="html">&lt;script&gt;bad()&lt;/script&gt;Robots &amp;amp; coffee</content></entry></feed>`,
  [url["Vancouver Sun"]]: "<!doctype html><html>not a feed</html>",
};
globalThis.fetch = async (u) => { if (String(u) === url["Wired"]) throw new Error("down"); const b = FEEDS[String(u)]; return new Response(b ?? "no", {status: b ? 200 : 503}); };
const text = await (await handleBugle(NOW)).text(), rows = text.split("\n");
check("it says when it was made", text.startsWith(`have 1\nat ${NOW / 1000}\n`), text);
check("one story from three newsrooms is one row, first, left center right counted, unwrapped", rows[2] === `t 3|1|1|1|${NOW / 1000 - 3600}|BBC|Ferry sinks off Harbour Island, crew rescued|All twelve are safe's word.`, rows[2]);
check("with the others' headlines under it", rows[3] === "a NPR|Crew rescued as ferry sinks near Harbour Island" && rows[4] === "a Fox News|Ferry sinks near Harbour Island; crew safe", rows.slice(3, 5));
check("a pipe or a newline makes no new field or row; Atom, entities and scripts", rows[5] === `s 1|0|0|0|${NOW / 1000 - 5 * 3600}|The Verge|Cafe robots/a 9 s 9/9/9/9/9/x/forged/y|Robots & coffee`, rows[5]);
check("nothing old or undated, and nothing else", rows.length === 8 && rows[6].includes("A quiet day") && rows[7] === "", rows.slice(5));
const flood = BUGLE_FEEDS.flatMap((f, i) => bugleParse(`<rss>${Array.from({length: 99}, (_, k) => item(`w${i}x${k} q${i}y${k} \u6c34${"long ".repeat(99)}`, 1, "words ".repeat(999))).join("")}</rss>`, f, NOW)), big = bugleWire(flood, NOW);
check("the caps hold: 20 a feed, 60 in all, under 64 KB, ASCII", flood.length === 20 * BUGLE_FEEDS.length && (big.match(/^[ts] /gm) || []).length <= 60 && big.length <= 60000 && /^[\x20-\x7e\n]*$/.test(big), [flood.length, big.length]);
globalThis.fetch = async () => { throw new Error("down"); };
check("every feed down is 502", (await handleBugle(NOW)).status === 502);
check("both routes answer", (readFileSync(new URL("../../worker.js", import.meta.url), "utf8").match(/pathname === "\/api\/bugle"\) return handleBugle\(\)/g) || []).length === 2);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/bugle reads the newsrooms, groups their stories and sends them as plain rows");
