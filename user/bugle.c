/* bugle: the news as a ring-3 program (30.46.0, the Pi).
 *
 * Joshua's Bugle (bugle.jaybulb.com): two dozen newsrooms in one list, the same story from several of them in one row, the five
 * most of them carry first, how left, center and right covered it, and blindspots. All of it comes in one JT_SYS_HTTP_GET from
 * /api/bugle (worker.js), which reads the feeds and does the grouping. The last answer is kept as JT/BUGLE.TXT, so it opens on
 * something and reads with no network, saying how old it is.
 * The reply is strangers' words: bytes are forced printable, every count is capped, a row that is not whole is dropped, and one
 * with no row in it leaves what was there. tools/checks/arm64-bugle-check.py reads, filters, breaks it and takes the network away. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x006CB0FFu : 0x000058B8u)
#define PICK  (dark ? 0x00263B57u : 0x00DCE9FBu)
#define LEFTC  (dark ? 0x004C9AFFu : 0x000064D0u)
#define MIDC   (dark ? 0x008E8E93u : 0x008A8782u)
#define RIGHTC (dark ? 0x00FF6B6Bu : 0x00C62828u)

#define STORIES 60
#define ALSO 6
#define TYPED 40
#define PAD 20
#define TOP 84
#define ROW 44
#define LINE 20
#define AGAIN 600             /* seconds: a list this old is read again by itself */

struct story { const char *from, *head, *text, *afrom[ALSO], *ahead[ALSO]; int top, pubs, l, c, r, na; unsigned when; };
static struct jt_window_info win JT_DATA;
static char body[2][65536] JT_DATA;          /* the one shown and the one coming */
static int cur JT_DATA;
static struct story st[STORIES] JT_DATA;
static int ns JT_DATA, view JT_DATA, sel JT_DATA, top JT_DATA, more JT_DATA, open JT_DATA = -1, scroll JT_DATA;
static short row[STORIES] JT_DATA;           /* the stories the view and the words let through */
static int nr JT_DATA, tlen JT_DATA;
static char typed[TYPED + 1] JT_DATA;
static unsigned made JT_DATA, tried JT_DATA;   /* when the list was made, by its own clock; when we last asked, by ours */
static const char *note JT_DATA;
static const char *const views[] = {"Home", "Blindspots", "Popular left", "Popular right", "Both sides"};
#define VIEWS 5

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64]; int n = put(l, 0, a); if (v < 0) { l[n++] = '-'; v = -v; } n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[204]; int n = 0;
    while (s[n] && n < 200) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static unsigned local(void) { int t = jt_time(0); return t > 1700000000 ? (unsigned)t : 0; }   /* this Pi's wall clock; 0 until the network has told it */
static int zone JT_DATA, zoned JT_DATA;      /* what to add to it for UTC, which the feeds use: read off a fresh answer, whose "at" is UTC */
static unsigned now(void) { unsigned t = local(); return t && zoned ? t + (unsigned)zone : 0; }   /* 0: not known, and ages count from when the list was made */

