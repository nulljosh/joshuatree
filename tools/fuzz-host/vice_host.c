/* Vancouver Vice on the host (26.10.0): user/vice.c built whole for this Mac or a Linux runner, with the few system
   calls it makes stubbed (a 800 x 540 window in memory, a log for its serial lines, a tick counter), under
   -fsanitize=address,undefined. Run by tools/checks/vice-host-check.sh.

   First the money and shops, each case set up by hand and held to what the game must do: a shot walker drops cash and
   pays nothing until it is picked up; the gun store's counter opens only in its door ring on foot, refuses a hero who
   cannot pay, sells 30 rounds for $50 and the SMG for $300, and the SMG wrecks a car in two shots, not three; the
   respray needs a car sat still in the bay for a second and $100, then clears the stars and the cruisers and repaints
   the car, once a visit, and not at all when a cruiser was close when the car went in. Day and night (26.11.0): the
   world drawn at midnight is far darker than at noon while the HUD band is not, night falls at 21:00 and morning comes
   at 6:00 in the serial log, rain streaks the picture and halves a car's drag. Traffic lights (26.12.0): a car of the
   traffic waits short of a junction on red and goes on green, a cruiser does not wait, both axes are never green at
   once, and driving through a red at speed by a cruiser is a star. Hold-ups (26.13.0): e in a 24/7's door on foot
   starts one with a star, the till pays $200 over 8 s and two stars, walking off keeps what came so far, a robbed store
   is cleaned out for a while, and busted mid hold-up keeps nothing. Then a long random play (keys,
   held directions and draws from a fixed seed) that must never fault and must keep every count in range. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JTSYS_H
#define LIBJT_TEXT_H
#define LIBJT_HIRES_H
#define JT_DATA
#define section(x) unused   /* the app's __attribute__((section(".text.start"))) has no meaning (or Mach-O form) here */
#define JT_HELD_UP 1
#define JT_HELD_DOWN 2
#define JT_HELD_LEFT 4
#define JT_HELD_RIGHT 8
#define JT_POLL_PRESENT 1
#define JT_EV_KEY 1
#define JT_KEY_UP 256
#define JT_KEY_DOWN 257
#define JT_KEY_ESC 259
#define JT_KEY_LEFT 261
#define JT_KEY_RIGHT 262
enum { JT_FACE_BODY = 0, JT_FACE_BOLD = 1, JT_FACE_DISPLAY = 2 };
struct jt_window_info { unsigned int width, height, pitch; unsigned int *pixels; };
struct jt_event { unsigned int kind; int a, b; };
struct jt_tasks { unsigned int ticks, free_kb, total_kb, current, used; };

static char out[1 << 16]; static unsigned outn;
static int jt_write(int fd, const void *b, unsigned n) {
    (void)fd;
    if (outn + n >= sizeof out) outn = 0;   /* a long play: keep the newest lines */
    memcpy(out + outn, b, n); outn += n; out[outn] = 0; return (int)n;
}
static void jt_exit(int code) { exit(code); }
static int jt_held(void) { return 0; }
static int jt_sched_yield(void) { return 0; }
static unsigned fake_ticks;
static int jt_tasks(struct jt_tasks *t, int kill) { (void)kill; t->ticks = fake_ticks; return 0; }
static int jt_window_poll(struct jt_event *e, unsigned f) { (void)e; (void)f; return -1; }
static int jt_window_resized(struct jt_event *e, struct jt_window_info *w) { (void)e; (void)w; return 0; }
static unsigned pix[800 * 540];
static int jt_window_open_hires(struct jt_window_info *w) { w->width = 800; w->height = 540; w->pitch = 800 * 4; w->pixels = pix; return 0; }
static int jt_scale(const struct jt_window_info *w) { return w->pitch == w->width * 8u ? 2 : 1; }
static void jt_fill(struct jt_window_info *w, int x, int y, int cw, int ch, unsigned c) {
    for (int yy = y < 0 ? 0 : y; yy < y + ch && yy < (int)w->height; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + cw && xx < (int)w->width; xx++) w->pixels[yy * (int)w->pitch / 4 + xx] = c;
}
static int jt_text_width(int face, const char *s) { (void)face; return 7 * (int)strlen(s); }
static int band_r; static char band_s[96];   /* the key help: the right edge and text of what was drawn in the bottom band */
static int sub_l, sub_r;   /* the subtitle's rows: how far left and right words were drawn in them */
static int jt_text_draw(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s) {
    if (y >= (int)w->height - 60 && y < (int)w->height - 26) { int e = x + jt_text_width(face, s); if (x < sub_l) sub_l = x; if (e > sub_r) sub_r = e; }
    if (y >= (int)w->height - 26) { band_r = x + jt_text_width(face, s); snprintf(band_s, sizeof band_s, "%s", s); }
    jt_fill(w, x, y, jt_text_width(face, s), 10, rgb); return x + jt_text_width(face, s);
}
static const char *jt_text_hints(int face, const char *s, int room, char buf[96]) {   /* libjt/text.h's, as is */
    int n = 0;
    while (s[n] && n < 95) { buf[n] = s[n]; n++; }
    buf[n] = 0;
    while (jt_text_width(face, buf) > room) {
        int i = n - 3;
        while (i > 0 && !(buf[i] == ' ' && buf[i + 1] == ' ' && buf[i + 2] == ' ')) i--;
        if (i <= 0) break;
        buf[n = i] = 0;
    }
    return buf;
}

