/* keys.c: cut out of main.c (the god-file split). Keyboard only: Spotlight and the Launchpad by key, the dock by key, and the desktop's chords. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "theme.h"   /* 19.12.0: Spotlight's, the Launchpad's and Mission Control's card follow Settings' Theme (PANEL...) */
/* ---- Keyboard only: the Pi has no mouse yet, and the Terminal (the agent's prompt) could only be opened by a click.
   F1 or Cmd+Space opens Spotlight, a small bar over the desktop: type to filter the dock's names, Up and Down to
   choose, Enter opens, Esc closes. With no pane holding the keys (the Console takes none), Left and Right move the
   dock's hover label, Enter opens that tile, Esc clears it. F2 or Ctrl+T opens the Terminal at once; Esc with the
   Terminal in front and no question running hands the keys back to the desktop (the Console). ---- */
int ask_pending(void);
int ask_select(unsigned pane);
int ask_char(unsigned code);                  /* ask.c: a key code as the character it types, Shift included */
#define SPOT_MAX 20                   /* rows the list holds (34 + 20 * 20 + 6 fits under the Pi's menu bar); 4.24.0: an empty query shows the first 20, typing finds the rest */
static char spot_text[64]; static unsigned spot_len;   /* 30.9.0: long enough for "switch to dark mode and make the dock bigger" */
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
#include "findidx_types.h"
/* 30.9.0, for 36: one box for everything. Beside the apps: notes, songs, files and people off the card (findidx.h, read as the box
   opens), something to do when the words are a request the Pi carries out ("dark mode", "remind me to call Ann"), and, last,
   Ask Samantha with the words as typed. Each row is ranked by where the words fall in its name: at the start, at a word, inside. */
