/* samsee.h, for 33: what Samantha can see of the screen, as words. Included by appwin.c.
 *
 * Nothing is kept while nobody asks. When she looks, the front app is sent the resize event every app answers by drawing its whole
 * window again, and each run of text it draws (JT_SYS_TEXT2) is noted with its place, from that event to the frame it presents.
 * Settings and Blackcomb are drawn by the kernel, so there it is one repaint with gui_text noted. No pixels are read and none leave
 * the Pi: only the words do, and only when a question needs them (ask.c see_act).
 * An app behind the Terminal is the one she looks at: the Terminal in front is where the question was typed.
 * ponytail: words only. A button that is a picture has no name here, and a screen at scale 1 (under 1920 wide) draws its own text in the app. */
#define SEE_N 96
#define ASK_TYPE_MAX 200   /* one question's worth (ask.c ASK_MAX) */
#define SEE_LEN 46
static struct see_word { short x, y, w; unsigned char n; char t[SEE_LEN + 1]; } see_w[SEE_N];   /* x from the window's left, y its baseline, logical */
static unsigned see_n; static int see_slot = -1, see_stage, see_kind; static unsigned long see_from;   /* stage 1 asked to draw, 2 drawing, 3 there; kind 1 an app, 2 Settings, 3 Blackcomb */
int see_on;                                              /* the kernel is drawing a window she looks at: gui_text notes it (crash.c) */
static int ring_slot = -1, ring_kind, ring_r[4]; static unsigned long ring_end;
static void see_note(int x, int y, int w, const char *s, int n) {
    while (n && *s == ' ') { s++; n--; }                 /* its place is a hair off then, inside the word all the same */
    while (n && s[n - 1] == ' ') n--;
    if (n <= 0 || w <= 0) return;
    struct see_word *e = 0;
    for (unsigned i = 0; i < see_n; i++) {
        struct see_word *c = &see_w[i]; int gap = x - (c->x + c->w), dy = y - c->y;
        if (dy > 1 || dy < -1) continue;
        if (c->x == x && c->n == 0) continue;
        if (x >= c->x && x + w <= c->x + c->w + 1 && x == c->x) { e = c; e->n = 0; break; }   /* the same place drawn twice: the last one shows */
        if (gap >= -1 && gap <= 6) { e = c; break; }     /* one line sent in pieces: a letter or 64 bytes at a time, or a bold word in it */
    }
    if (!e) { if (see_n == SEE_N) return; e = &see_w[see_n++]; e->n = 0; e->x = (short)x; e->y = (short)y; e->w = 0; }
    if (e->n && x - (e->x + e->w) > 2 && e->n < SEE_LEN) e->t[e->n++] = ' ';
    for (int i = 0; i < n && e->n < SEE_LEN; i++) e->t[e->n++] = s[i] < 32 || s[i] > 126 ? ' ' : s[i];
    e->t[e->n] = 0;
    if (x + w > e->x + e->w) e->w = (short)(x + w - e->x);
}
void see_gui(int x, int y, const char *s, int w) {       /* gui_text and gui_icon_text, logical */
    int n = 0; while (s[n]) n++;
    if (see_on) see_note(x - win_lx, y - win_ly, w, s, n);
}
static void see_event(unsigned kind) { if (see_stage == 1 && see_slot == (int)ap->slot && kind == 4) { see_stage = 2; see_n = 0; } }
static void see_frame(void) { if (see_stage == 2 && see_slot == (int)ap->slot) see_stage = 3; }
static int see_app(void) {                               /* the app window she looks at: the front one, or the first behind the Terminal */
    return app_zn ? (int)app_z[0] : -1;
}
int see_any(void) { return settings_live || browser_live || app_zn; }   /* there is a window to look at */
void see_start(void) { see_stage = see_n = 0; see_slot = -1; see_kind = 0; see_from = cnt_now(); }
int see_ready(void) {                                    /* asked on each pass of the main loop: 1 when there is something to say, at most two seconds on */
    if (see_stage == 3 || see_kind > 1) return 1;
    int late = cnt_now() - see_from > 2 * cnt_hz();
    if (!see_kind) {
        for (unsigned k = 0; k < APP_SLOTS && !late; k++) if (apps[k].cur && !apps[k].wbytes) return 0;   /* [[open NAME]] just before this: it has no window yet */
        if (settings_live || browser_live) {
            see_kind = settings_live ? 2 : 3; see_on = 1; if (settings_live) set_paint(); else browser_paint(0); see_on = 0;
            return 1;
        }
        see_slot = see_app(); if (see_slot < 0) return 1;
        if (!apps[see_slot].shown && !late) return 0;
        see_kind = 1; see_stage = 1;
        struct app *was = ap; ap = &apps[see_slot]; app_push(4, (int)app_cw, (int)app_ch); ap = was;
        return 0;
    }
    if (late) see_stage = 3;                             /* it is busy, or never draws: say what came */
    return late;
}
const char *see_name(void) {
    static char t[16];
    if (see_kind > 1) return see_kind == 2 ? "Settings" : "Blackcomb";
    if (see_slot < 0 || !apps[see_slot].cur) return 0;
    app_title(apps[see_slot].cur, t); return t;
}
static void see_sort(void) {                             /* top to bottom, and left to right along a line */
    for (unsigned i = 1; i < see_n; i++) {
        struct see_word k = see_w[i]; unsigned j = i;
        while (j && (see_w[j - 1].y > k.y + 3 || (see_w[j - 1].y >= k.y - 3 && see_w[j - 1].x > k.x))) { see_w[j] = see_w[j - 1]; j--; }
        see_w[j] = k;
    }
}
unsigned see_words(void) {                               /* how many, in reading order, the ones that fell outside the window dropped */
    unsigned k = 0; int cw = 4096, ch = 4096;
    if (see_kind == 1 && see_slot >= 0) { cw = (int)apps[see_slot].cw; ch = (int)apps[see_slot].ch; }
    for (unsigned i = 0; i < see_n; i++) if (see_w[i].n && see_w[i].x < cw && see_w[i].x + see_w[i].w > 0 && see_w[i].y > 0 && see_w[i].y < ch + 8) see_w[k++] = see_w[i];
    see_n = k; see_sort();
    con_quiet = 1; uart_puts("see: "); uart_puts(see_name() ? see_name() : "no window"); uart_putc(' '); uart_dec(k); uart_puts(" words\n");
    return see_n;
}
const char *see_word_at(unsigned i) { return i < see_n ? see_w[i].t : 0; }
#define RING_INK 0x00E08A1Eu
/* The ring: a rounded outline round one of those words for four seconds, drawn again over each frame the app presents. It never clicks. */
static void ring_draw(void) {
    if (ring_slot < 0 && ring_kind < 2) return;
    int x = ring_r[0], y = ring_r[1], w = ring_r[2], h = ring_r[3], s = (int)window_scale();
    for (int t = 0; t < 4 * s; t++) {                    /* ochre between two white lines: it shows on any window, and on a button in the accent */
        unsigned c = t < s || t >= 3 * s ? 0x00FFFFFF : RING_INK; int r = 14 * s - t, x0 = x * s + t, y0 = y * s + t, x1 = (x + w) * s - 1 - t, y1 = (y + h) * s - 1 - t;
        window_fill_rect_phys(x0 + r, y0, x1 - x0 - 2 * r + 1, 1, c); window_fill_rect_phys(x0 + r, y1, x1 - x0 - 2 * r + 1, 1, c);
        window_fill_rect_phys(x0, y0 + r, 1, y1 - y0 - 2 * r + 1, c); window_fill_rect_phys(x1, y0 + r, 1, y1 - y0 - 2 * r + 1, c);
        for (int a = 0, b = r; a <= b; a++) {            /* the four corners, an eighth at a time */
            while (a * a + b * b > r * r) b--;
            const int px[2] = {a, b}, py[2] = {b, a};
            for (int q = 0; q < 2; q++) {
                window_pixel_phys(x0 + r - px[q], y0 + r - py[q], c); window_pixel_phys(x1 - r + px[q], y0 + r - py[q], c);
                window_pixel_phys(x0 + r - px[q], y1 - r + py[q], c); window_pixel_phys(x1 - r + px[q], y1 - r + py[q], c);
            }
        }
    }
    fb_flush(x * s, y * s, w * s, h * s);
}
static void ring_frame(void) { if (ring_slot == (int)ap->slot && app_front && app_top == ring_slot) { cur_hide(); ring_draw(); cur_show(); } }
int see_show(unsigned i) {                               /* 1 when the ring is up; the window comes to the front first */
    if (i >= see_n) return 0;
    const struct see_word *e = &see_w[i]; int ox, oy;
    if (see_kind == 1) {
        struct app *a = &apps[see_slot];
        if (!a->cur || !a->wbytes || a->min) return 0;
        if (!app_front || app_top != see_slot) { ap = a; app_raise(); }
        ox = a->lx + 8; oy = a->ly + 32;
    } else { if (see_kind == 2 ? !settings_live : !browser_live) return 0; ox = win_lx; oy = win_ly; }
    ring_r[0] = ox + e->x - 17; ring_r[1] = oy + e->y - 23; ring_r[2] = e->w + 34; ring_r[3] = 36;   /* round the button, not only its word */
    ring_kind = see_kind; ring_slot = see_kind == 1 ? see_slot : -1; ring_end = cnt_now() + 4 * cnt_hz();
    cur_hide(); ring_draw(); cur_show();
    con_quiet = 1; uart_puts("see: ring "); uart_puts(e->t); uart_puts(" at "); uart_dec((unsigned)ring_r[0]); uart_putc(','); uart_dec((unsigned)ring_r[1]); uart_putc('\n');
    return 1;
}
int see_press(unsigned i) {                              /* 30.10.0, for 40: the ring, then a click at the middle of its words, as a hand would */
    if (see_kind != 1 || !see_show(i)) return 0;         /* Settings and Blackcomb are the kernel's own: the ring shows the way there */
    const struct see_word *e = &see_w[i]; struct app *was = ap; ap = &apps[see_slot];
    app_push(2, e->x + e->w / 2, e->y - 6);
    ap = was;
    con_quiet = 1; uart_puts("see: pressed "); uart_puts(e->t); uart_putc('\n');
    return 1;
}
/* 30.11.0, for 40: "type buy milk" types the words into the app in front, a key at a time, as many each pass as its queue holds
   (APP_EVQ), so a long line is never cut. The app gets the same JT_EV_KEY a keyboard sends. */
