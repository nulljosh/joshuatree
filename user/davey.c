/* davey: Davey as a ring-3 program (30.61.0, the Pi): type a screen, see it drawn.
 *
 * Joshua's Davey (nulljosh/davey). The syntax is davey_sim.h; this is the editor on the left and the screen on the right. Tab describes
 * a screen in words (joshuatree.jaybulb.com/api/davey answers in the same typed lines). Template steps through five starting screens,
 * Copy (or Ctrl+C) puts the screen on the clipboard as a character grid, Ctrl+Z swaps back what a template or description replaced.
 * A click on a checkbox or radio ticks it. It saves itself to JT/DAVEY.TXT; one that cannot be read is kept as DAVEY.OLD, and one too
 * big to open is left alone. Drawn the same in every theme. tools/checks/arm64-davey-check.py reads the syntax on the Mac and drives the program in QEMU. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "davey_sim.h"

#define BG    0x00181A20u
#define PANEL 0x00232630u
#define INK   0x00F2F2F4u
#define HINT  0x009AA0ACu
#define GOLD  0x00FFD60Au
#define PAPER 0x00F7F7F4u
#define DARK  0x001B1D22u
#define LINE  0x00B8BAC0u
#define BLUE  0x002F6FE0u
#define TOP 32
#define LH 19

static struct jt_window_info win JT_DATA;
static char doc[DV_DOC] JT_DATA, prev[DV_DOC] JT_DATA, art[DV_DOC * 2] JT_DATA, ask[120] JT_DATA, note[96] JT_DATA;
static struct dv_part parts[DV_PARTS] JT_DATA;
static struct { short x, y, w, h, at; } boxes[32] JT_DATA;
static int len JT_DATA, cur JT_DATA, top_line JT_DATA, templ JT_DATA, had JT_DATA, locked JT_DATA, asking JT_DATA, qn JT_DATA, pending JT_DATA, nbox JT_DATA, dirty_file JT_DATA, tmpl JT_DATA;

static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, int v) { char l[96]; int n = num(l, put(l, 0, s), v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void copy_in(char *to, const char *from) { int i = 0; while ((to[i] = from[i])) i++; }
static void touched(void) { dirty_file = 1; templ = 0; }   /* what is on the screen is now the person's own */
static void set_doc(const char *s) { copy_in(doc, s); len = dv_len(doc); cur = len; top_line = 0; dirty_file = 1; }
/* before a template or a description takes the screen: keep what is there, unless it is a template nobody touched */
static void keep(void) { if (!templ) { copy_in(prev, doc); had = 1; } }

/* ---- what is kept ---- */
static int store(void) {   /* 0 when the card would not */
    if (!dirty_file || locked) return 1;
    int ok = len ? jt_writefile("DAVEY.TXT", doc, (unsigned)len) == len : jt_writefile("DAVEY.TXT", "\n", 1) == 1;
    if (!ok) { put(note, 0, "The card would not keep it."); return 0; }
    dirty_file = 0; say("davey: saved ", len);
    return 1;
}
static void load(void) {
    static char in[DV_DOC * 2] JT_DATA, clean[DV_DOC] JT_DATA;
    int n = jt_readfile("DAVEY.TXT", in, sizeof in), k = 0, ok = n < (int)sizeof in;
    set_doc(dv_template[0]); dirty_file = 0; templ = 1;
    if (n <= 0) return;
    for (int i = 0; ok && i < n; i++) {
        char c = in[i];
        if (c == '\r') continue;
        if (c == '\t') c = ' ';
        if ((c != '\n' && (c < 32 || c > 126)) || k >= DV_DOC - 1) ok = 0; else clean[k++] = c;
    }
    if (ok) { clean[k] = 0; set_doc(clean); dirty_file = 0; templ = 0; return; }
    if (n < (int)sizeof in) { jt_writefile("DAVEY.OLD", in, (unsigned)n); put(note, 0, "The saved screen could not be read. It is kept as DAVEY.OLD."); }
    else { locked = 1; put(note, 0, "DAVEY.TXT is too big to open. It is left as it is, and nothing is saved."); }
    say("davey: could not read ", n);
}

