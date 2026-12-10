/* keys.c: cut out of main.c (the god-file split). Keyboard only: Spotlight and the Launchpad by key, the dock by key, and the desktop's chords. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "theme.h"   /* 19.12.0: Spotlight's, the Launchpad's and Mission Control's card follow Settings' Theme */
#define PANEL       (jt_themes[theme_clamp(ui_theme)].panel)
#define PANEL_INK   (jt_themes[theme_clamp(ui_theme)].panel_ink)
#define PANEL_HINT  (jt_themes[theme_clamp(ui_theme)].panel_hint)
#define PANEL_RULE  (jt_themes[theme_clamp(ui_theme)].panel_rule)
#define PANEL_CHIP  (jt_themes[theme_clamp(ui_theme)].panel_chip)
#define PANEL_GREY  (jt_themes[theme_clamp(ui_theme)].panel_grey)
/* ---- Keyboard only: the Pi has no mouse yet, and the Terminal (the agent's prompt) could only be opened by a click.
   F1 or Cmd+Space opens Spotlight, a small bar over the desktop: type to filter the dock's names, Up and Down to
   choose, Enter opens, Esc closes. With no pane holding the keys (the Console takes none), Left and Right move the
   dock's hover label, Enter opens that tile, Esc clears it. F2 or Ctrl+T opens the Terminal at once; Esc with the
   Terminal in front and no question running hands the keys back to the desktop (the Console). ---- */
int ask_pending(void);
int ask_select(unsigned pane);
int ask_char(unsigned code);                  /* ask.c: a key code as the character it types, Shift included */
#define SPOT_MAX 20                   /* rows the list holds (34 + 20 * 20 + 6 fits under the Pi's menu bar); 4.24.0: an empty query shows the first 20, typing finds the rest */
static char spot_text[24]; static unsigned spot_len;
int spot_sel, spot_hits[SPOT_MAX], spot_n, dock_sel = -1, ctrl_held, gui_held, alt_held;   /* Ctrl, Cmd (the GUI key), Alt or Option: either side */
unsigned *spot_under;          /* the pixels under the bar's largest size, or under the Launchpad's card, saved on open */
int spot_lx, spot_ly, spot_lh, spot_bw, spot_bh;   /* the bar on the logical grid; its height is what is drawn now; spot_bw x spot_bh is the box saved under (the bar at its tallest, or the Launchpad card) */
static int spot_match(const char *name) {   /* the typed text, case folded, anywhere in the name */
    if (!spot_len) return 1;
    for (unsigned i = 0; name[i]; i++) {
        unsigned k = 0;
        while (k < spot_len && name[i + k] && (name[i + k] | 32) == (spot_text[k] | 32)) k++;
        if (k == spot_len) return 1;
    }
    return 0;
}
static char card_disp[CARD_MAX][9]; static int card_n;   /* 6.53.0: the apps in JT/APPS as Spotlight shows them ("Sun"), read on open */
const char *spot_name(int slot) { return slot >= SPOT_CARD0 ? card_disp[slot - SPOT_CARD0] : slot == GUI_ICON_COUNT ? "Clock" : slot == GUI_ICON_COUNT + 1 ? "Brick" : slot == SPOT_MUSIC ? "Music" : slot == SPOT_BROWSER ? "Blackcomb" : slot == SPOT_BOOKS ? "Books" : slot == SPOT_CALC ? "Calculator" : slot == SPOT_FINDER ? "Finder" : slot == SPOT_SETTINGS ? "Settings" : slot == SPOT_GAME0 + 2 ? "Hamurapi" : slot == SPOT_GAME0 + 13 ? "Vancouver Vice" : slot >= SPOT_GAME0 ? game_names[slot - SPOT_GAME0] : dock_names[slot]; }
int spot_hmax(void) { return 34 + SPOT_ROW * SPOT_MAX + 6; }
static void spot_paint(void) {
    int s = (int)window_scale();
    spot_n = 0;
    for (int i = 1; i <= SPOT_LAST && spot_n < SPOT_MAX; i++) if ((i != SPOT_FINDER && spot_match(spot_name(i))) || (i == 1 && spot_len && spot_match("Finder")) || (i >= SPOT_GAME0 && spot_match(game_names[i - SPOT_GAME0])) || (i == SPOT_BROWSER && spot_match("Browser"))) spot_hits[spot_n++] = i;   /* 6.7.0: Blackcomb is still found as the Browser */
    for (int c = 0; c < card_n && spot_n < SPOT_MAX; c++) if (spot_match(card_disp[c])) spot_hits[spot_n++] = SPOT_CARD0 + c;
    if (spot_sel >= spot_n) spot_sel = spot_n ? spot_n - 1 : 0;
    cur_hide();
    int hmax = spot_hmax(), w = SPOT_W * s, h = hmax * s, x = spot_lx * s, y = spot_ly * s;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) fb[(unsigned)(y + j) * fb_pitch + (unsigned)(x + i)] = spot_under[j * w + i];   /* the desktop back, then the bar at its new height */
    spot_lh = 34 + SPOT_ROW * spot_n + (spot_n ? 6 : 0);
    gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, SPOT_W, spot_lh, PANEL, 10);
    window_rect(spot_lx + 12, spot_ly + 9, 3, 16, ui_accent);   /* the accent: a caret mark at the left of the typed line */
    gui_text(spot_len ? spot_text : "Open an app", spot_lx + 22, spot_ly + 9, spot_len ? PANEL_INK : PANEL_HINT);
    if (spot_n) gui_hairline_h(spot_lx + 10, spot_ly + 33, SPOT_W - 20, PANEL_RULE);
    for (int r = 0; r < spot_n; r++) {
        int ry = spot_ly + 37 + r * SPOT_ROW, on = r == spot_sel;
        if (on) window_rect(spot_lx + 8, ry, SPOT_W - 16, SPOT_ROW - 2, ui_accent);
        gui_text(spot_name(spot_hits[r]), spot_lx + 22, ry + 2, on ? 0x00FFFFFF : PANEL_INK);
    }
    fb_flush(x, y, w, h);
    cur_show();
    con_quiet = 1; uart_puts("spotlight: "); uart_puts(spot_text); uart_putc(' '); uart_dec((unsigned)spot_n); uart_putc('\n');
}
/* 4.1.2: the Launchpad, the Apps tile's card. It reuses Spotlight's whole mechanism: spot_live, the saved pixels (spot_under, sized for
   the bigger of the two), spot_close's restore, and the SPOT_* slot table, so one list (spot_name, slots 1..SPOT_LAST) drives both. */
