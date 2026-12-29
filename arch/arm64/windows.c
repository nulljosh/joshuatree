/* windows.c: cut out of main.c (the god-file split). Window drag and resize for every window the desktop draws, and pointer clicks routed to them. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
/* ---- Window drag and resize. Every window the desktop draws (the Console, the Terminal, Clock, Brick and the Browser in one
   rectangle win_lx..win_lh; the Calculator; an app's frame) is one target of the same path: a press picks the front window and
   what the pointer took hold of, pointer_moved turns the pointer into a new rectangle, and win_set applies it. A press on the
   title band (not on a dot) moves the window, the grab offset kept. A press within RS_ZONE = 12 px of the left, right or
   bottom edge (the bottom-right corner is both) below the title band resizes it, the grabbed edge following the pointer and the
   opposite one staying. The size is held between a minimum (win_limits) and the strip between the menu bar and the dock's
   band, the position inside the screen and that strip, so no band is ever under a window. A move of the Console family copies
   its pixels (the contents come along as they are, the uncovered part becomes wallpaper, the Console's text origin shifts);
   anything else, a resize or a move of the Calculator or an app, puts wallpaper where the window was, draws the Console behind
   whole if the old place met it, then draws the window again at the new rectangle, so it lays its content out to the new
   size: the Console and Terminal re-fit their columns and rows, the Browser re-wraps, the Clock and Brick re-centre, the
   Calculator re-spaces its keys, and an app gets JT_EV_RESIZE (the same event i386's compositor sends), answers it with a
   second JT_SYS_WINDOW_OPEN and redraws. The left button going up ends it. The Console is not moved while the Calculator or
   an app is open (it is behind: there is no stacking to repaint). ---- */
#define WT_MAIN 0
#define WT_CALC 1
#define WT_APP  2
#define RS_L 1
#define RS_R 2
#define RS_B 4
#define RS_T 8      /* 20.1.0: the top edge, a thin strip over the title band */
#define RS_TOP 3     /* logical px inside the top edge that take hold of it (the rest of the band moves the window) */
#define RS_ZONE 12   /* logical px inside an edge that take hold of it */
#define RS_OUT 5     /* 15.12.0: and outside it, where a hand used to a Mac reaches */
#define MIN_WIN_W 320   /* the smallest the Console, Terminal, Browser and Clock shrink to (Brick keeps its first size) */
#define MIN_WIN_H 220
#define MIN_CALC_W 220
#define MIN_CALC_H 260
#define MIN_APP_W 400
#define MIN_APP_H 300
#define GRAB_TITLE (-1)
int in_box(int x, int y, int bx, int by, int bw, int bh);
void clock_paint(void);
void brick_paint(void);
void browser_paint(int report);
int win_def[3][2];   /* each window's size when the desktop drew it first: the Console family's, the Calculator's, an app's */
static int *win_rc(int t, int i) {   /* window t's x, y, w, h (i = 0..3); the app's are the front app's, so no table can hold their addresses */
    static int *const a[2][4] = { { &win_lx, &win_ly, &win_lw, &win_lh }, { &calc_lx, &calc_ly, &calc_lw, &calc_lh } };
    int *b[4] = { &app_lx, &app_ly, &app_lw, &app_lh };
    return t == WT_APP ? b[i] : a[t][i];
}
int drag_on, drag_dx, drag_dy;   /* a title-band press is moving the window; where inside it the pointer took hold, logical px */
static int rs_on, rs_dx, rs_dy, rs_dt;  /* an edge press is resizing it: the edges taken (RS_*), and how far the pointer was past the right and bottom edges (rs_dt: below the top) */
static int grab_quiet, grab_was[4];     /* 20.1.0: the hold began with a raise; a press and release that moved nothing says nothing */
static int drag_t;                      /* which window (WT_*) either is acting on */
int win_dragging(void) { return drag_on || rs_on; }   /* 13.23.1: app_tick gives the apps no slices while a window is held, so a pass is the drag alone */
int app_drag;
int win_sizing;                  /* win_set is redrawing a window at a new size: the Clock keeps its log line for the minute */
static int win_target(void) {   /* the window that takes a drag: the one in front, -1 for none */
    if (spot_live) return -1;
    if (brick_live || clock_live || browser_live || settings_live) return WT_MAIN;
    if (app_wbytes && app_front) return WT_APP;
    if (calc_live && calc_front) return WT_CALC;
    if (con_live && !calc_front && !app_front) return WT_MAIN;   /* 7.5.5: the Console or Terminal in front, with or without an app or the Calculator open behind it */
    return -1;
}
static void win_limits(int t, int *minw, int *minh) {   /* a window opens at its default size and never has to be larger than that to fit its content: the Brick field has a fixed size, the rest shrink to a floor */
    int dw = win_def[t][0], dh = win_def[t][1], fw = t == WT_APP ? MIN_APP_W : t == WT_CALC ? MIN_CALC_W : MIN_WIN_W, fh = t == WT_APP ? MIN_APP_H : t == WT_CALC ? MIN_CALC_H : MIN_WIN_H;
    if (t == WT_MAIN && brick_live) { fw = dw; fh = dh; }
    *minw = fw < dw ? fw : dw; *minh = fh < dh ? fh : dh;
}
static int win_grab(int t, int x, int y) {   /* what a press at (x, y) takes hold of: GRAB_TITLE, a mask of RS_* edges, or 0 for the window's inside */
    int wx = *win_rc(t, 0), wy = *win_rc(t, 1), ww = *win_rc(t, 2), wh = *win_rc(t, 3);
    if (!in_box(x, y, wx - RS_OUT, wy - RS_OUT, ww + 2 * RS_OUT, wh + 2 * RS_OUT)) return 0;
    int lr = (x < wx + RS_ZONE ? RS_L : 0) | (x >= wx + ww - RS_ZONE ? RS_R : 0);
    if (y < wy + RS_TOP) return RS_T | lr;   /* 20.1.0: the top edge, and its corners */
    if (y < wy + 30 && (x < wx + RS_TOP || x >= wx + ww - RS_TOP)) return x < wx + RS_TOP ? RS_L : RS_R;   /* 20.1.0: beside the title band the sides still resize */
    if (y < wy + 30) {   /* the title band, but not the three dots (radius 7, a pixel spare) */
        for (int d = 0; d < 3; d++) { int dx = x - (wx + 24 + 22 * d), dy = y - (wy + 16); if (dx * dx + dy * dy <= 8 * 8) return 0; }
        return GRAB_TITLE;
    }
    return (x < wx + RS_ZONE ? RS_L : 0) | (x >= wx + ww - RS_ZONE ? RS_R : 0) | (y >= wy + wh - RS_ZONE ? RS_B : 0);
}
int win_edge(void) {   /* 15.12.0, pointer.c: the edges (RS_*) under the pointer, or held, which turn the arrow into a double one */
    int s = (int)window_scale(), x = (int)mouse_x / s, y = (int)mouse_y / s, t = win_target(), g;
    if (rs_on) return rs_on;
    if (desk_full) return 0;
    if (drag_on || t < 0 || (t == WT_MAIN && brick_live) || gui_dock_hit_test(x, y) >= 0) return 0;
    g = win_grab(t, x, y);
    return g > 0 ? g : 0;
}
static void app_note_resize(void) {   /* JT_EV_RESIZE for the app; one waiting event is updated rather than a second queued, so a long drag asks once for the size it ends on */
    if (!app_cur) return;
    for (unsigned i = app_qh; i != app_qt; i++) if (app_q[i % APP_EVQ].kind == 4) { app_q[i % APP_EVQ].a = (int)app_cw; app_q[i % APP_EVQ].b = (int)app_ch; app_kick = 1; return; }
    app_push(4, (int)app_cw, (int)app_ch);
}
/* 4.3.0: the damage of a moved or resized Calculator or app window, physical px x0..x1 by y0..y1 (the old and new rectangles'
   union), put together from the bottom up: the wallpaper (and the line over the dock when it is that low), the Console if it
   is open behind, then the Calculator or every app window that meets the union, back to front. With the back buffer it is
   drawn on the scratch screen, where each window may be drawn whole (its corners blend over whatever is there, and outside the
   union that is never looked at), and only the union is copied into the back buffer. So nothing outside it changes, a window
   behind comes back where the moved one uncovered it, and no corner is blended over itself twice. */
