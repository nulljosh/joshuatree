/* appwin.c: cut out of main.c (the god-file split). An EL0 app's window: its frame and title, its buffer blitted in, and its events queued. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "../../lib/ease.h"
/* ---- M3c part 2: an EL0 app's window. The Calculator's frame and title (the app's name), placed like it over the right of
   the Console, but as tall as fits between the menu bar and the dock: calendar.c's month grid needs about 320 rows. The app
   draws into its own buffer, app_cw by app_ch pixels at UP_WIN in its address space, and JT_SYS_WINDOW_POLL with
   JT_POLL_PRESENT copies it into the window's content (8, 32 inside the frame, as on i386), each pixel s by s. The window in
   front takes the keys and clicks, which the desktop queues as JT_EV_KEY and JT_EV_CLICK (content coordinates); the red dot
   is i386's close, a click above the content that the app answers by exiting, and an app that ignores it is ended a quarter
   second later. Closing puts back the wallpaper saved at boot and redraws the Console or
   the Terminal whole. Opening one closes the Calculator, and opening the Calculator ends the app. ---- */
void spot_close(void);
static unsigned mix31(unsigned a, unsigned b) {   /* three parts a, one part b, in each colour lane */
    return ((((a & 0xFF00FFu) * 3 + (b & 0xFF00FFu)) >> 2) & 0xFF00FFu) | ((((a & 0x00FF00u) * 3 + (b & 0x00FF00u)) >> 2) & 0x00FF00u);
}
/* 13.9.3, Joshua's board test (Paddle froze and ignored the arrows; the whole Pi stalled): a present flushed the whole window,
   about 5 MB to the scanout with a cache clean per line, 100 times a second for a game, which starved the USB keyboard. The blit
   now writes only pixels that differ from what fb already holds (cached RAM, cheap to read) and keeps their bounding box, so a
   present flushes what changed: a few hundred pixels for a game, nothing for an unchanged frame. */