static int upto(const char *s, int most) { int n = 0; while (s[n]) n++; return n <= most; }   /* what draw() lines up in t[] has to fit there */
/* the next field of a row: up to stop, 0 when the line ends first */
static char *field(char **p, char stop) {
    char *s = *p;
    while (**p && **p != '\n' && **p != stop) (*p)++;
    if (**p != stop) return 0;
    *(*p)++ = 0;
    return s;
}
static int digits(const char *s, unsigned *v) { *v = 0; if (!s || !*s) return 0; for (int n = 0; *s; s++, n++) { if (*s < '0' || *s > '9' || n > 9) return 0; *v = *v * 10 + (unsigned)(*s - '0'); } return 1; }
/* body[w] into st; 0, and nothing touched, when it is not ours or has no whole story in it. */
static int parse(int w, int n) {
    static struct story got[STORIES] JT_DATA; int ng = 0; unsigned at = 0;
    char *b = body[w]; b[n] = 0;
    for (int i = 0; i < n; i++) if (b[i] != '\n' && (b[i] < 0x20 || b[i] > 0x7e)) b[i] = '?';
    const char *h = "have 1\nat "; for (int i = 0; h[i]; i++) if (b[i] != h[i]) return 0;
    char *p = b + 10; if (!digits(field(&p, '\n'), &at)) return 0;
    while (*p) {
        char k = *p, *q = p + 1; int whole = 0;
        if ((k == 't' || k == 's') && *q == ' ' && ng < STORIES) {
            unsigned v[5]; int i = 0; q++;
            for (; i < 5; i++) if (!digits(field(&q, '|'), &v[i])) break;
            if (i == 5) {
                struct story *s = &got[ng]; s->from = field(&q, '|'); s->head = s->from ? field(&q, '|') : 0; s->text = s->head ? field(&q, '\n') : 0;
                whole = s->text != 0;   /* read to its end, so a row left out does not take the next one with it */
                if (s->text && s->from[0] && upto(s->from, 80) && s->head[0]) { s->top = k == 't'; s->pubs = v[0] > 99 ? 99 : (int)v[0]; s->l = v[1] > 99 ? 99 : (int)v[1]; s->c = v[2] > 99 ? 99 : (int)v[2]; s->r = v[3] > 99 ? 99 : (int)v[3]; s->when = v[4]; s->na = 0; ng++; }
            }
        } else if (k == 'a' && *q == ' ' && ng && got[ng - 1].na < ALSO) {
            struct story *s = &got[ng - 1]; q++;
            char *f = field(&q, '|'), *t = f ? field(&q, '\n') : 0;
            if (t) { s->afrom[s->na] = f; s->ahead[s->na++] = t; whole = 1; }
        }
        if (!whole) { while (*q && *q != '\n') q++; if (*q) q++; }
        p = q;
    }
    if (!ng) return 0;
    for (int i = 0; i < ng; i++) st[i] = got[i];
    ns = ng; made = at; cur = w;
    return 1;
}
static int blind(const struct story *s) { return s->pubs > 1 && (s->l > 0) + (s->c > 0) + (s->r > 0) == 1; }
static int has(const char *s) { for (; *s; s++) { int j = 0; while (j < tlen && low(s[j]) == typed[j]) j++; if (j == tlen) return 1; } return 0; }
static void sift(void) {
    nr = 0;
    for (int i = 0; i < ns; i++) {
        const struct story *s = &st[i]; int ok = view == 0 || (view == 1 && blind(s)) || (view == 2 && s->l > 1 && s->l > s->r) || (view == 3 && s->r > 1 && s->r > s->l) || (view == 4 && s->l && s->r);
        if (ok && tlen) { ok = has(s->head) || has(s->from); for (int k = 0; !ok && k < s->na; k++) ok = has(s->ahead[k]) || has(s->afrom[k]); }
        if (ok) row[nr++] = (short)i;
    }
    if (sel >= nr) sel = nr ? nr - 1 : 0;
}
static void fetch(void) {
    int w = !cur, r = jt_http_get("/api/bugle", body[w], sizeof body[w] - 1);
    say("bugle: fetch ", r); tried = local();
    if (r > 0) { static char keep[65536] JT_DATA; for (int i = 0; i < r; i++) keep[i] = body[w][i];
        if (parse(w, r)) {
            if (tried) { int d = (int)(made - tried); zone = (d + (d < 0 ? -450 : 450)) / 900 * 900; zoned = 1; say("bugle: zone ", zone); }   /* to the quarter hour: an answer is at most five minutes old */
            int kept = jt_writefile("BUGLE.TXT", keep, (unsigned)r); say("bugle: saved ", kept); note = kept == r ? 0 : "The card would not keep this, so it is only here until you close it."; open = -1; sel = top = 0; sift(); say("bugle: stories ", ns); return; } }
    note = r == -19 ? (ns ? "No network. This is the last it read." : "No network. Bugle reads the news online.") : ns ? "The news did not come. This is the last it read." : "The news did not come. Press Enter to try again.";
}

