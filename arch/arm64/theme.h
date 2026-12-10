/* 18.12.0, the first step of 20 (Themes): Settings, Display, Theme picks the desktop's look. This step themes the menu bar,
   the glass and everything drawn on it (the mark, the title, the clock, the status icons, notices); the windows, the dock
   and the apps follow in the next steps, each reading this same table. Light is the bar as it always was, byte for byte:
   the wallpaper with white mixed in (Glass, 11.3.0) under near-black ink. Dark mixes near-black in instead, under near-white
   ink, and never mixes less than Frosted's 176 of 256, so the ink stays readable over any wallpaper, a white one included
   (tools/checks/arm64-theme-check.py holds every glass over white, grey and black to WCAG's 4.5 to 1).
   18.13.0: the windows too. band is a window frame's title band and rim, band_ink its title, band_rule the hairline under
   the band, hint the Terminal's grey status text in the band. The content well inside stays the app's own. settings.c's
   settings_set_theme hands them to kernel/gui_paint.c (gui_band and the rest), which every port's frame reads; only the
   Pi changes them. 18.14.0: tray and tray_rule are the dock's, gui_tray and gui_tray_rule there; the Pi's dock tiles are
   blended against gui_tray, and its kept magnify tiles re-blend when it changes. 19.12.0: panel is the card Spotlight,
   the Launchpad and Mission Control draw on, panel_ink and panel_hint its text, panel_rule its hairline, panel_chip Mission
   Control's unselected desktop chips and empty thumbnails, panel_grey a name that cannot open (the Trash). well is
   a kernel-drawn window's content well (Clock, Brick, the Calculator), cream in Light as gui_paint.c's frame leaves it;
   field a white box on it (the Calculator's display and keys, Settings' cards), link the blue of an error or a link;
   side, side_rule and side_sel Settings' sidebar, its edge and its chosen section, card_rule the hairline between a card's
   rows, track a switch that is off, button a plain button, pick a chosen row on a card (Wi-Fi). 19.13.0: named themes.
   Midnight is a dark one in navy, Graphite a light one in cool greys, Contrast black on white with no glass to
   speak of. dark says which of an app's two palettes a theme wants (JT_SYS_THEME answers it): apps know Light and Dark
   only, so Midnight's apps are Dark ones and Graphite's and Contrast's are Light ones. Pure: no kernel state, so the check builds
   it on the host. */
#ifndef THEME_H
#define THEME_H
#define THEMES 5
#define THEME_DEFAULT 0
struct jt_theme { const char *name; unsigned glass, ink, rule; int min_a; unsigned band, band_ink, band_rule, hint, tray, tray_rule;
                  unsigned panel, panel_ink, panel_hint, panel_rule, panel_chip, panel_grey, well, field, link,
                  side, side_rule, side_sel, card_rule, track, button, pick; int dark; };
