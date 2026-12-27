/* 19.12.0: the bar, the tabs, the page and the lists are the theme's panel colours (theme.h), Light as they were.
   The Browser window: the text browser of browser.c in the Console's rectangle, like the Clock and Brick. A toolbar (Back,
   Forward, Reload and the address bar), the page as text in Tree Sans with link lines in the accent colour, and one status
   line. It runs the same commands the Terminal does (browse, open N, back, forward, reload) with cmd_out pointed at a
   sink, and reads the page back through browser.c's accessors. Loading blocks, as it does at the Terminal; "loading..."
   is painted first. Every line it logs on the UART starts "browser: " (arm64-browser-app-check.py reads them). */
#include "mascot_art.h"
#include "home.h"
extern void (*cmd_out)(const char *s);                       /* cmd.c */
int browse_command(const char *q, unsigned n);               /* browser.c */
const char *browser_text(unsigned *len);
const char *browser_url(void);
const char *browser_title(void);
int sd_ready(void); int sd_write(const char *name, const void *data, unsigned len); int sd_enter_jt(int make);   /* emmc.c */
int fat_read_file(const char *name, void *buf, unsigned bufsize); int fat_chdir(const char *name); void fat_cwd_set(unsigned int cluster);   /* drivers/fat.c */
const char *browser_link(unsigned n);
unsigned browser_loads(void);
int browser_field_secret(unsigned n);
int browser_field_kind(unsigned n);
int ask_shift(void);   /* ask.c */
unsigned browser_tabs(unsigned *front);
const char *browser_tab_label(unsigned t);
static unsigned br_field;   /* 6.15.0: the form field (its link number) the address bar is editing, 0 when it edits the address */
const unsigned *browser_image(unsigned k, unsigned *w, unsigned *h);   /* 6.14.0: image k's pixels, 0xTTRRGGBB with T how see-through, and kept size, 0 when it did not load */
#define BR_ROW 16          /* a page line, logical pixels */
#define BR_PAGE_Y 64       /* the page well's top, under the toolbar */
#define BR_STRIP 24        /* 6.39.0: the tab strip's height, between the toolbar and the well */
#define BR_VL_MAX 1024     /* wrapped lines kept: 8 KiB of page never needs more than this */
#define BR_ADDR_MAX 200
#define BR_ACCENT ui_accent
static unsigned short br_off[BR_VL_MAX], br_len[BR_VL_MAX];   /* wrapped line i: an offset into the page text and a length */
/* 6.13.0: each wrapped line's style. The low three bits: 0 body text, 1 an h1 or h2 (bold, 20 px, two rows tall), 2 an h3
   to h6 (bold, body size), 3 the second row under a big heading's line, 4 (6.14.0) one BR_ROW slice of an inline image,
   its number and slice in br_off (k * 32 + slice); BR_ST_BOLD when the line starts inside <b>. */
static unsigned char br_sty[BR_VL_MAX];
#define BR_ST_BOLD 8
#define BR_ST_CENTER 16   /* 6.35.0: the line is centred in the well */
#define BR_ST_RIGHT 32    /* 6.44.0: flush right */
static int br_face(unsigned kind, int bold) { return kind == 1 || kind == 2 || bold ? 1 : 2; }   /* text.c: 1 sans bold, 2 sans */
static int br_px(unsigned kind, int s) { return (kind == 1 ? 200 : 120) * s; }
static unsigned br_n, br_lines;                              /* wrapped lines, and the page's own lines (the `page N lines` log) */
#include "nettask.h"
unsigned ticks(void);
static int br_top, br_edit, br_loading;
/* 26.0.0: a page the engine holds (web.c) is drawn by it; br_top then counts BR_ROW-pixel steps down the page */
int web_ready(void); int web_draw(unsigned *fb, unsigned pitch, int x, int y, int w, int h, int scroll, int zoom);
const char *web_link_at(int px, int py, unsigned *n); int browser_resolve(const char *href, unsigned n, char *out, unsigned *num);
int browser_script_click(unsigned el);   /* 26.4.0: browser.c */
int browser_script_type(unsigned el, const char *t, unsigned tn); int browser_field_named(const char *name, unsigned nth, int form); int browser_submit_of(unsigned form);   /* 26.7.0 */
#define BR_WFIELD 0xFFFFu   /* br_field for a drawn field the text view has no number for (one outside any form) */
static struct web_field br_wf; static int br_wf_on;   /* 26.7.0: the drawn field the address bar is editing */
#include "web.h"   /* 26.4.0 to 26.7.0: web.c's clicks, navigation and fields */
/* 26.20.0: half buffer pixels per CSS px: at 1080p a page's 16 px text is 24 pixels, the size of the interface's, not 32 */
static int br_zoom2(int s) { return s < 2 ? 2 : s * 3 / 2; }
static int br_css(int v) { int s = (int)window_scale(); return v * s * 2 / br_zoom2(s); }   /* logical px in the well to CSS px */
static int br_web_h = -1;   /* the page's height in logical px at the last draw, -1 before one */
static int br_textview;     /* 26.0.0: Alt+R, Reader: the page as plain text lines (the view before the engine), for any page */
int br_frame = 1;   /* the window frame needs drawing: set on open, cleared once drawn, so a scroll or a keystroke repaints the well and not the frame */
static unsigned char *br_mascot;   /* the mascot's decoded RGBA, or 0 when it would not decode */
static int br_mascot_tried;
static unsigned br_sel;   /* the link Tab has picked, 1-based; 0 when none */
static char br_addr[BR_ADDR_MAX + 1], br_msg[96], br_err[64], br_ln[96];
static unsigned br_addr_n, br_ln_n;
/* Bookmarks: JT/BOOKMARK.TXT (8.3: BOOKMARKS would not fit), one line a page, the address then a space then the title. Read once, on the
   first open; the star in the address bar adds the open page or takes it off, and the card is written each time. With no page
   open the well lists them: Tab picks, Enter or a click opens. */
#define BM_MAX 12
#define BM_URL 200
#define BM_FILE "BOOKMARK.TXT"
#define BM_ROW 18          /* a list row, logical pixels, from BM_Y0 under the well's top */
#define BM_Y0 30
static char bm_url[BM_MAX][BM_URL + 1], bm_title[BM_MAX][64];
static unsigned bm_n, bm_sel;   /* bookmarks kept, and the one Tab picked (1-based; 0 when none) */
static int bm_loaded;
static unsigned br_slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static int br_has(const char *s, const char *w) { unsigned k = br_slen(w); for (; *s; s++) { unsigned i = 0; while (i < k && s[i] == w[i]) i++; if (i == k) return 1; } return 0; }
static void br_set(char *d, const char *s, unsigned max) { unsigned n = 0; while (s[n] && n + 1 < max) { d[n] = s[n]; n++; } d[n] = 0; }
static int bm_find(const char *u) { for (unsigned i = 0; i < bm_n; i++) { unsigned k = 0; while (bm_url[i][k] && bm_url[i][k] == u[k]) k++; if (bm_url[i][k] == u[k]) return (int)i; } return -1; }
/* 6.7.0, Blackcomb: Recent, the last pages opened, newest first, in the same one-line-a-page form as the bookmarks. Both
   lists are each person's own, in their home folder, read on every open (a sign-in may have changed who that is). With no
   accounts, or before someone has a list of their own, they are the card's JT/ files. */
