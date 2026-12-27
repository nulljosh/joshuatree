/* temida: Temida as a ring-3 program (30.56.0, the Pi): your own case file, to read.
 *
 * Joshua's litigation file (temida.jaybulb.com): the facts, the timeline, what to do, the grounds, the people and the journal. Read only.
 * JT_SYS_HTTP_GET "/me/temida" is answered by the kernel with the signed-in person's own case (arch/arm64/jaybulb.h): this program never
 * sees the sign-in, and no other program may ask. Case content stays in memory: nothing is written to the card and nothing is said on the
 * serial line but counts. The server's words are read as data: a small JSON walk that stops at the first thing that is not whole, and
 * every letter is brought to plain ASCII. tools/checks/arm64-temida-check.py drives it with a made-up case. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/json.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)

#define COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define BIG 65536
#define PAD 20
#define TOP 46
#define LINE 21

static const char *const views[] = {"Facts", "Timeline", "To do", "Grounds", "People", "Journal"};
static struct jt_window_info win JT_DATA;
static char body[BIG] JT_DATA;
static int view JT_DATA, scroll JT_DATA, lines JT_DATA, want JT_DATA, cut JT_DATA;
static const char *brief JT_DATA, *note JT_DATA;   /* the case's own object inside body, or 0 */

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64], t[12]; int n = put(l, 0, a), k = 0; if (v < 0) { l[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) l[n++] = t[--k]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }

/* ---- the fetch ---------------------------------------------------------------- */
static void fetch(void) {
    int r = jt_http_get("/me/temida", body, BIG - 1); brief = 0; cut = 0; scroll = 0;
    say("temida: fetch ", r > 0 ? 1 : r);
    if (r <= 0) {
        note = r == -13 ? "Sign in to jaybulb.com first: Settings, Users. Then press Enter." : r == -19 ? "No network. Your case is read online, never kept on the card." : "Your case did not come. Press Enter to try again.";
        return;
    }
    body[r] = 0;
    const char *row = first(gap(body));   /* [ {"value": {...}} ] */
    if (!row) { const char *p = gap(body); row = *p == '[' && p[1] == '{' ? p + 1 : 0; cut = row != 0; }   /* a reply too long to be whole still opens */
    brief = member(row, "value");
    if (brief && *brief != '{') brief = 0;
    note = brief ? cut ? "Only part of your case came through." : 0 : "No case on this account yet. Start one on temida.jaybulb.com.";
    say("temida: case ", brief != 0);
}

/* ---- the screen --------------------------------------------------------------- */
static int page(void) { int n = ((int)win.height - TOP - 32) / LINE; return n > 1 ? n : 1; }
static void para(const char *s, int face, unsigned c) {   /* wrapped from line `lines` of the page, drawn where the scroll shows it */
    char t[164];
    for (int i = 0; wrap_line(s, &i, face, (int)win.width - 2 * PAD, t); lines++)
        if (lines >= scroll && lines < scroll + page()) jt_text_draw(&win, face, PAD, TOP + (lines - scroll) * LINE, c, t);
}
/* every item of one list: a headline of up to two of its fields, then the others, each on its own lines */
static int list(const char *key, const char *a, const char *b, const char *c, const char *d) {
    static char h[2 * TEXT + 8] JT_DATA, t[TEXT] JT_DATA; int n = 0;
    for (const char *p = first(member(brief, key)); p; p = next(p), n++) {
        int k = put(h, 0, text(member(p, a), t));
        if (b[0] && text(member(p, b), t)[0]) { if (k) k = put(h, k, "  "); put(h, k, t); }
        para(h, JT_FACE_BOLD, INK);
        if (c[0]) para(text(member(p, c), t), JT_FACE_BODY, INK);
        if (d[0]) para(text(member(p, d), t), JT_FACE_BODY, HINT);
        lines++;
    }
    return n;
}
static void todo(void) {
    static char h[TEXT + 16] JT_DATA, t[TEXT] JT_DATA;
    for (const char *p = first(member(brief, "CHECKLIST")); p; p = next(p)) {
        const char *d = member(p, "done"); int k = put(h, 0, d && *d == 't' ? "[x] " : "[ ] "); put(h, k, text(member(p, "label"), t));
        para(h, JT_FACE_BODY, d && *d == 't' ? HINT : INK);
    }
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD;
    rect(0, 0, W, H, BG);
    for (int i = 0; i < COUNT(views); i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 14, i == view ? LINK : HINT, views[i]) + 14;
    lines = 0;
    if (brief) {
        static char t[TEXT] JT_DATA;
        if (view == 0) { list("FACTS", "key", "", "value", ""); list("SCENARIOS", "name", "amt", "desc", ""); }
        else if (view == 1) list("TIMELINE", "when", "title", "desc", "");
        else if (view == 2) todo();
        else if (view == 3) list("GROUNDS", "title", "val", "desc", "cite");
        else if (view == 4) { list("WITNESSES", "name", "role", "statement", "date"); list("LAWYERS", "name", "", "sub", ""); }
        else { list("JOURNAL_SEED", "date", "", "text", ""); if (text(member(brief, "CALL_SCRIPT"), t)[0]) { para("Call script", JT_FACE_BOLD, INK); para(t, JT_FACE_BODY, INK); } }
        if (!lines) para("Nothing here yet.", JT_FACE_BODY, HINT);
    }
    const char *foot = note ? note : !brief ? "Reading your case..." : "up/down scrolls   tab next page   r reads it again";
    char f[164]; int n = 0; while (foot[n] && n < 160) { f[n] = foot[n]; n++; } f[n] = 0;
    jt_text_draw(&win, JT_FACE_BODY, PAD, brief ? H - 26 : TOP, note ? INK : HINT, f);
}
static void look(int v) { view = v; scroll = 0; say("temida: page ", v); }
static void down(int by) { scroll += by; if (scroll > lines - page()) scroll = lines - page(); if (scroll < 0) scroll = 0; }

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "temida: no window\n", 18); jt_exit(1); }
    want = 1; draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            if (ev.b < TOP - 8) { int p = PAD; for (int i = 0; i < COUNT(views); i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (ev.a >= p - 7 && ev.a < p + w + 7) { look(i); break; } p += w + 14; } }
            else down(ev.b > (int)win.height / 2 ? page() - 1 : 1 - page());
            draw(); flags = JT_POLL_PRESENT; continue;
        }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a;
        if (k == JT_KEY_ESC) break;
        else if (k == '\t' || k == JT_KEY_RIGHT) look((view + 1) % COUNT(views));
        else if (k == JT_KEY_LEFT) look((view + COUNT(views) - 1) % COUNT(views));
        else if (k == JT_KEY_DOWN) down(1);
        else if (k == JT_KEY_UP) down(-1);
        else if (k == ' ') down(page() - 1);
        else if (k == 'r' || ((k == '\n' || k == JT_KEY_ENTER) && !brief)) { want = 1; note = 0; brief = 0; }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    for (int i = 0; i < BIG; i++) body[i] = 0;   /* the case leaves with the window */
    jt_write(1, "temida: closed\n", 15);
    jt_exit(0);
}