static char ty_buf[ASK_TYPE_MAX]; static unsigned ty_n, ty_at; static int ty_slot = -1;
const char *see_type(const char *s, unsigned n) {        /* the app's name, or 0 with no app to type into */
    static char t[16]; int slot = see_app();
    if (slot < 0 || !apps[slot].cur) return 0;
    if (n > ASK_TYPE_MAX) n = ASK_TYPE_MAX;
    for (unsigned i = 0; i < n; i++) ty_buf[i] = s[i];
    ty_n = n; ty_at = 0; ty_slot = slot;
    app_title(apps[slot].cur, t);
    con_quiet = 1; uart_puts("see: typing "); uart_dec(n); uart_puts(" into "); uart_puts(t); uart_putc('\n');
    return t;
}
static void type_tick(void) {
    if (ty_slot < 0) return;
    struct app *a = &apps[ty_slot], *was = ap;
    if (!a->cur) { ty_slot = -1; return; }
    ap = a;
    while (ty_at < ty_n && app_qt - app_qh < APP_EVQ) app_push(1, (unsigned char)ty_buf[ty_at++], 0);
    ap = was;
    if (ty_at == ty_n) { ty_slot = -1; con_quiet = 1; uart_puts("see: typed\n"); }
}
/* 30.12.0, for 40: "close this" ends the app in front as its red dot does (the close click, then the quarter-second kill if it
   ignores it); "scroll down" moves it as the wheel does, by the arrow keys it already reads, five at a time. Each gives the
   app's name, or 0 with no app in front. */
