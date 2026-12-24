/* The Pi's Settings, the part that is not drawing: what the choices are, the file they live in, and loading it at boot.
   JT/SETTINGS.TXT holds five lines, `volume=70`, `wall=0`, `dock=7`, `zoom=0` and `glass=2` (11.3.0) (7.4.0: the dock's magnify, 0 off, 1 small, 2 large; 8.9.0 renamed it from mag and made off the default), the same key=value shape the i386 SETTINGS.TXT uses.
   With accounts (6.0) the wallpaper is each person's own: ~/WALL.TXT holds `wall=N`, and the card's is the login screen's.
   A missing, short or hand-edited file is never an error: every value is range-checked and a bad line is ignored. With no
   card the choices live in memory until the next boot and the screen says so. main.c draws the window (settings_ui.h);
   tools/checks/arm64-settings-check.py runs this file on the host under sanitizers, then drives the window in QEMU. */
#include "audio.h"
#include "emmc.h"
#include "theme.h"   /* 18.12.0 */
#include "lang.h"
#include "setting_keys.h"   /* 30.8.0: each setting by number, for samset.h */
#include "../../drivers/fat.h"

extern int dock_scale_pct;            /* main.c: the dock's tile size as a percent of the screen height (5 to 25, 7 by default) */
void wall_set(unsigned rgb);          /* wall.c */
void desktop_wall_changed(void);      /* main.c: repaint the desktop if it is up */
void kputs(const char *s); void kdec(unsigned v);   /* main.c: the UART (and the Console) */
int sudo_may_write(void);             /* sudo.c: no accounts, or the signed-in user is an admin */
int home_active(void);                /* home.c (6.0): accounts exist and somebody is signed in */
int home_mine(char out[9]);
int home_in(const char *dir, int make);
int home_save(const char *name, const void *data, unsigned len);

#define SET_FILE "SETTINGS.TXT"
#define SET_WALLS 7
#define SET_DOCK_MIN 5
#define SET_DOCK_MAX 25
#define WALL_PARK 0x01000000u          /* wall.c's: a picture, not a colour */
#define WALL_DUNES 0x03000000u         /* 15.1.0: Dunes, glass ridges at dusk, the default */
#define WALL_POSTER 0x04000000u        /* 18.2.0: Poster, flat shapes, day and night (poster_wall.h) */
static const struct { const char *name; unsigned rgb; } walls[SET_WALLS] = {
    { "Blue", 0x003B6EA5u }, { "Terracotta", 0x00B5502Cu }, { "Clay", 0x00923F20u }, { "Ink", 0x00141311u },
    { "Park", WALL_PARK }, { "Dunes", WALL_DUNES }, { "Poster", WALL_POSTER } };   /* 8.9.0: the park at dusk; 15.1.0: Dunes */
/* 30.8.0: Studio, the computer on a grey sweep, is gone (Joshua: "that wallpaper sucks, remove it"). It was 5 on the card, so Dunes
   stays 6 there and Poster 7, and a card that says 5 shows Dunes. */
static int wall_card(int i) { return i < 5 ? i : i + 1; }
static int wall_from(int c) { return c <= 5 ? c : c - 1; }
#if defined(PI_BUILD) || defined(PARK_WALL)   /* 13.22.0: the landing clips film on the park, see wall.c */
#define WALL_DEFAULT 5                /* 15.1.0: Dunes on the Pi (8.9.0 to 15.0: the park, still in the list) */
#else
#define WALL_DEFAULT 0                /* the flat blue on QEMU, which the checks read */
#endif
static int wall_pick = WALL_DEFAULT;  /* index into walls */
static int saved_state;               /* 0 not yet saved, 1 on the card, 2 only the wallpaper (yours), -1 no card or the card refused it, -2 not an admin */
static int card_wall = WALL_DEFAULT;  /* JT/SETTINGS.TXT's wallpaper: the login screen's, and anyone's with no ~/WALL.TXT */
#define WALL_FILE "WALL.TXT"          /* 6.0, Yours: each person's wallpaper, `wall=N`, in their own home folder */