static int blit_x0, blit_y0, blit_x1, blit_y1;
static void blit_grow(int xa, int xb, int y) {   /* screen columns xa..xb-1 of row y changed */
    if (xa < blit_x0) blit_x0 = xa;
    if (xb > blit_x1) blit_x1 = xb;
    if (y < blit_y0) blit_y0 = y;
    if (y + 1 > blit_y1) blit_y1 = y + 1;
}
void paint_clip_get(int *r);   /* crash.c, 21 */
static int clip_lo(int c, int o, int s) { int v = (c - o) / s; return v < 0 ? 0 : v; }   /* the first buffer cell at or past clip edge c */
static int clip_hi(int c, int o, int s, int n) { if (c >= (1 << 29)) return n; int v = (c - o + s - 1) / s; return v < 0 ? 0 : v > n ? n : v; }   /* one past the last */
static void app_blit(void) {
    int s = (int)window_scale(), x0 = (app_lx + 8) * s, y0 = (app_ly + 32) * s, cl[4];
    blit_x0 = blit_y0 = 1 << 30; blit_x1 = blit_y1 = 0;
    const unsigned *src = (const unsigned *)(UB + UP_WIN);
    unsigned bw = app_bw, cw_ = app_bw < app_cw ? app_bw : app_cw, ch_ = app_bh < app_ch ? app_bh : app_ch;   /* while a resize is in flight the buffer is the old size: its pixels go where they fit */
    paint_clip_get(cl);   /* 21: a drag's compose wants only the rows and columns it uncovered */
    if (app_hi) {   /* 3.9.0: the app drew at device size (hires.h and JT_SYS_TEXT2): one buffer pixel per screen pixel, nothing to smooth */
        unsigned hw = bw * 2;
        unsigned ya = (unsigned)clip_lo(cl[1], y0, 1), yb = (unsigned)clip_hi(cl[3], y0, 1, (int)ch_ * 2), xa = (unsigned)clip_lo(cl[0], x0, 1), xb = (unsigned)clip_hi(cl[2], x0, 1, (int)cw_ * 2);
        int sw = fb_swap;
        for (unsigned y = ya; y < yb; y++) {
            const unsigned *r = src + y * hw; unsigned *d = fb + (unsigned)(y0 + (int)y) * fb_pitch + (unsigned)x0;
            int lo = -1, hi = -1;
            unsigned x = xa;
            if (!(((unsigned long)(r + x) ^ (unsigned long)(d + x)) & 7)) {   /* 21: two pixels a compare, the colour swap inline (a key's echo spent 25 ms here per frame) */
                if ((unsigned long)(d + x) & 7 && x < xb) { unsigned v = fb_color(r[x] & 0x00FFFFFFu); if (d[x] != v) { d[x] = v; lo = hi = (int)x; } x++; }
                for (; x + 2 <= xb; x += 2) {
                    unsigned long v = *(const unsigned long *)(r + x) & 0x00FFFFFF00FFFFFFUL;
                    if (sw) v = (v & 0x0000FF000000FF00UL) | (v >> 16 & 0x000000FF000000FFUL) | (v & 0x000000FF000000FFUL) << 16;
                    if (*(unsigned long *)(d + x) != v) { *(unsigned long *)(d + x) = v; if (lo < 0) lo = (int)x; hi = (int)x + 1; }
                }
            }
            for (; x < xb; x++) { unsigned v = fb_color(r[x] & 0x00FFFFFFu); if (d[x] != v) { d[x] = v; if (lo < 0) lo = (int)x; hi = (int)x; } }
            if (lo >= 0) blit_grow(x0 + lo, x0 + hi + 1, y0 + (int)y);
        }
        return;
    }
    if (s == 2) {   /* an app that did not ask: the apps draw on a 1x grid: spread each pixel over its 2x2 by bilinear weights (3/4 itself, 1/4 the near neighbour), so a stem is a soft ramp, not a 2x2 block */
        int cw = (int)cw_, ch = (int)ch_, ya = clip_lo(cl[1], y0, 2), yb = clip_hi(cl[3], y0, 2, ch), xa = clip_lo(cl[0], x0, 2), xb = clip_hi(cl[2], x0, 2, cw);
        for (int y = ya; y < yb; y++) for (int j = 0; j < 2; j++) {
            const unsigned *r0 = src + (unsigned)y * bw, *r1 = src + (unsigned)(j ? (y + 1 < ch ? y + 1 : y) : (y ? y - 1 : y)) * bw;
            unsigned *d = fb + (unsigned)(y0 + y * 2 + j) * fb_pitch + (unsigned)x0;
            int lo = -1, hi = -1;
            for (int x = xa; x < xb; x++) for (int i = 0; i < 2; i++) {
                int xn = i ? (x + 1 < cw ? x + 1 : x) : (x ? x - 1 : x);
                unsigned a = mix31(r0[x] & 0x00FFFFFFu, r0[xn] & 0x00FFFFFFu), b = mix31(r1[x] & 0x00FFFFFFu, r1[xn] & 0x00FFFFFFu);
                unsigned v = fb_color(mix31(a, b));
                if (d[x * 2 + i] != v) { d[x * 2 + i] = v; if (lo < 0) lo = x * 2 + i; hi = x * 2 + i; }
            }
            if (lo >= 0) blit_grow(x0 + lo, x0 + hi + 1, y0 + y * 2 + j);
        }
        return;
    }
    unsigned ya = (unsigned)clip_lo(cl[1], y0, s), yb = (unsigned)clip_hi(cl[3], y0, s, (int)ch_), xa = (unsigned)clip_lo(cl[0], x0, s), xb = (unsigned)clip_hi(cl[2], x0, s, (int)cw_);
    for (unsigned y = ya; y < yb; y++) for (unsigned x = xa; x < xb; x++) {
        unsigned c = fb_color(src[y * bw + x] & 0x00FFFFFFu), *d = fb + (unsigned)(y0 + (int)y * s) * fb_pitch + (unsigned)(x0 + (int)x * s);
        if (*d == c && d[(unsigned)(s - 1) * fb_pitch + (unsigned)(s - 1)] == c) continue;   /* the block's corners hold it already */
        for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) d[(unsigned)j * fb_pitch + (unsigned)i] = c;
        blit_grow(x0 + (int)x * s, x0 + (int)x * s + s, y0 + (int)y * s); blit_grow(x0 + (int)x * s, x0 + (int)x * s + s, y0 + (int)y * s + s - 1);
    }
}
static void app_title(const struct user_app *c, char t[16]) {   /* the name on its window, which is the one a person knows */
    unsigned n = 0;
    for (const char *p = c ? c->name : "app"; *p && n < 15; p++, n++) t[n] = n ? *p : (char)(*p & ~32);   /* "calendar" is titled Calendar */
    t[n] = 0;
    if (n == 6 && t[0] == 'F' && t[1] == 'i' && t[2] == 'n' && t[3] == 'd') { t[2] = 'l'; t[3] = 'e'; t[4] = 's'; t[5] = 0; }   /* 26.28.0: finder is Files, as its dock tile says */
    if (n == 4 && t[0] == 'V' && t[1] == 'i' && t[2] == 'c' && t[3] == 'e') for (n = 0; n < 15 && (t[n] = "Vancouver Vice"[n]); n++) {}   /* 30.22.1: the game's whole name, as in Spotlight */
    if (n == 9 && t[0] == 'H' && t[1] == 'o' && t[2] == 'h') for (n = 0; n < 15 && (t[n] = "Ho Ho Horde"[n]); n++) {}   /* 30.40.0 */
    if (n == 7 && t[0] == 'L' && t[2] == 'n') for (n = 0; n < 15 && (t[n] = "Lantern Jack"[n]); n++) {}   /* 30.58.0 */
    if (n == 8 && t[0] == 'H' && t[7] == 'i') t[6] = 'p';   /* hamurabi is shown as Hamurapi (the store name Hamurabi was taken) */
}
void app_paint(void) {   /* the frame, then the last frame the app presented */
    if (ap->min) return;   /* 6.5.0: a minimized window draws nothing until the dock brings it back */
    char t[16]; app_title(app_cur, t);
    int s = (int)window_scale();
    fb_hold();   /* the frame, the content and the arrow reach the screen as one copy */
    cur_hide();
    gui_draw_window_frame_st(app_lx, app_ly, app_lw, app_lh, t, tl_state(2 + (int)ap->slot));
    if (app_shown) app_blit();
    fb_flush(app_lx * s, app_ly * s, app_lw * s, app_lh * s);
    cur_show();
    fb_release();
}
static void app_repaint_all(void) {   /* every app window, back to front: what a moved, raised or closed window uncovered comes back whole */
    struct app *keep = ap;
    for (int z = (int)app_zn - 1; z >= 0; z--) { ap = &apps[app_z[z]]; app_paint(); }
    ap = keep;
}
static void app_unminimize(void);
void app_paint_behind(void) {   /* 19.14.0: every app window, back to front, whatever is in front: Settings and the wallpaper use it */
    if (app_zn) { struct app *keep = ap; ap = &apps[app_z[0]]; app_repaint_all(); ap = keep; }
}
/* 11.1.0, Spaces: four desktops, Ctrl+Left and Ctrl+Right step between them, as on a Mac. An app's window stays on the
   desktop it was on: a switch parks every app window here (min 2: alive, off screen, out of the z order, so painting, clicks
   and Cmd+Tab pass it by, as they pass a minimized one) and brings back the ones parked there, in their old order.
   ponytail: only app windows have a desktop. The Console and the Terminal show on every one, and Spotlight, Settings,
   Blackcomb, Brick, the clock and the Calculator close on a switch, as Cmd+Tab closes most of them; give them a desktop
   when that is missed. */
#define SPACES 4
static int space_cur;
static unsigned char park_z[APP_SLOTS];
void desk_redraw(void) {   /* the whole desktop again: the wallpaper, the bar and the dock, the Console or Terminal, this desktop's app windows */
    wall_repaint();
    if (con_live) { con_live = 0; pane_open(cp); }
    app_front = app_zn > 0;
    if (app_front) { ap = &apps[app_z[0]]; app_repaint_all(); }
}
int space_now(void) { return space_cur; }
/* 11.2.0, Mission Control's thumbnail: the slot's window drawn alone over the card's cream in the back buffer, then sampled to
   tw by th physical pixels. The caller holds the buffer and draws the whole desktop again after (desk_redraw). */
