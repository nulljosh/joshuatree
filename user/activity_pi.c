/* activity_pi: Activity for the ARM64 build (Pi and QEMU), the Pi's task manager (20.1.0). A ring-3 program like the rest.
 *
 * i386's Activity (user/activity.c) lists the scheduler's six task slots by number through JT_SYS_TASKS; the Pi runs apps,
 * not numbered tasks, so this is its own program. Each running app is a row: its name, CPU (the share of the last second
 * its turns took on core 0), memory, threads, process number and where its window is. The kernel is the first row, with the
 * heap it has used. JT_SYS_PROCS (419) reads the apps, JT_SYS_TASKS (386) the uptime and the heap, and JT_SYS_PROC_END (420)
 * ends the selected one before its next turn, the way a red dot that is never answered does. The kernel row and Activity
 * itself cannot be ended from here: the button greys out and says why.
 *
 * Up and Down (or a click) pick a row; End, Delete or Backspace ends it; Esc or the red dot closes Activity. The list is read
 * again about once a second. Light and Dark palettes, asked each draw (jt_dark). UART lines for
 * tools/checks/arm64-activity-check.py: "activity: apps NAME ..." whenever the set of apps changes, "activity: ended NAME",
 * "activity: cannot end NAME".
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG     (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define BAND   (dark ? 0x00262628u : 0x00F5F5F7u)
#define INK    (dark ? 0x00F2F2F7u : 0x001C1C1Eu)
#define DIM    (dark ? 0x0098989Du : 0x006E6E73u)
#define RULE   (dark ? 0x003A3A3Cu : 0x00E5E5EAu)
#define ZEBRA  (dark ? 0x00222224u : 0x00FAFAFCu)
#define TRACK  (dark ? 0x003A3A3Cu : 0x00E5E5EAu)
#define OFF    (dark ? 0x0048484Au : 0x00D1D1D6u)
#define GREEN  0x0034C759u
#define AMBER  0x00FF9F0Au

#define MAXP 16
#define PAD 20
#define ROW 30
#define TOP 82   /* the first row */

static struct jt_window_info win JT_DATA;
static int first JT_DATA;   /* 40.5.0: the first row shown: eight apps and the kernel are more rows than the window holds */
static struct jt_proc pr[MAXP] JT_DATA;
static unsigned last_busy[MAXP] JT_DATA, last_pid[MAXP] JT_DATA, cpu[MAXP] JT_DATA;
static struct jt_tasks tk JT_DATA;
static int np JT_DATA, sel JT_DATA, me JT_DATA = -1;
static unsigned last_tick JT_DATA, sig JT_DATA;
static char status[64] JT_DATA;

static int cat(char *b, int p, const char *s) { while (*s && p < 62) b[p++] = *s++; b[p] = 0; return p; }
static int num(char *b, int p, unsigned v) {
    char t[12]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n && p < 62) b[p++] = t[--n];
    b[p] = 0;
    return p;
}
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void disc(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx, cy, r, c); }
static void rr(int x, int y, int w, int h, int r, unsigned c) {
    if (r * 2 > h - 1) r = (h - 1) / 2;   /* a disc of radius r is 2r + 1 tall: a capsule's ends stay inside its h */
    rect(x + r, y, w - 2 * r, h, c); rect(x, y + r, w, h - 2 * r, c);
    disc(x + r, y + r, r, c); disc(x + w - r - 1, y + r, r, c); disc(x + r, y + h - r - 1, r, c); disc(x + w - r - 1, y + h - r - 1, r, c);
}
static int text(const char *s, int x, int y, unsigned fg, int bold) { return jt_text_draw(&win, bold ? JT_FACE_BOLD : JT_FACE_BODY, x, y, fg, s); }
static int width(const char *s, int bold) { return jt_text_width(bold ? JT_FACE_BOLD : JT_FACE_BODY, s); }
static void right(const char *s, int xr, int y, unsigned fg, int bold) { text(s, xr - width(s, bold), y, fg, bold); }

static const char *nice(const char *n) {   /* the name the Launchpad shows */
    static char b[20] JT_DATA;
    static const char *const map[][2] = { {"hamurabi", "Hamurapi"}, {"vice", "Vancouver Vice"}, {"burrow", "Files"}, {"finder", "Files"} };
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
        const char *a = map[i][0], *c = n; while (*a && *a == *c) { a++; c++; }
        if (!*a && !*c) return map[i][1];
    }
    int k = 0; for (; n[k] && k < 18; k++) b[k] = n[k];
    b[k] = 0;
    if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 32);
    return b;
}
static const char *where(unsigned st) { return st == 1 ? "Front" : st == 2 ? "Open" : st == 3 ? "In Dock" : st == 4 ? "Hidden" : "None"; }   /* Hidden: on another desktop */
static int endable(int i) { return i >= 1 && i <= np && pr[i - 1].slot != (unsigned)me; }   /* row 0 is the kernel */

