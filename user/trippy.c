/* trippy: Trippy as a ring-3 program (30.57.0, the Pi): what is open on your GitHub, to read.
 *
 * Joshua's Trippy (github.com/nulljosh/trippy) fixes open issues from a Mac; the Pi shows them: the newest open issues and pull requests
 * of one GitHub name, what each says, and how many there are. JT_SYS_HTTP_GET "/gh/all|pr|issue/NAME" is answered by the kernel
 * (arch/arm64/feeds.c) with one GitHub search on the Pi's own connection, no token, public repos only. The name is kept in JT/TRIPPY.TXT
 * ("trippy 1\nNAME\n"). What strangers wrote is read as data (libjt/json.h) and drawn as plain letters.
 * tools/checks/arm64-trippy-check.py drives it against its own server. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/json.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)
#define PICK  (dark ? 0x00263A52u : 0x00DDEBF8u)

#define COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define BIG 65536
#define PAD 20
#define TOP 46
#define ROW 42
#define LINE 21
#define MOST 12
#define NAME 39   /* GitHub's own limit */

static const char *const kinds[] = {"Open", "Pull requests", "Issues"};
static const char *const paths[] = {"/gh/all/", "/gh/pr/", "/gh/issue/"};
static struct jt_window_info win JT_DATA;
static char body[BIG] JT_DATA, who[NAME + 1] JT_DATA, typed[NAME + 1] JT_DATA, a[TEXT] JT_DATA, line[TEXT + 160] JT_DATA;
static const char *item[MOST] JT_DATA, *note JT_DATA;
static int kind JT_DATA, sel JT_DATA, reading JT_DATA, typing JT_DATA, tlen JT_DATA, want JT_DATA, scroll JT_DATA, lines JT_DATA, count JT_DATA, total JT_DATA, first_row JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, int v) { char l[64]; int n = num(l, put(l, 0, s), v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'; }

static void load(void) {
    char f[64]; int n = jt_readfile("TRIPPY.TXT", f, sizeof f - 1), k = 0; put(who, 0, "nulljosh");
    if (n < 10 || n >= (int)sizeof f - 1) return;
    f[n] = 0;
    for (const char *h = "trippy 1\n"; h[k]; k++) if (f[k] != h[k]) return;
    int e = k; while (letter(f[e])) e++;
    if (e > k && e - k <= NAME && f[e] == '\n') { f[e] = 0; put(who, 0, f + k); }
}
static void store(void) {
    char f[64]; int n = put(f, put(f, put(f, 0, "trippy 1\n"), who), "\n");
    if (jt_writefile("TRIPPY.TXT", f, (unsigned)n) != n) note = "The card would not keep that name.";
}

static void fetch(void) {
    char path[64]; put(path, put(path, 0, paths[kind]), who);
    int r = jt_http_get(path, body, BIG - 1);
    count = total = sel = reading = scroll = first_row = 0; note = 0;
    if (r <= 0) {
        note = r == -19 ? "No network. Trippy reads GitHub online." : r == -403 || r == -429 ? "GitHub wants a short wait. Press R in a minute." : r == -422 ? "GitHub knows nobody by that name. Press U to change it." : "GitHub did not answer. Press R to try again.";
        say("trippy: fetch ", r); return;
    }
    body[r] = 0;
    const char *root = gap(body), *t = text(member(root, "total_count"), a);
    while (*t >= '0' && *t <= '9' && total < 100000000) total = total * 10 + *t++ - '0';
    const char *p = member(root, "items");
    if (p && *p == '[') for (p = gap(p + 1); *p == '{' && count < MOST; p = gap(p)) {   /* one cut short by its own long body still has its title */
        const char *e = past(p);
        if (!e && !member(p, "title")) break;
        item[count++] = p;
        if (!e) break;
        p = e;
    }
    if (!count) note = total ? "GitHub's answer did not come through. Press R." : "Nothing is open.";
    say("trippy: items ", count);
}

/* "repo #12  pull request  2026-12-26" */
static void about(const char *it, char *o) {
    const char *u = text(member(it, "repository_url"), a), *r = u;
    while (*u) if (*u++ == '/') r = u;
    int n = put(o, 0, r); if (n > 60) n = 60;
    n = put(o, n, " #"); text(member(it, "number"), a); a[12] = 0; n = put(o, n, a);
    n = put(o, n, member(it, "pull_request") ? "  pull request  " : "  issue  ");
    text(member(it, "updated_at"), a); a[10] = 0; put(o, n, a);
}
static int page(void) { int n = ((int)win.height - TOP - 32) / LINE; return n > 1 ? n : 1; }
static int rows(void) { int n = ((int)win.height - TOP - 32) / ROW; return n > 1 ? n : 1; }
static void para(const char *s, int face, unsigned c) {   /* wrapped from line `lines` of the page, drawn where the scroll shows it */
    char t[164];
    for (int i = 0; wrap_line(s, &i, face, (int)win.width - 2 * PAD, t); lines++)
        if (lines >= scroll && lines < scroll + page()) jt_text_draw(&win, face, PAD, TOP + (lines - scroll) * LINE, c, t);
}
static void cut(int face, int y, unsigned c, const char *s) {   /* one line, ended with ... where the window ends */
    char t[164]; int k = 0, w = (int)win.width - 2 * PAD - 8;
    while (s[k] && k < 160) { t[k] = s[k]; k++; } t[k] = 0;
    if (s[k] || jt_text_width(face, t) > w) { do { put(t, --k, "..."); } while (k > 0 && jt_text_width(face, t) > w); }
    jt_text_draw(&win, face, PAD, y, c, t);
}
static void detail(void) {
    const char *it = item[sel]; lines = 0;
    about(it, line); para(line, JT_FACE_BODY, HINT);
    para(text(member(it, "title"), a), JT_FACE_BOLD, INK);
    int n = put(line, 0, "by "); text(member(member(it, "user"), "login"), a); a[NAME] = 0; put(line, n, a); para(line, JT_FACE_BODY, HINT);
    n = 0; line[0] = 0;
    for (const char *p = first(member(it, "labels")); p && n < 300; p = next(p)) { text(member(p, "name"), a); a[60] = 0; if (n) n = put(line, n, ", "); n = put(line, n, a); }
    if (n) para(line, JT_FACE_BODY, LINK);
    lines++;
    para(text(member(it, "body"), a), JT_FACE_BODY, INK);
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD;
    rect(0, 0, W, H, BG);
    for (int i = 0; i < COUNT(kinds); i++) x = jt_text_draw(&win, i == kind ? JT_FACE_BOLD : JT_FACE_BODY, x, 14, i == kind ? LINK : HINT, kinds[i]) + 14;
    put(line, put(line, 0, who), "  (u)");
    if (x + jt_text_width(JT_FACE_BODY, line) < W - PAD) jt_text_draw(&win, JT_FACE_BODY, W - PAD - jt_text_width(JT_FACE_BODY, line), 14, HINT, line);
    char foot[120] = ""; 
    if (typing) {
        put(line, put(line, put(line, 0, "GitHub name: "), typed), "_");
        jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, line);
        put(foot, 0, "enter shows theirs   esc back");
    } else if (reading) {
        detail(); put(foot, 0, "up/down scrolls   esc back");
    } else if (count) {
        if (sel < first_row) first_row = sel;
        if (sel >= first_row + rows()) first_row = sel - rows() + 1;
        for (int i = first_row; i < count && i < first_row + rows(); i++) {
            int y = TOP + (i - first_row) * ROW;
            if (i == sel) rect(PAD - 6, y - 4, W - 2 * PAD + 12, ROW - 2, PICK);
            cut(JT_FACE_BOLD, y, INK, text(member(item[i], "title"), a));
            about(item[i], line); cut(JT_FACE_BODY, y + 19, HINT, line);
        }
        int n = num(foot, 0, total); put(foot, n, " in all   enter reads   tab next kind   r reads again");
    }
    if (note) jt_text_draw(&win, JT_FACE_BODY, PAD, count ? H - 26 : TOP, INK, note);
    else if (foot[0]) jt_text_draw(&win, JT_FACE_BODY, PAD, H - 26, HINT, foot);
    else jt_text_draw(&win, JT_FACE_BODY, PAD, TOP, HINT, "Asking GitHub...");
}
static void again(void) { want = 1; count = total = sel = reading = 0; note = 0; }
static void look(int k) { kind = k; again(); say("trippy: kind ", k); }
static void open_one(int i) { sel = i; reading = 1; scroll = 0; say("trippy: opens ", i); }
static void down(int by) { scroll += by; if (scroll > lines - page()) scroll = lines - page(); if (scroll < 0) scroll = 0; }
static int key(int k) {   /* 0 when it did nothing */
    int enter = k == '\n' || k == JT_KEY_ENTER;
    if (typing) {
        if (k == JT_KEY_ESC) typing = 0;
        else if (enter) { if (tlen) { typing = 0; put(who, 0, typed); again(); store(); say("trippy: name ", tlen); } }
        else if (k == '\b' || k == 127) { if (tlen) typed[--tlen] = 0; }
        else if (letter(k) && tlen < NAME) { typed[tlen++] = (char)k; typed[tlen] = 0; }
        else return 0;
    } else if (reading) {
        if (k == JT_KEY_ESC) reading = 0;
        else if (k == JT_KEY_DOWN) down(1);
        else if (k == JT_KEY_UP) down(-1);
        else if (k == ' ') down(page() - 1);
        else return 0;
    } else {
        if (k == JT_KEY_DOWN) { if (sel + 1 < count) sel++; }
        else if (k == JT_KEY_UP) { if (sel) sel--; }
        else if (enter) { if (!count) return 0; open_one(sel); }
        else if (k == '\t' || k == JT_KEY_RIGHT) look((kind + 1) % COUNT(kinds));
        else if (k == JT_KEY_LEFT) look((kind + COUNT(kinds) - 1) % COUNT(kinds));
        else if (k == 'r') again();
        else if (k == 'u') { typing = 1; note = 0; typed[tlen = 0] = 0; }
        else return 0;
    }
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "trippy: no window\n", 18); jt_exit(1); }
    load(); want = 1; draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want && !typing) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            int x = PAD;
            if (ev.b < TOP - 8) { for (int i = 0; i < COUNT(kinds); i++) { int w = jt_text_width(i == kind ? JT_FACE_BOLD : JT_FACE_BODY, kinds[i]); if (ev.a >= x - 7 && ev.a < x + w + 7) { typing = 0; look(i); break; } x += w + 14; } }
            else if (reading) down(ev.b > (int)win.height / 2 ? page() - 1 : 1 - page());
            else if (!typing) { int i = first_row + (ev.b - TOP + 4) / ROW; if (i >= first_row && i < count && i < first_row + rows()) open_one(i); }
            draw(); flags = JT_POLL_PRESENT; continue;
        }
        if (ev.kind != JT_EV_KEY) continue;
        if (ev.a == JT_KEY_ESC && !typing && !reading) break;
        if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "trippy: closed\n", 15);
    jt_exit(0);
}