void app_thumb(unsigned slot, unsigned *dst, int tw, int th) {
    struct app *keep = ap; ap = &apps[slot];
    int s = (int)window_scale(), X = app_lx * s, Y = app_ly * s, W = app_lw * s, H = app_lh * s;
    window_rect(app_lx, app_ly, app_lw, app_lh, 0x00faf8f4);   /* the card's cream behind it, so its round corners sit on the card */
    app_paint();
    for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
        int sx = X + x * W / tw, sy = Y + y * H / th;
        dst[y * tw + x] = sx >= 0 && sy >= 0 && sx < (int)fb_w && sy < (int)fb_h ? fb[(unsigned)sy * fb_pitch + (unsigned)sx] : 0x00faf8f4;
    }
    ap = keep;
}
void space_switch(int k) {
    if (k < 0 || k >= SPACES || k == space_cur || !fb) return;
    spot_close(); settings_close(); brick_close(); clock_close(); browser_close(); calc_close();
    for (unsigned z = 0; z < app_zn; z++) { struct app *a = &apps[app_z[z]]; a->min = 2; a->space = space_cur; park_z[a->slot] = (unsigned char)z; }
    app_zn = 0; app_top = -1; app_front = 0;
    space_cur = k;
    for (int z = APP_SLOTS - 1; z >= 0; z--) for (unsigned i = 0; i < APP_SLOTS; i++)
        if (apps[i].cur && apps[i].min == 2 && apps[i].space == k && park_z[i] == z) { apps[i].min = 0; app_z_front(i); }
    desk_redraw();
    char t[] = "Desktop 1"; t[8] = (char)('1' + k);
    menubar_notify(t);
    con_quiet = 1; uart_puts("space "); uart_putc((char)('1' + k)); uart_putc('\n');
}
int space_step(int d) { space_switch(space_cur + d); return 1; }
void app_raise(void) {   /* this app's window in front of the Console, the Terminal and the other apps, with the keys */
    if (!app_wbytes) return;
    if (main_other()) { struct app *me = ap; settings_close(); brick_close(); clock_close(); browser_close(); ap = me; }   /* 19.14.0: its dock tile or Cmd+Tab: Settings and its like go, as Spotlight does */
    calc_front = 0;   /* 40.6.0: the Calculator stays, behind */
    if (ap->min == 2) { struct app *me = ap; space_switch(me->space); ap = me; if (app_top == (int)me->slot) return; }   /* parked on another desktop: go there, as a Mac does (drawn once: a second frame over the first darkens its edge) */
    if (ap->min) { app_unminimize(); return; }
    int was = app_front && app_top == (int)ap->slot;
    app_front = 1;
    app_z_front(ap->slot);
    if (was) app_paint(); else app_repaint_all();
    if (!was) { con_quiet = 1; uart_puts("focus app\n"); }
}
void app_push(unsigned kind, int a, int b) {   /* one event for the app; a full ring drops the newest, as on i386 */
    if (!app_cur || app_qt - app_qh >= APP_EVQ) return;
    app_q[app_qt % APP_EVQ].kind = kind; app_q[app_qt % APP_EVQ].a = a; app_q[app_qt % APP_EVQ].b = b;
    app_qt++; app_kick = 1;   /* it runs on this pass, not 10 ms from now */
#ifdef FB_TRACE
    if (kind == 1 && !ap->echo_t0) ap->echo_t0 = cnt_now();
#endif
}
void app_reload(const char *name) {   /* 16.2.0: a file this open app shows changed under it (Samantha kept a note): JT_EV_RELOAD, and it reads again */
    for (unsigned k = 0; k < APP_SLOTS; k++) {
        const struct user_app *c = apps[k].cur; unsigned i = 0;
        if (!c) continue;
        while (name[i] && name[i] == c->name[i]) i++;
        if (name[i] || c->name[i]) continue;
        struct app *was = ap; ap = &apps[k]; app_push(6, 0, 0); ap = was;
    }
}
int app_tell(const char *name, const char *words, unsigned n) {   /* 30.4.0: new words for an app that is open (JT_SYS_ARGS), and JT_EV_RELOAD to read them; 0 when it is not open */
    void ufile_args_now(unsigned slot, const char *s, unsigned n);   /* ufile.c */
    for (unsigned k = 0; k < APP_SLOTS; k++) {
        const struct user_app *c = apps[k].cur; unsigned i = 0;
        if (!c) continue;
        while (name[i] && name[i] == c->name[i]) i++;
        if (name[i] || c->name[i]) continue;
        ufile_args_now(k, words, n);
        struct app *was = ap; ap = &apps[k]; app_push(6, 0, 0); ap = was;
        return 1;
    }
    return 0;
}
static void st32(unsigned long a, unsigned v) { for (int i = 0; i < 4; i++) ((unsigned char *)a)[i] = (unsigned char)(v >> (8 * i)); }   /* any alignment: the pointer is the program's */
/* JT_SYS_WINDOW_OPEN: only for an app the scheduler runs (the boot self-test gets -ENODEV, as i386 answers a program run
   from the text shell). The first call maps the buffer, zeroed, EL0 read-write and never executable, and puts the window up
   in front; any call fills the LP64 struct jt_window_info: width, height, pitch, then the 64-bit pixels pointer at +16. */
long app_window_open(unsigned long info, unsigned long flags) {
    if (!app_running || !fb || !app_cw) return -19;
    if (!user_writable(info, 24)) return -14;
    if (!app_wbytes || app_cw != app_bw || app_ch != app_bh) {   /* the first open, or the answer to JT_EV_RESIZE: a buffer of the content's size now, zeroed */
        const unsigned long PAGE = 0x3UL | (1UL << 2) | (3UL << 8) | (1UL << 10), AP_EL0_RW = 1UL << 6, PXN = 1UL << 53, UXN = 1UL << 54;
        int hi = ((flags & 1) || (app_wbytes && app_hi)) && window_scale() == 2;   /* hires.h's ask: only at scale 2, where there are device pixels to give */
        unsigned long bytes = ((unsigned long)app_cw * app_ch * (hi ? 16 : 4) + 4095) & ~4095UL;
        if (bytes > UWIN_MAX) return -12;
        for (unsigned long i = 0; i < bytes / 4096; i++) l3[ap->l3off + (UP_WIN >> 12) + i] = (UB + UP_WIN + i * 4096) | PAGE | AP_EL0_RW | PXN | UXN;
        __asm__ volatile ("dsb ishst\n tlbi vmalle1\n dsb ish\n isb" ::: "memory");
        for (unsigned long i = 0; i < bytes / 8; i++) ((unsigned long *)(UB + UP_WIN))[i] = 0;
        int first = !app_wbytes;
        app_wbytes = bytes; app_shown = 0; app_bw = app_cw; app_bh = app_ch; app_hi = hi;
        if (first) { struct app *me = ap; spot_close(); browser_close(); settings_close(); brick_close(); clock_close(); ap = me; calc_front = 0; app_front = 1; app_z_front(ap->slot); app_rs_log = 0; }
        else app_rs_log = 1;
        if (app_front && first) { if (calc_live) app_repaint_all(); else app_paint(); }   /* 4.3.0: a resize's answer keeps the frame win_set drew (old pixels where they fit) until the redrawn frame is presented, so no empty frame flashes */
        con_quiet = !first; uart_puts("M3c window "); uart_puts(app_cur->name); uart_putc(' '); uart_dec(app_cw); uart_putc('x'); uart_dec(app_ch);
        if (first) { uart_puts(" at "); uart_dec((unsigned)app_lx + 8); uart_putc(','); uart_dec((unsigned)app_ly + 32); }
        else uart_puts(" resized");
        uart_putc('\n');
    }
    st32(info, app_bw); st32(info + 4, app_bh); st32(info + 8, app_bw * (app_hi ? 8 : 4));   /* width and height stay logical; the pitch (bytes) says the buffer is twice as wide */
    st32(info + 12, 0); st32(info + 16, (unsigned)(UB + UP_WIN)); st32(info + 20, (unsigned)((UB + UP_WIN) >> 32));
    return 0;
}
#include "samsee.h"     /* 33: the words of the front window, for Samantha, and the ring she draws round one */
/* JT_SYS_TEXT2 (3.9.0): one run of Tree Sans into the device-size window buffer, for an app that opened it hi-res. The
   request is user/jtsys.h's struct jt_text2 (LP64). Each byte is drawn alone at the pen, which then moves by that byte's
   own advance from the app, so the app's 1x layout carries over exactly while the glyphs are rasterised at twice the size
   by the same rasterizer the Console uses (text.c). Faces: 0 body, 1 bold, 2 display (digits), 3 mono; the sizes are the
   ones tools/gen/gen_user_text.c gave the 1x atlas, times the scale, times pct/100. Answers the pen's x, or -EINVAL when
   the window is not hi-res and -EFAULT for a request or string outside the app's memory. */
