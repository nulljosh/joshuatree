/* weather_pi: Weather for the ARM64 build (Pi and QEMU), a small ring-3 program. 30.1.0: it is Stormy (nulljosh/stormy, the
 * same forecast, MET Norway's through stormy.jaybulb.com): a sky that is the weather, the temperature large, the next hours
 * and ten days as bars from low to high.
 *
 * It reads WEATHER.TXT through jt_readfile: city, have, temp, code, isday, feels, wind (km/h), then per day "d weekday code hi lo"
 * and per hour "h hour code temp isday". Since 7.6.0 the kernel fetches the reading for where the Pi is when Weather opens
 * and serves WEATHER.TXT from RAM (arch/arm64/feeds.c); a card copy is read when there is none. A reading with no hours
 * (an older card copy) draws without them. With no reading it says so: no sample. Nothing is fetched here, no key.
 *
 * The sky's colours are Stormy's (ios/App/Model.swift Sky.colors), so Light and Dark draw the same page: the weather picks it.
 * Esc or the red dot closes it. One line per start tells tools/checks/arm64-weather-check.py what was drawn.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

#define TEXT   0x00FFFFFF
#define DIM    0x00C6D2E4
#define WET    0x0073D9F2
#define SUN    0x00FFC93C
#define CLOUD  0x00EEF3FA
#define MOON   0x00E9EDF6
#define DAYS   10
#define HOURS  12

static struct jt_window_info win JT_DATA;
static char file[2048] JT_DATA, city[32] JT_DATA, word[24] JT_DATA;
static int have JT_DATA, temp JT_DATA, code JT_DATA, nd JT_DATA, nh JT_DATA, isday JT_DATA, feels JT_DATA, wind JT_DATA, extra JT_DATA;
static int hh[HOURS] JT_DATA, hcode[HOURS] JT_DATA, htemp[HOURS] JT_DATA, hday[HOURS] JT_DATA;
static int wd[DAYS] JT_DATA, dcode[DAYS] JT_DATA, hi[DAYS] JT_DATA, lo[DAYS] JT_DATA;
static const char *const WEEKDAY[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static int cat(char *b, int p, const char *s) { while (*s && p < 100) b[p++] = *s++; b[p] = 0; return p; }
static int itoa10(int v, char *b) {
    char t[12]; int tn = 0, n = 0; unsigned u = v < 0 ? (unsigned)(-v) : (unsigned)v;
    if (v < 0) b[n++] = '-';
    do { t[tn++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (tn) b[n++] = t[--tn];
    b[n] = 0;
    return n;
}
static int deg(char *b, int v) { int n = itoa10(v, b); b[n++] = (char)0xB0; b[n] = 0; return n; }

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static void disc(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx, cy, r, c); }
static void cap(int x0, int y0, int x1, int y1, int t, unsigned c) {   /* a line with round ends, t px thick */
    int dx = x1 - x0, dy = y1 - y0, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    for (int i = 0; i <= n; i++) disc(n ? x0 + dx * i / n : x0, n ? y0 + dy * i / n : y0, t / 2 ? t / 2 : 1, c);
}
/* Light or colour laid over what is there: a of 256 parts of c, on device pixel o. */
static unsigned over(unsigned o, unsigned c, int a) {
    unsigned r = 0;
    for (int b = 0; b < 24; b += 8) { int p = (int)(o >> b & 255), q = (int)(c >> b & 255); r |= (unsigned)(p + (q - p) * a / 256) << b; }
    return r;
}
static void soft(int cx, int cy, int r, unsigned c, int alpha) {   /* a round glow that fades to nothing at r: the clouds, the sun's light */
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k, R = r * k, X = cx * k, Y = cy * k, R2 = R * R / 256 ? R * R / 256 : 1;
    for (int y = Y - R < 0 ? 0 : Y - R; y < Y + R && y < H; y++) for (int x = X - R < 0 ? 0 : X - R; x < X + R && x < W; x++) {
        int d = ((x - X) * (x - X) + (y - Y) * (y - Y)) / R2;
        if (d < 256) { unsigned *q = &win.pixels[(unsigned)y * (unsigned)W + (unsigned)x]; *q = over(*q, c, alpha * (256 - d) / 256 * (256 - d) / 256); }
    }
}
static void glass(int x, int y, int w, int h, int r, int alpha) {   /* a round-cornered dark pane the sky shows through */
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k, R = r * k * 4;
    x *= k; y *= k; w *= k; h *= k;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int n = 0, ex = i < r * k ? r * k - i : i >= w - r * k ? i - (w - r * k) + 1 : 0, ey = j < r * k ? r * k - j : j >= h - r * k ? j - (h - r * k) + 1 : 0;
        if (x + i < 0 || x + i >= W || y + j < 0 || y + j >= H) continue;
        if (!ex || !ey) n = 16;
        else for (int b = 0; b < 4; b++) for (int a = 0; a < 4; a++) { int u = ex * 4 - a - 1, v = ey * 4 - b - 1; n += u * u + v * v <= R * R; }
        unsigned *q = &win.pixels[(unsigned)(y + j) * (unsigned)W + (unsigned)(x + i)]; *q = over(*q, 0x00121722, alpha * n / 16);
    }
}
static int text(const char *s, int x, int y, unsigned fg, int bold) { return jt_text_draw(&win, bold ? JT_FACE_BOLD : JT_FACE_BODY, x, y, fg, s); }
static void center(const char *s, int cx, int y, unsigned fg, int bold) { text(s, cx - jt_text_width(bold ? JT_FACE_BOLD : JT_FACE_BODY, s) / 2, y, fg, bold); }

