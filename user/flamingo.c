/* flamingo: Flamingo as a ring-3 program (30.54.0, the Pi): the map with its pins, the places, the missions and the collectibles.
 *
 * Joshua's unofficial GTA VI map (flamingo.jaybulb.com) without the sign-in, the layers and the satellite look. The coast, the places,
 * the missions and the counts are Flamingo's own (user/flamingo_data.h, made by tools/gen/flamingo-data.mjs). Mission names stay hidden
 * until asked for. It never goes online: what you tick stays in JT/FLAMINGO.TXT, by Flamingo's ids. A file it cannot read is kept as
 * FLAMINGO.OLD, not written over. Not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
 * tools/checks/arm64-flamingo-check.py drives it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "flamingo_data.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define RULE  (dark ? 0x0038383Au : 0x00D5DBE3u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)
#define PICK  (dark ? 0x00223A52u : 0x00DDEBF8u)
#define SEA   (dark ? 0x0017283Au : 0x00CFE3F6u)
#define LAND  (dark ? 0x002F3A30u : 0x00D9E8C8u)

#define COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define PLACES COUNT(f_places)
#define MISSIONS COUNT(f_missions)
#define THINGS COUNT(f_things)
#define TOP 50
#define PAD 20
#define ROW 42
#define TYPED 30
#define FILE_MAX 16384   /* every place and mission ticked is under 8000 bytes */
enum { V_MAP, V_PLACES, V_MISSIONS, V_COLLECT };
static const char *const views[] = {"Map", "Places", "Missions", "Collect"};

static struct jt_window_info win JT_DATA;
static int view JT_DATA, sel JT_DATA, top JT_DATA, pin JT_DATA, zoom JT_DATA = 1, spoil JT_DATA, tlen JT_DATA, nr JT_DATA;
static char typed[TYPED + 1] JT_DATA, file[FILE_MAX] JT_DATA;
static unsigned char been[PLACES] JT_DATA, done[MISSIONS] JT_DATA;
static unsigned short got[THINGS] JT_DATA;
static short row[PLACES] JT_DATA;
static const char *note JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64]; int n = put(l, 0, a); n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int x, int y, int w, int face, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static int ticks(const unsigned char *a, int n) { int k = 0; for (int i = 0; i < n; i++) k += a[i]; return k; }

/* ---- the file: one line a tick, by Flamingo's own ids ----------------------- */
static void save(void) {
    int n = put(file, 0, "flamingo 1\n");
    for (int i = 0; i < PLACES; i++) if (been[i]) { n = put(file, put(file, n, "p "), f_places[i].id); file[n++] = '\n'; }
    for (int i = 0; i < MISSIONS; i++) if (done[i]) { n = put(file, put(file, n, "m "), f_missions[i].id); file[n++] = '\n'; }
    for (int i = 0; i < THINGS; i++) if (got[i]) { n = put(file, put(file, n, "c "), f_things[i].id); file[n++] = ' '; n = num(file, n, got[i]); file[n++] = '\n'; }
    if (jt_writefile("FLAMINGO.TXT", file, (unsigned)n) != n) note = "The card would not keep that, so it is only here until you close this.";
}
static int word(const char **p, char *d, int cap) { int n = 0; while (**p > ' ' && **p <= '~') { if (n + 1 >= cap) return 0; d[n++] = *(*p)++; } d[n] = 0; return n; }
static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return !*a && !*b; }
static int parse(const char *p) {   /* all of it, or 0. An id this build does not know is left out */
    const char *h = "flamingo 1\n"; char id[48]; while (*h) if (*p++ != *h++) return 0;
    while (*p) {
        int kind = *p++; if (*p++ != ' ' || !word(&p, id, sizeof id)) return 0;
        if (kind == 'p') { for (int i = 0; i < PLACES; i++) if (same(f_places[i].id, id)) been[i] = 1; }
        else if (kind == 'm') { for (int i = 0; i < MISSIONS; i++) if (same(f_missions[i].id, id)) done[i] = 1; }
        else if (kind == 'c') {
            int v = 0, n = 0; if (*p++ != ' ') return 0;
            while (*p >= '0' && *p <= '9' && n < 4) { v = v * 10 + *p++ - '0'; n++; }
            if (!n) return 0;
            for (int i = 0; i < THINGS; i++) if (same(f_things[i].id, id)) got[i] = (unsigned short)(v > f_things[i].total ? f_things[i].total : v);
        } else return 0;
        if (*p++ != '\n') return 0;
    }
    return 1;
}
static void wipe(void) { for (int i = 0; i < PLACES; i++) been[i] = 0; for (int i = 0; i < MISSIONS; i++) done[i] = 0; for (int i = 0; i < THINGS; i++) got[i] = 0; }
static void load(void) {
    int n = jt_readfile("FLAMINGO.TXT", file, sizeof file); if (n <= 0) return;
    int fits = n < (int)sizeof file; if (fits) { file[n] = 0; for (int i = 0; i < n; i++) if (!file[i]) fits = 0; }
    if (fits && parse(file)) return;
    wipe(); jt_writefile("FLAMINGO.OLD", file, (unsigned)n); note = "The saved file could not be read. It is kept as FLAMINGO.OLD, and this starts again."; say("flamingo: could not read ", n);
}