static int box_meets(int x0, int y0, int x1, int y1, int lx, int ly, int lw, int lh) {
    int s = (int)window_scale();
    return x0 < (lx + lw) * s && lx * s < x1 && y0 < (ly + lh) * s && ly * s < y1;
}
void paint_clip(int x0, int y0, int x1, int y1);   /* crash.c, 21 */
void paint_unclip(void);
static void row_copy(unsigned *d, const unsigned *src, int n) {   /* 21: n pixels; d before src or apart, so a forward copy is safe; two at a time when both line up */
    int i = 0;
    if (!(((unsigned long)d ^ (unsigned long)src) & 7)) {
        if ((unsigned long)d & 7 && n > 0) { d[0] = src[0]; i = 1; }
        unsigned long *dl = (unsigned long *)(d + i); const unsigned long *sl = (const unsigned long *)(src + i);
        for (; i + 2 <= n; i += 2) *dl++ = *sl++;
    }
    for (; i < n; i++) d[i] = src[i];
}
int main_other(void) { return brick_live || clock_live || browser_live || settings_live; }   /* what else can be in the Console family's rectangle */
void main_draw(void) {   /* the Console family's window, whole */
    if (brick_live) brick_paint();
    else if (clock_live) clock_paint();
    else if (browser_live) { br_frame = 1; browser_paint(0); }
    else if (settings_live) set_paint();
    else pane_draw();
}
/* 40.6.0: Settings, Blackcomb, Brick and the clock take the Console family's rectangle and end nothing: the apps and the
   Calculator stay open behind (Settings did this for apps from 19.14.0; the other three ended every app). Only one of the
   four is up at a time, so one record of what was in front is enough. */
static int over_app, over_calc, over_con;
void main_over(void) {   /* before the window's flag is set: console_close raises what was behind, and that must not close it again */
    over_app = app_front; over_calc = calc_front; app_front = calc_front = 0;
    over_con = con_live;
    console_close();
    app_front = calc_front = 0;   /* 28.1.0: closing the Console puts the app behind it in front, and its next frame went over the window */
}
void main_under(void) {   /* after the flag is cleared and the rectangle is the window's own: what was behind comes back, in its old order */
    int front = app_zn && (over_app || !over_con);
    cur_hide();
    wall_vacate(win_lx, win_ly, win_lw, win_lh, 0);
    if (calc_live) calc_paint();
    if (app_zn && !front) app_paint_behind();
    if (over_con) { con_live = 0; pane_open(cp); }
    if (front) { app_front = 1; ap = &apps[app_top >= 0 ? app_top : app_z[0]]; app_paint_behind(); }
    else if (calc_live && (over_calc || !over_con)) calc_raise();
    cur_show();
}
static void desk_compose(int x0, int y0, int x1, int y1) {
    unsigned *keep = fb;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fb_w) x1 = (int)fb_w;
    if (y1 > (int)fb_h) y1 = (int)fb_h;
    if (x1 <= x0 || y1 <= y0) return;
    if (fb_scan) fb = (unsigned *)(FB_RAM_BASE + FB_RAM_MAX);
    fb_mute++;
    paint_clip(x0, y0, x1, y1);   /* 21: the fills and the app blits stay inside; text may spill, into the scratch buffer only */
    wall_fill(x0, y0, x1 - x0, y1 - y0);
    int con_top = main_other() || (!calc_front && !app_front), con_in = (con_live || main_other()) && box_meets(x0, y0, x1, y1, win_lx, win_ly, win_lw, win_lh);   /* 7.5.5: the Console in front is drawn last */
    if (con_in && !con_top) { int cf = calc_front, af = app_front; calc_front = app_front = 0; pane_draw(); calc_front = cf; app_front = af; }
    if (calc_live && box_meets(x0, y0, x1, y1, calc_lx, calc_ly, calc_lw, calc_lh)) calc_paint();
    struct app *k = ap;
    for (int z = (int)app_zn - 1; z >= 0; z--) { ap = &apps[app_z[z]]; if (app_wbytes && box_meets(x0, y0, x1, y1, app_lx, app_ly, app_lw, app_lh)) app_paint(); }
    ap = k;
    if (con_in && con_top) main_draw();
    paint_unclip();
    fb_mute--;
    if (fb != keep) {
        for (int j = y0; j < y1; j++) row_copy(keep + (unsigned)j * fb_pitch + (unsigned)x0, fb + (unsigned)j * fb_pitch + (unsigned)x0, x1 - x0);
        fb = keep;
    }
}
/* 21, a smooth desktop: the window in front moves by copying its own pixels, then only what it uncovered is composed again
   (the old rectangle less the new, an L of two bands at most), and its four rounded corners, whose edge pixels blend over
   whatever is under them. Every window was painted again on every step before: 520 ms a step at 1080p in QEMU, three apps
   open (arm64-dirtyrect-check.py prints the step). */
