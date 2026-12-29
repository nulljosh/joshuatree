/* v0.76.11: real fix for the CORS block found root-causing why the
   landing demo's browser-side satellite/map/geo fetches can never work
   (roadmap.md's "dock render report investigated..." entry has the full
   trace): ip-api.com/a.tile.opentopomap.org/mt0.google.com don't send
   Access-Control-Allow-Origin, so the guest kernel's HTTP requests --
   which v86's fetch-relay network mode turns into real browser fetch()
   calls from this page's own origin -- get rejected by the browser
   itself before they ever leave the page, for every real visitor, not
   just a sandboxed one.

   v86's own network adapter (Xb in libv86.js) already has a first-class
   `cors_proxy` option built for exactly this: it prepends the proxy URL
   to the real target and fetches THAT instead. Pointing it at this
   Worker (`/api/proxy?url=<target>`, a same-origin path, see embed.js's
   net_device config) makes the fetch happen server-to-server, which is
   never CORS-limited -- only a browser-to-cross-origin-server fetch is.

   Deliberately NOT a general-purpose open proxy: cors_proxy's own
   contract is "prepend this to any URL the guest asks for," which would
   let anyone hit this Worker with an arbitrary `url=` and have it fetch
   server-side on their behalf (a real SSRF/abuse vector) if left
   unchecked. isAllowedTarget() below is a strict allowlist of exactly
   the real hosts this kernel's own code (drivers/http.c's callers
   in kernel.c: geo_fetch, weather_fetch, wall_fetch) ever asks for,
   nothing else is ever proxied. */

// api.open-meteo.com was missing from this list from the day the proxy
// shipped: geo_fetch (ip-api.com) got through, weather_fetch's forecast
// request got this Worker's own 403 "Host not allowed", the kernel could
// not parse that as weather JSON, and the demo's Weather window and menu
// bar never showed a reading. The real cause of "Weather shows no data".
const ALLOWED_HOSTS = new Set([
  "ip-api.com",
  "api.open-meteo.com",
  "a.tile.opentopomap.org",
  "mt0.google.com",
]);

function isAllowedTarget(url) {
  if (url.protocol !== "http:" && url.protocol !== "https:") return false;
  return ALLOWED_HOSTS.has(url.hostname);
}

// Root cause of "Chat works, then freezes on weather" (owner report on the
// live landing demo): every fetch() in this file except handleStocks's own
// (which already carries AbortSignal.timeout(8000)) had no bound at all.
// v86's `cors_proxy` network mode (embed.js's net_device config) turns the
// guest kernel's one TCP connection into exactly one browser-side fetch()
// through this Worker, and buffers the WHOLE reply before ever handing a
// single byte back to the guest's virtual NIC -- there is no per-segment
// delivery for the guest's own ticks()-driven timeouts (drivers/net.c's
// tcp_get_timeout, WX_REPLY_TIMEOUT_TICKS in kernel.c) to fire against
// until this Worker's fetch() actually settles. An upstream host that
// accepts the TCP connection and then never sends a body (a real,
// ordinary failure mode, not a crafted one) leaves this fetch() pending
// for Cloudflare's own subrequest ceiling (tens of seconds to minutes),
// which the guest experiences as the whole desktop hanging: no reply ever
// reaches the virtual NIC for the guest's own bounded wait to time out
// against. Weather is the one most likely to hit this live (kernel.c's
// gui_run calls weather_fetch() unconditionally on first pass, and again
// every ten minutes, same shared geo_fetch/weather_fetch_inner path the
// menu bar and the Chat "weather" tool both read from -- see chat.h's
// weather tool handler), but the fix belongs here, in the one function
// every proxied request funnels through, not bolted onto weather alone.
const PROXY_FETCH_TIMEOUT_MS = 8000; // matches handleStocks's own bound

async function fetchWithTimeout(url, init) {
  try {
    return await fetch(url, { ...init, signal: AbortSignal.timeout(PROXY_FETCH_TIMEOUT_MS) });
  } catch (e) {
    // A timed-out or network-failed upstream still gets the guest a real,
    // fast, well-formed HTTP response instead of leaving the browser-side
    // fetch (and with it, v86's relay and the whole guest desktop) hanging
    // indefinitely. 504 is what a real gateway sends for exactly this.
    return new Response("Upstream timed out", { status: 504 });
  }
}

async function handleProxy(request, env, ctx) {
  const requestUrl = new URL(request.url);
  const target = requestUrl.searchParams.get("url");
  if (!target) return new Response("Missing url parameter", { status: 400 });

  let targetUrl;
  try {
    targetUrl = new URL(target);
  } catch (e) {
    return new Response("Invalid url parameter", { status: 400 });
  }

  if (targetUrl.hostname === "joshuatree.jaybulb.com"
      && ["http:", "https:"].includes(targetUrl.protocol) && !targetUrl.port && !targetUrl.username && !targetUrl.password) {
    if (targetUrl.pathname === "/api/stocks") return handleStocks(targetUrl);
    if (targetUrl.pathname === "/api/weather") return handleWeather(request);
    if (targetUrl.pathname === "/api/quotes") return handleQuotes();
    if (targetUrl.pathname === "/api/trend") return handleTrend();
    if (targetUrl.pathname === "/api/mood") return handleMood();
    if (targetUrl.pathname === "/api/quakes") return handleQuakes(request);
    if (targetUrl.pathname === "/api/wxalerts") return handleWxAlerts(request);
    if (targetUrl.pathname === "/api/books") return handleBooks();
    if (targetUrl.pathname === "/api/lexly") return handleLexly(targetUrl);
    if (targetUrl.pathname === "/api/hikko") return handleHikko();
    if (targetUrl.pathname === "/api/eponym") return handleEponym(targetUrl);
    if (targetUrl.pathname === "/api/elah") return handleElah(targetUrl);
    if (targetUrl.pathname === "/api/elah/plate") return handleElahPlate(targetUrl, env);
    if (targetUrl.pathname === "/api/bugle") return handleBugle();
    if (targetUrl.pathname === "/api/cartons") return handleCartons(targetUrl, ctx);
    if (targetUrl.pathname === "/api/costanza") return handleCostanza();
    if (targetUrl.pathname === "/api/sighting") return handleSighting();
    if (targetUrl.pathname === "/api/atlin") return handleAtlin(targetUrl);
    if (targetUrl.pathname === "/api/davey") return handleDavey(targetUrl, request, env);
    if (targetUrl.pathname === "/api/sighting/photo") return handleSightingPhoto(targetUrl, env);
    if (targetUrl.pathname === "/api/deals") return handleDeals(request, ctx); // the guest's request rides the visitor's own browser fetch, so request.cf is the visitor
    // v1.6.12: kernel/chat_face.h's chat_face_load fetches Samantha's Chat
    // face frames (idle-0..5.jpg, talk-0..11.jpg) over the same plain-HTTP
    // stack every other guest request uses, from facehost=joshuatree.
    // jaybulb.com (embed.js's cmdline). Those files are static assets
    // in this exact deploy (landing/face/*.jpg, wrangler.toml's [assets]
    // binding), so a plain GET, self-fetched over HTTPS, is a real,
    // narrowly-shaped exception -- same idea as /api/stocks etc above, just
    // serving a fixed asset instead of running a handler. Path is
    // constrained to exactly the file names chat_face.h ever builds
    // (face_fetch's "/face/" + kind + "-" + i + ".png"), nothing else on
    // this host is reachable through this branch.
    // 2.0.0: the ring-3 Samantha's per-sentence SYS_HTTP_GET /api/speak?t=...
    // goes to the fixed Worker host, so in the demo it arrives HERE (through
    // the browser relay), not at the top-level /api/speak route. Without this
    // it fell through to isAllowedTarget and got the generic 403.
    if (targetUrl.pathname === "/api/speak" && request.method === "GET") return handleSpeakGet(targetUrl, request, env);
    if ((/^\/face(-joshua)?\/(idle|talk)-[0-9]{1,2}\.jpg$/.test(targetUrl.pathname) || targetUrl.pathname === "/face/hd.jpg") && request.method === "GET") {   // face-joshua: the portfolio face
      // Read the frame from this deploy's own assets: a Worker fetching its
      // own hostname over the network gets Cloudflare's 522, so the guest's
      // face never loaded on the live site.
      const resp = await env.ASSETS.fetch(new Request("https://joshuatree.jaybulb.com" + targetUrl.pathname));
      const headers = new Headers(resp.headers);
      headers.set("Access-Control-Allow-Origin", "*");
      // The kernel counts frames by asking for the next one until it fails,
      // so the first missing frame is the normal end of the clip. A 404 there
      // is a red "Failed to load resource" in every visitor's console; an
      // empty 200 is the same stop (face_fetch: got <= 0) without the noise.
      if (resp.status === 404) return new Response(null, { status: 200, headers });
      return new Response(resp.body, { status: resp.status, statusText: resp.statusText, headers });
    }
  }

  // 1.0.12: a tight, deliberately narrow exception for Chat talking to the
  // Turing project's own Ollama-compatible /api/chat (kernel/chat.h's
  // chat_send). turing.jaybulb.com is NOT added to ALLOWED_HOSTS --
  // every other request to it, or to this exact path with a different
  // method/content-type/size, falls straight through to the ordinary
  // isAllowedTarget() check below and gets the same 403 any other
  // unlisted host gets. This branch only ever matches the one real shape
  // chat_send actually sends (POST, application/json, the guest's typed
  // message plus history, capped by CHAT_SAMANTHA_MAX_BODY well under
  // chat.h's own 6144-byte request buffer), and forwards exactly that:
  // method, body and content-type, nothing else guest-controlled. Every
  // other allowed host keeps the GET-only, no-body behaviour below
  // unchanged -- this is the one and only route that ever forwards a
  // guest-supplied body anywhere.
  //
  // 1.1.0: /api/pick joins /api/chat here, same host, same exact
  // guest-controlled shape (POST, application/json, a small body well
  // under the same cap) -- kernel/chat.h's new chat_pick asks it before
  // every chat_send, so it needs the identical narrow forwarding /api/chat
  // already has, nothing wider. Still not part of ALLOWED_HOSTS/
  // isAllowedTarget: every other path on this host, or either of these
  // two paths with a different method/content-type/size, still falls
  // through to the ordinary 403 below exactly as before this pass.
  //
  // 1.6.12: /api/speak joins the set -- drivers/speak.c's speak_text posts
  // the exact same shape (POST, application/json, {"text","format"}, well
  // under the cap) to the same llm_host chat_send/chat_pick already use.
  // Without this, Chat's speak_text always got the generic 403 below (no
  // ALLOWED_HOSTS entry for turing.jaybulb.com), so speak: status=200
  // never happened on the real deployed page -- audio was silently dead in
  // production even with sb16 wired up correctly on the kernel side. The
  // response here is raw PCM, not JSON, but this block only inspects the
  // REQUEST's content-type/size and passes the response body straight
  // through untouched either way.
  const SAMANTHA_PATHS = new Set(["/api/chat", "/api/pick", "/api/speak"]);
  const isSamanthaChat = targetUrl.hostname === "turing.jaybulb.com" && SAMANTHA_PATHS.has(targetUrl.pathname)
      && ["http:", "https:"].includes(targetUrl.protocol) && !targetUrl.port && !targetUrl.username && !targetUrl.password;
  const CHAT_SAMANTHA_MAX_BODY = 8192; // 8 KB, the task's own stated cap
  if (isSamanthaChat && request.method === "POST") {
    // #850: the same paid voice as GET /api/speak, so the same per-IP limit: this door had none.
    if (targetUrl.pathname === "/api/speak" && await speakLimited(request, env)) return new Response("too many requests", { status: 429 });
    const contentType = (request.headers.get("content-type") || "").toLowerCase();
    if (!contentType.startsWith("application/json")) {
      return new Response("Unsupported content-type", { status: 415 });
    }
    const declaredLength = Number(request.headers.get("content-length") || "0");
    if (declaredLength > CHAT_SAMANTHA_MAX_BODY) {
      return new Response("Body too large", { status: 413 });
    }
    const bodyBuffer = await request.arrayBuffer();
    if (bodyBuffer.byteLength > CHAT_SAMANTHA_MAX_BODY) {
      return new Response("Body too large", { status: 413 });
    }
    const upstreamResponse = await fetchWithTimeout(targetUrl.toString(), {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "User-Agent": "JoshuaTree-kernel-demo/1 (+https://joshuatree.jaybulb.com)",
      },
      body: bodyBuffer,
    });
    const headers = new Headers(upstreamResponse.headers);
    headers.set("Access-Control-Allow-Origin", "*");
    headers.delete("content-security-policy");
    headers.delete("set-cookie");
    return new Response(upstreamResponse.body, {
      status: upstreamResponse.status,
      statusText: upstreamResponse.statusText,
      headers,
    });
  }

  if (!isAllowedTarget(targetUrl)) {
    return new Response("Host not allowed", { status: 403 });
  }

  // v0.76.15: real root cause of "stale wallpaper" surviving every
  // earlier fix (the CORS proxy itself, and the Settings-click
  // regression) -- found by reading libv86.js directly rather than
  // guessing again: `if (typeof window !== "undefined" && d.protocol ===
  // "http:" && window.location.protocol === "https:") d.protocol =
  // "https:";`. This page is served over HTTPS, so v86's own network
  // relay silently upgrades the guest's plain-HTTP geo request (real
  // kernel code: `http_get("ip-api.com", "/json/", 80, ...)`, no TLS
  // anywhere in this kernel) to `https://ip-api.com/...` before it ever
  // reaches this Worker -- a real, deliberate mixed-content fix in v86
  // itself, just wrong for this one target. ip-api.com's own real,
  // documented API policy requires a paid key for HTTPS access; the free
  // tier returns a real 403 over HTTPS (confirmed directly: the exact
  // same proxied request that returns 200 with real geo JSON over HTTP
  // returns 403 over HTTPS, live, in production, nothing else differs).
  // geo_fetch never succeeding meant `geo_have` never became true, which
  // meant kernel.c's own automatic `wall_fetch()` call (gated on
  // `geo_have`) never fired for a real browser visitor, ever -- despite
  // the CORS fix being real and despite the Settings-click regression
  // fix being real, this is the actual reason satellite tiles never
  // painted. This Worker fully controls the real outbound scheme
  // regardless of what the browser-relayed URL says, so it corrects it
  // here rather than trying to patch vendored, unowned v86 source.
  if (targetUrl.hostname === "ip-api.com") targetUrl.protocol = "http:";

  // The demo asking "where am I?" gets the visitor's location, not ours:
  // fetched from here, ip-api.com sees Cloudflare's data center (a
  // Vancouver PoP for a Langley visitor), so the weather and map flipped
  // to Vancouver. request.cf is Cloudflare's own lookup of the visitor's
  // connection, the same source /api/deals uses. Same ip-api field names
  // and numeric lat/lon, which is all kernel.c's geo_fetch reads. No cf
  // data (e.g. local dev) falls through to the real lookup below.
  const cf = request.cf;
  if (targetUrl.hostname === "ip-api.com" && targetUrl.pathname.startsWith("/json") && cf && cf.latitude && cf.longitude) {
    const lat = Number(cf.latitude), lon = Number(cf.longitude);
    if (Number.isFinite(lat) && Number.isFinite(lon)) {
      return new Response(JSON.stringify({ status: "success", city: cf.city || "", regionName: cf.region || "", country: cf.country || "", lat, lon, timezone: cf.timezone || "" }), {
        status: 200, headers: { "Content-Type": "application/json", "Access-Control-Allow-Origin": "*", "Cache-Control": "no-store" },
      });
    }
  }

  // Only forward a plain GET with no guest-controlled headers/body: every
  // real caller here (geo_fetch/weather_fetch/wall_fetch) only ever issues
  // a bare GET, so there's nothing legitimate to lose by not forwarding
  // arbitrary request headers/methods through to the upstream host. This
  // is deliberately unconditional -- even a POST from the guest lands
  // here as a bare GET with no body, the one exception being the
  // Samantha-chat branch above, which returns before ever reaching this
  // line.
  const upstreamResponse = await fetchWithTimeout(targetUrl.toString(), {
    method: "GET",
    headers: { "User-Agent": "JoshuaTree-kernel-demo/1 (+https://joshuatree.jaybulb.com)" },
  });

  const headers = new Headers(upstreamResponse.headers);
  headers.set("Access-Control-Allow-Origin", "*");
  headers.delete("content-security-policy");
  headers.delete("set-cookie");

  return new Response(upstreamResponse.body, {
    status: upstreamResponse.status,
    statusText: upstreamResponse.statusText,
    headers,
  });
}