/* ---- the map ----------------------------------------------------------------- */
static int mx JT_DATA, my JT_DATA, mw JT_DATA, mh JT_DATA, mk JT_DATA, cx JT_DATA, cy JT_DATA;   /* the map's box, its scale in 65536ths, the map point at its middle */
static void frame(void) {
    mx = 0; my = TOP - 10; mw = (int)win.width; mh = (int)win.height - my - 78; if (mh < 40) mh = 40;
    mk = mh * 65536 / F_TALL * zoom; cx = F_WIDE / 2; cy = F_TALL / 2;
    if (zoom > 1 && f_places[pin].x >= 0) { cx = f_places[pin].x; cy = f_places[pin].y; }
}
static int sx(int x) { return mx + mw / 2 + (int)((long)(x - cx) * mk >> 16); }
static int sy(int y) { return my + mh / 2 + (int)((long)(y - cy) * mk >> 16); }
static void fill(const struct f_poly *p) {   /* one screen row at a time: where the row crosses the outline, filled in pairs */
    const short *q = f_xy + 2 * p->at;
    for (int y = my; y < my + mh; y++) {
        int at = cy * 16 + (int)((long)(y - my - mh / 2) * 16 * 65536 / mk) + 1, x[64], n = 0;
        for (int i = 0, j = p->n - 1; i < p->n; j = i++) {
            int ay = q[2 * j + 1] * 16, by = q[2 * i + 1] * 16;
            if ((ay <= at) == (by <= at) || n == 64) continue;
            int v = q[2 * j] * 16 + (q[2 * i] - q[2 * j]) * 16 * (at - ay) / (by - ay), k = n++;
            while (k && x[k - 1] > v) { x[k] = x[k - 1]; k--; }
            x[k] = v;
        }
        for (int i = 0; i + 1 < n; i += 2) {
            int a = mx + mw / 2 + (int)((long)(x[i] - cx * 16) * mk >> 20), b = mx + mw / 2 + (int)((long)(x[i + 1] - cx * 16) * mk >> 20);
            if (a < mx) a = mx;
            if (b > mx + mw) b = mx + mw;
            if (b > a) rect(a, y, b - a, 1, p->water ? SEA : LAND);
        }
    }
}
static void dot(int i, int r, unsigned c) { int x = sx(f_places[i].x), y = sy(f_places[i].y); if (x - r >= mx && x + r < mx + mw && y - r >= my && y + r < my + mh) rect(x - r, y - r, 2 * r + 1, 2 * r + 1, c); }
static void draw_map(void) {
    frame(); rect(mx, my, mw, mh, SEA);
    for (int i = 0; i < COUNT(f_polys); i++) fill(&f_polys[i]);
    for (int i = 0; i < PLACES; i++) if (f_places[i].x >= 0) { dot(i, 3, f_cats[f_places[i].cat].color); if (been[i]) dot(i, 1, 0x00FFFFFFu); }
    const struct f_place *p = &f_places[pin]; char t[200]; int n;
    if (p->x >= 0) { dot(pin, 6, INK); dot(pin, 4, f_cats[p->cat].color); if (been[pin]) dot(pin, 1, 0x00FFFFFFu); }
    n = put(t, 0, f_cats[p->cat].name); if (f_regions[p->region][0]) { n = put(t, n, ", "); n = put(t, n, f_regions[p->region]); } if (p->x < 0) n = put(t, n, ". Not on the map"); if (been[pin]) put(t, n, ". Been there");
    int x = fit(p->name, PAD, my + mh + 6, (int)win.width / 2, JT_FACE_BOLD, INK); fit(t, x + 12, my + mh + 6, (int)win.width - x - 12 - PAD, JT_FACE_BODY, HINT);
    fit(p->note, PAD, my + mh + 28, (int)win.width - 2 * PAD, JT_FACE_BODY, HINT);
}