#define LP_COLS 7                     /* 4.24.0: seven across keeps the entries (28 with Chess) to four rows */
/* The Finder is the Files tile (slot 1), so the grid has no cell for SPOT_FINDER: LP_N cells, slots 1..SPOT_LAST without it.
   Spotlight still finds "finder" as Files (spot_paint). */
#define LP_N (SPOT_LAST - 1)
#define LP_ROWS ((LP_N + LP_COLS - 1) / LP_COLS)
static int lp_slot(int k) { return k + 1 >= SPOT_FINDER ? k + 2 : k + 1; }   /* cell k to its slot number */
#define LP_CW 86                      /* a cell: the icon over its name */
#define LP_CH 78
#define LP_PAD 22
#define LP_TOP 20
#define LP_ICON 48
#define LP_W (LP_COLS * LP_CW + 2 * LP_PAD)
#define LP_H (LP_ROWS * LP_CH + 2 * LP_TOP)
static int lp_sel;
static int spot_buf(void) {   /* the saved-pixels buffer, taken once at the larger of the two boxes */
    if (!spot_under) {
        int s = (int)window_scale(), a = LP_W * LP_H, b = SPOT_W * spot_hmax();
        spot_under = kmalloc((unsigned)((a > b ? a : b) * s * s) * 4);
    }
    return spot_under != 0;
}
void spot_open(void) {
    if (spot_live || !fb) return;
    int s = (int)window_scale(), w = SPOT_W * s, h = spot_hmax() * s;
    spot_lx = ((int)fb_w / s - SPOT_W) / 2; spot_ly = sg(MENUBAR_H) / s + 24;
    if (!spot_buf()) { uart_puts("oom spotlight\n"); return; }
    spot_bw = SPOT_W; spot_bh = spot_hmax(); lp_mode = 0; mc_mode = 0;
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) spot_under[j * w + i] = fb[(unsigned)(spot_ly * s + j) * fb_pitch + (unsigned)(spot_lx * s + i)];
    spot_live = 1; spot_tree = 0; spot_len = 0; spot_text[0] = 0; spot_sel = 0;
    card_n = card_list(card_disp, CARD_MAX, card_unsigned_ok());
    for (int c = 0; c < card_n; c++) if (card_disp[c][0] >= 'a' && card_disp[c][0] <= 'z') card_disp[c][0] -= 32;
    con_quiet = 1; uart_puts("spotlight open\n");
    spot_paint();
}
extern int tree_cw, tree_ch;   /* desk.c */
void spot_close(void) {
    if (!spot_live) return;
    int s = (int)window_scale(), w = (spot_tree ? tree_cw : spot_bw) * s, h = (spot_tree ? tree_ch : spot_bh) * s, x = spot_lx * s, y = spot_ly * s;   /* 7.6.0: the tree card's own size, the menu's or About's */
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) fb[(unsigned)(y + j) * fb_pitch + (unsigned)(x + i)] = spot_under[j * w + i];
    fb_flush(x, y, w, h);
    spot_live = 0;
    con_quiet = 1; uart_puts(spot_tree ? "treemenu close\n" : lp_mode ? "launchpad close\n" : mc_mode ? "mission control close\n" : "spotlight close\n");
    spot_tree = 0; lp_mode = 0; mc_mode = 0;
    cur_show();
    if (app_front && app_shown) app_paint();   /* frames the app presented under the bar were held back */
}
int lp_on_arm(int slot) {   /* the slot starts something here: a kernel-drawn window, the Terminal, or an EL0 app in user_apps; else it is greyed */
    if (slot == 6 || slot == 7 || slot == SPOT_CALC || slot == SPOT_SETTINGS || slot == SPOT_BROWSER || slot == GUI_ICON_COUNT || slot == GUI_ICON_COUNT + 1) return 1;
    const char *name = dock_app_name(slot);
    for (const struct user_app *a = user_apps; a->name; a++) {
        unsigned i = 0;
        while (name[i] && (name[i] | 32) == a->name[i]) i++;
        if (!name[i] && !a->name[i]) return 1;
    }
    return 0;
}
int lp_art(int slot) {   /* the ICON_ART slot of an entry: a dock tile's own art, else the app's APPS[] art (Brick has none of its own: the apps glyph; 7.8.0 Settings is a dock tile with its own gear) */
    static const int order[GUI_ICON_COUNT] = GUI_DOCK_DEFAULT_ORDER;
    return slot < GUI_ICON_COUNT ? order[slot] : slot == GUI_ICON_COUNT ? 23 : slot == GUI_ICON_COUNT + 1 ? GUI_APPS_FOLDER : slot == SPOT_MUSIC ? 24 : slot == SPOT_BROWSER ? 19 : slot == SPOT_BOOKS ? 31
         : slot == SPOT_FINDER ? 0 : slot == SPOT_GAME0 ? 30 : slot == SPOT_GAME0 + 1 ? 13 : slot == SPOT_GAME0 + 2 ? 26 : slot == SPOT_GAME0 + 3 ? 9 : slot == SPOT_GAME0 + 10 ? 25 : slot == SPOT_GAME0 + 11 ? 40 : slot == SPOT_GAME0 + 9 ? 29 : slot == SPOT_GAME0 + 12 ? 11 : slot == SPOT_GAME0 + 13 ? 41 : slot >= SPOT_GAME0 + 4 ? 32 + (slot - SPOT_GAME0 - 4) : 17;   /* 4.24.0: Solitaire to Snake are APPS 32 to 36, Chess 29 (16.0.0) */
}
static void lp_tile(int icon, int x, int y, int size, unsigned under, int grey) {   /* one icon, the dock tile's art on the card (or its selection plate); grey draws it washed out */
    int pw = size * (int)window_scale();
    unsigned long mark = heap_mark();
    unsigned int *tile = kmalloc((unsigned)(pw * pw) * 4);
    unsigned char *art = 0; unsigned aw = 0, ah = 0, ach = 0;
    if (tile && png_decode(icon_art[icon], icon_art_len[icon], &art, &aw, &ah, &ach) == 0 && art && aw == ICON_ART_SIZE && ah == ICON_ART_SIZE && ach == 4) {
        gui_icon_art_scale(art, tile, pw, under);
        if (icon == 2) { int t = cal_today(); if (t >= 0) cal_overlay(tile, pw, t); }
        if (grey) for (int i = 0; i < pw * pw; i++) {
            unsigned c = tile[i]; if (c == under) continue;
            unsigned g = (((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255)) / 3, o = 0;
            for (int sh = 16; sh >= 0; sh -= 8) o |= ((g * 2 + ((under >> sh) & 255) * 3) / 5) << sh;
            tile[i] = o;
        }
        gui_blit_tile(tile, x, y, size, under);
    }
    heap_release(mark);
}
static void lp_paint(void) {
    int s = (int)window_scale(), w = LP_W * s, h = LP_H * s, x = spot_lx * s, y = spot_ly * s;
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) fb[(unsigned)(y + j) * fb_pitch + (unsigned)(x + i)] = spot_under[j * w + i];
    gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, LP_W, LP_H, PANEL, 12);
    for (int k = 0; k < LP_N; k++) {
        int slot = lp_slot(k), cx = spot_lx + LP_PAD + (k % LP_COLS) * LP_CW, cy = spot_ly + LP_TOP + (k / LP_COLS) * LP_CH;
        int on = k == lp_sel, grey = !lp_on_arm(slot);
        unsigned under = on ? ui_accent : PANEL;
        if (on) window_rect(cx + 3, cy + 1, LP_CW - 6, LP_CH - 2, under);
        lp_tile(lp_art(slot), cx + (LP_CW - LP_ICON) / 2, cy + 6, LP_ICON, under, grey);
        const char *name = spot_name(slot);
        gui_text(name, cx + (LP_CW - gui_text_width(name)) / 2, cy + 6 + LP_ICON + 5, on ? 0x00FFFFFF : grey ? PANEL_GREY : PANEL_INK);
    }
    fb_flush(x, y, w, h);
    cur_show();
    con_quiet = 1; uart_puts("launchpad: "); uart_dec((unsigned)lp_slot(lp_sel)); uart_putc(' '); uart_puts(spot_name(lp_slot(lp_sel))); uart_putc('\n');
}
void lp_open(void) {
    if (spot_live || !fb) return;
    int s = (int)window_scale(), w = LP_W * s, h = LP_H * s, top = sg(MENUBAR_H) / s, bot = gui_dock_band_top();
    spot_lx = ((int)fb_w / s - LP_W) / 2; spot_ly = top + (bot - top - LP_H) / 2;
    if (spot_ly < top + 4) spot_ly = top + 4;
    if (!spot_buf()) { uart_puts("oom launchpad\n"); return; }
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) spot_under[j * w + i] = fb[(unsigned)(spot_ly * s + j) * fb_pitch + (unsigned)(spot_lx * s + i)];
    spot_bw = LP_W; spot_bh = LP_H; spot_live = 1; lp_mode = 1; lp_sel = 0;
    con_quiet = 1; uart_puts("launchpad open "); uart_dec(LP_N); uart_putc('\n');
    lp_paint();
}
static void lp_pick(int slot) { spot_close(); dock_activate(slot); }
void lp_click(int lx, int ly) {
    int cx = lx - spot_lx - LP_PAD, cy = ly - spot_ly - LP_TOP;
    if (lx < spot_lx || ly < spot_ly || lx >= spot_lx + LP_W || ly >= spot_ly + LP_H) { spot_close(); return; }   /* outside the card */
    if (cx < 0 || cy < 0 || cx >= LP_COLS * LP_CW || cy >= LP_ROWS * LP_CH) return;
    int k = cy / LP_CH * LP_COLS + cx / LP_CW;
    if (k < LP_N) lp_pick(lp_slot(k));
}
static int lp_key(unsigned code) {   /* arrows move the selection, Enter opens it, Esc closes; every other key is the card's too */
    if (code == 1) spot_close();
    else if (code == 28 || code == 96) lp_pick(lp_slot(lp_sel));
    else {
        int k = lp_sel;
        if (code == 105 && k % LP_COLS) k--;
        else if (code == 106 && k % LP_COLS < LP_COLS - 1 && k + 1 < LP_N) k++;
        else if (code == 103 && k >= LP_COLS) k -= LP_COLS;
        else if (code == 108 && k + LP_COLS < LP_N) k += LP_COLS;
        if (k != lp_sel) { lp_sel = k; lp_paint(); }
    }
    return 1;
}
/* 11.2.0, Mission Control (Ctrl+Up; again, or Esc, closes it): the four desktops as chips along the top, this desktop's app
   windows as thumbnails below, as on a Mac. A click or Enter on a window brings it up, a click on a chip (or 1 to 4, or
   Ctrl+Left and Ctrl+Right) goes to that desktop. A third card on Spotlight's machinery at the Launchpad's size, so its saved
   pixels, spot_close and every gate an open card already closes (clicks, an app's new frames, the traffic lights) hold here.
   ponytail: a still picture taken as it opens, app windows only (the Console stays behind the card, and Settings, Blackcomb,
   Brick, the clock and the Calculator close, as on a desktop switch); live thumbnails when someone misses them. */