// A small, bounded wire format keeps market JSON parsing out of the kernel.
const STOCK_SYMBOLS = ["AAPL", "MSFT", "GOOGL", "AMZN", "TSLA", "NVDA", "META", "NFLX"];
const STOCK_RANGES = [["1d", "5m"], ["5d", "30m"], ["1mo", "1d"], ["3mo", "1d"], ["1y", "1wk"]];
function stockWire(data, symbol) {
  const r = data?.chart?.result?.[0], m = r?.meta;
  const cents = v => typeof v === "number" && Number.isFinite(v) && v > 0 && v <= 100000 ? Math.round(v * 100) : 0;
  if (m?.symbol !== symbol || m.currency !== "USD") throw Error("Invalid quote");
  const price = cents(m.regularMarketPrice), prev = cents(m.previousClose ?? m.chartPreviousClose);
  const time = m.regularMarketTime;
  const raw = (r.indicators?.quote?.[0]?.close ?? []).map(cents).filter(Boolean);
  if (!price || !prev || !Number.isInteger(time) || time < 1 || time > 2147483647 || !raw.length) throw Error("Missing quote");
  const n = Math.min(raw.length, 64);
  const points = Array.from({length: n}, (_, i) => raw[n === 1 ? 0 : Math.round(i * (raw.length - 1) / (n - 1))]);
  return [price, prev, time, n, ...points].join(" ");
}
// The Pi's Weather (arch/arm64/feeds.c): the caller's own place from Cloudflare's request.cf (no IP lookup on the Pi)
// and Stormy's forecast (MET Norway's), as the WEATHER.TXT lines user/weather_pi.c reads: city, have, temp (whole degrees C),
// code (WMO), isday, feels, wind (km/h), "d weekday code hi lo" for ten days (weekday 0 is Sunday), "h hour code temp isday" for twelve hours. No place or no forecast: "have 0".
// 26.24.0: ?city=langley is the weather there, for Samantha ("how is the weather in Langley"). Many towns share a name, so
// one within 300 km of the caller wins, else Open-Meteo's first, which is the largest. No such town: "have 0".
async function findCity(name, lat, lon) {
  const r = await fetch(`https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(name)}&count=10&language=en`, {signal: AbortSignal.timeout(8000)});
  if (!r.ok) throw Error("geocoding");
  const all = (await r.json()).results ?? [];
  const rad = Math.PI / 180;
  const km = p => 12742 * Math.asin(Math.sqrt(Math.sin((p.latitude - lat) * rad / 2) ** 2
    + Math.cos(lat * rad) * Math.cos(p.latitude * rad) * Math.sin((p.longitude - lon) * rad / 2) ** 2));
  const near = Number.isFinite(lat) && Number.isFinite(lon) ? all.filter(p => km(p) < 300).sort((a, b) => km(a) - km(b)) : [];
  return near[0] ?? all[0];
}
async function handleWeather(request) {
  const cf = {...(request.cf ?? {})};
  const asked = new URL(request.url).searchParams.get("city");
  if (asked !== null) {
    let p;
    if (/^[A-Za-z][A-Za-z .'-]{1,39}$/.test(asked)) try { p = await findCity(asked, Number(cf.latitude), Number(cf.longitude)); } catch { /* have 0, below */ }
    cf.city = p?.name; cf.latitude = p?.latitude; cf.longitude = p?.longitude;
  }
  const lat = Number(cf.latitude), lon = Number(cf.longitude);
  // ASCII only: the Pi draws bytes with an ASCII face, so "Zürich" is sent as "Zurich" (accents dropped, anything else out)
  const city = String(cf.city ?? "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^A-Za-z0-9 .'-]/g, "").slice(0, 30);
  const head = {"Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store"};
  if (!Number.isFinite(lat) || !Number.isFinite(lon)) return new Response("have 0\n", {headers: head});
  const whole = v => Number.isFinite(v) ? Math.round(v) : 0;
  const ask = async url => { const r = await fetch(url, {signal: AbortSignal.timeout(8000)}); if (!r.ok) throw Error("forecast"); const w = await r.json(); if (!w?.daily?.time?.length) throw Error("forecast"); return w; };
  try {
    // 30.1.0: Stormy's own forecast, so the two never disagree; Open-Meteo stands in when Stormy does not answer
    const w = await ask(`https://stormy.jaybulb.com/api/forecast?lat=${lat}&lon=${lon}`).catch(() =>
      ask(`https://api.open-meteo.com/v1/forecast?latitude=${lat}&longitude=${lon}&current=temperature_2m,apparent_temperature,wind_speed_10m,is_day,weather_code&hourly=temperature_2m,weather_code&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset&timezone=auto&forecast_days=10`));
    const c = w.current, d = w.daily, h = w.hourly;
    const lines = [`city ${city || "Here"}`, "have 1", `temp ${whole(c.temperature_2m)}`, `code ${c.weather_code}`, `isday ${c.is_day === 0 ? 0 : 1}`];
    if (Number.isFinite(c.apparent_temperature)) lines.push(`feels ${whole(c.apparent_temperature)}`, `wind ${whole(c.wind_speed_10m)}`);
    for (let i = 0; i < d.time.length && i < 10; i++) {
      const wd = new Date(d.time[i] + "T12:00:00Z").getUTCDay();
      lines.push(`d ${wd} ${d.weather_code[i]} ${whole(d.temperature_2m_max[i])} ${whole(d.temperature_2m_min[i])}`);
    }
    const up = d.sunrise?.[0]?.slice(11, 13) ?? "07", down = d.sunset?.[0]?.slice(11, 13) ?? "19";
    const s0 = Math.max(0, h?.time?.findIndex(t => t.slice(0, 13) === c.time?.slice(0, 13)) ?? 0);
    for (let i = s0; h?.time && i < h.time.length && i < s0 + 12; i++) {
      const hour = h.time[i].slice(11, 13);
      if (Number.isFinite(h.temperature_2m[i])) lines.push(`h ${Number(hour)} ${h.weather_code[i] ?? 3} ${whole(h.temperature_2m[i])} ${i === s0 ? (c.is_day === 0 ? 0 : 1) : hour > up && hour <= down ? 1 : 0}`);
    }
    return new Response(lines.join("\n") + "\n", {headers: head});
  } catch { return new Response("have 0\n", {headers: head}); }
}
async function handleStocks(url) {
  const range = url.searchParams.get("range") ?? "0";
  if (!/^[0-4]$/.test(range)) return new Response("Invalid range", {status: 400});
  const [period, interval] = STOCK_RANGES[Number(range)];
  // 7.7.0: the Pi's own watchlist, up to 8 symbols (letters, digits, dot, dash); none gives the default eight
  const asked = url.searchParams.get("symbols");
  let symbols = STOCK_SYMBOLS;
  if (asked !== null) {
    symbols = asked.split(",");
    if (!symbols.length || symbols.length > 8 || !symbols.every(s => /^[A-Z0-9][A-Z0-9.-]{0,9}$/.test(s))) return new Response("Invalid symbols", {status: 400});
  }
  const lines = await Promise.all(symbols.map(async symbol => {
    try {
      const response = await fetch(`https://query1.finance.yahoo.com/v8/finance/chart/${symbol}?range=${period}&interval=${interval}`, {
        headers: {"User-Agent": "Mozilla/5.0"},
        signal: AbortSignal.timeout(8000),
        cf: {cacheTtl: 60, cacheEverything: true},
      });
      if (!response.ok) throw Error("Quote unavailable");
      return stockWire(await response.json(), symbol);
    } catch { return "0"; }
  }));
  return new Response(lines.join("\n") + "\n", {headers: {
    "Content-Type": "text/plain", "Access-Control-Allow-Origin": "*", "Cache-Control": "no-store",
  }});
}

const WIRE = {"Content-Type": "text/plain; charset=utf-8", "Access-Control-Allow-Origin": "*", "Cache-Control": "no-store"};

// Epiphany's watchlist: price and previous close only, one line per symbol,
// so the kernel side stays a 40-line text parse. Kept under Cloudflare's
// 50-subrequest cap for one incoming request.
const QUOTE_SYMBOLS = ["AAPL", "MSFT", "GOOGL", "AMZN", "TSLA", "NVDA", "META", "NFLX", "AMD", "DIS", "JPM", "COIN", "SHOP", "UBER",
  "INTC", "CRM", "ORCL", "ADBE", "PYPL", "SQ", "ABNB", "SNOW", "PLTR", "BA", "GS", "BAC", "V", "MA", "WMT", "COST",
  "KO", "PEP", "NKE", "SBUX", "MCD", "XOM", "CVX", "PFE", "JNJ", "UNH"];
async function handleQuotes() {
  const lines = await Promise.all(QUOTE_SYMBOLS.map(async symbol => {
    try {
      const response = await fetch(`https://query1.finance.yahoo.com/v8/finance/chart/${symbol}?range=1d&interval=1d`, {
        headers: {"User-Agent": "Mozilla/5.0"}, signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true},
      });
      const m = (await response.json())?.chart?.result?.[0]?.meta;
      const cents = v => typeof v === "number" && v > 0 && v <= 100000 ? Math.round(v * 100) : 0;
      const price = cents(m?.regularMarketPrice), prev = cents(m?.previousClose ?? m?.chartPreviousClose);
      if (!price || !prev) throw Error("Missing quote");
      return `${symbol} ${price} ${prev}`;
    } catch { return `${symbol} 0 0`; }
  }));
  return new Response(lines.join("\n") + "\n", {headers: WIRE});
}

// 16.3.0: Epiphany's Autopilot tab (user/epiphany.c), the one trading rule from nulljosh/epiphany's WHITEPAPER.md:
// hold SSO while the S&P 500 (SPY) is above its 200-day average, else BIL, trading only when the side flips.
// Lines, prices in cents: "have 1", "spy close ma200", "side SSO|BIL", "since days exact" (trading days on this
// side; exact 0 when the flip is older than the history), "sso price prev", "bil price prev", then "c" and "m":
// the last 60 closes and their 200-day averages, for the chart. About 1 KB, inside the 2 KB syscall body.
// Anything missing: "have 0", and the app keeps its labelled sample.
const TREND_POINTS = 60;
function trendWire(closes, sso, bil) {
  if (closes.length < 201) throw Error("short history");
  const ma = [];
  let sum = 0;
  for (let i = 0; i < closes.length; i++) {
    sum += closes[i];
    if (i >= 200) sum -= closes[i - 200];
    ma.push(i >= 199 ? Math.round(sum / 200) : 0);
  }
  const last = closes.length - 1, above = i => closes[i] > ma[i];
  let since = 0, exact = 0;
  for (let i = last; i >= 199; i--) { if (above(i) !== above(last)) { exact = 1; break; } since++; }
  const k = Math.min(TREND_POINTS, closes.length - 199);
  return ["have 1", `spy ${closes[last]} ${ma[last]}`, `side ${above(last) ? "SSO" : "BIL"}`, `since ${since} ${exact}`,
    `sso ${sso[0]} ${sso[1]}`, `bil ${bil[0]} ${bil[1]}`, `c ${closes.slice(-k).join(" ")}`, `m ${ma.slice(-k).join(" ")}`].join("\n") + "\n";
}
async function handleTrend() {
  const chart = async (symbol, range) => {
    const r = await fetch(`https://query1.finance.yahoo.com/v8/finance/chart/${symbol}?range=${range}&interval=1d`, {
      headers: {"User-Agent": "Mozilla/5.0"}, signal: AbortSignal.timeout(8000), cf: {cacheTtl: 600, cacheEverything: true},
    });
    if (!r.ok) throw Error("chart");
    return r.json();
  };
  const cents = v => typeof v === "number" && Number.isFinite(v) && v > 0 && v <= 100000 ? Math.round(v * 100) : 0;
  const quote = d => {
    const m = d?.chart?.result?.[0]?.meta, price = cents(m?.regularMarketPrice), prev = cents(m?.previousClose ?? m?.chartPreviousClose);
    if (!price || !prev) throw Error("quote");
    return [price, prev];
  };
  try {
    const [spy, sso, bil] = await Promise.all([chart("SPY", "2y"), chart("SSO", "1d"), chart("BIL", "1d")]);
    const closes = (spy?.chart?.result?.[0]?.indicators?.quote?.[0]?.close ?? []).map(cents).filter(Boolean);
    return new Response(trendWire(closes, quote(sso), quote(bil)), {headers: WIRE});
  } catch { return new Response("have 0\n", {headers: WIRE}); }
}

// 30.30.0: Epiphany's fear and greed gauge (user/epiphany.c), which had shown a fixed 62 since the app arrived. The real
// app's own reading (nulljosh/epiphany server/api/fear-greed.js: CNN's index, or its own gauge from the S&P against its
// 125-day average and the VIX against its 50-day one when CNN refuses). Lines: "have 1", then "mood SCORE" (0 to 100).
// The words (extreme fear, fear, neutral, greed, extreme greed) are worked out on the card from the score, by the real
// app's own bounds, so a rating we do not know can never be drawn. Anything else: "have 0".
const MOOD_URL = "https://epiphany.jaybulb.com/api/fear-greed";
function moodWire(j) {
  const n = typeof j?.score === "number" ? j.score : NaN;
  if (!Number.isFinite(n) || n < 0 || n > 100) return "have 0\n";
  return `have 1\nmood ${Math.round(n)}\n`;
}
async function handleMood() {
  try {
    const r = await fetch(MOOD_URL, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 600, cacheEverything: true}});
    if (!r.ok) throw Error("mood");
    return new Response(moodWire(await r.json()), {headers: WIRE});
  } catch { return new Response("have 0\n", {headers: WIRE}); }
}