#define FIND_MAX 96
static struct find_item finds[FIND_MAX]; static int find_n;
enum { SK_APP, SK_FIND, SK_DO, SK_ASK };
static unsigned char spot_kind[SPOT_MAX];
int sam_can(const char *q, unsigned n);   /* ask.c: 1 when the Pi does this itself */
void sam_command(const char *q, unsigned n);
static int spot_score(const char *name) {   /* 3 the name starts with it, 2 a word in it does, 1 it is inside, 0 not there */
    if (!spot_len) return 1;
    int best = 0;
    for (unsigned i = 0; name[i]; i++) {
        unsigned k = 0;
        while (k < spot_len && name[i + k] && (name[i + k] | 32) == (spot_text[k] | 32)) k++;
        if (k == spot_len) { int s = !i ? 3 : name[i - 1] == ' ' || name[i - 1] == '/' || name[i - 1] == '-' ? 2 : 1; if (s > best) best = s; }
    }
    return best;
}
static const char *const kind_word[] = {"", "Note", "Song", "File", "Person"};
static char card_disp[CARD_MAX][9]; static int card_n;   /* 6.53.0: the apps in JT/APPS as Spotlight shows them ("Sun"), read on open */
const char *spot_name(int slot) { return slot >= SPOT_CARD0 ? card_disp[slot - SPOT_CARD0] : slot == GUI_ICON_COUNT ? "Clock" : slot == GUI_ICON_COUNT + 1 ? "Brick" : slot == SPOT_MUSIC ? "Music" : slot == SPOT_BROWSER ? "Blackcomb" : slot == SPOT_BOOKS ? "Books" : slot == SPOT_CALC ? "Calculator" : slot == SPOT_FINDER ? "Finder" : slot == SPOT_SETTINGS ? "Settings" : slot == SPOT_GAME0 + 2 ? "Hamurapi" : slot == SPOT_GAME0 + 13 ? "Vancouver Vice" : slot == SPOT_GAME0 + 16 ? "Ho Ho Horde" : slot == SPOT_GAME0 + 41 ? "Lantern Jack" : slot >= SPOT_GAME0 ? game_names[slot - SPOT_GAME0] : dock_names[slot]; }
int spot_hmax(void) { return 34 + SPOT_ROW * SPOT_MAX + 6; }
static void spot_paint(void) {
    int s = (int)window_scale();
    spot_n = 0;
    int doable = spot_len > 3 && sam_can(spot_text, spot_len);
    if (doable) { spot_kind[spot_n] = SK_DO; spot_hits[spot_n++] = 0; }   /* a request comes first: it is what was typed */
    for (int i = 1; i <= SPOT_LAST && spot_n < SPOT_MAX; i++) if ((i != SPOT_FINDER && spot_match(spot_name(i))) || (i == 1 && spot_len && spot_match("Finder")) || (i >= SPOT_GAME0 && spot_match(game_names[i - SPOT_GAME0])) || (i == SPOT_BROWSER && spot_match("Browser"))) spot_hits[spot_n++] = i;   /* 6.7.0: Blackcomb is still found as the Browser */
    for (int c = 0; c < card_n && spot_n < SPOT_MAX; c++) if (spot_match(card_disp[c])) spot_hits[spot_n++] = SPOT_CARD0 + c;
    for (int r = doable; r < spot_n; r++) spot_kind[r] = SK_APP;
    if (spot_len) {   /* the apps by score, a name that starts with the words first; then everything else on the card the same way */
        for (int i = doable + 1; i < spot_n; i++) for (int j = i; j > doable && spot_score(spot_name(spot_hits[j])) > spot_score(spot_name(spot_hits[j - 1])); j--) { int t = spot_hits[j]; spot_hits[j] = spot_hits[j - 1]; spot_hits[j - 1] = t; }
        int apps_end = spot_n;
        for (int sc = 3; sc >= 1; sc--) for (int f = 0; f < find_n && spot_n < SPOT_MAX - 1; f++) if (spot_score(finds[f].label) == sc) { spot_kind[spot_n] = SK_FIND; spot_hits[spot_n++] = f; }
        for (int i = apps_end; i < spot_n && apps_end > doable; i++)   /* a note or file whose name starts with the words beats an app that only holds them */
            if (spot_score(finds[spot_hits[i]].label) == 3 && spot_score(spot_name(spot_hits[doable])) < 3) {
                int h = spot_hits[i]; for (int j = i; j > doable; j--) { spot_hits[j] = spot_hits[j - 1]; spot_kind[j] = spot_kind[j - 1]; }
                spot_hits[doable] = h; spot_kind[doable] = SK_FIND; apps_end++;
            }
        if (spot_len > 1 && spot_n < SPOT_MAX) { spot_kind[spot_n] = SK_ASK; spot_hits[spot_n++] = 0; }
    }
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
        const char *label = spot_kind[r] == SK_APP ? spot_name(spot_hits[r]) : spot_kind[r] == SK_FIND ? finds[spot_hits[r]].label : spot_text, *tag = spot_kind[r] == SK_APP ? "App" : spot_kind[r] == SK_FIND ? kind_word[finds[spot_hits[r]].kind] : spot_kind[r] == SK_DO ? "Do it" : "Ask Samantha";
        if (spot_kind[r] == SK_ASK || spot_kind[r] == SK_DO) { int tw = gui_text_width(tag); gui_text(label, spot_lx + 22, ry + 2, on ? 0x00FFFFFF : PANEL_INK); window_rect(spot_lx + SPOT_W - 30 - tw, ry + 2, tw + 12, SPOT_ROW - 6, on ? 0x00FFFFFF : PANEL); gui_text(tag, spot_lx + SPOT_W - 24 - tw, ry + 2, on ? ui_accent : PANEL_HINT); continue; }
        gui_text(label, spot_lx + 22, ry + 2, on ? 0x00FFFFFF : PANEL_INK);
        gui_text(tag, spot_lx + SPOT_W - 24 - gui_text_width(tag), ry + 2, on ? 0x00FFFFFF : PANEL_HINT);
    }
    fb_flush(x, y, w, h);
    cur_show();
    int apps = 0; for (int r = 0; r < spot_n; r++) apps += spot_kind[r] == SK_APP;
    con_quiet = 1; uart_puts("spotlight: "); uart_puts(spot_text); uart_putc(' '); uart_dec((unsigned)apps); uart_putc('\n');   /* the apps, as since 4.x */
    if (spot_len && spot_n) {   /* 30.9.0: what Enter opens, for the checks */
        int k = spot_kind[0]; con_quiet = 1; uart_puts("spotlight first: "); uart_puts(k == SK_APP ? "app " : k == SK_DO ? "do " : k == SK_ASK ? "ask " : kind_word[finds[spot_hits[0]].kind]);
        if (k == SK_FIND) uart_putc(' ');
        uart_puts(k == SK_APP ? spot_name(spot_hits[0]) : k == SK_FIND ? finds[spot_hits[0]].label : spot_text); uart_putc('\n');
    }
}
/* Enter on a row of anything but an app (30.9.0): a note opens in Notes, a song plays, a file shows in Files, a person's number and
   address show in the menu bar, and a request or a question goes to Samantha in her own window. */
