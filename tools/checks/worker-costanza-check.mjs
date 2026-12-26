#!/usr/bin/env node
// 30.48.0: the Worker's /api/costanza, which Co-Stanza on the Pi (user/costanza.c) reads. With the poems' own API mocked: lines, blank
// lines and indents are kept, accents become plain letters, a pipe or a line end in a title makes no new field or row, a poem in letters
// the Pi cannot show stays out, a flood is cut, and an API that is down, empty or not ours is 502.
import { readFileSync } from "node:fs";
import { handleCostanza, costanzaWire } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const poem = (o, i = 1) => ({id: `${String(i).padStart(8, "0")}-aaaa-bbbb`, pen_name: "Ann", title: "Quay", body: "one", created_at: "2026-12-02T23:59:11.425Z", ...o});
const wire = (...p) => costanzaWire(p);
check("lines, blank lines and indents are the poem", wire(poem({body: "\n\none\r\n    two\n\n\tthree  \n\n"})) === "have 1\nn 00000001|Dec 2, 2026|Ann|Quay\nl one\nl     two\nl \nl     three\n", wire(poem({body: "\n\none\r\n    two\n\n\tthree  \n\n"})));
check("accents become plain letters", wire(poem({pen_name: "\u00e9n", title: "Az olvas\u00f3", body: "R\u00f6vid \u2014 v\u00e9ge\u2026"})) === "have 1\nn 00000001|Dec 2, 2026|en|Az olvaso\nl Rovid - vege...\n");
const forged = wire(poem({pen_name: "a|b\nn 1|2|3|4", title: "x|y\nl z", body: "l one\nn 00000002|a|b|c\u0001"})).split("\n");
check("a pipe or a line end makes no new field or row", forged.length === 5 && forged[1].split("|").length === 4 && forged[2] === "l l one" && forged[3].startsWith("l n 00000002"), forged);
check("a poem in letters it cannot show stays out, and so does one that is not whole", wire(poem({body: "\u6c34\u6d41\u308c\u308b\u5ddd"}), poem({body: "  \n "}), poem({body: 7}), poem({pen_name: null}), poem({id: "x"}), poem({created_at: "?"}), null) === "have 1\n");
check("no title is Untitled", wire(poem({title: ""})).includes("|Ann|Untitled\n"));
const long = wire(poem({body: "word ".repeat(9000)}), poem({body: "a\n".repeat(9000)}, 2)), big = costanzaWire(Array.from({length: 90}, (_, i) => poem({body: "line of it\n".repeat(400)}, i)));
check("a long one is cut and says where the rest is; a flood stays under 64 KB", (long.match(/The rest is on/g) || []).length === 2 && long.length < 9000 && long.length > 6500 && big.length <= 60000 && (big.match(/^n /gm) || []).length <= 50 && /^[\x20-\x7e\n]*$/.test(big), [long.length, big.length]);
let reply; globalThis.fetch = async (u) => { check("it asks for the public list and no more", String(u).includes("select=id,pen_name,title,body,created_at&") && !String(u).includes("user_id")); return reply(); };
reply = () => Response.json([poem({})]); check("poems are 200", (await handleCostanza()).status === 200);
for (const [what, f] of [["down", () => { throw new Error("down"); }], ["an error", () => new Response("[]", {status: 500})], ["empty", () => Response.json([])], ["a page", () => new Response("<html>")]]) { reply = f; check(`${what} is 502`, (await handleCostanza()).status === 502); }
check("both routes answer", (readFileSync(new URL("../../worker.js", import.meta.url), "utf8").match(/pathname === "\/api\/costanza"\) return handleCostanza\(\)/g) || []).length === 2);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/costanza sends the poems as they were set, as plain rows");