// 18.6.0: Epiphany's Situation map as a list (user/epiphany.c). The real app's earthquakes layer
// (nulljosh/epiphany server/api/earthquakes.js): USGS's M2.5 and up of the past day, within 500 km of the caller,
// whose place is Cloudflare's request.cf as for /api/weather. Newest first, five at most. Lines: "have 1",
// "near CITY", then "q MAGx10 KM MINUTES PLACE" (KM from the caller, MINUTES since it happened, PLACE in ASCII).
// No place, or USGS down: "have 0".
const QUAKES_URL = "https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/2.5_day.geojson";
const QUAKE_RADIUS_KM = 500, QUAKE_MAX = 5;
const quakeAscii = s => String(s ?? "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^ -~]/g, "").trim();
function quakeKm(lat1, lon1, lat2, lon2) {   // haversine, as the real app's haversineKm
  const rad = d => d * Math.PI / 180, dLat = rad(lat2 - lat1), dLon = rad(lon2 - lon1);
  const a = Math.sin(dLat / 2) ** 2 + Math.cos(rad(lat1)) * Math.cos(rad(lat2)) * Math.sin(dLon / 2) ** 2;
  return 6371 * 2 * Math.atan2(Math.sqrt(a), Math.sqrt(1 - a));
}
function quakesWire(features, lat, lon, city, now) {
  const rows = (Array.isArray(features) ? features : [])
    .map(f => ({ mag: f?.properties?.mag, place: f?.properties?.place, time: f?.properties?.time, lat: f?.geometry?.coordinates?.[1], lon: f?.geometry?.coordinates?.[0] }))
    .filter(q => [q.mag, q.time, q.lat, q.lon].every(v => typeof v === "number" && Number.isFinite(v)) && q.mag > 0)
    .map(q => ({ ...q, km: quakeKm(lat, lon, q.lat, q.lon) }))
    .filter(q => q.km <= QUAKE_RADIUS_KM)
    .sort((a, b) => b.time - a.time).slice(0, QUAKE_MAX);
  return ["have 1", `near ${city}`, ...rows.map(q =>
    `q ${Math.round(q.mag * 10)} ${Math.round(q.km)} ${Math.max(0, Math.floor((now - q.time) / 60000))} ${quakeAscii(q.place).slice(0, 47) || "unnamed"}`)].join("\n") + "\n";
}
async function handleQuakes(request) {
  const cf = request.cf ?? {};
  const lat = cf.latitude == null ? NaN : Number(cf.latitude), lon = cf.longitude == null ? NaN : Number(cf.longitude);
  if (!Number.isFinite(lat) || !Number.isFinite(lon)) return new Response("have 0\n", {headers: WIRE});
  const city = quakeAscii(cf.city).replace(/[^A-Za-z0-9 .'-]/g, "").slice(0, 20) || "you";
  try {
    const r = await fetch(QUAKES_URL, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true}});
    if (!r.ok) throw Error("usgs");
    return new Response(quakesWire((await r.json())?.features, lat, lon, city, Date.now()), {headers: WIRE});
  } catch { return new Response("have 0\n", {headers: WIRE}); }
}

// 18.7.0: Epiphany's weather warnings (user/epiphany.c), the real app's weather-alerts layer
// (nulljosh/epiphany server/api/weather-alerts.js): in Canada, Environment Canada's GeoMet alerts in a small box
// around the caller (parseGeoMet: one per alert and area, ended ones dropped, risk colour or yellow); in the US,
// the Weather Service's active alerts at the caller's point (Extreme red, Severe orange, the rest yellow). The place
// is request.cf, as for /api/quakes. Worst first (red, orange, yellow, then statements), three at most, ones already over dropped.
// Lines: "have 1", "near CITY", "src ec" or "src nws" or "src none" (no service for the country), then
// "w RANK TEXT" (RANK 3 red, 2 orange, 1 yellow; TEXT "Rainfall warning: Metro Vancouver", ASCII, 60 at most).
// No place, or the service down: "have 0".
const WX_GEOMET = "https://api.weather.gc.ca/collections/weather-alerts/items";
const WX_NWS = "https://api.weather.gov/alerts/active";
const WX_RANK = { red: 3, orange: 2, yellow: 1 }, WX_NWS_COLOUR = { Extreme: "red", Severe: "orange" }, WX_MAX = 3;
const wxOver = (end, now) => { const t = Date.parse(end ?? ""); return Number.isFinite(t) && t < now; };
const wxText = (event, area) => {
  const e = quakeAscii(event), a = quakeAscii(area);
  return ((e ? e[0].toUpperCase() + e.slice(1) : "Weather alert") + (a ? ": " + a : "")).slice(0, 60);
};
function wxRows(src, features, now) {
  const seen = new Set(), rows = [];
  for (const f of Array.isArray(features) ? features : []) {
    const p = f?.properties;
    if (!p || typeof p !== "object") continue;
    if (src === "ec") {
      const id = `${p.alert_name_en}|${p.feature_name_en}`;
      if (p.status_en === "ended" || seen.has(id) || wxOver(p.event_end_datetime ?? p.expiration_datetime, now)) continue;
      seen.add(id);
      rows.push({ rank: WX_RANK[p.risk_colour_en] ?? 1, sub: p.risk_colour_en ? 1 : 0,   // a statement has no colour: after the warnings
                  text: wxText(p.alert_name_en ?? p.alert_short_name_en, p.feature_name_en) });
    } else {
      if (wxOver(p.ends ?? p.expires, now)) continue;
      rows.push({ rank: WX_RANK[WX_NWS_COLOUR[p.severity] ?? "yellow"], sub: 1, text: wxText(p.event, p.areaDesc) });
    }
  }
  return rows.map((r, i) => ({ ...r, i })).sort((a, b) => b.rank - a.rank || b.sub - a.sub || a.i - b.i).slice(0, WX_MAX);
}
function wxalertsWire(src, features, city, now) {
  return ["have 1", `near ${city}`, `src ${src}`, ...(src === "none" ? [] : wxRows(src, features, now)).map(r => `w ${r.rank} ${r.text}`)].join("\n") + "\n";
}
async function handleWxAlerts(request) {
  const cf = request.cf ?? {};
  const lat = cf.latitude == null ? NaN : Number(cf.latitude), lon = cf.longitude == null ? NaN : Number(cf.longitude);
  if (!Number.isFinite(lat) || !Number.isFinite(lon)) return new Response("have 0\n", {headers: WIRE});
  const city = quakeAscii(cf.city).replace(/[^A-Za-z0-9 .'-]/g, "").slice(0, 20) || "you";
  const src = cf.country === "CA" ? "ec" : cf.country === "US" ? "nws" : "none";
  if (src === "none") return new Response(wxalertsWire(src, [], city, Date.now()), {headers: WIRE});
  const d = 0.05, url = src === "ec"
    ? `${WX_GEOMET}?f=json&limit=50&bbox=${lon - d},${lat - d},${lon + d},${lat + d}`
    : `${WX_NWS}?point=${lat.toFixed(4)},${lon.toFixed(4)}`;
  try {
    const r = await fetch(url, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true},
      headers: {"User-Agent": "joshuatree/1.0 (joshuatree.jaybulb.com)", "Accept": "application/geo+json, application/json"}});
    if (!r.ok) throw Error(src);
    const json = await r.json();
    if (!json || !Array.isArray(json.features)) throw Error(src);
    return new Response(wxalertsWire(src, json.features, city, Date.now()), {headers: WIRE});
  } catch { return new Response("have 0\n", {headers: WIRE}); }
}

// Scrounger, local to the visitor: Cloudflare's own geo-IP city, slugged the
// way Craigslist names its areas, against Scrounger's real deal-ranked search
// (scrounge/worker). Unknown area falls back to Vancouver. Wire format:
// first line is the city, then `score|price|neighbourhood|title` rows.
const CURBFIND_API = "https://curbside-api.trommatic.workers.dev/api/search?sort=deal&city=";
// 30.29.0: Scrounger's ranked search now takes about nine seconds (its value vote asks a model), which was past the
// eight this waited: the fetch threw, nothing caught it, and /api/deals answered 500 with error 1101, so the app showed
// its samples. Now the wait is 25 seconds, a failure is a 502 and never a throw, and a city's list is kept in the
// cache: asked again inside half an hour it is served at once, older than that it is still served at once and ranked
// again behind the answer (one ranking at a time for a city). tools/checks/worker-deals-check.mjs holds all of it.
const CURBFIND_FRESH_MS = 30 * 60 * 1000, CURBFIND_KEEP_S = 7 * 86400, CURBFIND_WAIT_MS = 25000;
export async function handleDeals(request, ctx) {
  const clean = v => String(v ?? "").replace(/[^\x20-\x7e]/g, "").replace(/\|/g, " ").trim();
  const slug = c => c.toLowerCase().replace(/[^a-z]/g, "");
  const cache = globalThis.caches?.default;
  const keyOf = (c, what) => new Request(`https://joshuatree.jaybulb.com/__deals/${what}/${slug(c)}`);
  const rank = async c => {   // the wire for one city, kept for next time, or null
    try {
      const res = await fetch(CURBFIND_API + encodeURIComponent(slug(c)), {signal: AbortSignal.timeout(CURBFIND_WAIT_MS)});
      if (!res.ok) return null;
      const items = (await res.json()).items;
      if (!Array.isArray(items)) return null;
      const rows = items.filter(i => i && typeof i.price === "number" && i.price >= 25 && i.title).slice(0, 14).map(i =>
        `${Math.max(0, Math.min(10, Math.round(i.dealScore * 10))) || 0}|$${i.price}|${clean(i.location) || c}|${clean(i.title).slice(0, 60)}`);
      const wire = [c, ...rows].join("\n") + "\n";
      if (cache) await cache.put(keyOf(c, "list"), new Response(wire, {headers: {"Cache-Control": `max-age=${CURBFIND_KEEP_S}`, "X-Made": String(Date.now())}}));
      return wire;
    } catch { return null; }
  };
  const city = clean(request.cf?.city) || "Vancouver";
  for (const c of city === "Vancouver" ? [city] : [city, "Vancouver"]) {
    const kept = cache && await cache.match(keyOf(c, "list"));
    if (kept) {
      if (Date.now() - Number(kept.headers.get("X-Made")) > CURBFIND_FRESH_MS && ctx && !(await cache.match(keyOf(c, "busy")))) {
        await cache.put(keyOf(c, "busy"), new Response("1", {headers: {"Cache-Control": "max-age=60"}}));
        ctx.waitUntil(rank(c));
      }
      return new Response(await kept.text(), {headers: WIRE});
    }
    const made = rank(c);
    ctx?.waitUntil(made);   // it finishes and is kept even when the asker stops waiting
    const wire = await made;
    if (wire) return new Response(wire, {headers: WIRE});
  }
  return new Response("", {status: 502});
}

// Kernel, the public ranked shelf from the real app's REST API
// (bookrank.jaybulb.com/api/books, a read-only GET). The kernel gets
// plain text so its parser stays small: first line is the shelf total, then
// one `rank|rating x100|reviews|badge|title|author|notes` row per book. A
// field never holds a pipe, a newline or a non-ASCII byte, whatever the
// upstream sends. Per-account chapter summaries are not public, so the
// notes line is the summary the OS can show.
const BOOKRANK_API = "https://bookrank.jaybulb.com/api/books?section=ranked&limit=12";
const wireText = (v, max) => String(v ?? "").normalize("NFKD").replace(/[\u0300-\u036f]/g, "").replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"')
  .replace(/[^\x20-\x7e]/g, " ").replace(/\|/g, " ").replace(/\s+/g, " ").trim().slice(0, max);
function bookrankWire(data) {
  const list = Array.isArray(data?.results) ? data.results : [];
  const rows = list.filter(b => b && typeof b.title === "string" && wireText(b.title, 60)).slice(0, 12).map((b, i) => {
    const rank = Number.isInteger(b.rank) && b.rank > 0 && b.rank < 1000 ? b.rank : i + 1;
    const rating = typeof b.rating === "number" && b.rating >= 0 && b.rating <= 5 ? Math.round(b.rating * 100) : 0;
    const badge = Array.isArray(b.badges) && typeof b.badges[0] === "string" ? wireText(b.badges[0], 24) : "";
    return [rank, rating, wireText(b.reviewCount, 24), badge, wireText(b.title, 60), wireText(b.author, 40), wireText(b.notes, 140)].join("|");
  });
  const total = Number.isInteger(data?.total) && data.total >= 0 && data.total < 100000 ? data.total : rows.length;
  return [total, ...rows].join("\n") + "\n";
}
async function handleBooks() {
  let res;
  try { res = await fetch(BOOKRANK_API, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true}}); }
  catch { return new Response("", {status: 502}); }
  if (!res.ok) return new Response("", {status: 502});
  let data;
  try { data = await res.json(); } catch { return new Response("", {status: 502}); }
  const wire = bookrankWire(data);
  if (wire.split("\n").length < 3) return new Response("", {status: 502}); // no usable row: let the OS keep its samples
  return new Response(wire, {headers: WIRE});
}