struct jt_text2 { int x, y; unsigned rgb; int face, pct, len; unsigned long s, adv; };
long app_text(unsigned long req) {
    if (!app_running || !app_wbytes || !app_hi || !text_ok) return -22;
    if (!user_in_range(req, sizeof(struct jt_text2))) return -14;
    const struct jt_text2 *t = (const struct jt_text2 *)req;
    int x = t->x, y = t->y, face = t->face, pct = t->pct, n = t->len;
    unsigned rgb = t->rgb; unsigned long sp = t->s, adv = t->adv;
    if (face < 0 || face > 3 || pct < 25 || pct > 400 || n < 1 || n > 255) return -22;
    if (!user_in_range(sp, (unsigned long)n) || !user_in_range(adv, (unsigned long)n)) return -14;
    static const unsigned char which[4] = {2, 1, 2, 0};   /* text.c's faces: 0 mono, 1 sans bold, 2 sans */
    static const int px10[4] = {140, 140, 560, 135};
    int k = (int)window_scale(), bw = (int)app_bw * k, bh = (int)app_bh * k, px = px10[face] * k * pct / 100;   /* 30.17.0: the buffer's size, not the window's: one that grew while the app was still drawing took its text past the buffer, and the kernel with it */
    unsigned *buf = (unsigned *)(UB + UP_WIN);
    for (int i = 0; i < n; i++) {
        char one[2] = { ((const char *)sp)[i], 0 };
        text_draw(which[face], one, x, y, px, rgb, buf, (unsigned)bw, bw, bh);
        x += ((const unsigned char *)adv)[i];
    }
    if (see_stage == 2 && see_slot == (int)ap->slot) see_note(t->x / k, y / k, (x - t->x) / k, (const char *)sp, n);
    return x;
}
/* 28.1.0: a theme or an accent turned in Settings reaches the apps behind it when they next draw. Their first frames after it are
   put on the screen, with Settings over them again: they used to stay in the old colours until they were in front. */
static unsigned char due_behind[APP_SLOTS];
void app_restyled(void) { for (unsigned i = 0; i < APP_SLOTS; i++) due_behind[i] = 3; }
/* JT_SYS_WINDOW_POLL, i386's semantics: with JT_POLL_PRESENT the buffer goes to the screen first (only while the window is
   in front and Spotlight is not over it; a raise draws it later), then one event (the LP64 struct jt_event: kind, a, b)
   and 1, or -EAGAIN when there is none. It never waits: the app yields and asks again. */
