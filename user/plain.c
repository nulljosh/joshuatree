/* plain: a plain text editor, as a ring-3 program (30.44.0, the Pi).
 *
 * Joshua's Plain (plain.jaybulb.com): opens text, Markdown and code and saves it as it was. Files opens one here (e on an open
 * text file); with none it is a new page. The file is kept as its own bytes in one buffer: a tab, a \r or a letter the mono
 * face lacks is drawn as something else but never changed, and a file nobody typed in is never written.
 *   Ctrl or Cmd with S saves, N a new page, O goes to Files, F finds (Enter the next one; :120 goes to line 120),
 *   A C X V the usual, Z undoes the last run of typing and, again, brings it back.
 * Two quiet seconds save a page that has a name, as in Notes: the red dot ends an app without a word. A page with none asks for
 * one. A file past MAX or with a zero byte in it is refused, not cut.
 * Not here yet: the AI, a folder tree, Markdown preview, themes, replace.
 * tools/checks/arm64-plain-check.py edits files on a card and reads the card back. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"
#include "libjt/string.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define BAR   (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define PICK  (dark ? 0x00264A73u : 0x00CFE3FCu)
#define WORDC (dark ? 0x00FF8FA3u : 0x00A8174Bu)
#define STR   (dark ? 0x00F2B872u : 0x008A4600u)
#define NUMC  (dark ? 0x007FC4FFu : 0x000058B8u)
#define NOTE_ (dark ? 0x008FCB8Fu : 0x002F6B2Fu)

#define JT_KEY_OPEN 319   /* Ctrl or Cmd with O and F (arch/arm64/boot.c). Here, not in jtsys.h, which every app and picture is built from */
#define JT_KEY_FIND 320
#define JT_EV_RELOAD 6   /* user/notes.c: the desktop has new words for an app already open */
#define MAX (1 << 20)
#define CLIP 4096
#define TOP 34
#define FOOT 30
#define LH 18
#define CW JT_MONO_ADV
#define TAB 4
#define QUIET 200     /* hundredths of a second without a key before it saves */
#define PATH 63

enum { C_NONE, C_CODE, C_HASH, C_MARK };   /* no colour, // and block comments, # comments, Markdown */
enum { A_NO, A_FIND, A_NAME };             /* what the bar at the top is asking */