// Tonchi (was Lexly), "learn anything": the real app's public course packs.
// The App Store rename is not applied and tonchi.jaybulb.com does not
// exist yet, so the address, the /api/lexly route and the LEXLY_* names stay
// as they are: a URL is not a label. Flip LEXLY_SITE when the new host answers.
// (lexly.jaybulb.com/content/catalog.json and /content/courses/<id>.json,
// static read-only files). Two wires for the Tonchi app:
//   /api/lexly            first line the course count, then `id|name|category`
//   /api/lexly?c=<id>     first line the question count, then
//                         `answer index 0-3|question|choice0|choice1|choice2|choice3`
// The OS font draws ASCII only, so a field is kept only if it survives as
// ASCII (accents are stripped, a few letters transliterated). A question
// with any field that does not, or that holds a pipe, or whose four choices
// are not four distinct strings that include the answer, is dropped, never
// bent into something else. Courses are an allowlist: those whose packs keep
// at least 12 readable questions under these rules, 80 of them, which is all
// the app's list holds. 30.29.0 read the real catalog again (151 courses by
// then): ten languages it had dropped left the list, and eleven it had added
// came in (Swahili, Welsh, Irish, Scottish Gaelic, Latin, Esperanto, Tagalog,
// Zulu, Haitian Creole, Guarani, Klingon) with Operating Systems, Poker,
// Personal Finance, Investing, Economics, Philosophy and Psychology. Left out:
// languages written in scripts the font cannot draw (Japanese, Chinese,
// Korean, Russian, Arabic, Hindi, Greek, Hebrew, Ukrainian, Yiddish), Navajo
// and Hawaiian (too few readable questions), and, for room, the newer
// programming, engineering and short math courses. Accented languages
// (Polish, Czech, Turkish, Vietnamese and the like) are offered with their
// accents stripped.
const LEXLY_SITE = "https://lexly.jaybulb.com";
const LEXLY_COURSES = [
  "spanish", "french", "german", "italian", "portuguese", "dutch", "turkish", "polish", "swedish",
  "vietnamese", "indonesian", "czech", "danish", "finnish", "hungarian", "romanian",
  "swahili", "welsh", "irish", "scottish_gaelic", "latin", "esperanto", "tagalog", "zulu", "haitian_creole", "guarani", "klingon",
  "javascript", "python", "rust", "cpp", "java", "go", "sql", "computers", "ai", "hardware",
  "reverse_engineering", "ios_internals", "git_terminal", "html_css", "swift", "dsa", "servers", "databases",
  "c_lang", "typescript", "csharp", "kotlin", "ruby", "php", "bash", "assembly", "haskell", "lua", "operating_systems",
  "calculus", "discrete_math", "fieldbook", "physics", "chemistry", "biology", "astronomy", "astrophysics",
  "anthropology", "anatomy", "physiology", "precalc12", "anatomy12", "chess", "music_theory",
  "music_history", "world_history", "geography",
  "poker", "personal_finance", "investing", "economics", "philosophy", "psychology"
];
const LEXLY_MAX_COURSES = 80, LEXLY_MAX_Q = 20, LEXLY_Q_CHARS = 90, LEXLY_C_CHARS = 60, LEXLY_MAX_BYTES = 5800;
const LEXLY_TYPES = new Set(["mathChoice", "translation", "cloze"]);
const LEXLY_FOLD = {"ß": "ss", "æ": "ae", "Æ": "AE", "ø": "o", "Ø": "O", "ł": "l", "Ł": "L", "đ": "d", "Đ": "D", "ı": "i", "œ": "oe", "Œ": "OE", "ð": "d", "þ": "th"};
// Plain ASCII, one line, at most max characters, or null when the text cannot
// survive as it is (non-ASCII left over, a pipe, empty, too long). With cut set,
// too long is cut instead (a course name is a label; a question never is).
function lexlyText(v, max, cut = false) {
  if (typeof v !== "string") return null;
  const s = v.replace(/[ßæÆøØłŁđĐıœŒðþ]/g, c => LEXLY_FOLD[c])
    .normalize("NFKD").replace(/[̀-ͯ]/g, "").replace(/[¿¡]/g, "")
    .replace(/[‘’]/g, "'").replace(/[“”]/g, '"').replace(/[–—]/g, "-").replace(/…/g, "...")
    .replace(/[\s ]+/g, " ").trim();
  if (!s || (s.length > max && !cut) || /[^\x20-\x7e]/.test(s) || s.includes("|")) return null;
  return s.slice(0, max).trim();
}
function lexlyQuestions(pack) {
  const out = [];
  for (const u of Array.isArray(pack?.units) ? pack.units : [])
    for (const l of Array.isArray(u?.lessons) ? u.lessons : [])
      for (const e of Array.isArray(l?.exercises) ? l.exercises : []) {
        if (!e || !LEXLY_TYPES.has(e.type) || !Array.isArray(e.choices) || e.choices.length !== 4) continue;
        const q = lexlyText(e.question, LEXLY_Q_CHARS), a = lexlyText(e.answer, LEXLY_C_CHARS);
        const c = e.choices.map(x => lexlyText(x, LEXLY_C_CHARS));
        if (!q || !a || c.includes(null) || new Set(c).size !== 4) continue;
        const idx = c.indexOf(a);
        if (idx >= 0) out.push([idx, q, ...c].join("|"));
      }
  return out;
}
function lexlyCourseWire(catalog) {
  const seen = new Set(), rows = []; let bytes = 8;
  for (const [cat, group] of Object.entries(catalog?.categories ?? {}))
    for (const s of Array.isArray(group?.subjects) ? group.subjects : []) {
      const id = s?.id, name = lexlyText(s?.name, 40, true), kind = lexlyText(String(cat).replace(/_/g, " "), 12, true);   // 30.29.0: "computer_science" was over 12 characters and took its eight courses out of the list; a category is a label, so it is cut
      if (typeof id !== "string" || !LEXLY_COURSES.includes(id) || seen.has(id) || !name || !kind) continue;
      seen.add(id);
      const row = [id, name, kind].join("|");
      if (rows.length < LEXLY_MAX_COURSES && bytes + row.length + 1 <= LEXLY_MAX_BYTES) { rows.push(row); bytes += row.length + 1; }
    }
  return [rows.length, ...rows].join("\n") + "\n";
}
function lexlyQuestionWire(pack) {
  const all = lexlyQuestions(pack);
  // An even spread through the course, not the first twenty, so every unit is in the drill.
  const pick = all.length <= LEXLY_MAX_Q ? all : Array.from({length: LEXLY_MAX_Q}, (_, i) => all[Math.floor(i * all.length / LEXLY_MAX_Q)]);
  const rows = []; let bytes = 8;
  for (const r of pick) { if (bytes + r.length + 1 > LEXLY_MAX_BYTES) break; rows.push(r); bytes += r.length + 1; }
  return [rows.length, ...rows].join("\n") + "\n";
}
async function handleLexly(url) {
  const course = url.searchParams.get("c");
  if (course !== null && !(/^[a-z0-9_]{1,24}$/.test(course) && LEXLY_COURSES.includes(course))) return new Response("", {status: 404});
  let res;
  try { res = await fetch(LEXLY_SITE + (course === null ? "/content/catalog.json" : `/content/courses/${course}.json`), {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 3600, cacheEverything: true}}); }
  catch { return new Response("", {status: 502}); }
  if (!res.ok) return new Response("", {status: 502});
  let data;
  try { data = await res.json(); } catch { return new Response("", {status: 502}); }
  const wire = course === null ? lexlyCourseWire(data) : lexlyQuestionWire(data);
  if (wire.split("\n").length < (course === null ? 3 : 6)) return new Response("", {status: 502}); // too few usable rows: let the OS keep its Spanish set
  return new Response(wire, {headers: WIRE});
}

// Hikko, the idea forum: the real app's public, read-only post feed
// (hikko.jaybulb.com/api/posts, no login, no token). The list call
// (?limit=12) has the title, score and category; the body and the plan only come
// from the one-post call (?id=), so the top twelve are read in parallel. Wire:
//   first line the row count, then `votes|category|title|text|plan`
// Text is ASCII, one line, cut to a cap with "..." and never holds a pipe. A
// post with no readable title is dropped. A post whose body call fails keeps its
// row with empty text, so the OS still shows the idea. No write path: this
// route never sends a vote, a post or a header from the guest.
const HIKKO_API = "https://hikko.jaybulb.com/api/posts";
const HIKKO_MAX_ROWS = 12, HIKKO_TITLE = 60, HIKKO_CAT = 14, HIKKO_TEXT = 150, HIKKO_PLAN = 200, HIKKO_MAX_BYTES = 5800;
function hikkoText(v, max) {
  if (typeof v !== "string") return "";
  const s = wireText(v.replace(/[\u2013\u2014]/g, "-").replace(/\u2026/g, "..."), 100000);
  if (s.length <= max) return s;
  return s.slice(0, max - 3).replace(/\s+\S*$/, "").trim() + "...";
}
function hikkoWire(list, bodies) {
  const rows = []; let bytes = 8;
  for (const p of Array.isArray(list) ? list : []) {
    if (rows.length >= HIKKO_MAX_ROWS) break;
    const title = hikkoText(p?.title, HIKKO_TITLE);
    if (!title) continue;
    const votes = Number.isInteger(p.score) && p.score > 0 && p.score < 100000 ? p.score : 0;
    const b = (p.id && bodies?.[p.id]) || {};
    const row = [votes, hikkoText(p.category, HIKKO_CAT), title, hikkoText(b.content, HIKKO_TEXT), hikkoText(b.enrichmentPlan, HIKKO_PLAN)].join("|");
    if (bytes + row.length + 1 > HIKKO_MAX_BYTES) break;
    rows.push(row); bytes += row.length + 1;
  }
  return [rows.length, ...rows].join("\n") + "\n";
}
async function hikkoGet(url) {
  const res = await fetch(url, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true}});
  if (!res.ok) throw new Error("http " + res.status);
  return res.json();
}
async function handleHikko() {
  let list;
  try { list = (await hikkoGet(`${HIKKO_API}?limit=${HIKKO_MAX_ROWS}`))?.posts; }
  catch { return new Response("", {status: 502}); }
  if (!Array.isArray(list)) return new Response("", {status: 502});
  const top = list.slice(0, HIKKO_MAX_ROWS).filter(p => typeof p?.id === "string" && /^[A-Za-z0-9_-]{1,64}$/.test(p.id));
  const got = await Promise.allSettled(top.map(p => hikkoGet(`${HIKKO_API}?id=${p.id}`)));
  const bodies = {};
  top.forEach((p, i) => { if (got[i].status === "fulfilled" && got[i].value?.post) bodies[p.id] = got[i].value.post; });
  const wire = hikkoWire(top, bodies);
  if (wire.split("\n").length < 3) return new Response("", {status: 502}); // no usable row: let the OS keep its demo ideas
  return new Response(wire, {headers: WIRE});
}

// Eponym (30.42.0): one word's meanings and where it came from, from the real app's public API, which reads Wiktionary. Wire:
//   "have 1", "word W", up to eight "d POS|meaning", up to ten "o LANGUAGE|old word|relation" nearest first, or "have 0" for
// a word it does not have. ASCII only, as the OS draws it: old letters are spelled out (ash as ae, thorn as th, Greek in Latin letters).
const EPONYM_API = "https://eponym.jaybulb.com/api/word/";
const EPONYM_LANGS = {"enm": "Middle English", "ang": "Old English", "gmw-pro": "Proto-West Germanic", "gem-pro": "Proto-Germanic", "ine-pro": "Proto-Indo-European", "la": "Latin", "la-med": "Medieval Latin", "NL.": "New Latin", "grc": "Ancient Greek", "gkm": "Byzantine Greek", "fro": "Old French", "fr": "French", "frm": "Middle French", "non": "Old Norse", "nl": "Dutch", "de": "German", "es": "Spanish", "it": "Italian", "itc-pro": "Proto-Italic", "ar": "Arabic", "sa": "Sanskrit", "la-new": "New Latin", "la-lat": "Late Latin", "LL.": "Late Latin", "la-vul": "Vulgar Latin", "la-ecc": "Ecclesiastical Latin", "ML.": "Medieval Latin", "frk": "Frankish", "xno": "Anglo-Norman", "dum": "Middle Dutch", "gml": "Middle Low German", "goh": "Old High German", "gmh": "Middle High German", "sla-pro": "Proto-Slavic", "cel-pro": "Proto-Celtic", "grk-pro": "Proto-Hellenic", "iir-pro": "Proto-Indo-Iranian"};
const EPONYM_LETTERS = {"\u00e6": "ae", "\u00c6": "Ae", "\u0153": "oe", "\u00fe": "th", "\u00de": "Th", "\u00f0": "d", "\u00d0": "D", "\u00f8": "o", "\u00d8": "O", "\u00df": "ss", "\u0142": "l", "\u0111": "d",
  "\u0259": "e", "\u014b": "ng", "\u021d": "gh", "\u01bf": "w", "\u0263": "g", "\u03b8": "th", "\u03c6": "ph", "\u03c7": "kh", "\u03c8": "ps", "\u03b7": "e", "\u03c9": "o", "\u03c2": "s", "\u03bf": "o",
  "\u2013": "-", "\u2014": "-", "\u2026": "...", ...Object.fromEntries([..."\u03b1\u03b2\u03b3\u03b4\u03b5\u03b6\u03b9\u03ba\u03bb\u03bc\u03bd\u03be\u03c0\u03c1\u03c3\u03c4\u03c5"].map((c, i) => [c, "abgdeziklmnxprsty"[i]]))};