/* 15.1.2: every save before 15.1 wrote the wallpaper down, so a card from then holds the Pi's old default, the park (4),
   as if it were chosen, and Dunes never showed. A file with no look= line gives that 4 up for the default once; each save
   now writes look=1, so a park picked from here on sticks. ponytail: a park picked on purpose before 15.1 goes once too. */
#define WALL_OLD_DEFAULT 4
#if defined(PI_BUILD) || defined(PARK_WALL)   /* 15.3.1: only there was the park ever the default; QEMU's park was always chosen */
#define PARK_WAS_DEFAULT 1
#else
#define PARK_WAS_DEFAULT 0
#endif
static int key_is(const char *t, unsigned len, const char *key);
static int pre_look(const char *t, int n) {   /* 1 when no line of t starts look= */
    for (int i = 0; i + 5 <= n; i++) if ((!i || t[i - 1] == '\n') && key_is(t + i, 5, "look=")) return 0;
    return 1;
}
const char *settings_version(void) {
#ifdef JT_VERSION
    return JT_VERSION;
#else
    return "dev";
#endif
}
int settings_wall(void) { return wall_pick; }
const char *settings_wall_name(int i) { return i >= 0 && i < SET_WALLS ? walls[i].name : ""; }
unsigned settings_wall_rgb(int i) { unsigned c = i >= 0 && i < SET_WALLS ? walls[i].rgb : walls[0].rgb; return c == WALL_PARK ? 0x00EC9E76u : c == WALL_DUNES ? 0x003F6AA8u : c == WALL_POSTER ? 0x001F4CB0u : c; }   /* a picture's swatch: the park's horizon, Studio's silver, Poster's cobalt */
int settings_walls(void) { return SET_WALLS; }
void settings_set_wall(int i) { wall_pick = ((i % SET_WALLS) + SET_WALLS) % SET_WALLS; wall_set(walls[wall_pick].rgb); }
#ifndef DOCK_ZOOM
#ifdef PI_BUILD
#define DOCK_ZOOM 0   /* 8.9.0: off on the Pi unless chosen in Settings (Joshua: "disable zoom") */
#else
#define DOCK_ZOOM 2   /* QEMU builds keep it on, so the magnify checks (dockmag, genie, ptrburst, traffic, calendar) still see it */
#endif
#endif
int dock_mag = DOCK_ZOOM;             /* 7.4.0: crash.c's magnify, an index into mags */
static const char *const mags[3] = { "Off", "Small", "Large" };
int settings_dock(void) { return dock_scale_pct; }
void settings_set_dock(int pct) { dock_scale_pct = pct < SET_DOCK_MIN ? SET_DOCK_MIN : pct > SET_DOCK_MAX ? SET_DOCK_MAX : pct; }
int settings_saved(void) { return saved_state; }
int settings_mag(void) { return dock_mag; }
/* 11.3.0, Glass (Display): how much white the menu bar's glass mixes into the wallpaper behind it, Clear to Tinted, the
   slider macOS 27 gives Liquid Glass. Standard, 128 of 256, is the half-and-half blend the bar always had. */
#define SET_GLASSES 5
static const struct { const char *name; int a; } glasses[SET_GLASSES] = { { "Clear", 64 }, { "Light", 96 }, { "Standard", 128 }, { "Frosted", 176 }, { "Tinted", 224 } };
static int glass_pick = 2;
/* 13.4.0, Energy Saver: how long the screen waits before its saver starts (screen_idle.h); saved as sleep= on the card */
#define SET_SLEEPS 7
static const struct { const char *name; unsigned cs; } sleeps[SET_SLEEPS] = { { "1 minute", 6000 }, { "2 minutes", 12000 }, { "5 minutes", 30000 },
    { "10 minutes", 60000 }, { "15 minutes", 90000 }, { "30 minutes", 180000 }, { "Never", 0 } };
