#!/usr/bin/env node
// 18.7.0: the Worker's /api/wxalerts, the weather warnings on Epiphany's Situation tab (user/epiphany.c fetch_wx). With
// the services mocked, the reply must be the lines epiphany.c reads: "have 1", "near CITY", "src ec|nws|none", then
// one "w RANK TEXT" per warning (3 red, 2 orange, 1 yellow), worst first, three at most. In Canada it asks
// Environment Canada's GeoMet for a small box around the caller and keeps the real app's parseGeoMet rules (one per
// alert and area, ended ones dropped); in the US it asks the Weather Service at the caller's point, with a
// User-Agent as that service requires (Extreme red, Severe orange, the rest yellow). Anywhere else: no fetch, "src
// none". No place, a failed service or bad JSON: "have 0". A copy that drops the cap, keeps ended or past warnings,
// or sorts by arrival rather than colour fails this, not only the real Pis.
import { handleWxAlerts, wxalertsWire } from "../../worker.js";

let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const now = Date.now(), later = new Date(now + 86400000).toISOString(), gone = new Date(now - 3600000).toISOString();
const ec = (name, colour, area, status = "issued", end = later) =>
  ({ properties: { alert_name_en: name, risk_colour_en: colour, feature_name_en: area, status_en: status, event_end_datetime: end } });
const geomet = { features: [
  ec("special weather statement", null, "Metro Vancouver"),              // no colour: after the warnings
  ec("rainfall warning", "yellow", "Metro Vancouver - North Shore"),
  ec("rainfall warning", "yellow", "Metro Vancouver - North Shore"),    // the same alert and area twice: once
  ec("wind warning", "orange", "Howe Sound"),
  ec("snowfall warning", "red", "Whistler", "ended"),                   // ended: dropped
  ec("fog advisory", "yellow", "Fraser Valley", "issued", gone),        // already over: dropped
  ec("tsunami warning", "red", "Sooke Région"),                         // worst, accent ASCII'd
] };
const nws = { features: [
  { properties: { event: "Winter Weather Advisory", severity: "Moderate", areaDesc: "Seattle", ends: later } },
  { properties: { event: "Extreme Cold Warning", severity: "Extreme", areaDesc: "Bellingham", ends: later } },
  { properties: { event: "High Wind Warning", severity: "Severe", areaDesc: "Everett", expires: later } },
] };
let asked = [], sentUA = "";
const serve = feed => async (url, init) => { asked.push(String(url)); sentUA = init?.headers?.["User-Agent"] ?? ""; return new Response(JSON.stringify(feed), { status: 200 }); };
const req = cf => { const r = new Request("https://joshuatree.jaybulb.com/api/wxalerts"); Object.defineProperty(r, "cf", { value: cf }); return r; };
const VAN = { city: "Vancouver", country: "CA", latitude: "49.28", longitude: "-123.12" };

globalThis.fetch = serve(geomet);
let text = await (await handleWxAlerts(req(VAN))).text();
let lines = text.trim().split("\n");
check("in Canada, asks GeoMet for a small box around the caller", asked.length === 1 &&
      asked[0].startsWith("https://api.weather.gc.ca/collections/weather-alerts/items?f=json&limit=50&bbox=-123.17") && asked[0].includes(",49.33"), asked);
check("have 1, near the caller's city, src ec", lines.slice(0, 3).join("|") === "have 1|near Vancouver|src ec", lines.slice(0, 3));
check("worst first, three at most, ended, past and repeated ones dropped, accents ASCII'd",
      lines.slice(3).join("|") === "w 3 Tsunami warning: Sooke Region|w 2 Wind warning: Howe Sound|w 1 Rainfall warning: Metro Vancouver - North Shore", lines.slice(3));
check("every byte is printable ASCII or a newline", [...text].every(c => c === "\n" || (c >= " " && c <= "~")));
check("wxalertsWire is the reply", wxalertsWire("ec", geomet.features, "Vancouver", now) === text);
check("a statement with no colour comes after the yellow warnings",
      wxalertsWire("ec", geomet.features.slice(0, 2), "V", now) === "have 1\nnear V\nsrc ec\nw 1 Rainfall warning: Metro Vancouver - North Shore\nw 1 Special weather statement: Metro Vancouver\n");
check("a long one is cut to 60 characters", wxalertsWire("ec", [ec("rainfall warning", "yellow", "x".repeat(200))], "V", now).split("\n")[3].length === 4 + 60);
check("none in effect: have 1, the city and the source, no rows", wxalertsWire("ec", [], "Vancouver", now) === "have 1\nnear Vancouver\nsrc ec\n");

asked = []; globalThis.fetch = serve(nws);
text = await (await handleWxAlerts(req({ city: "Seattle", country: "US", latitude: "47.6062", longitude: "-122.3321" }))).text();
check("in the US, asks the Weather Service at the caller's point, with a User-Agent",
      asked[0] === "https://api.weather.gov/alerts/active?point=47.6062,-122.3321" && sentUA.startsWith("joshuatree/"), [asked, sentUA]);
check("Extreme red, Severe orange, the rest yellow, worst first",
      text === "have 1\nnear Seattle\nsrc nws\nw 3 Extreme Cold Warning: Bellingham\nw 2 High Wind Warning: Everett\nw 1 Winter Weather Advisory: Seattle\n", text);

asked = [];
text = await (await handleWxAlerts(req({ city: "Paris", country: "FR", latitude: "48.85", longitude: "2.35" }))).text();
check("elsewhere: no fetch, src none", asked.length === 0 && text === "have 1\nnear Paris\nsrc none\n", [asked, text]);
check("no place in request.cf: have 0", (await (await handleWxAlerts(req({ country: "CA" }))).text()) === "have 0\n");
globalThis.fetch = async () => new Response("down", { status: 503 });
check("service down: have 0", (await (await handleWxAlerts(req(VAN))).text()) === "have 0\n");
globalThis.fetch = async () => new Response("<html>", { status: 200 });
check("bad JSON: have 0", (await (await handleWxAlerts(req(VAN))).text()) === "have 0\n");
globalThis.fetch = async () => new Response(JSON.stringify({ type: "Exception" }), { status: 200 });
check("no features list: have 0", (await (await handleWxAlerts(req(VAN))).text()) === "have 0\n");

if (failures) { console.log(`FAIL: ${failures} /api/wxalerts checks failed`); process.exit(1); }
console.log("PASS: /api/wxalerts lists the weather warnings where the caller is, worst first, three at most, in ASCII, and have 0 when it cannot");
