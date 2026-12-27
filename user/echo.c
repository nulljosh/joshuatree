/* echo: Echo as a ring-3 program (30.62.0, the Pi): say it once, it comes back written down, and nothing leaves the Pi.
 *
 * Joshua's Echo (github.com/nulljosh/echo, once Notate) does this on an iPhone, a Mac and a Watch. Here the kernel records and hears
 * (JT_SYS_LISTEN, arch/arm64/listen.h) and hands over words, never sound, a few seconds after they are said. This keeps them, finds
 * them again and copies them.
 *
 * JT/ECHO.TXT is "echo 1\n", then for each recording "@UTC SECONDS\n" (ten digits, five) and its words on one line, oldest first. It is
 * held here exactly as it lies on the card and written again after each piece, so pulling the plug loses a sentence at most. A file that
 * cannot be read is kept as ECHO.OLD; one too big for here is shown nothing of and never written.
 * tools/checks/arm64-echo-check.py plays it recordings and compares every word with a second implementation of the model. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/json.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define SIDE  (dark ? 0x00262628u : 0x00F4F4F2u)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define PICK  (dark ? 0x00263A52u : 0x00DDEBF8u)
#define KEYS  (dark ? 0x003A3A3Cu : 0x00E6E6E3u)

#define BIG 65536
#define TAIL 4000      /* kept free while recording: the words still to come after a stop */
#define MOST 500
#define LINES 4000
#define HEAD 18        /* "@1798300000 00083\n" */
#define FOOT 46
#define TOP 40
#define ROW 40
#define LINE 21
#define PAD 14

static struct jt_window_info win JT_DATA;
static struct jt_hear hear JT_DATA;
static char file[BIG] JT_DATA, gone[BIG] JT_DATA, find[40] JT_DATA;
static int len JT_DATA, rec[MOST] JT_DATA, nrec JT_DATA, shown[MOST] JT_DATA, nshown JT_DATA;   /* rec: where each starts in file; shown: the ones the search leaves, newest first */
static int sel JT_DATA, first_row JT_DATA, flen JT_DATA, gone_n JT_DATA, gone_at JT_DATA, offer JT_DATA;   /* gone: the last one deleted; offer: the button says Undo */
static int line_at[LINES] JT_DATA, nline JT_DATA, scroll JT_DATA, laid JT_DATA, laid_w JT_DATA;   /* laid: the recording those lines are of, its place + 1 */
static int live JT_DATA, stopping JT_DATA, locked JT_DATA, bx[4] JT_DATA;
static unsigned began JT_DATA, asked JT_DATA;
static const char *note JT_DATA;