/* The condition glyphs, from weather.c: u2 is twice the unit (an eighth of the half size). */
#define U(k) ((k) * u2 / 2)
static void sun(int cx, int cy, int u2, int r8) {
    disc(cx, cy, U(r8), SUN);
    int a = U(r8) + (u2 > 4 ? U(2) : 3), b = U(r8) + (u2 > 4 ? U(4) : 5), t = u2 > 4 ? u2 / 4 : 1, ad = a * 707 / 1000, bd = b * 707 / 1000;
    cap(cx + a, cy, cx + b, cy, t, SUN); cap(cx - a, cy, cx - b, cy, t, SUN);
    cap(cx, cy + a, cx, cy + b, t, SUN); cap(cx, cy - a, cx, cy - b, t, SUN);
    cap(cx + ad, cy + ad, cx + bd, cy + bd, t, SUN); cap(cx - ad, cy - ad, cx - bd, cy - bd, t, SUN);
    cap(cx + ad, cy - ad, cx + bd, cy - bd, t, SUN); cap(cx - ad, cy + ad, cx - bd, cy + bd, t, SUN);
}
static void cloud(int cx, int cy, int u2, int grow, unsigned c) {
    disc(cx - U(4), cy + U(1), U(3) + grow, c); disc(cx + U(5), cy + U(2), U(2) + grow, c);
    disc(cx, cy - U(1), U(5) + grow, c); rect(cx - U(4), cy + U(1), U(9), U(3) + grow + 1, c);
}
static void moon(int cx, int cy, int r) {   /* a crescent: a disc less a second one, up and to the right */
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k, R = r * k * 4, ox = R * 45 / 100, oy = -R * 35 / 100, R1 = R * 85 / 100;
    for (int y = -r * k; y <= r * k; y++) for (int x = -r * k; x <= r * k; x++) {
        int n = 0, X = cx * k + x, Y = cy * k + y;
        if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
        for (int b = 0; b < 4; b++) for (int a = 0; a < 4; a++) { int u = x * 4 + a, v = y * 4 + b; n += u * u + v * v <= R * R && (u - ox) * (u - ox) + (v - oy) * (v - oy) > R1 * R1; }
        if (n) { unsigned *q = &win.pixels[(unsigned)Y * (unsigned)W + (unsigned)X]; *q = over(*q, MOON, n * 16); }
    }
}
static void glyph(int c, int cx, int cy, int u2, int day) {
    int t = u2 > 4 ? u2 / 4 : 1;
    if (c == 0) { if (day) sun(cx, cy, u2, 3); else moon(cx, cy, U(6)); return; }
    if (c <= 2) { if (day) sun(cx + U(3), cy - U(3), u2, 2); else moon(cx + U(4), cy - U(3), U(5)); cloud(cx - U(1), cy + U(2), u2, 0, CLOUD); return; }
    if (c <= 48) { cloud(cx, cy, u2, 0, CLOUD); return; }
    cloud(cx, cy - U(1), u2, 0, CLOUD);
    if (c > 90) { cap(cx + U(1), cy + U(3), cx - U(1), cy + U(5), t, SUN); cap(cx - U(1), cy + U(5), cx + U(1), cy + U(5), t, SUN); cap(cx + U(1), cy + U(5), cx - U(1), cy + U(8), t, SUN); return; }
    int snow = (c > 67 && c <= 77) || (c > 82 && c <= 86);
    for (int i = -1; i <= 1; i++) {
        if (snow) disc(cx + i * U(4), cy + U(i ? 5 : 7), t, TEXT);
        else cap(cx + i * U(4) + U(1), cy + U(4), cx + i * U(4) - U(1), cy + U(6), t, WET);
    }
}
static const char *word_for(int c) {
    return c == 0 ? "Clear" : c <= 2 ? "Partly cloudy" : c == 3 ? "Cloudy" : c <= 48 ? "Fog" : c <= 57 ? "Drizzle" : c <= 67 ? "Rain"
         : c <= 77 ? "Snow" : c <= 82 ? "Showers" : c <= 86 ? "Snow showers" : "Thunderstorm";
}