static struct jt_window_info win JT_DATA;
static char *buf JT_DATA, *was JT_DATA;    /* the page, and the page before the last run of typing */
static int n JT_DATA, was_n JT_DATA, was_at JT_DATA, run_ JT_DATA;   /* run_: 1 typing, 2 rubbing out, so far one undo */
static int at JT_DATA, anchor JT_DATA = -1, want JT_DATA = -1;       /* the caret, the other end of a selection, the column Up and Down keep */
static int top JT_DATA, left JT_DATA, dirty JT_DATA, kind JT_DATA, gut JT_DATA, ask JT_DATA, alen JT_DATA, leaving JT_DATA;
static unsigned touched JT_DATA;
static char path[PATH + 1] JT_DATA, answer[PATH + 1] JT_DATA, clip[CLIP] JT_DATA;
static const char *note JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int put(char *b, int k, const char *s) { while (*s) b[k++] = *s++; b[k] = 0; return k; }
static int num(char *b, int k, int v) { char t[12]; int i = 0; do t[i++] = (char)('0' + v % 10); while ((v /= 10)); while (i) b[k++] = t[--i]; b[k] = 0; return k; }
static void say(const char *a, const char *s, int v) { char l[128]; int k = put(l, 0, a); if (s) k = put(l, k, s); if (v >= 0) k = num(l, k, v); l[k++] = '\n'; jt_write(1, l, (unsigned)k); }
static unsigned ticks(void) { struct jt_tasks t; return jt_tasks(&t, 0) >= 0 ? t.ticks : 0; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int wordy(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

/* ---- lines and columns ---- */
static int bol(int o) { while (o && buf[o - 1] != '\n') o--; return o; }
static int eol(int o) { while (o < n && buf[o] != '\n') o++; return o; }
static int line_of(int o) { int l = 0; for (int i = 0; i < o; i++) l += buf[i] == '\n'; return l; }
static int start_of(int l) { int o = 0; while (l > 0 && o < n) if (buf[o++] == '\n') l--; return o; }
static int skip(int o) { o++; while (o < n && ((unsigned char)buf[o] & 0xC0) == 0x80) o++; return o; }   /* past one letter, all its bytes */
static int back(int o) { o--; while (o > 0 && ((unsigned char)buf[o] & 0xC0) == 0x80) o--; return o; }
static int wide(int o, int col) { return buf[o] == '\t' ? TAB - col % TAB : buf[o] == '\r' ? 0 : 1; }
static int col_of(int o) { int c = 0; for (int i = bol(o); i < o; i = skip(i)) c += wide(i, c); return c; }
static int at_col(int s, int col) { int c = 0; while (s < n && buf[s] != '\n') { int w = wide(s, c); if (c + w > col) break; c += w; s = skip(s); } if (s > 0 && s < n && buf[s] == '\n' && buf[s - 1] == '\r') s--; return s; }
static int rows(void) { return ((int)win.height - TOP - FOOT) / LH; }
static int cols(void) { return ((int)win.width - gut - 8) / CW; }
static void follow(void) {
    int l = line_of(at), c = col_of(at);
    if (l < top) top = l;
    if (l >= top + rows()) top = l - rows() + 1;
    if (c < left) left = c > 8 ? c - 8 : 0;
    if (c >= left + cols()) left = c - cols() + 8;
}

/* ---- changing it ---- */
static void remember(int kind_) { if (kind_ && kind_ == run_) return; memcpy(was, buf, (unsigned long)n); was_n = n; was_at = at; run_ = kind_; }
static int sel_a(void) { return anchor < at ? anchor : at; }
static int sel_b(void) { return anchor < at ? at : anchor; }
static int picked(void) { return anchor >= 0 && anchor != at; }
static void changed(void) { dirty = 1; touched = ticks(); note = 0; want = -1; anchor = -1; }
static void cut_out(int a, int b) { memmove(buf + a, buf + b, (unsigned long)(n - b)); n -= b - a; at = a; }
static void insert(const char *s, int k, int kind_) {
    int gone = picked() ? sel_b() - sel_a() : 0;
    if (n - gone + k > MAX) { note = "That is as long as a page gets here, 1 MB."; return; }
    remember(gone ? 0 : kind_);
    if (gone) cut_out(sel_a(), sel_b());
    memmove(buf + at + k, buf + at, (unsigned long)(n - at)); memcpy(buf + at, s, (unsigned long)k);
    n += k; at += k; changed();
}
static void rub(int a, int b) { if (a == b) return; remember(b - a > 4 ? 0 : 2); cut_out(a, b); changed(); }
static void undo(void) {
    if (was_n < 0) return;
    char *t = buf; buf = was; was = t;
    int k = n; n = was_n; was_n = k; k = at; at = was_at; was_at = k;
    changed(); run_ = 0; say("plain: undo ", 0, n);
}

/* ---- files ---- */
static int kind_of(const char *p) {
    static const char *const code[] = {"c", "h", "js", "mjs", "ts", "css", "jsn", "json", "cpp", "swi", "rs", "go", "kt", 0};
    static const char *const hash[] = {"py", "sh", "yml", "yam", "tom", "rb", "cfg", "conf", 0};
    const char *e = 0; char x[6]; int k = 0;
    for (; *p; p++) if (*p == '.') e = p + 1; else if (*p == '/') e = 0;
    if (!e) return C_NONE;
    for (; e[k] && k < 5; k++) x[k] = low(e[k]);
    x[k] = 0;
    if (!strcmp(x, "md") || !strcmp(x, "mar")) return C_MARK;
    for (int i = 0; code[i]; i++) if (!strcmp(x, code[i])) return C_CODE;
    for (int i = 0; hash[i]; i++) if (!strcmp(x, hash[i])) return C_HASH;
    return C_NONE;
}
static void fresh(void) { n = at = top = left = dirty = ask = leaving = 0; anchor = want = was_n = -1; run_ = 0; path[0] = 0; kind = C_NONE; note = 0; }
static int save(void) {
    if (!path[0]) { ask = A_NAME; alen = put(answer, 0, "DOCS/"); return 0; }
    if (!dirty) return 1;
    int r = jt_writefile(path, buf, (unsigned)n);
    say(r < 0 ? "plain: not saved " : "plain: saved ", path, r < 0 ? -1 : n);
    if (r < 0) { note = "Not saved. The card is missing, full or will not take that name."; touched = ticks(); return 0; }
    dirty = run_ = 0; return 1;
}
static void open_file(const char *p) {
    int k = jt_readfile(p, was, MAX + 1);   /* into the spare page, so a refusal leaves the one open alone */
    was_n = -1; run_ = 0;                   /* the spare was undo's */
    const char *no = k == -2 ? 0 : k < 0 ? "That file cannot be read." : k > MAX ? "That file is over 1 MB, too big for Plain." : 0;
    for (int i = 0; !no && i < k; i++) if (!was[i]) no = "That is not a text file.";
    if (no) { note = no; say("plain: refused ", p, -1); return; }
    fresh();
    if (k > 0) { memcpy(buf, was, (unsigned long)k); n = k; }
    strncpy(path, p, PATH); path[PATH] = 0; kind = kind_of(path);
    say("plain: opened ", path, -1); say("plain: bytes ", 0, n);
}
static void asked(void) {   /* the file Files wants open, now or while Plain already is */
    char a[PATH + 1]; int k = jt_args(a, sizeof a - 1);
    if (k <= 0) return;
    a[k] = 0;
    if (dirty && (!path[0] || !save())) { if (!path[0]) save(); note = "Name this page first, then open the other one again."; return; }
    open_file(a);
}

/* ---- the bar's questions ---- */
static void find(int from) {
    if (!alen) return;
    if (answer[0] == ':') { int l = 0; for (int i = 1; i < alen && l < 9999999; i++) if (answer[i] >= '0' && answer[i] <= '9') l = l * 10 + answer[i] - '0'; at = start_of(l ? l - 1 : 0); anchor = -1; return; }
    for (int i = 0; i <= n; i++) {   /* once round the page */
        int o = (from + i) % (n + 1), k = 0;
        while (k < alen && o + k < n && low(buf[o + k]) == low(answer[k])) k++;
        if (k == alen) { anchor = o; at = o + alen; note = 0; say("plain: found ", 0, o); return; }
    }
    note = "Not found."; say("plain: found none", 0, -1);
}
static int ask_key(int k) {   /* 1 when the bar took it */
    int enter = k == '\n' || k == JT_KEY_ENTER;
    if (k == JT_KEY_ESC) { ask = A_NO; note = 0; if (leaving) return 2; }
    else if (k == '\b' || k == 127) { if (alen) answer[--alen] = 0; if (ask == A_FIND) { if (picked()) at = sel_a(); find(at); } }
    else if (k >= 32 && k <= 126) {
        if (alen < PATH) { answer[alen++] = (char)k; answer[alen] = 0; }
        if (ask == A_FIND) find(picked() ? sel_a() : at);
    } else if (enter && ask == A_FIND) { if (answer[0] == ':') ask = A_NO; else find(at); }
    else if (enter) {
        static char had[1] JT_DATA;
        if (!alen || answer[alen - 1] == '/') return 1;
        if (jt_readfile(answer, had, 1) > 0) { note = "There is a file by that name already."; return 1; }
        strcpy(path, answer); kind = kind_of(path); dirty = 1; ask = A_NO;
        if (!save()) { path[0] = 0; kind = C_NONE; } else if (leaving) return 2;
        leaving = 0;
    } else return 0;
    return 1;
}

/* ---- drawing ---- */
static int keyword(const char *s, int k) {
    static const char list[] = " if else for while do return break continue switch case default struct enum typedef static const void int char unsigned long short float double sizeof extern inline"
        " def class import from as in is not and or pass lambda with try except finally raise yield None True False elif"
        " function var let new this null true false async await export extends throw catch typeof fi then done esac echo local ";
    for (const char *p = list; *p; p++) if (*p == ' ') { int i = 0; while (i < k && p[1 + i] == s[i]) i++; if (i == k && p[1 + k] == ' ') return 1; }
    return 0;
}
/* The colours of one line, a byte each into c; in: inside a block comment. Returns whether the next line starts in one. */
static int colours(int a, int b, unsigned char *c, int cap, int in) {
    enum { P, W, S, N, R };
    int i = a;
    #define SET(o, v) do { if ((o) - a < cap) c[(o) - a] = (v); } while (0)
    if (kind == C_MARK) {
        int h = a < b && (buf[a] == '#' || buf[a] == '>'), tick = 0;
        for (; i < b; i++) { if (buf[i] == '`') tick = !tick; SET(i, h ? (buf[a] == '#' ? W : R) : tick || buf[i] == '`' ? S : P); }
        return 0;
    }
    while (i < b) {
        char ch = buf[i];
        if (in || (kind == C_CODE && ch == '/' && i + 1 < b && buf[i + 1] == '*')) {
            if (!in) { SET(i, R); SET(i + 1, R); i += 2; in = 1; }
            while (i < b && in) { if (buf[i] == '*' && i + 1 < b && buf[i + 1] == '/') { SET(i, R); i++; in = 0; } SET(i, R); i++; }
        } else if ((kind == C_CODE && ch == '/' && i + 1 < b && buf[i + 1] == '/') || (kind == C_HASH && ch == '#')) { for (; i < b; i++) SET(i, R); }
        else if (kind != C_NONE && (ch == '"' || ch == '\'')) { SET(i, S); i++; while (i < b && buf[i] != ch) { if (buf[i] == '\\' && i + 1 < b) { SET(i, S); i++; } SET(i, S); i++; } if (i < b) { SET(i, S); i++; } }
        else if (wordy(ch)) {
            int s = i; while (i < b && wordy(buf[i])) i++;
            int v = kind == C_NONE ? P : ch >= '0' && ch <= '9' ? N : keyword(buf + s, i - s) ? W : P;
            for (; s < i; s++) SET(s, v);
        } else { SET(i, P); i++; }
    }
    #undef SET
    return in;
}
static int comment_at(int o) {   /* ponytail: strings are not looked at, so a quoted slash-star colours what follows it */
    int in = 0;
    if (kind == C_CODE) for (int i = 0; i + 1 < o; i++) { if (!in && buf[i] == '/' && buf[i + 1] == '*') { in = 1; i++; } else if (in && buf[i] == '*' && buf[i + 1] == '/') { in = 0; i++; } }
    return in;
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, lines = 1 + line_of(n), digits = 1, here = line_of(at);
    for (int v = lines; v >= 10; v /= 10) digits++;
    gut = (digits < 3 ? 3 : digits) * CW + 20;
    if (top > lines - 1) top = lines - 1;
    rect(0, 0, W, H, BG); rect(0, 0, W, TOP, BAR); rect(0, TOP - 1, W, 1, RULE);
    char b[160];
    if (ask) {
        int x = jt_text_draw(&win, JT_FACE_BOLD, 12, 8, INK, ask == A_FIND ? "Find" : "Save as");
        x = jt_text_draw(&win, JT_FACE_BODY, x + 12, 8, INK, answer); rect(x + 1, 8, 2, 18, jt_accent());
    } else {
        int k = put(b, 0, path[0] ? path : "New page"); if (dirty) put(b, k, " *");
        jt_text_draw(&win, JT_FACE_BOLD, 12, 8, INK, b);
    }
    static unsigned char col[1024] JT_DATA;
    int o = start_of(top), in = comment_at(o), a = picked() ? sel_a() : -1, z = picked() ? sel_b() : -1;
    for (int r = 0; r < rows() && top + r < lines; r++) {
        int y = TOP + 4 + r * LH, e = eol(o), c = 0, w = jt_mono_height();
        num(b, 0, top + r + 1);
        jt_mono_draw(&win, gut - 10 - (int)strlen(b) * CW, y, top + r == here ? INK : HINT, b);
        in = colours(o, e, col, (int)sizeof col, in);
        char t[256]; int tn = 0, tx = 0; unsigned tc = INK;
        for (int i = o; ; ) {
            int x = gut + (c - left) * CW, end = i >= e;
            if (i == at && c >= left) rect(x - 1, y - 1, 2, w + 1, jt_accent());
            if (end) { if (i >= a && i < z && c >= left) rect(x, y - 1, CW / 2, w + 1, PICK); }
            unsigned h = end ? tc : i - o >= (int)sizeof col ? INK : col[i - o] == 1 ? WORDC : col[i - o] == 2 ? STR : col[i - o] == 3 ? NUMC : col[i - o] == 4 ? NOTE_ : INK;
            int wd = end ? 0 : wide(i, c), on = !end && c >= left && x < W;
            if (tn && (end || h != tc || !on || buf[i] == '\t' || buf[i] == '\r' || tn >= 250)) { t[tn] = 0; jt_mono_draw(&win, tx, y, tc, t); tn = 0; }
            if (end || x >= W) break;
            if (on && i >= a && i < z) rect(x, y - 1, wd * CW, w + 1, PICK);
            if (on && buf[i] != '\t' && buf[i] != '\r') { if (!tn) { tx = x; tc = h; } t[tn++] = buf[i] >= 32 && buf[i] < 127 ? buf[i] : '?'; }
            c += wd; i = skip(i);
        }
        o = e < n ? e + 1 : n;
    }
    rect(0, H - FOOT, W, FOOT, BAR); rect(0, H - FOOT, W, 1, RULE);
    int k = put(b, 0, "Ln "); k = num(b, k, here + 1); k = put(b, k, ", Col "); k = num(b, k, col_of(at) + 1); k = put(b, k, "   "); k = num(b, k, lines); put(b, k, lines == 1 ? " line" : " lines");
    int rw = jt_text_width(JT_FACE_BODY, b); jt_text_draw(&win, JT_FACE_BODY, W - rw - 12, H - 24, HINT, b);
    char f[96];
    const char *say_ = note ? note : ask == A_FIND ? "enter the next one   :120 goes to a line   esc done" : ask == A_NAME ? (leaving ? "enter saves it   esc closes without saving" : "enter saves it   esc not now")
        : "ctrl with S saves   F finds   O opens Files   N new page   Z undoes   esc closes";
    jt_text_draw(&win, JT_FACE_BODY, 12, H - 24, note ? INK : HINT, jt_text_hints(JT_FACE_BODY, say_, W - rw - 40, f));
}

/* ---- keys and the pointer ---- */
static void go(int o, int keep) { if (keep && anchor < 0) anchor = at; else if (!keep) anchor = -1; at = o; run_ = 0; }
static void up_down(int d, int keep) {
    int l = line_of(at) + d, c = want >= 0 ? want : col_of(at), last = line_of(n);
    go(l < 0 ? 0 : l > last ? n : at_col(start_of(l), c), keep); want = c;
}
static int key(int k) {   /* 1 changed something to draw, 2 close */
    note = 0;
    if (k != JT_KEY_UP && k != JT_KEY_DOWN && k != JT_KEY_SUP && k != JT_KEY_SDOWN) want = -1;
    if (k == JT_KEY_ESC) {
        if (picked()) { anchor = -1; return 1; }
        if (!dirty || (!path[0] && !n)) return 2;
        leaving = !path[0]; return save() ? 2 : 1;
    }
    if (k == JT_KEY_SAVE) save();
    else if (k == JT_KEY_NEW) { if (!dirty || !n || (path[0] && save())) fresh(); else save(); }
    else if (k == JT_KEY_OPEN) { if (jt_launch("finder") < 0) note = "Files did not open."; }
    else if (k == JT_KEY_FIND) { ask = A_FIND; alen = 0; answer[0] = 0; anchor = -1; }
    else if (k == JT_KEY_UNDO) undo();
    else if (k == JT_KEY_SELALL) { anchor = 0; at = n; }
    else if (k == JT_KEY_COPY || k == JT_KEY_CUT) {   /* the selection, or the line when there is none, as Notes does */
        int a = picked() ? sel_a() : bol(at), b = picked() ? sel_b() : eol(at) + (eol(at) < n);
        if (b - a > CLIP) { note = "The clipboard holds 4 KB. Pick less."; return 1; }
        if (b > a && jt_clip_set(buf + a, (unsigned)(b - a)) >= 0 && k == JT_KEY_CUT) { remember(0); cut_out(a, b); changed(); }
    } else if (k == JT_KEY_PASTE) { int m = jt_clip_get(clip, CLIP); if (m > 0) { int z = 0; for (int i = 0; i < m; i++) z |= !clip[i]; if (!z) insert(clip, m, 0); } }
    else if (k == JT_KEY_LEFT) go(picked() ? sel_a() : at ? back(at) : 0, 0);
    else if (k == JT_KEY_RIGHT) go(picked() ? sel_b() : at < n ? skip(at) : n, 0);
    else if (k == JT_KEY_SLEFT) go(at ? back(at) : 0, 1);
    else if (k == JT_KEY_SRIGHT) go(at < n ? skip(at) : n, 1);
    else if (k == JT_KEY_UP || k == JT_KEY_SUP) up_down(-1, k == JT_KEY_SUP);
    else if (k == JT_KEY_DOWN || k == JT_KEY_SDOWN) up_down(1, k == JT_KEY_SDOWN);
    else if (k == JT_KEY_HOME) go(bol(at), 0);
    else if (k == JT_KEY_END) go(eol(at), 0);
    else if (k == '\b' || k == 127) { if (picked()) rub(sel_a(), sel_b()); else if (at) rub(back(at), at); }
    else if (k == JT_KEY_DELETE) { if (picked()) rub(sel_a(), sel_b()); else if (at < n) rub(at, skip(at)); }
    else if (k == '\n' || k == JT_KEY_ENTER) {   /* the new line starts where this one did, and ends as the file's lines do */
        char t[66]; int m = 0, s = bol(picked() ? sel_a() : at), e = eol(0);
        if (e > 0 && e < n && buf[e - 1] == '\r') t[m++] = '\r';
        t[m++] = '\n';
        while (m < 66 && s < at && (buf[s] == ' ' || buf[s] == '\t')) t[m++] = buf[s++];
        insert(t, m, 0);
    } else if (k == '\t' || (k >= 32 && k <= 126)) { char c = (char)k; insert(&c, 1, 1); }
    else return 0;
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "plain: no window\n", 17); jt_exit(1); }
    buf = malloc(MAX + 1); was = malloc(MAX + 1);
    if (!buf || !was) { jt_write(2, "plain: no memory\n", 17); jt_exit(1); }
    fresh(); asked(); draw();
    unsigned flags = JT_POLL_PRESENT;
    int stale = 0;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN: nothing waits, so one drawing for all the keys before it */
            if (dirty && path[0] && !ask && ticks() - touched >= QUIET) { save(); stale = 1; }
            if (stale || jt_dark() != dark) { stale = 0; draw(); flags = JT_POLL_PRESENT; continue; }
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        int got = 0;
        if (ev.kind == JT_EV_KEY) { got = ask ? ask_key(ev.a) : 0; if (!got) { got = key(ev.a); } if (got == 1) follow(); }
        else if (ev.kind == JT_EV_WHEEL) { top += ev.a > 0 ? -3 : 3; if (top < 0) top = 0; got = 1; }
        else if (ev.kind == JT_EV_CLICK || ev.kind == JT_EV_DRAG) {
            if (ev.kind == JT_EV_CLICK && jt_click_out(&ev, &win)) got = 2;
            else if (ev.b >= TOP && ev.b < (int)win.height - FOOT) {
                int c = (ev.a - gut + CW / 2) / CW + left, l = top + (ev.b - TOP - 4) / LH;
                go(at_col(start_of(l), c < 0 ? 0 : c), ev.kind == JT_EV_DRAG); want = -1; got = 1;
            }
        } else if (ev.kind == JT_EV_RELOAD) { asked(); got = 1; }   /* Files has another file for it */
        if (got == 2) break;
        stale |= got;
    }
    jt_write(1, "plain: closed\n", 14);
    jt_exit(0);
}
