/* The Settings window (3.13.0), in the Console's rectangle like the Clock and Brick, drawn by main.c. A sidebar of six
   sections, each with a flat glyph on an accent tile (glyphs.h), and a card of rows beside it. The layout numbers come from
   kernel/settings_ui.h (the i386 Settings: sidebar and detail pane, 36 pixel rows, 22 pixel tiles). What each choice is, and
   JT/SETTINGS.TXT, are in settings.c. Left and Right (or the - and + buttons) change a value, Tab picks the row, Up and Down
   the section, Esc closes. Every change is saved at once, and the UART says so: `settings open`, `settings section N Name`,
   `settings wall N Name`, `settings volume N`, `settings dock N`, `settings magnify N Name`, `settings saved` (what arm64-settings-check.py reads). The sixth section, Users (4.14.0), is users_ui.h; the seventh, Wi-Fi (6.23.0), wifi_ui.h; the eighth, Bluetooth (7.9.0), bt_ui.h. */
const char *settings_version(void);
int settings_wall(void);
const char *settings_wall_name(int i);
unsigned settings_wall_rgb(int i);
int settings_walls(void);
void settings_set_wall(int i);
int settings_dock(void);
int settings_mag(void); const char *settings_mag_name(int i); void settings_set_mag(int i);
int settings_glass(void); const char *settings_glass_name(int i); void settings_set_glass(int i);
int settings_accent(void); const char *settings_accent_name(int i); void settings_set_accent(int i);
int settings_theme(void); const char *settings_theme_name(int i); void settings_set_theme(int i);   /* 18.12.0 */
int settings_speed(void); const char *settings_speed_name(int i); void settings_set_speed(int i);   /* 26.24.0 */
int settings_natural(void); void settings_set_natural(int on);
int settings_point(int axis, int v);
int settings_second(void); const char *settings_second_name(int i); void settings_set_second(int i);   /* 19.0.0 */
int settings_sleep(void); const char *settings_sleep_name(int i); void settings_set_sleep(int i);   /* 13.4.0 */
void settings_set_dock(int pct);
int settings_saved(void);
void settings_save(void);
void settings_load(void);
unsigned wall_get(void);
void menubar_wifi(int state);
void desktop_wall_changed(void);

enum { SET_ABOUT, SET_DISPLAY, SET_SOUND, SET_DOCK, SET_TIME, SET_USERS, SET_WIFI, SET_BT, SET_MOUSE, SET_LANG, SET_SAM, SET_SECTIONS };
enum { SK_INFO, SK_STEP, SK_TOGGLE };
_Static_assert(S_SETTINGS - S_SEC0 == SET_SAM, "lang.h: one word per Settings section, but Samantha's name is the dock's");
static int set_word(int sec) { return sec == SET_SAM ? S_DOCK0 + 7 : S_SEC0 + sec; }
static const char *const set_names[SET_SECTIONS] = { "About", "Display", "Sound", "Dock", "Date and Time", "Users", "Wi-Fi", "Bluetooth", "Mouse", "Language", "Samantha" };   /* the UART's names; the window draws tr(S_SEC0 + i) */
static const int set_glyph[SET_SECTIONS] = { GL_ABOUT, GL_DISPLAY, GL_SOUND, GL_DOCK, GL_CLOCK, GL_USER, GL_WIFI, GL_BT, GL_MOUSE, GL_GLOBE, GL_SPEECH };
static int set_sec, set_row, set_con, set_app, set_minute = -1;
static int dock_pct_boot = 7;   /* the dock size this boot drew; a changed size shows from the next one */
#define SET_SB_W 150            /* the sidebar, inside the frame's 8 pixel margin */
#define SET_ROW_H 30
#define SET_CARD_W 312
#define SET_WIN_W (8 + SET_SB_W + 16 + SET_CARD_W + 24)   /* 8.9.0: the window Settings opens at, its own, roomy enough for */
#define SET_WIN_H 420                                       /* the Bluetooth list, its buttons and the hint under them */
static int set_rect[4];   /* the Terminal's rectangle while Settings is open */
#define SET_INK PANEL_INK     /* 19.12.0: Settings follows the theme (theme.h); Light is the old page to the bit */
#define SET_HINT PANEL_HINT
#define SET_ACCENT ui_accent   /* 13.21.0: the accent Settings picks */

