/* x86-64: the desktop (14.2.0), the first half of the 15.0 gate (the desktop in qemu-system-x86_64).

   This is the Pi's desktop built a third time, not a new one. Linked unchanged: the painters every desktop shares
   (kernel/gui_paint.c and kernel/dock_geom.c: the dock's tray and tiles, the window frame, the hover label, the arrow),
   the dock art (kernel/icon_art.h through drivers/png.c and drivers/inflate.c), and from arch/arm64 the wallpaper
   (wall.c: flat blue #3B6EA5 off the Pi) and the text engine (text.c over drivers/ttf.c: Tree Sans and its mono). This
   file is what arch/arm64/crash.c is on the Pi, the platform layer under them (window.h's pixel calls, gui_text, the
   menu mark), plus the first paint arch/arm64/desk.c's fb_desktop makes, at the Pi's sizes: the menu bar, the dock, the
   line above it and the Console with the boot log. Then input: the arrow follows the PS/2 mouse, the dock's hover label
   follows the arrow, and typed keys go to the Console's bottom row.

   main.c calls in from one loop, never from an interrupt. The framebuffer is the scanout itself (Bochs VRAM), so there
   is nothing to flush; the painters read it back as the wallpaper, as on the Pi, so each piece is drawn while only
   wallpaper sits under it. */
#include "desk.h"
#include "gui_paint.h"
#include "dock_geom.h"
#include "window.h"
#include "png.h"
#include "kheap.h"
#include "icon_art.h"
#include "boot_mark.h"
_Static_assert(ICON_ART_SIZE == GUI_ICON_ART_SIZE, "the dock art is the size gui_icon_art_scale reads");

/* arch/arm64/text.c and arch/arm64/wall.c, built from the Pi's files */
int text_init(void);
int text_draw(int which, const char *s, int x, int baseline, int px10, unsigned fg, unsigned *fb, unsigned pitch, int w, int h);
int text_width(int which, const char *s, int px10);
int wall_paint(unsigned *fb, unsigned pitch, int w, int h, int swap);
unsigned wall_px(int x, int y, int w, int h);

#define FB ((unsigned *)fb)       /* the painters' view of main.c's framebuffer */
#define MENUBAR_H 26              /* arch/arm64/kmain.h: GUI_MENUBAR_H on the 960x540 grid */
#define MENUBAR_RULE 0x00BDB8B0u  /* arch/arm64/kmain.h */
#define GLASS 128                 /* arch/arm64/settings.c: Glass, Standard, 128 of 256 white */
#define INK 0x001C1C1Eu
#define CON_FG 0x00202020u        /* arch/arm64/console.c */
#define CON_BG 0x00FFFFFFu
#define TRIBUTE_LINE "Great artists steal. Picasso"   /* arch/arm64/kmain.h: the quiet line above the dock */
#define DOCK_BAND_LIFT 6          /* arch/arm64/kmain.h: the hover band's copy starts this far above band_top */

static int sg(int v) { return v * (int)fb_h / 540; }   /* arch/arm64/main.c: a length on the 960x540 grid, at this screen's size */
static int sc(int v) { return v * (int)fb_h / 600; }   /* ...and on the 800x600 design */
int text_ok;                                            /* text_init found the faces */
void uart_puts(const char *s) { ser_puts(s); }          /* text.c's "fonts 3 of 3 ok" */