static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, unsigned v, int wide) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k < wide) t[k++] = '0'; while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, int v) { char l[64]; int n = put(l, 0, s); if (v < 0) { l[n++] = '-'; v = -v; } n = num(l, n, (unsigned)v, 1); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static unsigned tick(void) { struct jt_tasks t = {0}; jt_tasks(&t, 0); return t.ticks; }
static unsigned digits(const char *p, int n) { unsigned v = 0; while (n--) v = v * 10 + (unsigned)(*p++ - '0'); return v; }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* ---- the file ---- */
static int index_file(void) {            /* 0 when it is not one of ours, from first letter to last */
    int p = 7; nrec = 0;
    if (len < 7) return 0;
    for (int i = 0; i < 7; i++) if (file[i] != "echo 1\n"[i]) return 0;
    while (p < len) {
        if (nrec == MOST || len - p < HEAD + 1 || file[p] != '@' || file[p + 11] != ' ' || file[p + HEAD - 1] != '\n') return 0;
        for (int i = 1; i < HEAD - 1; i++) if (i != 11 && (file[p + i] < '0' || file[p + i] > '9')) return 0;
        rec[nrec++] = p; p += HEAD;
        while (p < len && file[p] != '\n') if ((unsigned char)file[p++] < 32) return 0;
        if (p++ == len) return 0;
    }
    return 1;
}
static int end_of(int r) { return r + 1 < nrec ? rec[r + 1] - 1 : len - 1; }   /* where its words' newline is */
static void save(void) { if (!locked && jt_writefile("ECHO.TXT", file, (unsigned)len) != len) note = "The card would not keep that."; }
static void load(void) {
    int n = jt_readfile("ECHO.TXT", file, BIG - 1);
    if (n > 0) { len = n; if (n < BIG - 1 && index_file()) return; }
    if (n > 0 && n < BIG - 1) { jt_writefile("ECHO.OLD", file, (unsigned)n); say("echo: could not read ", n); note = "ECHO.TXT was unreadable. Kept as ECHO.OLD."; }
    else if (n > 0 || (n < 0 && n != -2)) { locked = 1; note = "ECHO.TXT is too big. It is left as it is."; say("echo: locked ", n); }
    len = put(file, 0, "echo 1\n"); nrec = 0;
}
static int matches(int r) {
    if (!flen) return 1;
    for (int i = rec[r] + HEAD, e = end_of(r); i + flen <= e; i++) { int k = 0; while (k < flen && low(file[i + k]) == low(find[k])) k++; if (k == flen) return 1; }
    return 0;
}
static void sift(void) { nshown = 0; for (int r = nrec - 1; r >= 0; r--) if (matches(r)) shown[nshown++] = r; if (sel >= nshown) sel = nshown ? nshown - 1 : 0; laid = 0; }

/* ---- the words on the right, wrapped once and then only from the last line on ---- */
static int side(void) { int w = (int)win.width * 36 / 100; return w > 230 ? 230 : w; }
static int page(void) { int n = ((int)win.height - TOP - FOOT) / LINE; return n > 1 ? n : 1; }
static void lay(int more) {
    if (!nshown) { nline = 0; return; }
    int r = shown[sel], e = end_of(r), w = (int)win.width - side() - 2 * PAD, tail = scroll + page() >= nline; char t[164];
    if (more && laid == rec[r] + 1 && laid_w == w && nline) nline--; else { nline = 0; scroll = 0; }
    int i = nline ? line_at[nline] : rec[r] + HEAD;
    while (i < e && nline < LINES - 1) { line_at[nline++] = i; wrap_line(file, &i, JT_FACE_BODY, w, t); }
    laid = rec[r] + 1; laid_w = w;
    if (more && tail && nline > page()) scroll = nline - page();   /* follow what is being said, unless they scrolled up */
}
static void roll(int by) { scroll += by; if (scroll > nline - page()) scroll = nline - page(); if (scroll < 0) scroll = 0; }

/* ---- the clock: kept in UTC, shown in Vancouver's, as Doorstock does ---- */
static int zone(int utc) { return (utc >= 1772964000 ? 7 : 8) * 3600; }
static int when(char *t, int n, int utc) {
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (utc < 1700000000) return put(t, n, "No date");
    int s = utc - zone(utc), z = s / 86400 + 719468, doe = z % 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 2 : mp - 10;
    for (int i = 0; i < 3; i++) t[n++] = months[m * 3 + i];
    t[n++] = ' '; n = num(t, n, (unsigned)(doy - (153 * mp + 2) / 5 + 1), 1); n = put(t, n, ", "); n = num(t, n, (unsigned)(s / 3600 % 24), 1); t[n++] = ':'; return num(t, n, (unsigned)(s / 60 % 60), 2);
}
static int length(char *t, int n, unsigned secs) { n = num(t, n, secs / 60, 1); t[n++] = ':'; return num(t, n, secs % 60, 2); }

/* ---- drawing ---- */
static void rect(int x, int y, int w, int h, unsigned c) { if (w > 0 && h > 0) jt_fill(&win, x, y, w, h, c); }
static void cut(int face, int x, int y, int w, unsigned c, const char *s, int n) {   /* one line, ended with ... where the room ends */
    char t[100]; int k = 0; while (k < n && k < 95) { t[k] = s[k]; k++; } t[k] = 0;
    if (n > k || jt_text_width(face, t) > w) do { if (k) k--; put(t, k, "..."); } while (k && jt_text_width(face, t) > w);
    jt_text_draw(&win, face, x, y, c, t);
}
static unsigned secs_now(void) { unsigned s = (tick() - began) / 100; return s > 99999 ? 99999 : s; }
static const char *wants(void) {         /* why it cannot listen now, in words; 0 when it can */
    static char t[80] JT_DATA; int n;
    switch (hear.state) {
    case -19: return "Plug a USB microphone into the Pi.";
    case -16: return "Samantha is using the microphone.";
    case -12: return "Hearing needs a Pi with 4 GB of memory.";
    case -2:
        if (!hear.all) return "Needs its hearing: 55 MB, fetched on Wi-Fi.";
        n = put(t, 0, "Fetching the Pi's hearing: "); n = num(t, n, hear.got / 1000, 1); n = put(t, n, " of "); n = num(t, n, hear.all / 1000, 1); put(t, n, " MB"); return t;
    }
    return 0;
}
static int button(int i, int x, const char *s, int on) {
    int w = jt_text_width(JT_FACE_BOLD, s) + 24, y = (int)win.height - FOOT + 9;
    rect(x, y, w, 28, on ? jt_accent() : KEYS); jt_text_draw(&win, JT_FACE_BOLD, x + 12, y + 5, on ? 0x00FFFFFFu : INK, s);
    bx[i] = x + w; return x + w + 8;
}
static void foot(void) {
    int W = (int)win.width, y = (int)win.height - FOOT, x = PAD; char t[24]; const char *why = live ? 0 : wants();
    rect(0, y, W, FOOT, SIDE);
    x = button(0, x, live && !stopping ? "Stop  Space" : "Record  Space", live ? !stopping : !why && !locked);
    if (live && !stopping) {
        length(t, 0, secs_now()); jt_text_draw(&win, JT_FACE_BOLD, x + 4, y + 14, INK, t); x += 54;
        int room = W - x - PAD, l = (int)(hear.level * (unsigned)room / 20000); bx[1] = bx[2] = 0;
        rect(x, y + 20, room, 6, KEYS); rect(x, y + 20, l < room ? l : room, 6, jt_accent());
        return;
    }
    if (stopping) { bx[1] = bx[2] = 0; jt_text_draw(&win, JT_FACE_BODY, x + 4, y + 14, HINT, "Writing the last words..."); return; }
    bx[1] = bx[2] = 0;
    if (nshown) x = button(1, x, "Copy", 0);
    if (nshown || offer) x = button(2, x, offer ? "Undo" : "Delete", 0);
}
static void draw(void) {
    int W = (int)win.width, H = (int)win.height, L = side(), y; char t[100]; dark = jt_dark();
    rect(0, 0, L, H - FOOT, SIDE); rect(L, 0, W - L, H - FOOT, BG);
    int n = put(t, 0, flen ? find : "Type to search"); if (flen) n = put(t, n, "_");
    cut(flen ? JT_FACE_BOLD : JT_FACE_BODY, PAD, 12, L - 2 * PAD, flen ? INK : HINT, t, n);
    int fit = (H - TOP - FOOT) / ROW; if (fit < 1) fit = 1;
    if (sel < first_row) first_row = sel;
    if (sel >= first_row + fit) first_row = sel - fit + 1;
    for (int i = first_row; i < nshown && i < first_row + fit; i++) {
        int r = shown[i], a = rec[r] + HEAD, e = end_of(r); y = TOP + (i - first_row) * ROW;
        if (i == sel) rect(4, y - 3, L - 8, ROW - 2, PICK);
        if (e > a) cut(JT_FACE_BOLD, PAD, y, L - 2 * PAD, INK, file + a, e - a); else jt_text_draw(&win, JT_FACE_BOLD, PAD, y, HINT, "Listening...");
        n = when(t, 0, (int)digits(file + rec[r] + 1, 10)); if (!(live && r == nrec - 1)) { n = put(t, n, "   "); n = length(t, n, digits(file + rec[r] + 12, 5)); }
        cut(JT_FACE_BODY, PAD, y + 18, L - 2 * PAD, HINT, t, n);
    }
    if (!nshown) jt_text_draw(&win, JT_FACE_BODY, PAD, TOP, HINT, flen ? "Nothing said that." : "Nothing yet.");
    y = 12; const char *why = note ? note : live ? 0 : wants(); int x = L + PAD, w = W - L - 2 * PAD;
    if (!nshown && !flen) why = note;    /* what it still needs is said under the first words */
    if (why) { for (n = 0; why[n]; n++) {} cut(JT_FACE_BODY, x, y, w, HINT, why, n); }
    if (nshown) {
        if (!laid || laid_w != w) lay(0);
        for (int i = scroll; i < nline && i < scroll + page(); i++) { char l[164]; int at = line_at[i]; wrap_line(file, &at, JT_FACE_BODY, w, l); jt_text_draw(&win, JT_FACE_BODY, x, TOP + (i - scroll) * LINE, INK, l); }
    } else if (!flen) {
        static const char hello[] = "Say it once. It comes back written down, and nothing leaves the Pi.\n \nPress Space, talk, and press Space again."; char l[164];
        y = TOP; for (int i = 0; wrap_line(hello, &i, JT_FACE_BODY, w, l); y += LINE) jt_text_draw(&win, JT_FACE_BODY, x, y, HINT, l);
        const char *need = wants(); if (need) for (int i = 0; wrap_line(need, &i, JT_FACE_BOLD, w, l);) jt_text_draw(&win, JT_FACE_BOLD, x, y += LINE, INK, l);
    }
    foot();
}

/* ---- recording ---- */
static void begin(void) {
    if (live || locked) return;
    if (nrec == MOST || len > BIG - 2 * TAIL) { note = "Echo is full. Delete a recording first."; return; }
    int r = jt_hear_start(); say("echo: start ", r);
    if (r) { hear.state = r; note = 0; return; }
    int t = jt_time(0); rec[nrec++] = len; file[len++] = '@'; len = num(file, len, t > 1700000000 ? (unsigned)t : 0, 10); len = put(file, len, " 00000\n\n");
    live = 1; stopping = 0; began = tick(); note = 0; offer = flen = find[0] = 0; hear.state = 1; sel = 0; sift();
}
static void stop(void) { if (!live || stopping) return; num(file, rec[nrec - 1] + 12, secs_now(), 5); file[rec[nrec - 1] + HEAD - 1] = '\n'; stopping = 1; jt_hear_stop(); say("echo: stopped ", 0); }
static void words(const char *w) {
    int n = 0, a = rec[nrec - 1] + HEAD; while (w[n]) n++;
    if (!n || len + n + 2 >= BIG) return;
    len--; if (len > a) file[len++] = ' ';
    len = put(file, len, w); file[len++] = '\n'; save(); say("echo: words ", n);
    if (nshown && shown[sel] == nrec - 1) lay(1);
}
static void finish(int how) {
    live = 0; stopping = 0;
    if (rec[nrec - 1] + HEAD == len - 1) { len = rec[--nrec]; note = "Heard no words."; }
    if (how == -28) note = "Stopped: the writing was too far behind.";
    else if (how == -5) note = "The Pi's hearing is damaged on the card.";
    else if (how == -19) note = "Stopped: the microphone came out.";
    save(); sift(); say("echo: finished ", how);
}
static int listen(void) {                /* a look at the kernel's ears; 1 when there is something new to draw, 2 when only the foot is */
    int was = hear.state; unsigned got = hear.got;
    if (jt_hear_look(&hear)) return 0;
    if (!live) return hear.state != was || hear.got / 1000 != got / 1000;
    int fresh = hear.words[0] != 0;
    if (fresh) words(hear.words);
    if (hear.state == 1 && len > BIG - TAIL) { stop(); note = "Echo is full. Delete a recording first."; return 1; }
    if (hear.state == 1) return fresh ? 1 : 2;
    stop();                              /* it ended by itself: how long it was is written down all the same */
    if (hear.state <= 0) { finish(hear.state); return 1; }
    return fresh;
}

/* ---- what the person does ---- */
static void copy(void) {
    if (!nshown) return;
    int a = rec[shown[sel]] + HEAD, n = end_of(shown[sel]) - a, r = jt_clip_set(file + a, (unsigned)(n > JT_CLIP_MAX ? JT_CLIP_MAX : n));
    note = r < 0 ? "It could not be copied." : n > JT_CLIP_MAX ? "Copied the first 4,096 letters." : "Copied."; say("echo: copied ", r);
}
static void moved(void) { index_file(); save(); sift(); say("echo: recordings ", nrec); }
static void undo(void) {                 /* recordings made since lie after it, so its place still stands */
    if (!gone_n || live) return;
    if (nrec == MOST || len + gone_n >= BIG) { note = "There is no room to bring it back."; return; }
    for (int i = len - 1; i >= gone_at; i--) file[i + gone_n] = file[i];
    for (int i = 0; i < gone_n; i++) file[gone_at + i] = gone[i];
    len += gone_n; gone_n = offer = 0; note = "It is back."; moved();
}
static void drop(void) {
    if (!nshown || live) return;
    int r = shown[sel]; gone_at = rec[r]; gone_n = end_of(r) + 1 - gone_at;
    for (int i = 0; i < gone_n; i++) gone[i] = file[gone_at + i];
    for (int i = gone_at + gone_n; i < len; i++) file[i - gone_n] = file[i];
    len -= gone_n; offer = 1; note = "Deleted. Undo brings it back."; moved();
}
static void pick(int i) { if (i < 0 || i >= nshown || i == sel) return; sel = i; laid = 0; offer = 0; note = 0; }
static int key(int k) {                  /* 0 when it did nothing */
    if (k == ' ' && !flen) { if (live) stop(); else begin(); }
    else if (k == JT_KEY_DOWN) pick(sel + 1);
    else if (k == JT_KEY_UP) pick(sel - 1);
    else if (k == JT_KEY_RIGHT) roll(page() - 1);
    else if (k == JT_KEY_LEFT) roll(1 - page());
    else if (k == JT_KEY_HOME) roll(-LINES);
    else if (k == JT_KEY_END) roll(LINES);
    else if (k == JT_KEY_COPY) copy();
    else if (k == JT_KEY_DELETE) drop();
    else if (k == JT_KEY_UNDO) undo();
    else if (live) return 0;
    else if (k == '\b' || k == 127) { if (!flen) return 0; find[--flen] = 0; sift(); }
    else if (k >= ' ' && k < 127 && flen < (int)sizeof find - 1) { find[flen++] = (char)k; find[flen] = 0; note = 0; sel = 0; sift(); say("echo: found ", nshown); }
    else return 0;
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "echo: no window\n", 16); jt_exit(1); }
    load(); sift(); jt_hear_look(&hear); say("echo: open ", nrec); say("echo: ears ", hear.state); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { laid = 0; draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            unsigned t = tick();
            if (t - asked >= (live ? 10u : 100u)) { asked = t; int now = listen(); if (now) { if (now == 2) foot(); else draw(); flags = JT_POLL_PRESENT; continue; } }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        int H = (int)win.height;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            if (ev.b >= H - FOOT) { if (ev.a < PAD) continue; if (ev.a < bx[0]) { if (live) stop(); else begin(); } else if (ev.a < bx[1]) copy(); else if (ev.a < bx[2]) { if (offer) undo(); else drop(); } else continue; }
            else if (ev.a < side() && ev.b >= TOP - 3) pick(first_row + (ev.b - TOP + 3) / ROW);
            else continue;
        } else if (ev.kind == JT_EV_WHEEL) roll(ev.a > 0 ? -3 : 3);
        else if (ev.kind != JT_EV_KEY) continue;
        else if (ev.a == JT_KEY_ESC) { if (flen) { flen = 0; find[0] = 0; sift(); } else if (live) { if (stopping) continue; stop(); } else break; }
        else if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    if (live) { jt_hear_look(&hear); if (hear.words[0]) words(hear.words); stop(); finish(0); }   /* closed while it listened: what was written is kept */
    jt_write(1, "echo: closed\n", 13);
    jt_exit(0);
}
