#!/usr/bin/env node
// 30.50.0: writes user/talli_data.h, the tables Talli on the Pi (user/talli.c) shows, from Talli's own files beside this repo: the province's
// payday dates, its rates by household, and the benefits with who each is for and how to ask. Never edit the header: change it in Talli
// and run this. --check exits 1 when the header is behind (with no ../talli it says so and passes).
import { createRequire } from "node:module";
import { existsSync, readFileSync, writeFileSync } from "node:fs";
const at = (p) => new URL(p, import.meta.url), out = at("../../user/talli_data.h"), from = at("../../../talli/src/");
if (!existsSync(at("../../../talli/src/pay-dates.js"))) { console.log("SKIP: no ../talli beside this repo"); process.exit(0); }
const need = createRequire(from), { CHEQUE_ISSUE_DATES } = need("./pay-dates.js"), { SUPPORT, SHELTER, TYPES } = need("./programs/household.js"), { PROGRAMS, VERIFIED } = need("./programs/finder.js");
const { deriveHousehold } = need("./programs/household.js");
const text = (s) => { const t = String(s ?? "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"').replace(/[\u2013\u2014]/g, "-").replace(/\u2026/g, "...").replace(/\s+/g, " ").trim();
  if (/[^\x20-\x7e]/.test(t)) throw new Error("the Pi cannot draw: " + t); return JSON.stringify(t); };
const cents = (n) => Math.round(n * 100), hows = Math.max(...PROGRAMS.map((p) => p.how.length)), first = CHEQUE_ISSUE_DATES.map((d) => d.replace(/-/g, "").replace(/^0+/, ""));
if (TYPES.join() !== "single,couple_one,couple_both,single_parent") throw new Error("Talli's households changed: " + TYPES);
const h = `/* Made by tools/gen/talli-data.mjs from Talli's own tables; do not hand edit. */
#define T_CHECKED ${text(VERIFIED)}
static const int t_dates[] = {${first.join(", ")}};   /* the day each cheque is issued; it is for the month after */
static const int t_support[4][4] = {${TYPES.map((t) => "{" + [1, 2, 3, 4].map((u) => cents(SUPPORT[t][u] ?? 0)).join(", ") + "}").join(", ")}};   /* cents, by household and by how many, four and up */
static const int t_shelter[10][2] = {${Array.from({length: 10}, (_, i) => `{${SHELTER[i + 1].map(cents).join(", ")}}`).join(", ")}};   /* cents, least and most, by how many */
static const int t_more[2] = {${[0, 1].map((i) => { const m = (c) => { const s = deriveHousehold({type: "couple_one", children: c, rent: 1}).shelter; return cents(i ? s.max : s.min); }; return m(10) - m(9); }).join(", ")}};   /* for each one past ten */
#define T_BUS ${cents(deriveHousehold({type: "single"}).transport)}   /* for each adult with PWD */
#define T_HOW ${hows}
struct t_help { const char *name, *value, *why, *say, *phone, *link, *how[T_HOW]; };
static const struct t_help t_helps[] = {
${PROGRAMS.map((p) => `    {${[p.name, p.value, p.why, p.say, p.phone, String(p.link).replace(/^https:\/\//, "")].map(text).join(", ")},\n     {${p.how.map(text).join(",\n      ")}}},`).join("\n")}
};
`;
if (process.argv.includes("--check")) { if (readFileSync(out, "utf8") !== h) { console.log("FAIL: user/talli_data.h is behind ../talli; run node tools/gen/talli-data.mjs"); process.exit(1); } console.log("PASS: user/talli_data.h is Talli's own tables"); }
else { writeFileSync(out, h); console.log(`wrote user/talli_data.h: ${CHEQUE_ISSUE_DATES.length} paydays, ${PROGRAMS.length} benefits, ${h.length} bytes`); }
