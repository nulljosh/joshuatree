#!/usr/bin/env node
// 30.54.0: writes user/flamingo_data.h, what Flamingo on the Pi (user/flamingo.c) shows, from Flamingo's own web/data/leonida.json
// beside this repo: the coast, islands and lakes, the places, the missions and the collectibles. Never edit the header: change the
// data in Flamingo and run this. --check exits 1 when the header is behind (with no ../flamingo it says so and passes).
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { pathToFileURL } from "node:url";
const out = new URL("../../user/flamingo_data.h", import.meta.url), from = process.env.FLAMINGO ? pathToFileURL(process.env.FLAMINGO + "/") : new URL("../../../flamingo/", import.meta.url);
const src = new URL("web/data/leonida.json", from);
if (!existsSync(src)) { console.log("SKIP: no ../flamingo with web/data/leonida.json beside this repo"); process.exit(0); }
const d = JSON.parse(readFileSync(src, "utf8"));
const plain = (s) => { const t = String(s ?? "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"').replace(/[\u2013\u2014]/g, "-").replace(/\u2026/g, "...").replace(/\s+/g, " ").trim();
  if (/[^\x20-\x7e]/.test(t)) throw new Error("the Pi cannot draw: " + t); return t; };
const text = (s) => JSON.stringify(plain(s)), at = (list, id) => { const i = list.findIndex((x) => x.id === id); if (i < 0) throw new Error("no " + id); return i; };
const xy = [], polys = [];
const poly = (pts, water) => { polys.push(`{${xy.length / 2}, ${pts.length}, ${water}}`); for (const [x, y] of pts) xy.push(Math.round(x), Math.round(y)); };
poly(d.map.land, 0); for (const i of d.map.islands) poly(i.pts, 0); for (const l of d.map.lakes) poly(l.pts, 1);
if (xy.some((v) => v < 0 || v > 1200) || xy.length / 2 > 65535) throw new Error("a point off the map");
const h = `/* Made by tools/gen/flamingo-data.mjs from Flamingo's web/data/leonida.json (${d.updated}); do not hand edit.
   ${plain(d.credits)}
   ${plain(d.disclaimer)} */
#define F_WIDE ${d.size[0]}
#define F_TALL ${d.size[1]}
static const short f_xy[] = {${xy.join(",")}};
struct f_poly { unsigned short at, n; unsigned char water; };
static const struct f_poly f_polys[] = {${polys.join(", ")}};
struct f_cat { const char *name; unsigned color; };
static const struct f_cat f_cats[] = {${d.categories.map((c) => `{${text(c.one)}, 0x${c.color.slice(1)}u}`).join(", ")}};
static const char *const f_regions[] = {${d.regions.map((r) => text(r.short)).join(", ")}, ""};   /* the last: not placed in one */
struct f_place { const char *id, *name, *note; short x, y; unsigned char cat, region; };   /* x is -1 when nobody knows where it is */
static const struct f_place f_places[] = {
${d.places.map((p) => `    {${text(p.id)}, ${text(p.name)}, ${text(p.note)}, ${p.x == null ? "-1, -1" : `${Math.round(p.x)}, ${Math.round(p.y)}`}, ${at(d.categories, p.cat)}, ${p.region == null ? d.regions.length : at(d.regions, p.region)}},`).join("\n")}
};
struct f_mission { const char *id, *name, *who, *title; unsigned char chapter, n; };
static const struct f_mission f_missions[] = {
${d.missions.map((m) => `    {${text(m.id)}, ${text(m.name)}, ${text((m.who || []).join(" and "))}, ${text(m.chapterTitle)}, ${m.chapter}, ${m.n}},`).join("\n")}
};
struct f_thing { const char *id, *name, *note; unsigned short total; };
static const struct f_thing f_things[] = {
${d.collectibles.map((c) => `    {${text(c.id)}, ${text(c.name)}, ${text(c.note)}, ${c.total}},`).join("\n")}
};
`;
if (process.argv.includes("--check")) { if (!existsSync(out) || readFileSync(out, "utf8") !== h) { console.log("FAIL: user/flamingo_data.h is behind ../flamingo; run node tools/gen/flamingo-data.mjs"); process.exit(1); } console.log("PASS: user/flamingo_data.h is Flamingo's own data"); }
else { writeFileSync(out, h); console.log(`wrote user/flamingo_data.h: ${d.places.length} places, ${d.missions.length} missions, ${d.collectibles.length} collectibles, ${xy.length / 2} points, ${h.length} bytes`); }
