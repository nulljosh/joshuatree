/* atlin: Atlin as a ring-3 program (30.55.0, the Pi): homes to rent or buy in a city, the best deals first, and the ones you saved.
 *
 * Joshua's real estate app (atlin.jaybulb.com) without the map, the photos and the sign-in. JT_SYS_HTTP_GET from /api/atlin (worker.js)
 * brings one city's search, already ranked: how far under the typical price of its bedroom count a home sits. The places are listed here
 * and only their position goes out. A saved home is its whole row in JT/ATLIN.TXT, so it can be read with no network. The rows are
 * strangers' words: bytes are forced printable, every count is capped, a row that is not whole is dropped, and a reply with no home in it
 * leaves what was there. A file it cannot read is kept as ATLIN.OLD. tools/checks/arm64-atlin-check.py drives it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define RULE  (dark ? 0x0038383Au : 0x00D5DBE3u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)
#define PICK  (dark ? 0x00223A52u : 0x00DDEBF8u)
#define GOOD  (dark ? 0x0077D9A0u : 0x00146C43u)

#define COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define HOMES 60
#define KEPT 30
#define TYPED 30
#define PAD 20
#define TOP 66
#define ROW 44
#define BIG 20000
#define LONG 260      /* the longest row kept: the server's fields add to under this */

enum { F_PRICE, F_MONEY, F_BEDS, F_SQFT, F_DEAL, F_DAYS, F_TYPE, F_SOURCE, F_TITLE, F_AREA, F_ID, FIELDS };
struct home { const char *f[FIELDS]; char buy; };
struct city { const char *name, *cc, *at; };
static const struct city cities[] = {
    {"Langley", "CA", "49.1042,-122.6604"}, {"Vancouver", "CA", "49.2827,-123.1207"}, {"Surrey", "CA", "49.1913,-122.8490"}, {"Burnaby", "CA", "49.2488,-122.9805"},
    {"Richmond", "CA", "49.1666,-123.1336"}, {"Coquitlam", "CA", "49.2838,-122.7932"}, {"Abbotsford", "CA", "49.0504,-122.3045"}, {"Chilliwack", "CA", "49.1579,-121.9514"},
    {"Victoria", "CA", "48.4284,-123.3656"}, {"Nanaimo", "CA", "49.1659,-123.9401"}, {"Kelowna", "CA", "49.8880,-119.4960"}, {"Kamloops", "CA", "50.6745,-120.3273"},
    {"Prince George", "CA", "53.9171,-122.7497"}, {"Calgary", "CA", "51.0447,-114.0719"}, {"Edmonton", "CA", "53.5461,-113.4938"}, {"Winnipeg", "CA", "49.8951,-97.1384"},
    {"Toronto", "CA", "43.6532,-79.3832"}, {"Ottawa", "CA", "45.4215,-75.6972"}, {"Montreal", "CA", "45.5019,-73.5674"}, {"Halifax", "CA", "44.6488,-63.5752"},
    {"Seattle", "US", "47.6062,-122.3321"}, {"Portland", "US", "45.5152,-122.6784"}, {"San Francisco", "US", "37.7749,-122.4194"}, {"Los Angeles", "US", "34.0522,-118.2437"},
    {"New York", "US", "40.7128,-74.0060"}, {"Chicago", "US", "41.8781,-87.6298"}, {"Austin", "US", "30.2672,-97.7431"}, {"London", "GB", "51.5072,-0.1276"},
};
static const char *const views[] = {"Rent", "Buy", "Saved"};

