/* console.c: cut out of main.c (the god-file split). The boot log on the screen: the Console and the Terminal panes, their scrollback, and the text grid. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "theme.h"   /* 18.13.0: the band and hint ink of the Terminal's title */
/* ---- The boot log on the screen. Everything the kernel prints over the UART is also kept in a small buffer and drawn
   into the window, so a first boot with the monitor plugged in shows what happened even if the serial cable is wrong.
   Lines printed before the screen exists are replayed once it does. When the window fills, it is wiped and the newest
   half page is redrawn at the top, so the last lines printed are always the ones on screen. A USB or virtio keyboard
   scrolls it: Page Up and Page Down by half a page, Home to the first line, End to the newest. The title bar says which
   lines are shown, and a pinned row under the text keeps the latest wifi and usb status in view wherever you are. ---- */
#include "../../drivers/vgafont.h"
#include "utf8.h"   /* 6.78.1: console_putc folds UTF-8 */
const unsigned char *const vgafont = vgafont_glyphs;   /* crash.c draws the panel with it: one copy of the table */
unsigned wall_get(void);   /* wall.c: the wallpaper colour, 0x00RRGGBB (Settings changes it) */
int wall_paint(unsigned *fb, unsigned pitch, int w, int h, int swap);   /* arch/arm64/wall.c: the flat Navy wallpaper */
#define MENUBAR_H 26             /* docs/ARCHITECTURE.md: GUI_MENUBAR_H, on the 960x540 grid */
#define MENUBAR_RULE 0x00BDB8B0  /* docs/ARCHITECTURE.md: MENUBAR_RULE */
int text_init(void);   /* arch/arm64/text.c: the DejaVu faces through drivers/ttf.c */
int text_draw(int which, const char *s, int x, int baseline, int px10, unsigned fg, unsigned *fb, unsigned pitch, int w, int h);
int text_width(int which, const char *s, int px10);
int text_selftest(int px10, int *w, int *h, int *adv);
int text_ok;     /* smooth text is up */
unsigned fb_color(unsigned c) { return fb_swap ? (c & 0xFF00FF00u) | (c >> 16 & 0xFF) | (c & 0xFF) << 16 : c; }
struct pane con_p, terminals[2], *cp = &con_p;
unsigned term_index;
#define term_p terminals[term_index]
int con_wx, con_wy, con_ww;
int con_live;    /* the framebuffer is up: draw as we go */
int con_back;    /* 30.0.0: a pane was open when Blackcomb, the Clock or Brick took its place, so closing them brings it back; else the desktop is left bare */
int calc_live, calc_front;   /* slice 5: the Calculator is open; calc_front, it is on top and has the keys, so the pane behind it only keeps its text */
int app_front;               /* M3c part 2: the same for an EL0 app's window (never open with the Calculator) */
int con_x, con_y, con_cw, con_ch, con_base, con_cols, con_rows, con_px10;
static int con_vga;     /* 0: DejaVu Sans Mono; n: the 8x16 VGA font drawn n times its size */
int mono_w, mono_h, mono_adv, mono_ok;   /* the 'M' self-test, kept for the diagnostic line */
int ask_tui(void);   /* ask.c: the chat view (`sam` alone) has the Terminal window */
void con_fit(void);   /* pointer.c */
static int stage_live(void);   /* below: the chat view with her picture behind it */
static unsigned stage_ink(void);
static void stage_rect(int x, int y, int w, int h);
static int st_px10, st_words;   /* her words' size; 0 when Tree Sans did not load and the Terminal's letters stand in */
static void con_glyph(unsigned col, unsigned row, char c) {
    unsigned ink = stage_live() ? stage_ink() : CON_FG;
    int x = con_x + (int)col * con_cw, y = con_y + (int)row * con_ch;
    if (!con_vga) {
        char b[2] = { c, 0 };
        text_draw(0, b, x, y + con_base, con_px10, fb_color(ink), fb, fb_pitch, (int)fb_w, (int)fb_h);
    } else if (c >= VGAFONT_FIRST && c <= VGAFONT_LAST) {   /* integer only: no rasterizer, no floating point */
        const unsigned char *g = vgafont_glyphs + (c - VGAFONT_FIRST) * 16;
        unsigned px = fb_color(ink);
        for (int gy = 0; gy < 16; gy++)
            for (int gx = 0; gx < 8; gx++)
                if (g[gy] & (0x80 >> gx))
                    for (int a = 0; a < con_vga; a++)
                        for (int b = 0; b < con_vga; b++) fb[(unsigned)(y + gy * con_vga + a) * fb_pitch + (unsigned)(x + gx * con_vga + b)] = px;
    }
    fb_flush(x - 4, y, con_cw + 8, con_ch);   /* a few pixels spare: a smooth glyph can lean past its cell */
}
void con_wipe(void) {
    fb_rect(con_x, con_y, con_cols * con_cw, con_rows * con_ch, CON_BG);
    fb_flush(con_x - 4, con_y, con_cols * con_cw + 8, con_rows * con_ch);
    cp->col = cp->row = 0;
}
static int con_replaying;
void con_draw(unsigned i);
static void con_scroll(unsigned end) {   /* the window is full: wipe it and redraw the newest half page from the log */
    con_wipe();
    if (con_replaying) return;
    unsigned start = end; int nl = 0;
    while (start > 0) { if (cp->log[start - 1] == '\n' && ++nl > con_rows / 2) break; start--; }
    cp->anchor = start;
    con_replaying = 1;
    for (unsigned k = start; k < end; k++) con_draw(k);
    con_replaying = 0;
}
void con_draw(unsigned i) {   /* draws cp->log[i]; a newline only moves the cursor, the next character scrolls */
    char c = cp->log[i];
    if (c == '\r') return;
    if (c == '\n') { cp->col = 0; cp->row++; return; }
    if (cp->col >= (unsigned)con_cols) { cp->col = 0; cp->row++; }
    if (cp->row >= (unsigned)con_rows) {
        con_scroll(i);
        if (cp->col >= (unsigned)con_cols) { cp->col = 0; cp->row++; }
        if (cp->row >= (unsigned)con_rows) con_wipe();
    }
    con_glyph(cp->col++, cp->row, c);
}
unsigned con_nlines(void) {   /* lines in the log, a last line still being written counts */
    unsigned n = 0;
    for (unsigned i = 0; i < cp->len; i++) if (cp->log[i] == '\n') n++;
    return n + (cp->len && cp->log[cp->len - 1] != '\n');
}
unsigned con_line_off(unsigned line) {   /* where line n starts in the log */
    unsigned i = 0;
    while (line && i < cp->len) { if (cp->log[i++] == '\n') line--; }
    return i;
}
static unsigned con_off_line(unsigned off) { unsigned n = 0; for (unsigned i = 0; i < off && i < cp->len; i++) if (cp->log[i] == '\n') n++; return n; }
extern unsigned int gui_band; extern int ui_theme;
#define CON_TITLE_BG  gui_band   /* the window frame's title band (gui_draw_window_frame); 18.13.0: the theme's */
#define CON_HINT_INK  (jt_themes[theme_clamp(ui_theme)].hint)   /* secondary grey ink on it; Light's is 0x0075726E */
static void con_text(const char *s, int right, int y) {   /* a short grey string, right edge at x = right, vertically in the title band */
    int px = sc(110);
    if (text_ok) { text_draw(1, s, right - text_width(1, s, px), y + sc(20), px, fb_color(CON_HINT_INK), fb, fb_pitch, (int)fb_w, (int)fb_h); return; }
    int n = 0; while (s[n]) n++;
    int x = right - n * 8 * con_vga; y += (sc(28) - 16 * con_vga) / 2;
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c < VGAFONT_FIRST || c > VGAFONT_LAST) continue;
        const unsigned char *g = vgafont_glyphs + (c - VGAFONT_FIRST) * 16;
        for (int gy = 0; gy < 16; gy++) for (int gx = 0; gx < 8; gx++) if (g[gy] & (0x80 >> gx))
            for (int a = 0; a < con_vga; a++) for (int b = 0; b < con_vga; b++)
                fb[(unsigned)(y + gy * con_vga + a) * fb_pitch + (unsigned)(x + (i * 8 + gx) * con_vga + b)] = fb_color(CON_HINT_INK);
    }
}
void con_hint(void) {   /* the title bar's "lines 12-27 of 61": a photo says which part of the log it shows */
    unsigned total = con_nlines(), first = cp->scrolled ? cp->vtop : con_off_line(cp->anchor), last = cp->scrolled ? cp->vlast : total;
    char b[40]; int n = 0;
    for (const char *t = "lines "; *t; ) b[n++] = *t++;
    unsigned v[3] = { first + 1, last, total };
    for (int k = 0; k < 3; k++) {
        char d[12]; int m = 0; unsigned x = v[k];
        do { d[m++] = (char)('0' + x % 10); x /= 10; } while (x);
        while (m) b[n++] = d[--m];
        if (k == 0) b[n++] = '-'; else if (k == 1) { b[n++] = ' '; b[n++] = 'o'; b[n++] = 'f'; b[n++] = ' '; }
    }
    b[n] = 0;
    /* right of the centred title and left of the rounded corner, above the hairline: only the band's flat cream */
    int x0 = con_wx + con_ww / 2 + sc(40), y0 = con_wy + sc(3), w = con_ww / 2 - sc(60), h = sc(24);
    fb_rect(x0, y0, w, h, CON_TITLE_BG);
    con_text(b, x0 + w - sc(4), con_wy);
    fb_flush(x0, y0, w, h);
}
static int con_is_status(const char *l, unsigned n) {   /* wifi and usb lines that report a failure; no news is good news */
    int bad = 0; for (unsigned i = 0; i + 4 <= n; i++) if (l[i] == 'F' && l[i + 1] == 'A' && l[i + 2] == 'I' && l[i + 3] == 'L') bad = 1;
    if (!bad) return 0;
    if (n >= 4 && l[0] == 'w' && l[1] == 'i' && l[2] == 'f' && l[3] == 'i') return 1;
    if (n >= 4 && l[0] == 'u' && l[1] == 's' && l[2] == 'b' && l[3] == ' ') return !(n >= 8 && l[4] == 'k' && l[5] == 'e' && l[6] == 'y' && l[7] == ' ');
    return 0;
}
void con_summary(void) {   /* the row under the text: the newest wifi and usb line, cut to fit, whatever is scrolled into view */
    if (cp != &con_p) return;   /* the Console's own row: the Terminal has its prompt there */
    unsigned wo = 0, wn = 0, uo = 0, un = 0;
    for (unsigned i = 0; i < con_p.len; ) {
        unsigned e = i; while (e < con_p.len && con_p.log[e] != '\n') e++;
        if (con_is_status(con_p.log + i, e - i)) { if (con_p.log[i] == 'w') { wo = i; wn = e - i; } else { uo = i; un = e - i; } }
        i = e + 1;
    }
    unsigned cols = (unsigned)con_cols > 90 ? 90 : (unsigned)con_cols, half = cols > 4 ? (cols - 3) / 2 : 1;
    char b[96]; unsigned n = 0;
    for (int part = 0; part < 2; part++) {
        const char *l = part ? con_p.log + uo : con_p.log + wo, *none = part ? "usb -" : "wifi -"; unsigned ln = part ? un : wn;
        unsigned start = n;
        if (!ln) { l = none; (void)l; ln = 0; }
        for (unsigned i = 0; i < ln && n - start < half; i++) b[n++] = (l[i] >= 32 && l[i] < 127) ? l[i] : '?';
        if (!part) { while (n - start < half) b[n++] = ' '; b[n++] = '|'; b[n++] = ' '; }
    }
    if (!wn && !un) n = 0;   /* nothing broke: an empty row */
    int y = con_y + con_rows * con_ch;
    fb_rect(con_x, y, con_cols * con_cw, con_ch, CON_BG);
    fb_flush(con_x - 4, y, con_cols * con_cw + 8, con_ch);
    for (unsigned i = 0; i < n; i++) if (b[i] != ' ') con_glyph(i, (unsigned)con_rows, b[i]);
}
static int con_render(unsigned top) {   /* draws the window from line `top` down; 1 if the end of the log fits */
    unsigned nl = con_nlines(), line = top, last = top;
    con_wipe();
    for (unsigned k = con_line_off(top); k < cp->len; k++) {
        char c = cp->log[k];
        if (c == '\r') continue;
        if (c == '\n') {
            cp->col = 0; cp->row++; line++;
            if (cp->row >= (unsigned)con_rows) { cp->vlast = last + 1; return 0; }
            last = line; continue;
        }
        if (cp->col >= (unsigned)con_cols) { cp->col = 0; cp->row++; }
        if (cp->row >= (unsigned)con_rows) { cp->vlast = last + 1; return 0; }
        con_glyph(cp->col++, cp->row, c);
        last = line;
    }
    cp->vlast = last < nl ? last + 1 : nl;
    return 1;
}
static void con_follow(void) {   /* End: back to the newest, the same picture the streaming draw would have made */
    if (!cp->scrolled) return;
    cp->scrolled = 0;
    con_wipe();
    for (unsigned k = cp->anchor; k < cp->len; k++) con_draw(k);
}
void ask_tui_scroll(unsigned code);
int con_key(unsigned code, unsigned value) {   /* Page Up 104, Page Down 109, Home 102, End 107: 1 if the console took the key */
    if (code != 104 && code != 109 && code != 102 && code != 107) return 0;
    if (ask_tui()) { if (value) ask_tui_scroll(code); return 1; }   /* the chat view scrolls its own history, not the pane's log */
    if (!con_live || !value || calc_front || app_front) return 1;
    unsigned half = (unsigned)con_rows / 2 ? (unsigned)con_rows / 2 : 1, nl = con_nlines();
    if (code == 104 || code == 102) {
        unsigned cur = cp->scrolled ? cp->vtop : con_off_line(cp->anchor);
        cp->vtop = code == 102 ? 0 : cur > half ? cur - half : 0;
        cp->scrolled = 1;
        con_render(cp->vtop);
    } else if (code == 109 && cp->scrolled) {
        cp->vtop += half; if (cp->vtop >= nl) cp->vtop = nl ? nl - 1 : 0;
        if (con_render(cp->vtop)) con_follow(); /* the end of the log is in view: follow again */
    } else if (code == 107) con_follow();
    con_hint();
    return 1;
}
void con_wheel(int v) {   /* 26.27.0: three lines a notch, up is positive; at either end nothing is drawn */
    if (ask_tui()) { ask_tui_scroll(v > 0 ? 104 : 109); return; }
    if (!con_live) return;
    unsigned by = (unsigned)(v > 0 ? v : -v) * 3, nl = con_nlines();
    if (v > 0) {
        unsigned cur = cp->scrolled ? cp->vtop : con_off_line(cp->anchor);
        if (!cur) return;
        cp->vtop = cur > by ? cur - by : 0; cp->scrolled = 1; con_render(cp->vtop);
    } else {
        if (!cp->scrolled) return;
        cp->vtop += by; if (cp->vtop >= nl) cp->vtop = nl ? nl - 1 : 0;
        if (con_render(cp->vtop)) con_follow();
    }
    con_hint();
#if !defined(PI_BUILD) || defined(SCREEN_SELFTEST)
    con_quiet = 1; uart_puts("lines from "); uart_dec((cp->scrolled ? cp->vtop : con_off_line(cp->anchor)) + 1); uart_putc('\n');
#endif
}
int cur_hold(void);           /* slice 4, below: take the pointer's arrow off the Console while it draws */
void cur_release(int held);   /* ...and put it back */
static void pane_putc(struct pane *p, char c) {
    if (p->len == LOG_MAX) {   /* full: forget the older half, up to a line end */
        unsigned drop = LOG_MAX / 2, gone = 0;
        while (drop < p->len && p->log[drop - 1] != '\n') drop++;
        for (unsigned i = 0; i < drop; i++) if (p->log[i] == '\n') gone++;
        for (unsigned i = drop; i < p->len; i++) p->log[i - drop] = p->log[i];
        p->len -= drop;
        p->anchor = p->anchor > drop ? p->anchor - drop : 0;
        p->vtop = p->vtop > gone ? p->vtop - gone : 0; p->vlast = p->vlast > gone ? p->vlast - gone : 0;
    }
    p->log[p->len++] = c;
    if (!con_live || p != cp || calc_front || app_front) return;   /* a window that is closed or behind only keeps its text */
    int held = cur_hold();
    unsigned was = cp->anchor;
    if (!cp->scrolled) con_draw(cp->len - 1);
    if (c == '\n' || cp->anchor != was) {
        unsigned e = cp->len - 1, s = e; while (s > 0 && cp->log[s - 1] != '\n') s--;
        if (c == '\n' && con_is_status(cp->log + s, e - s)) con_summary();
        con_hint();
    }
    cur_release(held);
}
void console_putc(char c) {   /* 6.78.1: UTF-8 folded to one Latin-1 cell a character (utf8.h) */
    static unsigned st;
    int b = utf8_fold(&st, (unsigned char)c);
    if (b >= 0) pane_putc(con_to_term ? &term_p : &con_p, (char)b);
}
/* The console's type. DejaVu Sans Mono at the screen's scale, unless a quick test of the rasterizer says no: then the
   8x16 VGA font at a whole-number scale (2x on a 1080p screen), which needs nothing but integer stores. */
