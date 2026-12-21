/* Display only: USB, networking and apps keep running while HDMI is blank. 7.5.3: with no keyboard or mouse attached
   (input_present() is 0) the screen never sleeps, since nothing could wake it: the first board test went dark for good. */
#define SCREEN_IDLE_CS 30000u   /* the default wait; 13.4.0: Settings, Display, Screen saver after picks it (settings_sleep_cs) */
unsigned settings_sleep_cs(void);
extern int saver_hold;   /* main.c: fb_flush leaves the scanout alone while the saver owns it */
/* 13.4.0, Energy Saver against burn-in: at the wait the saver starts. 26.20.0 (Joshua): the time drifts across black and
   bounces off the edges, a new colour each time, as the old DVD players' logo did (it was small and grey, and jumped every
   10 s). It draws on the scanout only (fb_scan), never on fb, so waking is one fb_flush. SAVER_CS after that the HDMI goes
   dark and the loop naps, as before. A screen drawn straight to the scanout gets no saver. */
#define SAVER_CS 30000u
static int saver_on, dim_on;
static unsigned saver_t0, saver_moved;
#define SAVER_STEP_CS 2u   /* 50 steps a second, one logical pixel each */
#define SAVER_PX 720       /* the digits' size, in tenths of a logical pixel */
static int sv_x, sv_y, sv_dx, sv_dy, sv_ink;                 /* the digits' top left corner, its step, the colour */
static int sv_ox, sv_oy, sv_ow, sv_oh;                       /* what the last step drew, to be blacked out */
/* 13.9.0, auto dim: DIM_CS before the saver the screen drops to half brightness, as a Mac's does, so you see it coming and
   a touch keeps your work up. HDMI has no backlight to turn down, so it is the picture itself: each channel of fb halved
   onto the scanout, fb untouched, and waking is the same one fb_flush as the saver's. */
