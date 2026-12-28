/* mailbag: Joshua's Mailbag (github.com/nulljosh/mailbag) as a ring-3 program (30.70.0, the Pi): the inbox sorted into
 * folders, and one button that files the machine mail. The kernel holds the account and talks to the server
 * (JT_SYS_MAILBAG, arch/arm64/mailbag.h) and sorts with the web app's own rules (mailbag_rules.h). Mail from a person
 * stays where it is and nothing is deleted. No model reads anything: what the rules cannot place stays in the inbox.
 * tools/checks/arm64-mailbag-check.py drives it against a fixture server. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "mailbag_abi.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define SIDE  (dark ? 0x00262628u : 0x00F4F4F2u)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define PICK  (dark ? 0x00263A52u : 0x00DDEBF8u)
#define ACCENT jt_accent()

#define KINDS 12
#define WIDE 150
#define ROW 40
#define LINE 24
#define FOOT 52
#define PAD 14

static const char *const name[KINDS] = { "Stays in inbox", "Receipts", "Money", "Travel", "School", "Dev", "AI", "Accounts", "Newsletters", "Social", "Promotions", "Junk" };
static struct jt_window_info win JT_DATA;
static struct jt_mailbag bag JT_DATA;
static int state JT_DATA, pick JT_DATA, top JT_DATA, count[KINDS] JT_DATA;   /* state: 0 looked, -1 not signed in, else it failed */
static char note[80] JT_DATA;

static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, unsigned v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, unsigned v) { char l[64]; int n = put(l, 0, s); n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void text(int face, int x, int y, int room, unsigned c, const char *s) {   /* cut to the room, with dots */
    char l[96]; int n = 0; while (s[n] && n < 92) { l[n] = s[n]; n++; } l[n] = 0;
    if (jt_text_width(face, l) > room) do { if (!n) return; l[--n] = 0; put(l, n, "..."); } while (jt_text_width(face, l) > room);
    jt_text_draw(&win, face, x, y, c, l);
}
static unsigned machine(void) { unsigned n = 0; for (int k = 1; k < KINDS; k++) n += (unsigned)count[k]; return n; }
static void draw(void) {
    int W = (int)win.width, H = (int)win.height; char t[96]; dark = jt_dark();
    rect(0, 0, W, H, BG); rect(0, 0, WIDE, H - FOOT, SIDE);
    for (int k = 0; k < KINDS; k++) {
        int y = 8 + k * LINE; if (y + LINE > H - FOOT) break;
        if (k == pick) rect(4, y - 2, WIDE - 8, LINE - 2, PICK);
        text(count[k] ? JT_FACE_BOLD : JT_FACE_BODY, PAD, y + 2, WIDE - 50, count[k] ? INK : HINT, name[k]);
        if (count[k]) { num(t, 0, (unsigned)count[k]); text(JT_FACE_BODY, WIDE - 8 - jt_text_width(JT_FACE_BODY, t), y + 2, 40, HINT, t); }
    }
    int x = WIDE + PAD, w = W - x - PAD, fit = (H - FOOT - 8) / ROW, seen = 0;
    for (unsigned i = 0; i < bag.n && state == 0; i++) {
        if (bag.row[i].kind != pick) continue;
        /* newest last in the array: drawn newest first */
        int at = count[pick] - 1 - seen++ - top; if (at < 0 || at >= fit) continue;
        text(JT_FACE_BOLD, x, 10 + at * ROW, w, INK, bag.row[i].from);
        text(JT_FACE_BODY, x, 28 + at * ROW, w, HINT, bag.row[i].subject);
    }
    if (state == -1) { text(JT_FACE_BOLD, x, 12, w, INK, "Mail is not signed in."); text(JT_FACE_BODY, x, 34, w, HINT, "Sign in once and Mailbag uses the same account."); }
    else if (state) { text(JT_FACE_BOLD, x, 12, w, INK, "The mail server did not answer."); text(JT_FACE_BODY, x, 34, w, HINT, "Press R to try again."); }
    else if (!seen) text(JT_FACE_BODY, x, 12, w, HINT, bag.n ? "Nothing here." : "The inbox is empty.");
    int bw = 0;
    if (state == -1 || (!state && machine())) {
        if (state) put(t, 0, "Sign in  Enter");
        else { int n = put(t, 0, "File "); n = num(t, n, machine()); put(t, n, "  Enter"); }
        bw = jt_text_width(JT_FACE_BOLD, t) + 24;
        rect(PAD, H - FOOT + 10, bw, 32, ACCENT); text(JT_FACE_BOLD, PAD + 12, H - FOOT + 18, bw, 0x00FFFFFFu, t);
    }
    text(JT_FACE_BODY, PAD + (bw ? bw + 12 : 0), H - FOOT + 18, W - bw - 3 * PAD, HINT, note[0] ? note : "Nothing is deleted. People's mail stays.");
}
static void busy(const char *what) {   /* shown before a call that waits on the server */
    struct jt_event ev; put(note, 0, what); draw(); jt_window_poll(&ev, JT_POLL_PRESENT);
}
static void look(void) {
    for (int k = 0; k < KINDS; k++) count[k] = 0;
    bag.n = 0; top = 0;
    state = jt_mailbag(0, &bag);
    for (unsigned i = 0; !state && i < bag.n; i++) if (bag.row[i].kind < KINDS) count[bag.row[i].kind]++;
    note[0] = 0;
    if (!state && bag.total > bag.n) { int n = put(note, 0, "The newest "); n = num(note, n, bag.n); n = put(note, n, " of "); num(note, n, bag.total); }
    say("mailbag: looked ", state ? 0 : bag.n); say("mailbag: machine ", machine());
}
static void file(void) {
    if (state == -1) { jt_mail(0); return; }
    if (state || !machine()) return;
    busy("Filing...");
    int r = jt_mailbag(1, &bag); unsigned moved = bag.moved;
    say("mailbag: moved ", moved);
    look();
    int n = put(note, 0, r ? "The server stopped it. Filed " : "Filed "); num(note, n, moved);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "mailbag: no window\n", 19); jt_exit(1); }
    busy("Looking..."); look(); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) { if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; } jt_sched_yield(); continue; }
        if (r != 1) break;
        int H = (int)win.height, k = ev.kind == JT_EV_KEY ? ev.a : 0;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            if (ev.b >= H - FOOT && ev.a < WIDE) file();
            else if (ev.a < WIDE && ev.b >= 6 && (ev.b - 6) / LINE < KINDS) { pick = (ev.b - 6) / LINE; top = 0; }
            else continue;
        } else if (ev.kind == JT_EV_WHEEL) { top += ev.a > 0 ? -3 : 3; }
        else if (k == JT_KEY_ESC) break;
        else if (k == JT_KEY_ENTER) file();
        else if (k == 'r') { busy("Looking..."); look(); }
        else if (k == JT_KEY_DOWN && pick + 1 < KINDS) { pick++; top = 0; }
        else if (k == JT_KEY_UP && pick) { pick--; top = 0; }
        else if (k == JT_KEY_RIGHT) top += 5;
        else if (k == JT_KEY_LEFT) top -= 5;
        else continue;
        if (top > count[pick] - 1) top = count[pick] - 1;
        if (top < 0) top = 0;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "mailbag: closed\n", 16);
    jt_exit(0);
}