/* ---- editing ---- */
static void insert(char c) { if (len >= DV_DOC - 1) return; for (int i = len; i >= cur; i--) doc[i + 1] = doc[i]; doc[cur++] = c; len++; touched(); }
static void rub(int at) { if (at < 0 || at >= len) return; for (int i = at; i < len; i++) doc[i] = doc[i + 1]; len--; touched(); }
static int start_of(int i) { while (i > 0 && doc[i - 1] != '\n') i--; return i; }
static int end_of(int i) { while (i < len && doc[i] != '\n') i++; return i; }
static int line_of(int i) { int n = 0; for (int k = 0; k < i; k++) n += doc[k] == '\n'; return n; }
static void up_down(int by) {
    int s = start_of(cur), col = cur - s, to;
    if (by < 0) { if (!s) return; to = start_of(s - 1); } else { int e = end_of(cur); if (e >= len) return; to = e + 1; }
    int e = end_of(to); cur = to + col > e ? e : to + col;
}
static void swap_prev(void) {
    static char t[DV_DOC] JT_DATA;
    copy_in(t, doc); set_doc(prev); copy_in(prev, t); templ = 0;
}

/* ---- drawing ---- */
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int text(int face, int x, int y, unsigned c, const char *s) { return jt_text_draw(&win, face, x, y, c, s); }
static void frame(int x, int y, int w, int h, unsigned c) { rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c); }
static int split(void) { return (int)win.width * 44 / 100; }
static const char *const button_word[4] = {"Describe  Tab", "Template", "Copy", "Undo"};
static int button_w(int i) { return jt_text_width(JT_FACE_BODY, button_word[i]) + 22; }
static void editor(void) {
    int W = split(), H = (int)win.height, rows = (H - TOP - 30) / LH, at = line_of(cur);
    char l[256];
    rect(0, TOP, W, H - TOP, PANEL);
    if (at < top_line) top_line = at;
    if (at >= top_line + rows) top_line = at - rows + 1;
    int i = 0;
    for (int k = 0; k < top_line && i < len; k++) i = end_of(i) + 1;
    for (int r = 0; r < rows && i <= len; r++) {
        int e = end_of(i), y = TOP + 8 + r * LH, n = 0, x = 10;
        for (int k = i; k < e && n < (int)sizeof l - 1; k++) l[n++] = doc[k];
        l[n] = 0;
        if (cur >= i && cur <= e) {   /* the line being typed slides so the cursor stays in view */
            int c = cur - i < n ? cur - i : n; char keep = l[c]; l[c] = 0;
            int cx = jt_text_width(JT_FACE_BODY, l); l[c] = keep;
            if (cx > W - 26) x -= cx - (W - 26);
            rect(x + cx, y - 1, 2, LH - 2, GOLD);
        }
        text(JT_FACE_BODY, x, y, INK, l);
        i = e + 1;
    }
}
static void screen(void) {
    int x0 = split(), W = (int)win.width, H = (int)win.height;
    rect(x0, TOP, W - x0, H - TOP, BG);
    int px = x0 + 14, py = TOP + 10, pw = W - x0 - 28, ph = H - TOP - 40;
    rect(px, py, pw, ph, PAPER);
    int n = dv_parse(doc, parts, DV_PARTS), y = py + (n && parts[0].kind == DV_BANNER ? 4 : 12), last = 0;   /* a title sits flush with the top */
    nbox = 0;
    for (int i = 0; i < n && y < py + ph - 24;) {
        int e = i; while (e < n && parts[e].row == parts[i].row) e++;
        if (parts[i].row > last + 1) y += 14 * (parts[i].row - last - 1);
        last = parts[i].row;
        int x = px + 14, tall = 26;
        for (int j = i; j < e && x < px + pw - 20; j++) {
            struct dv_part *p = &parts[j];
            int tw = jt_text_width(JT_FACE_BODY, p->s);
            switch (p->kind) {
            case DV_BANNER: rect(px, y - 4, pw, 32, DARK); text(JT_FACE_BOLD, px + 14, y + 4, INK, p->s); tall = 38; break;
            case DV_BUTTON: rect(x, y, tw + 24, 24, BLUE); text(JT_FACE_BOLD, x + 12, y + 4, INK, p->s); x += tw + 34; break;
            case DV_INPUT: { int w = tw + 24 > 170 ? tw + 24 : 170; frame(x, y, w, 24, LINE); text(JT_FACE_BODY, x + 8, y + 4, HINT, p->s); x += w + 10; break; }
            case DV_SELECT: { int w = tw + 40 > 140 ? tw + 40 : 140; frame(x, y, w, 24, LINE); text(JT_FACE_BODY, x + 8, y + 4, DARK, p->s); text(JT_FACE_BOLD, x + w - 18, y + 4, DARK, "v"); x += w + 10; break; }
            case DV_CHECK: case DV_RADIO:
                if (p->kind == DV_CHECK) { rect(x, y + 4, 16, 16, p->on ? BLUE : LINE); if (!p->on) rect(x + 1, y + 5, 14, 14, PAPER); else { for (int k = 0; k < 4; k++) rect(x + 3 + k, y + 11 + k, 2, 2, INK); for (int k = 0; k < 7; k++) rect(x + 6 + k, y + 14 - k, 2, 2, INK); } }
                else { jt_disc(&win, x + 8, y + 12, 8, p->on ? BLUE : LINE); jt_disc(&win, x + 8, y + 12, p->on ? 3 : 7, PAPER); }
                text(JT_FACE_BODY, x + 22, y + 4, DARK, p->s);
                if (nbox < 32) { boxes[nbox].x = (short)x; boxes[nbox].y = (short)y; boxes[nbox].w = (short)(tw + 22); boxes[nbox].h = 24; boxes[nbox].at = p->at; nbox++; }
                x += tw + 34; break;
            case DV_DIVIDER: rect(px + 14, y + 8, pw - 28, 1, LINE); tall = 18; break;
            case DV_TABLE: {
                int cols = 0; char c[DV_WORDS];
                while (cols < 8 && dv_cell(p->s, cols, c, sizeof c)) cols++;
                int head = !i || parts[i - 1].kind != DV_TABLE || parts[i - 1].row != p->row - 1, cw = (pw - 28) / (cols ? cols : 1);
                for (int k = 0; k < cols; k++) { dv_cell(p->s, k, c, sizeof c); text(head ? JT_FACE_BOLD : JT_FACE_BODY, px + 14 + k * cw, y + 3, DARK, c); }
                rect(px + 14, y + 22, pw - 28, 1, LINE); tall = 24; break; }
            default: text(JT_FACE_BODY, x, y + 4, DARK, p->s); x += tw + 14;
            }
        }
        y += tall + 6;
        i = e;
    }
    rect(px + pw, TOP, W - px - pw, H - TOP, BG);   /* what ran past the paper's edge */
}
static void draw(void) {
    int W = (int)win.width, H = (int)win.height;
    editor(); screen();   /* a long typed line is painted over by the preview */
    rect(0, 0, W, TOP, DARK);
    for (int i = 0, x = 8; i < 4; x += button_w(i) + 6, i++) { rect(x, 4, button_w(i), 24, i == 0 && asking ? BLUE : PANEL); text(JT_FACE_BODY, x + 11, 8, INK, button_word[i]); }
    rect(0, H - 26, W, 26, DARK);
    if (asking) {
        text(JT_FACE_BOLD, 8, H - 21, GOLD, "Describe a screen: ");
        int x = 8 + jt_text_width(JT_FACE_BOLD, "Describe a screen: ");
        text(JT_FACE_BODY, x, H - 21, INK, ask); rect(x + jt_text_width(JT_FACE_BODY, ask), H - 22, 2, 17, GOLD);
    } else text(JT_FACE_BODY, 8, H - 21, note[0] ? GOLD : HINT, note[0] ? note : "[Button]  \"Input\"  [x] Check  (o) Radio  [v Select]  ---  # Title");
}