static struct jt_window_info win JT_DATA;
static char got[2][BIG] JT_DATA, keep[KEPT * LONG + 64] JT_DATA, split[KEPT * LONG + 64] JT_DATA, file[KEPT * LONG + 64] JT_DATA;
static struct home homes[HOMES] JT_DATA, saved[KEPT] JT_DATA;
static int cur JT_DATA, nh JT_DATA, ns JT_DATA, view JT_DATA, sel JT_DATA, top JT_DATA, open JT_DATA, place JT_DATA, picking JT_DATA, tlen JT_DATA, nr JT_DATA, want JT_DATA;
static short row[COUNT(cities)] JT_DATA;
static char typed[TYPED + 1] JT_DATA;
static const char *note JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64]; int n = put(l, 0, a); n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int x, int y, int w, int face, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static int value(const char *s) { int v = 0, neg = *s == '-', n = 0; for (s += neg; *s >= '0' && *s <= '9' && n < 9; s++, n++) v = v * 10 + *s - '0'; return neg ? -v : v; }
static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return !*a && !*b; }

/* one "n f|f|...\n" row at p, split where it lies: the next line, and *ok when it was whole */
static char *one(char *p, struct home *h, int *ok) {
    int k = 0, ours = p[0] == 'n' && p[1] == ' '; char *q = ours ? p + 2 : p, *at = q;
    h->f[0] = q;
    for (; *q && *q != '\n'; q++) if (ours && *q == '|') { *q = 0; if (q - at > 120) k = FIELDS; at = q + 1; if (++k < FIELDS) h->f[k] = at; }
    int whole = *q == '\n'; if (whole) *q++ = 0;
    int digits = 0; while (k == FIELDS - 1 && h->f[F_PRICE][digits]) digits++;
    *ok = ours && whole && k == FIELDS - 1 && digits <= 9 && value(h->f[F_PRICE]) > 0 && h->f[F_TITLE][0] && h->f[F_ID][0];
    return q;
}
static void clean(char *b, int n) { b[n] = 0; for (int i = 0; i < n; i++) if (b[i] != '\n' && (b[i] < 0x20 || b[i] > 0x7e)) b[i] = '?'; }
static int parse(char *b, int n, int buy) {   /* a reply into homes[]; 0, and homes as they were, with no whole row in it */
    static struct home g[HOMES] JT_DATA; int m = 0;
    clean(b, n);
    const char *h = "have 1\n"; for (int i = 0; h[i]; i++) if (b[i] != h[i]) return 0;
    for (char *p = b + 7; *p && m < HOMES; ) { int ok; p = one(p, &g[m], &ok); g[m].buy = (char)buy; if (ok) m++; }
    if (!m) return 0;
    for (int i = 0; i < m; i++) homes[i] = g[i];
    nh = m; return 1;
}