/* ---- the platform calls: drivers/window.h, kernel/gui_paint.h and kernel/dock_geom.h, as arch/arm64/crash.c answers them ---- */
int dock_scale_pct = 7;   /* the i386 and Pi default: a tile is 7 percent of the screen's height */
unsigned int window_scale(void) { return fb_h >= 1080 && fb_w >= 1600 ? 2 : 1; }   /* crash.c's rule; Bochs at 1024x768 is 1 */
unsigned int window_width(void) { return fb_w / window_scale(); }
unsigned int window_height(void) { return fb_h / window_scale(); }
int window_has_target(void) { return 0; }
void window_pixel_phys(int px, int py, unsigned int color) {
    if (px >= 0 && py >= 0 && px < (int)fb_w && py < (int)fb_h) FB[(unsigned)py * fb_w + (unsigned)px] = color;
}
unsigned int window_get_pixel_phys(int px, int py) {
    return px >= 0 && py >= 0 && px < (int)fb_w && py < (int)fb_h ? FB[(unsigned)py * fb_w + (unsigned)px] & 0x00FFFFFFu : 0;
}
void window_fill_rect_phys(int px, int py, int w, int h, unsigned int color) {
    for (int y = py; y < py + h; y++) for (int x = px; x < px + w; x++) window_pixel_phys(x, y, color);
}
void window_pixel(int x, int y, unsigned int color) { int s = (int)window_scale(); window_fill_rect_phys(x * s, y * s, s, s, color); }
void window_rect(int x, int y, int w, int h, unsigned int color) { int s = (int)window_scale(); window_fill_rect_phys(x * s, y * s, w * s, h * s, color); }
unsigned int gui_wallpaper_sample(int px, int py, int sway) { (void)sway; return window_get_pixel_phys(px, py); }
/* crash.c's text: Tree Sans at 12 on the logical grid, the baseline 12.5 below the line box's top; the icon text bold */
void gui_text(const char *s, int x, int y, unsigned int fg) {
    int k = (int)window_scale();
    if (text_ok) text_draw(2, s, x * k, y * k + 25 * k / 2, 120 * k, fg, FB, fb_w, (int)fb_w, (int)fb_h);
}
int gui_text_width(const char *s) { int k = (int)window_scale(); return text_ok ? text_width(2, s, 120 * k) / k : 0; }
void gui_icon_text(const char *s, int lx, int ly, int face, int mul, unsigned int fg) {
    int k = (int)window_scale(), px = (16 + 4 * face) * mul;
    if (text_ok) text_draw(1, s, lx * k, ly * k + px * 93 / 100, px * 10, fg, FB, fb_w, (int)fb_w, (int)fb_h);
}
int gui_icon_text_w(const char *s, int face, int mul) { int k = (int)window_scale(); return text_ok ? (text_width(1, s, (16 + 4 * face) * mul * 10) + k - 1) / k : 0; }

/* crash.c's menu_mark_paint at menu bar size (T under the stored 80 px): the tree from kernel/boot_mark.h, each screen pixel
   the mean of the stored pixels under it, blended in ink over what is there, its ground in MARK_GROUND */
static void menu_mark(int cx, int cy, int T, unsigned ink) {
    int ox = cx - T / 2, oy = cy - T / 2;
    for (int row = 0; row < T; row++) for (int col = 0; col < T; col++) {
        int c0 = col * MENU_MARK_W / T, c1 = (col + 1) * MENU_MARK_W / T, r0 = row * MENU_MARK_H / T, r1 = (row + 1) * MENU_MARK_H / T;
        if (c1 == c0) c1 = c0 + 1;
        if (r1 == r0) r1 = r0 + 1;
        int sum = 0, gsum = 0, n = (c1 - c0) * (r1 - r0);
        for (int y = r0; y < r1; y++) for (int x = c0; x < c1; x++) { sum += menu_mark_cov[y * MENU_MARK_W + x]; gsum += menu_mark_acc[y * MENU_MARK_W + x]; }
        unsigned a = (unsigned)(sum / n), g = (unsigned)(gsum / n);
        if (!a) continue;
        unsigned d = window_get_pixel_phys(ox + col, oy + row), out = 0;
        for (int sh = 0; sh <= 16; sh += 8)
            out |= ((((ink >> sh) & 0xFF) * (a - g) + ((MARK_GROUND >> sh) & 0xFF) * g + ((d >> sh) & 0xFF) * (255 - a)) / 255) << sh;
        window_pixel_phys(ox + col, oy + row, out);
    }
}

/* ---- the first paint, in fb_desktop's order ---- */

/* desk.c's menubar_base: glass, the wallpaper with GLASS/256 white mixed in per lane, closed by a one pixel rule; then
   desktop_chrome's mark and bold title. The Pi's Wi-Fi badge and signed-in name have nothing to show here. */