static int sleep_pick = 2;
int settings_sleep(void) { return sleep_pick; }
const char *settings_sleep_name(int i) { return i >= 0 && i < SET_SLEEPS ? sleeps[i].name : ""; }
void settings_set_sleep(int i) { sleep_pick = i < 0 ? 0 : i >= SET_SLEEPS ? SET_SLEEPS - 1 : i; }
unsigned settings_sleep_cs(void) { return sleeps[sleep_pick].cs; }
/* 13.21.0, Accent (Display): the colour of selections, buttons and carets, the kernel's and every app's (JT_SYS_ACCENT
   hands it to ring 3). macOS's own accent choices. Blue is the house accent, #0062cc (docs/ARCHITECTURE.md ACCENT), on the
   Pi and on QEMU alike (Joshua: "no more reds, only blues"). Terracotta stays here as a choice only. Saved as accent=.
   30.10.0: Purple is Sage, the Dunes floor deepened so white reads on it, in the same place: the brand has no purple (docs/brand). */
#define SET_ACCENTS 6
static const struct { const char *name; unsigned rgb; } accents[SET_ACCENTS] = { { "Blue", 0x000062CCu }, { "Sage", 0x004F7A6Au },
    { "Terracotta", 0x00B5502Cu }, { "Orange", 0x00FF9500u }, { "Green", 0x0034C759u }, { "Graphite", 0x008E8E93u } };
#define ACCENT_DEFAULT 0
static int accent_pick = ACCENT_DEFAULT;
unsigned ui_accent = 0x000062CCu;
int settings_accent(void) { return accent_pick; }
const char *settings_accent_name(int i) { return i >= 0 && i < SET_ACCENTS ? accents[i].name : ""; }
void settings_set_accent(int i) { accent_pick = ((i % SET_ACCENTS) + SET_ACCENTS) % SET_ACCENTS; ui_accent = accents[accent_pick].rgb; }
/* 18.12.0, Theme (Display): the desktop's look, arch/arm64/theme.h. Saved as theme=. The menu bar reads ui_theme, the theme
   showing now. 18.13.0: a third choice, Auto, is Dark from 19:00 to 07:00 and Light by day, as Poster turns (wall.c); before
   the network gives the time it is Light. desk.c asks settings_theme_tick once a minute. 19.13.0: the named themes come
   after Auto (Midnight, Graphite, Contrast), so a saved theme=0..2 means what it always did; pick 3 on is
   jt_themes[pick - 1]. */
#define THEME_PICKS (THEMES + 1)
#define THEME_AUTO 2
static int pick_theme(int p) { return p < THEME_AUTO ? p : p - 1; }   /* a pick other than Auto, as a jt_themes index */
int limits_hour(void);   /* desk.c: the local hour, -1 while it is unknown */
int ui_theme = THEME_DEFAULT;
static int theme_pick = THEME_DEFAULT;
extern unsigned int gui_band, gui_band_ink, gui_band_rule, gui_tray, gui_tray_rule, gui_well;   /* kernel/gui_paint.c: the window frames (18.13.0) and the dock (18.14.0) read these */
static void theme_apply(int t) {
    ui_theme = theme_clamp(t);
    gui_band = jt_themes[ui_theme].band; gui_band_ink = jt_themes[ui_theme].band_ink; gui_band_rule = jt_themes[ui_theme].band_rule;
    gui_tray = jt_themes[ui_theme].tray; gui_tray_rule = jt_themes[ui_theme].tray_rule;
    gui_well = jt_themes[ui_theme].well;   /* 20.0.3 */
}
static int theme_auto(void) { int h = limits_hour(); return h >= 0 && (h >= 19 || h < 7); }   /* 1, Dark, at night */
int settings_theme(void) { return theme_pick; }
const char *settings_theme_name(int i) { i = ((i % THEME_PICKS) + THEME_PICKS) % THEME_PICKS; return i == THEME_AUTO ? "Auto" : jt_themes[pick_theme(i)].name; }
int settings_dark(void) { return jt_themes[theme_clamp(ui_theme)].dark; }   /* 19.13.0: JT_SYS_THEME, which palette apps paint */
/* 19.0.0, Second screen (Display): 0 Mirror, 1 Off, saved as second=. display2.c holds it (disp2_mirror) and blanks or
   refills the second HDMI screen when it turns. */