static int num(const char **p) {
    int neg = 0, v = 0;
    while (**p == ' ') (*p)++;
    if (**p == '-') { neg = 1; (*p)++; }
    while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0';
    return neg ? -v : v;
}
static int is(const char *l, const char *k) { int n = 0; while (k[n]) { if (l[n] != k[n]) return 0; n++; } return l[n] == ' '; }
static void copy(char *d, int max, const char *s) { int n = 0; while (*s && *s != '\n' && n < max - 1) d[n++] = *s++; d[n] = 0; }

static void load(void) {
    int n = jt_readfile("WEATHER.TXT", file, sizeof file - 1);
    file[n < 0 ? 0 : n] = 0;
    nd = nh = 0; have = extra = 0; isday = 1; city[0] = 0; word[0] = 0;
    for (const char *l = file; *l; ) {
        const char *v = l; while (*v && *v != ' ' && *v != '\n') v++;
        if (*v == ' ') v++;
        if (is(l, "city")) copy(city, sizeof city, v);
        else if (is(l, "have")) have = num(&v);
        else if (is(l, "temp")) temp = num(&v);
        else if (is(l, "code")) code = num(&v);
        else if (is(l, "isday")) isday = num(&v);
        else if (is(l, "feels")) { feels = num(&v); extra = 1; }
        else if (is(l, "wind")) wind = num(&v);
        else if (is(l, "h") && nh < HOURS) { hh[nh] = num(&v); hcode[nh] = num(&v); htemp[nh] = num(&v); hday[nh] = num(&v); nh++; }
        else if (is(l, "d") && nd < DAYS) { wd[nd] = num(&v); dcode[nd] = num(&v); hi[nd] = num(&v); lo[nd] = num(&v); nd++; }
        while (*l && *l != '\n') l++;
        if (*l) l++;
    }
    if (!have || nd <= 0) { have = 0; nd = nh = 0; }
    if (!city[0]) copy(city, sizeof city, "Weather");
    copy(word, sizeof word, word_for(code));
}

static void say(const char *a, int v1, const char *b, int v2) {
    char l[100]; int n = cat(l, 0, a); n += itoa10(v1, l + n); n = cat(l, n, b); n += itoa10(v2, l + n); l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}