static const char *see_front(int *slot) { static char t[16]; int s = see_app(); if (s < 0 || !apps[s].cur) return 0; app_title(apps[s].cur, t); *slot = s; return t; }
const char *app_front_title(void) { static char t[16]; if (!app_front || app_top < 0 || !apps[app_top].cur) return 0; app_title(apps[app_top].cur, t); return t; }   /* desk.c reader_window */
const char *see_close(void) {
    /* 30.66.0: the kernel's own windows too. Without this "close this" left a person who cannot type inside Settings for good. */
    if (!app_front) {
        if (settings_live) { settings_close(); return "Settings"; }
        if (brick_live) { brick_close(); return "Brick"; }
        if (clock_live) { clock_close(); return "Clock"; }
        if (browser_live) { browser_close(); return "Blackcomb"; }
        if (calc_front) { calc_close(); return "Calculator"; }
    }
    int s; const char *t = see_front(&s); if (!t) return 0;
    struct app *was = ap; ap = &apps[s]; app_push(2, 16, -16); if (!app_close_at) app_close_at = cnt_now() + cnt_hz() / 4; ap = was;
    con_quiet = 1; uart_puts("see: closing "); uart_puts(t); uart_putc('\n');
    return t;
}
const char *see_scroll(int down) {
    int s; const char *t = see_front(&s); if (!t) return 0;
    struct app *was = ap; ap = &apps[s];
    for (int i = 0; i < 5 && app_qt - app_qh < APP_EVQ; i++) app_push(1, down ? 257 : 256, 0);
    ap = was;
    con_quiet = 1; uart_puts("see: scrolled "); uart_puts(t); uart_puts(down ? " down\n" : " up\n");
    return t;
}
/* 30.15.0, for 40: "go back": one step back inside the app in front (JT_EV_BACK, user/jtsys.h), or Blackcomb's last page. *can is
   0 for an app with one screen, which is told nothing. */