#define _start vice_start
#include "../../user/vice.c"

static int fails;
#define FAIL(...) do { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } while (0)
static unsigned mark(void) { return outn; }
static int said(unsigned from, const char *s) { return from <= outn && strstr(out + from, s) != 0; }
static void ticks(int n) { while (n--) tick(); }
static void fresh(void) {   /* the city as it starts, the hero on foot at the start, no money, no cops */
    seed = 0x5EED1234u; start(); score = 0; ammo = 60; smg = 0; set_wanted(0); ndrop = 0; hero = 0;
    for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i);
    for (int i = 0; i < 4; i++) hold[i] = 0;
    wheel = 0; at_counter = bay_t = bay_done = 0; title = 0; bot = 0; mis = -1; paused = 0; stepping = 0;   /* no title card, no mission: the rules alone */
}
static void clear_line(void) {   /* no walker or car on the gun's line from the hero, facing east */
    for (int i = nped - 1; i >= 0; i--) if (iabs(peds[i].y - py) < 40 * Q) peds[i] = peds[--nped];
    for (int i = ncar - 1; i >= 0; i--) if (iabs(cars[i].y - py) < 40 * Q) remove_car(i);
}

static void cash_drops(void) {
    fresh(); pa = 0; clear_line();
    peds[nped].x = px + 100 * Q; peds[nped].y = py; peds[nped].dir = 0; nped++;
    unsigned m = mark(); int was = score;
    shoot();
    if (!said(m, "vice: shot a walker")) { FAIL("a walker on the line was not shot"); return; }
    if (ndrop != 1) FAIL("a shot walker left %d drops, not 1", ndrop);
    if (score != was) FAIL("a shot walker paid $%d at once; it should drop the cash", score - was);
    if (ndrop != 1) return;
    int cash = drops[0].cash;
    if (cash < 10 || cash > 40) FAIL("a drop of $%d, not $10 to $40", cash);
    px = drops[0].x; m = mark(); shops_tick();
    if (ndrop != 0 || score != was + cash || !said(m, "vice: picked up $")) FAIL("walking over $%d left %d drops, $%d", cash, ndrop, score);
    for (int i = 0; i < 40; i++) drop_cash(px + 2000 * Q, py);
    if (ndrop != MAXD) FAIL("40 drops kept %d on the ground, not %d", ndrop, MAXD);
}