long app_window_poll(unsigned long ev, unsigned long flags) {
    if (!app_running || !app_wbytes) return -9;
    if (!user_writable(ev, 12)) return -14;
    if (flags & ~1UL) return -22;
    if (flags & 1) {
        ap->presents++;
        if (!app_shown) {
            con_quiet = 1; uart_puts("M3c window "); uart_puts(app_cur->name);
            if (app_rs_log) { uart_puts(" redrawn "); uart_dec(app_bw); uart_putc('x'); uart_dec(app_bh); uart_putc('\n'); app_rs_log = 0; }   /* the first frame in the buffer a resize gave it */
            else uart_puts(" first frame\n");
        }
        app_shown = 1; see_frame();
        if (app_front && app_top == (int)ap->slot && !spot_live) {
            int s = (int)window_scale();
            (void)s;
            fb_hold(); cur_hide(); app_blit(); if (blit_x1 > blit_x0) { fb_flush(blit_x0, blit_y0, blit_x1 - blit_x0, blit_y1 - blit_y0); ap->flushed += (unsigned long)(blit_x1 - blit_x0) * (unsigned long)(blit_y1 - blit_y0); } cur_show(); fb_release();
            ring_frame();
#ifdef FB_TRACE   /* 21: the first present that changed the screen after a key, the key to the scanout */
            if (ap->echo_t0 && blit_x1 > blit_x0 && app_qh == app_qt) {
                con_quiet = 1; uart_puts("M3c echo "); uart_puts(app_cur->name); uart_putc(' '); uart_dec((unsigned)((cnt_now() - ap->echo_t0) * 1000000 / cnt_hz())); uart_puts(" us\n");
                ap->echo_t0 = 0;
            }
#endif
        } else if (main_other() && !spot_live && !ap->min && due_behind[ap->slot]) {
            due_behind[ap->slot]--; fb_hold(); app_paint_behind(); main_draw(); fb_release();
            con_quiet = 1; uart_puts("M3c window "); uart_puts(app_cur->name); uart_puts(" redrawn behind\n");
        }
    }
    if (app_qh == app_qt) return -11;
    unsigned i = app_qh++ % APP_EVQ;
    see_event(app_q[i].kind);
    st32(ev, app_q[i].kind); st32(ev + 4, (unsigned)app_q[i].a); st32(ev + 8, (unsigned)app_q[i].b);
    if (app_q[i].kind == 5 || app_q[i].kind == 6) return 1;   /* a drag is many events a second: not logged */
    con_quiet = 1; uart_puts("M3c event "); uart_puts(app_q[i].kind == 1 ? "key " : app_q[i].kind == 4 ? "resize " : "click "); uart_dec((unsigned)app_q[i].a);
    if (app_q[i].kind != 1) { int y = app_q[i].b; uart_putc(','); if (y < 0) { uart_putc('-'); y = -y; } uart_dec((unsigned)y); }   /* a close click is above the content */
    uart_puts(" to "); uart_puts(app_cur->name); uart_putc('\n');
    return 1;
}
void app_window_close(void) {
    if (!app_wbytes) return;
    if (ap->min) { ap->min = 0; app_shown = 0; return; }   /* 6.5.0: minimized, so nothing of it is on screen and it is out of the z order already */
    cur_hide();
    wall_vacate(app_lx, app_ly, app_lw, app_lh, 0);   /* the frame and a ring round it: anything that overhung the frame goes too */
    app_shown = 0;
    unsigned gone = ap->slot;
    app_z_drop(gone);
    app_top = app_zn ? (int)app_z[0] : -1;
    ap = &apps[app_top >= 0 ? app_top : gone];
    if (main_other()) { app_front = 0; app_paint_behind(); main_draw(); cur_show(); return; }   /* 19.14.0: it ended behind Settings */
    app_front = app_top >= 0;
    fb_hold();   /* 30.14.0: the Console first, also when another app is still open: the wallpaper went over its part of it, and it stayed cut */
    if (con_live) { struct app *me = ap; int f = app_front; wall_vacate(win_lx, win_ly, win_lw, win_lh, 0); con_live = 0; pane_open(cp); ap = me; app_front = f; }
    if (calc_live) { calc_paint(); if (!app_front && !con_live) calc_front = 1; }
    if (app_front) app_repaint_all();   /* the other apps' windows the closed one covered or was covered by */
    fb_release();
    cur_show();
}
void app_died_notice(const struct user_app *a) {   /* 30.39.0: from app_tick, a fault took this app's window: the menu bar says which, Focus or not */
    char t[48]; app_title(a, t);
    unsigned n = 0; while (t[n]) n++;
    for (const char *s = " stopped working and was closed"; *s && n < sizeof t - 1; s++) t[n++] = *s;
    t[n] = 0;
    menubar_notify(t);
}
/* ---- 26.23.0: the page Blackcomb shows, kept running. webjs.c starts qjs for a page (userrun_page, main.c); when the page
   draws in 3D, qjs says it is up and stays: its pictures are in its own window buffer, where web.c reads them as it paints, and
   JT_SYS_PAGE (user/jtsys.h) is how the two talk. Only the program in pg_slot may make that call. What the person does waits
   in pg_ev, a line each; a move of the mouse takes the place of one not read yet. A picture is drawn once for each time the
   page says it changed, and until it has been the page draws no more: one under another window, or minimized, costs nothing. */