/* ---- the saved: "atlin 1", "c Place", then "r " or "s " and a row each, rent or sale ---- */
static void reread(void) {   /* saved[] from keep[], which holds only rows */
    int n = 0; while (keep[n]) { split[n] = keep[n]; n++; } split[n] = 0; ns = 0;
    for (char *p = split; *p && ns < KEPT; ) {
        int buy = p[0] == 's', ok = 0; if ((p[0] != 'r' && p[0] != 's') || p[1] != ' ') break;
        p = one(p + 2, &saved[ns], &ok); saved[ns].buy = (char)buy; if (ok) ns++;
    }
}
static int store(void) {
    int n = put(file, 0, "atlin 1\nc "); n = put(file, n, cities[place].name); file[n++] = '\n'; n = put(file, n, keep);
    if (jt_writefile("ATLIN.TXT", file, (unsigned)n) == n) return 1;
    note = "The card would not keep that, so it is only here until you close this."; return 0;
}
static int valid(const char *p) {   /* every line of the saved rows is whole */
    int n = 0, rows = 0;
    while (*p) {
        const char *e = p; int bars = 0; while (*e && *e != '\n') bars += *e++ == '|';
        if (*e != '\n' || e - p > LONG || bars != FIELDS - 1 || (p[0] != 'r' && p[0] != 's') || p[1] != ' ' || p[2] != 'n' || p[3] != ' ' || ++rows > KEPT) return 0;
        n += (int)(e - p) + 1; p = e + 1;
    }
    return n < (int)sizeof keep;
}
static void load(void) {
    int n = jt_readfile("ATLIN.TXT", file, sizeof file); if (n <= 0) return;
    int ok = n < (int)sizeof file; if (ok) { file[n] = 0; for (int i = 0; i < n; i++) if (file[i] != '\n' && (file[i] < 0x20 || file[i] > 0x7e)) ok = 0; }
    const char *h = "atlin 1\nc "; char *p = file; while (ok && *h) if (*p++ != *h++) ok = 0;
    if (ok) {
        char *e = p; while (*e && *e != '\n') e++;
        if (*e && valid(e + 1)) { *e = 0; for (int i = 0; i < COUNT(cities); i++) if (same(cities[i].name, p)) place = i; put(keep, 0, e + 1); reread(); return; }
    }
    jt_writefile("ATLIN.OLD", file, (unsigned)n); note = "The saved file could not be read. It is kept as ATLIN.OLD, and this starts again."; say("atlin: could not read ", n);
}
static int where(const struct home *m) { for (int i = 0; i < ns; i++) if (saved[i].buy == m->buy && same(saved[i].f[F_ID], m->f[F_ID])) return i; return -1; }
static void toggle(const struct home *m) {   /* save it, or take it off */
    int i = where(m), n = 0; while (keep[n]) n++;
    if (i >= 0) {
        char *p = keep; while (i--) while (*p++ != '\n') {}
        char *e = p; while (*e++ != '\n') {}
        while ((*p++ = *e++)) {}
    } else {
        int len = 5; for (int k = 0; k < FIELDS; k++) { const char *s = m->f[k]; while (*s++) len++; len++; }
        if (ns == KEPT || len > LONG) { note = "Thirty is the most kept. Take one off first."; return; }
        keep[n++] = m->buy ? 's' : 'r'; n = put(keep, n, " n ");
        for (int k = 0; k < FIELDS; k++) { n = put(keep, n, m->f[k]); keep[n++] = k == FIELDS - 1 ? '\n' : '|'; }
        keep[n] = 0;
    }
    reread(); store(); say("atlin: saved ", ns);
}

/* ---- the search ---- */
static void fetch(void) {
    const struct city *c = &cities[place]; char path[160], *b = got[!cur]; int buy = view == 1;
    int n = put(path, 0, "/api/atlin?at="); n = put(path, n, c->at); n = put(path, n, "&cc="); n = put(path, n, c->cc); n = put(path, n, "&city=");
    for (const char *s = c->name; *s; s++) if (*s == ' ') n = put(path, n, "%20"); else path[n++] = *s;
    path[n] = 0; put(path, n, buy ? "&mode=sale" : "&mode=rent");
    int r = jt_http_get(path, b, BIG - 1); say("atlin: fetch ", r);
    if (r > 0 && parse(b, r, buy)) { cur = !cur; note = 0; say("atlin: homes ", nh); return; }
    note = r == -19 ? "No network. Atlin searches online. Your saved homes are still here." : r > 0 ? "Nothing is listed there right now." : "The search did not come. Press Enter to try again.";
}
static void sift(void) {
    nr = 0;
    for (int i = 0; i < COUNT(cities); i++) { const char *s = cities[i].name; int hit = !tlen; for (; *s && !hit; s++) { int j = 0; while (j < tlen && low(s[j]) == typed[j]) j++; hit = j == tlen; } if (hit) row[nr++] = (short)i; }
    sel = top = 0;
}
static int count(void) { return picking ? nr : view == 2 ? ns : nh; }
static const struct home *at(int i) { return view == 2 ? &saved[i] : &homes[i]; }
static void look(int v) { view = v; sel = top = open = 0; if (v < 2) { nh = 0; want = 1; note = 0; } say("atlin: page ", v); }