void browser_back(void);   /* browser_ui.h */
const char *see_back(int *can) {
    static const char *const steps[] = {"finder", "movies", "notes", "mail", "photos", "books"};
    *can = 1;
    if (browser_live && !settings_live) { browser_back(); return "Blackcomb"; }
    int s; const char *t = see_front(&s); if (!t) return 0;
    *can = 0;
    for (unsigned k = 0; k < sizeof steps / sizeof steps[0]; k++) { const char *a = steps[k], *b = apps[s].cur->name; while (*a && *a == *b) { a++; b++; } if (!*a && !*b) *can = 1; }
    if (*can) { struct app *was = ap; ap = &apps[s]; app_push(7, 0, 0); ap = was; }
    con_quiet = 1; uart_puts(*can ? "see: back in " : "see: no way back in "); uart_puts(t); uart_putc('\n');
    return t;
}
void see_tick(void) {
    type_tick();                                    /* the main loop: the ring goes when its time is up */
    if (!ring_kind || cnt_now() < ring_end) return;
    int k = ring_kind; ring_kind = 0; ring_slot = -1;
    con_quiet = 1; uart_puts("see: ring gone\n");
    if (spot_live || login_live) return;                 /* what is over the window paints it whole when it goes */
    if (k == 1 && app_front) app_paint(); else if (k == 2 && settings_live) set_paint(); else if (k == 3 && browser_live) browser_paint(0);
}