#define HS_MAX 8
#define HS_FILE "HISTORY.TXT"
static char hs_url[HS_MAX][BM_URL + 1], hs_title[HS_MAX][64];
static unsigned hs_n;
#define TP_MAX 4   /* 6.37.0: Top Sites, the most visited pages from HISTWORD.TXT (browser.c), between Favorites and Recent */
static char tp_url[TP_MAX][BM_URL + 1], tp_title[TP_MAX][64];
static unsigned tp_n;
int browser_top_site(unsigned r, char *url, unsigned um, char *ttl, unsigned tm);
#define HQ_MAX 6   /* 6.38.0: history pages matching what is typed in the address bar, shown over the well; Tab picks one */
static char hq_url[HQ_MAX][BM_URL + 1], hq_title[HQ_MAX][64];
static unsigned hq_n, hq_sel;
int browser_history_match(const char *q, unsigned r, char *url, unsigned um, char *ttl, unsigned tm);
static void tp_load(void) { tp_n = 0; while (tp_n < TP_MAX && browser_top_site(tp_n, tp_url[tp_n], sizeof tp_url[0], tp_title[tp_n], sizeof tp_title[0])) tp_n++; }
static char br_list_buf[BM_MAX * (BM_URL + 66)];
static int br_read(const char *name) {   /* the file into br_list_buf: ~/NAME first, else JT/NAME; its length, or <= 0 */
    char dir[HOME_DIR_MAX + 1]; int got = -1;
    if (!sd_ready() || !sd_enter_jt(0)) return -1;
    if (home_active() && home_mine(dir) && home_in(dir, 0)) {
        got = fat_read_file(name, br_list_buf, sizeof br_list_buf - 1);
        fat_cwd_set(0);
        if (got > 0 || !sd_enter_jt(0)) return got;
    }
    got = fat_read_file(name, br_list_buf, sizeof br_list_buf - 1);
    fat_chdir("..");
    return got;
}
static unsigned br_list_parse(int got, char (*url)[BM_URL + 1], char (*title)[64], unsigned max) {
    unsigned k = 0; const char *buf = br_list_buf;
    for (unsigned i = 0, n = got > 0 ? (unsigned)got : 0; i < n && k < max;) {
        unsigned e = i; while (e < n && buf[e] != '\n') e++;
        unsigned u = i; while (u < e && buf[u] != ' ') u++;
        if (u - i > 7 && u - i <= BM_URL && buf[i] == 'h') {
            for (unsigned j = i; j < u; j++) url[k][j - i] = buf[j];
            url[k][u - i] = 0;
            unsigned t = u < e ? u + 1 : e, m = 0; while (t < e && m < 63 && buf[t] != '\r') title[k][m++] = buf[t++];
            title[k][m] = 0; k++;
        }
        i = e + 1;
    }
    return k;
}
static int br_list_save(const char *name, char (*url)[BM_URL + 1], char (*title)[64], unsigned cnt) {   /* 1 when it is on the card */
    unsigned n = 0;
    for (unsigned i = 0; i < cnt; i++) {
        for (const char *p = url[i]; *p; p++) br_list_buf[n++] = *p;
        br_list_buf[n++] = ' ';
        for (const char *p = title[i]; *p; p++) br_list_buf[n++] = *p;
        br_list_buf[n++] = '\n';
    }
    if (!sd_ready()) return 0;
    return home_active() ? home_save(name, br_list_buf, n) == 1 : sd_write(name, br_list_buf, n) == 1;
}
static void bm_load(void) {
    bm_loaded = 1;
    bm_n = br_list_parse(br_read(BM_FILE), bm_url, bm_title, BM_MAX);
    hs_n = br_list_parse(br_read(HS_FILE), hs_url, hs_title, HS_MAX);
    tp_load();
    con_quiet = 1; uart_puts("browser: bookmarks loaded "); uart_dec(bm_n); uart_puts(", top "); uart_dec(tp_n); uart_puts(", recent "); uart_dec(hs_n); uart_putc('\n');
}
static int bm_save(void) { return br_list_save(BM_FILE, bm_url, bm_title, bm_n); }
static void hs_add(const char *u, const char *t) {   /* a page that loaded goes to the top of Recent, once */
    unsigned at = 0; while (at < hs_n && !(br_slen(hs_url[at]) == br_slen(u) && br_has(hs_url[at], u))) at++;
    if (at == hs_n && hs_n < HS_MAX) hs_n++;
    if (at >= hs_n) at = hs_n - 1;
    for (unsigned i = at; i > 0; i--) { br_set(hs_url[i], hs_url[i - 1], sizeof hs_url[0]); br_set(hs_title[i], hs_title[i - 1], sizeof hs_title[0]); }
    br_set(hs_url[0], u, sizeof hs_url[0]); br_set(hs_title[0], t, sizeof hs_title[0]);
    br_list_save(HS_FILE, hs_url, hs_title, hs_n);
    tp_load();   /* 6.37.0: a visit may move a page into Top Sites */
}
/* The start page (6.7.0, Blackcomb's): Favorites, the bookmarks, then (6.37.0) Top Sites, then Recent, as many rows as
   the well holds; a section with nothing in it takes no room. Item k (1-based) runs through all three; st_y is its
   row's top under the well, st_sec its section (0, 1, 2) and place in it, st_url its address. */