void menubar_notify(const char *message); int app_dock(const char *name); void ufile_args_next(const char *s, unsigned n);
static void spot_go(int kind, int at) {
    static char words[64];
    if (kind == SK_DO || kind == SK_ASK) {
        unsigned n = 0; for (; n < spot_len; n++) words[n] = spot_text[n];
        dock_activate(7); sam_command(words, n);   /* the Samantha tile: her window, then the words as if said */
        return;
    }
    const struct find_item *f = &finds[at]; unsigned n = 0; while (f->arg[n]) n++;
    if (f->kind == FK_PERSON) { char t[96]; unsigned k = 0; for (const char *s = f->label; *s && k < 40; ) t[k++] = *s++; t[k++] = ':'; t[k++] = ' '; for (const char *s = f->detail; *s && k < 94; ) t[k++] = *s++; t[k] = 0; menubar_notify(t); return; }
    ufile_args_next(f->arg, n);
    con_quiet = 1; uart_puts("spotlight opens "); uart_puts(f->arg); uart_putc('\n');
    if (!app_dock(f->kind == FK_NOTE ? "notes" : f->kind == FK_SONG ? "music" : "finder")) { con_quiet = 1; uart_puts("spotlight: it would not open\n"); }
    ufile_args_next("", 0);
}
/* 4.1.2: the Launchpad, the Apps tile's card. It reuses Spotlight's whole mechanism: spot_live, the saved pixels (spot_under, sized for
   the bigger of the two), spot_close's restore, and the SPOT_* slot table, so one list (spot_name, slots 1..SPOT_LAST) drives both. */
#define LP_COLS 9                     /* 30.41.0: nine across and five rows, on an 800 px screen too; 30.45.0: pages after that */
#define LP_PER (LP_COLS * 5)
/* The Finder is the Files tile (slot 1), so the grid has no cell for SPOT_FINDER, and (26.20.0) none for the Trash, which is
   no app: LP_N cells, slots 1..SPOT_LAST without those two. Spotlight still finds "finder" as Files (spot_paint). */