static void menubar(void) {
    int W = (int)fb_w, mb = sg(MENUBAR_H);
    unsigned a = GLASS, k = 256 - a;
    for (int y = 0; y < mb - 1; y++) for (int x = 0; x < W; x++) {
        unsigned c = FB[(unsigned)y * fb_w + (unsigned)x];
        FB[(unsigned)y * fb_w + (unsigned)x] = (((c >> 16 & 255) * k >> 8) + a) << 16 | (((c >> 8 & 255) * k >> 8) + a) << 8 | (((c & 255) * k >> 8) + a);
    }
    window_fill_rect_phys(0, mb - 1, W, 1, MENUBAR_RULE);
    menu_mark(sg(24), mb / 2, sg(20), INK);
    if (text_ok) text_draw(1, "Joshua Tree", sg(40), (mb + sg(8)) / 2, sg(130), INK, FB, fb_w, W, (int)fb_h);
}

/* crash.c's dock_tile and dock_paint: each slot's art decoded, scaled onto the tray colour and blitted, the decode rolled
   back with the heap. The Calendar tile keeps its plain art: there is no clock yet, as on a Pi before the network. */
static const char *const dock_names[GUI_ICON_COUNT] = {"Apps", "Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather", "Stocks", "Settings", "Trash"};
static int dock_tile(int slot) {
    static const int order[GUI_ICON_COUNT] = GUI_DOCK_DEFAULT_ORDER;
    int size = DOCK_ICON, pw = size * (int)window_scale(), drawn = 0;
    int icon = order[slot], cx = gui_slot_x(slot) + size / 2, cy_bottom = gui_dock_y0() + DOCK_PAD + size;
    gui_draw_icon_shadow(cx, cy_bottom, size);
    unsigned long mark = heap_mark();
    unsigned int *tile = kmalloc((unsigned)(pw * pw) * 4);
    unsigned char *art = 0;
    unsigned aw = 0, ah = 0, ach = 0;
    if (tile && png_decode(ICON_ART[icon], ICON_ART_LEN[icon], &art, &aw, &ah, &ach) == 0 && art && aw == ICON_ART_SIZE && ah == ICON_ART_SIZE && ach == 4) {
        gui_icon_art_scale(art, tile, pw, DOCK_TRAY_COLOR);
        gui_blit_tile(tile, cx - size / 2, cy_bottom - size, size, DOCK_TRAY_COLOR);
        drawn = 1;
    }
    heap_release(mark);
    return drawn;
}
static int dock_paint(void) {
    gui_draw_dock_tray();
    int drawn = 0;
    for (int slot = 0; slot < GUI_ICON_COUNT; slot++) drawn += dock_tile(slot);
    return drawn;
}

/* pointer.c's tribute_paint, on the flat wallpaper of the first paint */
static void tribute(void) {
    int W = (int)fb_w, band_y = gui_dock_band_top() * (int)window_scale();
    int tw = text_width(2, TRIBUTE_LINE, sc(110));
    if (text_ok) text_draw(2, TRIBUTE_LINE, (W - tw) / 2, band_y - sc(4), sc(110), 0x00F0F4F8, FB, fb_w, W, (int)fb_h);
}

/* The Console: fb_desktop's window (sc(500) x sc(350), sc(100) down, centred) in the shared frame with console_frame's
   white well, and con_layout's grid in the mono face. Its rows show the newest lines of the boot log that fit, cut at the
   right edge; the row under them is the input line. */