static int br_h(void);
static unsigned st_sec(unsigned k, unsigned *at) {
    unsigned n[3] = { bm_n, tp_n, hs_n };
    for (unsigned s = 0; s < 2; s++) { if (k <= n[s]) { *at = k; return s; } k -= n[s]; }
    *at = k; return 2;
}
static int st_y(unsigned k) {
    unsigned n[3] = { bm_n, tp_n, hs_n }, at, s = st_sec(k, &at); int y = 6;
    for (unsigned t = 0; t < s; t++) if (n[t]) y += 24 + (int)n[t] * BM_ROW + 6;
    return y + 24 + (int)(at - 1) * BM_ROW;
}
static unsigned st_count(void) { unsigned k = 0; while (k < bm_n + tp_n + hs_n && st_y(k + 1) + BM_ROW <= br_h()) k++; return k; }
static const char *st_url(unsigned k) { unsigned at, s = st_sec(k, &at); return s == 0 ? bm_url[at - 1] : s == 1 ? tp_url[at - 1] : hs_url[at - 1]; }
static const char *st_title(unsigned k) { unsigned at, s = st_sec(k, &at); return s == 0 ? bm_title[at - 1] : s == 1 ? tp_title[at - 1] : hs_title[at - 1]; }
static void hq_update(void) {   /* after each keystroke in the address bar: two letters or more search */
    unsigned was = hq_n; hq_n = hq_sel = 0;
    if (br_edit && !br_field && br_addr_n >= 2) while (hq_n < HQ_MAX && browser_history_match(br_addr, hq_n, hq_url[hq_n], sizeof hq_url[0], hq_title[hq_n], sizeof hq_title[0])) hq_n++;
    if (hq_n || was) {
        con_quiet = 1; uart_puts("browser: history matches "); uart_dec(hq_n); uart_putc('\n');
        for (unsigned k = 0; k < hq_n; k++) { uart_puts("browser: history "); uart_dec(k + 1); uart_putc(' '); uart_puts(hq_url[k]); uart_putc('\n'); }
    }
}
static int br_x(void) { return win_lx + 8; }
static int br_w(void) { return win_lw - 16; }
static int br_page_y(void) { unsigned f; return BR_PAGE_Y + (browser_tabs(&f) > 1 ? BR_STRIP : 0); }   /* 6.39.0: the tab strip, with two tabs or more, pushes the well down */
static int br_h(void) { return win_lh - br_page_y() - 26; }
static int br_rows(void) { return (br_h() - 8) / BR_ROW; }
static const char *br_wk_t; static unsigned br_wk_len, br_wk_loads; static int br_wk_w = -1;   /* what the wrapped lines were made from: the page text, its length, the load count and the width */
static void br_wrap(void) {   /* the page into lines that fit the well: break at the last space that fits, or inside a word that is too long. Unchanged text and width keep the lines already made: wrapping measures every character, the slow part on a Pi */
    unsigned len; const char *t = browser_text(&len);
    int s = (int)window_scale(), maxw = (br_w() - 12) * s;
    if (br_wk_w == maxw && br_wk_t == t && br_wk_len == len && br_wk_loads == browser_loads()) return;
    br_wk_w = maxw; br_wk_t = t; br_wk_len = len; br_wk_loads = browser_loads();
#ifdef BR_TRACE
    con_quiet = 1; uart_puts("browser: wrap\n");
#endif
    br_n = 0; br_lines = len ? 1 : 0;
    for (unsigned i = 0; i < len; i++) if (t[i] == '\n') br_lines++;
    int center = 0;   /* 6.35.0: runs on across lines, BR_CENTER to BR_LEFT */
    for (unsigned i = 0; len && br_n < BR_VL_MAX;) {
        unsigned e = i; while (e < len && t[e] != '\n') e++;
        unsigned a = i, kind = 0; int bold = 0;
        if (a < e && (t[a] == '\x01' || t[a] == '\x02')) kind = (unsigned)t[a] == 1 ? 1 : 2;
        if (a == e) { br_off[br_n] = (unsigned short)a; br_sty[br_n] = 0; br_len[br_n++] = 0; }
        if (e - a == 2 && t[a] == '\x05') {   /* an image line: as many rows as the picture is tall */
            unsigned c = (unsigned char)t[a + 1], k = c < 0x20 ? c - 0x10 : c - 0x80 + 16, iw, ih;   /* BR_IMG_NO */
            if (browser_image(k, &iw, &ih)) for (unsigned sl = 0; sl * BR_ROW < ih && sl < 32 && br_n < BR_VL_MAX; sl++) { br_off[br_n] = (unsigned short)(k * 32 + sl); br_sty[br_n] = 4; br_len[br_n++] = 0; }
            a = e;
        }
        while (a < e && br_n < BR_VL_MAX) {
            unsigned b = a, sp = 0; int w = 0, start_bold = bold, b_at_sp = bold;
            for (unsigned k = a; k < e && (unsigned char)t[k] < 0x20; k++) { if (t[k] == '\x06') center = 1; else if (t[k] == '\x08') center = 2; else if (t[k] == '\x07') center = 0; }
            int line_center = center;
            while (b < e && b - a < 127) {
                char c[2] = { t[b], 0 }; int cw = 0;
                if (t[b] == '\x06') center = 1; else if (t[b] == '\x08') center = 2; else if (t[b] == '\x07') center = 0;
                if (t[b] == '\x03') bold = 1; else if (t[b] == '\x04') bold = 0;
                else if ((unsigned char)t[b] >= 0x20 && text_ok) cw = text_width(br_face(kind, bold), c, br_px(kind, s));
                if (w + cw > maxw && b > a) break;
                w += cw; if (t[b] == ' ') { sp = b; b_at_sp = bold; } b++;
            }
            unsigned brk = b < e && sp > a ? sp : b;
            if (brk == sp && b < e) bold = b_at_sp;   /* the next line starts where this one broke, in the bold state of that point */
            br_off[br_n] = (unsigned short)a; br_sty[br_n] = (unsigned char)(kind | (start_bold ? BR_ST_BOLD : 0) | (line_center == 1 ? BR_ST_CENTER : line_center == 2 ? BR_ST_RIGHT : 0)); br_len[br_n++] = (unsigned short)(brk - a);
            if (kind == 1 && br_n < BR_VL_MAX) { br_off[br_n] = (unsigned short)brk; br_sty[br_n] = 3; br_len[br_n++] = 0; }
            a = brk; while (a < e && t[a] == ' ') a++;
        }
        if (e >= len) break;
        i = e + 1;
    }
}
static unsigned br_mark(const char *l, unsigned n, unsigned from, unsigned *end) {   /* the next "[N]" at or after from: N, and where it ends; 0 when none */
    for (unsigned i = from; i < n; i++) if (l[i] == '[') {
        unsigned k = i + 1, v = 0;
        while (k < n && l[k] >= '0' && l[k] <= '9' && v < 1000) v = v * 10 + (unsigned)(l[k++] - '0');
        if (k > i + 1 && k < n && l[k] == ']' && v) { *end = k + 1; return v; }
    }
    return 0;
}
static void br_scroll(int top) {   /* clamped: the last page of lines is the furthest down */
    int max = web_ready() && !br_textview && br_web_h >= 0 ? (br_web_h - br_h() + BR_ROW - 1) / BR_ROW : (int)br_n - br_rows(); if (max < 0) max = 0;
    br_top = top < 0 ? 0 : top > max ? max : top;
}
static void br_mascot_draw(int cx, int top) {   /* the mascot, 96 logical px square, centred on cx, top edge at top; 2x2 samples a pixel onto what is there */
    if (!br_mascot_tried) {
        br_mascot_tried = 1; unsigned w, h, ch;
        if (png_decode(mascot_png, MASCOT_PNG_LEN, &br_mascot, &w, &h, &ch) || w != MASCOT_PX || h != MASCOT_PX || ch != 4) br_mascot = 0;
    }
    if (!br_mascot) return;
    int s = (int)window_scale(), D = 96 * s, x0 = (cx - 48) * s, y0 = top * s;
    for (int y = 0; y < D; y++) for (int x = 0; x < D; x++) {
        unsigned r = 0, g = 0, b = 0, a = 0;
        for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
            const unsigned char *q = br_mascot + (((y * 2 + j) * MASCOT_PX / (D * 2)) * MASCOT_PX + (x * 2 + i) * MASCOT_PX / (D * 2)) * 4;
            r += q[0] * q[3]; g += q[1] * q[3]; b += q[2] * q[3]; a += q[3];
        }
        if (!a) continue;
        unsigned ink = fb_color(((r / a) << 16) | ((g / a) << 8) | (b / a)), al = a / 4;
        unsigned *px = &fb[(unsigned)(y0 + y) * fb_pitch + (unsigned)(x0 + x)], d = *px, out = 0;
        for (int sh = 0; sh <= 16; sh += 8) out |= ((((ink >> sh) & 0xFF) * al + ((d >> sh) & 0xFF) * (255 - al)) / 255) << sh;
        *px = out;
    }
}
static int br_modal, br_modal_top;   /* 26.25.0: a dialog is open over the page, and where the page stood before it */
static void br_to_modal(void) {   /* it is drawn at the page's top: the view goes there when one opens, and back when it shuts */
    int m = web_ready() && !br_textview && web_modal(); if (m == br_modal) return;
    br_modal = m; if (m) { br_modal_top = br_top; br_top = 0; } else br_top = br_modal_top;
}
void browser_paint(int report) {
    br_to_modal();
    int s = (int)window_scale(), x = br_x(), w = br_w(), y = win_ly + br_page_y(), h = br_h(), ty = win_ly + 34;
    cur_hide();
#ifdef BR_TRACE
    unsigned long h0 = off_screen_hash(win_lx * s, win_ly * s, win_lw * s, win_lh * s);
#endif
    int off = off_begin(win_lx * s, win_ly * s, win_lw * s, win_lh * s);   /* the whole window is drawn off screen, then copied over in one pass */
    if (br_frame) { gui_draw_window_frame(win_lx, win_ly, win_lw, win_lh, "Blackcomb"); br_frame = 0; }
    else window_rect(win_lx + 8, win_ly + 30, win_lw - 16, win_lh - 34, WELL);   /* the frame's own body colour, down to 4 px off the edge so the status line's descenders clear too */
    static const char *const lbl[3] = { "<", ">", "R" };
    for (int i = 0; i < 3; i++) {
        int bx = win_lx + 10 + i * 26;
        window_rect(bx, ty, 22, 22, PANEL_RULE); window_rect(bx + 1, ty + 1, 20, 20, FIELD_BOX);
        gui_text(lbl[i], bx + (22 - gui_text_width(lbl[i])) / 2, ty + 3, PANEL_INK);
    }
    int fx = win_lx + 92, fw = win_lw - 102;
    window_rect(fx, ty, fw, 22, br_edit ? BR_ACCENT : PANEL_RULE); window_rect(fx + 1, ty + 1, fw - 2, 20, FIELD_BOX);
    {   /* the star at the bar's right end: the accent when the open page is a bookmark, a quiet grey when not */
        static const unsigned short star[11] = { 0x020, 0x020, 0x070, 0x070, 0x7FF, 0x3FE, 0x1FC, 0x0F8, 0x1FC, 0x1DC, 0x38E };
        int sx = fx + fw - 20, sy = ty + 5; unsigned saved = browser_url()[0] && bm_find(browser_url()) >= 0;
        for (int r = 0; r < 11; r++) for (int c = 0; c < 11; c++) if (star[r] >> (10 - c) & 1) window_rect(sx + c, sy + r, 1, 1, saved ? BR_ACCENT : 0x00B8B2A8);
    }
    char stars[BR_ADDR_MAX + 1]; unsigned sn = 0;
    if (br_field && browser_field_secret(br_field)) { while (sn < br_addr_n) stars[sn++] = '*'; }
    else if (br_field) { for (; sn < br_addr_n; sn++) stars[sn] = br_addr[sn] == '\n' ? '/' : br_addr[sn]; }   /* 6.40.0: a text area's breaks as / */
    stars[sn] = 0;
    const char *shown = br_field ? stars : br_edit ? br_addr : browser_url();
    while (*shown && gui_text_width(shown) > fw - 36) shown++;   /* a long address shows its end */
    gui_text(*shown || (br_edit && !br_field) ? shown : br_field ? "Type the field's text" : "Type an address and press Enter", fx + 6, ty + 3, *shown || br_edit ? PANEL_INK : PANEL_HINT);
    if (br_edit) window_rect(fx + 7 + gui_text_width(shown), ty + 4, 1, 14, BR_ACCENT);
    {   /* 6.39.0: the tab strip, with two tabs or more: one cell each, the front one white like the well, the rest sand */
        unsigned front, nt = browser_tabs(&front);
        if (nt > 1) {
            int sy = win_ly + BR_PAGE_Y - 2, cw = w / (int)nt;
            for (unsigned t = 1; t <= nt; t++) {
                int cx = x + (int)(t - 1) * cw;
                window_rect(cx, sy, cw - 2, BR_STRIP - 4, t == front ? FIELD_BOX : BUTTON);
                char nm[48]; br_set(nm, browser_tab_label(t - 1), sizeof nm);
                for (unsigned c = br_slen(nm); c && gui_text_width(nm) > cw - 16; ) nm[--c] = 0;
                gui_text(nm, cx + (cw - 2 - gui_text_width(nm)) / 2, sy + 1, t == front ? PANEL_INK : PANEL_HINT);
                if (report) { con_quiet = 1; uart_puts(t == front ? "browser: shows tab front " : "browser: shows tab "); uart_dec(t); uart_puts(" at "); uart_dec((unsigned)(cx + cw / 2)); uart_putc(','); uart_dec((unsigned)(sy + 10)); uart_putc(' '); uart_puts(nm); uart_putc('\n'); }
            }
        }
    }
    window_rect(x - 1, y - 1, w + 2, h + 2, PANEL_RULE); window_rect(x, y, w, h, PANEL);
    unsigned len; const char *t = browser_text(&len);
    int rows = br_rows();
    int hq_show = br_edit && !br_field && hq_n;   /* 6.38.0: the matches cover the page while you type */
    int web = !hq_show && (len || page_live()) && web_ready() && !br_textview;
    if (web) {   /* 26.0.0: the engine paints the whole well */
        int ph = web_draw(fb, fb_pitch, x * s, y * s, w * s, h * s, br_top * BR_ROW * s, br_zoom2(s));
        if (ph < 0) web = 0; else br_web_h = ph / s;
        if (web && report) { con_quiet = 1; uart_puts("browser: web page at "); uart_dec((unsigned)(x * s)); uart_putc(','); uart_dec((unsigned)(y * s)); uart_putc(' '); uart_dec((unsigned)(w * s)); uart_putc('x'); uart_dec((unsigned)(h * s)); uart_putc('\n'); }
    }
    for (int r = 0; !hq_show && !web && r < rows && br_top + r < (int)br_n; r++) {
        unsigned vi = (unsigned)(br_top + r), n = br_len[vi], e;
        char buf[128]; for (unsigned k = 0; k < n; k++) buf[k] = t[br_off[vi] + k]; buf[n] = 0;
        unsigned num = br_mark(buf, n, 0, &e);
        int ly = y + 4 + r * BR_ROW;
        for (unsigned f = 0, fe, k; br_sel && (k = br_mark(buf, n, f, &fe)); f = fe) if (k == br_sel) { window_rect(x + 2, ly - 2, w - 4, BR_ROW, PICK); break; }
        unsigned kind = br_sty[vi] & 7; int bold = (br_sty[vi] & BR_ST_BOLD) != 0;
        if (kind == 3) continue;   /* the lower half of a big heading */
        if (kind == 4) {   /* one slice of an image, each logical pixel an s x s square */
            unsigned k = br_off[vi] >> 5, sl = br_off[vi] & 31, iw, ih;
            const unsigned *px = browser_image(k, &iw, &ih);
            for (unsigned yy = sl * BR_ROW; px && yy < ih && yy < (sl + 1) * BR_ROW; yy++)
                for (unsigned xx = 0; xx < iw && (int)xx < w - 12; xx++) {
                    unsigned c = px[yy * iw + xx]; if (c >> 31) continue;   /* 26.26.0: see-through: the page shows */
                    c = fb_color(c & 0xFFFFFF);
                    for (int dy = 0; dy < s; dy++) for (int dx = 0; dx < s; dx++)
                        fb[(unsigned)((ly + (int)(yy - sl * BR_ROW)) * s + dy) * fb_pitch + (unsigned)((x + 6 + (int)xx) * s + dx)] = c;
                }
            if (report && px && !sl) { con_quiet = 1; uart_puts("browser: shows image "); uart_dec(k + 1); uart_puts(" at "); uart_dec((unsigned)(x + 6) * (unsigned)s); uart_putc(','); uart_dec((unsigned)ly * (unsigned)s); uart_putc('\n'); }
            continue;
        }
        {   /* runs of one face: marks switch bold, the heading's own face and size cover the whole line */
            unsigned fg = fb_color(num ? BR_ACCENT : PANEL_INK);
            int px = (x + 6) * s, base = kind == 1 ? (ly + 24) * s : ly * s + 25 * s / 2;   /* gui_text's baseline; a big heading's sits 24 down its two rows */
            char run[128]; unsigned rn = 0;
            if ((br_sty[vi] & (BR_ST_CENTER | BR_ST_RIGHT)) && text_ok) {   /* 6.35.0: measure the runs first, then start half the room in (6.44.0: all of it, flush right) */
                int lw = 0, b2 = bold;
                for (unsigned k = 0; k <= n; k++) {
                    unsigned char c = k < n ? (unsigned char)buf[k] : 0;
                    if (c >= 0x20) { run[rn++] = (char)c; continue; }
                    if (rn) { run[rn] = 0; lw += text_width(br_face(kind, b2), run, br_px(kind, s)); rn = 0; }
                    if (c == 3) b2 = 1; else if (c == 4) b2 = 0;
                }
                int room = (w - 12) * s - lw;
                if (room > 0) px += br_sty[vi] & BR_ST_RIGHT ? room : room / 2;
                if (report && lw) { con_quiet = 1; uart_puts(br_sty[vi] & BR_ST_RIGHT ? "browser: shows right at " : "browser: shows centred at "); uart_dec((unsigned)px); uart_putc(' '); uart_puts(buf[0] >= 0x20 ? buf : buf + 1); uart_putc('\n'); }
            }
            for (unsigned k = 0; k <= n; k++) {
                unsigned char c = k < n ? (unsigned char)buf[k] : 0;
                if (c >= 0x20) { run[rn++] = (char)c; continue; }
                if (rn) {
                    run[rn] = 0;
                    if (see_on && text_ok) see_gui(px / s, base / s, run, text_width(br_face(kind, bold), run, br_px(kind, s)) / s);
                    if (text_ok) px = text_draw(br_face(kind, bold), run, px, base, br_px(kind, s), fg, fb, fb_pitch, (int)fb_w, (int)fb_h);
                    if (report && (kind || bold)) { con_quiet = 1; uart_puts(kind == 1 ? "browser: shows heading big " : kind == 2 ? "browser: shows heading small " : "browser: shows bold "); uart_puts(run); uart_putc('\n'); }
                    rn = 0;
                }
                if (c == 3) bold = 1; else if (c == 4) bold = 0;
            }
        }
        if (report && num) { con_quiet = 1; uart_puts("browser: shows link "); uart_dec(num); uart_puts(" at "); uart_dec((unsigned)(x + 16) * (unsigned)s); uart_putc(','); uart_dec((unsigned)(ly + 8) * (unsigned)s); uart_putc('\n'); }
    }
    if (hq_show) {   /* 6.38.0: "History", then each match as a start-page row */
        gui_text("History", x + 8, y + 6, PANEL_HINT);
        for (unsigned k = 1; k <= hq_n && BM_Y0 + (int)k * BM_ROW <= h; k++) {
            int ly = y + BM_Y0 + (int)(k - 1) * BM_ROW;
            if (hq_sel == k) window_rect(x + 2, ly - 2, w - 4, BM_ROW, PICK);
            char nm[64]; br_set(nm, hq_title[k - 1][0] ? hq_title[k - 1] : hq_url[k - 1], sizeof nm);
            for (unsigned c = br_slen(nm); c && gui_text_width(nm) > w - 24; ) nm[--c] = 0;
            gui_text(nm, x + 8, ly, PANEL_INK);
        }
    } else if (!len && browser_url()[0]) {   /* 6.8.0: a page came back with no words. 30.60.1: its scripts have run since 26.2.0, so it no longer says they do not */
        const char *l1 = "This page came back with nothing to show.", *l2 = "Its scripts may need more than Blackcomb has.";
        if (report) { con_quiet = 1; uart_puts("browser: shows empty page: "); uart_puts(l1); uart_putc(' '); uart_puts(l2); uart_putc('\n'); }
        int top = y + (h - 40) / 2;
        gui_text(l1, x + (w - gui_text_width(l1)) / 2, top, PANEL_HINT);
        gui_text(l2, x + (w - gui_text_width(l2)) / 2, top + 20, PANEL_HINT);
    } else if (!len) {   /* an empty well: the start page or the mascot */
        const char *none = "Nothing to show yet";
        int top = y + (h - 96 - 28) / 2;
        unsigned items = st_count();
        if (items) {   /* the start page: saved and recent pages stand in for the mascot */
            if (bm_n) gui_text("Favorites", x + 8, y + 6, PANEL_HINT);
            if (tp_n && items > bm_n) gui_text("Top Sites", x + 8, y + st_y(bm_n + 1) - 24, PANEL_HINT);
            if (items > bm_n + tp_n) gui_text("Recent", x + 8, y + st_y(bm_n + tp_n + 1) - 24, PANEL_HINT);
            for (unsigned k = 1; k <= items; k++) {
                int ly = y + st_y(k);
                if (bm_sel == k) window_rect(x + 2, ly - 2, w - 4, BM_ROW, PICK);
                char nm[64]; br_set(nm, st_title(k)[0] ? st_title(k) : st_url(k), sizeof nm);
                for (unsigned c = br_slen(nm); c && gui_text_width(nm) > w - 24; ) nm[--c] = 0;
                gui_text(nm, x + 8, ly, PANEL_INK);
                if (report) {
                    unsigned at, sec = st_sec(k, &at);
                    con_quiet = 1; uart_puts(sec == 0 ? "browser: shows bookmark " : sec == 1 ? "browser: shows top " : "browser: shows recent ");
                    uart_dec(at); uart_putc(' '); uart_puts(st_url(k)); uart_putc('\n');
                }
            }
        } else {
            br_mascot_draw(x + w / 2, top);
            gui_text(none, x + (w - gui_text_width(none)) / 2, top + 96 + 10, PANEL_HINT);
        }
    }
    char st[BR_ADDR_MAX + 48]; unsigned o = 0;
    const char *left = br_loading ? "loading..." : br_msg[0] ? br_msg : browser_url();
    for (; left[o] && o < BR_ADDR_MAX; o++) st[o] = left[o];
    st[o] = 0;
    char right[24]; unsigned rn = 0;
    if (!br_loading && !br_msg[0] && len) {
        const char *a = "line "; for (; *a; a++) right[rn++] = *a;
        unsigned v = (unsigned)br_top + 1; char d[10]; unsigned z = 0; do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) right[rn++] = d[--z];
        for (a = " of "; *a; a++) right[rn++] = *a;
        v = br_n; do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) right[rn++] = d[--z];
    }
    right[rn] = 0;
    int rw = gui_text_width(right);
    while (o && gui_text_width(st) > w - rw - 24) st[--o] = 0;
    gui_text(st, x + 2, win_ly + win_lh - 22, PANEL_HINT);
    gui_text(right, x + w - rw - 2, win_ly + win_lh - 22, PANEL_HINT);