static int grid_cw, grid_ch;   /* the Terminal's cell, kept while the chat view has its own; 0: it is in use */
void con_place(int win_x, int win_y, int win_w, int win_h) {   /* where the grid sits and how many columns and rows fit the window, for the font already chosen */
    if (grid_cw) { con_cw = grid_cw; con_ch = grid_ch; grid_cw = 0; }
    con_wx = win_x; con_wy = win_y; con_ww = win_w;
    con_x = win_x + sc(8); con_y = win_y + sc(32);
    con_cols = (win_w - sc(12)) / con_cw;
    con_rows = (win_h - sc(46)) / con_ch - 1;   /* then one row: the Console's wifi and usb status, or the Terminal's ask> prompt */
}
void con_layout(int win_x, int win_y, int win_w, int win_h) {
    con_px10 = sc(133); grid_cw = 0;
    mono_ok = text_ok && text_selftest(con_px10, &mono_w, &mono_h, &mono_adv);
    if (mono_ok) { con_vga = 0; con_cw = mono_adv; con_ch = sc(16); con_base = sc(12); }
    else {
        con_vga = ((int)fb_h * 10 / 600 + 5) / 10;
        if (con_vga < 1) con_vga = 1;
        con_cw = 8 * con_vga; con_ch = 16 * con_vga; con_base = 0;
    }
    con_place(win_x, win_y, win_w, win_h);
}
const char *ask_prompt(void);   /* ask.c: "joshua@tree % " */
/* The Terminal's bottom row: the prompt and the line being typed (ask.c), its tail when it is longer than the row, then a cursor. */
void con_clear(void) {         /* /clear: the Terminal's window empties, its text stays in the scrollback */
    if (!con_live || calc_front || app_front || ask_tui()) return;
    int held = cur_hold();
    con_wipe(); cp->anchor = cp->len; cp->scrolled = 0; con_hint();
    cur_release(held);
}
static void con_bare(int y) {   /* one row with nothing on it: the paper, or her picture behind the chat view */
    if (stage_live()) { stage_rect(con_x - 4, y, (st_px10 ? st_words : con_cols * con_cw) + 8, con_ch); return; }
    fb_rect(con_x, y, con_cols * con_cw, con_ch, CON_BG);
    fb_flush(con_x - 4, y, con_cols * con_cw + 8, con_ch);
}
static void con_input_row(const char *p, const char *s, unsigned n) {   /* the bottom row: a prompt, the line being typed (its tail when long), a cursor */
    if (!con_live || calc_front || app_front || cp != &term_p) return;
    int held = cur_hold();
    unsigned plen = 0; while (p[plen]) plen++;
    unsigned row = (unsigned)con_rows, cols = (unsigned)con_cols, room = cols > plen + 2 ? cols - plen - 1 : 1;
    int y = con_y + (int)row * con_ch;
    con_bare(y);
    unsigned col = 0;
    for (; *p; p++) con_glyph(col++, row, *p);
    if (n > room) { s += n - room; n = room; }
    for (unsigned i = 0; i < n; i++, col++) if (s[i] != ' ') con_glyph(col, row, s[i]);
    con_glyph(col, row, '_');
    cur_release(held);
}
void con_prompt(const char *s, unsigned n) { con_input_row(ask_prompt(), s, n); }
/* The chat view (ask.c, `sam` alone) takes the Terminal window over. The pane's log is not touched while it is up and is
   drawn again on the way out. Rows are kept in a shadow so a new line repaints only the rows that changed. */