static void gun_store(void) {
    fresh();
    unsigned m = mark(); int was_ammo = ammo;
    score = 500; key('1');
    if (ammo != was_ammo || score != 500) FAIL("1 away from the gun store bought ammo");
    px = GUN_X * Q; py = GUN_Y * Q; shops_tick();
    if (!at_counter || !said(m, "vice: at the gun store")) { FAIL("the counter did not open in the door ring"); return; }
    score = 30; m = mark(); key('1');
    if (ammo != was_ammo || score != 30 || !said(m, "vice: too poor")) FAIL("$30 bought ammo at $50");
    score = 120; key('1');
    if (ammo != was_ammo + 30 || score != 70) FAIL("$120 and 1 left ammo %d and $%d, not %d and $70", ammo, score, was_ammo + 30);
    key('2');
    if (smg || score != 70) FAIL("$70 bought the $300 SMG");
    score = 400; m = mark(); key('2');
    if (!smg || score != 100 || !said(m, "vice: bought the smg")) FAIL("$400 and 2 left smg %d and $%d", smg, score);
    key('2');
    if (score != 100) FAIL("a second SMG was charged");
    int c = 0; for (; c < ncar && cars[c].cop; c++) {}
    if (c < ncar) { cars[c].kind = 0; toggle_car(); }
    driving = -1;
    px = GUN_X * Q + 200 * Q; shops_tick();
    if (at_counter) FAIL("the counter stayed open 200 units away");
    score = 400; key('1');
    if (score != 400) FAIL("1 bought ammo after walking out");
    /* the SMG: two shots wreck a car that takes three without it */
    py = GUN_Y * Q; pa = 0; clear_line();
    struct car *t = &cars[ncar++]; memset(t, 0, sizeof *t); t->x = px + 120 * Q; t->y = py; t->hp = 3; t->color = PAINT[0];
    int before = ncar; ammo = 10; shoot(); shoot();
    if (ncar != before - 1) FAIL("two SMG shots left the car standing (%d cars, were %d)", ncar, before);
}

static int car_into_bay(void) {   /* the hero in a plain car parked in the bay; the car's index */
    int i = ncar++; struct car *c = &cars[i]; memset(c, 0, sizeof *c);
    c->x = BAY_X * Q; c->y = BAY_Y * Q; c->hp = 1; c->color = PAINT[2]; c->kind = 0;
    driving = i; px = c->x; py = c->y; return i;
}
static void respray(void) {
    fresh(); set_wanted(2); score = 150;
    int i = car_into_bay(); unsigned m = mark();
    for (int n = 0; n < 99; n++) shops_tick();
    if (wanted != 2 || score != 150) FAIL("the respray finished before a second in the bay");
    shops_tick();
    if (wanted != 0 || score != 50 || !said(m, "vice: resprayed")) { FAIL("a second in the bay with $150 left %d stars and $%d", wanted, score); return; }
    int at = driving; (void)i;
    if (cars[at].color == PAINT[2] || cars[at].hp != 3) FAIL("the resprayed car kept its paint or its damage");
    for (int n = 0; n < ncar; n++) if (cars[n].cop) FAIL("a cruiser is still chasing after the respray");
    set_wanted(3); m = mark();
    for (int n = 0; n < 200; n++) shops_tick();
    if (wanted != 3 || said(m, "vice: resprayed")) FAIL("a second respray without leaving the bay");
    cars[driving].x = px = BAY_X * Q + 200 * Q; shops_tick();
    cars[driving].x = px = BAY_X * Q; score = 150; m = mark();
    for (int n = 0; n < 100; n++) shops_tick();
    if (wanted != 0 || !said(m, "vice: resprayed")) FAIL("driving out and back in did not allow another respray");

    fresh(); set_wanted(2); score = 150; car_into_bay();
    struct car *cop = &cars[ncar++]; memset(cop, 0, sizeof *cop); cop->cop = 1; cop->x = px + 150 * Q; cop->y = py; cop->color = COPC;
    m = mark();
    for (int n = 0; n < 150; n++) shops_tick();
    if (wanted != 2 || score != 150 || !said(m, "vice: respray seen")) FAIL("a cruiser 150 units off watched, and the respray still ran");

    fresh(); set_wanted(2); score = 60; car_into_bay(); m = mark();
    for (int n = 0; n < 150; n++) shops_tick();
    if (wanted != 2 || score != 60 || !said(m, "vice: respray too poor")) FAIL("$60 bought a $100 respray");

    fresh(); set_wanted(1); score = 150; car_into_bay(); cars[driving].v = 200;
    for (int n = 0; n < 150; n++) shops_tick();
    if (wanted != 1) FAIL("a car driving through the bay at speed was resprayed");
}