static void win_shift(int ox, int oy, int w, int h, int px, int py) {   /* physical px: the rectangle at (ox, oy) to (px, py) in fb */
    int dx = px - ox, dy = py - oy;
    for (int j = 0; j < h; j++) {
        int r = dy > 0 ? h - 1 - j : j;
        unsigned *src = fb + (unsigned)(oy + r) * fb_pitch + (unsigned)ox, *dst = fb + (unsigned)(py + r) * fb_pitch + (unsigned)px;
        if (dy == 0 && dx > 0) { for (int i = w - 1; i >= 0; i--) dst[i] = src[i]; }   /* the same row, moving right: the far end first */
        else row_copy(dst, src, w);
    }
}
static void win_uncover(int ox, int oy, int px, int py, int w, int h) {   /* physical px: compose the old rectangle less the new, then the new one's corners */
    int s = (int)window_scale(), r = 18 * s;   /* gui_draw_window_frame_st's corner radius */
    int top = oy > py ? oy : py, bot = oy + h < py + h ? oy + h : py + h;   /* the rows both share */
    if (py > oy) desk_compose(ox, oy, ox + w, py);              /* moved down: the band above */
    if (py < oy) desk_compose(ox, py + h, ox + w, oy + h);      /* moved up: the band below */
    if (px > ox) desk_compose(ox, top, px, bot);                /* moved right: the band to the left */
    if (px < ox) desk_compose(px + w, top, ox + w, bot);        /* moved left: the band to the right */
    desk_compose(px, py, px + r, py + r); desk_compose(px + w - r, py, px + w, py + r);
    desk_compose(px, py + h - r, px + r, py + h); desk_compose(px + w - r, py + h - r, px + w, py + h);
}
#ifdef FB_TRACE
unsigned long win_t0;   /* 21: when this step began; fb_release prints the step's time */
#endif
/* 30.22.0: windows under the dock (crash.c, dock_under). A window that ends below the dock's strip takes the dock out of the
   picture, and when none is left there it goes back in. */