#define TUI_ROWS 96
#define TUI_COLS 128
static char tui_shadow[TUI_ROWS][TUI_COLS];
int tui_face_rows;   /* the chat view's face takes the top rows (con_tui_begin), 0 when the window is short or the view is closed */
int con_rows_total(void) { return con_live && fb && cp == &term_p && !calc_front && !app_front ? con_rows - tui_face_rows : 0; }   /* text rows above the input row; 0 with no window to draw in */
#include "face_art.h"
#include "face_warp.h"
void tui_log(const char *s);   /* below: a line to the UART only */
#include "../../drivers/jpeg.h"
/* The chat view's face (5.0, "Samantha is the interface"): her portrait (face_art.h), and since 30.18.0 her own lips, jaw and
   lids moved on it (face_warp.h): open as far as her voice is loud at that moment (ask.c voice_level, from the clip the sound
   path is playing), in the shape of the letter she is at, and a blink every few seconds. 30.1.0, Joshua: "samantha should be basically full screen, not just a small square". In a
   window of 14 rows or more she fills it. Where 46 letters fit beside her she is at the right, the conversation in dark ink on
   her wall; in a smaller or narrower one she is in the middle, the conversation in white over a soft shade under her chin.
   "face: on" on the UART when it is drawn. */
static unsigned char *face_idle, *face_now;   /* as she was drawn, and as she is this moment */
int face_tried, face_mouth = -1;
static int face_wide, face_shut;              /* her corners, -100 (oo) to 100 (ee); her lids, 0 to 100 */
#define STAGE_MAX 4096
static int st_on, st_wide, st_x, st_y, st_w, st_h, st_side, st_px, st_py;   /* the stage on the screen; her portrait's side and its top left corner */
static unsigned st_left, st_right;                                  /* her wall at either side of her, 0x00RRGGBB */
static unsigned char st_wall[STAGE_MAX];                          /* by column: how much of it is wall */
static unsigned stage_ink(void) { return st_wide ? 0x00261A13 : 0x00F4F3EC; }   /* bark on her wall, or paper on the shade of a narrow window */
static unsigned stage_dim(void) { return st_wide ? 0x005E4A3A : 0x00C3B6A4; }   /* what you said, the hints: 5 to 1 on either */
static int stage_live(void) { return st_on && tui_face_rows && cp == &term_p && ask_tui(); }
static void face_load(void) {
    if (face_tried) return;
    face_tried = 1; unsigned w, h, ch;
    if (jpeg_decode(face_idle_jpg, FACE_IDLE_LEN, &face_idle, &w, &h, &ch) || w != FACE_PX || h != FACE_PX || ch != 3) face_idle = 0;
    if (!face_idle) return;
    face_now = kmalloc(FACE_PX * FACE_PX * 3);
    if (!face_now) { face_now = face_idle; return; }   /* no room for a second one: she keeps still */
    for (unsigned i = 0; i < FACE_PX * FACE_PX * 3; i++) face_now[i] = face_idle[i];
}
static void face_at(int u, int v, int c[3]) {   /* her colour at (u, v), in 1/256 of a portrait pixel */
    int x = u >> 8, y = v >> 8, fx = u & 255, fy = v & 255;
    if (x < 0) x = fx = 0;
    if (y < 0) y = fy = 0;
    if (x > FACE_PX - 2) { x = FACE_PX - 2; fx = 255; }
    if (y > FACE_PX - 2) { y = FACE_PX - 2; fy = 255; }
    const unsigned char *p = face_now + (y * FACE_PX + x) * 3, *q = p + FACE_PX * 3;
    for (int k = 0; k < 3; k++) c[k] = ((p[k] * (256 - fx) + p[k + 3] * fx) * (256 - fy) + (q[k] * (256 - fx) + q[k + 3] * fx) * fy) >> 16;
}
static unsigned face_wall(int x0) {   /* the wall beside her: the mean of a strip by the portrait's edge, above her shoulders */
    unsigned s[3] = {0, 0, 0}, n = 0;
    for (int y = FACE_PX / 50; y < FACE_PX / 4; y += 4) for (int x = x0; x < x0 + FACE_PX / 25; x += 4, n++) for (int k = 0; k < 3; k++) s[k] += face_idle[(y * FACE_PX + x) * 3 + k];
    return s[0] / n << 16 | s[1] / n << 8 | s[2] / n;
}
static void stage_set(void) {   /* where she stands: at the right in a wide window, her eyes two fifths down; in the middle of a narrow one */
    int k = (int)window_scale();   /* the well of the window frame (pointer.c console_frame) */
    st_x = (win_lx + 8) * k; st_y = (win_ly + 30) * k; st_w = (win_lw - 16) * k; st_h = (win_lh - 38) * k;
    if (st_w > STAGE_MAX) st_w = STAGE_MAX;
    int pad = sc(12), room;
    con_x = st_x + pad; con_y = st_y + sc(6); con_cols = (st_w - 2 * pad) / con_cw; con_rows = (st_h - sc(14)) / con_ch - 1;   /* room around the words; con_stage_off puts the grid back */
    st_side = st_h * 115 / 100; st_px = st_x + st_w * 73 / 100 - st_side / 2; st_py = st_y + st_h * 40 / 100 - st_side * 37 / 100;
    room = (st_px + st_side * 13 / 100 - con_x) / con_cw; st_wide = room >= 46; tui_face_rows = 1;
    if (st_wide) { if (con_cols > room) con_cols = room; }   /* the words end where her hair starts */
    st_words = con_cols * con_cw; st_px10 = con_vga ? 0 : con_px10;
    if (st_px10 && st_wide) {   /* 30.13.0: Tree Sans, bigger, on rows with air between them */
        grid_cw = con_cw; grid_ch = con_ch; st_px10 = sc(165); con_ch = sc(23); con_rows = (st_h - sc(20)) / con_ch - 1;
        con_cw = st_px10 * 51 / 1000; con_cols = st_words / con_cw;   /* a letter's mean width, for the wrap; stage_row fits the odd wide row */
        con_y = st_y + sc(12);
    }
    if (!st_wide) { st_side = st_h * 118 / 100; st_px = st_x + (st_w - st_side) / 2; st_py = st_y + st_h - st_side; tui_face_rows = con_rows * 70 / 100;   /* her mouth stays clear of the words */ }
    if (st_py > st_y) st_py = st_y;
    if (st_py + st_side < st_y + st_h) st_py = st_y + st_h - st_side;
    st_left = face_wall(0); st_right = face_wall(FACE_PX - FACE_PX / 25);
    int f = st_side / 7;
    for (int i = 0; i < st_w; i++) {
        int in = st_x + i - st_px, e = in < st_side - 1 - in ? in : st_side - 1 - in, k = e <= 0 ? 0 : e >= f ? 255 : e * 255 / f;
        k = k * k / 255 * (765 - 2 * k) / 255;   /* smooth at both ends */
        st_wall[i] = (unsigned char)(255 - (k > 255 ? 255 : k));
    }
}
/* 30.60.1: STAGE_BAND rows an item, on every free core (kernel/smpwork.h): her whole stage is over a million pixels at 1080p,
   and one core doing it on every redraw of the desktop held the pointer and the keys (Joshua, on the board). */