/* ---- what the buttons do ---- */
static void describe(void) {   /* the words are checked here; fetch() runs once "Drawing..." is on the screen */
    char path[129];
    asking = 0;
    if (!qn || pending) return;
    if (!dv_path(ask, path, sizeof path)) { put(note, 0, "That is too long. Say it in fewer words."); asking = 1; return; }
    put(note, 0, "Drawing..."); pending = 1;
}
static void fetch(void) {
    char path[129];
    static char got[DV_DOC] JT_DATA;
    pending = 0;
    dv_path(ask, path, sizeof path);
    int r = jt_http_get(path, got, DV_DOC - 1);
    say("davey: described ", r);
    if (r > 2 && got[0] == '#') {
        got[r] = 0;
        for (int i = 0; got[i]; i++) if (got[i] != '\n' && ((unsigned char)got[i] < 32 || (unsigned char)got[i] > 126)) got[i] = ' ';
        keep(); set_doc(got); templ = 0; note[0] = 0; qn = 0; ask[0] = 0;
    } else { put(note, 0, r == -429 ? "Too many in a minute. Try again shortly." : "No screen came back. Check the network, or say it another way."); }
}
static void press(int i) {
    note[0] = 0;
    if (i == 0) asking = !asking;
    else if (i == 1) { keep(); tmpl = (tmpl + 1) % 5; set_doc(dv_template[tmpl]); templ = 1; say("davey: template ", tmpl); }
    else if (i == 2) { int n = dv_art(doc, parts, art, sizeof art); if (n > 4096) n = 4096; int r = jt_clip_set(art, (unsigned)n); put(note, 0, r == n ? "Copied as text. Paste it anywhere." : "The clipboard would not take it."); say("davey: copied ", r); }
    else if (had) { swap_prev(); put(note, 0, "Took it back. Ctrl+Z again brings it again."); say("davey: undone ", len); }
}
static void paste(void) {
    static char clip[1024] JT_DATA;
    int n = jt_clip_get(clip, sizeof clip);
    for (int i = 0; i < n; i++) { char c = clip[i]; if (c == '\n' || (c >= 32 && c <= 126)) insert(c); }
}
static int key(int k) {   /* 0 when it did nothing */
    if (asking) {
        if (k == JT_KEY_ESC || k == '\t') asking = 0;
        else if (k == '\n' || k == JT_KEY_ENTER) describe();
        else if (k == 8) { if (qn) ask[--qn] = 0; }
        else if (k >= 32 && k <= 126 && qn < 110) { ask[qn++] = (char)k; ask[qn] = 0; }
        else return 0;
        return 1;
    }
    note[0] = 0;
    if (k == '\t') asking = 1;
    else if (k == JT_KEY_COPY) press(2);
    else if (k == JT_KEY_UNDO) press(3);
    else if (k == JT_KEY_PASTE) paste();
    else if (k == JT_KEY_SAVE) { dirty_file = 1; if (store() && !locked) put(note, 0, "Saved."); }
    else if (k == '\n' || k == JT_KEY_ENTER) insert('\n');
    else if (k == 8) { if (cur) rub(--cur); }
    else if (k == JT_KEY_DELETE) rub(cur);
    else if (k == JT_KEY_LEFT) { if (cur) cur--; }
    else if (k == JT_KEY_RIGHT) { if (cur < len) cur++; }
    else if (k == JT_KEY_UP) up_down(-1);
    else if (k == JT_KEY_DOWN) up_down(1);
    else if (k == JT_KEY_HOME) cur = start_of(cur);
    else if (k == JT_KEY_END) cur = end_of(cur);
    else if (k >= 32 && k <= 126) insert((char)k);
    else return 0;
    return 1;
}
static void click(int x, int y) {
    { char l[48]; int n = num(l, put(l, 0, "davey: click "), x); n = put(l, n, " "); n = num(l, n, y); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
    if (y < TOP) { for (int i = 0, at = 8; i < 4; at += button_w(i) + 6, i++) if (x >= at && x < at + button_w(i)) press(i); return; }
    if (x >= split()) {
        for (int i = 0; i < nbox; i++) if (x >= boxes[i].x && x < boxes[i].x + boxes[i].w && y >= boxes[i].y && y < boxes[i].y + boxes[i].h) {
            int at = boxes[i].at;
            if (at >= 0 && at < len) { doc[at] = doc[at] != ' ' ? ' ' : doc[at - 1] == '(' ? 'o' : 'x'; touched(); say("davey: ticked ", at); }
            return;
        }
        return;
    }
    int line = top_line + (y - TOP - 8) / LH, i = 0;
    while (line > 0 && end_of(i) < len) { i = end_of(i) + 1; line--; }
    int e = end_of(i); char l[256]; int n = 0;
    cur = i;
    while (cur < e && n < (int)sizeof l - 2) { l[n++] = doc[cur]; l[n] = 0; if (10 + jt_text_width(JT_FACE_BODY, l) > x + 3) break; cur++; }
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "davey: no window\n", 17); jt_exit(1); }
    load(); say("davey: open ", len); draw();
    unsigned flags = JT_POLL_PRESENT, edited = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags), again = 0;
        flags = 0;
        if (r == 1) {
            if (jt_window_resized(&ev, &win)) again = 1;
            else if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; click(ev.a, ev.b); again = 1; }
            else if (ev.kind == JT_EV_KEY) { if (ev.a == JT_KEY_ESC && !asking) break; again = key(ev.a); }
            edited = now();
        } else if (r != -11 /* -EAGAIN */) break;
        else if (dirty_file && !locked && now() - edited > 100) { if (!store()) { again = 1; edited = now(); } }
        if (!again && r != 1 && pending) { fetch(); again = 1; }
        if (again) { draw(); flags = JT_POLL_PRESENT; } else if (r != 1) jt_sched_yield();
    }
    store();
    jt_write(1, "davey: closed\n", 14);
    jt_exit(0);
}