/* Stormy's sky (Sky.colors): top and bottom, by the weather and by day or night, dark enough for white words. */
static void sky(int vw, int vh) {
    int c = code, storm = c >= 95, rain = (c >= 51 && c <= 67) || (c >= 80 && c <= 82), snow = (c >= 71 && c <= 77) || c == 85 || c == 86, grey = c == 3 || (c >= 45 && c <= 48);
    unsigned a = storm ? 0x1B2030 : rain ? (isday ? 0x2B3A4F : 0x131B2A) : snow ? (isday ? 0x465A78 : 0x1B2740) : grey ? (isday ? 0x4A5A6E : 0x182030) : isday ? 0x1D5FC4 : 0x0B1530;
    unsigned b = storm ? 0x3A4156 : rain ? (isday ? 0x4A5C74 : 0x2A3A50) : snow ? (isday ? 0x6A7E9C : 0x3D5070) : grey ? (isday ? 0x6B7C90 : 0x2F3C50) : isday ? 0x3A86DA : 0x1B2D55;
    int k = jt_scale(&win), H = vh * k;
    for (int y = 0; y < H; y++) jt_fill_dev(&win, 0, y, vw * k, 1, over(a, b, y * 256 / H));
    if (!have) return;
    unsigned seed = 7;
    #define RND(n) ((int)((seed = seed * 1103515245u + 12345u) >> 16 & 0x7FFF) % (n))
    if (c <= 2 && isday) { soft(vw * 40 / 100, 0, vh * 3 / 4, 0x00FFE9B0, 90); soft(vw * 40 / 100, 0, vh / 4, 0x00FFFFFF, 120); }
    if (c <= 2 && !isday) {
        for (int i = 0; i < 70; i++) { int x = RND(vw * k), y = RND(H * 3 / 4), q = 60 + RND(150); jt_fill_dev(&win, x, y, 1 + (i % 5 == 0), 1 + (i % 5 == 0), over(over(a, b, y * 256 / H), 0x00FFFFFF, q)); }
        soft(vw * 40 / 100, vh / 10, vh / 2, 0x0099B2FF, 50);
    }
    if (c >= 1) {   /* soft cloud, more of it as the sky closes */
        int n = c <= 2 ? 5 : 12, al = c <= 2 ? 70 : isday ? 90 : 60;
        for (int i = 0; i < n; i++) { int x = RND(vw), y = RND(vh * 45 / 100); soft(x, y, vh / 5 + RND(vh / 5), isday ? 0x00DCE4F0 : 0x007D8CA8, al); }
    }
    if (rain || storm) for (int i = 0; i < vw / 7; i++) {   /* a slant of rain */
        int x = RND(vw * k), y = RND(H), l = (6 + RND(12)) * k, q = 30 + RND(70);
        for (int j = 0; j < l; j++) { int X = x - j / 4, Y = y - j; if (X >= 0 && Y >= 0 && X < vw * k) { unsigned *p = &win.pixels[Y * vw * k + X]; *p = over(*p, 0x00FFFFFF, q * (l - j) / l); } }
    }
    if (snow) for (int i = 0; i < vw / 6; i++) { int x = RND(vw), y = RND(vh), r = 1 + RND(2), q = 90 + RND(130); disc(x, y, r, over(win.pixels[y * k * vw * k + x * k], 0x00FFFFFF, q)); }
    #undef RND
}
static void span(int x, int y, int w, int lo0, int hi0, int l, int h) {   /* the ten days' scale, and this day's part of it from blue to gold */
    int k = jt_scale(&win), a = (l - lo0) * w * k / (hi0 - lo0), b = (h - lo0) * w * k / (hi0 - lo0), t = 4 * k;
    if (b - a < t) { b = a + t; if (b > w * k) { b = w * k; a = b - t; } }
    for (int i = 0; i < w * k; i++) for (int j = 0; j < t; j++) {
        int in = i >= a && i < b, s = in ? a : 0, e = in ? b : w * k, u = i - s < t / 2 ? t / 2 - (i - s) : i >= e - t / 2 ? i - (e - t / 2) + 1 : 0, v = j < t / 2 ? t / 2 - j : j - t / 2 + 1;
        unsigned *p = &win.pixels[(unsigned)(y * k + j) * win.width * (unsigned)k + (unsigned)(x * k + i)];
        if (!in) { if (!u || u * u + v * v <= t * t / 4 + 1) *p = over(*p, 0x00FFFFFF, 46); }
        else *p = !u || u * u + v * v <= t * t / 4 + 1 ? over(WET, 0x00FFCC4D, i * 256 / (w * k)) : over(*p, 0x00FFFFFF, 46);
    }
}