static void full_tick(void); static void full_moved(void);
static int below(int y, int h) { return (y + h) * (int)window_scale() > dock_strip_top(); }
static int any_low(void) {
    if ((con_live || main_other()) && below(win_ly, win_lh)) return 1;
    if (calc_live && below(calc_ly, calc_lh)) return 1;
    for (unsigned i = 0; i < APP_SLOTS; i++) if (apps[i].wbytes && below(apps[i].ly, apps[i].lh)) return 1;   /* minimized ones and other desktops' too: they come back where they were */
    return 0;
}
static void dock_enter(void) {
    int t = dock_strip_top(), W = (int)fb_w, H = (int)fb_h;
    cur_hide(); dock_band_mode(1);
    wall_fill(0, t, W, H - t);
    if (any_low()) desk_compose(0, t, W, H);
    fb_flush(0, t, W, H - t); cur_show();
    con_quiet = 1; uart_puts("dock: over a window\n");
}
static void dock_plain(int t) {   /* the strip from t down: the wallpaper, and the dock on it */
    int W = (int)fb_w, H = (int)fb_h;
    cur_hide(); wall_fill(0, t, W, H - t);
    dock_band_mode(0);
    fb_flush(0, t, W, H - t); cur_show();
}
static void dock_leave(void) {
    dock_plain(dock_under_top);
    con_quiet = 1; uart_puts("dock: nothing under it\n");
}
void dock_relayout(void) { if (dock_under) dock_band_mode(1); else dock_plain(dock_strip_top()); }   /* 30.25.0: crash.c guests_tick */
static void lift(int *y, int h) { int s = (int)window_scale(), top = sg(MENUBAR_H) / s + 8; if (below(*y, h)) { *y = dock_strip_top() / s - h; if (*y < top) *y = top; } }
void dock_under_tick(void) {   /* the main loop, every pass */
    extern int desktop_up;
    if (!fb || !desktop_up || login_live) return;
    if (desk_full) full_tick();
    if (spot_live || win_dragging()) return;
    if (!con_live && !main_other()) lift(&win_ly, win_lh);   /* a window that was closed down there opens above the dock */
    if (!calc_live) lift(&calc_ly, calc_lh);
    for (unsigned i = 0; i < APP_SLOTS; i++) if (!apps[i].wbytes && !apps[i].cur) lift(&apps[i].ly, apps[i].lh);
    int want = any_low() && dock_can_under(0);
    if (want && !dock_under) dock_enter();
    else if (!want && dock_under) dock_leave();
    else if (dock_under && dock_under_top != dock_strip_top()) { int a = dock_under_top, b = dock_strip_top(); dock_under_top = b; if (b < a) a = b; fb_flush(0, a, (int)fb_w, (int)fb_h - a); }   /* Settings made the dock another size */
}
static void win_set(int t, int nx, int ny, int nw, int nh) {   /* the one place a window changes rectangle */
    if (!fb) return;
    int *px_ = win_rc(t, 0), *py_ = win_rc(t, 1), *pw_ = win_rc(t, 2), *ph_ = win_rc(t, 3);
    if (nx == *px_ && ny == *py_ && nw == *pw_ && nh == *ph_) return;
    if (!dock_under && below(ny, nh) && dock_can_under(nh)) dock_enter();
#ifdef FB_TRACE
    win_t0 = cnt_now();
#endif
    int s = (int)window_scale(), ox = *px_ * s, oy = *py_ * s, w = *pw_ * s, h = *ph_ * s, px = nx * s, py = ny * s, dx = px - ox, dy = py - oy;
    int resized = nw != *pw_ || nh != *ph_, over = oy + h > (int)fb_h;   /* over: its last rows are past the screen's end, where nothing was drawn to copy */
    int ux = ox < px ? ox : px, uy = oy < py ? oy : py, ex = ox + w > px + nw * s ? ox + w : px + nw * s, ey = oy + h > py + nh * s ? oy + h : py + nh * s;
    fb_hold(); fb_tag = 1;   /* 4.3.0: everything below reaches the screen as one copy, the old and new rectangles' union */
    cur_hide(); cur_frozen++;
    int behind = calc_live;   /* 7.5.5: another window is open behind the Console: the union is composed, not filled with wallpaper */
    for (unsigned z = 0; z < app_zn; z++) if (apps[app_z[z]].wbytes) behind = 1;
    int meets = px < ox + w && ox < px + w && py < oy + h && oy < py + h;   /* 21: a step that overlaps where it was can move by copying */
    if (t == WT_MAIN && behind && con_live && !brick_live && !clock_live && !browser_live && !settings_live && !resized && !over && fb_scan && meets && !calc_front && !app_front) {
        win_shift(ox, oy, w, h, px, py);   /* 21: the Console in front of other windows */
        *px_ = nx; *py_ = ny;
        con_x += dx; con_y += dy; con_wx += dx; con_wy += dy;
        win_uncover(ox, oy, px, py, w, h);
    } else if (t == WT_MAIN && behind && con_live && !brick_live && !clock_live && !browser_live && !settings_live) {
        *px_ = nx; *py_ = ny; *pw_ = nw; *ph_ = nh;
        if (resized) con_fit(); else { con_x += dx; con_y += dy; con_wx += dx; con_wy += dy; }
        win_sizing = resized;
        desk_compose(ux, uy, ex, ey);
        win_sizing = 0;
    } else if (t == WT_MAIN && !resized && over) {
        *px_ = nx; *py_ = ny;
        con_x += dx; con_y += dy; con_wx += dx; con_wy += dy;
        desk_compose(ux, uy, ex, ey);
    } else if (t == WT_MAIN && !resized) {
        wall_vacate(*px_, *py_, *pw_, *ph_, 1);   /* what overhangs the frame stays behind otherwise */
        for (int j = 0; j < h; j++) {   /* a memmove by rows: the far rows first when moving down, the far columns first when moving right */
            int r = dy > 0 ? h - 1 - j : j;
            unsigned *src = fb + (unsigned)(oy + r) * fb_pitch + (unsigned)ox, *dst = fb + (unsigned)(py + r) * fb_pitch + (unsigned)px;
            if (dx > 0) for (int i = w - 1; i >= 0; i--) dst[i] = src[i];
            else for (int i = 0; i < w; i++) dst[i] = src[i];
        }
        wall_minus(ox, oy, w, h, px, py, w, h);
        *px_ = nx; *py_ = ny;
        con_x += dx; con_y += dy; con_wx += dx; con_wy += dy;   /* con_layout's origin and the title bar's "lines N-M" follow; the size, and so the rows and columns, are unchanged */
    } else if (t == WT_MAIN) {
        wall_minus(ox, oy, w, h, px, py, nw * s, nh * s);
        wall_minus(px, py, nw * s, nh * s, px + 14 * s, py + 14 * s, (nw - 28) * s, (nh - 28) * s);   /* 27.0.0: wallpaper under the new edge too: a smaller window's round corners were blended over its own old inside, and came out square */
        *px_ = nx; *py_ = ny; *pw_ = nw; *ph_ = nh;
        win_sizing = resized;
        if (brick_live) brick_paint();
        else if (clock_live) clock_paint();
        else if (browser_live) { br_frame = 1; browser_paint(0); }
        else if (settings_live) set_paint();
        else { con_fit(); pane_draw(); }
        win_sizing = 0;
    } else if (!resized && !over && fb_scan && meets && ((t == WT_APP && app_front && app_zn && ap == &apps[app_z[0]] && !ap->min) || (t == WT_CALC && calc_front && !app_front))) {   /* 21: the front app or the Calculator */
        win_shift(ox, oy, w, h, px, py);
        *px_ = nx; *py_ = ny;
        win_uncover(ox, oy, px, py, w, h);
    } else {
        *px_ = nx; *py_ = ny; *pw_ = nw; *ph_ = nh;
        if (t == WT_APP) { app_cw = (unsigned)(nw - 16); app_ch = (unsigned)(nh - 40); if (resized) app_note_resize(); }
        win_sizing = resized;
        desk_compose(ux, uy, ex, ey);   /* the union again from the wallpaper up, every window that meets it in stacking order */
        win_sizing = 0;
    }
    fb_flush(ux, uy, ex - ux, ey - uy);
    cur_frozen--;
    fb_release();
}
static int sam_was[4];   /* the Terminal's place before her; [2] is 0 when there is none to go back to */
void sam_fill(int on) {   /* 4.20.0: the Samantha tile opens her chat across the screen, menu bar to dock; 30.1.0: `sam` does too, and the Terminal is put back after */
    if (!fb || !con_live || brick_live || clock_live || browser_live || settings_live || calc_front || app_front || cp != &term_p) return;
    int s = (int)window_scale(), top = sg(MENUBAR_H) / s + 8, bottom = gui_dock_band_top() - 22;
    int w = (int)fb_w / s - 32, h = bottom - top, full = win_lx == 16 && win_ly == top && win_lw == w && win_lh == h;
    if (on == full) return;   /* leaving a window somebody sized: it stays */
    if (!on) { if (sam_was[2]) win_set(WT_MAIN, sam_was[0], sam_was[1], sam_was[2], sam_was[3]); sam_was[2] = 0; return; }
    sam_was[0] = win_lx; sam_was[1] = win_ly; sam_was[2] = win_lw; sam_was[3] = win_lh;
    win_set(WT_MAIN, 16, top, w, h);
    con_quiet = 1; uart_puts("dock Samantha: full\n");
}
void win_move_to(int nx, int ny) {   /* the front window (or the Console family's, when none is up) to this place, between the menu bar and (30.22.0) a title band clear of the dock, which the rest goes under */
    int t = drag_on || rs_on ? drag_t : WT_MAIN;
    int s = (int)window_scale(), top = sg(MENUBAR_H) / s + 8, bottom = gui_dock_band_top() - 22, w = *win_rc(t, 2), h = *win_rc(t, 3), right = (int)fb_w / s - w;
    if (nx > right) nx = right;
    if (nx < 0) nx = 0;
    int low = dock_can_under(h) ? gui_dock_y0() - 36 : bottom - h;   /* as on a Mac: the title band stays in reach */
    if (ny > low) ny = low;
    if (ny < top) ny = top;
    win_set(t, nx, ny, w, h);
}
static void win_resize_to(int lx, int ly) {   /* the pointer is at (lx, ly): the grabbed edges follow it, the others stay */
    int t = drag_t, s = (int)window_scale(), bottom = gui_dock_band_top() - 22, top = sg(MENUBAR_H) / s + 8, sw = (int)fb_w / s, mnw, mnh;
    int x = *win_rc(t, 0), y = *win_rc(t, 1), w = *win_rc(t, 2), h = *win_rc(t, 3), r = x + w, bm = y + h, nx = x, ny = y, nw = w, nh = h;
    win_limits(t, &mnw, &mnh);
    if (bm > bottom) bottom = bm;   /* 30.22.0: one already under the dock keeps its end */
    if (rs_on & RS_T) {   /* 20.1.0: the top edge follows the pointer, the bottom stays; never above the menu bar's strip */
        ny = ly - rs_dt; if (ny < top) ny = top;
        nh = bm - ny; if (nh < mnh) nh = mnh;
        ny = bm - nh;
    }
    if (rs_on & RS_R) nw = lx - rs_dx - x;
    if (rs_on & RS_L) { nx = lx - rs_dx; nw = r - nx; }
    if (rs_on & RS_B) nh = ly - rs_dy - y;
    if (rs_on & RS_R) { if (nw > sw - x) nw = sw - x; }
    if (rs_on & RS_L) { if (nw > r) nw = r; }
    if (nw < mnw) nw = mnw;
    if (nh > bottom - ny) nh = bottom - ny;
    if (nh < mnh) nh = mnh;
    if (rs_on & RS_L) nx = r - nw;
    if (rs_on & RS_T) ny = bm - nh;
    if (t == WT_APP && (unsigned long)(nw - 16) * (unsigned)(nh - 40) * 4 > UWIN_MAX) return;   /* the app's buffer must fit its mapped window: the size stays where it last fit */
    win_set(t, nx, ny, nw, nh);
}
/* 13.6.0: the green dot. The front window fills the space between the menu bar and the dock's band, and a second press puts it
   back where it was. ponytail: a saved rectangle outlives its window; it is only read while the window sits exactly full, so a
   fresh window never reaches a stale one. */
