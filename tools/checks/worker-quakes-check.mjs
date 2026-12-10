#!/usr/bin/env node
// 18.6.0: the Worker's /api/quakes, Epiphany's Situation map as a list (user/epiphany.c fetch_quakes). With USGS mocked,
// the reply must be the lines epiphany.c reads: "have 1", "near CITY" (ASCII, from request.cf), then one
// "q MAGx10 KM MINUTES PLACE" per earthquake within 500 km of the caller (the real app's DEFAULT_RADIUS_KM), newest
// first, five at most, places in ASCII. No place, a failed feed or bad JSON: "have 0". A copy that drops the radius,
// sorts oldest first or keeps more than five fails this, not only the real Pis.
import { handleQuakes, quakesWire } from "../../worker.js";

let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const now = Date.now();   // the handler counts minutes from its own clock
const quake = (mag, place, minsAgo, lat, lon) => ({ properties: { mag, place, time: now - minsAgo * 60000 }, geometry: { coordinates: [lon, lat, 10] } });
const feed = { features: [
  quake(3.1, "40 km W of Port Alice, Canada", 300, 50.4, -128.0),   // about 340 km from Vancouver
  quake(2.6, "12 km NE of Mount Vernon, Washington", 30, 48.5, -122.2),   // about 105 km
  quake(6.2, "Tonga Islands", 10, -20.0, -175.0),                    // far: never listed
  quake(4.5, "Ñuñoa test, Canada", 90, 49.0, -123.5),                // ASCII'd
  quake(2.7, "near Squamish", 400, 49.7, -123.15),
  quake(2.9, "off Vancouver Island", 500, 49.0, -126.0),
  quake(3.3, "Strait of Georgia", 600, 49.3, -123.9),
  { properties: { mag: null, place: "no magnitude", time: now }, geometry: { coordinates: [-123.1, 49.2] } },
] };
let asked = "";
globalThis.fetch = async (url) => { asked = String(url); return new Response(JSON.stringify(feed), { status: 200 }); };
const req = cf => { const r = new Request("https://joshuatree.jaybulb.com/api/quakes"); Object.defineProperty(r, "cf", { value: cf }); return r; };

const text = await (await handleQuakes(req({ city: "Vancouver", latitude: "49.28", longitude: "-123.12" }))).text();
const lines = text.trim().split("\n");
check("asks USGS for the past day's M2.5 and up", asked === "https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/2.5_day.geojson", asked);
check("have 1, then near the caller's city", lines[0] === "have 1" && lines[1] === "near Vancouver", lines.slice(0, 2));
const q = lines.slice(2);
check("five at most, newest first, within 500 km (Tonga and the null magnitude left out)",
      q.length === 5 && q.map(l => l.split(" ")[3]).join(",") === "30,90,300,400,500", q);
const [m, km, mins] = q[0].split(" ").slice(1, 4).map(Number);
check("magnitude in tenths, km from the caller, minutes since", m === 26 && km >= 95 && km <= 115 && mins === 30, q[0]);
check("the place in ASCII", q[1].endsWith(" Nunoa test, Canada"), q[1]);
check("every byte is printable ASCII or a newline", [...text].every(c => c === "\n" || (c >= " " && c <= "~")));
const wire = quakesWire(feed.features, 49.28, -123.12, "Vancouver", now);
check("quakesWire is the reply", wire === text, wire);
check("none near: have 1 and the city, no rows", quakesWire(feed.features, 0, 0, "Gulf", now) === "have 1\nnear Gulf\n");

check("no place in request.cf: have 0", (await (await handleQuakes(req({}))).text()) === "have 0\n");
globalThis.fetch = async () => new Response("down", { status: 503 });
check("USGS down: have 0", (await (await handleQuakes(req({ city: "Vancouver", latitude: "49.2", longitude: "-123.1" }))).text()) === "have 0\n");
globalThis.fetch = async () => new Response("<html>", { status: 200 });
check("bad JSON: have 0", (await (await handleQuakes(req({ city: "Vancouver", latitude: "49.2", longitude: "-123.1" }))).text()) === "have 0\n");

if (failures) { console.log(`FAIL: ${failures} /api/quakes checks failed`); process.exit(1); }
console.log("PASS: /api/quakes lists the past day's earthquakes within 500 km of the caller, newest first, five at most, in ASCII, and have 0 when it cannot");
