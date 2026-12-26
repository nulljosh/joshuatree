/* costanza: Co-Stanza's poems as a ring-3 program (30.48.0, the Pi).
 *
 * Joshua's poetry network (costanza.jaybulb.com): the newest poems, one column, a poem read with its own lines and stanzas, words
 * that find a poem or a poet, poems saved to read again and poems hidden for good. JT_SYS_HTTP_GET from /api/costanza (worker.js)
 * brings all of them at once, and JT/COSTANZA.TXT keeps the last answer for no network. A saved poem is kept whole in JT/POEMS.TXT,
 * so it stays after it leaves the list; the hidden ones are eight letters each in JT/POEMHIDE.TXT. Writing one needs signing in.
 * The poems are strangers' words: bytes are forced printable, every count is capped, a row that is not whole is dropped, and a reply
 * with no poem in it leaves what was there. tools/checks/arm64-costanza-check.py reads, saves, hides and breaks it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x006FABFFu : 0x001F5DB4u)
#define PICK  (dark ? 0x00263B57u : 0x00DCE9FBu)

#define POEMS 50
#define HIDES 200
#define ID 8
#define TYPED 40
#define PAD 20
#define EDGE 48               /* the poem's own margin */
#define TOP 84
#define ROW 44
#define LINE 21
#define AGAIN 600             /* seconds: a list this old is read again by itself */
#define BIG 65536