static int zoom_was[2 + APP_SLOTS][4];
void desktop_wall_changed(void);
static int win_zoom(int t) {   /* 1 when it filled the space, 2 when it put the window back */
    int s = (int)window_scale(), top = sg(MENUBAR_H) / s + 8, sw = (int)fb_w / s, h = gui_dock_band_top() - 22 - top;
    if (t == WT_APP && (unsigned long)(sw - 16) * (unsigned)(h - 40) * 4 > UWIN_MAX) h = (int)(UWIN_MAX / 4 / (unsigned)(sw - 16)) + 40;   /* the app's buffer must fit its mapped window, as a corner drag */
    int *was = zoom_was[t == WT_APP ? 2 + (int)ap->slot : t];
    int back = *win_rc(t, 0) == 0 && *win_rc(t, 1) == top && *win_rc(t, 2) == sw && *win_rc(t, 3) == h && was[2];
    if (back) win_set(t, was[0], was[1], was[2], was[3]);
    else { for (int i = 0; i < 4; i++) was[i] = *win_rc(t, i); win_set(t, 0, top, sw, h); }
    con_quiet = 1; uart_puts("window fill "); uart_dec((unsigned)*win_rc(t, 0)); uart_putc(','); uart_dec((unsigned)*win_rc(t, 1)); uart_putc(' ');
    uart_dec((unsigned)*win_rc(t, 2)); uart_putc('x'); uart_dec((unsigned)*win_rc(t, 3)); uart_putc('\n');
    return back ? 2 : 1;
}
/* 30.22.0, the whole screen (Joshua, of Vancouver Vice: "it's still a window so not true full screen obviously"). The app's
   window is made as much bigger than the screen as its frame is thick, so its content is the screen and the frame falls off
   the edges: every painter goes on as it was. The menu bar is not drawn and the dock is left out of its strip (crash.c)
   until it is over: Ctrl+Cmd+F again, a click on the very top row, or another window coming to the front. A game's green dot
   does this; the other windows' still fills the space between the bar and the dock. */