static int pg_slot = -1; static int pg_up, pg_due;
static struct { int k, w, h; unsigned off; } pg_pic[8]; static unsigned pg_n;
static unsigned long pg_text; static unsigned pg_text_n;
static char pg_ev[6144]; static unsigned pg_eh, pg_et; static int pg_last = -1;   /* [pg_eh, pg_et) unread; pg_last: where the last line starts, when it is a move */
/* 26.25.0: what the page asked for and has not been given. pg_id says which ask an answer is for: the page may have been left since. */
static char pg_url[1024]; static int pg_ask, pg_status; static unsigned pg_id, pg_cap; static unsigned long pg_buf; static long pg_got;   /* pg_ask: 0 nothing, 1 asked, 2 answered */
int tls_entropy(unsigned char *out, unsigned n);   /* rng.h */
unsigned page_asked(const char **url) { if (pg_slot < 0 || pg_ask != 1 || !apps[pg_slot].cur) return 0; if (url) *url = pg_url; return pg_id; }
void page_answer(unsigned id, int status, const char *body, unsigned n) {   /* status below 0: nothing came */
    if (pg_slot < 0 || pg_ask != 1 || id != pg_id || !apps[pg_slot].cur) return;
    struct app *was = ap; ap = &apps[pg_slot];
    pg_got = -5; pg_status = status;
    if (status >= 0 && n > pg_cap) pg_got = -7;
    else if (status >= 0 && (!n || user_writable(pg_buf, n))) { for (unsigned i = 0; i < n; i++) ((char *)pg_buf)[i] = body[i]; pg_got = (long)n; }
    ap->kick = 1; ap = was; pg_ask = 2;
}
int page_live(void) { return pg_slot >= 0 && pg_up && apps[pg_slot].cur; }
int page_due(void) { return pg_due; }
void page_drawn(void) { pg_due = 0; }
void page_tell(const char *s, unsigned n) {   /* a line for the page; one that does not fit is dropped */
    if (!page_live() || !n) return;
    int move = n > 3 && s[0] == 'P' && s[2] == 'm';
    if (move && pg_last >= (int)pg_eh) pg_et = (unsigned)pg_last;
    if (pg_eh == pg_et) pg_eh = pg_et = 0;
    if (pg_et + n + 1 > sizeof pg_ev) { if (!pg_eh) return; for (unsigned i = pg_eh; i < pg_et; i++) pg_ev[i - pg_eh] = pg_ev[i]; pg_et -= pg_eh; pg_eh = 0; if (pg_et + n + 1 > sizeof pg_ev) return; }
    pg_last = move ? (int)pg_et : -1;
    for (unsigned i = 0; i < n; i++) pg_ev[pg_et++] = s[i];
    pg_ev[pg_et++] = '\n';
    apps[pg_slot].kick = 1;
}
const unsigned *page_picture(int k, int *w, int *h) {   /* canvas k's pixels, 0xAARRGGBB */
    if (page_live()) for (unsigned i = 0; i < pg_n; i++) if (pg_pic[i].k == k) { *w = pg_pic[i].w; *h = pg_pic[i].h; return (const unsigned *)(apps[pg_slot].base + UP_WIN + pg_pic[i].off); }
    return 0;
}
const char *page_text(unsigned *n) {   /* the page as its scripts have changed it, its memory brought in; 0 when there is nothing new */
    if (!page_live() || !pg_text) return 0;
    struct app *was = ap; ap = &apps[pg_slot];
    int ok = user_in_range(pg_text, pg_text_n);
    ap = was; *n = pg_text_n;
    if (!ok) pg_text = 0;
    return ok ? (const char *)pg_text : 0;
}
void page_text_read(void) { pg_text = 0; }
void page_begin(unsigned slot) { pg_slot = (int)slot; pg_up = pg_due = 0; pg_n = pg_eh = pg_et = 0; pg_last = -1; pg_text = 0; pg_ask = 0; }
void page_gone(unsigned slot) { if ((int)slot == pg_slot) { pg_slot = -1; pg_up = pg_due = 0; pg_n = 0; pg_text = 0; pg_ask = 0; } }   /* from app_end */
void page_end(void) {   /* the page is being left */
    if (pg_slot < 0) return;
    struct app *was = ap, *a = &apps[pg_slot]; int busy = 0;
    for (unsigned i = 0; i < APP_SLOTS; i++) busy |= apps[i].running;
    if (busy) a->ended = 2;   /* an app's own call closed the browser: it goes before its next turn */
    else if (a->cur) { ap = a; app_kill_one("left its page"); ap = was; }
    page_gone(a->slot);
}
long app_page(unsigned long op, unsigned long a, unsigned long b) {
    if (!app_running || (int)ap->slot != pg_slot) return -1;
    if (op == 0) {
        if (b > 8 || !user_in_range(a, b * 16)) return -14;
        unsigned t[32]; unsigned long end = 0;
        for (unsigned i = 0; i < b * 4; i++) t[i] = ((const volatile unsigned *)a)[i];   /* a copy: the page's threads run on, and could change it once it is checked */
        for (unsigned i = 0; i < b; i++) {
            unsigned w = t[i * 4 + 1], h = t[i * 4 + 2], off = t[i * 4 + 3];
            if (!w || !h || w > 4096 || h > 4096 || (off & 3) || off > UWIN_MAX || (unsigned long)w * h * 4 > UWIN_MAX - off) return -12;
            if (off + (unsigned long)w * h * 4 > end) end = off + (unsigned long)w * h * 4;
        }
        const unsigned long PAGE = 0x3UL | (1UL << 2) | (3UL << 8) | (1UL << 10), AP_EL0_RW = 1UL << 6, PXN = 1UL << 53, UXN = 1UL << 54;
        for (unsigned long i = 0; i < (end + 4095) >> 12; i++) {   /* new pages only, zeroed: no earlier app's pixels */
            unsigned long *e = &l3[ap->l3off + (UP_WIN >> 12) + i], at = UB + UP_WIN + i * 4096;
            if (*e) continue;
            *e = at | PAGE | (1UL << 53) | UXN; __asm__ volatile ("dsb ishst\n isb" ::: "memory");   /* the kernel's alone while it is wiped */
            for (unsigned long j = 0; j < 512; j++) ((unsigned long *)at)[j] = 0;
            *e = 0; __asm__ volatile ("dsb ishst\n tlbi vaae1is, %0\n dsb ish\n isb" :: "r"(at >> 12) : "memory");
            *e = at | PAGE | AP_EL0_RW | PXN | UXN;
        }
        __asm__ volatile ("dsb ishst\n isb" ::: "memory");
        for (unsigned i = 0; i < b; i++) { pg_pic[i].k = (int)t[i * 4]; pg_pic[i].w = (int)t[i * 4 + 1]; pg_pic[i].h = (int)t[i * 4 + 2]; pg_pic[i].off = t[i * 4 + 3]; }
        pg_n = (unsigned)b;
        return (long)(UB + UP_WIN);
    }
    if (op == 1) { pg_up = 1; return 0; }
    if (op == 2) { pg_due = 1; ap->presents++; return 0; }
    if (op == 3) return pg_due | (pg_text ? 2 : 0);
    if (op == 4) {
        unsigned n = 0; while (pg_eh + n < pg_et && pg_ev[pg_eh + n] != '\n') n++;
        if (pg_eh == pg_et) return -11;
        if (n > b || !user_writable(a, n)) { pg_eh += n + 1; return -14; }
        for (unsigned i = 0; i < n; i++) ((char *)a)[i] = pg_ev[pg_eh + i];
        pg_eh += n + 1; pg_last = pg_eh > (unsigned)pg_last ? -1 : pg_last;
        return n;
    }
    if (op == 6) {
        if (pg_ask) return -16;
        if (!user_in_range(a, 24)) return -14;
        unsigned long url = ((const volatile unsigned long *)a)[0], buf = ((const volatile unsigned long *)a)[1];
        unsigned n = ((const volatile unsigned *)a)[4], cap = ((const volatile unsigned *)a)[5];
        if (!n || n >= sizeof pg_url || cap > (8u << 20)) return -22;
        if (!user_in_range(url, n)) return -14;
        for (unsigned i = 0; i < n; i++) { char c = ((const volatile char *)url)[i]; if (c <= ' ' || c > '~') return -22; pg_url[i] = c; }   /* no space or line end: it goes into a request */
        pg_url[n] = 0; pg_buf = buf; pg_cap = cap; pg_id++; if (!pg_id) pg_id = 1; pg_ask = 1;
        return 0;
    }
    if (op == 7) {
        if (pg_ask != 2) return pg_ask ? -11 : -22;
        if (!user_writable(a, 4)) return -14;
        *(int *)a = pg_status; pg_ask = 0;
        return pg_got;
    }
    if (op == 8) {
        unsigned char t[256];
        if (!b || b > sizeof t || !user_writable(a, b)) return -14;
        if (!tls_entropy(t, (unsigned)b)) return -5;
        for (unsigned i = 0; i < b; i++) { ((unsigned char *)a)[i] = t[i]; ((volatile unsigned char *)t)[i] = 0; }
        return 0;
    }
    if (op == 5) { if (!b || b > (4u << 20) || !user_in_range(a, b)) return -14; pg_text = a; pg_text_n = (unsigned)b; return 0; }
    return -22;
}
/* A dock tile whose name is an app in the table (Calendar, and any later one): start it, or bring its window up. */
int app_cycle(void) {   /* Cmd+Tab or Ctrl+Tab: the app window furthest back comes to the front, so each tap walks every open one */
    if (!app_zn) return 1;
    spot_close(); settings_close(); brick_close(); clock_close(); browser_close();
    ap = &apps[app_z[app_front ? app_zn - 1 : 0]];   /* the Terminal or the Console in front: the last app used comes back first */
    app_raise();   /* ponytail: no hold-and-pick panel as on i386; with three or more windows a tap goes to the oldest, not the last used */
    con_quiet = 1; uart_puts("switch "); uart_puts(ap->cur->name); uart_putc('\n');
    return 1;
}
int app_switch_front(void) {   /* 30.33.0: Samantha's [[switch]], as Cmd+Tab does it; 0 when no other app window came to the front */
    int was = app_front ? app_top : -1;   /* behind the Terminal or Settings, even the only app window is one to switch to */
    if (!app_zn) return 0;
    app_cycle(); return app_front && app_top != was;
}
void feeds_for(const char *app);   /* feeds.c */
static int app_go(const struct user_app *a) {
    { extern int limits_cleared; int limits_app_ok(const char *app); if (!limits_cleared && !limits_app_ok(a->name)) return 0; }   /* 12.0: parental controls, for starts that skipped the dock */
    feeds_for(a->name);   /* 7.6.0: Stocks' quotes and Weather's reading, fetched as it opens */
    if (app_start(a) == -3 && app_zn) {   /* every slot is taken: the window furthest back closes for it, files written back */
        ap = &apps[app_z[app_zn - 1]];
        con_quiet = 1; uart_puts("M3c app swap: "); uart_puts(app_cur->name); uart_puts(" closed for "); uart_puts(a->name); uart_putc('\n');
        app_kill_one("closed for another app");
        app_start(a);
    }
    return 1;
}
int app_dock(const char *name) {
    for (const struct user_app *a = user_apps; a->name; a++) {
        unsigned i = 0;
        while (name[i] && (name[i] | 32) == a->name[i]) i++;
        if (name[i] || a->name[i]) continue;
        for (unsigned k = 0; k < APP_SLOTS; k++) if (apps[k].cur == a) { ap = &apps[k]; app_raise(); return 1; }   /* already open: its window comes to the front */
        return app_go(a);
    }
    return 0;
}
/* 6.53.0: an app in JT/APPS, from its Spotlight row only, so a card app can never stand in for a dock tile's own (TERMINAL.APP
   is not the Terminal). Open already: its window comes up; card_find never takes a table app's name. 6.54.0: an unsigned one only
   with no accounts or while sudo is live. */