/* ---- the screen ---- */
static int money(char *d, int n, const struct home *m) {
    const char *c = m->f[F_MONEY]; int v = value(m->f[F_PRICE]);
    if (same(c, "CAD") || same(c, "USD") || same(c, "AUD")) d[n++] = '$'; else { n = put(d, n, c); d[n++] = ' '; }
    char t[16]; int len = num(t, 0, v);
    for (int i = 0; i < len; i++) { d[n++] = t[i]; if (i + 1 < len && (len - 1 - i) % 3 == 0) d[n++] = ','; }
    if (!m->buy) n = put(d, n, " a month");
    d[n] = 0; return n;
}
static int size(char *d, int n, const struct home *m) {
    int beds = value(m->f[F_BEDS]), sq = value(m->f[F_SQFT]);
    if (beds) { n = num(d, n, beds); n = put(d, n, " bed "); }
    n = put(d, n, m->f[F_TYPE]); if (sq) { n = put(d, n, ", "); n = num(d, n, sq); n = put(d, n, " sq ft"); }
    return n;
}
static const char *deal(char *d, const struct home *m) { int v = value(m->f[F_DEAL]); if (v < 5) return ""; int n = num(d, 0, v); put(d, n, "% under"); return d; }
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD, R = (H - TOP - 36) / ROW, n; char t[300], u[200]; const char *foot;
    rect(0, 0, W, H, BG);
    if (R < 1) R = 1;
    for (int i = 0; i < COUNT(views); i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 16, i == view ? LINK : HINT, views[i]) + 18;
    n = put(t, 0, cities[place].name); put(t, n, "  (c changes it)"); if (view < 2) jt_text_draw(&win, JT_FACE_BODY, W - PAD - jt_text_width(JT_FACE_BODY, t), 16, HINT, t);
    if (picking) {
        n = put(t, 0, tlen ? "Find: " : "Type to find a place"); put(t, n, typed); jt_text_draw(&win, JT_FACE_BOLD, PAD, 40, INK, t);
        foot = "up/down   enter searches there   esc back";
    } else if (open) {
        const struct home *m = at(sel); int y = 46;
        money(t, 0, m); jt_text_draw(&win, JT_FACE_BOLD, PAD, y, INK, t); if (deal(u, m)[0]) { n = put(t, 0, deal(u, m)); put(t, n, " the usual price for its size here"); fit(t, PAD, y + 24, W - 2 * PAD, JT_FACE_BODY, GOOD); }
        y += 52; size(t, 0, m); fit(t, PAD, y, W - 2 * PAD, JT_FACE_BODY, INK); y += 24;
        const char *s = m->f[F_TITLE];
        while (*s && y < H - 110) {   /* the title, wrapped */
            int k = 0, cut = 0; while (s[k] && k < 160) { t[k] = s[k]; t[k + 1] = 0; if (jt_text_width(JT_FACE_BODY, t) > W - 2 * PAD) break; k++; if (!s[k] || s[k] == ' ') cut = k; }
            if (!cut) cut = k ? k : 1;
            for (int i = 0; i < cut; i++) t[i] = s[i];
            t[cut] = 0; jt_text_draw(&win, JT_FACE_BODY, PAD, y, INK, t); s += cut; while (*s == ' ') s++; y += 22;
        }
        n = put(t, 0, m->f[F_AREA]); if (n) n = put(t, n, ". "); n = put(t, n, "Posted "); n = num(t, n, value(m->f[F_DAYS])); n = put(t, n, " days before the search, on "); put(t, n, m->f[F_SOURCE]); fit(t, PAD, y + 4, W - 2 * PAD, JT_FACE_BODY, HINT);
        fit("To reach them, open it on atlin.jaybulb.com.", PAD, y + 28, W - 2 * PAD, JT_FACE_BODY, HINT);
        foot = where(m) >= 0 ? "space takes it off Saved   left/right   esc back" : "space saves it   left/right   esc back";
    } else foot = view == 2 ? "up/down   enter opens   space takes one off   tab next page" : "up/down   enter opens   space saves   c place   tab next page";
    if (!open) {
        int C = count();
        if (sel >= C) sel = C ? C - 1 : 0;
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!C) fit(picking ? "No place by that name here." : view == 2 ? "Nothing saved yet. Space on a home keeps it here." : note ? note : "Searching...", PAD, TOP, W - 2 * PAD, JT_FACE_BODY, HINT);
        for (int i = 0; i < R && top + i < C; i++) {
            int y = TOP + i * ROW;
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            if (picking) { jt_text_draw(&win, JT_FACE_BOLD, PAD, y + 12, INK, cities[row[top + i]].name); continue; }
            const struct home *m = at(top + i); const char *d = deal(u, m); int w = jt_text_width(JT_FACE_BOLD, d);
            if (d[0]) jt_text_draw(&win, JT_FACE_BOLD, W - PAD - w, y + 2, GOOD, d);
            n = money(t, 0, m); n = put(t, n, "   "); size(t, n, m); fit(t, PAD, y + 2, W - 2 * PAD - w - 12, JT_FACE_BOLD, INK);
            n = put(t, 0, view != 2 && where(m) >= 0 ? "Saved. " : ""); n = put(t, n, m->f[F_TITLE]); if (m->f[F_AREA][0]) { n = put(t, n, ", "); put(t, n, m->f[F_AREA]); }
            fit(t, PAD, y + 21, W - 2 * PAD, JT_FACE_BODY, HINT);
            rect(PAD, y + ROW - 2, W - 2 * PAD, 1, RULE);
        }
    }
    int shown = note && (open || count());
    fit(shown ? note : foot, PAD, H - 26, W - 2 * PAD, JT_FACE_BODY, shown ? INK : HINT);
}