static void draw(void) {
    int vw = (int)win.width, vh = (int)win.height, pad = 14;
    char b[48];
    sky(vw, vh);
    if (!have) { center(city, vw / 2, vh / 2 - 34, TEXT, 1); center("No reading right now", vw / 2, vh / 2 - 8, TEXT, 0); return; }   /* offline or the feed failed: nothing made up */
    /* wide, the days stand at the right and the rest at the left; in a narrow window the days go under */
    int wide = vw >= 440, lw = wide ? (vw - 3 * pad) * 48 / 100 : vw - 2 * pad, mx = pad + lw / 2, hc = nh ? 88 : 0;
    deg(b, temp);
    int q = 170, big = jt_scale(&win) > 1 && jt_text_width(JT_FACE_DISPLAY, b) * q / 100 < lw, dy = big ? 28 : 8;   /* the big figures push the words down */
    int top = wide ? (vh - hc - pad - 130 - dy) / 2 : 12; if (top < 8) top = 8;
    center(city, mx, top, TEXT, 1);
    { char d[8]; itoa10(temp, d); int nw = jt_text_width(JT_FACE_DISPLAY, d);   /* the degree sign hangs outside the centre */
      if (big) jt_text_draw_pct(&win, JT_FACE_DISPLAY, mx - nw * q / 200, top + 4, TEXT, b, q); else jt_text_draw(&win, JT_FACE_DISPLAY, mx - nw / 2, top + 24, TEXT, b); }
    center(word, mx, top + 76 + dy, TEXT, 1);
    { int p = cat(b, 0, "H:"); p += deg(b + p, hi[0]); p = cat(b, p, "  L:"); deg(b + p, lo[0]); center(b, mx, top + 94 + dy, TEXT, 0); }
    if (extra) { int p = cat(b, 0, "Feels like "); p += deg(b + p, feels); p = cat(b, p, "   Wind "); p += itoa10(wind, b + p); cat(b, p, " km/h"); if (jt_text_width(JT_FACE_BODY, b) < lw) center(b, mx, top + 112 + dy, DIM, 0); }
    int hy = wide ? vh - pad - hc : top + 138 + dy;
    if (nh) {
        int n = lw / 44 < nh ? lw / 44 : nh, cw = (lw - 12) / (n ? n : 1);
        glass(pad, hy, lw, hc, 12, 110);
        for (int i = 0; i < n; i++) {
            int x = pad + 6 + i * cw + cw / 2, h = hh[i] % 12 ? hh[i] % 12 : 12, p = itoa10(h, b); cat(b, p, hh[i] < 12 ? "AM" : "PM");
            center(i ? b : "Now", x, hy + 9, i ? DIM : TEXT, !i);
            glyph(i ? hcode[i] : code, x, hy + 43, 3, i ? hday[i] : isday);   /* Now is the reading itself */
            deg(b, i ? htemp[i] : temp); center(b, x, hy + hc - 25, TEXT, 1);
        }
    }
    int x = wide ? 2 * pad + lw : pad, y = wide ? pad : hy + hc + pad, w = wide ? vw - x - pad : lw, h = vh - y - pad, n = nd, rh;
    if (h < 60) return;   /* a short narrow window: the hours are enough */
    while (n > 1 && (h - 34) / n < 21) n--;
    rh = (h - 34) / n; if (rh > 40) { rh = 40; }
    if (wide) { h = 34 + rh * n; y = (vh - h) / 2; }
    glass(x, y, w, h, 12, 110);
    { int p = itoa10(n, b); cat(b, p, "-day forecast"); text(b, x + 14, y + 9, DIM, 0); }
    int lo0 = lo[0], hi0 = hi[0];
    for (int i = 1; i < n; i++) { if (lo[i] < lo0) lo0 = lo[i]; if (hi[i] > hi0) hi0 = hi[i]; }
    if (hi0 <= lo0) hi0 = lo0 + 1;
    for (int i = 0; i < n; i++) {
        int ry = y + 30 + i * rh, ty = ry + (rh - jt_text_height(JT_FACE_BODY)) / 2, bx = x + 124, bw = w - 124 - 46;
        jt_fill_dev(&win, (x + 14) * jt_scale(&win), ry * jt_scale(&win), (w - 28) * jt_scale(&win), 1, 0x00566274);
        text(i ? WEEKDAY[wd[i] % 7] : "Today", x + 14, ty, TEXT, 1);
        glyph(dcode[i], x + 74, ry + rh / 2, rh >= 26 ? 3 : 2, 1);
        deg(b, lo[i]); text(b, x + 116 - jt_text_width(JT_FACE_BODY, b), ty, DIM, 0);
        if (bw > 20) span(bx, ry + rh / 2 - 2, bw, lo0, hi0, lo[i], hi[i]);
        deg(b, hi[i]); text(b, x + w - 14 - jt_text_width(JT_FACE_BOLD, b), ty, TEXT, 1);
    }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "weather: no window\n", 19); jt_exit(1); }
    load();
    draw();
    say("weather: ", have ? 1 : 0, " saved, days ", nd);
    say("weather: temp ", temp, " code ", code);
    say("weather: hours ", nh, " day ", isday);
    struct jt_event ev;
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK && (ev.a < 0 || ev.b < 0 || ev.a >= (int)win.width || ev.b >= (int)win.height)) break;   /* the red dot */
        if (ev.kind == JT_EV_KEY && ev.a == JT_KEY_ESC) break;
        if (ev.kind == 6) { load(); draw(); say("weather: reloaded, saved ", have ? 1 : 0, " temp ", temp);   /* 30.28.1: and the lines a start says, as the reading now comes after the window */
            say("weather: ", have ? 1 : 0, " saved, days ", nd); say("weather: temp ", temp, " code ", code); say("weather: hours ", nh, " day ", isday); }   /* 30.4.0, JT_EV_RELOAD (user/notes.c): Samantha set another town */
        flags = JT_POLL_PRESENT;
    }
    jt_write(1, "weather: closed\n", 16);
    jt_exit(0);
}