#define DIM_CS 1500u
static void dim_paint(void) {
    dock_band_show();
    const unsigned *strip = dock_band_px(); unsigned long from = strip ? (unsigned long)dock_under_top * fb_pitch : ~0UL;   /* 30.22.0: a window is under the dock, which is in the strip, not in fb */
    for (unsigned long i = 0; i < (unsigned long)fb_pitch * fb_h; i++) fb_scan[i] = ((i < from ? fb[i] : strip[i - from]) >> 1) & 0x7f7f7f7fu;
    dcache_clean(fb_scan, (unsigned long)fb_pitch * fb_h * 4);   /* the GPU reads RAM, not the cache, as fb_flush knows */
    dim_on = 1; saver_hold = 1;
    uart_puts("screen: dimmed\n");
}
static int saver_step(int *p, int *d, int max) {   /* one axis: a step, and at either edge (0 or max) it turns round; 1 when it did */
    int was = *d; *p += *d;
    if (*p >= max) { *p = max; if (*d > 0) *d = -*d; }
    if (*p <= 0) { *p = 0; if (*d < 0) *d = -*d; }
    return was != *d;
}
static void saver_move(void) {
    static const unsigned ink[6] = { 0x00E5654B, 0x00E8B84A, 0x006CC070, 0x004FB3D9, 0x008C7BE0, 0x00E07BB0 };
    char t[12] = "Joshua Tree"; unsigned long utc = cal_utc(); unsigned h = 0, m = 0, mo, dy; int n = 0;   /* no clock yet: the name */
    if (utc) { clock_local(utc, &h, &m, &mo, &dy); unsigned h12 = h % 12 ? h % 12 : 12; if (h12 >= 10) t[n++] = (char)('0' + h12 / 10); t[n++] = (char)('0' + h12 % 10); t[n++] = ':'; t[n++] = (char)('0' + m / 10); t[n++] = (char)('0' + m % 10); t[n] = 0; }
    saver_moved = notice_now();
    if (!text_ok) return;
    int px = sg(SAVER_PX), tw = text_width(2, t, px), th = px * 73 / 1000, pad = sg(8);   /* a digit is 0.73 of the size tall */
    int hit = saver_step(&sv_x, &sv_dx, (int)fb_w - tw);
    hit += saver_step(&sv_y, &sv_dy, (int)fb_h - th);
    if (hit) sv_ink = (sv_ink + 1) % 6;
    if (hit == 2 && sv_oh) uart_puts("screen: saver corner\n");   /* both edges in one step, the one everybody waits for */
    /* 26.24.0: the old digits' place and the new one's, as one picture made in memory and copied over. Blacked out and drawn
       again on the scanout itself, the screen was often read in between: dark lines through the digits (the board, 2026-12-14). */
    int nx = sv_x - pad, ny = sv_y - pad, nw = tw + 2 * pad, nh = th + 2 * pad + (utc ? 0 : th / 2);   /* the name's J may hang below the line */
    int x0 = sv_oh && sv_ox < nx ? sv_ox : nx, y0 = sv_oh && sv_oy < ny ? sv_oy : ny;
    int x1 = sv_oh && sv_ox + sv_ow > nx + nw ? sv_ox + sv_ow : nx + nw, y1 = sv_oh && sv_oy + sv_oh > ny + nh ? sv_oy + sv_oh : ny + nh;
    sv_ox = nx; sv_oy = ny; sv_ow = nw; sv_oh = nh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fb_w) x1 = (int)fb_w;
    if (y1 > (int)fb_h) y1 = (int)fb_h;
    int w = x1 - x0, hh = y1 - y0;
    if (w <= 0 || hh <= 0) return;
    unsigned long mark = heap_mark();
    unsigned *pic = kmalloc((unsigned)w * (unsigned)hh * 4);
    if (pic) {
        for (int k = 0; k < w * hh; k++) pic[k] = 0;
        text_draw(2, t, sv_x - x0, sv_y - y0 + th, px, fb_color(ink[sv_ink]), pic, (unsigned)w, w, hh);
        for (int r = 0; r < hh; r++) {
            unsigned *to = fb_scan + (unsigned long)(y0 + r) * fb_pitch + x0;
            for (int c = 0; c < w; c++) to[c] = pic[r * w + c];
            dcache_clean(to, (unsigned long)w * 4);   /* the GPU reads RAM */
        }
    }
    heap_release(mark);
}
static void saver_start(void) {
    unsigned r = notice_now() * 1103515245u + 12345u;   /* another place and direction each time */
    for (unsigned long i = 0; i < (unsigned long)fb_pitch * fb_h; i++) fb_scan[i] = 0;
    dcache_clean(fb_scan, (unsigned long)fb_pitch * fb_h * 4);
    sv_x = (int)((r >> 8) % fb_w); sv_y = (int)((r >> 16) % fb_h); sv_dx = r >> 30 & 1 ? sg(1) : -sg(1); sv_dy = r >> 29 & 1 ? sg(1) : -sg(1);
    sv_ink = (int)(r >> 20 & 3); sv_ow = sv_oh = 0; sv_oy = sv_y;
    saver_move();
}
/* 13.24.0, auto lock: with someone signed in, the screen locks when the saver starts or the screen goes dark (the tree
   menu's Sleep too), never at the dim, where a touch is the warning working. The lock keeps saver_hold, so the windows
   go on drawing in fb out of sight; a wake shows the lock card (login_ui.h, on the scanout), never fb, and the key that
   woke it is not typed. Only the signed-in person's password gives fb back, in one flush. No dim while locked: the dim
   is fb at half. ponytail: no back buffer (a screen past FB_RAM_MAX) means no lock; it only goes dark, as before. */
static int lock_on;
static int lock_start(void);   /* login_ui.h: 1 if someone is signed in to lock for; forgets sudo and any typed password */
static void lock_paint(void);  /* login_ui.h: the lock card, whole, on the scanout */
static void lock_forget(void);  /* login_ui.h: wipes a half-typed password off the card */
static void lock_arm(void) {
    if (lock_on) { lock_forget(); return; }   /* the saver takes a locked card back: what was typed on it goes, so nobody finishes it */
    if (!fb || !fb_scan || fb_scan == fb || !lock_start()) return;
    lock_on = 1; saver_hold = 1;
    uart_puts("screen: locked\n");
}
static unsigned screen_last;
static int screen_asleep;
/* 11.0.0, the tree menu's Sleep: the screen goes dark a second later, busy or not, as a Mac's does. The deadline does
   not look at screen_last, so the release of the very click or key that chose it cannot cancel it. */