struct poem { const char *id, *date, *pen, *title, *body; };
struct list { struct poem p[POEMS]; int n; };
static struct jt_window_info win JT_DATA;
static char feed_b[2][BIG] JT_DATA, saved_b[BIG] JT_DATA, out[BIG] JT_DATA;   /* the feed shown and the one coming, the saved, what goes to the card */
static struct list feed JT_DATA, saved JT_DATA;
static char hides[HIDES * (ID + 1) + 1] JT_DATA;
static int nh JT_DATA, cur JT_DATA, view JT_DATA, sel JT_DATA, top JT_DATA, open JT_DATA, sure JT_DATA, scroll JT_DATA, more JT_DATA, nr JT_DATA, tlen JT_DATA;
static short row[POEMS] JT_DATA;
static char typed[TYPED + 1] JT_DATA;
static unsigned tried JT_DATA;
static const char *note JT_DATA;
static const char *const views[] = {"Poems", "Saved"};

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64], t[12]; int n = put(l, 0, a), k = 0; if (v < 0) { l[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) l[n++] = t[--k]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void tell(const char *a, const char *b) { char l[120]; int n = put(l, 0, a); for (int i = 0; b[i] && i < 60; i++) l[n++] = b[i]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && s[n] != '\n' && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static unsigned local(void) { int t = jt_time(0); return t > 1700000000 ? (unsigned)t : 0; }
static int same(const char *a, const char *b) { for (int i = 0; i < ID; i++) if (a[i] != b[i]) return 0; return 1; }
static int is_id(const char *s) { int n = 0; for (; s[n]; n++) if (!((s[n] >= '0' && s[n] <= '9') || (s[n] >= 'a' && s[n] <= 'f'))) return 0; return n == ID; }

static int upto(const char *s, int most) { int n = 0; while (s[n]) n++; return n <= most; }   /* what draw() lines up in t[] has to fit there */
/* the next field of a row: up to stop, 0 when the line ends first */
static char *field(char **p, char stop) {
    char *s = *p;
    while (**p && **p != '\n' && **p != stop) (*p)++;
    if (**p != stop) return 0;
    *(*p)++ = 0;
    return s;
}
/* "have 1", then "n id|date|poet|title" and an "l " row for each of its lines, n bytes of b, into l; 0, and l as it was, with no whole
   poem in it. The lines are closed up where they lie, so a poem's body is one string with its own line ends. */
static int parse(char *b, int n, struct list *l) {
    static struct list g JT_DATA; g.n = 0; b[n] = 0;
    for (int i = 0; i < n; i++) if (b[i] != '\n' && (b[i] < 0x20 || b[i] > 0x7e)) b[i] = '?';
    const char *h = "have 1\n"; for (int i = 0; h[i]; i++) if (b[i] != h[i]) return 0;
    char *p = b + 7;
    while (*p) {
        char *q = p; struct poem *m = &g.p[g.n]; int read = 0;   /* read: up to the end of a line, and past it */
        if (p[0] == 'n' && p[1] == ' ' && g.n < POEMS) {
            q += 2; m->id = field(&q, '|'); m->date = m->id ? field(&q, '|') : 0; m->pen = m->date ? field(&q, '|') : 0; m->title = m->pen ? field(&q, '\n') : 0; read = m->title != 0;
            if (m->title && is_id(m->id) && m->pen[0] && upto(m->pen, 100) && upto(m->date, 20) && m->title[0] && q[0] == 'l' && q[1] == ' ') {
                char *o = q; m->body = o; g.n++;
                while (q[0] == 'l' && q[1] == ' ') { q += 2; while (*q && *q != '\n') *o++ = *q++; if (!*q) break; *o++ = *q++; }
                if (o > m->body && o[-1] == '\n') o--;
                *o = 0;
            }
        }
        if (!read) { while (*q && *q != '\n') q++; if (*q) q++; }   /* from where it broke off: field() has put ends in what is behind */
        p = q;
    }
    if (!g.n) return 0;
    *l = g;
    return 1;
}
static int hidden(const char *id) { for (int i = 0; i < nh; i++) if (same(hides + i * (ID + 1), id)) return 1; return 0; }
static int is_saved(const char *id) { for (int i = 0; i < saved.n; i++) if (same(saved.p[i].id, id)) return 1; return 0; }
static struct list *shown(void) { return view ? &saved : &feed; }
static const struct poem *at(int i) { return &shown()->p[row[i]]; }
static int has(const char *s) { for (; *s; s++) { int j = 0; while (j < tlen && low(s[j]) == typed[j]) j++; if (j == tlen) return 1; } return 0; }
static void sift(void) {
    const struct list *l = shown(); nr = 0;
    for (int i = 0; i < l->n; i++) if ((view || !hidden(l->p[i].id)) && (!tlen || has(l->p[i].title) || has(l->p[i].pen) || has(l->p[i].body))) row[nr++] = (short)i;
    if (sel >= nr) sel = nr ? nr - 1 : 0;
}
/* The saved poems again without `drop`, or with `add` first, to the card and then to the list. What is on the card is what is shown. */
static void keep(const struct poem *add, const char *drop) {
    int n = put(out, 0, "have 1\n"), many = 0;
    for (int i = add ? -1 : 0; i < saved.n; i++) {
        const struct poem *m = i < 0 ? add : &saved.p[i]; int len = 0; if (drop && same(m->id, drop)) continue;
        for (const char *s = m->body; *s; s++) len += *s == '\n' ? 3 : 1;
        const char *f[] = {m->id, m->date, m->pen, m->title}; for (int k = 0; k < 4; k++) for (const char *s = f[k]; *s; s++) len++;
        if (++many > POEMS || n + len + 16 > BIG) { note = "There is no more room for saved poems. Take one out first."; return; }
        n = put(out, n, "n "); for (int k = 0; k < 4; k++) n = put(out, put(out, n, f[k]), k < 3 ? "|" : "\nl ");
        for (const char *s = m->body; *s; s++) { out[n++] = *s; if (*s == '\n') { out[n++] = 'l'; out[n++] = ' '; } }
        out[n++] = '\n';
    }
    int r = jt_writefile("POEMS.TXT", out, (unsigned)n); say("costanza: saves ", many);
    if (r != n) { note = "The card would not keep it."; return; }
    for (int i = 0; i < n; i++) saved_b[i] = out[i];
    if (!parse(saved_b, n, &saved)) saved.n = 0;
    note = add ? "Saved. Tab in the list shows the saved ones." : "Not saved any more.";
}
static void hide(const char *id) {
    if (nh == HIDES) { for (int i = 0; i < (HIDES - 1) * (ID + 1); i++) hides[i] = hides[i + ID + 1]; nh--; }   /* the oldest makes room */
    char *d = hides + nh++ * (ID + 1); for (int i = 0; i < ID; i++) d[i] = id[i]; d[ID] = '\n';
    if (jt_writefile("POEMHIDE.TXT", hides, (unsigned)(nh * (ID + 1))) < 0) note = "The card would not keep that, so it is hidden until you close this.";
    say("costanza: hides ", nh);
}
static void fetch(void) {
    char *b = feed_b[!cur]; int r = jt_http_get("/api/costanza", b, BIG - 1);
    say("costanza: fetch ", r); tried = local();
    if (r > 0) { for (int i = 0; i < r; i++) out[i] = b[i];
        if (parse(b, r, &feed)) {
            cur = !cur; int k = jt_writefile("COSTANZA.TXT", out, (unsigned)r); note = k == r ? 0 : "The card would not keep these, so they are only here until you close it.";
            sel = top = open = 0; sift(); say("costanza: poems ", feed.n); return; } }
    note = r == -19 ? (feed.n ? "No network. These are the last it read." : "No network. Co-Stanza reads the poems online.") : feed.n ? "The poems did not come. These are the last it read." : "The poems did not come. Press Enter to try again.";
}

static int page(void) { return ((int)win.height - 66 - 36) / LINE; }
/* one line of a poem, n long, from screen line `at`: too long goes on under itself a little in, as poems are set. The line after it. */
static int flow(const char *s, int n, int on) {
    int i = 0, k = 0, W = (int)win.width - 2 * EDGE; char t[164];
    while (i < n && s[i] == ' ') i++;
    if (i == n) return on + 1;
    int x0 = (i > 20 ? 20 : i) * 6, x = x0;
    for (;;) {
        int e = i, was = k; while (e < n && s[e] != ' ' && e - i < 60) e++;   /* ponytail: a word over 60 letters is broken there */
        int full = was && was + e - i + 1 > 160;
        if (!full) { if (k) t[k++] = ' '; for (int j = i; j < e; j++) t[k++] = s[j]; t[k] = 0; full = was && jt_text_width(JT_FACE_BODY, t) > W - x; }
        if (!full) { i = e; while (i < n && s[i] == ' ') i++; }
        if (full || i >= n) {
            if (full) t[was] = 0;
            if (on >= scroll && on < scroll + page()) fit(t, JT_FACE_BODY, EDGE + x, 66 + (on - scroll) * LINE, W - x, INK);
            on++; k = 0; x = x0 + 18;
            if (!full) return on;
        }
    }
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, R = (H - TOP - 36) / ROW; char t[164]; const char *foot;
    rect(0, 0, W, H, BG);
    if (open) {
        const struct poem *m = at(sel); int on = 0, n;
        fit(m->title, JT_FACE_BOLD, EDGE, 14, W - 2 * EDGE, INK);
        n = put(t, 0, m->pen); n = put(t, put(t, n, "   "), m->date); if (is_saved(m->id)) put(t, n, "   saved");
        fit(t, JT_FACE_BODY, EDGE, 34, W - 2 * EDGE, LINK);
        for (const char *s = m->body; ; ) { n = 0; while (s[n] && s[n] != '\n') n++; on = flow(s, n, on); if (!s[n]) break; s += n + 1; }
        more = on > scroll + page();
        foot = sure ? "Hide this poem for good? Enter hides it, Esc keeps it." : is_saved(m->id) ? "left/right poem   s unsaves   p more by this poet   h hides   esc back" : "left/right poem   s saves   p more by this poet   h hides   esc back";
        if (more) { rect(W - PAD - 2, 66, 3, page() * LINE, RULE); rect(W - PAD - 2, 66 + page() * LINE * scroll / on, 3, page() * LINE * page() / on + 1, LINK); }
    } else {
        rect(PAD, 12, W - 2 * PAD, 30, RULE); rect(PAD + 1, 13, W - 2 * PAD - 2, 28, FIELD);
        int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed);
        if (tlen) rect(x + 1, 18, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, HINT, "type to find a poem or a poet");
        x = PAD;
        for (int i = 0; i < 2; i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 54, i == view ? LINK : HINT, views[i]) + 18;
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!nr) fit(tlen ? "No poem has that." : view ? "Nothing saved. Press s while you read one." : note ? note : feed.n ? "Every poem here is hidden." : "Reading the poems...", JT_FACE_BODY, PAD, TOP, W - 2 * PAD, HINT);
        for (int i = 0; i < R && top + i < nr; i++) {
            const struct poem *m = at(top + i); int y = TOP + i * ROW;
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            int w = jt_text_width(JT_FACE_BODY, m->date); jt_text_draw(&win, JT_FACE_BODY, W - PAD - w, y + 2, HINT, m->date);
            fit(m->title, JT_FACE_BOLD, PAD, y + 2, W - 2 * PAD - w - 12, INK);
            x = fit(m->pen, JT_FACE_BODY, PAD, y + 21, 160, LINK) + 12; fit(m->body, JT_FACE_BODY, x, y + 21, W - PAD - x, HINT);
        }
        foot = "up/down   enter reads   tab saved";
    }
    fit(note && !sure && (open || nr) ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, (note && (open || nr)) || sure ? INK : HINT);
}
static void show(int i) { sel = i; open = 1; scroll = 0; tell("costanza: reads ", at(i)->title); }
static void look(int v) { view = v; sel = top = 0; sift(); say("costanza: list ", nr); }
static int click(int x, int y) {
    if (open) return 0;
    if (y >= 48 && y < TOP - 8) { int px = PAD; for (int i = 0; i < 2; i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= px - 9 && x < px + w + 9) { look(i); return 1; } px += w + 18; } return 0; }
    int i = (y - TOP) / ROW;
    if (y < TOP || i >= ((int)win.height - TOP - 36) / ROW || top + i >= nr) return 0;
    show(top + i); return 1;
}
static int read_key(int k) {   /* a key while a poem is open; 0 when it did nothing */
    const struct poem *m = at(sel);
    if (sure) { sure = 0; if (k == '\n' || k == JT_KEY_ENTER) { hide(m->id); open = 0; sift(); } return 1; }
    if (k == JT_KEY_ESC || k == '\b' || k == 127) open = 0;
    else if (k == JT_KEY_DOWN) { if (more) scroll++; }
    else if (k == JT_KEY_UP) { if (scroll) scroll--; }
    else if (k == ' ') { if (more) scroll += page() - 1; }
    else if (k == JT_KEY_RIGHT && sel + 1 < nr) show(sel + 1);
    else if (k == JT_KEY_LEFT && sel) show(sel - 1);
    else if (k == 's') {
        char id[ID + 1]; for (int i = 0; i <= ID; i++) id[i] = m->id[i];
        if (is_saved(id)) keep(0, id); else keep(m, 0);
        sift(); if (view && (!nr || !same(at(sel)->id, id))) open = 0;   /* it left the list he is reading from */
    }
    else if (k == 'h' && !view) sure = 1;
    else if (k == 'p') { tlen = 0; for (const char *s = m->pen; *s && tlen < TYPED; s++) typed[tlen++] = (char)low(*s); typed[tlen] = 0; open = 0; look(view); }
    else return 0;
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "costanza: no window\n", 20); jt_exit(1); }
    int n = jt_readfile("POEMHIDE.TXT", hides, sizeof hides - 1), want = 1;
    for (int i = 0; i + ID < n && nh < HIDES && hides[i + ID] == '\n'; i += ID + 1) nh++;
    n = jt_readfile("POEMS.TXT", saved_b, BIG - 1); if (n > 0 && parse(saved_b, n, &saved)) say("costanza: has saved ", saved.n);
    n = jt_readfile("COSTANZA.TXT", feed_b[0], BIG - 1); if (n > 0 && parse(feed_b[0], n, &feed)) { sift(); say("costanza: kept ", feed.n); }
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (!open && !view && !tlen && !sel && tried && local() - tried > AGAIN) { want = 1; continue; }   /* never under his hand: only at the top of the list */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a; if (nr || view) note = 0;
        if (open) { if (!read_key(k)) continue; }
        else if (k == JT_KEY_ESC) { if (!tlen) break; typed[tlen = 0] = 0; look(view); }
        else if (k == '\n' || k == JT_KEY_ENTER) { if (nr) show(sel); else if (!feed.n && !view) { want = 1; note = 0; } }
        else if (k == JT_KEY_DOWN) { if (sel + 1 < nr) sel++; }
        else if (k == JT_KEY_UP) { if (sel) sel--; }
        else if (k == '\t') look(!view);
        else if (k == '\b' || k == 127) { if (!tlen) continue; typed[--tlen] = 0; look(view); }
        else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; look(view); }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "costanza: closed\n", 17);
    jt_exit(0);
}