#define STAGE_BAND 16
void smp_for(void (*fn)(void *, int), void *arg, int n);
struct stage_job { int x, y, w, h; unsigned cores; };   /* cores: a bit for each that drew a band */
static void stage_band(void *arg, int band) {
    struct stage_job *job = arg; unsigned long id; __asm__ volatile ("mrs %0, mpidr_el1" : "=r"(id));
    __atomic_fetch_or(&job->cores, 1u << (id & 3), __ATOMIC_RELAXED);
    int x = job->x, y = job->y, w = job->w, h = job->h;
    int step = FACE_PX * 256 / st_side, words = tui_face_rows * con_ch, rise = con_ch;
    for (int j = band * STAGE_BAND; j < h && j < (band + 1) * STAGE_BAND; j++) {
        int down = y + j - st_y, v = (y + j - st_py) * step, up = st_wide ? 0 : down >= words ? 256 : down <= words - rise ? 0 : (down - words + rise) * 256 / rise;
        unsigned *d = fb + (unsigned)(y + j) * fb_pitch + (unsigned)x;
        for (int i = 0; i < w; i++) {
            int at = x + i - st_x, in = x + i - st_px, wall = st_wall[at], dark = 208 * up >> 8, c[3];
            unsigned side = in < st_side / 2 ? st_left : st_right;
            if (wall == 255) { c[0] = (int)(side >> 16 & 255); c[1] = (int)(side >> 8 & 255); c[2] = (int)(side & 255); }
            else {
                face_at(in * step, v, c);
                if (step > 320) {   /* a small window: the mean of four, or thin lines (her glasses) break up */
                    int q[3];
                    for (int n = 1; n < 4; n++) { face_at(in * step + (n & 1) * step / 2, v + (n >> 1) * step / 2, q); for (int k = 0; k < 3; k++) c[k] += q[k]; }
                    for (int k = 0; k < 3; k++) c[k] /= 4;
                }
                if (wall) for (int k = 0; k < 3; k++) c[k] += ((int)(side >> (16 - 8 * k) & 255) - c[k]) * wall / 255;
            }
            if (dark) { c[0] += (0x16 - c[0]) * dark / 256; c[1] += (0x12 - c[1]) * dark / 256; c[2] += (0x10 - c[2]) * dark / 256; }
            d[i] = fb_color((unsigned)c[0] << 16 | (unsigned)c[1] << 8 | (unsigned)c[2]);
        }
    }
}
static unsigned stage_cores;   /* the last paint's */
#ifdef FB_TRACE
unsigned long st_painted;   /* her pixels painted since a window step began, printed with it (arm64-dirtyrect-check.py) */
#endif
static void stage_rect(int x, int y, int w, int h) {   /* this part of the stage, as it is with no words on it */
    if (x < st_x) { w -= st_x - x; x = st_x; }
    if (y < st_y) { h -= st_y - y; y = st_y; }
    if (x + w > st_x + st_w) w = st_x + st_w - x;
    if (y + h > st_y + st_h) h = st_y + st_h - y;
    int cl[4]; void paint_clip_get(int *r); paint_clip_get(cl);   /* 30.60.1: a drag composes only what it uncovered; all of her was painted for each strip */
    if (x < cl[0]) { w -= cl[0] - x; x = cl[0]; }
    if (y < cl[1]) { h -= cl[1] - y; y = cl[1]; }
    if (x + w > cl[2]) w = cl[2] - x;
    if (y + h > cl[3]) h = cl[3] - y;
    if (w <= 0 || h <= 0) return;
#ifdef FB_TRACE
    st_painted += (unsigned long)w * (unsigned long)h;
#endif
    struct stage_job job = { x, y, w, h, 0 };
    smp_for(stage_band, &job, (h + STAGE_BAND - 1) / STAGE_BAND);
    stage_cores = job.cores;
    fb_flush(x, y, w, h);
}
static void face_part(int x, int y, int w, int h) {   /* this part of her portrait, on the screen */
    int a = st_px + x * st_side / FACE_PX, b = st_py + y * st_side / FACE_PX, e = b + h * st_side / FACE_PX + 1, low = con_y + tui_face_rows * con_ch;
    if (!st_wide && e > low) e = low;   /* a narrow window has words under her chin */
    stage_rect(a, b, w * st_side / FACE_PX + 1, e - b);
}
static void face_blit(int mouth, int wide) {
    face_load();
    if (mouth < 0) mouth = 0;
    if (mouth > 100) mouth = 100;
    int first = face_mouth < 0; face_mouth = mouth; face_wide = wide;
    static int warp_m = -1, warp_w;   /* what face_now's mouth holds: every redraw of the desktop warped it again, unmoved */
    if (face_now != face_idle && (mouth != warp_m || wide != warp_w)) { face_mouth_to(face_idle, face_now, mouth, wide); warp_m = mouth; warp_w = wide; }
    if (!stage_live()) return;
    if (first) stage_rect(st_x, st_y, st_w, st_h); else face_part(FW_MX, FW_MY, FW_MW, FW_MH);
}
void con_stage_drop(void) { st_on = 0; }
void con_stage_off(void) {   /* the chat view closes: the paper is back, out to the stage's edges */
    if (!st_on) return;
    st_on = 0; con_fit(); console_frame();
}
void con_tui_mouth(int mouth, int wide) {   /* ask.c, while she speaks: only her mouth and jaw are repainted */
    if (!tui_face_rows || !con_rows_total() || (mouth == face_mouth && wide == face_wide)) return;
    int held = cur_hold(); face_blit(mouth, wide); cur_release(held);
}
int ask_hears(void);   /* ask.c: a microphone, and somebody to turn it into words */
int con_tui_letter(int c, int *wide) { return fw_letter(c, wide); }
void con_tui_lids(int shut) {   /* ask.c, a blink: only her eyes are */
    if (!stage_live() || !con_rows_total() || shut == face_shut || !face_now || face_now == face_idle) return;
    int held = cur_hold(); face_shut = shut; face_lids_to(face_idle, face_now, shut); face_part(FW_EX, FW_EY, FW_EW, FW_EH); cur_release(held);
}
static int stage_put(int face, const char *t, int x, int row, int wide, unsigned ink) {   /* a string in Tree Sans, smaller if it would run past `wide`; how wide it came out */
    int px = st_px10, w;
    while ((w = text_width(face, t, px)) > wide && px > st_px10 / 2) px = px * 19 / 20;
    text_draw(face, t, x, con_y + row * con_ch + con_ch * 70 / 100, px, fb_color(ink), fb, fb_pitch, (int)fb_w, (int)fb_h);
    return w;
}
/* One row of the chat view: her name and where she is, a hairline, then the conversation. Yours is quieter than hers, which is
   how the two are told apart: the "you:" and "sam:" of the log are not drawn. */