static int age(char *t, int n, unsigned when) {   /* "12 min ago", by this Pi's clock, or the list's own when it has none */
    unsigned a = now() ? now() : made, s = a > when ? a - when : 0;
    if (s < 60) return put(t, n, "just now");
    n = num(t, n, (int)(s < 3600 ? s / 60 : s < 86400 ? s / 3600 : s / 86400));
    return put(t, n, s < 3600 ? " min ago" : s < 86400 ? (s < 7200 ? " hour ago" : " hours ago") : s < 172800 ? " day ago" : " days ago");
}
/* s in lines w wide from line at on; those the window has room for are drawn. The line after it. */
static int wrap(const char *s, int face, int w, int at, unsigned c) {
    char t[160]; int n = 0, rows = ((int)win.height - 52 - 36) / LINE;
    for (;;) {
        int k = 0, was = n; while (s[k] && s[k] != ' ') k++;
        if (k) { if (n) t[n++] = ' '; for (int i = 0; i < k && n < 158; i++) t[n++] = s[i]; t[n] = 0; }
        int full = was && jt_text_width(face, t) > w;
        if (full) t[was] = 0;
        if (full || (!s[k] && n)) { if (at >= scroll && at < scroll + rows) fit(t, face, PAD, 52 + (at - scroll) * LINE, w, c); at++; n = 0; if (!full) return at; continue; }
        if (!s[k]) return at;
        s += k; while (*s == ' ') s++;
        if (!*s) { if (n && at >= scroll && at < scroll + rows) fit(t, face, PAD, 52 + (at - scroll) * LINE, w, c); return at + (n > 0); }
    }
}
static void bar(const struct story *s, int x, int y, int w) {   /* left, center and right, as wide as each is many */
    int n = s->l + s->c + s->r; if (!n) return;
    int a = w * s->l / n, b = w * s->c / n;
    rect(x, y, a, 4, LEFTC); rect(x + a, y, b, 4, MIDC); if (s->r) rect(x + a + b, y, w - a - b, 4, RIGHTC);
}
static void under(const struct story *s, char *t) {
    int n = put(t, 0, s->from);
    if (s->pubs > 1) { n = put(t, n, " and "); n = num(t, n, s->pubs - 1); n = put(t, n, s->pubs == 2 ? " other" : " others"); }
    n = put(t, n, "   "); n = age(t, n, s->when);
    if (blind(s)) put(t, n, s->l ? "   only the left has it" : s->r ? "   only the right has it" : "   only the center has it");
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, R = (H - TOP - 36) / ROW; char t[160];
    rect(0, 0, W, H, BG);
    const char *foot;
    if (open >= 0) {
        const struct story *s = &st[open]; int at = 0, w = W - 2 * PAD, rows = (H - 52 - 36) / LINE;
        under(s, t); fit(t, JT_FACE_BODY, PAD, 16, w - 110, LINK); bar(s, W - PAD - 96, 24, 96);
        at = wrap(s->head, JT_FACE_BOLD, w, 0, INK) + 1;
        at = wrap(s->text[0] ? s->text : "The newsroom sent only the headline.", JT_FACE_BODY, w, at, s->text[0] ? INK : HINT);
        if (s->l + s->c + s->r) {
            int n = put(t, 0, "Left "); n = num(t, n, s->l); n = put(t, n, "   Center "); n = num(t, n, s->c); n = put(t, n, "   Right "); num(t, n, s->r);
            at = wrap(t, JT_FACE_BODY, w, at + 1, HINT);
        }
        for (int i = 0; i < s->na; i++) { at = wrap(s->afrom[i], JT_FACE_BODY, w, at + 1, LINK); at = wrap(s->ahead[i], JT_FACE_BODY, w, at, INK); }
        more = at > scroll + rows;
        foot = more || scroll ? "up/down scrolls   left/right story   esc back" : "left/right story   esc back";
    } else {
        rect(PAD, 12, W - 2 * PAD, 30, RULE); rect(PAD + 1, 13, W - 2 * PAD - 2, 28, FIELD);
        int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed);
        if (tlen) rect(x + 1, 18, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, HINT, "type to find a story or a newsroom");
        x = PAD;
        for (int i = 0; i < VIEWS; i++) { int f = i == view ? JT_FACE_BOLD : JT_FACE_BODY; if (x + jt_text_width(f, views[i]) > W - PAD) break; x = jt_text_draw(&win, f, x, 54, i == view ? LINK : HINT, views[i]) + 18; }
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!nr) fit(note && !ns ? note : ns ? "No story here right now." : "Reading the news...", JT_FACE_BODY, PAD, TOP, W - 2 * PAD, HINT);
        for (int i = 0; i < R && top + i < nr; i++) {
            const struct story *s = &st[row[top + i]]; int y = TOP + i * ROW;
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            fit(s->head, JT_FACE_BOLD, PAD, y + 2, W - 2 * PAD, INK);
            under(s, t); fit(t, JT_FACE_BODY, PAD, y + 21, W - 2 * PAD - 80, HINT);
            if (s->pubs > 1) bar(s, W - PAD - 64, y + 30, 64);
        }
        foot = "up/down   enter reads   tab next list";
    }
    int n = 0; t[0] = 0;
    if (made && now() && open < 0) { n = put(t, 0, "read "); age(t, n, made); }
    int tw = t[0] ? jt_text_width(JT_FACE_BODY, t) : 0;
    if (tw) jt_text_draw(&win, JT_FACE_BODY, W - PAD - tw, H - 28, HINT, t);
    fit(note && ns ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD - tw - 12, note && ns ? INK : HINT);
}
static void show(int i) {
    open = row[i]; sel = i; scroll = 0;
    char l[240]; int n = put(l, 0, "bugle: reads "); const char *h = st[open].head; for (int k = 0; h[k] && k < 200; k++) l[n++] = h[k];
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
static int click(int x, int y) {
    if (open >= 0) return 0;
    if (y >= 48 && y < TOP - 8) { int at = PAD; for (int i = 0; i < VIEWS; i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= at - 9 && x < at + w + 9 && at + w <= (int)win.width - PAD) { view = i; sel = top = 0; sift(); return 1; } at += w + 18; } return 0; }
    int i = (y - TOP) / ROW;
    if (y < TOP || i >= ((int)win.height - TOP - 36) / ROW || top + i >= nr) return 0;
    show(top + i); return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "bugle: no window\n", 17); jt_exit(1); }
    int n = jt_readfile("BUGLE.TXT", body[0], sizeof body[0] - 1), want = 1;
    if (n > 0 && parse(0, n)) { sift(); say("bugle: kept ", ns); }
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (open < 0 && !tlen && !sel && tried && local() - tried > AGAIN) { want = 1; continue; }   /* never under his hand: only at the top of the list */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a;
        if (open >= 0) {
            if (k == JT_KEY_ESC || k == '\b' || k == 127) open = -1;
            else if (k == JT_KEY_DOWN) { if (more) scroll++; }
            else if (k == JT_KEY_UP) { if (scroll) scroll--; }
            else if (k == JT_KEY_RIGHT && sel + 1 < nr) show(sel + 1);
            else if (k == JT_KEY_LEFT && sel) show(sel - 1);
            else continue;
        }
        else if (k == JT_KEY_ESC) { if (!tlen) break; typed[tlen = 0] = 0; sel = top = 0; sift(); }
        else if (k == '\n' || k == JT_KEY_ENTER) { if (nr) show(sel); else if (!ns) { want = 1; note = 0; } }
        else if (k == JT_KEY_DOWN) { if (sel + 1 < nr) sel++; }
        else if (k == JT_KEY_UP) { if (sel) sel--; }
        else if (k == '\t') { view = (view + 1) % VIEWS; sel = top = 0; sift(); say("bugle: list ", nr); }
        else if (k == '\b' || k == 127) { if (!tlen) continue; typed[--tlen] = 0; sel = top = 0; sift(); }
        else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; sel = top = 0; sift(); say("bugle: list ", nr); }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "bugle: closed\n", 14);
    jt_exit(0);
}