/* ---- the lists ---------------------------------------------------------------- */
static int within(const char *s) { for (; *s; s++) { int j = 0; while (j < tlen && s[j] && low(s[j]) == low(typed[j])) j++; if (j == tlen) return 1; } return 0; }
static void sift(void) { nr = 0; sel = top = 0; for (int i = 0; i < PLACES; i++) if (!tlen || within(f_places[i].name) || within(f_regions[f_places[i].region]) || within(f_cats[f_places[i].cat].name)) row[nr++] = (short)i; }
static int count(void) { return view == V_PLACES ? nr : view == V_MISSIONS ? MISSIONS : view == V_COLLECT ? THINGS : 0; }
static int rows(void) { int r = ((int)win.height - TOP - 36 - 36) / ROW; return r > 0 ? r : 1; }
static void entry(int i, char *a, char *b, char *side, int *on) {
    int n; a[0] = b[0] = side[0] = 0; *on = -1;
    if (view == V_PLACES) { const struct f_place *p = &f_places[row[i]]; put(a, 0, p->name); n = put(b, 0, f_cats[p->cat].name); if (f_regions[p->region][0]) { n = put(b, n, ", "); n = put(b, n, f_regions[p->region]); } n = put(b, n, ". "); put(b, n, p->note); *on = been[row[i]]; }
    else if (view == V_MISSIONS) {
        const struct f_mission *m = &f_missions[i]; n = put(a, 0, "Mission "); n = num(a, n, m->chapter); a[n++] = '.'; n = num(a, n, m->n);
        if (spoil) { n = put(a, n, "  "); put(a, n, m->name); n = put(b, 0, m->title); if (m->who[0]) { n = put(b, n, ". "); put(b, n, m->who); } }
        else { n = put(b, 0, "Chapter "); num(b, n, m->chapter); }
        *on = done[i];
    } else { const struct f_thing *c = &f_things[i]; put(a, 0, c->name); put(b, 0, c->note); n = num(side, 0, got[i]); n = put(side, n, " of "); num(side, n, c->total); }
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD, n; const char *foot; static char a[200], b[400]; char side[24];
    rect(0, 0, W, H, BG);
    for (int i = 0; i < COUNT(views); i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 16, i == view ? LINK : HINT, views[i]) + 18;
    if (view == V_MAP) { draw_map(); foot = "Unofficial. Map: map.gtadb.org, CC BY 4.0.  +/- zoom, space ticks"; }
    else {
        if (view == V_PLACES) { n = put(a, 0, tlen ? "Find: " : "Type to find a place.  "); if (tlen) put(a, n, typed); else { n = num(a, n, ticks(been, PLACES)); n = put(a, n, " of "); n = num(a, n, PLACES); put(a, n, " visited"); } }
        else if (view == V_MISSIONS) { n = num(a, 0, ticks(done, MISSIONS)); n = put(a, n, " of "); n = num(a, n, MISSIONS); put(a, n, spoil ? " done. Names are showing" : " done. Names are hidden"); }
        else put(a, 0, "How many you have found");
        jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, a);
        int R = rows(), C = count();
        if (sel >= C) sel = C ? C - 1 : 0;
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!C) jt_text_draw(&win, JT_FACE_BODY, PAD, TOP + 42, HINT, "Nothing has that.");
        for (int i = 0; i < R && top + i < C; i++) {
            int y = TOP + 30 + i * ROW, l = PAD, r = W - PAD, on; entry(top + i, a, b, side, &on);
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            if (on >= 0) { rect(PAD, y + 12, 18, 18, HINT); rect(PAD + 1, y + 13, 16, 16, BG); if (on) rect(PAD + 3, y + 15, 12, 12, LINK); l += 30; }
            if (side[0]) { r -= jt_text_width(JT_FACE_BOLD, side); jt_text_draw(&win, JT_FACE_BOLD, r, y + 2, INK, side); r -= 10; }
            fit(a, l, y + 2, r - l, JT_FACE_BOLD, INK); fit(b, l, y + 21, W - PAD - l, JT_FACE_BODY, HINT);
            rect(PAD, y + ROW - 2, W - 2 * PAD, 1, RULE);
        }
        foot = view == V_PLACES ? "enter shows it on the map   space ticks it   tab next page" : view == V_MISSIONS ? "space ticks it   s shows or hides names   tab next page" : "left one less   right one more   tab next page";
    }
    fit(note ? note : foot, PAD, H - 26, W - 2 * PAD, JT_FACE_BODY, note ? INK : HINT);
}