function eponymText(v, max) {
  if (typeof v !== "string") return "";
  const s = [...v.normalize("NFD").replace(/[\u0391-\u03a9]/g, c => c.toLowerCase())].map(c => EPONYM_LETTERS[c] ?? c).join("");
  const t = wireText(s.replace(/\|/g, "/"), 100000).trim();
  return t.length <= max ? t : t.slice(0, max - 3).replace(/\s+\S*$/, "").trim() + "...";
}
function eponymWire(d) {
  const word = eponymText(d?.word, 40), defs = [], from = [];
  for (const g of Array.isArray(d?.definitions) ? d.definitions : [])
    for (const x of (Array.isArray(g?.definitions) ? g.definitions : []).slice(0, 3)) {
      const t = eponymText(x, 180);
      if (t && defs.length < 8) defs.push(`d ${eponymText(g.pos, 16) || "Word"}|${t}`);
    }
  for (const e of (Array.isArray(d?.etymology) ? d.etymology : []).slice(0, 10)) {
    const lang = eponymText(EPONYM_LANGS[e?.langCode] ?? EPONYM_NAMES.of(e?.langCode), 28), old = eponymText(e?.ancestor, 36);
    if (lang && /[a-z]/i.test(old)) from.push(`o ${lang}|${old}|${["inherited", "derived", "borrowed"].includes(e.relation) ? e.relation : "from"}`);
  }
  return word && defs.length + from.length ? ["have 1", `word ${word}`, ...defs, ...from].join("\n") + "\n" : "have 0\n";
}
const EPONYM_NAMES = {of(code) { try { const n = new Intl.DisplayNames(["en"], {type: "language"}).of(code); return n === code ? "" : n; } catch { return ""; } }};
async function handleEponym(url) {
  const w = (url.searchParams.get("w") ?? "").trim().toLowerCase();
  if (!/^[a-z][a-z' -]{0,39}$/.test(w)) return new Response("", {status: 400});
  let d;
  try {
    const r = await fetch(EPONYM_API + encodeURIComponent(w), {signal: AbortSignal.timeout(10000), cf: {cacheTtl: 3600, cacheEverything: true}});
    if (!r.ok) return new Response("", {status: 502});
    d = await r.json();
  } catch { return new Response("", {status: 502}); }
  return new Response(eponymWire(d), {headers: WIRE});
}

// Elah on the Pi (user/elah.c), 30.45.0: a piece of one of the real app's nine Bibles, as its own file has it, under a line that says
// how big the whole is. The Pi takes at most 64 KB a call. Cut from the bytes, never parsed: 4 MB of JSON is too much work a piece.
const ELAH_STEP = 60000, ELAH_BIBLES = new Set(["kjv", "bsb", "asv", "nheb", "ylt", "darby", "webster", "bbe", "geneva"]);
// One of Elah's engravings for the Pi: the app's own file, made small enough for a reply. It is white lines on nothing, so it goes on black.
async function handleElahPlate(url, env) {
  const id = url.searchParams.get("id") ?? "", none = (status) => new Response("", {status});
  if (!/^\d{3}[a-z]?$/.test(id)) return none(400);
  try {
    const r = await fetch(`https://elah.jaybulb.com/v/plates/plate-${id}.png`, {signal: AbortSignal.timeout(8000), cf: {cacheTtl: 86400, cacheEverything: true}});
    if (!r.ok || !env?.IMAGES) return none(502);
    const small = await (await env.IMAGES.input(r.body).transform({width: 480, height: 480, fit: "scale-down", background: "#000000"}).output({format: "image/jpeg", quality: 70})).response().arrayBuffer();
    if (!small.byteLength || small.byteLength > 60000) return none(502);
    return new Response(small, {headers: {"Content-Type": "image/jpeg", "Cache-Control": "max-age=86400"}});
  } catch { return none(502); }
}
async function handleElah(url) {
  const v = url.searchParams.get("v") ?? "", o = url.searchParams.get("o") ?? "";
  if (!ELAH_BIBLES.has(v) || !/^\d{1,7}$/.test(o) || o % ELAH_STEP) return new Response("", {status: 400});
  try {
    const r = await fetch(`https://elah.jaybulb.com/v/${v}.json`, {signal: AbortSignal.timeout(15000), cf: {cacheTtl: 86400, cacheEverything: true}});
    if (!r.ok) return new Response("", {status: 502});
    const all = new Uint8Array(await r.arrayBuffer());
    if (all[0] !== 0x5b || all.length > 5e6) return new Response("", {status: 502});   // a page, not the file
    if (+o >= all.length) return new Response("", {status: 400});
    return new Response(new Blob([`size ${all.length}\n`, all.subarray(+o, +o + ELAH_STEP)]), {headers: WIRE});
  } catch { return new Response("", {status: 502}); }
}

// Bugle on the Pi (user/bugle.c), 30.46.0: the real app's newsrooms (its web/seeds.js) and its grouping (web/coverage.js), done here
// once for everyone, as text: "have 1", "at SECONDS", then a story a line, "t " for the five most newsrooms carry today and "s " for the
// rest, publishers|left|center|right|seconds|newsroom|headline|first lines, each with up to six "a newsroom|headline" under it for
// the others' copies. A feed is a stranger's: ASCII only, no pipes, every count and length capped, 20 stories a feed, 60 in all.
const BUGLE_FEEDS = [   // newsroom, feed, lean (-2 left to 2 right, null unrated: Bugle's own rating), publisher
  ["The Guardian", "https://www.theguardian.com/world/rss", -1, "The Guardian"],
  ["NPR", "https://feeds.npr.org/1001/rss.xml", -1, "NPR"],
  ["BBC", "https://feeds.bbci.co.uk/news/world/rss.xml", 0, "BBC"],
  ["Global News", "https://globalnews.ca/feed/", 0, "Global News"],
  ["NBC News", "https://feeds.nbcnews.com/nbcnews/public/news", -1, "NBC News"],
  ["Wall Street Journal", "https://feeds.content.dowjones.io/public/rss/RSSWorldNews", 1, "Wall Street Journal"],
  ["National Post", "https://nationalpost.com/feed", 1, "National Post"],
  ["Fox News", "https://moxie.foxnews.com/google-publisher/latest.xml", 2, "Fox News"],
  ["NY Post", "https://nypost.com/feed/", 2, "NY Post"],
  ["NY Post Opinion", "https://nypost.com/opinion/feed/", 2, "NY Post"],
  ["Daily Wire", "https://www.dailywire.com/feeds/rss.xml", 2, "Daily Wire"],
  ["Vancouver Sun", "https://vancouversun.com/feed", 0, "Postmedia BC"],
  ["The Province", "https://theprovince.com/feed", 0, "Postmedia BC"],
  ["Hacker News", "https://hnrss.org/frontpage", null, "Hacker News"],
  ["Daring Fireball", "https://daringfireball.net/feeds/main", null, "Daring Fireball"],
  ["Wired", "https://www.wired.com/feed/rss", null, "Wired"],
  ["The Verge", "https://www.theverge.com/rss/index.xml", null, "The Verge"],
  ["Ars Technica", "https://feeds.arstechnica.com/arstechnica/index", null, "Ars Technica"],
  ["TechCrunch", "https://techcrunch.com/feed/", null, "TechCrunch"],
  ["MacRumors", "https://feeds.macrumors.com/MacRumors-All", null, "MacRumors"],
  ["9to5Mac", "https://9to5mac.com/feed/", null, "9to5Mac"],
  ["AppleInsider", "https://appleinsider.com/rss/news/", null, "AppleInsider"],
  ["Macworld", "https://www.macworld.com/feed", null, "Macworld"],
  ["Six Colors", "https://sixcolors.com/feed/", null, "Six Colors"],
];
const BUGLE_STOP = new Set(('the a an of to in on for and or as at by is are was with after over from amid says say new this that it its his her ' +
  'their they we you but not has have had will would could should about into more than what when who how why been being were where which').split(" "));
const BUGLE_NAMED = {amp: "&", lt: "<", gt: ">", quot: '"', apos: "'", nbsp: " ", rsquo: "'", lsquo: "'", rdquo: '"', ldquo: '"', mdash: "-", ndash: "-", hellip: "..."};
const bugleDecode = (s) => s.replace(/&#(x[0-9a-f]{1,6}|[0-9]{1,7});|&([a-z]{2,6});/gi, (m, n, w) => {
  if (w) return BUGLE_NAMED[w.toLowerCase()] ?? m;
  const v = /^x/i.test(n) ? parseInt(n.slice(1), 16) : +n;
  return v > 0 && v <= 0x10FFFF ? String.fromCodePoint(v) : " ";
});
function buglePlain(s, max) {   // a field of a feed as plain words: unwrapped, unescaped, its tags gone
  s = s.slice(0, 20000).replace(/<!\[CDATA\[|\]\]>/g, "");
  if (!/<[a-z]/i.test(s)) s = bugleDecode(s);
  s = s.replace(/<(script|style|figure)\b[^]*?<\/\1>/gi, " ").replace(/<\/?(em|strong|b|i|a|span)\b[^>]*>/gi, "").replace(/<[^>]*>/g, " ");
  return eponymText(bugleDecode(bugleDecode(s)).replace(/\s+/g, " "), max);
}
function bugleParse(xml, [source, , lean, publisher], now) {
  const out = [], tag = (b, ...names) => { for (const n of names) { const m = b.match(new RegExp(`<${n}(?:\\s[^>]*)?>([^]*?)</${n}>`, "i")); if (m && m[1].trim()) return m[1]; } return ""; };
  for (const [, , b] of xml.slice(0, 1500000).matchAll(/<(item|entry)\b[^>]*>([^]*?)<\/\1>/gi)) {
    const title = buglePlain(tag(b, "title"), 200), when = Date.parse(tag(b, "pubDate", "published", "updated", "dc:date").replace(/<!\[CDATA\[|\]\]>/g, "").trim());
    if (title && when > now - 7 * 864e5) out.push({source, lean, publisher, title, date: Math.min(when, now), raw: [tag(b, "description", "summary"), tag(b, "content:encoded", "content")]});
    if (out.length === 20) break;
  }
  return out;
}
function bugleWords(t) { return new Set(t.toLowerCase().replace(/[^a-z0-9 ]/g, " ").split(/\s+/).filter(w => w.length > 2 && !BUGLE_STOP.has(w))); }
function bugleStories(entries, now) {   // the newest seeds each story; same: two words in common and half of the shorter headline's
  const df = new Map(), cut = Math.max(8, Math.floor(entries.length / 40)), groups = [];
  for (const e of entries) for (const w of e.kw = bugleWords(e.title)) df.set(w, (df.get(w) || 0) + 1);
  for (const e of [...entries].sort((a, b) => b.date - a.date)) {
    for (const w of e.kw) if (df.get(w) > cut) e.kw.delete(w);
    const hit = e.kw.size && groups.find(g => { let n = 0; for (const w of e.kw) if (g[0].kw.has(w)) n++; return n >= 2 && n / Math.min(g[0].kw.size, e.kw.size) >= .5; });
    if (hit) hit.push(e); else groups.push([e]);
  }
  const all = groups.map(g => {
    const sides = [new Set(), new Set(), new Set()];
    for (const e of g) if (e.lean !== null) sides[Math.sign(e.lean) + 1].add(e.publisher);
    return {g, sides: sides.map(s => s.size), pubs: new Set(g.map(e => e.publisher)).size};
  });
  const top = all.filter(s => s.pubs > 1 && now - s.g[0].date < 864e5).sort((a, b) => b.pubs - a.pubs || b.g[0].date - a.g[0].date).slice(0, 5);
  return [...top.map(s => ({...s, top: true})), ...all.filter(s => !top.includes(s))];
}
function bugleWire(entries, now) {
  let out = `have 1\nat ${Math.floor(now / 1000)}\n`;
  for (const {g, sides, pubs, top} of bugleStories(entries, now).slice(0, 60)) {
    const e = g[0], [short, long] = e.raw.map(r => buglePlain(r, 700));
    let s = `${top ? "t" : "s"} ${pubs}|${sides.join("|")}|${Math.floor(e.date / 1000)}|${eponymText(e.source, 24)}|${e.title}|${long.length > short.length ? long : short}\n`;
    for (const a of g.filter(a => a.source !== e.source).slice(0, 6)) s += `a ${eponymText(a.source, 24)}|${a.title}\n`;
    if (out.length + s.length > 60000) break;   // a Pi takes 64 KB
    out += s;
  }
  return out;
}
async function handleBugle(now = Date.now()) {
  const cache = globalThis.caches?.default, key = "https://joshuatree.jaybulb.com/api/bugle-made";   // one reading of the feeds serves every Pi for five minutes
  const kept = await cache?.match(key); if (kept) return new Response(kept.body, {headers: WIRE});
  const got = await Promise.all(BUGLE_FEEDS.map(async (f) => {
    try {
      const r = await fetch(f[1], {headers: {"User-Agent": "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15 Bugle/1.0 (+https://bugle.jaybulb.com)"}, signal: AbortSignal.timeout(8000), cf: {cacheTtl: 300, cacheEverything: true}});
      return r.ok ? bugleParse(await r.text(), f, now) : [];
    } catch { return []; }   // one newsroom down is one newsroom fewer
  }));
  const entries = got.flat();
  if (!entries.length) return new Response("", {status: 502});
  const text = bugleWire(entries, now);
  await cache?.put(key, new Response(text, {headers: {"Cache-Control": "max-age=300"}}));
  return new Response(text, {headers: WIRE});
}

// Cartons on the Pi (user/cartons.c), 30.47.0: one UPS number, read by the real app's own route. That takes 15 to 30 seconds, as a browser
// has to load UPS's page, and a Pi has one connection for everything. So the first ask is answered "wait" at once, the reading goes on
// here, and the app asks again every few seconds until it is in the cache. "have 1", then "wait", "none" (UPS cannot find it), "down", or
// "s delivered|day since 1970, 0 with none|that day in words|status|last scan|service|ship to" and up to eight "p 2 done, 1 now, 0 to come|step".
function cartonsWire(j) {
  const w = (v, n) => typeof v === "string" ? eponymText(v, n) : "";
  const ms = /^\d{4}-\d\d-\d\d$/.test(j.etaDate ?? "") ? Date.parse(j.etaDate) : NaN, d = Number.isFinite(ms) && ms > 0 ? new Date(ms) : null;
  const words = d ? d.toLocaleDateString("en-US", {weekday: "long", month: "long", day: "numeric", timeZone: "UTC"}) : "";
  const steps = (Array.isArray(j.steps) ? j.steps : []).slice(0, 8).filter(s => w(s?.name, 30)).map(s => `p ${s.state === "completed" ? 2 : s.state === "active" ? 1 : 0}|${w(s.name, 30)}\n`);
  return `s ${j.delivered === true ? 1 : 0}|${d ? ms / 864e5 : 0}|${words}|${w(j.status, 40) || "In transit"}|${w(j.lastLocation, 46)}|${w(j.service, 40)}|${w(j.shipTo, 40)}\n${steps.join("")}`;
}
async function handleCartons(url, ctx) {
  const n = url.searchParams.get("n") ?? "";
  if (!/^1Z[0-9A-Z]{16}$/.test(n)) return new Response("", {status: 400});
  const cache = globalThis.caches?.default, key = `https://joshuatree.jaybulb.com/__cartons/${n}`;
  const keep = (text, s) => cache?.put(key, new Response(text, {headers: {"Cache-Control": `max-age=${s}`}}));
  const kept = await cache?.match(key); if (kept) return new Response(await kept.text(), {headers: WIRE});
  const look = async () => {
    let text = "down\n", s = 30;
    try {
      const r = await fetch(`https://cartons.jaybulb.com/api/track/${n}`, {signal: AbortSignal.timeout(28000)});
      if (r.status === 404) { text = "none\n"; s = 300; }
      else if (r.ok) { const j = await r.json(); if (j?.number === n) { text = cartonsWire(j); s = 900; } }
    } catch {}
    await keep("have 1\n" + text, s);
    return new Response("have 1\n" + text, {headers: WIRE});
  };
  if (!cache || !ctx) return look();
  await keep("have 1\nwait\n", 35);   // also what stops a second reading while this one runs; if this one dies, the next ask after it starts over
  ctx.waitUntil(look());
  return new Response("have 1\nwait\n", {headers: WIRE});
}

// Co-Stanza on the Pi (user/costanza.c), 30.48.0: the newest fifty poems of the real app's public list, as text: "have 1", then for each
// "n eight letters of its id|date|poet|title" and an "l " row for every line of it, blank ones too, since the lines are the poem. ASCII only
// (the Pi's font has no accents), so a poem in letters it cannot show at all stays out. 6,000 letters a poem, 60,000 in all.
function costanzaWire(poems) {
  let out = "have 1\n";
  for (const p of Array.isArray(poems) ? poems.slice(0, 50) : []) {
    if (!/^[0-9a-f]{8}-/.test(p?.id ?? "") || typeof p.body !== "string") continue;
    const day = new Date(p.created_at), letters = (s) => (s.match(/[\p{L}\p{N}]/gu) || []).length;
    const all = p.body.replace(/\r\n?/g, "\n").replace(/^(?:[ \t]*\n)+|\s+$/g, "").split("\n"), lines = []; let size = 0, was = 0;
    for (const l of all) {
      const t = l.replace(/\t/g, "    "), s = " ".repeat(Math.min(20, t.search(/\S|$/))) + eponymText(t.slice(0, 5900), 5900), full = (size += s.length + 3) > 6000 || lines.length === 400;
      if (!full) { lines.push(s.trimEnd()); was += letters(t.slice(0, 5900)); }
      if (full || t.length > 5900) { lines.push("", "(The rest is on costanza.jaybulb.com.)"); break; }
    }
    const pen = eponymText(p.pen_name, 40), title = eponymText(p.title, 100) || "Untitled";
    if (!pen || !was || letters(lines.join("")) * 2 < was || isNaN(day)) continue;
    const s = `n ${p.id.slice(0, 8)}|${day.toLocaleDateString("en-US", {month: "short", day: "numeric", year: "numeric", timeZone: "UTC"})}|${pen}|${title}\n` + lines.map(l => `l ${l}\n`).join("");
    if (out.length + s.length > 60000) break;   // a Pi takes 64 KB
    out += s;
  }
  return out;
}
async function handleCostanza() {
  const cache = globalThis.caches?.default, key = "https://joshuatree.jaybulb.com/api/costanza-made";   // one reading serves every Pi for five minutes
  const kept = await cache?.match(key); if (kept) return new Response(kept.body, {headers: WIRE});
  try {
    const r = await fetch("https://api.jaybulb.com/rest/stanza_poems?select=id,pen_name,title,body,created_at&order=created_at.desc&limit=50", {signal: AbortSignal.timeout(8000)});
    const text = r.ok ? costanzaWire(await r.json()) : "";
    if (!text.includes("\nn ")) return new Response("", {status: 502});
    await cache?.put(key, new Response(text, {headers: {"Cache-Control": "max-age=300"}}));
    return new Response(text, {headers: WIRE});
  } catch { return new Response("", {status: 502}); }
}

// Sighting on the Pi (user/sighting.c), 30.49.0: the pets of the real app's public board, as text: "have 1", then for each
// "n eight letters of its id|L, F or R (lost, found, reunited)|name|species|colour|sex|place|last seen|posted|reward|tag|who to call|1 when it
// has a photo|notes". What the site shows anyone, and nothing it does not. /api/sighting/photo?id= is one of those pets' photos, 480 at most
// on its long side, since a Pi takes 64 KB and the real ones are megabytes. Only a photo on the board, in our own store, is ever fetched.
const PETS_FROM = "https://api.jaybulb.com/rest/listings?select=id,created_at,type,pet_name,species,color,description,tag_number,last_seen_location,photo_url,contact_phone,contact_email,status,reward,sex,last_seen_at&order=created_at.desc&limit=60";
const PET_PHOTOS = "https://api.jaybulb.com/storage/pet-photos/";
const petPhoto = (p) => typeof p?.photo_url === "string" && p.photo_url.startsWith(PET_PHOTOS) && /^[\w.-]+$/.test(p.photo_url.slice(PET_PHOTOS.length)) ? p.photo_url : "";
function sightingWire(pets) {
  const day = (v) => isNaN(new Date(v)) ? "" : new Date(v).toLocaleDateString("en-US", {month: "short", day: "numeric", year: "numeric", timeZone: "UTC"});
  let out = "have 1\n";
  for (const p of Array.isArray(pets) ? pets.slice(0, 60) : []) {
    const species = eponymText(p?.species, 30), place = eponymText(p?.last_seen_location, 120), colour = eponymText(p?.color, 80), seen = eponymText(p?.last_seen_at, 40);
    if (!/^[0-9a-f]{8}-/.test(p?.id ?? "") || !species || !place || !["lost", "found"].includes(p.type)) continue;
    const row = [p.id.slice(0, 8), p.status === "resolved" ? "R" : p.type === "lost" ? "L" : "F", eponymText(p.pet_name, 40) || eponymText(`${colour} ${species}`, 60), species, colour, eponymText(p.sex, 20), place,
      /^\d{4}-\d\d-\d\d/.test(seen) ? day(seen) || seen : seen, day(p.created_at), eponymText(p.reward, 30), eponymText(p.tag_number, 40),
      [eponymText(p.contact_phone, 60), eponymText(p.contact_email, 80)].filter(Boolean).join(" or "), petPhoto(p) ? "1" : "", eponymText(p.description, 1500)];
    const s = `n ${row.join("|")}\n`;
    if (out.length + s.length > 60000) break;
    out += s;
  }
  return out;
}
async function petBoard() {   // one reading serves every Pi, and the photos, for five minutes
  const cache = globalThis.caches?.default, key = "https://joshuatree.jaybulb.com/api/sighting-made";
  const kept = await cache?.match(key); if (kept) return kept.json();
  const r = await fetch(PETS_FROM, {signal: AbortSignal.timeout(8000)}), pets = r.ok ? await r.json() : null;
  if (!sightingWire(pets).includes("\nn ")) return null;
  await cache?.put(key, Response.json(pets, {headers: {"Cache-Control": "max-age=300"}}));
  return pets;
}
async function handleSighting() {
  try { const pets = await petBoard(); return pets ? new Response(sightingWire(pets), {headers: WIRE}) : new Response("", {status: 502}); }
  catch { return new Response("", {status: 502}); }
}
async function handleSightingPhoto(url, env) {
  const id = url.searchParams.get("id") ?? "", none = (status) => new Response("", {status});
  if (!/^[0-9a-f]{8}$/.test(id)) return none(400);
  try {
    const from = petPhoto((await petBoard())?.find((p) => p?.id?.startsWith(id + "-"))), cache = globalThis.caches?.default;
    if (!from) return none(404);
    const key = "https://joshuatree.jaybulb.com/api/sighting-photo/" + from.slice(PET_PHOTOS.length), headers = {"Content-Type": "image/jpeg", "Cache-Control": "max-age=86400"};
    const kept = await cache?.match(key); if (kept) return new Response(kept.body, {headers});
    const r = await fetch(from, {signal: AbortSignal.timeout(8000)});
    if (!r.ok || !env?.IMAGES) return none(502);
    const small = await (await env.IMAGES.input(r.body).transform({width: 480, height: 480, fit: "scale-down"}).output({format: "image/jpeg", quality: 70})).response().arrayBuffer();
    if (!small.byteLength || small.byteLength > 60000) return none(502);
    await cache?.put(key, new Response(small, {headers}));
    return new Response(small, {headers});
  } catch { return none(502); }
}

// 30.55.0: GET /api/atlin?at=lat,lng&cc=CA&city=Langley&mode=rent, what Atlin on the Pi (user/atlin.c) lists. Atlin's own live search,
// trimmed and ranked as Atlin ranks it (src/lib/deals.js): how far under the typical price of its bedroom count in the same search a home
// sits. "have 1\n", then per home "n price|currency|beds|sqft|deal|days|type|source|title|area|id". One search an hour per place.
const ATLIN_FROM = "https://atlin.jaybulb.com/api/listings";
function atlinWire(listings) {
  const count = (v, most) => (Number.isFinite(+v) && +v > 0 ? Math.min(Math.round(+v), most) : 0);
  const homes = (Array.isArray(listings) ? listings : []).filter((l) => count(l?.price, 1e9) && eponymText(l?.address, 90));
  const groups = new Map();
  for (const l of homes) { const k = Math.floor(+l.beds || 0); if (!groups.has(k)) groups.set(k, []); groups.get(k).push(+l.price); }
  for (const g of groups.values()) g.sort((a, b) => a - b);
  const deal = (l) => {
    const g = groups.get(Math.floor(+l.beds || 0)), m = g.length >> 1;
    if (g.length < 3 || /\broom\b/i.test(l.address)) return 0;
    const typical = g.length % 2 ? g[m] : (g[m - 1] + g[m]) / 2, d = Math.round(((typical - l.price) / typical) * 100);
    return d > 60 ? 0 : Math.max(d, -999);   // over 60% under is a room share or a typo, not a find
  };
  let out = "have 1\n";
  for (const [l, d] of homes.map((l) => [l, deal(l)]).sort((a, b) => b[1] - a[1] || a[0].price - b[0].price).slice(0, 60)) {
    const id = eponymText(l.id, 40).replace(/[^A-Za-z0-9._-]/g, "") || "x";
    const row = [count(l.price, 1e9), eponymText(l.currency, 3), count(l.beds, 99), count(l.sqft, 1e6), d, count(l.listedDaysAgo, 9999), eponymText(l.type, 12), eponymText(l.source, 20), eponymText(l.address, 90), eponymText(l.neighborhood, 40), id];
    out += `n ${row.join("|")}\n`;
  }
  return out;
}
async function handleAtlin(url) {
  const [lat, lng] = (url.searchParams.get("at") ?? "").split(",").map(Number);
  const cc = url.searchParams.get("cc") ?? "", city = url.searchParams.get("city") ?? "", mode = url.searchParams.get("mode");
  if (!(Math.abs(lat) <= 90 && Math.abs(lng) <= 180) || !/^[A-Z]{2}$/.test(cc) || !/^[A-Za-z][A-Za-z .'-]{0,39}$/.test(city) || !["rent", "sale"].includes(mode)) return new Response("", {status: 400});
  const q = new URLSearchParams({lat: lat.toFixed(4), lng: lng.toFixed(4), country: cc, city, mode});
  try {
    const cache = globalThis.caches?.default, key = "https://joshuatree.jaybulb.com/api/atlin-made?" + q;
    const kept = await cache?.match(key); if (kept) return new Response(kept.body, {headers: WIRE});
    const r = await fetch(`${ATLIN_FROM}?${q}`, {signal: AbortSignal.timeout(20000)});
    if (!r.ok) return new Response("", {status: 502});
    const wire = atlinWire((await r.json()).listings);
    if (wire.includes("\nn ")) await cache?.put(key, new Response(wire, {headers: {"Cache-Control": "max-age=3600"}}));
    return new Response(wire, {headers: WIRE});
  } catch { return new Response("", {status: 502}); }
}

// Dev-kit waitlist: one email, one timestamp, key = email so a repeat
// signup just overwrites its own row instead of growing the namespace.
// WAITLIST_MAX_BODY guards against someone posting a huge JSON blob;
// WAITLIST_MAX_EMAIL is RFC 5321's own address-length ceiling, generous
// for any real address.
const WAITLIST_MAX_BODY = 1024; // 1 KB
const WAITLIST_MAX_EMAIL = 254;
// A deliberately simple shape check, not full RFC 5322: one @, something
// on both sides, no whitespace, a dot in the domain part. Real validation
// (does the mailbox exist) only happens when the dev kit actually ships
// and someone emails the list -- this just keeps obvious garbage out.
const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;
const WAITLIST_JSON = { "Content-Type": "application/json", "Cache-Control": "no-store" };

async function handleWaitlistPost(request, env) {
  if (!env.WAITLIST) return new Response("Waitlist not configured", { status: 500 });
  const declaredLength = Number(request.headers.get("content-length") || "0");
  if (declaredLength > WAITLIST_MAX_BODY) return new Response("Body too large", { status: 413 });
  const bodyBuffer = await request.arrayBuffer();
  if (bodyBuffer.byteLength > WAITLIST_MAX_BODY) return new Response("Body too large", { status: 413 });

  let data;
  try {
    data = JSON.parse(new TextDecoder().decode(bodyBuffer));
  } catch {
    return new Response(JSON.stringify({ error: "Invalid JSON" }), { status: 400, headers: WAITLIST_JSON });
  }

  const email = typeof data?.email === "string" ? data.email.trim().toLowerCase() : "";
  if (!email || email.length > WAITLIST_MAX_EMAIL || !EMAIL_RE.test(email)) {
    return new Response(JSON.stringify({ error: "Invalid email" }), { status: 400, headers: WAITLIST_JSON });
  }

  // Only a first-time signup sends mail, so a repeat post can't be used to spam an address.
  const isNew = (await env.WAITLIST.get(email)) === null;
  await env.WAITLIST.put(email, new Date().toISOString());
  if (isNew) await sendWaitlistEmail(env, email);
  return new Response(JSON.stringify({ ok: true }), { status: 200, headers: WAITLIST_JSON });
}

// 30.16.2: the welcome mail. White and cool grey with the site's blue, dark where the reader's mail app is dark. Tables and inline
// styles because Gmail and Outlook drop the rest; JPEG and PNG because Outlook has no WebP. It is the only mail the list sends by
// itself: the "it's ready" one is Joshua's to write. Replies reach a person.
const WAITLIST_REPLY_TO = "info@jaybulb.com";
const WAITLIST_MAIL_TEXT = [
  "You're on the list.",
  "",
  "Nimbus isn't for sale yet. When it is, I'll email you. There's nothing to pay and nothing to do until then.",
  "",
  "You don't have to wait to try it. The whole system runs in your browser:",
  "https://joshuatree.jaybulb.com",
  "",
  "Watch the trailer: https://joshuatree.jaybulb.com/#film",
  "Build one yourself, the plans are free: https://joshuatree.jaybulb.com/#build",
  "",
  "Thanks for being early. Questions? Just reply.",
  "Joshua",
  "",
  "You got this because someone entered this address on the Nimbus waitlist at joshuatree.jaybulb.com. To come off the list, reply \"remove\".",
  "Privacy: https://joshuatree.jaybulb.com/privacy",
].join("\n");
const WAITLIST_MAIL_HTML = `<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><meta name="color-scheme" content="light dark"><meta name="supported-color-schemes" content="light dark"><title>You're on the list</title>
<style>
@media (max-width:480px) { .pad { padding-left:24px !important; padding-right:24px !important } h1 { font-size:32px !important } }
@media (prefers-color-scheme:dark) {
  .page { background:#101114 !important } .card { background:#1c1d21 !important } .ink { color:#f5f5f7 !important } .soft { color:#a9abb3 !important }
  .line { border-color:#34363c !important } .link { color:#6cb2ff !important }
}
</style></head>
<body class="page" style="margin:0;padding:0;background:#f1f3f6;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Helvetica,Arial,sans-serif;-webkit-text-size-adjust:100%">
<div style="display:none;max-height:0;overflow:hidden;mso-hide:all">I'll email you when Nimbus is ready. Until then, try it in your browser.</div>
<table role="presentation" class="page" width="100%" cellpadding="0" cellspacing="0" style="background:#f1f3f6"><tr><td align="center" style="padding:32px 12px 40px">
<table role="presentation" width="100%" cellpadding="0" cellspacing="0" style="max-width:560px">
<tr><td align="center" style="padding:0 0 20px"><a href="https://joshuatree.jaybulb.com" class="ink" style="color:#1d1d1f;font-size:17px;font-weight:600;text-decoration:none"><img src="https://joshuatree.jaybulb.com/mail-tree.png" width="36" height="36" alt="" style="border:0;vertical-align:middle;margin-right:8px"><span style="vertical-align:middle">Joshua Tree</span></a></td></tr>
<tr><td class="card" style="background:#ffffff;border-radius:20px;overflow:hidden">
<table role="presentation" width="100%" cellpadding="0" cellspacing="0">
<tr><td style="font-size:0;line-height:0"><img src="https://joshuatree.jaybulb.com/mail-nimbus.jpg" width="560" alt="Nimbus, a small silver computer, with its keyboard and mouse" style="display:block;width:100%;height:auto;border:0;border-radius:20px 20px 0 0;color:#5f6168;font-size:15px;line-height:1.4"></td></tr>
<tr><td class="pad" align="center" style="padding:36px 48px 0"><h1 class="ink" style="margin:0 0 14px;color:#1d1d1f;font-size:38px;line-height:1.1;letter-spacing:-0.8px;font-weight:700">You're on the list.</h1>
<p class="ink" style="margin:0 0 28px;color:#1d1d1f;font-size:17px;line-height:1.5">Nimbus isn't for sale yet. When it is, I'll email you. There's nothing to pay and nothing to do until then.</p>
<table role="presentation" cellpadding="0" cellspacing="0"><tr><td align="center" bgcolor="#0062cc" style="border-radius:24px"><a href="https://joshuatree.jaybulb.com" style="display:inline-block;padding:14px 28px;color:#ffffff;font-size:17px;line-height:20px;font-weight:600;text-decoration:none;border-radius:24px">Try it in your browser</a></td></tr></table></td></tr>
<tr><td class="pad" style="padding:36px 48px 0"><table role="presentation" width="100%" cellpadding="0" cellspacing="0">
<tr><td class="line" style="padding:16px 0;border-top:1px solid #e3e5ea;font-size:16px;line-height:1.4"><a href="https://joshuatree.jaybulb.com/#film" class="link" style="color:#0062cc;font-weight:600;text-decoration:none">Watch the trailer</a><br><span class="soft" style="color:#5f6168;font-size:15px">Under a minute, to a song of its own.</span></td></tr>
<tr><td class="line" style="padding:16px 0;border-top:1px solid #e3e5ea;border-bottom:1px solid #e3e5ea;font-size:16px;line-height:1.4"><a href="https://joshuatree.jaybulb.com/#build" class="link" style="color:#0062cc;font-weight:600;text-decoration:none">Build one yourself</a><br><span class="soft" style="color:#5f6168;font-size:15px">A Pi 4, a small screen and a printed shell. The plans are free.</span></td></tr>
</table></td></tr>
<tr><td class="pad ink" style="padding:28px 48px 40px;color:#1d1d1f;font-size:16px;line-height:1.5">Thanks for being early. Questions? Just reply.<br><br><strong>Joshua</strong></td></tr>
</table></td></tr>
<tr><td class="pad soft" align="center" style="padding:24px 32px 0;color:#5f6168;font-size:13px;line-height:1.5">You got this because someone entered this address on the Nimbus waitlist. To come off the list, reply "remove".<br><a href="https://joshuatree.jaybulb.com/privacy" class="soft" style="color:#5f6168;text-decoration:underline">Privacy</a> &nbsp;&middot;&nbsp; Made in Vancouver, BC</td></tr>
</table></td></tr></table></body></html>`;

// Resend confirmation. Never fails the signup: the address is already saved, a mail hiccup just logs.
async function sendWaitlistEmail(env, email) {
  if (!env.RESEND_API_KEY) { console.warn("waitlist mail skipped: RESEND_API_KEY not set"); return; }
  try {
    const res = await fetch("https://api.resend.com/emails", {
      method: "POST",
      headers: { Authorization: `Bearer ${env.RESEND_API_KEY}`, "Content-Type": "application/json" },
      body: JSON.stringify({
        from: env.MAIL_FROM || "Joshua Tree <noreply@jaybulb.com>",
        to: [email],
        reply_to: WAITLIST_REPLY_TO,
        headers: { "List-Unsubscribe": `<mailto:${WAITLIST_REPLY_TO}?subject=remove>` },
        subject: "You're on the Joshua Tree list",
        text: WAITLIST_MAIL_TEXT,
        html: WAITLIST_MAIL_HTML,
      }),
    });
    if (!res.ok) console.warn("waitlist mail failed", res.status, await res.text());
  } catch (e) { console.warn("waitlist mail error", String(e)); }
}

// list() pages at 1000 keys per call and this only ever needs a count, so
// this is fine up to a few thousand signups (a handful of calls, worst
// case). Ponytail: past ~50k rows, switch to a maintained counter (a
// single KV key incremented on put) instead of listing every key here.
async function handleWaitlistCount(env) {
  if (!env.WAITLIST) return new Response("Waitlist not configured", { status: 500 });
  let count = 0;
  let cursor;
  do {
    const page = await env.WAITLIST.list({ cursor });
    count += page.keys.length;
    cursor = page.list_complete ? undefined : page.cursor;
  } while (cursor);
  return new Response(JSON.stringify({ count }), { status: 200, headers: WAITLIST_JSON });
}

// v1.6.23: speech-to-text for Chat's push-to-talk (kernel/chat.h's
// chat_ptt_record posts here directly, over the same plain-HTTP path
// stocks.h/curbfind.h's http_get_timeout already reaches this exact host
// with -- no /api/proxy involved, this endpoint lives on this Worker
// itself). Runs Cloudflare Workers AI's Whisper (`@cf/openai/whisper`,
// free tier) over the posted clip and returns {"text":"..."}. 503 with no
// [ai] binding (a real, honest failure, not a hang) rather than crashing
// on env.AI.run of an undefined binding.
const LISTEN_MAX_BYTES = 1024 * 1024; // 1MB, the task's own stated cap

// Whisper's input contract wants a real audio container (wav/mp3/flac),
// not a bare PCM stream -- the kernel's sb16_record output has no header
// at all, so a plain byte array of raw samples fed straight to Whisper
// would be misread as garbage. This wraps it in the smallest real WAV
// header (44 bytes, PCM, mono, 8-bit, matching drivers/sb16.c's record
// format) when the caller didn't already send one (sniffed by "RIFF").
function wrapPcmAsWav(bytes, sampleRate, bitsPerSample, channels) {
  const blockAlign = (channels * bitsPerSample) / 8;
  const byteRate = sampleRate * blockAlign;
  const buf = new ArrayBuffer(44 + bytes.length);
  const view = new DataView(buf);
  const str = (off, s) => { for (let i = 0; i < s.length; i++) view.setUint8(off + i, s.charCodeAt(i)); };
  str(0, "RIFF"); view.setUint32(4, 36 + bytes.length, true); str(8, "WAVE");
  str(12, "fmt "); view.setUint32(16, 16, true); view.setUint16(20, 1, true);
  view.setUint16(22, channels, true); view.setUint32(24, sampleRate, true);
  view.setUint32(28, byteRate, true); view.setUint16(32, blockAlign, true);
  view.setUint16(34, bitsPerSample, true);
  str(36, "data"); view.setUint32(40, bytes.length, true);
  new Uint8Array(buf, 44).set(bytes);
  return new Uint8Array(buf);
}

const JSON_CORS = { "Content-Type": "application/json", "Access-Control-Allow-Origin": "*", "Cache-Control": "no-store" };

// Same per-IP guard as handleListen, its own binding (a sentence per call, so a looser limit). Both ways to her voice
// ask it: handleSpeakGet below and handleProxy's POST to Turing's /api/speak.
async function speakLimited(request, env) {
  if (!env || !env.SPEAK_RATE_LIMITER) return false;
  const ip = request.headers.get("cf-connecting-ip") || "unknown";
  const { success } = await env.SPEAK_RATE_LIMITER.limit({ key: ip });
  return !success;
}

// Ring-3 Samantha speaks through SYS_HTTP_GET (up to 64 KB back, host fixed
// to this one): GET /api/speak?t=<one sentence> forwards to Turing's POST
// /api/speak and returns the raw 8-bit 16 kHz PCM untouched.
async function handleSpeakGet(url, request, env) {
  if (await speakLimited(request, env)) return new Response("too many requests", { status: 429 });
  const text = (url.searchParams.get("t") || "").slice(0, 300);
  if (!text) return new Response("missing t", { status: 400 });
  const up = await fetchWithTimeout("https://turing.jaybulb.com/api/speak", {   // a silent voice service is a 504, never a frozen desktop
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ text, format: "pcm8", voice: url.searchParams.get("v") === "joshua" ? "joshua" : undefined }), // his cloned voice in portfolio mode
  });
  return new Response(up.body, { status: up.status, headers: { "Content-Type": "application/octet-stream", "Access-Control-Allow-Origin": "*" } });
}

async function handleListen(request, env) {
  if (request.method !== "POST") return new Response("Method not allowed", { status: 405 });
  if (!env.AI) return new Response(JSON.stringify({ error: "speech recognition is not configured" }), { status: 503, headers: JSON_CORS });

  // Per-IP rate limit: the Workers "ratelimit" binding (wrangler.toml's
  // LISTEN_RATE_LIMITER) when it exists; this repo had none before this
  // pass, and dev/CI environments never define it, so this degrades to
  // "no limit locally" rather than crashing on a missing binding.
  if (env.LISTEN_RATE_LIMITER) {
    const ip = request.headers.get("cf-connecting-ip") || "unknown";
    const { success } = await env.LISTEN_RATE_LIMITER.limit({ key: ip });
    if (!success) return new Response(JSON.stringify({ error: "too many requests" }), { status: 429, headers: JSON_CORS });
  }

  const declaredLength = Number(request.headers.get("content-length") || "0");
  if (declaredLength > LISTEN_MAX_BYTES) return new Response(JSON.stringify({ error: "audio too large" }), { status: 413, headers: JSON_CORS });
  const bodyBuffer = await request.arrayBuffer();
  if (bodyBuffer.byteLength === 0) return new Response(JSON.stringify({ error: "empty audio" }), { status: 400, headers: JSON_CORS });
  if (bodyBuffer.byteLength > LISTEN_MAX_BYTES) return new Response(JSON.stringify({ error: "audio too large" }), { status: 413, headers: JSON_CORS });

  let bytes = new Uint8Array(bodyBuffer);
  const isWav = bytes.length > 4 && bytes[0] === 0x52 && bytes[1] === 0x49 && bytes[2] === 0x46 && bytes[3] === 0x46; // "RIFF"
  if (!isWav) bytes = wrapPcmAsWav(bytes, 16000, 8, 1); // drivers/sb16.c's sb16_record format: 8-bit unsigned mono, 16kHz

  try {
    const result = await env.AI.run("@cf/openai/whisper", { audio: Array.from(bytes) });
    const text = result && typeof result.text === "string" ? result.text.slice(0, 2000) : "";
    return new Response(JSON.stringify({ text }), { status: 200, headers: JSON_CORS });
  } catch (e) {
    return new Response(JSON.stringify({ error: "speech recognition failed" }), { status: 502, headers: JSON_CORS });
  }
}

// POST /api/mail/send: the Mail app's outgoing path (user/mail.c). The kernel has no TLS, so it posts
// plain HTTP here and this relays through Resend, same request shape as sendWaitlistEmail above.
// Guards, in order: POST only; a bearer token (MAIL_SEND_TOKEN secret, the kernel adds it from
// Settings, so the public demo cannot relay mail); a per-IP limit (MAIL_RATE_LIMITER, and with no
// binding it refuses rather than running unlimited); one validated recipient; capped text.
// Fixed sender, no reply-to, so this can never be used to impersonate anyone.
const MAIL_SEND_FROM = "Samantha <samantha@epiphany.jaybulb.com>";
const MAIL_MAX_BODY_BYTES = 8192;
const MAIL_ADDR_RE = /^[A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+$/;

function tokenEquals(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}
const mailErr = (status, error) => new Response(JSON.stringify({ error }), { status, headers: JSON_CORS });
// Strip control characters (CR/LF included) so nothing typed can break a header or forge lines.
const oneLine = (v, max) => String(v == null ? "" : v).replace(/[\u0000-\u001f\u007f]+/g, " ").trim().slice(0, max);

async function handleMailSend(request, env) {
  if (request.method !== "POST") return mailErr(405, "method not allowed");
  if (!env.MAIL_SEND_TOKEN || !env.RESEND_API_KEY) return mailErr(503, "mail is not configured");
  const auth = request.headers.get("authorization") || "";
  if (!auth.startsWith("Bearer ") || !tokenEquals(auth.slice(7), env.MAIL_SEND_TOKEN)) return mailErr(401, "missing or wrong mail token");
  if (!env.MAIL_RATE_LIMITER) return mailErr(503, "mail rate limit is not configured");
  const ip = request.headers.get("cf-connecting-ip") || "unknown";
  const { success } = await env.MAIL_RATE_LIMITER.limit({ key: ip });
  if (!success) return mailErr(429, "too many messages, try again later");

  const declared = Number(request.headers.get("content-length") || "0");
  if (declared > MAIL_MAX_BODY_BYTES) return mailErr(413, "message too large");
  let data;
  try { data = JSON.parse(await request.text()); } catch (e) { return mailErr(400, "bad json"); }
  if (!data || typeof data !== "object") return mailErr(400, "bad json");

  const to = oneLine(data.to, 254);
  if (!MAIL_ADDR_RE.test(to)) return mailErr(400, "to must be one email address");
  const subject = oneLine(data.subject, 120) || "(no subject)";
  const fromName = oneLine(data.from_name, 40) || "someone";
  const body = String(data.body == null ? "" : data.body).replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g, "").slice(0, 2000);
  if (!body.trim()) return mailErr(400, "body is empty");

  try {
    const res = await fetch("https://api.resend.com/emails", {
      method: "POST",
      headers: { Authorization: `Bearer ${env.RESEND_API_KEY}`, "Content-Type": "application/json" },
      body: JSON.stringify({ from: MAIL_SEND_FROM, to: [to], subject, text: `${body}\n\n--\nSent by ${fromName} from Joshua Tree (joshuatree.jaybulb.com).` }),
    });
    if (!res.ok) { console.warn("mail send failed", res.status, await res.text()); return mailErr(502, "the mail service refused the message"); }
  } catch (e) { console.warn("mail send error", String(e)); return mailErr(502, "the mail service is unreachable"); }
  return new Response(JSON.stringify({ ok: true }), { status: 200, headers: JSON_CORS });
}

// The films, with byte ranges (26.27.2). The asset host answers every Range request with the whole file, and Safari and
// iPhones need ranges to seek, so the hero's film could stop at its end there instead of starting over. wrangler.toml
// sends every .mp4 through here first. tools/checks/worker-range-check.mjs.
const MEDIA_SIZES = new Map();   // etag to bytes: the asset host gives the Worker no Content-Length, so a film is counted once
async function mediaSize(request, env, etag) {
  if (etag && MEDIA_SIZES.has(etag)) return MEDIA_SIZES.get(etag);
  const body = (await env.ASSETS.fetch(new Request(request.url))).body; let n = 0;
  if (body) for (const rd = body.getReader(); ;) { const { done, value } = await rd.read(); if (done) break; n += value.byteLength; }
  if (etag && n) MEDIA_SIZES.set(etag, n);
  return n;
}
async function handleMedia(request, env) {
  const headers = new Headers(request.headers), range = /^bytes=(\d*)-(\d*)$/.exec(headers.get("range") || ""), ifRange = headers.get("if-range");
  headers.delete("range"); headers.delete("if-range");
  const whole = await env.ASSETS.fetch(new Request(request.url, { method: request.method, headers }));
  if (whole.status !== 200) return whole;
  const out = new Headers(whole.headers), size = Number(out.get("content-length")) || await mediaSize(request, env, out.get("etag"));
  if (!size) return whole;
  out.set("accept-ranges", "bytes");
  if (!range || (!range[1] && !range[2]) || (ifRange && ifRange !== out.get("etag"))) return new Response(whole.body, { status: 200, headers: out });
  const from = range[1] ? Number(range[1]) : Math.max(0, size - Number(range[2]));
  const to = range[1] && range[2] ? Math.min(Number(range[2]), size - 1) : size - 1;
  if (from > to) {
    if (whole.body) await whole.body.cancel();
    return new Response(null, { status: 416, headers: { "content-range": `bytes */${size}`, "accept-ranges": "bytes" } });
  }
  out.set("content-range", `bytes ${from}-${to}/${size}`); out.set("content-length", String(to - from + 1));
  if (!whole.body) return new Response(null, { status: 206, headers: out });
  let at = 0;   // streamed, never held whole: the trailer is 20 MB
  const cut = new TransformStream({
    transform(chunk, ctl) {
      const a = Math.max(from - at, 0), b = Math.min(to + 1 - at, chunk.byteLength); at += chunk.byteLength;
      if (b > a) ctl.enqueue(chunk.subarray(a, b));
      if (at > to) ctl.terminate();
    },
  });
  let body = whole.body.pipeThrough(cut);
  if (typeof FixedLengthStream !== "undefined") body = body.pipeThrough(new FixedLengthStream(to - from + 1));   // Cloudflare's: keeps Content-Length
  return new Response(body, { status: 206, headers: out });
}

// 30.61.0: Davey on the Pi (user/davey.c): a screen asked for in words comes back as Davey's typed lines, the same rules and the same
// model as davey.jaybulb.com's own /api/describe (davey src/lib/describe.js), less the diagrams the Pi does not draw. The Pi's fetch is
// a short GET, so the words ride in ?q=. Five a minute per caller, and refused outright without the limiter: it spends the AI quota.
const DAVEY_MODEL = "@cf/meta/llama-3.3-70b-instruct-fp8-fast";
const DAVEY_SYSTEM = `You design app screens for Davey. Reply with the screen only, written in this syntax, no prose and no code fences.
One line per row. # Title draws a banner. "Email" is an input. [Sign in] is a button. [x] Label and [ ] Label are checkboxes, (o) Label and ( ) Label are radios. [v Country] is a select. --- is a divider. | a | b | lines make a table, the first row is the header. Anything else is text. Put two or more spaces between parts to place them side by side.
Write every field as its label in double quotes, like "Email", never as underscores. Start with one "# Title" line naming the screen. Use real words, never "Label" or "Click here". A setting is a checkbox with its name, like [x] Notifications, never a field. When the person names the parts,
draw exactly those parts in their order and nothing else. Only when they name just the kind of screen, draw what that screen needs, at most 8 lines.`;
function daveyLines(reply) {   // the typed lines in the model's answer, in characters the Pi can draw; "" when it drew no screen
  const plain = String(reply ?? "").replace(/\r/g, "").replace(/[\u201c\u201d]/g, '"').replace(/[\u2018\u2019]/g, "'").replace(/\u2026/g, "...").replace(/[\u2013\u2014]/g, "-").replace(/\t/g, " ");
  let lines = plain.split("\n").filter((l) => !/^\s*```/.test(l)).map((l) => l.replace(/[^\x20-\x7e]/g, "").trimEnd());
  const title = lines.findIndex((l) => /^#\s+\S/.test(l));
  if (title < 0) return "";
  lines = lines.slice(title).filter((l) => !/^\s*(note|notes|tip|nb)\s*:/i.test(l)).slice(0, 40)
    .map((l) => l.slice(0, 80).replace(/^\s*([^"\[\]:]{1,40}?):?\s*_{3,}\s*$/, '"$1"'));
  return lines.join("\n").trim();
}
async function handleDavey(url, request, env) {
  const plain = (status, body) => new Response(body, { status, headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store", "X-Content-Type-Options": "nosniff" } });
  if (request.method !== "GET") return plain(405, "GET only");
  const q = (url.searchParams.get("q") || "").trim();
  if (!q || q.length > 120) return plain(400, "say what the screen is for, in up to 120 characters");
  if (!env || !env.AI || !env.DAVEY_RATE_LIMITER) return plain(503, "not configured");
  const { success } = await env.DAVEY_RATE_LIMITER.limit({ key: request.headers.get("cf-connecting-ip") || "unknown" });
  if (!success) return plain(429, "too many requests");
  let out;
  try { out = await env.AI.run(DAVEY_MODEL, { messages: [{ role: "system", content: DAVEY_SYSTEM }, { role: "user", content: q }], max_tokens: 700, temperature: 0.2 }); }
  catch { return plain(502, "the model is busy"); }
  const lines = daveyLines(out?.response);
  return lines ? plain(200, lines) : plain(422, "no screen");
}

// The landing page's "Ask her" box: Samantha answers questions about Joshua Tree, and only those. Same model and per-IP
// limit as Davey, under its own key.
const ASK_SYSTEM = `You are Samantha, the assistant in Joshua Tree, answering a visitor on its web page. Answer in at most three short plain sentences, no lists and no markdown. Answer only about Joshua Tree, from these facts. If they do not cover it, say you do not know and point to github.com/nulljosh/joshuatree.
Joshua Tree is an operating system written from scratch: its own kernel, desktop, browser (Blackcomb) and assistant. No Linux. Free and open source.
It runs on a Raspberry Pi 4 from an SD card, on a PC in an emulator (booting a real PC from a USB stick is next), and as a live demo on this page: point at the computer's screen, or press Try it.
The Pi has 57 apps, each walled off from the others, so one crash leaves the rest running. The browser demo is the PC build and has fewer.
Samantha works offline on a Pi 4 with 4 GB: hold the space bar and ask. A small model on the card answers; online she can ask a bigger one. So far tested in an emulator.
Nimbus is a small computer built around a Pi 4 and a screen in a 3D printed shell. We will build and sell it. It is not for sale yet; leave an email on this page to hear when it is.`;
async function handleAsk(url, request, env) {
  const plain = (status, body) => new Response(body, { status, headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store", "X-Content-Type-Options": "nosniff" } });
  if (request.method !== "GET") return plain(405, "GET only");
  const q = (url.searchParams.get("q") || "").trim();
  if (!q || q.length > 200) return plain(400, "Ask in up to 200 characters.");
  if (!env || !env.AI || !env.DAVEY_RATE_LIMITER) return plain(503, "I can't answer right now.");
  const { success } = await env.DAVEY_RATE_LIMITER.limit({ key: "ask:" + (request.headers.get("cf-connecting-ip") || "unknown") });
  if (!success) return plain(429, "Give me a minute, that was a lot of questions.");
  try {
    const out = await env.AI.run(DAVEY_MODEL, { messages: [{ role: "system", content: ASK_SYSTEM }, { role: "user", content: q }], max_tokens: 160, temperature: 0.2 });
    const a = String(out?.response ?? "").trim();
    return a ? plain(200, a) : plain(502, "I can't answer right now.");
  } catch { return plain(502, "I can't answer right now."); }
}

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    if (url.pathname.endsWith(".mp4") && (request.method === "GET" || request.method === "HEAD")) return handleMedia(request, env);
    if (url.pathname === "/api/stocks") return handleStocks(url);
    if (url.pathname === "/api/weather") return handleWeather(request);
    if (url.pathname === "/api/quotes") return handleQuotes();
    if (url.pathname === "/api/trend") return handleTrend();
    if (url.pathname === "/api/mood") return handleMood();
    if (url.pathname === "/api/quakes") return handleQuakes(request);
    if (url.pathname === "/api/wxalerts") return handleWxAlerts(request);
    if (url.pathname === "/api/books") return handleBooks();
    if (url.pathname === "/api/lexly") return handleLexly(url);
    if (url.pathname === "/api/hikko") return handleHikko();
    if (url.pathname === "/api/eponym") return handleEponym(url);
    if (url.pathname === "/api/elah") return handleElah(url);
    if (url.pathname === "/api/elah/plate") return handleElahPlate(url, env);
    if (url.pathname === "/api/davey") return handleDavey(url, request, env);
    if (url.pathname === "/api/ask") return handleAsk(url, request, env);
    if (url.pathname === "/api/bugle") return handleBugle();
    if (url.pathname === "/api/cartons") return handleCartons(url, ctx);
    if (url.pathname === "/api/costanza") return handleCostanza();
    if (url.pathname === "/api/sighting") return handleSighting();
    if (url.pathname === "/api/atlin") return handleAtlin(url);
    if (url.pathname === "/api/sighting/photo") return handleSightingPhoto(url, env);
    if (url.pathname === "/api/deals") return handleDeals(request, ctx);
    if (url.pathname === "/api/listen") return handleListen(request, env);
    if (url.pathname === "/api/mail/send") return handleMailSend(request, env);
    if (url.pathname === "/api/speak" && request.method === "GET") return handleSpeakGet(url, request, env);
    if (url.pathname === "/api/proxy") {
      return handleProxy(request, env, ctx);
    }
    if (url.pathname === "/api/waitlist" && request.method === "POST") {
      return handleWaitlistPost(request, env);
    }
    if (url.pathname === "/api/waitlist/count" && request.method === "GET") {
      return handleWaitlistCount(env);
    }
    return env.ASSETS.fetch(request);
  },
};

// Exported for tools/checks/worker-proxy-check.mjs, a real Cloudflare
// Worker isn't spun up in this CI; the allowlist logic and request/
// response handling are still real, plain JS testable directly under Node.
export { isAllowedTarget, handleProxy, ALLOWED_HOSTS };

export { stockWire, handleStocks, handleWeather, trendWire, handleTrend, moodWire, handleMood, quakesWire, handleQuakes, wxalertsWire, handleWxAlerts };
export { bookrankWire, handleBooks };
export { hikkoWire, hikkoText, handleHikko };
export { eponymText, eponymWire, handleEponym };
export { handleElah, handleElahPlate, ELAH_STEP };
export { handleBugle, handleCartons, handleCostanza, costanzaWire, handleSighting, handleSightingPhoto, sightingWire, bugleParse, bugleWire, BUGLE_FEEDS };
export { lexlyQuestions, lexlyText, lexlyCourseWire, lexlyQuestionWire, handleLexly, LEXLY_COURSES };
export { handleWaitlistPost, handleWaitlistCount };
export { handleAtlin, atlinWire };
export { handleDavey, daveyLines };
export { handleMedia };
export { handleMailSend, MAIL_SEND_FROM };
export { handleListen, wrapPcmAsWav, LISTEN_MAX_BYTES };