static long mean_light(int y0, int y1) {   /* the window's mean channel sum over rows y0 to y1 */
    long sum = 0, n = 0;
    for (int y = y0; y < y1; y++) for (int x = 0; x < 800; x++) { unsigned c = pix[y * 800 + x]; sum += (c >> 16 & 255) + (c >> 8 & 255) + (c & 255); n++; }
    return n ? sum / n : 0;
}
static void save_ppm(const char *name) {   /* VICE_SHOTS=dir keeps a frame, to look at; the check does not need it */
    const char *dir = getenv("VICE_SHOTS"); if (!dir) return;
    char path[512]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6 800 540 255\n");
    for (int i = 0; i < 800 * 540; i++) { unsigned char c[3] = { (unsigned char)(pix[i] >> 16), (unsigned char)(pix[i] >> 8), (unsigned char)pix[i] }; fwrite(c, 1, 3, f); }
    fclose(f);
}
static int near_px(unsigned c, unsigned rgb) { return iabs((int)(c >> 16 & 255) - (int)(rgb >> 16 & 255)) < 12 && iabs((int)(c >> 8 & 255) - (int)(rgb >> 8 & 255)) < 12 && iabs((int)(c & 255) - (int)(rgb & 255)) < 12; }
static long cash_px(void) { long n = 0; for (int y = 0; y < 60; y++) for (int x = 500; x < 800; x++) n += near_px(pix[y * 800 + x], 0x8FE38A); return n; }   /* the HUD's green dollars, top right */
static unsigned was_pix[800 * 540];
static long moved_px(void) {   /* how much of the picture is not the same seven frames on, with the city stood still: rain falls, nothing else much does */
    for (int i = 0; i < 12; i++) draw();
    memcpy(was_pix, pix, sizeof pix); frame_n += 7; draw(); long n = 0; for (int i = 0; i < 800 * 540; i++) n += !near_px(pix[i], was_pix[i]); return n;
}
static void day_and_night(void) {
    fresh(); win.width = 800; win.height = 540; win.pitch = 800 * 4; win.pixels = pix;
    raining = 0; frame_n = 0;
    daytick = DAY / 2; draw(); long noon = mean_light(100, 500), noon_hud = cash_px();
    daytick = 0; raining = 1; frame_n = 3; draw(); save_ppm("night-rain.ppm"); raining = 0; frame_n = 0;
    daytick = 0; draw(); long night = mean_light(100, 500), night_hud = cash_px();
    if (night * 10 > noon * 6) FAIL("midnight's world (%ld) is not well under noon's (%ld)", night, noon);
    if (noon_hud < 40 || night_hud < noon_hud * 9 / 10) FAIL("the HUD dims at night (%ld pixels of green cash at noon, %ld at midnight)", noon_hud, night_hud);
    if (light() != 102) FAIL("midnight's light is %d, not 102", light());
    daytick = DAY * 20 / 24; unsigned m = mark();
    for (int i = 0; i < DAY / 24 + 5; i++) sky_tick();
    if (!said(m, "vice: night falls")) FAIL("21:00 passed with no \"night falls\"");
    daytick = DAY * 5 / 24; m = mark();
    for (int i = 0; i < DAY / 24 + 5; i++) sky_tick();
    if (!said(m, "vice: morning")) FAIL("6:00 passed with no \"morning\"");
    daytick = DAY / 2; raining = 0; long dry = moved_px();
    raining = 1; long wets = moved_px();
    if (wets < dry + 3000) FAIL("rain moved %ld pixels of the picture (dry: %ld)", wets, dry);
    int seen_start = 0, seen_stop = 0; raining = 0; m = mark();
    for (int i = 0; i < 6 * DAY; i++) sky_tick();
    seen_start = said(m, "vice: rain starts"); seen_stop = said(m, "vice: rain stops");
    if (!seen_start || !seen_stop) FAIL("six days with rain starting %d, stopping %d", seen_start, seen_stop);
    /* wet roads: a car let go at 300 is faster after a second in the rain than in the dry */
    int c = car_into_bay(); (void)c; int v[2];
    for (int wetr = 0; wetr < 2; wetr++) {
        raining = wetr; cars[driving].v = 300; cars[driving].x = px = BAY_X * Q; cars[driving].y = py = BAY_Y * Q; cars[driving].a = 1 << 12;
        for (int d = 0; d < 4; d++) hold[d] = 0;
        for (int i = 0; i < 100; i++) tick();
        v[wetr] = driving >= 0 ? cars[driving].v : 0;
    }
    if (v[1] <= v[0]) FAIL("a car in the rain slowed to %d, no less grip than the dry's %d", v[1], v[0]);
    for (int wetr = 0; wetr < 2; wetr++) {   /* and let go, it stops: integer drag once left a car rolling below 80 (160 wet) for ever */
        raining = wetr; cars[driving].v = 150; cars[driving].x = px = BAY_X * Q; cars[driving].y = py = BAY_Y * Q; cars[driving].a = 1 << 12;
        for (int i = 0; i < 3000 && driving >= 0 && cars[driving].v; i++) tick();
        if (driving >= 0 && cars[driving].v) FAIL("a car let go at 150 (%s) still rolls at %d after 30 s", wetr ? "rain" : "dry", cars[driving].v);
    }
    raining = 0;
}
static int ai_car(int x, int y, int a) {   /* a traffic car alone on the road at x, y (world units), heading a */
    for (int i = ncar - 1; i >= 0; i--) if (d2(cars[i].x, cars[i].y, x * Q, y * Q) < 400L * 400L) remove_car(i);
    int i = ncar++; struct car *c = &cars[i]; memset(c, 0, sizeof *c);
    c->x = x * Q; c->y = y * Q; c->a = a; c->ai = 1; c->hp = 3; c->color = PAINT[0]; return i;
}
static void traffic_lights(void) {
    fresh(); driving = -1; px = (7 * BLOCK + 92) * Q; py = (5 * BLOCK + 92) * Q;   /* the hero on the sidewalk three blocks off: near enough that the car is not moved to somewhere livelier */
    for (int t = 0; t < CYCLE; t += 50) { daytick = t; if (lamp(0) == 2 && lamp(1) == 2) { FAIL("both ways green at tick %d", t); break; } }
    /* east along W Georgia's road towards the junction at block (10, 5): x 2600 is its west edge */
    int jx = 10 * BLOCK, y = 5 * BLOCK + lane(0);
    if (!junction(jx + 10, y)) { FAIL("no lit junction at (%d, %d)", jx + 10, y); return; }
    daytick = 7 * 100; if (lamp(0) != 0) { FAIL("east-west is not red at 7 s"); return; }   /* north-south green */
    int i = ai_car(jx - 70, y, 0), stop_x = 0;
    for (int n = 0; n < 300; n++) { daytick = 7 * 100; tick(); }
    if (i >= ncar || cars[i].cop || !cars[i].ai) { FAIL("the test car is gone"); return; }   /* nothing is removed with no stars */
    stop_x = cars[i].x / Q;
    if (stop_x >= jx) { FAIL("a car ran the red into the junction (x %d, the junction starts at %d)", stop_x, jx); return; }
    for (int n = 0; n < 300; n++) { daytick = 0; tick(); }   /* east-west green */
    if (cars[i].x / Q <= stop_x) FAIL("on green the car stayed at x %d", stop_x);
    /* a cruiser does not wait */
    i = ai_car(jx - 70, y, 0); cars[i].ai = 0; cars[i].cop = 1; cars[i].v = 200;
    int cx0 = cars[i].x;
    px = jx * Q + 300 * Q; py = y * Q;   /* the hero east of the junction: the cruiser drives at them */
    for (int n = 0; n < 60; n++) { daytick = 7 * 100; tick(); if (i >= ncar || !cars[i].cop) break; }
    if (i < ncar && cars[i].cop && cars[i].x <= cx0 + 40 * Q) FAIL("a cruiser waited at the red");
    /* the hero through a red at speed with a cruiser watching: a star */
    fresh(); set_wanted(0);
    int c = ai_car(jx - 60, y, 0); cars[c].ai = 0; cars[c].v = 300; driving = c; px = cars[c].x; py = cars[c].y;
    int k = ai_car(jx + 300, y + 400, 0); (void)k;
    k = ncar++; memset(&cars[k], 0, sizeof cars[k]); cars[k].cop = 1; cars[k].x = (jx - 200) * Q; cars[k].y = (y + 10) * Q; cars[k].hp = 3;
    unsigned m = mark();
    for (int n = 0; n < 40; n++) { daytick = 7 * 100; hold[0] = 2; tick(); }
    if (!said(m, "vice: ran a red") || wanted < 1) FAIL("through a red at speed by a cruiser: wanted %d", wanted);
}
static void hold_ups(void) {
    fresh(); score = 0;
    for (int i = ncar - 1; i >= 0; i--) if (d2(cars[i].x, cars[i].y, STX[0] * Q, STY[0] * Q) < 200L * 200L) remove_car(i);
    px = STX[0] * Q + 100 * Q; py = STY[0] * Q; unsigned m = mark();
    key('e');
    if (rob >= 0 || said(m, "vice: hold-up")) FAIL("e 100 units from the store held it up");
    px = STX[0] * Q; m = mark(); key('e');
    if (rob != 0 || wanted < 1 || !said(m, "vice: hold-up")) { FAIL("e in the door: rob %d, wanted %d", rob, wanted); return; }
    for (int n = 0; n < ROB_T - 1; n++) rob_tick();
    if (rob != 0 || score != 0) FAIL("the till paid or closed before 8 s (rob %d, $%d)", rob, score);
    m = mark(); rob_tick();
    if (rob != -1 || score != 200 || wanted < 2 || !said(m, "vice: hold-up over $200")) FAIL("8 s in the door: rob %d, $%d, wanted %d", rob, score, wanted);
    m = mark(); key('e');
    if (rob >= 0 || score != 200 || !said(m, "vice: cleaned out")) FAIL("a robbed store was held up again at once");
    for (int n = 0; n < 1800; n++) rob_tick();
    key('e'); if (rob != 0) FAIL("the store was still cleaned out after 18 s");
    for (int n = 0; n < 100; n++) rob_tick();   /* 2 s: $25 */
    px += 200 * Q; m = mark(); int was = score; rob_tick();
    if (rob != -1 || score != was + 25 || !said(m, "vice: hold-up over $25")) FAIL("walking off after 2 s paid $%d, not $25", score - was);
    for (int n = 0; n < 100; n++) rob_tick();
    if (score != was + 25) FAIL("the till kept paying after the hero left ($%d)", score - was);
    fresh(); score = 0; px = STX[1] * Q; py = STY[1] * Q; for (int i = 0; i < NSTORE; i++) cool[i] = 0;
    key('e'); for (int n = 0; n < 300; n++) rob_tick();
    busted();
    for (int n = 0; n < 10; n++) rob_tick();
    if (score != 0 || rob != -1) FAIL("busted mid hold-up kept $%d", score);
    fresh(); for (int i = 0; i < NSTORE; i++) cool[i] = 0;
    int c = ai_car(STX[2] + 20, STY[2], 0); cars[c].ai = 0; driving = c; px = cars[c].x; py = cars[c].y;
    hold_up();
    if (rob >= 0) FAIL("a hold-up from a car");
    driving = -1;
    fresh(); for (int i = 0; i < NSTORE; i++) cool[i] = vt + 1000;   /* cleaned out, a car at the curb: e takes the car */
    c = ai_car(STX[2] + 20, STY[2], 0); px = STX[2] * Q; py = STY[2] * Q; unsigned m2 = mark(); key('e');
    if (driving != c || said(m2, "vice: cleaned out")) FAIL("e in a cleaned-out door with a car at the curb: driving %d, not %d", driving, c);
    driving = -1; for (int i = 0; i < NSTORE; i++) cool[i] = 0;
}
static void key_help(void) {   /* 26.14.0: the key help fits the window, whole hints dropped from the end */
    fresh(); win.width = 800; win.height = 540; win.pitch = 800 * 4; win.pixels = pix;
    band_s[0] = 0; draw(); if (band_s[0]) FAIL("the key help is over the game: '%s'", band_s);   /* 30.17.1: on the title and the pause only */
    paused = 1; draw();
    if (band_r > 800 - 12 || !strstr(band_s, "esc close")) FAIL("800 wide: the key help is '%s', right edge %d", band_s, band_r);
    win.width = 560; draw();   /* an 800x600 screen at scale 1 */
    if (band_r > 560 - 12 || !strstr(band_s, "esc close")) FAIL("560 wide: the key help is '%s', right edge %d", band_s, band_r);
    win.width = 400; win.pitch = 400 * 4; draw();   /* too narrow for all of it */
    if (band_r > 400 - 12 || !strstr(band_s, "e car") || strstr(band_s, "  esc") || band_s[strlen(band_s) - 1] == ' ')
        FAIL("400 wide: the key help is '%s', right edge %d", band_s, band_r);
    win.width = 800; win.pitch = 800 * 4; paused = 0;
}
static void subtitle(void) {   /* 30.17.4: what people say is beside the round map, never on it, however narrow the window */
    static const int wide[4] = {800, 690, 560, 400}; fresh(); win.height = 540; win.pixels = pix;
    for (int i = 0; i < 4; i++) {
        int W = wide[i]; win.width = (unsigned)W; win.pitch = (unsigned)W * 4; say_who = "Ray"; say_what = "Take the coast road to the pier and lose them before you get there"; say_t = 300; sub_l = 9999; sub_r = 0; draw();
        if (sub_l < 16 + 2 * 62 + 8 || sub_r > W - 8) FAIL("%d wide: the subtitle runs from %d to %d, and the map ends at 140", W, sub_l, sub_r);
    }
    win.width = 800; win.pitch = 800 * 4; say_t = 0;
}
static void calm_wheel(void) {   /* 30.17.1, Joshua: "sensitivity (while driving especially) is ridiculously high": a second of a held turn was 280 degrees */
    fresh(); nped = 0; while (ncar) remove_car(ncar - 1);
    int X = (8 * BLOCK + 40) * Q, Y = (5 * BLOCK + 40) * Q, c = ai_car(X / Q, Y / Q, 0), sum = 0; cars[c].ai = 0; driving = c;   /* the middle of a crossing, put back there every tick */
    for (int i = 0; i < 100 && driving == c; i++) { cars[c].v = 200; cars[c].x = px = X; cars[c].y = py = Y; hold[3] = 2; int a = cars[c].a; tick(); if (driving == c) sum += turn_to(a, cars[c].a); }
    if (sum < 90 * TURN / 360 || sum > 150 * TURN / 360) FAIL("a second of a held turn at 200 is %d degrees, not 90 to 150", sum * 360 / TURN);
    fresh(); nped = 0; while (ncar) remove_car(ncar - 1);
    c = ai_car(X / Q, Y / Q, 0); cars[c].ai = 0; driving = c; sum = 0;   /* 30.22.1, Joshua: "the driving is a little sensitive": a tap was 8 degrees */
    for (int i = 0; i < 60 && driving == c; i++) { cars[c].v = 200; cars[c].x = px = X; cars[c].y = py = Y; hold[3] = i < 13 ? 2 : 0; int a = cars[c].a; tick(); if (driving == c) sum += turn_to(a, cars[c].a); }
    if (getenv("VICE_TAP")) printf("tap %d/10 degrees\n", sum * 3600 / TURN);
    if (sum < TURN / 360 || sum > 5 * TURN / 360) FAIL("a tap at the wheel turns %d degrees, not 1 to 5", sum * 360 / TURN);
    for (int n = 13; n <= 20; n += 7) {   /* 13 ticks: a tap where the kernel says what is down; 20: where it does not */
        fresh(); int a0 = pa; for (int i = 0; i < 40; i++) { hold[3] = i < n ? 2 : 0; tick(); } int tap = turn_to(a0, pa) * 360 / TURN;
        if (tap < 1 || tap > (n == 13 ? 12 : 24)) FAIL("a tap of %d ticks on foot turns %d degrees", n, tap);
    }
}
static void whole_story(void) {   /* 30.17.1: the game's own hand (b) finishes the eight missions, whatever the wheel does for a person */
    fresh(); const char *s = getenv("VICE_SEED"); seed = 0x5EED1234u * (unsigned)(2 * (s ? atoi(s) : 1) + 1); title = 1; story_begin(); bot = 1;
    int t = 0; while (!done_ && t < 90000) { tick(); t++; }
    if (!done_) FAIL("the story stopped at mission %d, step %d", mis + 1, stp + 1);
}
static void pause_keys(void) {   /* paused, no key but p acts */
    fresh(); clear_line(); pa = 0;
    int e = nped; peds[nped].x = px + 60 * Q; peds[nped].y = py; nped++;
    int c = ai_car(px / Q + 20, py / Q, 0);
    paused = 1; unsigned m = mark(); int was_ammo = ammo;
    key(' '); key('e'); key('\t');
    if (ammo != was_ammo || nped != e + 1 || driving >= 0 || hero != 0 || said(m, "vice: shot") || said(m, "vice: in a car"))
        FAIL("keys acted while paused: ammo %d (was %d), walkers %d, driving %d, hero %d", ammo, was_ammo, nped, driving, hero);
    {   int t0 = vt; key('.'); if (vt != t0 + 5 || !paused || !stepping) FAIL("'.' while paused ran %d ticks, not 5", vt - t0);   /* for filming */
        key(','); if (vt != t0 + 30) FAIL("',' while paused ran %d ticks, not 25", vt - t0 - 5); }
    key('p'); if (stepping) FAIL("p left the stepping on");
    if (paused || !said(m, "vice: playing")) FAIL("p did not play again");
    key('e'); if (driving != c) FAIL("e after playing again did not take the car");
    driving = -1;
}
static void random_play(void) {   /* keys, held directions and draws from a fixed seed: no fault, every count in range */
    fresh(); score = 1000; win.width = 800; win.height = 540; win.pitch = 800 * 4; win.pixels = pix;
    static const int K[] = { 'w', 'w', 'w', 'a', 'd', 's', 'e', ' ', ' ', 'r', '\t', '1', '2', 'p', 'p',
                             JT_KEY_UP, JT_KEY_LEFT, JT_KEY_RIGHT, JT_KEY_DOWN };
    unsigned r = getenv("VICE_SEED") ? (unsigned)strtoul(getenv("VICE_SEED"), 0, 10) : 12345;   /* the check runs two seeds */
    for (int step = 0; step < 60000 && !fails; step++) {
        r = r * 1103515245u + 12345u;
        if ((r >> 16) % 7 == 0) {
            int was_p = paused, s0 = score, a0 = ammo, c0 = ncar, w0 = nped, d0 = driving, h0 = hero, st0 = wanted;
            key(K[(r >> 8) % (sizeof K / sizeof K[0])]);
            if (was_p && paused && (score != s0 || ammo != a0 || ncar != c0 || nped != w0 || driving != d0 || hero != h0 || wanted != st0))
                FAIL("step %d: a key changed the city while paused", step);
        }
        if (paused && (r >> 12) % 10 == 0) key('p');   /* short pauses: a paused step takes no keys, so long ones would idle half the run */
        if ((r >> 20) % 97 == 0) { px = GUN_X * Q; py = GUN_Y * Q; if (driving >= 0) { cars[driving].x = px; cars[driving].y = py; } }
        if ((r >> 20) % 89 == 0 && driving >= 0) { cars[driving].x = px = BAY_X * Q; cars[driving].y = py = BAY_Y * Q; cars[driving].v = 0; }
        if ((r >> 20) % 83 == 0 && driving < 0) { int t = (int)(r >> 4) % NSTORE; px = STX[t] * Q; py = STY[t] * Q; hero = 0; }   /* into a 24/7's door: hold-ups happen */
        if (!paused) tick();
        for (int d = 0; d < 4; d++) if (hold[d] > 0) hold[d]--;
        if (step % 50 == 0) draw();
        if (score < 0 || ammo < 0 || ammo > 999 || wanted < 0 || wanted > 5 || ncar < 0 || ncar > MAXC || nped < 0 || nped > MAXP ||
            ndrop < 0 || ndrop > MAXD || driving >= ncar || hdrv[0] >= ncar || hdrv[1] >= ncar ||
            rob_cash < 0 || rob_cash > 200 || bay_t < 0 || bay_t > 100 || (driving < 0 && sq(px, py)) || rob >= NSTORE)
            FAIL("step %d: a count out of range (score %d ammo %d wanted %d cars %d walkers %d drops %d driving %d, till $%d, bay %d, hero in a wall %d)",
                 step, score, ammo, wanted, ncar, nped, ndrop, driving, rob_cash, bay_t, driving < 0 && sq(px, py));
    }
}

int main(void) {
    struct jt_window_info *w = &win; jt_window_open_hires(w);
    cash_drops(); gun_store(); respray(); day_and_night(); traffic_lights(); hold_ups(); pause_keys(); key_help(); subtitle(); calm_wheel(); whole_story(); random_play();
    if (fails) { printf("FAIL: %d Vancouver Vice rule(s) broke\n", fails); return 1; }
    puts("PASS: Vancouver Vice on the host under ASan and UBSan: cash drops pay when picked up, the gun store sells ammo and the SMG only in its door ring and only to a hero who can pay, the SMG wrecks a car in two shots, the respray needs a still car, a second and $100, clears the stars and cruisers once a visit and not under a cruiser's eye; night darkens the world and not the HUD, rain streaks and loosens grip; traffic waits at red, cruisers do not, a red run by a cruiser is a star; a hold-up pays $200 over 8 s in the door, keeps a partial take, cools off and is lost when busted, a car at a cleaned-out door still takes e; paused, no key but p acts; the key help fits a 560-wide window; 60000 ticks of random play kept every count in range");
    return 0;
}
