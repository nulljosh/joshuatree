#!/usr/bin/env node
// 30.61.0: the Worker's /api/davey, which Davey on the Pi (user/davey.c) asks. With the model mocked: the reply comes back as typed
// lines only, in plain characters; prose, fences and notes are dropped; and nobody gets past the length limit or the rate limit.
import { handleDavey, daveyLines } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
check("prose, fences and notes go, the lines stay", daveyLines('Sure!\n```\n# Sign in\n"Email"\n[Go]\nNote: saves itself\n```\n') === '# Sign in\n"Email"\n[Go]', daveyLines('```\n# A\n```'));
check("curly quotes and dashes come back plain, the rest is dropped", daveyLines("# Caf\u00e9 \u2014 menu\n\u201cName\u201d \u2603") === '# Caf - menu\n"Name"', daveyLines("# Caf\u00e9 \u2014 menu\n\u201cName\u201d \u2603"));
check("a blank drawn with underscores is a field", daveyLines("# A\nEmail: ____") === '# A\n"Email"', daveyLines("# A\nEmail: ____"));
check("an answer with no title is no screen", daveyLines("I can't help with that.") === "" && daveyLines(undefined) === "");
const flood = daveyLines("# A\n" + ("x".repeat(500) + "\n").repeat(200));
check("a flood is cut to what the Pi holds", flood.split("\n").length === 40 && flood.length < 3500, flood.length);
let asked = [], allowed = true, answer = () => ({ response: "# Hello\n[Go]" });
const env = { AI: { run: async (model, input) => { asked.push([model, input]); return answer(); } }, DAVEY_RATE_LIMITER: { limit: async () => ({ success: allowed }) } };
const ask = (q, e = env, method = "GET") => handleDavey(new URL("https://x/api/davey" + q), new Request("https://x/api/davey" + q, { method }), e);
let r = await ask("?q=a+hello+screen");
check("the words reach the model as the person's turn, under Davey's rules", r.status === 200 && (await r.text()) === "# Hello\n[Go]" && asked.length === 1 && asked[0][1].messages[1].content === "a hello screen" && asked[0][1].messages[0].content.includes("# Title"), asked);
for (const q of ["", "?q=", "?q=" + "a".repeat(121)]) { asked = []; r = await ask(q); check(`refused without asking: ${q.length} characters of query`, r.status === 400 && !asked.length, r.status); }
asked = []; allowed = false; r = await ask("?q=x"); check("over the limit is a 429, and the model is not asked", r.status === 429 && !asked.length, r.status); allowed = true;
for (const [name, e] of [["no limiter", { AI: env.AI }], ["no model", { DAVEY_RATE_LIMITER: env.DAVEY_RATE_LIMITER }]]) { r = await ask("?q=x", e); check(`${name} is a 503`, r.status === 503 && !asked.length, r.status); }
r = await ask("?q=x", env, "POST"); check("only GET", r.status === 405 && !asked.length, r.status);
answer = () => { throw new Error("busy"); }; check("a model that fails is a 502", (await ask("?q=x")).status === 502);
answer = () => ({ response: "no" }); check("a model that draws nothing is a 422", (await ask("?q=x")).status === 422);
import { readFileSync } from "node:fs";
check("wrangler has the limiter", readFileSync(new URL("../../wrangler.toml", import.meta.url), "utf8").includes('name = "DAVEY_RATE_LIMITER"'));
if (failures) process.exit(1);
console.log("PASS: /api/davey draws a screen as typed lines, plain and limited");