static void s_cat(char *b, const char *s) { unsigned n = 0; while (b[n]) n++; for (; *s && n < 39; s++) b[n++] = *s; b[n] = 0; }
static void s_num(char *b, unsigned v) { char d[11], t[12]; int n = 0, k = 0; do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) t[k++] = d[--n]; t[k] = 0; s_cat(b, t); }
static int us_rows(void);
static int set_rows(int sec) { static const char n[SET_SECTIONS] = { 5, 7, 3, 3, 4, 0, 0, 0, 2, 0, 0 }; return sec == SET_USERS ? us_rows() : n[sec]; }
static const char *set_label(int sec, int r) {
    static const char *const l[SET_SECTIONS][7] = { { "Version", "Board", "Memory", "Wi-Fi", "Power" }, { "Wallpaper", "Glass", "Screen", "Screen saver after", "Accent", "Theme", "Second screen" },
        { "Volume", "Mute", "Output" }, { "Tile size", "Magnify", "Tiles" }, { "Time", "Date", "Time zone", "Source" }, { "" }, { "" }, { "" }, { "Pointer speed", "Natural scrolling" }, { "" }, { "" } };
    return l[sec][r];
}
static int set_kind(int sec, int r) {
    if ((r == 0 && (sec == SET_MOUSE || sec == SET_DISPLAY || sec == SET_SOUND || sec == SET_DOCK)) || (r == 1 && (sec == SET_DOCK || sec == SET_DISPLAY)) || ((r == 3 || r == 4 || r == 5 || r == 6) && sec == SET_DISPLAY)) return SK_STEP;
    return (sec == SET_SOUND || sec == SET_MOUSE) && r == 1 ? SK_TOGGLE : SK_INFO;
}
static int set_first_row(int sec) { if (sec == SET_USERS || sec == SET_WIFI || sec == SET_BT || sec == SET_LANG || sec == SET_SAM) return -1; for (int r = 0; r < set_rows(sec); r++) if (set_kind(sec, r) != SK_INFO) return r; return -1; }
static int set_next_row(int sec, int from) {   /* Tab: the next row that can be changed, wrapping; -1 when the section has none */
    for (int i = 1; i <= set_rows(sec); i++) { int r = (from + i + set_rows(sec)) % set_rows(sec); if (set_kind(sec, r) != SK_INFO) return r; }
    return -1;
}
static void set_time_text(char *time, char *date, char *zone) {
    static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    unsigned long utc = cal_utc(); unsigned h, m, mo, d;
    time[0] = date[0] = zone[0] = 0;
    s_cat(zone, "Vancouver, UTC-");
    if (!utc) { s_cat(time, "Waiting for network time"); s_cat(date, "Not known yet"); s_cat(zone, "7 or 8"); return; }
    clock_local(utc, &h, &m, &mo, &d);
    unsigned h12 = h % 12 ? h % 12 : 12;
    s_num(time, h12); s_cat(time, ":"); s_num(time, m / 10); s_num(time, m % 10); s_cat(time, h >= 12 ? " PM" : " AM");
    s_cat(date, months[mo - 1]); s_cat(date, " "); s_num(date, d); s_cat(date, ", "); s_num(date, (unsigned)clock_year);
    s_num(zone, (unsigned)((utc / 3600 % 24 + 24 - h) % 24));   /* the offset the conversion used: 7 in summer time, 8 in winter */
    set_minute = (int)(utc / 60);
}
static void set_value(int sec, int r, char *b) {
    char date[40], zone[40]; b[0] = 0;
    if (sec == SET_ABOUT) {
        if (r == 0) s_cat(b, settings_version());
#ifdef PI_BUILD
        else if (r == 1) s_cat(b, "Raspberry Pi 4");
#else
        else if (r == 1) s_cat(b, "QEMU virt (arm64)");
#endif
        else if (r == 2) { unsigned tenth = (unsigned)((heap_next - (unsigned long)_heap_start) * 10 / (1UL << 20)); s_cat(b, "Heap "); s_num(b, tenth / 10); s_cat(b, "."); s_num(b, tenth % 10); s_cat(b, " of "); s_num(b, (unsigned)(HEAP_SIZE >> 20)); s_cat(b, " MB"); }
        else if (r == 3) s_cat(b, mb_wifi == 2 ? "Connected" : mb_wifi == 1 ? "Connecting" : "Not connected");
        else s_cat(b, "Wall power, no battery");
    } else if (sec == SET_DISPLAY) {
        if (r == 0) s_cat(b, settings_wall_name(settings_wall()));
        else if (r == 1) s_cat(b, settings_glass_name(settings_glass()));
        else if (r == 3) s_cat(b, settings_sleep_name(settings_sleep()));
        else if (r == 4) s_cat(b, settings_accent_name(settings_accent()));
        else if (r == 5) s_cat(b, settings_theme_name(settings_theme()));   /* 18.12.0 */
        else if (r == 6) s_cat(b, settings_second_name(settings_second()));   /* 19.0.0 */
        else { s_num(b, fb_w); s_cat(b, " x "); s_num(b, fb_h); }
    } else if (sec == SET_SOUND) {
        if (r == 0) { s_num(b, (unsigned)audio_volume()); s_cat(b, "%"); }
        else if (r == 2) {
#ifdef PI_BUILD
            s_cat(b, "3.5 mm jack");
#else
            s_cat(b, "None on QEMU");
#endif
        }
    } else if (sec == SET_DOCK) {
        if (r == 0) { s_num(b, (unsigned)settings_dock()); s_cat(b, "%"); } else if (r == 1) s_cat(b, settings_mag_name(settings_mag())); else s_num(b, DOCK_TILES);
    } else if (sec == SET_MOUSE) {
        if (r == 0) s_cat(b, settings_speed_name(settings_speed()));
    } else {
        char time[40]; set_time_text(time, date, zone);
        s_cat(b, r == 0 ? time : r == 1 ? date : r == 2 ? zone : "Network, over HTTPS");
    }
}
static void set_log(const char *what, int n, const char *name) {
    con_quiet = 1; uart_puts("settings "); uart_puts(what);
    if (n >= 0) { uart_putc(' '); uart_dec((unsigned)n); }
    if (name) { uart_putc(' '); uart_puts(name); }
    uart_putc('\n');
}
static void set_saved(void) {
    settings_save();
    set_log(settings_saved() == 1 ? "saved" : settings_saved() == 2 ? "wallpaper saved, the rest admins save" : settings_saved() == -2 ? "kept until restart, admins save" : "save failed, no card", -1, 0);
}
void set_paint(void);
/* 30.8.0, for 35: one setting changed by talking (samset.h). The repaint waits for the main loop: her answer is being drawn. */
#include "setting_keys.h"
void focus_set(int on); void app_restyled(void);
static int spoken_paint;
int settings_say(int k, int v) {
    static const char *const uart[SP_COUNT] = { "wall", "theme", "accent", "glass", "dock", "magnify", "sleep", "speed", "natural", "second", "focus", "volume", "lang" };
    switch (k) {
    case SP_WALL: settings_set_wall(v); break; case SP_THEME: settings_set_theme(v); break; case SP_ACCENT: settings_set_accent(v); break; case SP_GLASS: settings_set_glass(v); break;
    case SP_DOCK: settings_set_dock(v); break; case SP_MAG: settings_set_mag(v); break; case SP_SLEEP: settings_set_sleep(v); break; case SP_SPEED: settings_set_speed(v); break;
    case SP_NATURAL: settings_set_natural(v); break; case SP_SECOND: settings_set_second(v); break; case SP_FOCUS: focus_set(v); break; case SP_VOLUME: audio_set_volume(v); break; case SP_LANG: lang_set(v); break;
    default: return -1;
    }
    set_log(uart[k], settings_get(k), *settings_value(k, v) ? settings_value(k, v) : 0); set_saved();
    if (k == SP_THEME || k == SP_ACCENT) app_restyled();
    spoken_paint |= k == SP_WALL || k == SP_THEME || k == SP_ACCENT || k == SP_GLASS || k == SP_LANG ? 2 : 1;
    return settings_saved();
}
void spoken_tick(void) {
    int p = spoken_paint; if (!p || login_live) return;
    spoken_paint = 0; if (p & 2) desktop_wall_changed(); else if (settings_live && !spot_live) set_paint();
}
static int jb_secret(void);   /* jaybulb_ui.h: its sign-in form is up */
static int wf_secret(void);   /* wifi_ui.h: its password field is open */
#include "users_ui.h"
#include "wifi_ui.h"
#include "bt_ui.h"
#include "lang_ui.h"
static void set_card(int *cx, int *cy) { *cx = win_lx + 8 + SET_SB_W + 16; *cy = win_ly + 74; }
static void set_step_box(int cx, int ry, int plus, int *x, int *y) {   /* the - and + buttons: 16 pixel squares either side of a 70 pixel value */
    *x = cx + SET_CARD_W - 14 - 16 - (plus ? 0 : 16 + 6 + 70 + 6); *y = ry + 7;
}
/* Software Update (26.18.0), under About's card: the Terminal is no longer the only way to update. One line for where it
   is, what is new, a bar while it downloads, and one button (or U): Check for Updates, then Update and Restart. update.c
   does the work from the main loop and calls update_changed as it goes. The UART says `settings update check`, `settings
   update install` and `settings update N LINE`, N the phase (arm64-update-check.py drives it). */