int desk_full;   /* the app's slot and one, 0 for none */
static int full_was[4];
static unsigned long full_ptr;   /* when the pointer last moved: its arrow goes after 3 s */
static void full_size(struct app *a, int x, int y, int w, int h) {
    struct app *k = ap; ap = a;
    app_lx = x; app_ly = y; app_lw = w; app_lh = h; app_cw = (unsigned)(w - 16); app_ch = (unsigned)(h - 40);
    if (a->cur && a->wbytes) app_note_resize();
    ap = k;
}
static void full_say(const char *t) { con_quiet = 1; uart_puts("full screen "); uart_puts(t); uart_putc('\n'); }
static void full_leave(void) {
    struct app *a = &apps[desk_full - 1];
    desk_full = 0;
    full_size(a, full_was[0], full_was[1], full_was[2], full_was[3]);
    desktop_wall_changed();
    full_say("off");
}
int full_toggle(void) {
    if (desk_full) { full_leave(); return 1; }
    int s = (int)window_scale(), W = (int)fb_w / s, H = (int)fb_h / s;
    if (!fb || spot_live || win_target() != WT_APP || ap->min || !dock_can_under(0) || (unsigned long)W * (unsigned)H * (app_hi ? 16 : 4) > UWIN_MAX) return 0;
    for (int i = 0; i < 4; i++) full_was[i] = *win_rc(WT_APP, i);
    if (!dock_under) dock_enter();
    desk_full = (int)ap->slot + 1; full_ptr = cnt_now();
    full_size(ap, -8, -32, W + 16, H + 40);
    app_paint(); full_hint(); full_say("on");
    return 1;
}
static void full_moved(void) { full_ptr = cnt_now(); }
static void full_tick(void) {
    struct app *a = &apps[desk_full - 1];
    if (!a->wbytes || a->min || !app_front || app_top != (int)a->slot || main_other()) { full_leave(); return; }
    if (cur_on && !spot_live && cnt_now() - full_ptr > 3 * cnt_hz()) { cur_hide(); cur_wanted = 0; }
}
static int full_game(const char *n) {   /* the apps whose green dot means this */
    static const char *const g[] = { "vice", "depths", "bricks", "paddle", "snake", "burrow", "movies", "voxel", "hohohorde", "lantern", "gastown", "ringtails" };
    for (unsigned i = 0; i < sizeof g / sizeof *g; i++) { unsigned k = 0; while (n[k] && n[k] == g[i][k]) k++; if (!n[k] && !g[i][k]) return 1; }
    return 0;
}
int app_fill_front(void) {   /* 30.37.0: Samantha's [[fill]], as the green dot does it: 1 filled, 2 put back, 0 when no app window is in front */
    if (desk_full) { full_leave(); return 2; }
    if (!app_front || app_top < 0 || !apps[app_top].wbytes) return 0;
    ap = &apps[app_top];
    if (win_target() != WT_APP) return 0;   /* Spotlight, or a window of the desktop's own, is over it */
    if (full_game(app_cur->name) && full_toggle()) return 1;
    return win_zoom(WT_APP);
}
void drag_end(void) {
    if (!drag_on && !rs_on) return;
    int t = drag_t, was_sizing = rs_on, q = grab_quiet;
    drag_on = rs_on = 0; grab_quiet = 0;
    if (q && *win_rc(t, 0) == grab_was[0] && *win_rc(t, 1) == grab_was[1] && *win_rc(t, 2) == grab_was[2] && *win_rc(t, 3) == grab_was[3]) return;   /* 20.1.0: a raise that only raised */
    con_quiet = 1; uart_puts("window at "); uart_dec((unsigned)*win_rc(t, 0)); uart_putc(','); uart_dec((unsigned)*win_rc(t, 1)); uart_putc('\n');
    if (was_sizing) {
        con_quiet = 1; uart_puts("window size "); uart_dec((unsigned)*win_rc(t, 2)); uart_putc('x'); uart_dec((unsigned)*win_rc(t, 3)); uart_putc('\n');
        if (t == WT_APP && app_wbytes && (app_cw != app_bw || app_ch != app_bh)) app_note_resize();   /* an event the full ring dropped is asked again */
    }
}
#ifdef PTR_BURST_TEST
unsigned ptr_draws;
#endif
extern int lp_mode, mc_mode;   /* below and keys.c */
void pointer_moved(void) {   /* one report done: the arrow to its new place, the dock's label to the slot under it */
    if (!fb) return;
#ifdef PTR_BURST_TEST
    ptr_draws++;
#endif
    if (update_busy) { cur_wanted = 1; cur_hide(); cur_show(); return; }   /* 26.18.0: the arrow alone; a hover's drawing may keep memory the download rolls back */
    int s = (int)window_scale(), slot = desk_full ? -1 : gui_dock_hit_test((int)mouse_x / s, (int)mouse_y / s);
    full_moved();
    fb_hold();   /* 4.3.0: a moved window and the arrow on top of it go to the screen as one copy, at the end */
    if (drag_on || rs_on) {
        if (win_target() != drag_t) drag_on = rs_on = 0;
        else if (drag_on) win_move_to((int)mouse_x / s - drag_dx, (int)mouse_y / s - drag_dy);
        else win_resize_to((int)mouse_x / s, (int)mouse_y / s);
    }
    if (spot_live && spot_tree) tree_hover((int)mouse_x / s, (int)mouse_y / s);
    if (brick_live) brick_mouse((int)mouse_x / s, (int)mouse_y / s);
    if (app_drag && app_front && app_wbytes && app_qt - app_qh < APP_EVQ / 2 && in_box((int)mouse_x / s, (int)mouse_y / s, app_lx + 8, app_ly + 32, (int)app_cw, (int)app_ch))
        app_push(5, (int)mouse_x / s - (app_lx + 8), (int)mouse_y / s - (app_ly + 32));   /* 15.12.0: JT_EV_DRAG */
    { void browser_mouse(int lx, int ly); browser_mouse((int)mouse_x / s, (int)mouse_y / s); }   /* 26.23.0 */
    cur_wanted = 1;
    cur_hide();
    if (!desk_full && dock_mag_zone((int)mouse_x / s, (int)mouse_y / s)) { hover_slot = slot; dock_magnify((int)mouse_x / s, slot); }   /* 6.3.0 */
    else {
        if (dock_mag_on()) { dock_unmagnify(); hover_slot = -1; }
        if (slot != hover_slot && !(spot_live && (lp_mode || mc_mode))) { hover_slot = slot; dock_hover(slot); }   /* those two cards overlap the label's rows: no label while one is up */
    }
    cur_show();
    fb_release();
}
int in_box(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && x < bx + bw && y >= by && y < by + bh; }
static int on_min_dot(int x, int y, int wx, int wy) { int dx = x - (wx + 46), dy = y - (wy + 16); return dx * dx + dy * dy <= 8 * 8; }   /* 6.5.0: the yellow dot */
static int on_zoom_dot(int x, int y, int wx, int wy) { int dx = x - (wx + 68), dy = y - (wy + 16); return dx * dx + dy * dy <= 8 * 8; }
static int on_close_dot(int x, int y, int wx, int wy) { int dx = x - (wx + 24), dy = y - (wy + 16); return dx * dx + dy * dy <= 8 * 8; }   /* gui_draw_window_frame's red dot, radius 7 */
void dock_activate(int slot);
void sam_open(void);   /* ask.c: her chat view, from the dock */
const char *const game_names[48] = {"Mines", "Toroid", "Hamurabi", "Keyrate", "Solitaire", "Paddle", "Bricks", "Depths", "Snake", "Chess", "Movies", "Photos", "Coda", "Vice", "Activity", "Voxel", "Hohohorde", "Epiphany", "Scrounger", "Patois", "Kernel", "Melete", "Fieldbook", "Airwell", "Portfolio", "Contacts", "Eponym", "Pan", "Plain", "Elah", "Bugle", "Cartons", "Costanza", "Sighting", "Talli", "Comfrey", "Doorstock", "Flamingo", "Atlin", "Temida", "Trippy", "Lantern", "Gastown", "Ringtails", "Davey", "Echo", "Mailbag", "Sheets"};   /* 6.1.0: Movies, then 12.0 Photos, not games; 20.1.0 Activity, the task manager */
int lp_mode;                       /* 4.1.2: spot_live holds the Launchpad's card, not Spotlight's bar */
void lp_open(void);
void lp_note(int slot);
void lp_click(int lx, int ly);
void mc_click(int lx, int ly);   /* keys.c */
static int win_take(int wt, int grab, int lx, int ly) {   /* the press took hold of window wt's title band or edges (grab): the drag or resize begins */
    if (wt < 0 || !grab) return 0;
    drag_t = wt;
    if (grab == GRAB_TITLE) { drag_on = 1; drag_dx = lx - *win_rc(wt, 0); drag_dy = ly - *win_rc(wt, 1); return 1; }
    rs_on = grab; rs_dx = lx - (*win_rc(wt, 0) + *win_rc(wt, 2)); rs_dy = ly - (*win_rc(wt, 1) + *win_rc(wt, 3)); rs_dt = ly - *win_rc(wt, 1);
    if (grab & RS_L) rs_dx = lx - *win_rc(wt, 0);
    return 1;
}
/* 20.1.0: a press on a window behind raises it, and when it lands on that window's title band or an edge it takes hold of it
   at once, as on a Mac: one press to bring it forward and drag it (it was a press to raise, then a second press to drag). */