int app_dock_card(const char *name) {
    unsigned n = 0; while (name[n]) n++;
    for (unsigned k = 0; k < APP_SLOTS; k++) {
        const struct user_app *c = apps[k].cur; unsigned i = 0;
        if (!c || !card_row_is(c)) continue;
        while (i < n && (name[i] | 32) == c->name[i]) i++;
        if (i == n && !c->name[n]) { ap = &apps[k]; app_raise(); return 1; }
    }
    const struct user_app *a = card_find(name, n, card_unsigned_ok());
    return a ? app_go(a) : 0;
}

/* 6.5.0: minimize into the dock with the genie (the Mac OS X 2000 introduction). The yellow dot takes the front app's window
   off the screen and out of the z order while the app keeps running (its dock dot stays lit); its dock tile, Spotlight or
   the Launchpad bring it back the same way in reverse. The genie: over GENIE_MS on lib/ease.h's curve, the window's rows
   pinch toward the tile, the nearer the dock the narrower, while its bottom stretches down to the tile (the first 45
   percent); then the top slides down after it. Each frame puts back the desktop under the whole path from a copy and draws
   the window's snapshot warped on top, all in the back buffer, one copy to the screen per frame. Out of memory for the two
   copies, it minimizes without the animation. */
#define GENIE_MS 400
static int genie_slot(void) {   /* the app's own dock tile, else the last before the Trash, where a Mac keeps minimized windows */
    for (int k = 0; k < dock_count - 1; k++) {   /* from tile 0: Files leads the dock since 15.11.0; Apps never matches an app's name */
        const char *n = dock_app_name(dock_tiles[k]), *a = app_cur->name; unsigned i = 0;
        while (n[i] && (n[i] | 32) == a[i]) i++;
        if (!n[i] && !a[i]) return k;
    }
    return dock_count - 2;
}
static unsigned genie_frames;
static void genie_run(const unsigned *snap, const unsigned *bg, int out) {   /* out: window to tile; else tile to window */
    int s = (int)window_scale(), X0 = app_lx * s, Y0 = app_ly * s, W = app_lw * s, H = app_lh * s;
    int k = genie_slot(), TL = gui_slot_x(k) * s, TW = DOCK_ICON * s, TT = (gui_dock_y0() + DOCK_PAD) * s, TB = TT + TW;
    int bx0 = X0 < TL ? X0 : TL, bx1 = X0 + W > TL + TW ? X0 + W : TL + TW, by0 = Y0, by1 = TB > (int)fb_h ? (int)fb_h : TB;
    if (bx0 < 0) bx0 = 0;
    if (bx1 > (int)fb_w) bx1 = (int)fb_w;
    int bw = bx1 - bx0;
    unsigned long f = cnt_hz() / 1000, t0 = cnt_now();
    int held = fb_defer; fb_defer = 0;   /* each frame goes to the screen now, even inside a click handler's hold (it would show only the last) */
    genie_frames = 0;
    for (;;) {
        unsigned long e = (cnt_now() - t0) / (f ? f : 1);
        int lin = e >= GENIE_MS ? 1000 : (int)(e * 1000 / GENIE_MS), p = out ? ease_out(lin) : 1000 - ease_out(lin);
        int s1 = p >= 450 ? 1000 : p * 1000 / 450, s2 = p <= 350 ? 0 : (p - 350) * 1000 / 650;
        int top = Y0 + (TT - Y0) * s2 / 1000, bot = Y0 + H + (TB - Y0 - H) * s1 / 1000;
        for (int y = by0; y < by1; y++) for (int x = bx0; x < bx1; x++) fb[(unsigned)y * fb_pitch + (unsigned)x] = bg[(unsigned)(y - by0) * (unsigned)bw + (unsigned)(x - bx0)];
        if (bot > top) for (int y = top; y < bot && y < by1; y++) {
            int u = (y - Y0) * 1000 / (TB - Y0), sm = u * u / 1000 * (3000 - 2 * u) / 1000;   /* smoothstep: the pinch grows toward the dock */
            int pin = sm * s1 / 1000, fr = pin + s2 * (1000 - pin) / 1000;
            int l = X0 + (TL - X0) * fr / 1000, r = X0 + W + (TL + TW - X0 - W) * fr / 1000, sy = (y - top) * H / (bot - top);
            if (r <= l || sy < 0 || sy >= H) continue;
            for (int x = l < bx0 ? bx0 : l; x < r && x < bx1; x++) fb[(unsigned)y * fb_pitch + (unsigned)x] = snap[(unsigned)sy * (unsigned)W + (unsigned)((x - l) * W / (r - l))];
        }
        fb_flush(bx0, by0, bw, by1 - by0);
        genie_frames++;
        if (e >= GENIE_MS) break;
    }
    /* the desktop back exactly under the path; the caller draws the window, if it is coming back */
    for (int y = by0; y < by1; y++) for (int x = bx0; x < bx1; x++) fb[(unsigned)y * fb_pitch + (unsigned)x] = bg[(unsigned)(y - by0) * (unsigned)bw + (unsigned)(x - bx0)];
    fb_flush(bx0, by0, bw, by1 - by0);
    fb_defer = held;
}
static unsigned *genie_copy(int x0, int y0, int w, int h) {   /* a rectangle of the back buffer, physical pixels */
    if (x0 < 0) { w += x0; x0 = 0; }
    if (x0 + w > (int)fb_w) w = (int)fb_w - x0;
    if (y0 + h > (int)fb_h) h = (int)fb_h - y0;
    if (w <= 0 || h <= 0) return 0;
    unsigned *c = kmalloc((unsigned)(w * h) * 4);
    if (c) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) c[(unsigned)(y * w + x)] = fb[(unsigned)(y0 + y) * fb_pitch + (unsigned)(x0 + x)];
    return c;
}
static void genie_bbox(int *x0, int *y0, int *w, int *h) {
    int s = (int)window_scale(), k = genie_slot(), TL = gui_slot_x(k) * s, TW = DOCK_ICON * s, TB = (gui_dock_y0() + DOCK_PAD) * s + TW;
    int a = app_lx * s < TL ? app_lx * s : TL, b = (app_lx + app_lw) * s > TL + TW ? (app_lx + app_lw) * s : TL + TW;
    *x0 = a; *y0 = app_ly * s; *w = b - a; *h = TB - app_ly * s;
}
static void genie_say(const char *what) {
    con_quiet = 1; uart_puts("app "); uart_puts(what); uart_putc(' '); uart_puts(app_cur->name);
    uart_puts(", genie "); uart_dec(genie_frames); uart_puts(" frames\n");
}
void app_minimize(void) {
    if (!app_wbytes || ap->min) return;
    struct app *me = ap;
    int s = (int)window_scale(), x0, y0, w, h;
    unsigned long mark = heap_mark();
    cur_hide();
    unsigned *snap = genie_copy(app_lx * s, app_ly * s, app_lw * s, app_lh * s);
    fb_hold();   /* the window leaves the back buffer; the screen still shows it until the genie's first frame */
    wall_vacate(app_lx, app_ly, app_lw, app_lh, 0);
    me->min = 1;
    app_z_drop(me->slot);
    app_top = app_zn ? (int)app_z[0] : -1;
    app_front = app_top >= 0;
    if (!app_front && con_live) { wall_vacate(win_lx, win_ly, win_lw, win_lh, 0); con_live = 0; pane_open(cp); }
    if (calc_live) { calc_paint(); if (!app_front && !con_live) calc_front = 1; }
    if (app_front) { ap = &apps[app_top]; app_repaint_all(); }
    struct app *front = ap; ap = me;
    genie_bbox(&x0, &y0, &w, &h);
    unsigned *bg = snap ? genie_copy(x0, y0, w, h) : 0;
    int go = snap && bg && app_lh * s <= h && x0 >= 0 && x0 + w <= (int)fb_w, X = app_lx * s, Y = app_ly * s, W = app_lw * s, H = app_lh * s;
    if (go) for (int y = 0; y < H && Y + y < (int)fb_h; y++) for (int x = 0; x < W && X + x < (int)fb_w; x++) fb[(unsigned)(Y + y) * fb_pitch + (unsigned)(X + x)] = snap[(unsigned)(y * W + x)];
    fb_release();   /* the window is back in the buffer as it was on screen, so this copy changes nothing; nested holds would swallow the frames */
    genie_frames = 0;
    if (go) genie_run(snap, bg, 1);
    heap_release(mark);
    genie_say("minimize");
    ap = front;
    cur_show();
}
int app_minimize_front(void) {   /* 34: Samantha's [[minimize]], as the yellow dot does it; 0 when no app window is in front */
    if (!app_front || app_top < 0) return 0;
    ap = &apps[app_top];
    if (!app_wbytes || ap->min) return 0;
    app_minimize(); return 1;
}
int app_restore_min(void) {   /* 35: Samantha's [[restore]], as a dock tile does it; the first minimized window of this desktop, 0 when none */
    for (unsigned k = 0; k < APP_SLOTS; k++) {
        if (!apps[k].cur || apps[k].min != 1) continue;   /* 2: parked on another desktop, left to its own desktop's dock */
        ap = &apps[k]; app_raise(); return 1;
    }
    return 0;
}
int app_close_front(void) {   /* 36: Samantha's [[close]], as the red dot ends it (samsee.h see_close); 0 when no app window is in front */
    if (!app_front || app_top < 0 || !apps[app_top].cur) return 0;
    struct app *was = ap; ap = &apps[app_top]; app_push(2, 16, -16); if (!app_close_at) app_close_at = cnt_now() + cnt_hz() / 4; ap = was;
    return 1;
}
static void app_unminimize(void) {
    int s = (int)window_scale(), x0, y0, w, h;
    unsigned long mark = heap_mark();
    cur_hide();
    genie_bbox(&x0, &y0, &w, &h);
    fb_hold();   /* the window drawn once into the back buffer for its snapshot, then taken out again, before any copy to the screen */
    unsigned *bg = genie_copy(x0, y0, w, h);
    ap->min = 0;
    app_paint();
    unsigned *snap = bg ? genie_copy(app_lx * s, app_ly * s, app_lw * s, app_lh * s) : 0;
    if (bg) for (int y = 0; y < h && y0 + y < (int)fb_h; y++) for (int x = 0; x < w; x++) fb[(unsigned)(y0 + y) * fb_pitch + (unsigned)(x0 + x)] = bg[(unsigned)(y * w + x)];
    fb_release();   /* the buffer is the screen again: nothing visible changed */
    genie_frames = 0;
    if (snap && bg && app_lh * s <= h && x0 >= 0 && x0 + w <= (int)fb_w) genie_run(snap, bg, 0);   /* 30.22.0: not for a window that ends below its tile: the path stops there, and its copy at the screen's end */
    heap_release(mark);
    app_front = 1;
    app_z_front(ap->slot);
    app_repaint_all();
    genie_say("restore");
    cur_show();
}