extern int disp2_mirror; void disp2_set_mirror(int on);
int settings_second(void) { return disp2_mirror ? 0 : 1; }
const char *settings_second_name(int i) { return i == 0 ? "Mirror" : i == 1 ? "Off" : ""; }
void settings_set_second(int i) { disp2_set_mirror(((i % 2) + 2) % 2 == 0); }
void settings_set_theme(int i) {
    theme_pick = ((i % THEME_PICKS) + THEME_PICKS) % THEME_PICKS;
    theme_apply(theme_pick == THEME_AUTO ? theme_auto() : pick_theme(theme_pick));
}
int settings_theme_tick(void) {   /* desk.c, once a minute: 1 when Auto has just turned (then repaint) */
    if (theme_pick != THEME_AUTO || theme_auto() == ui_theme) return 0;
    theme_apply(theme_auto());
    return 1;
}
/* 26.24.0, Mouse: how far the pointer goes for one count of the mouse or trackpad, in percent, and which way a mouse's wheel
   turns the page. Saved as mouse= and natural=. The trackpad scrolls naturally whatever the wheel does (trackpad.h). */
#define SET_SPEEDS 7
static const struct { const char *name; int pct; } speeds[SET_SPEEDS] = { { "Slowest", 40 }, { "Slower", 60 }, { "Slow", 80 }, { "Normal", 100 }, { "Fast", 140 }, { "Faster", 200 }, { "Fastest", 300 } };
static int speed_pick = 3;
static int natural;
int settings_speed(void) { return speed_pick; }
const char *settings_speed_name(int i) { return i >= 0 && i < SET_SPEEDS ? speeds[i].name : ""; }
void settings_set_speed(int i) { speed_pick = i < 0 ? 0 : i >= SET_SPEEDS ? SET_SPEEDS - 1 : i; }
int settings_natural(void) { return natural; }
void settings_set_natural(int on) { natural = !!on; }
int settings_point(int axis, int v) {   /* counts to pixels; what does not make a whole pixel waits for the next report, so a slow hand still moves it */
    static int rest[2];
    int t = v * speeds[speed_pick].pct + rest[axis], px = t / 100;
    rest[axis] = t - px * 100;
    return px;
}
int settings_glass(void) { return glass_pick; }
const char *settings_glass_name(int i) { return i >= 0 && i < SET_GLASSES ? glasses[i].name : ""; }
void settings_set_glass(int i) { glass_pick = i < 0 ? 0 : i >= SET_GLASSES ? SET_GLASSES - 1 : i; }
int settings_glass_alpha(void) { return glasses[glass_pick].a; }
const char *settings_mag_name(int i) { return i >= 0 && i < 3 ? mags[i] : ""; }
void settings_set_mag(int i) { dock_mag = i < 0 ? 0 : i > 2 ? 2 : i; }