static void raise_take(int lx, int ly) {
    int wt = win_target();
    if (wt < 0) return;
    for (int i = 0; i < 4; i++) grab_was[i] = *win_rc(wt, i);
    if (win_take(wt, win_grab(wt, lx, ly), lx, ly)) grab_quiet = 1;
}
void pointer_click(void) {   /* the left button went down */
    if (!fb) return;
    int s = (int)window_scale(), lx = (int)mouse_x / s, ly = (int)mouse_y / s, slot = desk_full ? -1 : gui_dock_hit_test(lx, ly);
    if (desk_full && !spot_live) {   /* 30.22.0: every click is the app's, but for the top row's */
        if (mouse_y < 2) { full_leave(); return; }
        app_drag = 1; app_push(2, lx - (app_lx + 8), ly - (app_ly + 32)); return;
    }
    if (spot_live && spot_tree) { tree_click(lx, ly); return; }   /* the tree menu is up: a click is a row, or it dismisses the card */
    if (tree_bar_hit()) { spot_close(); tree_open(); return; }
    if (spot_live && lp_mode) { lp_click(lx, ly); return; }
    if (spot_live && mc_mode) { mc_click(lx, ly); return; }   /* 11.2.0: Mission Control takes the click */   /* the Launchpad takes the click: a cell opens, anywhere else closes it */
    if (spot_live && slot < 0) return;   /* the bar is over the windows: a raise under it would leave its saved pixels stale */
    if (slot < 0 && menubar_click((int)mouse_x, (int)mouse_y)) return;   /* a status icon in the menu bar: Settings at its section */
    int on_win = in_box(lx, ly, win_lx, win_ly, win_lw, win_lh), on_calc = calc_live && in_box(lx, ly, calc_lx, calc_ly, calc_lw, calc_lh);
    if (slot < 0 && (app_front || (calc_front && !on_calc))) {   /* a press on an app window that is not the front one raises it first */
        for (unsigned z = 0; z < app_zn; z++) {
            struct app *w = &apps[app_z[z]];
            if (w->wbytes && in_box(lx, ly, w->lx, w->ly, w->lw, w->lh)) { if ((int)w->slot != app_top) { ap = w; app_raise(); raise_take(lx, ly); return; } break; }
        }
    }
    int on_app = app_wbytes && !ap->min && in_box(lx, ly, app_lx, app_ly, app_lw, app_lh);
    int wt = slot < 0 ? win_target() : -1, grab = wt >= 0 ? win_grab(wt, lx, ly) : 0;   /* the front window's title band or an edge takes hold of it */
    if (wt >= 0 && on_zoom_dot(lx, ly, *win_rc(wt, 0), *win_rc(wt, 1))) { if (wt != WT_APP || !full_game(app_cur->name) || !full_toggle()) win_zoom(wt); return; }
    if (win_take(wt, grab, lx, ly)) return;
    if (brick_live && slot < 0) {
        if (spot_live) return;
        if (on_close_dot(lx, ly, win_lx, win_ly)) brick_close();
        else if (on_win && ly >= win_ly + 32) brick_key(57, 1);
    } else if (clock_live && slot < 0) {
        if (on_close_dot(lx, ly, win_lx, win_ly)) clock_close();
    } else if (settings_live && slot < 0) {
        if (on_close_dot(lx, ly, win_lx, win_ly)) settings_close();
        else if (on_win) settings_click(lx, ly);
    } else if (browser_live && slot < 0) {
        if (spot_live) return;
        if (on_close_dot(lx, ly, win_lx, win_ly)) browser_close();
        else if (on_win) browser_click(lx, ly);
    } else if (slot >= 0) {
        dock_activate(dock_tiles[slot]);   /* it unmagnifies first, so what opens saves the plain dock; 15.11.0: the tile's slot */
        if (dock_mag_zone(lx, ly)) dock_magnify_now(lx, slot);   /* the pointer is still on the tile: magnified again at once, as on a Mac */
    }
    else if (on_app && app_front) {   /* the front window takes the click: an app's red dot ends it, its content gets the click */
        if (on_close_dot(lx, ly, app_lx, app_ly)) {   /* i386's close: a click above the content (b < 0), which calendar.c answers by exiting */
            app_push(2, lx - (app_lx + 8), ly - (app_ly + 32));
            if (!app_close_at) app_close_at = cnt_now() + cnt_hz() / 4;   /* and an app that ignores it is ended in a quarter second */
        }
        else if (on_min_dot(lx, ly, app_lx, app_ly)) app_minimize();   /* 6.5.0: into the dock with the genie */
        else if (in_box(lx, ly, app_lx + 8, app_ly + 32, (int)app_cw, (int)app_ch)) { app_drag = 1; app_push(2, lx - (app_lx + 8), ly - (app_ly + 32)); }
    } else if (on_calc && calc_front) {
        if (on_close_dot(lx, ly, calc_lx, calc_ly)) { calc_close(); return; }
        int cols, n = calc_keys(&cols);
        for (int i = 0; i < n; i++) {
            int x, y, w, h; calc_cell(i, &x, &y, &w, &h);
            if (in_box(lx, ly, x, y, w, h)) { calc_did(calc_press(calc_key(i))); return; }
        }
    } else if (on_win && con_live && !calc_front && !app_front) { if (on_close_dot(lx, ly, win_lx, win_ly)) console_close(); }
    else if (on_calc) { calc_raise(); raise_take(lx, ly); }   /* ...one behind it comes to the front with the keys (20.1.0: and its title band or an edge is held) */
    else if (on_app) { app_raise(); raise_take(lx, ly); }
    else if (on_win && con_live) { pane_open(cp); raise_take(lx, ly); }
}
const char *dock_app_name(int slot) {   /* the EL0 app a slot starts, by its user_apps name; 0 for the kernel-drawn ones */
    return slot == SPOT_MUSIC ? "Music" : slot == SPOT_BOOKS ? "Books" : slot == SPOT_FINDER || slot == 1 ? "Finder" : slot >= SPOT_GAME0 ? game_names[slot - SPOT_GAME0] : slot >= GUI_ICON_COUNT ? spot_name(slot) : dock_names[slot];
}
int limits_app_ok(const char *app);   /* limits.c (12.0) */
int limits_cleared;   /* 12.0: set while an app the limits already allowed is starting, so app_go and pane_open do not ask again */
static void dock_activate_go(int slot);
void dock_activate(int slot) {   /* 12.0: parental controls first (slot 0, the Launchpad, is never limited), then the tile */
    if (slot && !limits_app_ok(spot_name(slot))) return;
    limits_cleared++; dock_activate_go(slot); limits_cleared--;
}
static void dock_activate_go(int slot) {   /* a dock tile, from a click, a dock key, Spotlight or the Launchpad; slot 0, Apps, is the Launchpad (it was the Calculator until 4.1.2: the first desktop slice had no Launchpad, so the Apps tile opened the one app there was) */
    dock_unmagnify();   /* 6.3.0: whatever opens saves the plain dock under it, never the grown one */
    dock_settle();   /* nor the label: the Launchpad's card reaches into the label's rows, saved it and put half of it back on close */
    if (slot == 0) { lp_open(); return; }
    lp_note(slot);
    if (slot == SPOT_CALC) { calc_open(); return; }
    if (slot == GUI_ICON_COUNT) { clock_open(); return; }
    if (slot == GUI_ICON_COUNT + 1) { brick_open(); return; }
    if (slot == SPOT_SETTINGS) { settings_open(0); return; }
    if (slot == SPOT_BROWSER) { browser_open(); return; }
    if (slot == 2 && mail_signed_in()) { browser_go("mail:"); return; }   /* 6.32.0: Mail, signed in, is the real inbox in Blackcomb; before that the card's MAIL.TXT app */
    settings_close();
    brick_close();
    clock_close();
    browser_close();
    if (slot == 3) ics_autosync();   /* 6.43.0: Calendar syncs CalDAV first (ics.c) */
    if (slot >= SPOT_CARD0 ? app_dock_card(spot_name(slot)) : app_dock(dock_app_name(slot))) return;
    if (slot >= SPOT_CARD0) { con_quiet = 1; uart_puts("spotlight: "); uart_puts(spot_name(slot)); uart_puts(" would not load\n"); return; }   /* 6.53.0: gone from the card, or a bad image */   /* slot 1 is the Burrow tile: the file window, called Finder on the Pi */   /* Calendar, Notes, Music and Books: user/NAME.c at EL0, in its own window */
    if (slot == 7) { pane_open(&term_p); sam_open(); con_quiet = 1; uart_puts("dock Samantha: sam ready\n"); return; }   /* 30.28.0: her face at once. From 3.9.8 it typed `sam ` and waited for Enter, and nobody knew to press it (Joshua: "I haven't seen her face on the pi yet") */
    if (slot == 6) { pane_open(&term_p); return; }   /* dock_names[6], Terminal: the command line, in front of an open Calculator */
    console_open();
    uart_puts("dock "); uart_puts(dock_names[slot]); uart_puts(": not on ARM yet\n");
}