static void load(void) {
    jt_tasks(&tk, -1);
    me = (int)tk.current;
    int n = jt_procs(pr, MAXP);
    np = n < 0 ? 0 : n;
    unsigned dt = tk.ticks - last_tick;   /* hundredths of a second since the last read */
    unsigned s = (unsigned)np;
    for (int i = 0; i < np; i++) {
        unsigned prev = 0; int seen = 0;
        for (int k = 0; k < MAXP; k++) if (last_pid[k] && last_pid[k] == pr[i].pid) { prev = last_busy[k]; seen = 1; }
        cpu[i] = seen && dt ? (pr[i].busy_ms - prev) * 10u / dt : 0;   /* ms per 10 ms tick, as a percent */
        if (cpu[i] > 100) cpu[i] = 100;
        s = s * 31u + pr[i].pid;
    }
    for (int k = 0; k < MAXP; k++) { last_pid[k] = k < np ? pr[k].pid : 0; last_busy[k] = k < np ? pr[k].busy_ms : 0; }
    last_tick = tk.ticks;
    if (sel > np) sel = np;
    if (s != sig) {   /* the set of apps changed: say it once */
        sig = s;
        char l[64]; int p = cat(l, 0, "activity: apps");
        for (int i = 0; i < np; i++) { p = cat(l, p, " "); p = cat(l, p, pr[i].name); }
        p = cat(l, p, "\n"); jt_write(1, l, (unsigned)p);
    }
}

static void mem(char *b, unsigned kb) {   /* "820 KB", "12.4 MB" */
    int p = 0;
    if (kb < 1024) { p = num(b, 0, kb); cat(b, p, " KB"); return; }
    p = num(b, 0, kb / 1024); p = cat(b, p, "."); p = num(b, p, kb % 1024 * 10 / 1024); cat(b, p, " MB");
}

/* the columns, from the window's right edge: the window's word, then PID, Threads, Memory and CPU right-aligned, each as
   wide as its head in Tree Sans bold plus a gap. The name gets the rest, so a wider window gives it more room. */
static int col_x(int c) {   /* c: 0 CPU, 1 Memory, 2 Threads, 3 PID (right edges), 4 Window (left edge) */
    static const int off[5] = { 271, 196, 124, 80, 70 };
    return (int)win.width - PAD - off[c];
}

static int shown(int vh) { int n = (vh - 64 - TOP) / ROW; return n < 1 ? 1 : n; }   /* rows that fit above the foot */

static void draw(void) {
    dark = jt_dark();
    int vw = (int)win.width, vh = (int)win.height;
    unsigned acc = jt_accent();
    char b[64];
    rect(0, 0, vw, vh, BG);
    /* the header: the title, the uptime */
    { int q = num(b, 0, (unsigned)np); cat(b, q, np == 1 ? " app running" : " apps running"); text(b, PAD, 14, INK, 1); }   /* the frame already says Activity */
    { unsigned t = tk.ticks / 100, p = (unsigned)cat(b, 0, "Up ");
      p = (unsigned)num(b, (int)p, t / 3600); p = (unsigned)cat(b, (int)p, t / 60 % 60 < 10 ? ":0" : ":"); p = (unsigned)num(b, (int)p, t / 60 % 60);
      p = (unsigned)cat(b, (int)p, t % 60 < 10 ? ":0" : ":"); num(b, (int)p, t % 60);
      right(b, vw - PAD, 14, DIM, 0); }
    /* the column heads */
    rect(0, 46, vw, 28, BAND);
    text("App", PAD + 8, 52, DIM, 1);
    right("CPU", col_x(0), 52, DIM, 1); right("Memory", col_x(1), 52, DIM, 1); right("Threads", col_x(2), 52, DIM, 1);
    right("PID", col_x(3), 52, DIM, 1); text("Window", col_x(4), 52, DIM, 1);
    rect(0, 74, vw, 1, RULE);
    /* the rows: the kernel, then each app */
    int vis = shown(vh);
    if (first > np + 1 - vis) first = np + 1 - vis;
    if (sel < first) first = sel;
    if (sel >= first + vis) first = sel - vis + 1;
    if (first < 0) first = 0;
    for (int i = first; i <= np && i < first + vis; i++) {
        int y = TOP + (i - first) * ROW, on = i == sel;
        if (on) rr(PAD - 8 + 0, y, vw - 2 * PAD + 16, ROW, 7, acc);
        else if (i & 1) rect(PAD - 8, y, vw - 2 * PAD + 16, ROW, ZEBRA);
        unsigned fg = on ? 0x00FFFFFFu : INK, dim = on ? 0x00FFFFFFu : DIM;
        int ty = y + 7;
        if (i == 0) {
            disc(PAD + 12, y + ROW / 2, 5, on ? 0x00FFFFFFu : acc);
            text("Joshua Tree", PAD + 24, ty, fg, 1);
            right("-", col_x(0), ty, dim, 0);
            mem(b, tk.total_kb - tk.free_kb); right(b, col_x(1), ty, fg, 0);
            right("-", col_x(2), ty, dim, 0); right("0", col_x(3), ty, dim, 0);
            text("Kernel", col_x(4), ty, dim, 0);
            continue;
        }
        struct jt_proc *p = &pr[i - 1];
        disc(PAD + 12, y + ROW / 2, 5, on ? 0x00FFFFFFu : p->state == 1 ? GREEN : p->state == 3 || p->state == 4 ? AMBER : OFF);
        text(nice(p->name), PAD + 24, ty, fg, 0);
        { int q = num(b, 0, cpu[i - 1]); cat(b, q, "%"); right(b, col_x(0), ty, fg, 0); }
        mem(b, p->mem_kb); right(b, col_x(1), ty, fg, 0);
        num(b, 0, p->threads); right(b, col_x(2), ty, fg, 0);
        num(b, 0, p->pid); right(b, col_x(3), ty, dim, 0);
        text(where(p->state), col_x(4), ty, dim, 0);
    }
    /* the foot: the kernel heap as a bar, the End button, the last thing that happened */
    int fy = vh - 56;
    rect(0, fy, vw, 1, RULE);
    rect(0, fy + 1, vw, vh - fy - 1, BAND);
    { unsigned used = tk.total_kb - tk.free_kb;
      int q = cat(b, 0, "Kernel memory  "); mem(b + q, used); while (b[q]) q++;
      q = cat(b, q, " of "); mem(b + q, tk.total_kb);
      text(status[0] ? status : b, PAD, fy + 10, status[0] ? INK : DIM, 0);
      int bw = vw - 2 * PAD - 120, fill = tk.total_kb ? (int)((unsigned long)bw * used / tk.total_kb) : 0;
      rr(PAD, fy + 34, bw, 8, 4, TRACK);
      if (fill > 8) rr(PAD, fy + 34, fill, 8, 4, used * 5 > tk.total_kb * 4 ? AMBER : acc); }
    { int ok = endable(sel), bx = vw - PAD - 100, by = fy + 12;
      rr(bx, by, 100, 32, 16, ok ? acc : OFF);
      text("End", bx + 50 - width("End", 1) / 2, by + 8, ok ? 0x00FFFFFFu : DIM, 1); }
}