#ifdef BR_TRACE   /* arm64-browser-flicker-check.py: until the copy, the real screen must hold exactly what it held before the paint */
    unsigned long h1 = off_screen_hash(win_lx * s, win_ly * s, win_lw * s, win_lh * s);
    con_quiet = 1; uart_puts(off ? "browser: paint offscreen, screen changed before the copy: " : "browser: paint direct, screen changed before the copy: ");
    uart_dec(h0 != h1); uart_putc('\n');
#endif
    if (off) off_end(); else fb_flush(win_lx * s, win_ly * s, win_lw * s, win_lh * s);
    cur_show();
}
static void br_sink(const char *s) {   /* browse_command's output: lines for the UART, and the last "browser: " one is the reason a load failed */
    for (; *s; s++) {
        if (*s != '\n') { if (br_ln_n + 1 < sizeof br_ln) br_ln[br_ln_n++] = *s; continue; }
        br_ln[br_ln_n] = 0; br_ln_n = 0;
        if (br_ln[0] == 'b' && br_has(br_ln, "browser: ")) br_set(br_err, br_ln + 9, sizeof br_err);
        con_quiet = 1; uart_puts(br_ln); uart_putc('\n');
    }
}
static void br_run(const char *cmd);
/* 26.6.0: a page whose scripts sent it elsewhere (location.href, form.submit(), location.replace on load; jsdom.c's
   data-jt-go) is followed, as a typed address would be, at most four in a row so two pages that send each other back
   and forth stop. 1 when it went. */
