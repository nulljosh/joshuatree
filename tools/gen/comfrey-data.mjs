#!/usr/bin/env node
// 30.51.0: writes user/comfrey_data.h, what Comfrey on the Pi (user/comfrey.c) shows, from Comfrey's own files beside this repo: the habits, the
// foot, hand and body points, the 200 substances, and which substances each warning is about, as Comfrey's own checker decides it, so the Pi
// never decides that itself. Never edit the header: change it in Comfrey and run this. --check exits 1 when the header is behind (with no
// ../comfrey it says so and passes); --pairs prints Comfrey's answer for every pair, which arm64-comfrey-check.py holds the Pi's to.
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { pathToFileURL } from "node:url";
const out = new URL("../../user/comfrey_data.h", import.meta.url), from = process.env.COMFREY ? pathToFileURL(process.env.COMFREY + "/") : new URL("../../../comfrey/", import.meta.url);
if (!existsSync(new URL("src/data/interactions.js", from))) { console.log("SKIP: no ../comfrey with src/data/interactions.js beside this repo"); process.exit(0); }
const [{ SUBSTANCES }, { findInteractions, mentions, classifySeverity }, { TRACKS, EVIDENCE, MAX_PLAN }, { footZones, handZones }, { abdomenZones }, { meridians }, { bodyworkSymptoms }] =
  await Promise.all(["substances", "interactions", "maxxing", "reflexology", "abdomen", "meridians", "bodyworkSymptoms"].map((f) => import(new URL(`src/data/${f}.js`, from))));
const plain = (s) => { const t = String(s ?? "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"').replace(/[\u2013\u2014]/g, "-").replace(/\u2026/g, "...")
    .replace(/\u00d7/g, "x").replace(/\u2192/g, "->").replace(/\u2265/g, ">=").replace(/\u2264/g, "<=").replace(/\s+/g, " ").trim();
  if (/[^\x20-\x7e]/.test(t)) throw new Error("the Pi cannot draw: " + t); return t; };
const text = (s) => JSON.stringify(plain(s)), list = (a) => text((a || []).join(", ")), three = (a, n) => { if (a.length > n) throw new Error("more than " + n + ": " + a); return "{" + a.map(text).join(", ") + "}"; };
const drugs = [...SUBSTANCES].sort((a, b) => plain(a.name).toLowerCase() < plain(b.name).toLowerCase() ? -1 : 1), sev = ["minor", "moderate", "major"];
if (process.argv.includes("--pairs")) {   // every pair, both ways round: how many warnings, how bad the worst is, and the worst one's words
  for (const [i, a] of drugs.entries()) for (const [j, b] of drugs.entries()) if (i !== j) { const r = findInteractions(a, b); console.log(i, j, r.length, r.length ? sev.indexOf(r[0].severity) : -1, r.length && r[0].source !== "shared" ? plain(r[0].text) : ""); }
  process.exit(0);
}
const routes = [...new Set(["oral", ...drugs.flatMap((s) => s.routes)])], warns = drugs.flatMap((s) => s.interactions);
if (routes.length > 32) throw new Error("more than 32 routes");
const who = (w) => { const b = Array(Math.ceil(drugs.length / 8)).fill(0); drugs.forEach((s, i) => { if (mentions(w, s)) b[i >> 3] |= 1 << (i & 7); }); return b.join(","); };
const habits = Object.entries(TRACKS).flatMap(([t, k], i) => k.habits.map((h) => ({ ...h, track: i, first: k.starter.indexOf(h.id) + 1 })));
if (habits.length > 64) throw new Error("more than 64 habits");
const zones = [...footZones, ...handZones], points = meridians.flatMap((m) => m.points.map((p) => ({ ...p, meridian: m.name }))), called = (l, ids) => ids.map((id) => { const p = l.find((x) => x.id === id); return l === points ? `${p.id} ${p.name}` : p.name; }).join(", ");
const zone = (kind) => (z) => [kind, z.name, z.organ, z.location, z.technique, z.duration, z.benefits.join(", "), z.referral || ""];
const body = [...bodyworkSymptoms.map((s) => ["For", s.name, called(points, s.acuPoints), called(zones, s.reflexZones), s.selfCare, "", "", ""]), ...footZones.map(zone("Foot")), ...handZones.map(zone("Hand")), ...abdomenZones.map(zone("Belly")),
  ...points.map((p) => ["Point", `${p.id} ${p.name}`, `${p.english}, on the ${p.meridian} line`, p.location, p.technique, "", p.indications.join(", "), ""])];
let at = 0;
const h = `/* Made by tools/gen/comfrey-data.mjs from Comfrey's own files; do not hand edit. */
#define C_PLAN ${MAX_PLAN}
static const char *const c_tracks[] = {${Object.values(TRACKS).map((t) => text(t.title)).join(", ")}};
struct c_habit { const char *id, *title, *area, *effort, *evidence, *summary, *note, *steps[${Math.max(...habits.map((x) => x.steps.length))}]; unsigned char track, first; };   /* first: its place in the plan you start with, or 0 */
static const struct c_habit c_habits[] = {
${habits.map((x) => `    {${[x.id, x.title, x.area, x.effort, EVIDENCE[x.evidence], x.summary, x.note].map(text).join(", ")}, ${three(x.steps, 9)}, ${x.track}, ${x.first}},`).join("\n")}
};
static const char *const c_skips[][2] = {   /* what Comfrey says to leave alone */
${Object.values(TRACKS).flatMap((t) => t.skip.map((x) => `    {${x.map(text).join(", ")}},`)).join("\n")}
};
struct c_body { const char *kind, *name, *what, *where, *how, *time, *good, *see; };
static const struct c_body c_bodies[] = {
${body.map((b) => `    {${b.map(text).join(", ")}},`).join("\n")}
};
static const char *const c_routes[] = {${routes.map(text).join(", ")}};
struct c_drug { const char *id, *name, *cat, *half, *effects, *notes, *unit, *safer[${Math.max(...drugs.map((s) => s.harmReduction.length))}]; unsigned routes; short warn; unsigned char warns; };
static const struct c_drug c_drugs[] = {
${drugs.map((s) => { const w = at; at += s.interactions.length; return `    {${[s.id, s.name, s.category, s.halfLife].map(text).join(", ")}, ${list(s.effects)}, ${text(s.notes)}, ${text(s.unit)}, ${three(s.harmReduction, 9)}, ${s.routes.reduce((m, r) => (m | 1 << routes.indexOf(r)) >>> 0, 0)}u, ${w}, ${s.interactions.length}},`; }).join("\n")}
};
struct c_warn { const char *text; unsigned char bad, who[${Math.ceil(drugs.length / 8)}]; };   /* bad: 0 minor, 1 moderate, 2 major; who: a bit for each of c_drugs it is about */
static const struct c_warn c_warns[] = {
${warns.map((w) => `    {${text(w)}, ${sev.indexOf(classifySeverity(w))}, {${who(w)}}},`).join("\n")}
};
`;
if (process.argv.includes("--check")) { if (!existsSync(out) || readFileSync(out, "utf8") !== h) { console.log("FAIL: user/comfrey_data.h is behind ../comfrey; run node tools/gen/comfrey-data.mjs"); process.exit(1); } console.log("PASS: user/comfrey_data.h is Comfrey's own data"); }
else { writeFileSync(out, h); console.log(`wrote user/comfrey_data.h: ${habits.length} habits, ${body.length} points and zones, ${drugs.length} substances, ${warns.length} warnings, ${h.length} bytes`); }
