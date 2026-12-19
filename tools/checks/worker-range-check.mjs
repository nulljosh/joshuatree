#!/usr/bin/env node
// The films answer byte ranges (26.27.2): Safari and iPhones need them to seek, and a film that loops seeks to its start.
// Runs worker.js's own fetch under Node with an asset host that ignores Range, as Cloudflare's does, and gives no length, sending the real
// hero film in small chunks. Discriminating: drop the .mp4 line from worker.js's fetch and every range fails; drop
// run_worker_first from wrangler.toml and the last line fails (the asset would answer before the Worker runs).
import { readFileSync } from "node:fs";
import worker from "../../worker.js";
const root = new URL("../../", import.meta.url), film = readFileSync(new URL("landing/hero/demo-phone.mp4", root)), fails = [];
const env = { ASSETS: { fetch: async (r) => new URL(r.url).pathname !== "/hero/demo-phone.mp4" ? new Response("no", { status: 404 }) :
  new Response(r.method === "HEAD" ? null : new ReadableStream({ start(c) { for (let i = 0; i < film.length; i += 65000) c.enqueue(new Uint8Array(film.subarray(i, i + 65000))); c.close(); } }),
    { headers: { "content-type": "video/mp4", etag: '"a"' } }) } };
const ask = (headers = {}, path = "/hero/demo-phone.mp4?v=1", method = "GET") => worker.fetch(new Request("https://joshuatree.jaybulb.com" + path, { headers, method }), env);
const check = (name, ok) => { console.log((ok ? "  ok: " : "  FAIL: ") + name); if (!ok) fails.push(name); };
const n = film.length;
for (const [range, a, b] of [["bytes=0-1", 0, 1], ["bytes=64990-130010", 64990, 130010], [`bytes=${n - 500}-`, n - 500, n - 1], ["bytes=-100", n - 100, n - 1], [`bytes=0-${n * 2}`, 0, n - 1]]) {
  const r = await ask({ range }), got = Buffer.from(await r.arrayBuffer());
  check(`${range} is those bytes`, r.status === 206 && r.headers.get("content-range") === `bytes ${a}-${b}/${n}` && r.headers.get("content-length") === String(b - a + 1) && got.equals(film.subarray(a, b + 1)));
}
let r = await ask(); check("no range: the whole film, and it says it takes ranges", r.status === 200 && r.headers.get("accept-ranges") === "bytes" && Buffer.from(await r.arrayBuffer()).equals(film));
r = await ask({ range: `bytes=${n}-` }); check("a range past the end is refused", r.status === 416 && r.headers.get("content-range") === `bytes */${n}`);
r = await ask({ range: "bytes=0-1", "if-range": '"old"' }); check("another version's range gets the whole film", r.status === 200);
r = await ask({ range: "bytes=0-1" }, undefined, "HEAD"); check("HEAD has the range's headers", r.status === 206 && r.headers.get("content-length") === "2");
r = await ask({}, "/hero/none.mp4"); check("a missing film is still a 404", r.status === 404);
check("wrangler.toml sends .mp4 to the Worker first", /^run_worker_first = \["\/\*\.mp4"\]/m.test(readFileSync(new URL("wrangler.toml", root), "utf8")));
if (fails.length) { console.log("FAIL: " + fails.join("; ")); process.exit(1); }
console.log("PASS: the films answer byte ranges, so they seek and start over in Safari and on iPhones");
