/* Display only: USB, networking and apps keep running while HDMI is blank. 7.5.3: with no keyboard or mouse attached
   (input_present() is 0) the screen never sleeps, since nothing could wake it: the first board test went dark for good. */
#define SCREEN_IDLE_CS 30000u   /* the default wait; 13.4.0: Settings, Display, Screen saver after picks it (settings_sleep_cs) */
unsigned settings_sleep_cs(void);
extern int saver_hold;   /* main.c: fb_flush leaves the scanout alone while the saver owns it */
/* 13.4.0, Energy Saver against burn-in: at the wait the saver starts, the time small and grey on black, jumping to a new
   place every 10 s so no pixel stays lit. It draws on the scanout only (fb_scan), never on fb, so waking is one fb_flush.
   SAVER_CS after that the HDMI goes dark and the loop naps, as before. A screen drawn straight to the scanout gets no saver. */
#define SAVER_CS 30000u
static int saver_on, dim_on;
static unsigned saver_t0, saver_moved, saver_seed = 12345;
/* 13.9.0, auto dim: DIM_CS before the saver the screen drops to half brightness, as a Mac's does, so you see it coming and
   a touch keeps your work up. HDMI has no backlight to turn down, so it is the picture itself: each channel of fb halved
   onto the scanout, fb untouched, and waking is the same one fb_flush as the saver's. */
#define DIM_CS 1500u
static void dim_paint(void) {
    for (unsigned long i = 0; i < (unsigned long)fb_pitch * fb_h; i++) fb_scan[i] = (fb[i] >> 1) & 0x7f7f7f7fu;
    dcache_clean(fb_scan, (unsigned long)fb_pitch * fb_h * 4);   /* the GPU reads RAM, not the cache, as fb_flush knows */
    dim_on = 1; saver_hold = 1;
    uart_puts("screen: dimmed\n");
}
static void saver_paint(void) {
    char t[12]; unsigned long utc = cal_utc(); unsigned h = 0, m = 0, mo, dy; int n = 0;
    if (utc) { clock_local(utc, &h, &m, &mo, &dy); unsigned h12 = h % 12 ? h % 12 : 12; if (h12 >= 10) t[n++] = (char)('0' + h12 / 10); t[n++] = (char)('0' + h12 % 10); t[n++] = ':'; t[n++] = (char)('0' + m / 10); t[n++] = (char)('0' + m % 10); }
    t[n] = 0;
    for (unsigned long i = 0; i < (unsigned long)fb_pitch * fb_h; i++) fb_scan[i] = 0;
    if (n && text_ok) {
        int px = sg(360), tw = text_width(2, t, px), W = (int)fb_w, H = (int)fb_h;
        saver_seed = saver_seed * 1103515245u + 12345u;
        int x = W > tw + 40 ? 20 + (int)((saver_seed >> 8) % (unsigned)(W - tw - 40)) : 0;
        saver_seed = saver_seed * 1103515245u + 12345u;
        int y = H > px / 5 + 60 ? px / 10 + 20 + (int)((saver_seed >> 8) % (unsigned)(H - px / 5 - 60)) : H / 2;
        text_draw(2, t, x, y, px, fb_color(0x00505050), fb_scan, fb_pitch, W, H);
    }
    dcache_clean(fb_scan, (unsigned long)fb_pitch * fb_h * 4);
    saver_moved = notice_now();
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
            if (!saver_on) { lock_arm(); dim_on = 0; saver_on = 1; saver_hold = 1; saver_t0 = now; saver_paint(); uart_puts("screen: saver on\n"); return; }
            if (now - saver_t0 < SAVER_CS) { if (now - saver_moved >= 1000) saver_paint(); return; }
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