static const struct jt_theme jt_themes[THEMES] = {
    { "Light", 0x00FFFFFFu, 0x001C1C1Eu, 0x00BDB8B0u, 0,      /* MENUBAR_RULE, the bar's ink since 3.x */
      0x00F5F0EBu, 0x001C1C1Eu, 0x00D9D3CBu, 0x0075726Eu,     /* the window frame as it always was (kernel/gui_paint.c) */
      0x00EFEBE4u, 0x00D6D0C6u,                                /* the dock tray, DOCK_TRAY_COLOR, and its hairlines */
      0x00FAF8F4u, 0x001C1C1Eu, 0x0075726Eu, 0x00DDD8CEu, 0x00E6E1D9u, 0x00A8A39Cu,
      0x00F5F0EBu, 0x00FFFFFFu, 0x000062CCu,
      0x00F0EAE1u, 0x00DDD5C8u, 0x00E2D9C9u, 0x00E8E2D8u, 0x00C7C0B4u, 0x00EDE6DCu, 0x00F3E2D8u, 0 },   /* Spotlight's and the Launchpad's card as they were */
    { "Dark",  0x001C1C1Eu, 0x00F5F5F7u, 0x00000000u, 176,
      0x002C2C2Eu, 0x00F5F5F7u, 0x001C1C1Eu, 0x00AEAEB2u,
      0x003A3A3Cu, 0x0048484Au,
      0x002C2C2Eu, 0x00F5F5F7u, 0x00AEAEB2u, 0x0048484Au, 0x003A3A3Cu, 0x006C6C70u,
      0x001C1C1Eu, 0x002C2C2Eu, 0x004DA3FFu,
      0x00242426u, 0x0038383Au, 0x003A3A3Cu, 0x0038383Au, 0x005A5A5Eu, 0x003A3A3Cu, 0x003A3A3Cu, 1 },
    { "Midnight", 0x00101828u, 0x00F5F5F7u, 0x00000000u, 176,  /* 19.13.0: navy glass over the wallpaper, near-white ink */
      0x001C2433u, 0x00F5F5F7u, 0x00101828u, 0x00A8B3C7u,
      0x002A3446u, 0x003A465Au,
      0x001C2433u, 0x00F5F5F7u, 0x00A8B3C7u, 0x003A465Au, 0x002A3446u, 0x006C7890u,
      0x00121A28u, 0x001C2433u, 0x005AA9FFu,
      0x00161E2Cu, 0x002A3446u, 0x002A3446u, 0x002A3446u, 0x004A5670u, 0x002A3446u, 0x002A3446u, 1 },
    { "Graphite", 0x00F2F3F5u, 0x001C1C1Eu, 0x00C7CAD1u, 200,  /* 19.13.0: cool greys, no cream; the glass is never thin */
      0x00ECEEF1u, 0x001C1C1Eu, 0x00D5D8DEu, 0x005F6368u,
      0x00E4E6EAu, 0x00CDD0D6u,
      0x00F7F8FAu, 0x001C1C1Eu, 0x005F6368u, 0x00D5D8DEu, 0x00E4E6EAu, 0x009AA0A6u,
      0x00F2F3F5u, 0x00FFFFFFu, 0x000062CCu,
      0x00EBEDF0u, 0x00D5D8DEu, 0x00DDE1E6u, 0x00E4E6EAu, 0x00B9BEC5u, 0x00E4E6EAu, 0x00DCE6F5u, 0 },
    { "Contrast", 0x00FFFFFFu, 0x00000000u, 0x00000000u, 240,   /* 19.13.0: black on white, the wallpaper all but hidden */
      0x00FFFFFFu, 0x00000000u, 0x00000000u, 0x003A3A3Cu,
      0x00FFFFFFu, 0x00000000u,
      0x00FFFFFFu, 0x00000000u, 0x003A3A3Cu, 0x00000000u, 0x00E5E5EAu, 0x006C6C70u,
      0x00FFFFFFu, 0x00FFFFFFu, 0x000040A0u,
      0x00F2F2F7u, 0x00000000u, 0x00D1D1D6u, 0x008E8E93u, 0x008E8E93u, 0x00E5E5EAu, 0x00D1E3FFu, 0 },
};
static inline int theme_clamp(int i) { return ((i % THEMES) + THEMES) % THEMES; }
/* 19.12.0: the kernel's own screens (keys.c's Spotlight, Launchpad and Mission Control; desk.c's Clock and Brick; pointer.c's Calculator; Settings and its pages) read the
   theme showing, settings.c's ui_theme, through these. Macros only, so the host check still builds this file alone. */
extern int ui_theme;
#define PANEL       (jt_themes[theme_clamp(ui_theme)].panel)
#define PANEL_INK   (jt_themes[theme_clamp(ui_theme)].panel_ink)
#define PANEL_HINT  (jt_themes[theme_clamp(ui_theme)].panel_hint)
#define PANEL_RULE  (jt_themes[theme_clamp(ui_theme)].panel_rule)
#define PANEL_CHIP  (jt_themes[theme_clamp(ui_theme)].panel_chip)
#define PANEL_GREY  (jt_themes[theme_clamp(ui_theme)].panel_grey)
#define WELL        (jt_themes[theme_clamp(ui_theme)].well)
#define FIELD_BOX   (jt_themes[theme_clamp(ui_theme)].field)
#define LINK        (jt_themes[theme_clamp(ui_theme)].link)
#define SIDE        (jt_themes[theme_clamp(ui_theme)].side)
#define SIDE_RULE   (jt_themes[theme_clamp(ui_theme)].side_rule)
#define SIDE_SEL    (jt_themes[theme_clamp(ui_theme)].side_sel)
#define CARD_RULE   (jt_themes[theme_clamp(ui_theme)].card_rule)
#define TRACK       (jt_themes[theme_clamp(ui_theme)].track)
#define BUTTON      (jt_themes[theme_clamp(ui_theme)].button)
#define PICK        (jt_themes[theme_clamp(ui_theme)].pick)
#define COURT       (jt_themes[theme_clamp(ui_theme)].tray)   /* Brick's court: the dock tray's colour */
static inline unsigned theme_alpha(int t, int a) {   /* the glass's share of 256 this theme mixes in, given Settings' Glass */
    int m = jt_themes[theme_clamp(t)].min_a;
    return (unsigned)(a < m ? m : a);
}
/* One bar pixel: the wallpaper's, with the theme's glass mixed in. Each lane is (wall * (256 - a) + (glass + 1) * a) / 256:
   the + 1 makes a white glass exactly 11.3.0's (wall * (256 - a) >> 8) + a, so Light's bar is unchanged to the bit. */
static inline unsigned theme_lane(unsigned w, unsigned g, unsigned al) { return (w * (256 - al) + (g + 1) * al) >> 8; }
static inline unsigned theme_bar_px(int t, unsigned wall, int a) {
    unsigned g = jt_themes[theme_clamp(t)].glass, al = theme_alpha(t, a);
    return theme_lane(wall >> 16 & 255, g >> 16 & 255, al) << 16 | theme_lane(wall >> 8 & 255, g >> 8 & 255, al) << 8
         | theme_lane(wall & 255, g & 255, al);
}
#endif