static void stage_row(unsigned r, const char *t, int yours) {
    int row = (int)r + tui_face_rows, y = con_y + row * con_ch;
    static char a[TUI_COLS]; unsigned n = 0, gap = 0;
    if (r == 1) {
        for (int i = 0; i < st_words * (st_wide ? 78 : 100) / 100; i++) { unsigned *d = fb + (unsigned)(y + con_ch / 4) * fb_pitch + (unsigned)(con_x + i); *d = fb_color(st_wide ? 0x00A8967F : 0x005A4F45); }
    } else if (r == 0) {
        while (t[n] && !(t[n] == ' ' && t[n + 1] == ' ')) { a[n] = t[n]; n++; }
        a[n] = 0; stage_put(1, a, con_x, row, st_words, stage_ink());
        for (gap = n; t[gap] == ' '; ) gap++;
        stage_put(2, t + gap, con_x + st_words * (st_wide ? 78 : 100) / 100 - text_width(2, t + gap, st_px10), row, st_words, stage_dim());
    } else {
        if ((t[0] == 'y' && t[1] == 'o' && t[2] == 'u' && t[3] == ':') || (t[0] == 's' && t[1] == 'a' && t[2] == 'm' && t[3] == ':')) t += t[4] == ' ' ? 5 : 4;
        stage_put(2, t, con_x, row, st_words, yours ? stage_dim() : stage_ink());
    }
    fb_flush(con_x - 4, y, st_words + 8, con_ch);
}
void con_tui_begin(void) {
    if (!con_rows_total()) return;
    int held = cur_hold();
    face_load(); con_fit();
    st_on = con_rows >= 14 && face_idle != 0; tui_face_rows = 0;
    console_frame();   /* the title is her name now */
    { extern int fb_mute; if (fb_mute) console_frame(); }   /* a compose draws it twice, as the screen it matches was: the corners blend over themselves */
    if (st_on) { int k = (int)window_scale(); fb_flush(win_lx * k, win_ly * k, win_lw * k, win_lh * k); stage_set(); } else con_wipe();
    for (unsigned r = 0; r < TUI_ROWS; r++) tui_shadow[r][0] = 0;
    if (tui_face_rows) { face_mouth = -1; if (face_shut && face_now) face_lids_to(face_idle, face_now, face_shut = 0); face_blit(0, 0); tui_log("face: on, big\n"); char by[] = "face: painted by 0 cores\n"; for (unsigned m = stage_cores; m; m >>= 1) by[17] += (char)(m & 1); tui_log(by); }   /* the UART only, never the window */
    cur_release(held);
}
void con_tui_rows(const char *const *rows, const unsigned char *mine, unsigned n) {   /* mine: 1 for a line you said */
    if (!con_rows_total()) return;
    int held = cur_hold();
    for (unsigned r = 0; r < n && r < TUI_ROWS && r < (unsigned)(con_rows - tui_face_rows); r++) {
        const char *t = rows[r] ? rows[r] : "";
        unsigned k = 0, lim = (unsigned)con_cols < TUI_COLS - 1 ? (unsigned)con_cols : TUI_COLS - 1;
        while (k < lim && t[k] && t[k] == tui_shadow[r][k]) k++;
        if (k == lim || (!t[k] && !tui_shadow[r][k])) continue;   /* the same text */
        int y = con_y + ((int)r + tui_face_rows) * con_ch, sans = stage_live() && st_px10;
        con_bare(y);
        unsigned i = 0;
        for (; i < lim && t[i]; i++) { tui_shadow[r][i] = t[i]; if (t[i] != ' ' && !sans) con_glyph(i, r + (unsigned)tui_face_rows, t[i]); }
        tui_shadow[r][i] = 0;
        if (sans) stage_row(r, tui_shadow[r], mine[r]);
    }
    cur_release(held);
}
void con_tui_input(const char *p, const char *s, unsigned n) {
    if (!con_rows_total() || !stage_live() || !st_px10) { con_input_row(p, s, n); return; }
    static char a[TUI_COLS * 4]; int held = cur_hold(), row = con_rows, y = con_y + row * con_ch, k = (int)window_scale(), x = con_x;
    if (n > sizeof a - 1) { s += n - (sizeof a - 1); n = sizeof a - 1; }
    for (unsigned i = 0; i < n; i++) a[i] = s[i];
    a[n] = 0; const char *t = a;
    con_bare(y);
    while (*t && text_width(2, t, st_px10) > st_words - 4 * k) t++;   /* a long line shows its end */
    if (*t) x += stage_put(2, t, con_x, row, st_words, stage_ink()) + k;
    else stage_put(2, ask_hears() ? "Ask Samantha, or double-tap and hold Space to talk" : "Ask Samantha", con_x + 5 * k, row, st_words, stage_dim());
    fb_rect(x, y + con_ch * 18 / 100, 2 * k, con_ch * 66 / 100, stage_ink());
    fb_flush(con_x - 4, y, st_words + 8, con_ch);
    cur_release(held);
}
int con_columns(void) { return con_live ? con_cols : 0; }
void con_start(void) {   /* the screen is ready: replay what was printed before it */
#ifdef QUIET_BOOT
    return;   /* the log stays in the buffer with its window closed; pane_open draws every line when it is asked for */
#endif
    con_live = 1;
    cp->col = cp->row = 0;
    for (unsigned i = 0; i < cp->len; i++) con_draw(i);
    con_summary(); con_hint();
}

