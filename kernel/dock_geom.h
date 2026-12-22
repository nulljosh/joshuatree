#ifndef DOCK_GEOM_H
#define DOCK_GEOM_H

/* Dock geometry and hit-testing, split out of kernel.c. Pure layout math:
   how big a tile is, where the dock's rect sits, which slot a point falls
   in. No drawing here, that stays in kernel.c's gui_draw_dock* code. */

#define GUI_ICON_COUNT 12
/* 15.10.0: how many tiles the dock draws. The i386 and x86-64 docks draw their twelve; the Pi's draws sixteen (its
   Makefile sets DOCK_TILES), each a slot of the Spotlight table (arch/arm64/crash.c dock_tiles). */
#ifndef DOCK_TILES
#define DOCK_TILES GUI_ICON_COUNT
#endif
/* 30.25.0: how many it draws now. The Pi's takes a tile more, before the Trash, for each open app that has none of its own
   (crash.c guests_tick), up to DOCK_GUESTS; the tiles keep their size and the tray widens. The PC docks never change. */
#ifdef DOCK_GUESTS
#define DOCK_MAX (DOCK_TILES + DOCK_GUESTS)
extern int dock_count;
#else
#define DOCK_MAX DOCK_TILES   /* a host test that includes kmain.h has no DOCK_GUESTS either */
#define dock_count DOCK_TILES
#endif

/* v36 (0.36.0): the icon size is *derived* from how many icons there are,
   instead of a constant that silently overflows the screen. DOCK_BUDGET is
   the widest the dock may ever draw, leaving a real margin on both sides
   of the 800px screen. */
#define DOCK_BUDGET     740
#define DOCK_GAP        6
#define DOCK_PAD        10
#define DOCK_MARGIN_BOT 24
#define DOCK_TRAY_COLOR 0x00EFEBE4 /* the one surface colour every dock tile is blended against */
#define DOCK_DOT_R      2          /* 4.26.0: the running-app dot under a tile (Joshua 2026-10-07, macOS's light), its radius */
#define DOCK_DOT_DY     7          /* ...and how far its centre sits under the tile, below the contact shadow, inside DOCK_PAD */
#define DOCK_DOT_COLOR  0x004A4540 /* neutral dark, like macOS, not green */
#define DOCK_DOT_LIGHT  0x00E8E8ED /* on a dark tray */

/* The user-adjustable Settings knob (5-25%), defined non-static in
   kernel.c so gui_dock_icon() here can read it. */
extern int dock_scale_pct;

int gui_dock_icon(void);
#define DOCK_ICON (gui_dock_icon())

int gui_dock_w(void);
int gui_dock_x0(void);
int gui_dock_y0(void);
int gui_slot_x(int slot);
int gui_dock_band_top(void);
int gui_slot_at(int mx);
int gui_dock_hit_test(int mx, int my);

/* Clamps a windowed-app rect (gui_launch_from_dock's x/y/w/h, gui_multiwin_
   geom's) into whatever screen actually opened: those callers' numbers are
   tuned for the desktop's 960x540, far wider than phone mode's 430x760.
   Desktop is unaffected, everything already fits there. */
void gui_clamp_win_rect(int *x, int *y, int *w, int *h);
int gui_parse_res(const char *cl, int *rw, int *rh);

#endif