#define LP_TRASH (GUI_ICON_COUNT - 1)
#define LP_N (SPOT_LAST - 2)
#define LP_ROWS (LP_N > LP_PER ? LP_PER / LP_COLS : (LP_N + LP_COLS - 1) / LP_COLS)
#define LP_PAGES ((LP_N + LP_PER - 1) / LP_PER)
#define LP_DOT 16                     /* a page dot and the room round it, in the card's bottom margin */
static int lp_slot(int k) { int s = k + 1; if (s >= LP_TRASH) s++; return s >= SPOT_FINDER ? s + 1 : s; }   /* cell k to its slot number */
#define LP_CW 82                      /* a cell: the icon over its name */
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
    dock_settle();
    spot_bw = SPOT_W; spot_bh = spot_hmax(); lp_mode = 0; mc_mode = 0;
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) spot_under[j * w + i] = fb[(unsigned)(spot_ly * s + j) * fb_pitch + (unsigned)(spot_lx * s + i)];
    spot_live = 1; spot_tree = 0; spot_len = 0; spot_text[0] = 0; spot_sel = 0;
    card_n = card_list(card_disp, CARD_MAX, card_unsigned_ok());
    find_n = find_index(finds, FIND_MAX);   /* 30.9.0: the card, as it is now */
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
static const unsigned char late_art[] = {20, 8, 12, 10, 14, 15, 27, 21, 16, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64};   /* 30.41.0: Epiphany, Scrounger, Patois, Kernel, Melete, Fieldbook, Airwell, Portfolio, Contacts; 30.42.0 Eponym; 30.43.0 Pan; 30.44.0 Plain; 30.45.0 Elah; 30.46.0 Bugle; 30.47.0 Cartons; 30.48.0 Costanza; 30.49.0 Sighting; 30.50.0 Talli; 30.51.0 Comfrey; 30.52.0 Doorstock; 30.54.0 Flamingo; 30.55.0 Atlin; 30.56.0 Temida */
int lp_art(int slot) {   /* the ICON_ART slot of an entry: a dock tile's own art, else the app's APPS[] art (Brick has none of its own: the apps glyph; 7.8.0 Settings is a dock tile with its own gear) */
    static const int order[GUI_ICON_COUNT] = GUI_DOCK_DEFAULT_ORDER;
    return slot < GUI_ICON_COUNT ? order[slot] : slot == GUI_ICON_COUNT ? 23 : slot == GUI_ICON_COUNT + 1 ? GUI_APPS_FOLDER : slot == SPOT_MUSIC ? 24 : slot == SPOT_BROWSER ? 19 : slot == SPOT_BOOKS ? 31
         : slot == SPOT_FINDER ? 0 : slot == SPOT_GAME0 ? 30 : slot == SPOT_GAME0 + 1 ? 13 : slot == SPOT_GAME0 + 2 ? 26 : slot == SPOT_GAME0 + 3 ? 9 : slot == SPOT_GAME0 + 10 ? 25 : slot == SPOT_GAME0 + 11 ? 40 : slot == SPOT_GAME0 + 9 ? 29 : slot == SPOT_GAME0 + 12 ? 11 : slot == SPOT_GAME0 + 13 ? 41 : slot == SPOT_GAME0 + 14 ? 22 : slot == SPOT_GAME0 + 15 ? GUI_APPS_FOLDER /* 30.40.0: Voxel has no art yet, as Brick */ : slot == SPOT_GAME0 + 16 ? 42 : slot >= SPOT_GAME0 + 17 ? late_art[slot - SPOT_GAME0 - 17] : slot >= SPOT_GAME0 + 4 ? 32 + (slot - SPOT_GAME0 - 4) : 17;   /* 4.24.0: Solitaire to Snake are APPS 32 to 36, Chess 29 (16.0.0) */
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
static int lp_dots_x(void) { return spot_lx + (LP_W - LP_PAGES * LP_DOT) / 2; }
static void lp_paint(void) {
    int s = (int)window_scale(), w = LP_W * s, h = LP_H * s, x = spot_lx * s, y = spot_ly * s;
    cur_hide();
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) fb[(unsigned)(y + j) * fb_pitch + (unsigned)(x + i)] = spot_under[j * w + i];
    gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, LP_W, LP_H, PANEL, 12);
    int first = lp_sel / LP_PER * LP_PER;   /* the page the selection is on */
    for (int p = 0; LP_PAGES > 1 && p < LP_PAGES; p++)
        gui_fill_circle(lp_dots_x() + p * LP_DOT + LP_DOT / 2, spot_ly + LP_H - LP_TOP / 2, 3, p * LP_PER == first ? PANEL_INK : PANEL_GREY, PANEL);
    for (int k = first; k < LP_N && k < first + LP_PER; k++) {
        int slot = lp_slot(k), cx = spot_lx + LP_PAD + (k % LP_COLS) * LP_CW, cy = spot_ly + LP_TOP + (k - first) / LP_COLS * LP_CH;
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
    dock_settle();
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
    int dot = lx - lp_dots_x();
    if (LP_PAGES > 1 && cy >= LP_ROWS * LP_CH && dot >= 0 && dot < LP_PAGES * LP_DOT) { lp_sel = dot / LP_DOT * LP_PER; lp_paint(); return; }
    if (cx < 0 || cy < 0 || cx >= LP_COLS * LP_CW || cy >= LP_ROWS * LP_CH) return;
    int k = lp_sel / LP_PER * LP_PER + cy / LP_CH * LP_COLS + cx / LP_CW;
    if (k < LP_N) lp_pick(lp_slot(k));
}
static int lp_key(unsigned code) {   /* arrows move the selection, Enter opens it, Esc closes; every other key is the card's too */
    if (code == 1) spot_close();
    else if (code == 28 || code == 96) lp_pick(lp_slot(lp_sel));
    else {
        int k = lp_sel;
        if (code == 105 && k % LP_COLS) k--;
        else if (code == 106 && k % LP_COLS < LP_COLS - 1 && k + 1 < LP_N) k++;
        else if (code == 105 && k >= LP_PER) k -= LP_PER - LP_COLS + 1;   /* off the left edge: the page before, its last column */
        else if (code == 106 && (k / LP_PER + 1) * LP_PER < LP_N) { k += LP_PER - LP_COLS + 1; if (k >= LP_N) k = LP_N - 1; }   /* off the right edge: the next page */
        else if (code == 103 && k % LP_PER >= LP_COLS) k -= LP_COLS;
        else if (code == 108 && k % LP_PER + LP_COLS < LP_PER && k + LP_COLS < LP_N) k += LP_COLS;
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
    else if (code == 28 || code == 96) { int kind = spot_n ? spot_kind[spot_sel] : SK_APP, slot = spot_n ? spot_hits[spot_sel] : -1; spot_close(); if (slot >= 0 && kind == SK_APP) dock_activate(slot); else if (slot >= 0) spot_go(kind, slot); }
    else if (code == 103) { if (spot_sel > 0) spot_sel--; spot_paint(); }
    else if (code == 108) { if (spot_sel + 1 < spot_n) spot_sel++; spot_paint(); }
    else if (code == 14) { if (spot_len) spot_text[--spot_len] = 0; spot_sel = 0; spot_paint(); }
    else { int ch = ask_char(code); if (ch >= ' ' && ch < 127 && spot_len + 1 < sizeof spot_text) { spot_text[spot_len++] = (char)ch; spot_text[spot_len] = 0; spot_sel = 0; spot_paint(); } }
    return 1;
}
void dock_select(int slot) { dock_unmagnify(); dock_sel = slot; hover_slot = slot; dock_hover(slot); reader_focus(slot); }