static int br_hops;
static int br_go(void) {
    static char g[1032];   /* "browse " and a URL_MAX address */
    if (!web_go(g + 7, sizeof g - 7)) return 0;
    if (++br_hops > 4) { con_quiet = 1; uart_puts("browser: scripts sent the page on too many times; stopped\n"); br_hops = 0; return 0; }
    for (unsigned i = 0; i < 7; i++) g[i] = "browse "[i];
    con_quiet = 1; uart_puts("browser: a script goes to "); uart_puts(g + 7); uart_putc('\n');
    br_run(g);
    return 1;
}
/* 26.19.0: a load runs beside the desktop (nettask.c). br_run only asks for it and says "loading..."; browser_tick, in the
   main loop, starts it and, when it ends, br_done shows the page. So the pointer, the windows and the other apps carry on
   meanwhile. Another address, or Esc, stops a load that is under way; the page on screen stays until the new one is in. */
static char br_cmd[1040]; static int br_asked, br_under; static unsigned br_before;
static void br_body(void) {   /* on the task's stack */
    void (*old)(const char *) = cmd_out;
    cmd_out = br_sink; br_ln_n = 0;
    browse_command(br_cmd, br_slen(br_cmd));
    cmd_out = old;
}
static int br_covered(void) { return spot_live || login_live || calc_front; }   /* something is over the window: the next paint has it */
static void br_body(void); static void br_image(void);
static void br_stop(void) { br_asked = 0; if (nettask_doing(br_body) || nettask_doing(br_image)) nettask_stop(); br_under = br_loading = 0; }   /* 26.24.0: not Samantha's question */
static void br_done(void);
static void br_run(const char *cmd) {
    br_stop();
    br_msg[0] = 0; br_err[0] = 0; br_edit = 0; br_field = 0; br_wf_on = 0;
    br_set(br_cmd, cmd, sizeof br_cmd); br_before = browser_loads();
    if (br_has(cmd, "tab new") && cmd[0] == 't') { br_body(); br_done(); return; }   /* nothing to fetch, and its caller goes on at once */
    br_loading = br_asked = 1;
    browser_paint(0);
}
static void br_show(int report) { if (!br_covered()) browser_paint(report); }
static void br_done(void) {   /* the load is over: its page, or why there is none */
    unsigned before = br_before;
    br_under = br_loading = 0;
    if (browser_loads() != before) {
        br_top = 0; br_sel = 0; br_web_h = -1; br_modal = 0; br_wrap();
        if (browser_url()[0] && (br_lines || page_live())) hs_add(browser_url(), browser_title());   /* 6.7.0: Recent; 6.8.0: not a page with no words */
        if (!br_lines && !page_live() && browser_url()[0]) { con_quiet = 1; uart_puts("browser: needs javascript\n"); }
        con_quiet = 1; uart_puts("browser: page "); uart_dec(br_lines); uart_puts(br_lines == 1 ? " line\n" : " lines\n");
        br_show(1);
        if (!br_go()) br_hops = 0;
        return;
    }
    br_set(br_msg, br_has(br_err, "saved ") || br_has(br_err, "not saved") || br_has(br_err, "could not save") ? br_err : br_has(br_err, "no network") ? "no network" : br_has(br_err, "bad url") ? "that is not a web address" :
                   br_has(br_err, "nothing behind") ? "nothing behind" : br_has(br_err, "nothing ahead") ? "nothing ahead" :
                   "the page did not load", sizeof br_msg);
    if (br_err[0] && br_has(br_msg, "did not load")) {   /* say why: the stage that stopped, from the last "browser: " line */
        unsigned m = br_slen(br_msg); br_msg[m++] = ':'; br_msg[m++] = ' '; br_set(br_msg + m, br_err, sizeof br_msg - m);
    }
    con_quiet = 1; uart_puts("browser: status "); uart_puts(br_msg); uart_putc('\n');
    br_show(0);
}
/* 6.7.0, as Blackcomb does: what is typed is an address when it has a scheme, a host when it has a dot and no space (https:// goes
   in front), and otherwise a search, on DuckDuckGo's page that needs no JavaScript. */