static int key_is(const char *t, unsigned len, const char *key) {   /* the first len bytes of t are exactly key */
    unsigned i = 0;
    for (; key[i]; i++) if (i >= len || t[i] != key[i]) return 0;
    return i == len;
}
/* The four values out of a file's text. Each is taken only when it is a whole number in range; the rest stay as they were. */
void settings_parse(const char *t, unsigned n, int *vol, int *wall, int *dock, int *mag, int *glass) {
    for (unsigned i = 0; i < n;) {
        unsigned k = i; while (k < n && t[k] != '=' && t[k] != '\n') k++;
        if (k < n && t[k] == '=') {
            unsigned v = k + 1; long x = 0; int digits = 0;
            while (v < n && t[v] >= '0' && t[v] <= '9' && digits < 4) { x = x * 10 + (t[v] - '0'); v++; digits++; }
            int whole = digits && (v >= n || t[v] == '\n' || t[v] == '\r');
            if (whole) {
                if (key_is(t + i, k - i, "volume") && x <= 100) *vol = (int)x;
                else if (key_is(t + i, k - i, "wall") && x <= SET_WALLS) *wall = wall_from((int)x);
                else if (key_is(t + i, k - i, "dock") && x >= SET_DOCK_MIN && x <= SET_DOCK_MAX) *dock = (int)x;
                else if (key_is(t + i, k - i, "zoom") && x <= 2) *mag = (int)x;
                else if (key_is(t + i, k - i, "glass") && x < SET_GLASSES) *glass = (int)x;
            }
        }
        while (i < n && t[i] != '\n') i++;
        i++;
    }
}
unsigned settings_format(char *out, int vol, int wall, int dock, int mag, int glass) {
    unsigned n = 0;
    const char *keys[5] = { "volume=", "wall=", "dock=", "zoom=", "glass=" };   /* 8.9.0: zoom, not mag, so a card saved with the old mag=2 starts with it off */
    int vals[5] = { vol, wall_card(wall), dock, mag, glass };
    for (int r = 0; r < 5; r++) {
        for (const char *p = keys[r]; *p; p++) out[n++] = *p;
        char d[4]; int dn = 0, v = vals[r] < 0 ? 0 : vals[r] > 999 ? 999 : vals[r];
        do { d[dn++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (dn) out[n++] = d[--dn];
        out[n++] = '\n';
    }
    return n;
}
extern int focus_on;                  /* desk.c */
int sam_hosted;                       /* 30.35.0, Settings, Samantha: 1 asks the hosted Samantha though the card names another service; 30.38.0: N, 2 and up, the card's Nth service (ask.c) */
void settings_save(void) {
    char buf[128];   /* 26.24.0: 99 bytes with mouse= and natural= */
    int mine = 0;
    if (home_active()) {                                      /* 6.0: the wallpaper is yours, saved in your home with no admin needed */
        char w[] = "wall=0\nlook=1\n"; w[5] = (char)('0' + wall_card(wall_pick));
        mine = sd_ready() && home_save(WALL_FILE, w, 14) == 1;
    }
    unsigned n = settings_format(buf, audio_volume(), wall_pick, dock_scale_pct, dock_mag, glass_pick);
    buf[n++] = 's'; buf[n++] = 'l'; buf[n++] = 'e'; buf[n++] = 'e'; buf[n++] = 'p'; buf[n++] = '='; buf[n++] = (char)('0' + sleep_pick); buf[n++] = '\n';
    for (const char *p = "accent="; *p; p++) buf[n++] = *p;
    buf[n++] = (char)('0' + accent_pick); buf[n++] = '\n';   /* 13.21.0 */
    for (const char *p = "theme="; *p; p++) buf[n++] = *p;
    buf[n++] = (char)('0' + theme_pick); buf[n++] = '\n';   /* 18.12.0; 18.13.0: 2 is Auto */
    for (const char *p = "second="; *p; p++) buf[n++] = *p;
    buf[n++] = (char)('0' + settings_second()); buf[n++] = '\n';   /* 19.0.0 */
    for (const char *p = "look=1\n"; *p; p++) buf[n++] = *p;   /* 15.1.2: this file's wall= is a choice, see pre_look */
    for (const char *p = "mouse="; *p; p++) buf[n++] = *p;
    buf[n++] = (char)('0' + speed_pick); buf[n++] = '\n';   /* 26.24.0 */
    for (const char *p = "natural="; *p; p++) buf[n++] = *p;
    buf[n++] = (char)('0' + natural); buf[n++] = '\n';
    if (focus_on) for (const char *p = "focus=1\n"; *p; p++) buf[n++] = *p;   /* 30.8.0: 107 bytes with it */
    if (sam_hosted) { for (const char *p = "hosted="; *p; p++) buf[n++] = *p; buf[n++] = (char)('0' + sam_hosted); buf[n++] = '\n'; }   /* 30.35.0: 118 at most with it */
    if (!sudo_may_write()) { saved_state = mine ? 2 : -2; return; }     /* 4.10.0: only an admin saves the rest; anyone else's lasts until restart */
    saved_state = sd_ready() && sd_write(SET_FILE, buf, n) == 1 ? 1 : -1;
    if (saved_state == 1) card_wall = wall_pick;
}
/* 30.8.0, for 35: every setting by its number (setting_keys.h), so Samantha changes the same ones the window does. */
int settings_get(int k) {
    int v[SP_COUNT] = { wall_pick, theme_pick, accent_pick, glass_pick, dock_scale_pct, dock_mag, sleep_pick, speed_pick, natural, settings_second(), focus_on, audio_volume(), lang_cur };
    return k >= 0 && k < SP_COUNT ? v[k] : 0;
}
int settings_many(int k) { static const int m[SP_COUNT] = { SET_WALLS, THEME_PICKS, SET_ACCENTS, SET_GLASSES, 101, 3, SET_SLEEPS, SET_SPEEDS, 2, 2, 2, 101, LANG_COUNT }; return k >= 0 && k < SP_COUNT ? m[k] : 0; }
const char *settings_value(int k, int v) {
    if (v < 0 || v >= settings_many(k)) return "";
    switch (k) {
    case SP_WALL: return walls[v].name; case SP_THEME: return settings_theme_name(v); case SP_ACCENT: return accents[v].name; case SP_GLASS: return glasses[v].name; case SP_MAG: return mags[v];
    case SP_SLEEP: return sleeps[v].name; case SP_SPEED: return speeds[v].name; case SP_NATURAL: return v ? "natural" : "the usual way"; case SP_SECOND: return settings_second_name(v); case SP_FOCUS: return v ? "on" : "off"; case SP_LANG: return lang_english(v);
    }
    return "";
}
/* Read back, not remembered: 1 when the file on the card has this setting as it is now. Focus off is no line at all, so a card from before reads the same. */
int settings_kept(int k) {
    static const char *const key[SP_COUNT] = { "wall=", "theme=", "accent=", "glass=", "dock=", "zoom=", "sleep=", "mouse=", "natural=", "second=", "focus=", "volume=", "lang=" };
    char buf[160], dir[9]; int got = -1, v = settings_get(k);
    if (k < 0 || k >= SP_COUNT || !sd_ready() || !sd_enter_jt(0)) return 0;
    if (k == SP_WALL && home_active()) { if (home_mine(dir) && home_in(dir, 0)) got = fat_read_file(WALL_FILE, buf, sizeof buf); fat_cwd_set(0); }
    else { got = fat_read_file(k == SP_LANG ? "LANG.TXT" : SET_FILE, buf, sizeof buf); fat_chdir(".."); }
    for (int i = 0, j; i < got; i++) {
        if (i && buf[i - 1] != '\n') continue;
        for (j = 0; key[k][j] && i + j < got && buf[i + j] == key[k][j]; j++) ;
        if (key[k][j]) continue;
        if (k == SP_LANG) return i + j + 1 < got && buf[i + j] == lang_code(v)[0] && buf[i + j + 1] == lang_code(v)[1];
        int x = 0; for (j += i; j < got && buf[j] >= '0' && buf[j] <= '9'; j++) x = x * 10 + buf[j] - '0';
        return (k == SP_WALL ? wall_from(x) : x) == v;
    }
    return got > 0 && k == SP_FOCUS && !v;
}
/* At sign-in and at the login screen (login_ui.h): the signed-in person's ~/WALL.TXT, else the card's wallpaper. The caller
   repaints. */
void settings_user_wall(void) {
    int w = card_wall, v = 0, d = 0, m = 0, g = 0;
    char dir[9], t[16];
    if (home_active() && home_mine(dir) && sd_ready() && sd_enter_jt(0)) {
        if (home_in(dir, 0)) {
            int got = fat_read_file(WALL_FILE, t, sizeof t), fw = -1;
            if (got > 0) settings_parse(t, (unsigned)got, &v, &fw, &d, &m, &g);
            if (fw >= 0) w = PARK_WAS_DEFAULT && fw == WALL_OLD_DEFAULT && pre_look(t, got) ? card_wall : fw;   /* 15.3.1: the card's choice, not the default */
        }
        fat_cwd_set(0);
    }
    if (w != wall_pick) settings_set_wall(w);
}
/* After sd_mount, before the desktop is first painted on the Pi. The choices that need the screen (the wallpaper) repaint it
   when it is already up, as on QEMU's virt machine, where the desktop is drawn before the card is looked at. */
void settings_load(void) {
    char buf[160];
    int vol = audio_volume(), wall = wall_pick, dock = dock_scale_pct, mag = dock_mag, glass = glass_pick;
    if (!sd_ready() || !sd_enter_jt(0)) return;
    int got = fat_read_file(SET_FILE, buf, sizeof buf);
    fat_chdir("..");
    if (got <= 0) return;
    int mag0 = mag; mag = -1;
    settings_parse(buf, (unsigned)got, &vol, &wall, &dock, &mag, &glass);
    if (mag < 0) { mag = mag0; wall = wall_pick; }   /* 8.9.0: a file from before 8.9 (no zoom= line) keeps its volume and dock,
                                                       but its wallpaper was the old default, so the new default (the park on
                                                       the Pi) shows once; the next save writes zoom= and the choice sticks */
    if (PARK_WAS_DEFAULT && wall == WALL_OLD_DEFAULT && pre_look(buf, got)) wall = WALL_DEFAULT;
    for (int i = 0; i + 7 < got; i++)   /* 13.4.0: sleep=N, a line settings_parse does not know */
        if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 6, "sleep=") && buf[i + 6] >= '0' && buf[i + 6] < '0' + SET_SLEEPS) settings_set_sleep(buf[i + 6] - '0');
    int accent0 = accent_pick;
    for (int i = 0; i + 8 < got; i++)   /* 13.21.0: accent=N, the same way */
        if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 7, "accent=") && buf[i + 7] >= '0' && buf[i + 7] < '0' + SET_ACCENTS) settings_set_accent(buf[i + 7] - '0');
    for (int i = 0; i + 8 < got; i++)   /* 19.0.0: second=N, the same way */
        if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 7, "second=") && (buf[i + 7] == '0' || buf[i + 7] == '1')) settings_set_second(buf[i + 7] - '0');
    for (int i = 0; i + 7 < got; i++) {   /* 26.24.0: mouse=N and natural=N, the same way */
        if (i && buf[i - 1] != '\n') continue;
        if (key_is(buf + i, 6, "mouse=") && buf[i + 6] >= '0' && buf[i + 6] < '0' + SET_SPEEDS) settings_set_speed(buf[i + 6] - '0');
        if (i + 9 < got + 1 && key_is(buf + i, 8, "natural=") && (buf[i + 8] == '0' || buf[i + 8] == '1')) settings_set_natural(buf[i + 8] - '0');
    }
    for (int i = 0; i + 7 < got; i++) if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 7, "focus=1")) focus_on = 1;   /* 30.8.0; the menu bar is painted after this on the Pi, and by the repaint below on QEMU */
    for (int i = 0; i + 8 < got; i++) if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 7, "hosted=") && buf[i + 7] >= '1' && buf[i + 7] <= '9') sam_hosted = buf[i + 7] - '0';   /* 30.35.0 */
    int theme0 = ui_theme, pick0 = theme_pick, focus0 = 0;
    for (int i = 0; i + 7 < got; i++)   /* 18.12.0: theme=N, the same way */
        if ((!i || buf[i - 1] == '\n') && key_is(buf + i, 6, "theme=") && buf[i + 6] >= '0' && buf[i + 6] < '0' + THEME_PICKS) settings_set_theme(buf[i + 6] - '0');
    audio_set_volume(vol);
    settings_set_dock(dock);
    settings_set_mag(mag);
    card_wall = wall;
    int was = glass_pick; settings_set_glass(glass);
    if (wall != wall_pick) { settings_set_wall(wall); desktop_wall_changed(); }
    else if (glass_pick != was || accent_pick != accent0 || ui_theme != theme0 || theme_pick != pick0 || focus_on != focus0) desktop_wall_changed();   /* 11.3.0: the bar's glass is part of the desktop's paint; 13.23.1: so is the accent, one loaded from the card repaints a desktop already drawn */
    saved_state = 1;
    kputs("settings loaded volume "); kdec((unsigned)audio_volume()); kputs(" wall "); kdec((unsigned)wall_pick); kputs(" dock "); kdec((unsigned)dock_scale_pct); kputs(" mag "); kdec((unsigned)dock_mag); kputs(" glass "); kdec((unsigned)glass_pick); kputs("\n");
}
