/* Ho Ho Horde on Joshua Tree (the Pi): a window, the keys, the mouse and the sound card round the game's own core.
   user/hohohorde_core.h is made from nulljosh/hohohorde by its tools/jt.sh; change the game there, never here.
   Arrows or WASD move, Enter or Space chooses, 1 2 3 pick a card, p pauses, m mutes, Esc closes. The mouse works as a
   finger does on a phone. Best nights are kept in HOHO.SAV. `userrun hohohorde check` plays a minute with no window and
   prints the number every other build of the game prints. */
#include "jtsys.h"
#define HH_DATA JT_DATA
#define HH_MAXW 640
#define HH_MAXH 360
#include "hohohorde_core.h"

#define RATE 22050
#define LEAD 2205   /* a tenth of a second queued: enough for one slow frame, and a hit still sounds like one */

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static short pcm[1024] JT_DATA = {0};
static int zoom JT_DATA = 1, vw JT_DATA = 0, vh JT_DATA = 0;   /* device pixels to an art pixel, and the picture's size */
static int down JT_DATA = 0, down_x JT_DATA = 0, down_y JT_DATA = 0;   /* hundredths of a second the finger stays down */

static void tell(const char *s) { unsigned n = 0; while (s[n]) n++; jt_write(1, s, n); }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static void tell_n(const char *s, unsigned v, int base) {
    char b[16]; int l = 15; b[l] = '\n';
    if (base == 16) for (int i = 0; i < 8; i++, v >>= 4) b[--l] = "0123456789abcdef"[v & 15];
    else do { b[--l] = (char)('0' + v % 10); v /= 10; } while (v);
    tell(s); jt_write(1, b + l, (unsigned)(16 - l));
}