#define UP_BTN_W 180
static int up_btn_y(int cy) { return cy + set_rows(SET_ABOUT) * SET_ROW_H + 66; }
static int up_can(void) { int p = update_phase(); return p == UP_IDLE || p == UP_NEWEST || p == UP_OUT || p == UP_FAILED; }
static void up_fit(const char *t, int x, int y, int w, unsigned c) {   /* a line cut to w, at a whole character */
    char b[96]; unsigned n = 0; while (t[n] && n < sizeof b - 1) { b[n] = t[n]; n++; } b[n] = 0;
    while (n && gui_text_width(b) > w) { do n--; while (n && ((unsigned char)b[n] & 0xC0) == 0x80); b[n] = 0; }
    gui_text(b, x, y, c);
}
static void up_paint(int cx, int cy) {
    int p = update_phase(), y = cy + set_rows(SET_ABOUT) * SET_ROW_H + 14;
    char b[64]; b[0] = 0;
    if (p == UP_IDLE) s_cat(b, "Software Update");
    else if (p == UP_OUT && !update_said()[0]) { s_cat(b, "Version "); s_cat(b, update_latest()); s_cat(b, " is out"); }
    up_fit(b[0] ? b : update_said(), cx, y, SET_CARD_W, SET_INK);
    if (p == UP_OUT) up_fit(update_news(), cx, y + 20, SET_CARD_W, SET_HINT);
    else if (p == UP_LOADING) {
        unsigned all, kb = update_kb(&all);
        b[0] = 0; s_num(b, kb >> 10); s_cat(b, "."); s_num(b, (kb & 1023) * 10 >> 10);
        if (all) { s_cat(b, " of "); s_num(b, all >> 10); s_cat(b, "."); s_num(b, (all & 1023) * 10 >> 10); }
        s_cat(b, " MB"); gui_text(b, cx + SET_CARD_W - gui_text_width(b), y, SET_HINT);
        gui_rounded_rect_on_wallpaper(cx, y + 26, SET_CARD_W, 6, SIDE_SEL, 3);
        if (all) { unsigned w = kb >= all ? SET_CARD_W : kb * SET_CARD_W / all; if (w >= 6) gui_rounded_rect_on_wallpaper(cx, y + 26, (int)w, 6, SET_ACCENT, 3); }
    }
    if (up_can()) {
        const char *t = p == UP_OUT ? "Update and Restart" : p == UP_FAILED ? "Try Again" : "Check for Updates";
        int by = up_btn_y(cy);
        gui_rounded_rect_on_wallpaper(cx, by, UP_BTN_W, 28, SET_ACCENT, 14);
        gui_text(t, cx + (UP_BTN_W - gui_text_width(t)) / 2, by + 6, 0x00FFFFFF);
    }
}
static void up_go(void) {   /* the button, or U */
    if (!up_can()) return;
    int put_it_on = update_phase() == UP_OUT;
    set_log(put_it_on ? "update install" : "update check", -1, 0);
    update_ask(put_it_on);
}
void update_changed(void) {   /* update.c: a new phase, or more of the download in */
    static int was = -1; int p = update_phase();
    if (p != was) { was = p; set_log("update", p, update_said()); }
    if (settings_live && !spot_live && set_sec == SET_ABOUT) set_paint();
}
#include "jaybulb_ui.h"
#include "sam_ui.h"
void set_paint(void) {
    int s = (int)window_scale(), wx = win_lx, wy = win_ly, ww = win_lw, wh = win_lh, cx, cy;
    set_card(&cx, &cy);
    cur_hide();
    gui_draw_window_frame(wx, wy, ww, wh, tr(S_SETTINGS));
    window_rect(wx + 8, wy + 30, ww - 16, wh - 38, PANEL);
    window_rect(wx + 8, wy + 30, SET_SB_W, wh - 38, SIDE);
    window_rect(wx + 8 + SET_SB_W, wy + 30, 1, wh - 38, SIDE_RULE);
    for (int i = 0; i < SET_SECTIONS; i++) {
        int y = wy + 40 + i * 30;
        if (i == set_sec) gui_rounded_rect_on_wallpaper(wx + 14, y - 4, SET_SB_W - 12, 26, SIDE_SEL, 7);
        gui_rounded_rect_on_wallpaper(wx + 20, y, 18, 18, SET_ACCENT, 5);
        glyph_paint(set_glyph[i], 2, (wx + 22) * s, (y + 2) * s, 14 * s, 0x00FAF8F4);
        gui_text(tr(set_word(i)), wx + 46, y + 1, SET_INK);
    }
    gui_icon_text(set_sec == SET_USERS ? us_title() : tr(set_word(set_sec)), cx, wy + 38, 1, s, SET_INK);
    if (set_sec == SET_USERS) { us_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    if (set_sec == SET_WIFI) { wf_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    if (set_sec == SET_BT) { bp_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    if (set_sec == SET_LANG) { lg_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    if (set_sec == SET_SAM) { sm_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    if (set_sec == SET_ABOUT && jb_view) { jb_paint(cx, cy, wy, wh); fb_flush(wx * s, wy * s, ww * s, wh * s); cur_show(); return; }
    int n = set_rows(set_sec);
    gui_rounded_rect_on_wallpaper(cx, cy, SET_CARD_W, n * SET_ROW_H, FIELD_BOX, 10);
    for (int r = 0; r < n; r++) {
        int ry = cy + r * SET_ROW_H, kind = set_kind(set_sec, r);
        char v[40]; set_value(set_sec, r, v);
        if (r) gui_hairline_h(cx + 12, ry, SET_CARD_W - 24, CARD_RULE);
        gui_text(set_label(set_sec, r), cx + 14, ry + 7, r == set_row ? SET_ACCENT : SET_INK);
        if (kind == SK_STEP) {
            int bx, by, px, vx0 = 0;
            for (int plus = 0; plus < 2; plus++) {
                set_step_box(cx, ry, plus, &bx, &by);
                gui_rounded_rect_on_wallpaper(bx, by, 16, 16, COURT, 5);
                window_rect(bx + 4, by + 8, 8, 1, SET_INK);
                if (plus) window_rect(bx + 8, by + 4, 1, 8, SET_INK);
                if (!plus) vx0 = bx + 16 + 6;
            }
            set_step_box(cx, ry, 1, &px, &by);
            int tw = gui_text_width(v), vx = vx0 + (70 - tw) / 2;
            if (set_sec == SET_DISPLAY && r != 6) {   /* the colour itself, a small round chip, then its name (19.0.0: not the Second screen row) */
                vx = vx0 + (70 - tw - 18) / 2 + 18;
                gui_rounded_rect_on_wallpaper(vx - 18, ry + 9, 11, 11, r == 4 ? ui_accent : r == 5 ? jt_themes[theme_clamp(ui_theme)].glass : settings_wall_rgb(settings_wall()), 5);   /* 13.23.1: the Accent row shows the accent, not the wallpaper */
            }
            gui_text(v, vx, ry + (set_sec == SET_SOUND ? 2 : 7), SET_INK);
            if (set_sec == SET_SOUND) {   /* a thin bar under the number: the level, to the pixel */
                window_rect(vx0, ry + 21, 70, 2, SIDE_SEL);
                window_rect(vx0, ry + 21, 70 * audio_volume() / 100, 2, SET_ACCENT);
                gui_rounded_rect_on_wallpaper(vx0 + 70 * audio_volume() / 100 - 4, ry + 18, 8, 8, SET_ACCENT, 4);   /* a small round thumb */
            }
        } else if (kind == SK_TOGGLE) {
            int on = set_sec == SET_MOUSE ? settings_natural() : audio_volume() == 0, tx = cx + SET_CARD_W - 14 - 26;
            unsigned track = on ? SET_ACCENT : TRACK;
            gui_rounded_rect_on_wallpaper(tx, ry + 7, 26, 15, track, 7);
            gui_rounded_rect_on_wallpaper(on ? tx + 13 : tx + 2, ry + 9, 11, 11, 0x00FFFFFF, 5);
        } else {
            gui_text(v, cx + SET_CARD_W - 14 - gui_text_width(v), ry + 7, SET_HINT);
        }
    }
    int hy = cy + n * SET_ROW_H + 8;
    if (set_sec == SET_ABOUT) { up_paint(cx, cy); jb_button(jb_btn_x(cx), up_btn_y(cy), JB_BTN_W, "jaybulb.com"); }
    else if (set_sec == SET_DISPLAY) gui_text("Flat colours. The change shows at once.", cx, hy, SET_HINT);
    else if (set_sec == SET_SOUND) gui_text("The same level the volume keys change.", cx, hy, SET_HINT);
    else if (set_sec == SET_DOCK) gui_text(settings_dock() == dock_pct_boot ? "A new size shows from the next restart." : "Restart to see the new size.", cx, hy, SET_HINT);
    else if (set_sec == SET_MOUSE) {
        gui_text("The speed changes at once. Natural scrolling", cx, hy, SET_HINT);
        gui_text("moves the page the way the wheel turns.", cx, hy + 20, SET_HINT);
    } else if (set_sec == SET_TIME) gui_text("The Pi has no battery clock; it asks the network.", cx, hy, SET_HINT);
    const char *st = settings_saved() == 1 ? "Saved on the card." : settings_saved() == 2 ? "Your wallpaper is saved. The rest only an admin saves." : settings_saved() == -2 ? "Only an admin saves: kept until restart." : settings_saved() < 0 ? "No card: kept until restart." : "";
    gui_text(st, cx, wy + wh - 52, SET_HINT);
    gui_text(set_sec == SET_ABOUT ? "U updates, A signs in, Esc closes" : "Arrow keys pick and change, Esc closes", cx, wy + wh - 32, SET_HINT);
    fb_flush(wx * s, wy * s, ww * s, wh * s);
    cur_show();
}
static void set_section(int sec) {
    set_sec = (sec % SET_SECTIONS + SET_SECTIONS) % SET_SECTIONS; set_row = set_first_row(set_sec); set_minute = -1; us_reset(); wf_reset(); jb_reset(); sm_view = sm_sure = 0;
    set_log("section", set_sec, set_names[set_sec]);
    if (settings_live) set_paint();
}
void app_restyled(void);   /* appwin.c */
void settings_open(int sec) {
    if (!fb) return;
    if (settings_live) { set_section(sec); return; }
    brick_close(); calc_close(); browser_close(); clock_close();
    /* 19.14.0: the apps keep running behind Settings, as on a Mac (they used to end: app_kill "closed for Settings"). With
       app_front 0 their presents draw nothing and the keys come here; a theme turned here repaints them in their own
       buffers, and closing Settings shows those frames. */
    set_app = app_front; app_front = 0;
    if (app_zn) { con_quiet = 1; uart_puts("settings over apps "); uart_dec(app_zn); uart_putc('\n'); }
    set_con = con_live;
    console_close();
    app_front = 0;   /* 28.1.0: closing the Console puts the app behind it in front, and its next frame went over Settings */
    /* 8.9.0: Settings has its own size. It used to take the Terminal's rectangle, so a Terminal made smaller (or the
       Pi's 1080p grid) left the cards and the buttons spilling past the window's edge (Joshua's board photo,
       2026-11-01). The Terminal's rectangle is kept and put back on close. */
    set_rect[0] = win_lx; set_rect[1] = win_ly; set_rect[2] = win_lw; set_rect[3] = win_lh;
    { int s = (int)window_scale(), lw = (int)fb_w / s, lh = (int)fb_h / s;
      win_lw = SET_WIN_W < lw - 16 ? SET_WIN_W : lw - 16; win_lh = SET_WIN_H < lh - 120 ? SET_WIN_H : lh - 120;
      win_lx = (lw - win_lw) / 2; win_ly = 36; }
    settings_live = 1;
    set_log("open", -1, 0);
    set_section(sec);
}
void settings_close(void) {
    if (!settings_live) return;
    int s = (int)window_scale(), x = win_lx * s, y = win_ly * s, w = win_lw * s, h = win_lh * s;
    settings_live = 0; us_reset(); wf_reset(); jb_reset();
    cur_hide();
    wall_fill(x, y, w, h);
    fb_flush(x, y, w, h);
    win_lx = set_rect[0]; win_ly = set_rect[1]; win_lw = set_rect[2]; win_lh = set_rect[3];   /* 8.9.0: the Terminal's own again */
    set_log("closed", -1, 0);
    int front = app_zn && (set_app || !set_con);   /* 19.14.0: the apps behind come back, in front again if they were */
    if (app_zn && !front) app_paint_behind();
    if (set_con) { con_live = 0; pane_open(cp); }
    if (front) { app_front = 1; ap = &apps[app_top >= 0 ? app_top : app_z[0]]; app_paint_behind(); }
    cur_show();
}
static void set_adjust(int r, int dir) {   /* a value in the open section, one step */
    int kind = set_kind(set_sec, r);
    if (kind == SK_INFO) return;
    if (set_sec == SET_DISPLAY && r == 3) {   /* 13.4.0: no repaint, only the wait changes */
        settings_set_sleep(settings_sleep() + dir); set_log("sleep", settings_sleep(), settings_sleep_name(settings_sleep()));
        set_saved();
        set_paint();
        return;
    }
    if (set_sec == SET_DISPLAY && r == 6) {   /* 19.0.0: the second HDMI screen mirrors or goes black (display2.c) */
        settings_set_second(settings_second() + dir); set_log("second", settings_second(), settings_second_name(settings_second()));
        set_saved();
        set_paint();
        return;
    }
    if (set_sec == SET_DISPLAY && r == 5) {   /* 18.12.0: the theme is the menu bar's look, so the whole desktop repaints */
        settings_set_theme(settings_theme() + dir); set_log("theme", settings_theme(), settings_theme_name(settings_theme()));
        set_saved(); app_restyled();
        desktop_wall_changed();
        return;
    }
    if (set_sec == SET_DISPLAY && r == 4) {   /* 13.21.0: the accent is in every window, so the whole desktop repaints */
        settings_set_accent(settings_accent() + dir); set_log("accent", settings_accent(), settings_accent_name(settings_accent()));
        set_saved(); app_restyled();
        desktop_wall_changed();
        return;
    }
    if (set_sec == SET_DISPLAY) {
        if (r == 1) { settings_set_glass(settings_glass() + dir); set_log("glass", settings_glass(), settings_glass_name(settings_glass())); }
        else { settings_set_wall(settings_wall() + dir); set_log("wall", settings_wall(), settings_wall_name(settings_wall())); }
        set_saved();
        desktop_wall_changed();   /* repaints the desktop, then this window on top of it */
        return;
    } else if (set_sec == SET_SOUND && r == 0) {
        int v = audio_volume() + 10 * dir; audio_set_volume(v < 0 ? 0 : v > 100 ? 100 : v);
        set_log("volume", audio_volume(), 0);
    } else if (set_sec == SET_SOUND) {
        audio_mute();
        set_log("volume", audio_volume(), 0);
    } else if (set_sec == SET_MOUSE && r == 0) {   /* 26.24.0 */
        settings_set_speed(settings_speed() + dir);
        set_log("speed", settings_speed(), settings_speed_name(settings_speed()));
    } else if (set_sec == SET_MOUSE) {
        settings_set_natural(!settings_natural());
        set_log("natural", settings_natural(), 0);
    } else if (set_sec == SET_DOCK && r == 1) {   /* 7.4.0: shows at once, the next hover on the dock */
        settings_set_mag(settings_mag() + dir);
        set_log("magnify", settings_mag(), settings_mag_name(settings_mag()));
    } else if (set_sec == SET_DOCK) {
        settings_set_dock(settings_dock() + dir);
        set_log("dock", settings_dock(), 0);
    }
    set_saved();
    if (set_sec == SET_SOUND) { cur_hide(); menubar_wifi(mb_wifi); cur_show(); }   /* the speaker in the menu bar follows the level */
    set_paint();
}
int settings_key(unsigned code) {   /* a key down with Settings in front: every key is its own */
    if (set_sec == SET_USERS && us_focus) return us_key(code);   /* the pane has the keys: Esc steps back out of it */
    if (set_sec == SET_WIFI && wf_focus) return wf_key(code);
    if (set_sec == SET_ABOUT && jb_view) return jb_key(code);
    if (set_sec == SET_ABOUT && code == 30) { jb_open(); return 1; }   /* A: the jaybulb.com sign-in */
    if (set_sec == SET_SAM && sm_view) return sm_mem_key(code);   /* 30.5.0: the list has the keys until Esc */
    if (set_sec == SET_SAM && (code == 50 || code == 106)) { sm_show(1); return 1; }
    if (set_sec == SET_SAM && code == 25) { sm_ask(); return 1; }   /* 30.35.0: P */
    if (code == 1) settings_close();
    else if (set_sec == SET_USERS && (code == 28 || code == 96 || code == 57 || code == 106)) us_enter();
    else if (set_sec == SET_WIFI && (code == 28 || code == 96 || code == 57 || code == 106 || code == 15)) wf_enter();
    else if (set_sec == SET_WIFI && code == 19) wf_rescan();   /* 6.88.0: R */
    else if (set_sec == SET_ABOUT && (code == 22 || code == 28 || code == 96)) up_go();   /* 26.18.0: U, or Enter */
    else if (set_sec == SET_BT && bp_key(code)) {}
    else if (set_sec == SET_SAM && (code == 28 || code == 96)) sm_go();
    else if (set_sec == SET_LANG && lg_key(code)) {}   /* 9.2.0: Left and Right pick a language */   /* 7.8.0: S looks, 1 to 9 or Enter pairs, F forgets */
    else if (code == 103 || code == 108) set_section(set_sec + (code == 108 ? 1 : -1));
    else if ((code == 105 || code == 106) && set_row >= 0) set_adjust(set_row, code == 106 ? 1 : -1);
    else if ((code == 57 || code == 28 || code == 96) && set_row >= 0 && set_kind(set_sec, set_row) == SK_TOGGLE) set_adjust(set_row, 1);
    else if (code == 50 && set_sec == SET_SOUND) set_adjust(1, 1);   /* m mutes, as the Mute row */
    else if (code == 15 && set_row >= 0) { set_row = set_next_row(set_sec, set_row); set_paint(); }
    return 1;
}
void settings_click(int lx, int ly) {   /* a click inside the window (the close dot is the caller's) */
    int cx, cy; set_card(&cx, &cy);
    for (int i = 0; i < SET_SECTIONS; i++) {
        int y = win_ly + 40 + i * 30;
        if (lx >= win_lx + 14 && lx < win_lx + 8 + SET_SB_W && ly >= y - 4 && ly < y + 22) { set_section(i); return; }
    }
    if (set_sec == SET_USERS) { us_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_WIFI) { wf_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_ABOUT && jb_view) { jb_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_ABOUT && in_box(lx, ly, jb_btn_x(cx), up_btn_y(cy), JB_BTN_W, 28)) { jb_open(); return; }
    if (set_sec == SET_BT) { bp_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_LANG) { lg_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_SAM && sm_view) { sm_mem_click(lx, ly, cx, cy); return; }
    if (set_sec == SET_SAM) { if (in_box(lx, ly, cx, sm_btn_y(cy), SM_BTN_W, 28)) sm_go(); else if (in_box(lx, ly, cx, cy + 2 * SET_ROW_H, SET_CARD_W, SET_ROW_H)) sm_show(1); else if (in_box(lx, ly, cx, cy + 3 * SET_ROW_H, SET_CARD_W, SET_ROW_H)) sm_ask(); return; }
    if (set_sec == SET_ABOUT && in_box(lx, ly, cx, up_btn_y(cy), UP_BTN_W, 28)) { up_go(); return; }
    for (int r = 0; r < set_rows(set_sec); r++) {
        int ry = cy + r * SET_ROW_H, kind = set_kind(set_sec, r);
        if (ly < ry || ly >= ry + SET_ROW_H || lx < cx || lx >= cx + SET_CARD_W) continue;
        if (kind == SK_TOGGLE) { set_row = r; set_adjust(r, 1); return; }
        for (int plus = 0; plus < 2 && kind == SK_STEP; plus++) {
            int bx, by; set_step_box(cx, ry, plus, &bx, &by);
            if (lx >= bx && lx < bx + 16 && ly >= by && ly < by + 16) { set_row = r; set_adjust(r, plus ? 1 : -1); return; }
        }
    }
}