int mc_mode;
static int mc_n, mc_sel, mc_r[APP_SLOTS][4];
static unsigned char mc_slot[APP_SLOTS];
#define MC_CHIP_W 110
#define MC_CHIP_H 26
#define MC_ACCENT ui_accent
static int mc_chip_x(int k) { return spot_lx + (LP_W - (4 * MC_CHIP_W + 3 * 10)) / 2 + k * (MC_CHIP_W + 10); }
static int mc_chip_y(void) { return spot_ly + 14; }
static void mc_ring(int i, unsigned c) {   /* the selection: a 3 px ring just outside the thumbnail */
    int *r = mc_r[i], s = (int)window_scale();
    window_rect(r[0] - 4, r[1] - 4, r[2] + 8, 3, c); window_rect(r[0] - 4, r[1] + r[3] + 1, r[2] + 8, 3, c);
    window_rect(r[0] - 4, r[1] - 1, 3, r[3] + 2, c); window_rect(r[0] + r[2] + 1, r[1] - 1, 3, r[3] + 2, c);
    fb_flush((r[0] - 4) * s, (r[1] - 4) * s, (r[2] + 8) * s, (r[3] + 8) * s);
}
void mc_open(void) {
    if (spot_live || !fb) return;
    int s = (int)window_scale(), w = LP_W * s, h = LP_H * s, top = sg(MENUBAR_H) / s, bot = gui_dock_band_top();
    if (!spot_buf()) { uart_puts("oom mission control\n"); return; }
    settings_close(); brick_close(); clock_close(); browser_close(); calc_close();
    spot_lx = ((int)fb_w / s - LP_W) / 2; spot_ly = top + (bot - top - LP_H) / 2;
    if (spot_ly < top + 4) spot_ly = top + 4;
    mc_n = (int)app_zn; mc_sel = 0;
    int ax = spot_lx + 14, ay = spot_ly + 54, aw = LP_W - 28, ah = LP_H - 68;
    int cols = mc_n > 2 ? 2 : mc_n ? mc_n : 1, rows = mc_n > 2 ? 2 : 1, cw = aw / cols, ch = ah / rows;
    unsigned long mark = heap_mark();
    unsigned *th[APP_SLOTS] = {0};
    fb_hold(); cur_hide(); cur_frozen++;   /* each window is drawn alone in the back buffer for its picture: none of it, nor the arrow, reaches the screen */
    for (int i = 0; i < mc_n; i++) {
        struct app *a = &apps[app_z[i]];
        int tw = cw - 24, tt = a->lw ? tw * a->lh / a->lw : 0;
        if (tt > ch - 24) { tt = ch - 24; tw = a->lh ? tt * a->lw / a->lh : 0; }
        mc_slot[i] = app_z[i];
        mc_r[i][0] = ax + i % cols * cw + (cw - tw) / 2; mc_r[i][1] = ay + i / cols * ch + (ch - tt) / 2; mc_r[i][2] = tw; mc_r[i][3] = tt;
        if (tw > 0 && tt > 0) th[i] = kmalloc((unsigned)(tw * s * tt * s) * 4);
        if (th[i]) app_thumb(app_z[i], th[i], tw * s, tt * s);
    }
    desk_redraw();   /* the desktop as it stood, then the card over it */
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) spot_under[j * w + i] = fb[(unsigned)(spot_ly * s + j) * fb_pitch + (unsigned)(spot_lx * s + i)];
    spot_bw = LP_W; spot_bh = LP_H; spot_live = 1; mc_mode = 1; lp_mode = 0; spot_tree = 0;
    gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, LP_W, LP_H, PANEL, 12);
    for (int k = 0; k < 4; k++) {
        char t[] = "Desktop 1"; t[8] = (char)('1' + k);
        int on = k == space_now(), x = mc_chip_x(k), y = mc_chip_y();
        window_rect(x, y, MC_CHIP_W, MC_CHIP_H, on ? MC_ACCENT : PANEL_CHIP);
        gui_text(t, x + (MC_CHIP_W - gui_text_width(t)) / 2, y + 5, on ? 0x00FFFFFF : PANEL_INK);
    }
    for (int i = 0; i < mc_n; i++) {
        int *r = mc_r[i], tw = r[2] * s;
        if (th[i]) for (int y = 0; y < r[3] * s; y++) for (int x = 0; x < tw; x++) fb[(unsigned)(r[1] * s + y) * fb_pitch + (unsigned)(r[0] * s + x)] = th[i][y * tw + x];
        else window_rect(r[0], r[1], r[2], r[3], PANEL_CHIP);
    }
    if (!mc_n) { const char *e = "No windows on this desktop"; gui_text(e, spot_lx + (LP_W - gui_text_width(e)) / 2, ay + ah / 2 - 8, PANEL_HINT); }
    heap_release(mark);
    fb_flush(spot_lx * s, spot_ly * s, w, h);
    if (mc_n) mc_ring(0, MC_ACCENT);
    cur_frozen--; cur_show(); fb_release();
    con_quiet = 1; uart_puts("mission control open, desktop "); uart_dec((unsigned)space_now() + 1); uart_puts(", "); uart_dec((unsigned)mc_n); uart_puts(" windows\n");
}
static void mc_pick(int i) { unsigned sl = mc_slot[i]; spot_close(); ap = &apps[sl]; app_raise(); con_quiet = 1; uart_puts("mission control: "); uart_puts(ap->cur ? ap->cur->name : "?"); uart_putc('\n'); }
static void mc_desk(int k) { spot_close(); space_switch(k); }
void mc_click(int lx, int ly) {
    if (lx < spot_lx || ly < spot_ly || lx >= spot_lx + LP_W || ly >= spot_ly + LP_H) { spot_close(); return; }   /* outside the card */
    for (int k = 0; k < 4; k++) if (in_box(lx, ly, mc_chip_x(k), mc_chip_y(), MC_CHIP_W, MC_CHIP_H)) { mc_desk(k); return; }
    for (int i = 0; i < mc_n; i++) if (in_box(lx, ly, mc_r[i][0], mc_r[i][1], mc_r[i][2], mc_r[i][3])) { mc_pick(i); return; }
}
static int mc_key(unsigned code) {   /* every key is the card's while it is up */
    if (code == 1 || (ctrl_held && code == 103)) spot_close();
    else if (ctrl_held && (code == 105 || code == 106)) mc_desk(space_now() + (code == 106 ? 1 : -1));
    else if (code >= 2 && code <= 5) mc_desk((int)code - 2);   /* 1 to 4 */
    else if ((code == 28 || code == 96) && mc_n) mc_pick(mc_sel);
    else if ((code == 105 || code == 106) && mc_n > 1) {
        mc_ring(mc_sel, PANEL);
        mc_sel = (mc_sel + (code == 106 ? 1 : mc_n - 1)) % mc_n;
        mc_ring(mc_sel, MC_ACCENT);
        con_quiet = 1; uart_puts("mission control: selected "); uart_dec((unsigned)mc_sel); uart_putc('\n');
    }
    return 1;
}
int spot_key(unsigned code) {   /* a key down with the bar open: every key is Spotlight's */
    if (spot_tree) { tree_key(code); return 1; }
    if (lp_mode) return lp_key(code);
    if (mc_mode) return mc_key(code);
    if (code == 1) spot_close();
    else if (code == 28 || code == 96) { int slot = spot_n ? spot_hits[spot_sel] : -1; spot_close(); if (slot >= 0) dock_activate(slot); }
    else if (code == 103) { if (spot_sel > 0) spot_sel--; spot_paint(); }
    else if (code == 108) { if (spot_sel + 1 < spot_n) spot_sel++; spot_paint(); }
    else if (code == 14) { if (spot_len) spot_text[--spot_len] = 0; spot_sel = 0; spot_paint(); }
    else { int ch = ask_char(code); if (ch >= ' ' && ch < 127 && spot_len + 1 < sizeof spot_text) { spot_text[spot_len++] = (char)ch; spot_text[spot_len] = 0; spot_sel = 0; spot_paint(); } }
    return 1;
}
void dock_select(int slot) { dock_unmagnify(); dock_sel = slot; hover_slot = slot; dock_hover(slot); reader_focus(slot); }