static int win_lx, win_ly, win_lw, win_lh;   /* the frame, logical */
static int con_x, con_y, con_cw, con_ch, con_base, con_px10, con_cols, con_rows;
static void con_text(const char *s, unsigned n, int col, int row) {   /* n characters of s at a cell, no wider than the grid */
    char t[128];
    unsigned k = 0;
    for (; k < n && k + 1 < sizeof t && col + (int)k < con_cols; k++) t[k] = s[k] >= ' ' && s[k] < 127 ? s[k] : '?';
    t[k] = 0;
    if (text_ok && k) text_draw(0, t, con_x + col * con_cw, con_y + row * con_ch + con_base, con_px10, CON_FG, FB, fb_w, (int)fb_w, (int)fb_h);
}
static void console(void) {
    int s = (int)window_scale(), win_w = sc(500), win_h = sc(350), win_x = ((int)fb_w - win_w) / 2, win_y = sc(100);
    win_lx = win_x / s; win_ly = win_y / s; win_lw = win_w / s; win_lh = win_h / s;
    gui_draw_window_frame(win_lx, win_ly, win_lw, win_lh, "Console");
    window_fill_rect_phys((win_lx + 8) * s, (win_ly + 30) * s, (win_lw - 16) * s, (win_lh - 38) * s, CON_BG);
    con_px10 = sc(133); con_ch = sc(16); con_base = sc(12);
    con_cw = text_ok ? text_width(0, "M", con_px10) : 8;
    if (con_cw < 1) con_cw = 8;
    con_x = win_x + sc(8); con_y = win_y + sc(32);   /* con_place */
    con_cols = (win_w - sc(12)) / con_cw;
    con_rows = (win_h - sc(46)) / con_ch - 1;
    unsigned n = boot_log_len, lines = 0;
    for (unsigned i = 0; i < n; i++) lines += boot_log[i] == '\n';
    unsigned skip = lines > (unsigned)con_rows ? lines - (unsigned)con_rows : 0, line = 0, start = 0;
    for (unsigned i = 0; i < n; i++) if (boot_log[i] == '\n') {
        if (line >= skip) con_text(boot_log + start, i - start, 0, (int)(line - skip));
        line++; start = i + 1;
    }
}

/* ---- input ---- */

/* the dock's hover label (crash.c's dock_hover, without the magnifier): the band from just above the label's reach to the
   bottom is kept once the desktop is painted, so a new label, or none, starts from the plain band */
static unsigned *band;
static int band_y, hover = -1;
static void dock_hover(int slot) {
    if (slot == hover || !band) return;
    for (unsigned i = 0; i < ((unsigned)fb_h - (unsigned)band_y) * fb_w; i++) FB[(unsigned)band_y * fb_w + i] = band[i];
    if (slot >= 0) gui_draw_dock_label(gui_slot_x(slot) + DOCK_ICON / 2, gui_dock_y0(), dock_names[slot]);
    hover = slot;
    ser_puts("JT64 desk hover ");
    if (slot < 0) ser_puts("none");
    else { ser_dec((unsigned)slot); ser_puts(" "); ser_puts(dock_names[slot]); }
    ser_puts("\n");
}
/* the arrow: what it covered comes back first, then the label follows the dock slot under it, then the arrow is saved
   and drawn at the new spot (logical pixels, as gui_paint.c's cursor takes them) */
void desk_pointer(int x, int y) {
    int s = (int)window_scale();
    gui_cursor_restore();
    dock_hover(gui_dock_hit_test(x / s, y / s));
    gui_cursor_save(x / s, y / s);
    gui_draw_cursor(x / s, y / s);
}

/* The Console's bottom row: "> " and the line being typed (its tail when it is longer than the row), then a caret. Enter
   ends the line on the serial port; Backspace takes a character back. */