static unsigned sleep_at;
void screen_sleep_soon(void) { sleep_at = notice_now() + 100; if (!sleep_at) sleep_at = 1; }
static void screen_unstage(void) {   /* the dim or the saver gives the scanout back to fb */
    if (!saver_on && !dim_on) return;
    uart_puts(saver_on ? "screen: saver off\n" : "screen: undimmed\n");
    saver_on = dim_on = 0;
    if (lock_on) { lock_paint(); return; }   /* locked: the card, never fb, and the hold stays */
    saver_hold = 0; fb_flush(0, 0, (int)fb_w, (int)fb_h);
}
static int screen_activity(void) {   /* 1 when this input took the saver or the dark away: a locked screen swallows it */
    int woke = saver_on || dim_on;
    screen_last = notice_now();
    screen_unstage();
    if (screen_asleep && screen_blank(0)) {
        screen_asleep = 0; woke = 1;
        uart_puts("screen: awake\n");
    }
    return woke;
}
static void screen_tick(void) {
    unsigned now = notice_now();
    int asked = 0;
    if (sleep_at) { if ((int)(now - sleep_at) < 0) return; sleep_at = 0; asked = input_present(); }
    if (!asked) {
        if (screen_asleep && !input_present() && screen_blank(0)) {   /* 15.3.1: the last thing that could wake it is gone (a mouse
            run gave up, the radio died): never dark for good, the 7.5.3 bug */
            screen_asleep = 0; uart_puts("screen: awake, nothing left could wake it\n");
        }
        if (ask_pending() || brick_live || !input_present()) { screen_last = now; screen_unstage(); return; }   /* busy shows, never dimmed */
        unsigned wait = settings_sleep_cs(), idle = now - screen_last;
        if (screen_asleep || !wait) return;
        if (fb && fb_scan && fb_scan != fb) {   /* dim, then the saver, then dark */
            if (idle < wait) { if (!dim_on && !saver_on && !lock_on && idle + DIM_CS >= wait) dim_paint(); return; }
            if (!saver_on) { lock_arm(); dim_on = 0; saver_on = 1; saver_hold = 1; saver_t0 = now; saver_start(); uart_puts("screen: saver on\n"); return; }
            if (now - saver_t0 < SAVER_CS) { if (now - saver_moved >= SAVER_STEP_CS) saver_move(); return; }
        } else if (idle < wait) return;
    }
    screen_last = now;   /* a refused request gets another five minutes, never a tight retry loop */
    lock_arm();
    if (lock_on && !saver_on) { dim_on = 0; lock_paint(); }   /* Sleep from the menu: the card goes up before the dark */
    if (screen_blank(1)) {
        screen_asleep = 1;
        uart_puts("screen: asleep\n");
    } else uart_puts("screen: blank refused\n");
}
/* the self-tests' idle: the wait has passed, then the saver's time too, so the screen goes dark now (13.4.0) */
__attribute__((unused)) static void screen_force_idle(void) {
    screen_last -= SCREEN_IDLE_CS > settings_sleep_cs() ? SCREEN_IDLE_CS : settings_sleep_cs(); screen_tick();
    if (saver_on) { saver_t0 -= SAVER_CS; screen_tick(); }
}
/* 10.1.0, deep idle: the Pi's loop spins flat out, thousands of passes a second, for a screen nobody is looking at.
   Once the screen sleeps, each pass first naps NAP_MS, so the whole machine runs at about 50 passes a second. USB is
   still polled every pass (the only wake path), so a key or a click still wakes it, 20 ms late at worst. Not while
   something is working (busy: a question, a sound, an app, a download), which keeps its full speed. The Pi 4 has no
   suspend to RAM; this is as deep as it goes without one. */
#define NAP_MS 20
static unsigned nap_count;
static void screen_nap(int busy) {
    if (!screen_asleep || busy) return;
    nap_count++;
    nap_ms(NAP_MS);
}