#define BR_SEARCH "https://html.duckduckgo.com/html/?q="
static void br_load(void) {   /* Enter in the address bar */
    if (br_field && br_wf_on) {   /* 26.7.0: a drawn field: the form gets it, and the page's scripts or its drawing show it */
        br_wf_on = 0;
        if (br_field != BR_WFIELD) {
            char cmd[BR_ADDR_MAX + 16] = "fill "; unsigned n = 5; char d[5]; unsigned z = 0, v = br_field;
            do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) cmd[n++] = d[--z];
            cmd[n++] = ' ';
            for (unsigned i = 0; i < br_addr_n && n < sizeof cmd - 1; i++) cmd[n++] = br_addr[i];
            cmd[n] = 0;
            void (*old)(const char *) = cmd_out; cmd_out = br_sink; browse_command(cmd, n); cmd_out = old;
        }
        con_quiet = 1; uart_puts("browser: filled drawn field\n");
        int scripted = br_wf.el >= 0 && !br_wf.secret && browser_script_type((unsigned)br_wf.el, br_addr, br_addr_n);
        if (!scripted) {   /* drawn in place; a password as dots */
            static char dots[BR_ADDR_MAX];
            if (br_wf.secret) { for (unsigned i = 0; i < br_addr_n; i++) dots[i] = '*'; web_set_text(br_wf.node, dots, br_addr_n); }
            else web_set_text(br_wf.node, br_addr, br_addr_n);
        }
        br_set(br_msg, "field set", sizeof br_msg);
        br_field = 0; br_edit = 0; br_addr_n = 0; br_addr[0] = 0; br_wk_w = -1; br_wrap(); browser_paint(0);
        if (scripted) br_go();
        return;
    }
    if (br_field) {   /* 6.15.0: the bar was a form field: fill N TEXT, the page stays */
        char cmd[BR_ADDR_MAX + 16] = "fill "; unsigned n = 5; char d[5]; unsigned z = 0, v = br_field;
        do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) cmd[n++] = d[--z];
        cmd[n++] = ' ';
        for (unsigned i = 0; i < br_addr_n && n < sizeof cmd - 1; i++) cmd[n++] = br_addr[i];
        cmd[n] = 0;
        void (*old)(const char *) = cmd_out; cmd_out = br_sink; browse_command(cmd, n); cmd_out = old;
        con_quiet = 1; uart_puts("browser: filled field "); uart_dec(br_field); uart_putc('\n');
        br_set(br_msg, "field set: Tab to the button and press Enter", sizeof br_msg);
        br_field = 0; br_edit = 0; br_addr_n = 0; br_addr[0] = 0; br_wk_w = -1; br_wrap(); browser_paint(0);   /* 6.31.0: the page shows it */
        return;
    }
    if (!br_addr_n) return;
    char cmd[260]; unsigned n = 0;
    int scheme = br_has(br_addr, "://") || (br_addr_n >= 5 && br_addr[0] == 'm' && br_addr[1] == 'a' && br_addr[2] == 'i' && br_addr[3] == 'l' && br_addr[4] == ':')
               || (br_addr_n >= 8 && br_addr[0] == 's' && br_addr[1] == 'p' && br_addr[2] == 'o' && br_addr[3] == 't' && br_addr[4] == 'i' && br_addr[5] == 'f' && br_addr[6] == 'y' && br_addr[7] == ':'), space = br_has(br_addr, " "), dot = br_has(br_addr, ".");   /* 6.29.0: mail: is an address */
    for (const char *p = "browse "; *p; p++) cmd[n++] = *p;
    if (!scheme && dot && !space) for (const char *p = "https://"; *p; p++) cmd[n++] = *p;
    if (scheme || (dot && !space)) for (unsigned i = 0; i < br_addr_n && n < sizeof cmd - 1; i++) cmd[n++] = br_addr[i];
    else {
        static const char hex[] = "0123456789ABCDEF";
        for (const char *p = BR_SEARCH; *p; p++) cmd[n++] = *p;
        for (unsigned i = 0; i < br_addr_n && n < sizeof cmd - 4; i++) {
            unsigned char c = (unsigned char)br_addr[i];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') cmd[n++] = (char)c;
            else if (c == ' ') cmd[n++] = '+';
            else { cmd[n++] = '%'; cmd[n++] = hex[c >> 4]; cmd[n++] = hex[c & 15]; }
        }
        con_quiet = 1; uart_puts("browser: search "); uart_puts(br_addr); uart_putc('\n');
    }
    cmd[n] = 0;
    con_quiet = 1; uart_puts("browser: load "); uart_puts(cmd + 7); uart_putc('\n');
    br_addr_n = 0; br_addr[0] = 0;
    br_run(cmd);
}
static void br_nav(int what) {   /* 0 back, 1 forward, 2 reload */
    static const char *const word[3] = { "back", "forward", "reload" };
    con_quiet = 1; uart_puts("browser: "); uart_puts(word[what]); uart_putc('\n');
    br_run(word[what]);
}
void browser_back(void) { br_nav(0); }   /* 30.15.0: "go back", said to Samantha (samsee.h) */
static void br_follow(unsigned n) {   /* link n, as a click on it would */
    const char *l = browser_link(n);
    if (browser_field_kind(n) >= 3 && browser_field_kind(n) <= 5) {   /* 6.28.0: a checkbox, radio or select changes in place; the status line says how */
        char cmd[16] = "open "; unsigned o = 5; char d[5]; unsigned z = 0, v = n;
        do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) cmd[o++] = d[--z];
        cmd[o] = 0;
        void (*old)(const char *) = cmd_out; cmd_out = br_sink; br_err[0] = 0; browse_command(cmd, o); cmd_out = old;
        br_set(br_msg, br_err, sizeof br_msg);
        br_wk_w = -1; br_wrap();   /* 6.31.0: the page text changed in place: [x], (o) or the picked option */
        browser_paint(0);
        return;
    }
    if (l && l[0] == 'f' && l[1] == 'i' && l[5] == ':') {   /* a form field: the address bar becomes its editor */
        br_field = n; br_wf_on = 0; br_edit = 1; br_addr_n = 0; br_addr[0] = 0;
        br_set(br_msg, "type, then press Enter", sizeof br_msg);
        con_quiet = 1; uart_puts("browser: editing field "); uart_dec(n); uart_putc('\n');
        browser_paint(0);
        return;
    }
    char cmd[16] = "open "; unsigned o = 5; char d[5]; unsigned z = 0, v = n;
    do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) cmd[o++] = d[--z];
    cmd[o] = 0;
    con_quiet = 1; uart_puts("browser: link "); uart_dec(n); uart_putc('\n');
    br_run(cmd);
}
static void br_star(void) {   /* the star: the open page joins the list, or leaves it when it is on it */
    const char *u = browser_url(); int at = u[0] ? bm_find(u) : -1; unsigned un = br_slen(u);
    con_quiet = 1;
    if (!u[0]) br_set(br_msg, "open a page to bookmark it", sizeof br_msg);
    else if (at >= 0) {
        for (unsigned i = (unsigned)at + 1; i < bm_n; i++) { br_set(bm_url[i - 1], bm_url[i], sizeof bm_url[0]); br_set(bm_title[i - 1], bm_title[i], sizeof bm_title[0]); }
        bm_n--; bm_sel = 0;
        br_set(br_msg, bm_save() ? "bookmark removed" : "bookmark removed (no card to save it)", sizeof br_msg);
        uart_puts("browser: star removed "); uart_puts(u); uart_putc('\n');
    } else if (bm_n >= BM_MAX) br_set(br_msg, "bookmarks full, remove one first", sizeof br_msg);
    else if (un > BM_URL) br_set(br_msg, "that address is too long to bookmark", sizeof br_msg);
    else {
        unsigned o = 0; for (; u[o]; o++) bm_url[bm_n][o] = u[o] == ' ' ? '+' : u[o];
        bm_url[bm_n][o] = 0; br_set(bm_title[bm_n], browser_title(), sizeof bm_title[0]); bm_n++;
        br_set(br_msg, bm_save() ? "bookmarked" : "bookmarked (no card to save it)", sizeof br_msg);
        uart_puts("browser: star saved "); uart_puts(u); uart_putc('\n');
    }
    browser_paint(0);
}
static int br_empty(void) { unsigned len; browser_text(&len); return !len && !browser_url()[0]; }   /* no page open: the start page */
static void br_bookmark(unsigned n) {   /* bookmark n (1-based) opens as a typed address would */
    if (!n || n > st_count()) return;
    char cmd[BM_URL + 8]; unsigned o = 0;
    for (const char *p = "browse "; *p; p++) cmd[o++] = *p;
    for (const char *p = st_url(n); *p; p++) cmd[o++] = *p;
    cmd[o] = 0; bm_sel = 0;
    con_quiet = 1; uart_puts("browser: bookmark "); uart_dec(n); uart_putc('\n');
    br_run(cmd);
}
static void br_tab(void) {
    if (br_empty()) {   /* no page: Tab walks the saved ones */
        if (!st_count()) return;
        bm_sel = bm_sel % st_count() + 1; br_edit = 0; br_addr_n = 0; br_addr[0] = 0; br_msg[0] = 0;
        con_quiet = 1; uart_puts("browser: selected bookmark "); uart_dec(bm_sel); uart_putc('\n');
        browser_paint(0); return;
    }   /* Tab: the next link, wrapping, scrolled into view */
    unsigned want = br_sel + 1;
    if (!browser_link(want)) want = 1;
    if (!browser_link(want)) return;
    br_sel = want; br_edit = 0; br_field = 0; br_addr_n = 0; br_addr[0] = 0; br_msg[0] = 0;
    unsigned len; const char *t = browser_text(&len);
    for (unsigned vi = 0; vi < br_n; vi++) {
        char buf[128]; unsigned n = br_len[vi], e;
        for (unsigned k = 0; k < n; k++) buf[k] = t[br_off[vi] + k];
        buf[n] = 0;
        for (unsigned f = 0, k; (k = br_mark(buf, n, f, &e)); f = e) if (k == want) {
            if ((int)vi < br_top || (int)vi >= br_top + br_rows()) br_scroll((int)vi - br_rows() / 2);
            con_quiet = 1; uart_puts("browser: selected link "); uart_dec(want); uart_putc('\n');
            browser_paint(0); return;
        }
    }
    browser_paint(0);
}
#define BR_PAGE_W 820   /* desk.c reserves the offscreen buffer for it */
static int br_rect[4];   /* the Terminal's rectangle while Blackcomb is open */
static int br_kept[4];   /* 30.0.0: where Blackcomb was, and how big, when it last closed: it opens there again */
void browser_open(void) {
    if (browser_live || !fb) return;
    settings_close(); clock_close(); brick_close(); calc_close(); app_kill("closed for the Browser"); con_back = con_live; console_close();
    br_rect[0] = win_lx; br_rect[1] = win_ly; br_rect[2] = win_lw; br_rect[3] = win_lh;
    { int s = (int)window_scale(), lw = (int)fb_w / s, lh = (int)fb_h / s;   /* 26.20.0: room for a page, on a screen that has it; the Terminal's rectangle comes back on close */
      if (lw >= 900 && lh >= 500) { win_lw = BR_PAGE_W; win_ly = 34; win_lh = gui_dock_band_top() - 22 - win_ly; win_lx = (lw - win_lw) / 2;
          if (br_kept[2] && br_kept[0] + br_kept[2] <= lw && br_kept[1] + br_kept[3] <= lh) { win_lx = br_kept[0]; win_ly = br_kept[1]; win_lw = br_kept[2]; win_lh = br_kept[3]; } } }
    browser_live = 1; br_frame = 1; br_sel = 0; br_edit = 1; br_addr_n = 0; br_addr[0] = 0; br_msg[0] = 0; br_top = 0;
    br_wrap(); bm_sel = 0; bm_load();   /* 6.7.0: every open, so the lists are the signed-in person's */
    browser_paint(1); uart_puts("browser open\n");
}
void browser_go(const char *url) {   /* 6.32.0: open Blackcomb on a page, as typing it in the address bar would */
    browser_open();
    if (!browser_live) return;
    char cmd[BR_ADDR_MAX + 8] = "browse "; unsigned n = 7;
    for (const char *p = url; *p && n < sizeof cmd - 1; p++) cmd[n++] = *p;
    cmd[n] = 0;
    con_quiet = 1; uart_puts("browser: load "); uart_puts(url); uart_putc('\n');
    br_run(cmd);
}
int browser_image_tick(void); int browser_images_pending(void);   /* browser.c, 6.86.0 */
int browser_busy(void) { return browser_live && (br_asked || br_under || nettask_live() || browser_images_pending()); }   /* the desktop loop keeps passing while a page or its images wait */
static int br_img; static unsigned br_drawn;
/* 26.23.0: a page that draws in 3D goes on running (appwin.c, page_live). Each pass its new picture goes to the window, and
   the page itself when its scripts have changed it. Over its canvas the mouse is the page's: the press, the moves and the
   release, even past the edge while the button is down, and the wheel when the page listens for it. */