/* ---- the keys ---- */
static void pick(void) { picking = 1; open = 0; typed[tlen = 0] = 0; sift(); say("atlin: places ", nr); }
static void choose(void) { place = row[sel]; picking = 0; say("atlin: place ", place); store(); look(view == 2 ? 0 : view); }
static int key(int k) {   /* 0 when it did nothing */
    int rub = k == '\b' || k == 127, enter = k == '\n' || k == JT_KEY_ENTER;
    if (k == JT_KEY_DOWN && !open) { if (sel + 1 < count()) sel++; return 1; }
    if (k == JT_KEY_UP && !open) { if (sel) sel--; return 1; }
    if (picking) {
        if (enter) { if (nr) choose(); }
        else if (rub) { if (!tlen) picking = 0; else { typed[--tlen] = 0; sift(); } }
        else if (k >= ' ' && k < 127 && tlen < TYPED) { typed[tlen++] = (char)low(k); typed[tlen] = 0; sift(); }
        else return 0;
        return 1;
    }
    if (k == '\t') { look((view + 1) % COUNT(views)); return 1; }
    if (k == 'c' && view < 2) { pick(); return 1; }
    if (k == ' ') { if (sel >= count()) return 0; toggle(at(sel)); if (view == 2 && sel >= ns) open = 0; return 1; }
    if (open) {
        if (rub) open = 0;
        else if (k == JT_KEY_RIGHT && sel + 1 < count()) sel++;
        else if (k == JT_KEY_LEFT && sel) sel--;
        else return 0;
        return 1;
    }
    if (enter) { if (sel < count()) { open = 1; say("atlin: opens ", sel); } else if (view < 2) { want = 1; note = 0; } return 1; }
    return 0;
}
static int click(int x, int y) {
    if (y < TOP - 26) {
        int p = PAD; for (int i = 0; i < COUNT(views); i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { picking = 0; look(i); return 1; } p += w + 18; }
        if (view < 2 && x > (int)win.width / 2) { pick(); return 1; }
        return 0;
    }
    int i = (y - TOP) / ROW;
    if (open || y < TOP || i >= ((int)win.height - TOP - 36) / ROW || top + i >= count()) return 0;
    sel = top + i; if (picking) choose(); else { open = 1; say("atlin: opens ", sel); }
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "atlin: no window\n", 17); jt_exit(1); }
    load(); say("atlin: kept ", ns); want = 1; draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want && view < 2 && !picking) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (count()) note = 0; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        if (count()) note = 0;
        if (ev.a == JT_KEY_ESC) { if (picking) picking = 0; else if (open) open = 0; else break; }
        else if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "atlin: closed\n", 14);
    jt_exit(0);
}
