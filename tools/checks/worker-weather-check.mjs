#!/usr/bin/env node
// 7.6.0: the Worker's /api/weather, which the Pi's Weather fetches as it opens (arch/arm64/feeds.c). 30.1.0: it is Stormy's own
// forecast, and Open-Meteo's only when Stormy does not answer. With both mocked, the reply must be the WEATHER.TXT lines
// user/weather_pi.c reads: an ASCII city from request.cf (the Pi draws ASCII), have 1, whole-degree temp and code, isday,
// feels, wind, ten "d weekday code hi lo" days and twelve "h hour code temp isday" hours from the present one, under the
// Pi's 1024 bytes. No place, or no forecast from either: "have 0".
import { handleWeather } from "../../worker.js";

let failures = 0;
function check(label, cond, detail) {
  if (!cond) { console.log(`FAIL: ${label}${detail !== undefined ? "  " + JSON.stringify(detail) : ""}`); failures++; }
  else console.log(`ok: ${label}`);
}
const days = n => Array.from({ length: n }, (_, i) => `2026-11-${String(i + 1).padStart(2, "0")}`);
const pad = (a, n, v) => [...a, ...Array(n - a.length).fill(v)];
const forecast = {
  current: { time: "2026-11-01T15:00", temperature_2m: -2.6, weather_code: 71, is_day: 1, apparent_temperature: -7.5, wind_speed_10m: 14.04 },
  hourly: { time: Array.from({ length: 30 }, (_, i) => i < 24 ? `2026-11-01T${String(i).padStart(2, "0")}:00` : `2026-11-02T${String(i - 24).padStart(2, "0")}:00`),
            temperature_2m: Array.from({ length: 30 }, (_, i) => i - 20.4), weather_code: Array(30).fill(3) },
  daily: { time: days(11), weather_code: pad([71, 3, 0, 61, 2], 11, 3), sunrise: ["2026-11-01T07:05"], sunset: ["2026-11-01T16:50"],
           temperature_2m_max: pad([1.4, 4.6, 7, 9.5, 6], 11, 12), temperature_2m_min: pad([-5.5, -1, 2, 3, 1], 11, 5) },
};
let asked = "";
globalThis.fetch = async (url) => { asked = String(url); return new Response(JSON.stringify(forecast), { status: 200 }); };
const req = cf => { const r = new Request("https://joshuatree.jaybulb.com/api/weather"); Object.defineProperty(r, "cf", { value: cf }); return r; };

const text = await (await handleWeather(req({ city: "Zürich", latitude: "47.37", longitude: "8.54" }))).text();
const lines = text.trim().split("\n");
check("asks Stormy for the caller's own place", asked === "https://stormy.jaybulb.com/api/forecast?lat=47.37&lon=8.54", asked);
check("the city is ASCII, accents dropped", lines[0] === "city Zurich", lines[0]);
check("have 1, whole degrees (rounded), the WMO code", lines[1] === "have 1" && lines[2] === "temp -3" && lines[3] === "code 71", lines.slice(1, 4));
check("day or night, what it feels like, the wind in whole km/h", lines.slice(4, 7).join("|") === "isday 1|feels -7|wind 14", lines.slice(4, 7));
const ds = lines.filter(l => l.startsWith("d ")), hs = lines.filter(l => l.startsWith("h "));
check("ten days, weekday from the date (Nov 1 2026 is a Sunday, 0), rounded highs and lows",
      ds.length === 10 && ds.slice(0, 5).join("|") === "d 0 71 1 -5|d 1 3 5 -1|d 2 0 7 2|d 3 61 10 3|d 4 2 6 1", ds);
check("twelve hours from the present one, the sun down after its hour", hs.length === 12 && hs.slice(0, 3).join("|") === "h 15 3 -5 1|h 16 3 -4 1|h 17 3 -3 0" && hs[9] === "h 0 3 4 0", hs);
check("it fits the Pi's 1024 bytes", text.length < 1000, text.length);
check("every byte is printable ASCII or a newline (feeds.c keeps nothing else)", [...text].every(c => c === "\n" || (c >= " " && c <= "~")));

check("no place in request.cf: have 0", (await (await handleWeather(req({}))).text()) === "have 0\n");
globalThis.fetch = async () => new Response("down", { status: 503 });
check("a failed forecast: have 0", (await (await handleWeather(req({ city: "Vancouver", latitude: "49.2", longitude: "-123.1" }))).text()) === "have 0\n");

let tried = [];
globalThis.fetch = async (url) => { tried.push(new URL(url).host); return String(url).includes("stormy") ? new Response("down", { status: 503 }) : new Response(JSON.stringify(forecast)); };
check("Stormy down: Open-Meteo stands in", (await (await handleWeather(req({ city: "Vancouver", latitude: "49.2", longitude: "-123.1" }))).text()).startsWith("city Vancouver\nhave 1\n") && tried.join() === "stormy.jaybulb.com,api.open-meteo.com", tried);

// 26.24.0: ?city= is the weather there: the town near the caller, else the largest, else have 0
const towns = [{ name: "Langley", latitude: 38.95, longitude: -77.2 }, { name: "Langley", latitude: 49.1, longitude: -122.66 }];
let found = towns;
globalThis.fetch = async (url) => { url = String(url); if (url.includes("geocoding")) return new Response(JSON.stringify({ results: found })); asked = url; return new Response(JSON.stringify(forecast)); };
const inCity = (c, cf) => { const r = new Request("https://joshuatree.jaybulb.com/api/weather?city=" + encodeURIComponent(c)); Object.defineProperty(r, "cf", { value: cf }); return r; };
const home = { city: "Vancouver", latitude: "49.2", longitude: "-123.1" };
const near = await (await handleWeather(inCity("langley", home))).text();
check("a town's weather: the Langley by Vancouver for someone there", asked.includes("lat=49.1&lon=-122.66") && near.startsWith("city Langley\nhave 1\n"), asked);
await handleWeather(inCity("langley", { city: "Paris", latitude: "48.85", longitude: "2.35" }));
check("... and the first one for someone far from both", asked.includes("lat=38.95"), asked);
found = undefined;
check("no such town: have 0, never the caller's own", (await (await handleWeather(inCity("nowhereville", home))).text()) === "have 0\n");
check("a name that is not one: have 0", (await (await handleWeather(inCity("x&y=1", home))).text()) === "have 0\n");

if (failures) { console.log(`FAIL: ${failures} /api/weather checks failed`); process.exit(1); }
console.log("PASS: /api/weather answers in WEATHER.TXT's lines for the caller's place, in ASCII, and have 0 when it cannot");