/* Whole art pixels only: as small as the core can hold, then bigger while 320 by 240 of them still fit. */
static void fit(void) {
    int dw = (int)(win.pitch / 4), k = dw / (int)win.width, dh = (int)win.height * k;
    zoom = 1;
    while (dw / zoom > HH_MAXW || dh / zoom > HH_MAXH) zoom++;
    while (dh / (zoom + 1) >= 240 && dw / (zoom + 1) >= 320) zoom++;
    vw = dw / zoom; vh = dh / zoom;
    hh_size(vw, vh);
}
static void render(void) {
    const unsigned *src = (const unsigned *)(const void *)hh_frame();
    int dw = (int)(win.pitch / 4), dh = (int)win.height * (dw / (int)win.width);
    int left = (dw - vw * zoom) / 2, top = (dh - vh * zoom) / 2;
    for (int y = 0; y < dh; y++) {
        unsigned *d = win.pixels + y * dw;
        int ay = (y - top) / zoom;
        if (y < top || ay >= vh) { for (int x = 0; x < dw; x++) d[x] = 0; continue; }
        if (y > top && (y - top) % zoom) { const unsigned *up = d - dw; for (int x = 0; x < dw; x++) d[x] = up[x]; continue; }
        const unsigned *s = src + ay * vw;
        int x = 0;
        while (x < left) d[x++] = 0;
        for (int i = 0; i < vw; i++) {
            unsigned c = s[i]; c = (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255);
            for (int j = 0; j < zoom; j++) d[x++] = c;
        }
        while (x < dw) d[x++] = 0;
    }
}
static void sound(void) {
    struct jt_audio_status st;
    if (jt_audio_status(&st) <= 0) return;   /* no sound card */
    unsigned queued = st.playing ? st.queued / 2 : 0;
    for (int go = 0; go < 4 && queued < LEAD; go++) {
        unsigned n = LEAD - queued; if (n > 1024) n = 1024; if (n > st.space / 2) n = st.space / 2;
        if (n < 64) return;
        hh_sound(pcm, (int)n, RATE);
        int r = jt_audio_play(pcm, n * 2, RATE, JT_AUDIO_S16 | JT_AUDIO_END);
        if (r <= 0) return;
        queued += (unsigned)r / 2; st.space -= (unsigned)r;
    }
}
static void keep(void) {
    unsigned char b[64];
    if (!hh_look(HH_SAVE_DIRTY)) return;
    int n = hh_save(b);
    tell(jt_writefile("HOHO.SAV", b, (unsigned)n) >= 0 ? "hohohorde: saved\n" : "hohohorde: could not save\n");
}
/* One press of a key is one event here, and jt_held only answers after 120 ms: `hold` keeps a tapped key down until then. */
static unsigned hold_bits JT_DATA = 0, hold[10] JT_DATA = {0};
static void press(unsigned bit, unsigned ticks) { for (int i = 0; i < 10; i++) if (bit >> i & 1) hold[i] = ticks; hold_bits |= bit; }
static void key(int k) {
    if (k >= 'A' && k <= 'Z') k += 32;
    if (k == JT_KEY_UP || k == 'w') press(HH_UP, 14);
    else if (k == JT_KEY_DOWN || k == 's') press(HH_DOWN, 14);
    else if (k == JT_KEY_LEFT || k == 'a') press(HH_LEFT, 14);
    else if (k == JT_KEY_RIGHT || k == 'd') press(HH_RIGHT, 14);
    else if (k == JT_KEY_ENTER || k == '\n' || k == '\r' || k == ' ') press(HH_A, 5);
    else if (k == 'p') press(HH_B, 5);
    else if (k == 'm') press(HH_MUTE, 5);
    else if (k >= '1' && k <= '3') press((unsigned)HH_1 << (k - '1'), 5);
}
static void hundredth(unsigned held) {
    static int sixtieths JT_DATA = 0;
    unsigned bits = held & 15u;   /* JT_HELD_UP, DOWN, LEFT and RIGHT are the core's own first four bits */
    for (int i = 0; i < 10; i++) if (hold[i]) { hold[i]--; bits |= 1u << i; }
    if (down && !--down) hh_touch(down_x, down_y, 0);
    sixtieths += 60;
    if (sixtieths < 100) return;
    sixtieths -= 100;
    hh_keys(bits); hh_tick();
}
static void finger(int x, int y, unsigned ticks) {
    int k = (int)(win.pitch / 4) / (int)win.width, dw = (int)(win.pitch / 4), dh = (int)win.height * k;
    down_x = (x * k - (dw - vw * zoom) / 2) / zoom; down_y = (y * k - (dh - vh * zoom) / 2) / zoom; down = (int)ticks;
    hh_touch(down_x, down_y, 1);
}
static int check(void) {
    unsigned all = 0;
    hh_boot(9); hh_size(480, 270); hh_bot(1);
    for (int i = 0; i < 3600; i++) { hh_tick(); if (i % 60 == 0) { hh_frame(); all = all * 31 + hh_hash(); jt_sched_yield(); } }
    tell_n(hh_look(HH_KILLS) > 0 ? "PASS APP " : "FAIL APP ", all, 16);
    return hh_look(HH_KILLS) <= 0;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    char words[16]; int nw = jt_args(words, sizeof words);
    if (nw >= 5 && words[0] == 'c' && words[1] == 'h' && words[2] == 'e' && words[3] == 'c' && words[4] == 'k') jt_exit(check());
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { tell("hohohorde: no window\n"); jt_exit(1); }
    unsigned char b[64]; unsigned sec = 0; jt_time(&sec);
    hh_boot((sec ^ now() * 2654435761u) | 1u);
    int n = jt_readfile("HOHO.SAV", b, sizeof b);
    if (n > 0) hh_load(b, n);
    fit(); render();
    tell("hohohorde: ready\n");
    unsigned flags = JT_POLL_PRESENT, last = now(), drawn = last, cost = 0;
    int scene = hh_look(HH_SCENE), lit = 0;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        flags = 0;
        if (r == 1 && ev.kind == JT_EV_RESIZE) {
            struct jt_window_info w;
            if (jt_window_open_hires(&w) == 0 && w.pixels) { win = w; fit(); render(); flags = JT_POLL_PRESENT; }
            continue;
        }
        if (r == 1) {
            if (ev.kind == JT_EV_KEY) { if (ev.a == JT_KEY_ESC) break; key(ev.a); }
            else if (ev.kind == JT_EV_CLICK) { if (ev.b < 0) break; finger(ev.a, ev.b, 9); }   /* above the picture: the red dot */
            else if (ev.kind == JT_EV_DRAG) finger(ev.a, ev.b, 40);
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t == last) { if (r != 1) jt_sched_yield(); continue; }
        unsigned step = t - last, held = (unsigned)jt_held(); last = t;
        if (step > 12) step = 12;   /* a held window, a busy Pi: the night waits rather than jumps */
        while (step--) hundredth(held);
        sound();
        if (hh_look(HH_SCENE) != scene) {
            static const char *const N[] = { "title", "heroes", "playing", "cards", "door", "paused", "lost", "morning", "inside" };
            scene = hh_look(HH_SCENE); tell("hohohorde: "); tell(N[scene]); tell("\n"); keep();
        }
        if (hh_look(HH_LIT) != lit) { lit = hh_look(HH_LIT); if (lit) tell_n("hohohorde: houses lit ", (unsigned)lit, 10); }
        if (t - drawn >= 2 + cost) { unsigned a = now(); render(); cost = now() - a; if (cost > 4) cost = 4; drawn = t; flags = JT_POLL_PRESENT; }
    }
    keep(); jt_audio_stop();
    tell("hohohorde: closed\n");
    jt_exit(0);
}