static char line[96];
static unsigned line_n;
static void input_row(void) {
    int ax = cursor_saved_x, ay = cursor_saved_y, s = (int)window_scale();
    gui_cursor_restore();   /* the arrow may sit over the row */
    int y = con_y + con_rows * con_ch, room = con_cols - 3;
    window_fill_rect_phys(con_x, y, con_cols * con_cw, con_ch, CON_BG);
    const char *t = line;
    unsigned n = line_n;
    if ((int)n > room) { t += n - (unsigned)room; n = (unsigned)room; }
    con_text("> ", 2, 0, con_rows);
    con_text(t, n, 2, con_rows);
    window_fill_rect_phys(con_x + (2 + (int)n) * con_cw + 1, y + sc(2), 2 > s ? 2 : s, con_ch - sc(3), CON_FG);
    if (ax >= 0) { gui_cursor_save(ax, ay); gui_draw_cursor(ax, ay); }
}
/* PS/2 set 1 make codes 0x00 to 0x39, plain and with Shift; 0 is a key with no character (Esc, Tab, Ctrl, Shift, Alt) */
#define KEYS_LO "\0" "\0" "1234567890-=" "\b" "\0" "qwertyuiop[]" "\n" "\0" "asdfghjkl;'`" "\0" "\\" "zxcvbnm,./" "\0" "*" "\0" " "
#define KEYS_HI "\0" "\0" "!@#$%^&*()_+" "\b" "\0" "QWERTYUIOP{}" "\n" "\0" "ASDFGHJKL:\"~" "\0" "|"  "ZXCVBNM<>?" "\0" "*" "\0" " "
_Static_assert(sizeof KEYS_LO == 0x3B && sizeof KEYS_HI == 0x3B, "one character per make code 0x00 to 0x39");
static const char keymap[2][0x3B] = { KEYS_LO, KEYS_HI };
static int shift;
void desk_scancode(unsigned char code) {
    if (code == 0x2A || code == 0x36) { shift = 1; return; }    /* either Shift down */
    if (code == 0xAA || code == 0xB6) { shift = 0; return; }    /* and up */
    if (code >= 0x3A || !keymap[shift][code]) return;            /* a release (bit 7), or no character */
    char c = keymap[shift][code];
    if (c == '\n') { ser_puts("JT64 desk enter "); ser_puts(line); ser_puts("\n"); line_n = 0; }
    else if (c == '\b') { if (line_n) line_n--; }
    else if (line_n + 1 < sizeof line) line[line_n++] = c;
    line[line_n] = 0;
    if (c != '\n') { ser_puts("JT64 desk line "); ser_puts(line); ser_puts("\n"); }
    input_row();
}

/* ---- the paint ---- */

void desk_paint(int px, int py, int pointer) {
    int W = (int)fb_w, H = (int)fb_h, s = (int)window_scale(), mb = sg(MENUBAR_H);
    wall_paint(FB, fb_w, W, H, 0);
    text_ok = text_init();
    menubar();
    int icons = dock_paint();
    console();
    input_row();
    tribute();
    band_y = (gui_dock_band_top() - DOCK_BAND_LIFT) * s;
    band = kmalloc(((unsigned)H - (unsigned)band_y) * fb_w * 4);   /* outside any heap mark: kept for good */
    if (band) for (unsigned i = 0; i < ((unsigned)H - (unsigned)band_y) * fb_w; i++) band[i] = FB[(unsigned)band_y * fb_w + i];
    /* desk.c's own reading of what it drew (the "M1c fb ok" line): the bare wallpaper at three spots, the bar's rule, the
       bottom of the Console's white well */
    unsigned well = FB[(unsigned)((win_ly + win_lh - 8) * s - 2) * fb_w + fb_w / 2];
    int ok = well == CON_BG && FB[(unsigned)(mb - 1) * fb_w + fb_w / 2] == MENUBAR_RULE
          && FB[(unsigned)sc(300) * fb_w + 50] == wall_px(50, sc(300), W, H)
          && FB[(unsigned)(H - sc(8)) * fb_w + fb_w - 2] == wall_px(W - 2, H - sc(8), W, H)
          && FB[(unsigned)(mb + sc(40)) * fb_w + fb_w - 50] == wall_px(W - 50, mb + sc(40), W, H);
    ser_puts(ok ? "JT64 desk fb ok\n" : "JT64 desk fb FAIL\n");
    ser_puts("JT64 desk dock "); ser_dec((unsigned)icons); ser_puts(" of "); ser_dec(GUI_ICON_COUNT); ser_puts(" icons, tray at ");
    ser_dec((unsigned)gui_dock_x0()); ser_puts(" "); ser_dec((unsigned)gui_dock_y0()); ser_puts(", tile "); ser_dec((unsigned)DOCK_ICON); ser_puts("\n");
    ser_puts(band ? "JT64 desk hover band kept\n" : "JT64 desk hover band FAIL: no memory\n");
    if (pointer) desk_pointer(px, py);
    ser_puts("JT64 desk up\n");
}