unsigned page_asked(const char **url); void page_serve(void);   /* appwin.c, webjs.c: 26.25.0 */
static int br_pg_held;
static int br_top_px(void) { return win_ly + br_page_y(); }
void browser_view(int *w, int *h) { int s = (int)window_scale(); *w = br_w() * s * 2 / br_zoom2(s); *h = br_h() * s * 2 / br_zoom2(s); }
static void br_mouse(char what, int lx, int ly, int more) {   /* P d|m|u X Y BUTTONS, or W X Y DELTA */
    int v[3] = { br_css(lx - br_x()), br_css(ly - br_top_px() + br_top * BR_ROW), more }; char l[48]; unsigned z = 0;
    l[z++] = what == 'W' ? 'W' : 'P'; if (what != 'W') { l[z++] = ' '; l[z++] = what; }
    for (int i = 0; i < 3; i++) {
        char dg[10]; unsigned e = 0, q = (unsigned)(v[i] < 0 ? -v[i] : v[i]);
        l[z++] = ' '; if (v[i] < 0) l[z++] = '-';
        do dg[e++] = (char)('0' + q % 10); while (q /= 10); while (e) l[z++] = dg[--e];
    }
    page_tell(l, z);
}
static int br_on_canvas(int lx, int ly) {
    return page_live() && web_ready() && !br_textview && lx >= br_x() && lx < br_x() + br_w() && ly >= br_top_px() && ly < br_top_px() + br_h()
        && web_canvas_at(br_css(lx - br_x()), br_css(ly - br_top_px() + br_top * BR_ROW));
}
void browser_mouse(int lx, int ly) {
    if (!browser_live || !page_live() || br_covered()) return;
    if (br_pg_held || (lx >= br_x() && lx < br_x() + br_w() && ly >= br_top_px() && ly < br_top_px() + br_h())) br_mouse('m', lx, ly, br_pg_held);
}
void browser_release(int lx, int ly) { if (br_pg_held) { br_pg_held = 0; br_mouse('u', lx, ly, 0); } }
int win_dragging(void);
static void br_live_frame(int text) {   /* text 0: its pictures only, as new words may fetch a style sheet and the network is taken */
    unsigned n; const char *h = text ? page_text(&n) : 0;
    if (br_covered() || br_textview || win_dragging() || (br_edit && !br_field && hq_n)) return;   /* it waits, and so does the page */
    if (h) {
        unsigned long mark = heap_mark(); char *b = kmalloc(n);   /* a copy: the page's threads run on while it is read */
        if (b) for (unsigned i = 0; i < n; i++) b[i] = h[i];
        int ok = b && web_load(b, n); page_text_read(); heap_release(mark);
        if (ok) { browser_paint(0); page_drawn(); br_go(); }
        return;
    }
    if (!page_due()) return;
    int s = (int)window_scale(), r[4];
    fb_hold(); cur_hide();
    if (web_frame(fb, fb_pitch, br_x() * s, br_top_px() * s, br_w() * s, br_h() * s, br_top * BR_ROW * s, br_zoom2(s), r)) fb_flush(r[0], r[1], r[2] - r[0], r[3] - r[1]);
    cur_show(); fb_release();
    page_drawn();
}
static void br_image(void) { br_img = browser_image_tick(); }
void browser_tick(void) {
    nettask_turn();
    if (!browser_live) return;
    if (nettask_live()) { if (page_live() && !nettask_doing(br_body)) br_live_frame(0); return; }   /* 26.24.0: a 3D page moves on while Samantha thinks or a picture comes. One task at a time: with the Pi's own model at it, a page asked for now loads after her answer */
    if (br_under) { br_done(); return; }
    if (page_live()) br_live_frame(1);   /* 26.23.0 */
    if (page_live() && page_asked(0) && !br_asked) { if (!nettask_start(page_serve)) page_serve(); return; }   /* 26.25.0: its timers fetch too */
    if (br_asked) {
        br_asked = 0; br_under = 1;
        if (!nettask_start(br_body)) br_body();   /* no memory for it: in one go, as it was before 26.19.0 */
        return;
    }
    /* 6.86.0: one more of the page's images, then the well again; the last one logs where each was drawn. 26.19.0: each
       arrival laid the whole page out again, so the well follows at most twice a second, and always after the last. */
    int r = br_img; br_img = 0;
    static int owed;
    if (r) owed = 1;
    if (owed && (r == 2 || ticks() - br_drawn >= 50)) {
        if (br_covered()) { if (r == 2) owed = 0; }
        else { owed = 0; br_wk_w = -1; br_wrap(); browser_paint(r == 2); br_drawn = ticks(); }
    }
    if (browser_images_pending() && !nettask_start(br_image)) br_image();
}
void browser_close(void) {
    if (!browser_live) return;
    br_stop();   /* a load goes no further, so nothing of it outlives the window or a sign-out */
    page_end(); br_pg_held = 0;   /* 26.23.0: nor does the page that was running */
    browser_live = br_edit = 0;
    { int s = (int)window_scale(), x = win_lx * s, y = win_ly * s, w = win_lw * s, h = win_lh * s;
      if ((int)fb_w / s >= 900 && (int)fb_h / s >= 500) { cur_hide(); wall_fill(x, y, w, h); fb_flush(x, y, w, h); br_kept[0] = win_lx; br_kept[1] = win_ly; br_kept[2] = win_lw; br_kept[3] = win_lh; win_lx = br_rect[0]; win_ly = br_rect[1]; win_lw = br_rect[2]; win_lh = br_rect[3]; } }
    con_live = 1; console_close(); if (con_back) pane_open(cp);
    uart_puts("browser closed\n");
}
int browser_key(unsigned code) {   /* a key down with the Browser in front and Spotlight closed; always the Browser's */
    if (alt_held && (code == 105 || code == 106)) { br_nav(code == 106); return 1; }          /* Alt+Left, Alt+Right */
    if (alt_held && code == 19) {   /* 26.0.0: Alt+R, Reader: the text view on and off */
        br_textview = !br_textview; br_top = 0;
        con_quiet = 1; uart_puts(br_textview ? "browser: reader on\n" : "browser: reader off\n");
        browser_paint(1); return 1;
    }
    if (code == 63 || (ctrl_held && code == 19)) { br_nav(2); return 1; }                      /* F5, Ctrl+R */
    if (ctrl_held && code == 32) { br_star(); return 1; }                                      /* Ctrl+D, the star */
    if (ctrl_held && code == 38) { br_field = 0; br_edit = 1; br_addr_n = 0; br_addr[0] = 0; browser_paint(0); return 1; }   /* Ctrl+L */
    int page = br_rows() > 1 ? br_rows() - 1 : 1;
    if (code == 1) { if (br_edit) { br_field = 0; br_edit = 0; br_addr_n = 0; br_addr[0] = 0; browser_paint(0); } else browser_close(); return 1; }
    if (code == 104 || code == 109 || code == 102 || code == 107 || code == 103 || code == 108) {
        br_scroll(code == 104 ? br_top - page : code == 109 ? br_top + page : code == 102 ? 0 : code == 107 ? (int)br_n : code == 103 ? br_top - 1 : br_top + 1);
        br_msg[0] = 0; browser_paint(0); return 1;
    }
    if ((ctrl_held || gui_held) && (code == 46 || code == 45 || code == 47 || code == 30)) {   /* Cmd or Ctrl with C X V A on the address bar; the whole address is what copy takes, so A has nothing to select */
        if (code == 46 || code == 45) { const char *a = br_edit ? br_addr : browser_url(); unsigned n = 0; while (a[n]) n++; clip_put(a, n); if (code == 45 && br_edit) { br_addr_n = 0; br_addr[0] = 0; browser_paint(0); } }
        else if (code == 47) {
            char b[BR_ADDR_MAX + 1]; unsigned n = clip_take(b, BR_ADDR_MAX);
            if (!br_edit) { br_edit = 1; br_addr_n = 0; br_addr[0] = 0; }
            for (unsigned i = 0; i < n && br_addr_n < BR_ADDR_MAX; i++) if (b[i] > ' ' && b[i] < 127) br_addr[br_addr_n++] = b[i];
            br_addr[br_addr_n] = 0; browser_paint(0);
        }
        return 1;
    }
    {   /* 6.16.0: tabs, as a Mac browser: Cmd+T a new one, Cmd+W (desk.c hands it over) closes one, Ctrl+Tab the next, Cmd+1..4 */
        unsigned front, n = browser_tabs(&front);
        if (gui_held && code == 20) { br_run("tab new"); br_edit = 1; browser_paint(0); return 1; }
        if (gui_held && code == 17) { br_run("tab close"); return 1; }
        if (ctrl_held && code == 15) { char c[8] = "tab 1"; c[4] = (char)('0' + front % n + 1); br_run(c); return 1; }
        if (gui_held && code >= 2 && code <= 1 + n) { char c[8] = "tab 1"; c[4] = (char)('0' + code - 1); br_run(c); return 1; }
    }
    if (ctrl_held || gui_held || alt_held) return 1;
    if (code == 15 && br_edit && br_addr_n && hq_n) {   /* 6.38.0: Tab steps through the history matches */
        hq_sel = hq_sel % hq_n + 1;
        con_quiet = 1; uart_puts("browser: picked history "); uart_dec(hq_sel); uart_putc(' '); uart_puts(hq_url[hq_sel - 1]); uart_putc('\n');
        browser_paint(0); return 1;
    }
    if (code == 15 && !(br_edit && br_addr_n)) { br_tab(); return 1; }
    if (br_edit && hq_sel && (code == 28 || code == 96)) { char u[BM_URL + 1]; br_set(u, hq_url[hq_sel - 1], sizeof u); hq_n = hq_sel = 0; br_edit = 0; br_addr_n = 0; br_addr[0] = 0; browser_go(u); return 1; }
    if (!br_edit && bm_sel && br_empty() && (code == 28 || code == 96)) { br_bookmark(bm_sel); return 1; }
    if (!br_edit && br_sel && (code == 28 || code == 96)) { br_follow(br_sel); return 1; }
    if (br_edit && br_field && code == 28 && ask_shift() && browser_field_kind(br_field) == 6) {   /* 6.40.0: Shift+Enter, a new line in a text area */
        if (br_addr_n < BR_ADDR_MAX) { br_addr[br_addr_n++] = '\n'; br_addr[br_addr_n] = 0; }
        con_quiet = 1; uart_puts("browser: new line in field\n"); browser_paint(0); return 1;
    }
    if (br_edit && (code == 28 || code == 96)) { br_load(); return 1; }
    if (br_edit && code == 14) { if (br_addr_n) br_addr[--br_addr_n] = 0; hq_update(); browser_paint(0); return 1; }
    int ch = ask_char(code);
    if (ch > ' ' || (br_edit && ch == ' ')) {   /* a letter with the page showing starts a new address, as in a Mac browser's Cmd+L */
        if (!br_edit) { br_edit = 1; br_addr_n = 0; bm_sel = 0; }
        if (ch < 127 && br_addr_n < BR_ADDR_MAX) { br_addr[br_addr_n++] = (char)ch; br_addr[br_addr_n] = 0; }
        hq_update(); browser_paint(0);
    }
    return 1;
}
void browser_wheel(int v) {   /* REL_WHEEL: up is positive */
    if (!browser_live || spot_live || !v) return;
    { int s = (int)window_scale(), lx = (int)mouse_x / s, ly = (int)mouse_y / s;
      if (br_on_canvas(lx, ly)) { br_mouse('W', lx, ly, -v * 100); if (web_wheels()) return; } }   /* 26.23.0 */
    int was = br_top;
    br_scroll(br_top - v * 3);
    if (br_top == was) return;   /* already at that end of the page: nothing moved, so nothing to draw */
    br_msg[0] = 0; browser_paint(0);
}
void browser_click(int lx, int ly) {
    int ty = win_ly + 34;
    if (ly >= ty && ly < ty + 22) {
        for (int i = 0; i < 3; i++) if (lx >= win_lx + 10 + i * 26 && lx < win_lx + 32 + i * 26) { br_nav(i); return; }
        if (lx >= win_lx + win_lw - 36 && lx < win_lx + win_lw - 10) { br_star(); return; }   /* the star */
        if (lx >= win_lx + 92 && lx < win_lx + win_lw - 10) { br_field = 0; br_edit = 1; br_addr_n = 0; br_addr[0] = 0; browser_paint(0); }
        return;
    }
    if (br_empty() && st_count() && lx >= br_x() && lx < br_x() + br_w()) {   /* a start-page row opens its page */
        for (unsigned k = 1; k <= st_count(); k++) {
            int top = win_ly + br_page_y() + st_y(k) - 2;
            if (ly >= top && ly < top + BM_ROW) { br_bookmark(k); return; }
        }
    }
    {   /* 6.39.0: a click on a tab in the strip brings it to the front */
        unsigned front, nt = browser_tabs(&front);
        int sy = win_ly + BR_PAGE_Y - 2, cw = nt > 1 ? br_w() / (int)nt : 0;
        if (nt > 1 && ly >= sy && ly < sy + BR_STRIP - 4 && lx >= br_x() && lx < br_x() + cw * (int)nt) {
            unsigned t = (unsigned)((lx - br_x()) / cw) + 1;
            if (t != front) { char c[8] = "tab 1"; c[4] = (char)('0' + t); br_run(c); }
            return;
        }
    }
    int y = win_ly + br_page_y() + 4;
    if (web_ready() && !br_textview && lx >= br_x() && lx < br_x() + br_w() && ly >= y - 4) {   /* 26.0.0: the engine knows what is under the click */
        if (br_on_canvas(lx, ly)) { br_pg_held = 1; br_mouse('d', lx, ly, 1); return; }   /* 26.23.0 */
        int px = br_css(lx - br_x()), py = br_css(ly - (y - 4) + br_top * BR_ROW);
        int fk = web_field_at(px, py, &br_wf);   /* 26.7.0: a drawn field: the address bar edits it */
        if (fk == 1) {
            int n = br_wf.name[0] ? browser_field_named(br_wf.name, br_wf.nth, br_wf.form) : 0;
            br_field = n ? (unsigned)n : BR_WFIELD; br_wf_on = 1; br_edit = 1; br_addr_n = 0; br_addr[0] = 0;
            br_set(br_msg, "type, then press Enter", sizeof br_msg);
            con_quiet = 1; uart_puts("browser: editing drawn field "); uart_dec(n); uart_putc('\n');
            browser_paint(0);
            return;
        }
        if (fk == 3) {   /* 26.8.0: a drawn checkbox, radio or select changes as a click on it does */
            int n = br_wf.name[0] ? browser_field_named(br_wf.name, br_wf.nth, br_wf.form) : 0;
            if (n) {   /* the form's own copy, which a submit sends, changes too: quietly, as the text view's open N */
                char cmd[16] = "open "; unsigned o = 5; char dg[5]; unsigned z = 0, v = (unsigned)n;
                do dg[z++] = (char)('0' + v % 10); while (v /= 10); while (z) cmd[o++] = dg[--z];
                cmd[o] = 0;
                void (*old)(const char *) = cmd_out; cmd_out = br_sink; br_err[0] = 0; browse_command(cmd, o); cmd_out = old;
            }
            con_quiet = 1; uart_puts("browser: drawn control "); uart_dec((unsigned)n); uart_putc('\n');
            if (br_wf.el >= 0 && web_listens()) {   /* the page's scripts hear it: a box or radio is a click, a select its next value */
                char nv[64]; int vn = web_next_value(br_wf.node, nv, sizeof nv);
                if (vn >= 0 ? browser_script_type((unsigned)br_wf.el, nv, (unsigned)vn) : browser_script_click((unsigned)br_wf.el)) { browser_paint(0); br_go(); return; }
            }
            web_toggle(br_wf.node);
            browser_paint(0);
            return;
        }
        unsigned hn, num; const char *href = web_link_at(px, py, &hn);
        static char u[1032];   /* "browse " and a URL_MAX address */
        int ok = href && browser_resolve(href, hn, u + 7, &num);   /* the link under it, before a script can move it */
        int el = web_click_at(br_css(lx - br_x()), br_css(ly - (y - 4) + br_top * BR_ROW));
        if (el >= 0 && browser_script_click((unsigned)el)) {   /* 26.4.0: the page's scripts had it */
            browser_paint(0);   /* what they left, drawn now, so the next click finds it laid out */
            if (br_go() || web_prevented()) return;   /* 26.6.0: they sent the page on; or they kept it from following a link */
        }
        if (fk == 2 && br_wf.form >= 0) {   /* 26.7.0: a drawn submit button sends its form, as the text view's does */
            int n = browser_submit_of((unsigned)br_wf.form);
            con_quiet = 1; uart_puts("browser: drawn submit of form "); uart_dec((unsigned)br_wf.form); uart_putc('\n');
            if (n) br_follow((unsigned)n);
            return;
        }
        if (!ok) return;
        if (num) { br_follow(num); return; }   /* as the text view's link N: a form field, a checkbox or a page */
        for (unsigned i = 0; i < 7; i++) u[i] = "browse "[i];
        con_quiet = 1; uart_puts("browser: follows "); uart_puts(u + 7); uart_putc('\n');
        br_run(u);
        return;
    }
    if (lx < br_x() || lx >= br_x() + br_w() || ly < y) return;
    unsigned vi = (unsigned)br_top + (unsigned)((ly - y) / BR_ROW);
    if (vi >= br_n || (ly - y) / BR_ROW >= br_rows()) return;
    unsigned len; const char *t = browser_text(&len);
    char buf[128]; unsigned n = br_len[vi];
    for (unsigned k = 0; k < n; k++) buf[k] = t[br_off[vi] + k];
    buf[n] = 0;
    int s = (int)window_scale(), pick = 0;
    unsigned from = 0, e;
    for (unsigned num; (num = br_mark(buf, n, from, &e)); from = e) {   /* a link's text ends at its "[N]": the click picks the first one whose end is right of it */
        pick = (int)num;
        char sv = buf[e]; buf[e] = 0;
        int right = text_ok ? text_width(2, buf, 120 * s) / s : 0;
        buf[e] = sv;
        if (lx < br_x() + 6 + right) break;
    }
    if (!pick) return;
    br_follow((unsigned)pick);
}