/* 6.6.0: the traffic lights as on a Mac. The window in front shows its three dots plain and the close X and minimize bar
   only while the pointer is over them; every window behind it shows three grey dots. The frames are drawn in the right
   state (tl_state), and this tick, on every pass of the main loop, redraws only the dots when the front window or the
   hover changes. Where a window stacked higher overlaps a back window's dots, its pixels are put back after the redraw:
   the front one is on top, the apps follow their z order, and the Console and the Calculator are below the apps (an app
   and the Calculator are never open together). */
static int tl_hover, tl_sig = -1;
static int tl_front(void) { return calc_front ? 1 : app_front && app_top >= 0 ? 2 + app_top : 0; }   /* nothing else in front: the Console (it paints its frame before con_live is set) */
static int tl_rect(int id, int *r) {   /* the window's frame, logical; 0 when it is not on the screen */
    if (id == 0) { r[0] = win_lx; r[1] = win_ly; r[2] = win_lw; r[3] = win_lh; return con_live; }
    if (id == 1) { r[0] = calc_lx; r[1] = calc_ly; r[2] = calc_lw; r[3] = calc_lh; return calc_live; }
    struct app *a = &apps[id - 2];
    r[0] = a->lx; r[1] = a->ly; r[2] = a->lw; r[3] = a->lh;
    return a->cur && a->wbytes && !a->min;
}
static int tl_rank(int id, int f) {   /* 0 on top */
    if (id == f) return 0;
    if (id >= 2) { for (unsigned z = 0; z < app_zn; z++) if (app_z[z] == id - 2) return 1 + (int)z; return 90; }
    return id == 0 ? 50 : 60;
}
int tl_state(int id) { return id != tl_front() ? GUI_TL_BACK : tl_hover ? GUI_TL_GLYPHS : GUI_TL_PLAIN; }
static unsigned tl_under[64 * 4 * 21 * 4];   /* one dot band at up to scale 4, what was there before the redraw */
void traffic_tick(void) {
    if (!fb || login_live || spot_live || brick_live || clock_live || settings_live || browser_live) { tl_sig = -1; return; }
    int s = (int)window_scale(), lx = (int)mouse_x / s, ly = (int)mouse_y / s, f = tl_front(), r[4], o[4];
    if (s > 4) return;
    tl_hover = f >= 0 && tl_rect(f, r) && in_box(lx, ly, r[0] + 14, r[1] + 6, 64, 21);
    int vis = 0;
    for (int id = 0; id < 2 + APP_SLOTS; id++) if (tl_rect(id, r)) vis |= 1 << id;
    int sig = (f + 1) * 2 + tl_hover + (vis << 8);
    if (sig == tl_sig) return;
    tl_sig = sig;
    cur_hide();
    for (int id = 0; id < 2 + APP_SLOTS; id++) {
        if (!(vis & (1 << id))) continue;
        tl_rect(id, r);
        int bx = (r[0] + 14) * s, by = (r[1] + 6) * s, bw = 64 * s, bh = 21 * s, rk = tl_rank(id, f);
        if (bx < 0 || by < 0 || bx + bw > (int)fb_w || by + bh > (int)fb_h) continue;
        for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) tl_under[y * bw + x] = fb[(unsigned)(by + y) * fb_pitch + (unsigned)(bx + x)];
        gui_draw_traffic(r[0], r[1], tl_state(id));
        for (int k = 0; k < 2 + APP_SLOTS; k++) {   /* a window stacked higher keeps its own pixels */
            if (k == id || !(vis & (1 << k)) || tl_rank(k, f) >= rk || !tl_rect(k, o)) continue;
            for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++)
                if (in_box((bx + x) / s, (by + y) / s, o[0], o[1], o[2], o[3])) fb[(unsigned)(by + y) * fb_pitch + (unsigned)(bx + x)] = tl_under[y * bw + x];
        }
        fb_flush(bx, by, bw, bh);
    }
    con_quiet = 1; uart_puts("traffic front "); uart_dec((unsigned)(f + 1)); uart_puts(tl_hover ? " hover\n" : "\n");
    cur_show();
}