/* ---- the keys ------------------------------------------------------------------ */
static void look(int v) { view = v; sel = top = 0; typed[tlen = 0] = 0; sift(); say("flamingo: page ", v); }
static void tick_place(int i) { been[i] ^= 1; save(); say("flamingo: places ", ticks(been, PLACES)); }
static void tick(void) {
    if (view == V_MAP) tick_place(pin);
    else if (view == V_PLACES) { if (sel < nr) tick_place(row[sel]); }
    else if (view == V_MISSIONS) { done[sel] ^= 1; save(); say("flamingo: missions ", ticks(done, MISSIONS)); }
}
static int show(int i) { if (f_places[i].x < 0) { note = "Nobody knows where that one is yet."; return 1; } pin = i; look(V_MAP); return 1; }
static void step(int by) { do pin = (pin + by + PLACES) % PLACES; while (f_places[pin].x < 0); say("flamingo: pin ", pin); }
static int key(int k) {   /* 0 when it did nothing */
    int up = k == JT_KEY_UP, down = k == JT_KEY_DOWN, side = k == JT_KEY_RIGHT ? 1 : k == JT_KEY_LEFT ? -1 : 0, rub = k == '\b' || k == 127;
    if (k == '\t') { look((view + 1) % COUNT(views)); return 1; }
    if (view == V_MAP) {
        if (side || up || down) step(side ? side : down ? 1 : -1);
        else if (k == '+' || k == '=') { if (zoom < 8) zoom *= 2; say("flamingo: zoom ", zoom); }
        else if (k == '-') { if (zoom > 1) zoom /= 2; say("flamingo: zoom ", zoom); }
        else if (k == ' ' || k == '\n' || k == JT_KEY_ENTER) tick();
        else return 0;
        return 1;
    }
    if (up) { if (sel) sel--; return 1; }
    if (down) { if (sel + 1 < count()) sel++; return 1; }
    if (view == V_COLLECT) {
        if (!side || (side < 0 ? !got[sel] : got[sel] == f_things[sel].total)) return 0;
        got[sel] = (unsigned short)(got[sel] + side); save(); say("flamingo: found ", got[sel]); return 1;
    }
    if (k == ' ') { tick(); return 1; }
    if (view == V_MISSIONS) { if (k == 's') spoil = !spoil; else if (k == '\n' || k == JT_KEY_ENTER) tick(); else return 0; return 1; }
    if (k == '\n' || k == JT_KEY_ENTER) return sel < nr ? show(row[sel]) : 0;
    if (rub) { if (!tlen) return 0; typed[--tlen] = 0; }
    else if (k > ' ' && k < 127 && tlen < TYPED) { typed[tlen++] = (char)low(k); typed[tlen] = 0; }
    else return 0;
    sift(); say("flamingo: list ", nr); return 1;
}
static int click(int x, int y) {
    if (y < TOP - 12) { int p = PAD; for (int i = 0; i < COUNT(views); i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { look(i); return 1; } p += w + 18; } return 0; }
    if (view == V_MAP) {   /* the nearest pin, if one is close */
        int best = -1, far = 12 * 12; frame();
        for (int i = 0; i < PLACES; i++) if (f_places[i].x >= 0) { int dx = sx(f_places[i].x) - x, dy = sy(f_places[i].y) - y; if (dx * dx + dy * dy < far) { far = dx * dx + dy * dy; best = i; } }
        if (best < 0) return 0;
        pin = best; say("flamingo: pin ", pin); return 1;
    }
    int i = (y - TOP - 30) / ROW; if (y < TOP + 30 || i >= rows() || top + i >= count()) return 0;
    sel = top + i;
    if (view == V_COLLECT) return 1;
    if (view == V_MISSIONS || x < PAD + 30) tick(); else show(row[sel]);
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "flamingo: no window\n", 20); jt_exit(1); }
    load(); sift(); say("flamingo: places ", ticks(been, PLACES)); say("flamingo: missions ", ticks(done, MISSIONS)); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; note = 0; click(ev.a, ev.b); draw(); flags = JT_POLL_PRESENT; continue; }
        if (ev.kind != JT_EV_KEY) continue;
        note = 0;
        if (ev.a == JT_KEY_ESC) { if (view == V_PLACES && tlen) { typed[tlen = 0] = 0; sift(); } else break; }
        else if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "flamingo: closed\n", 17);
    jt_exit(0);
}