static void end_sel(void) {
    char l[64]; int p;
    if (sel < 1 || sel > np) { cat(status, 0, "The kernel keeps running."); jt_write(1, "activity: cannot end kernel\n", 28); return; }
    struct jt_proc *q = &pr[sel - 1];
    if (q->slot == (unsigned)me) { cat(status, 0, "Press Esc to close Activity."); p = cat(l, 0, "activity: cannot end activity\n"); jt_write(1, l, (unsigned)p); return; }
    int r = jt_proc_end(q->pid);
    p = cat(status, 0, r == 0 ? "Ended " : "Could not end "); cat(status, p, nice(q->name));
    p = cat(l, 0, r == 0 ? "activity: ended " : "activity: cannot end "); p = cat(l, p, q->name); p = cat(l, p, "\n"); jt_write(1, l, (unsigned)p);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "activity: no window\n", 20); jt_exit(1); }
    jt_tasks(&tk, -1); last_tick = tk.ticks;
    load();
    sel = np >= 2 ? 1 : 0;   /* the first app that is not Activity, when there is one */
    if (np >= 1 && pr[0].slot == (unsigned)me) sel = np >= 2 ? 2 : 0;
    draw();
    struct jt_event ev;
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11 /* -EAGAIN */) {
            struct jt_tasks t; jt_tasks(&t, -1);
            if (t.ticks - last_tick >= 100 || jt_dark() != dark) { load(); draw(); flags = JT_POLL_PRESENT; continue; }
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK && (ev.a < 0 || ev.b < 0 || ev.a >= (int)win.width || ev.b >= (int)win.height)) break;   /* the red dot */
        if (ev.kind == JT_EV_KEY) {
            if (ev.a == JT_KEY_ESC) break;
            if (ev.a == JT_KEY_UP && sel > 0) sel--;
            else if (ev.a == JT_KEY_DOWN && sel < np) sel++;
            else if (ev.a == JT_KEY_DELETE || ev.a == 8 || ev.a == 'e') { end_sel(); load(); }
        } else if (ev.kind == JT_EV_CLICK) {
            int vw = (int)win.width, fy = (int)win.height - 56;
            if (ev.b >= fy + 12 && ev.b < fy + 44 && ev.a >= vw - PAD - 100 && ev.a < vw - PAD) { end_sel(); load(); }
            else if (ev.b >= TOP && ev.b < TOP + shown((int)win.height) * ROW && first + (ev.b - TOP) / ROW <= np) { sel = first + (ev.b - TOP) / ROW; status[0] = 0; }
        }
        draw();
        flags = JT_POLL_PRESENT;
    }
    jt_write(1, "activity: closed\n", 17);
    jt_exit(0);
}
