#!/usr/bin/env node
// 30.49.0: the Worker's /api/sighting and /api/sighting/photo, which Sighting on the Pi (user/sighting.c) reads. With the pets' own API
// mocked: what the board shows anyone and no more, a pipe or a line end makes no new field or row, a flood is cut, and only a photo that is
// on the board and in our own store is ever fetched, made small, and refused when it is not.
import { readFileSync } from "node:fs";
import { handleSighting, handleSightingPhoto, sightingWire } from "../../worker.js";
let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail).slice(0, 700) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const store = "https://api.jaybulb.com/storage/pet-photos/";
const pet = (o, i = 1) => ({id: `${String(i).padStart(8, "0")}-aaaa-bbbb`, created_at: "2026-09-10T23:59:11.425Z", type: "lost", pet_name: "Zeena", species: "cat", color: "grey", last_seen_location: "200 St", status: "active", ...o});
const wire = (...p) => sightingWire(p);
const all = pet({sex: "female", last_seen_at: "2026-09-04", reward: "$1000", tag_number: "77", contact_phone: "604-555-0100", contact_email: "a@example.com", photo_url: store + "a-1.jpg", description: "Shy\nand small", user_id: "secret-user", edit_token: "secret-token", lat: 49.123});
check("a pet is one row of what the board shows", wire(all) === "have 1\nn 00000001|L|Zeena|cat|grey|female|200 St|Sep 4, 2026|Sep 10, 2026|$1000|77|604-555-0100 or a@example.com|1|Shy and small\n", wire(all));
check("nothing the board does not show", !/secret|49\.1/.test(wire(all)));
check("no name is its colour and kind; reunited is R, found is F", wire(pet({pet_name: null, status: "resolved"})).includes("|R|grey cat|cat|") && wire(pet({type: "found"})).includes("|F|Zeena|"));
const forged = wire(pet({pet_name: "a|b\nn 1|2", species: "c|d", last_seen_location: "x\ny", description: "p|q\nn 00000002|L\u0001"})).split("\n");
check("a pipe or a line end makes no new field or row", forged.length === 3 && forged[1].split("|").length === 14, forged);
check("one that is not whole stays out", wire(pet({species: ""}), pet({last_seen_location: null}), pet({id: "x"}), pet({type: "sold"}), pet({species: 7}), null) === "have 1\n");
const big = sightingWire(Array.from({length: 90}, (_, i) => pet({description: "word ".repeat(900)}, i)));
check("a flood stays under 64 KB and sixty", big.length <= 60000 && (big.match(/^n /gm) || []).length <= 60 && /^[\x20-\x7e\n]*$/.test(big), big.length);
let board = [all], got = [], photo = () => new Response("big picture"), made = new Uint8Array(20000);
globalThis.fetch = async (u) => { got.push(String(u)); return String(u).includes("/rest/") ? (typeof board === "function" ? board() : Response.json(board)) : photo(); };
const env = {IMAGES: {input: () => ({transform: (t) => { got.push(t); return {output: async (o) => { got.push(o); return {response: () => new Response(made)}; }}; }})}};
const ask = (id, e = env) => { got = []; return handleSightingPhoto(new URL("https://x/api/sighting/photo?id=" + id), e); };
check("the board is 200, and asks for no owner or token", (await handleSighting()).status === 200 && !/user_id|edit_token|select=\*/.test(got[0]), got);
let r = await ask("00000001");
check("a photo on the board is made small", r.status === 200 && r.headers.get("Content-Type") === "image/jpeg" && (await r.arrayBuffer()).byteLength === 20000 && got[1] === store + "a-1.jpg" && got[2].width === 480 && got[3].format === "image/jpeg", got);
for (const id of ["", "1", "0000000g", "00000001-", "../../etc"]) { r = await ask(encodeURIComponent(id)); check(`"${id}" is 400 and asks nothing`, r.status === 400 && !got.length, got); }
check("a pet not on the board is 404", (await ask("00000009")).status === 404);
for (const u of [null, "http://169.254.169.254/x.jpg", "https://evil.example/storage/pet-photos/a.jpg", store + "../../rest/users", store + "a.jpg?x=1", "https://api.jaybulb.com/storage/pet-photos.evil/a.jpg"]) {
  board = [pet({photo_url: u})]; r = await ask("00000001"); check(`${u} is never fetched`, r.status === 404 && got.length === 1 && wire(board[0]).includes("||\n"), got); }
board = [all]; made = new Uint8Array(70000); check("one still too big for a Pi is 502", (await ask("00000001")).status === 502); made = new Uint8Array(0); check("an empty one is 502", (await ask("00000001")).status === 502);
made = new Uint8Array(9); check("with nothing to shrink it, 502", (await ask("00000001", {})).status === 502); photo = () => new Response("", {status: 404}); check("a photo that is gone is 502", (await ask("00000001")).status === 502);
for (const [what, f] of [["down", () => { throw new Error("down"); }], ["an error", () => new Response("[]", {status: 500})], ["empty", () => Response.json([])], ["a page", () => new Response("<html>")]]) { board = f; check(`${what} is 502`, (await handleSighting()).status === 502); }
const src = readFileSync(new URL("../../worker.js", import.meta.url), "utf8");
check("both ways in answer", (src.match(/pathname === "\/api\/sighting"\) return handleSighting\(\)/g) || []).length === 2 && (src.match(/pathname === "\/api\/sighting\/photo"\) return handleSightingPhoto\(/g) || []).length === 2);
if (failures) { console.log(`FAIL: ${failures} case(s)`); process.exit(1); }
console.log("PASS: /api/sighting sends the public board as plain rows, and only its own photos, small");
