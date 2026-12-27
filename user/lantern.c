/* lantern: Lantern Jack as a ring-3 program (30.58.0, the Pi): hold the field through the night.
 *
 * Joshua's Lantern Jack (nulljosh/lantern-jack). The game is lantern_sim.h; this is what draws it, steers it and keeps it. Arrows or
 * WASD walk, or click where to go. Weapons fire by themselves; gems are XP, and each level offers three things to take. A boss comes
 * at ten minutes. P or Esc pauses, Q leaves the run. Between runs coins buy perks. JT/LANTERN.TXT keeps coins, best time, fields won,
 * perks, hero and field ("lantern 1\n" and eleven numbers); one that cannot be read is kept as LANTERN.OLD. A night game: it is drawn
 * the same in every theme. tools/checks/arm64-lantern-check.py plays the logic on the Mac and drives the program in QEMU. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "lantern_sim.h"

#define STEP (1.0f / 30)
#define INK   0x00F4F0E6u
#define HINT  0x00B8B2A4u
#define GOLD  0x00FFDC7Cu
#define PANEL 0x00171A20u
#define PICK  0x002C3A52u

static struct jt_window_info win JT_DATA;
static struct lj g JT_DATA;
static int coins JT_DATA, best JT_DATA, won[3] JT_DATA, perk[PERKS] JT_DATA, hero JT_DATA, field JT_DATA;   /* what the card keeps */
static int choice JT_DATA, paid JT_DATA, gain JT_DATA, going JT_DATA;
static float zoom JT_DATA, goal_x JT_DATA, goal_y JT_DATA, tap_x JT_DATA, tap_y JT_DATA, tap_t JT_DATA, owed JT_DATA, hurt_t JT_DATA;
static char note[96] JT_DATA;

static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static int stamp(char *d, int n, float s) { int v = (int)s; n = num(d, n, v / 60); d[n++] = ':'; d[n++] = (char)('0' + v % 60 / 10); d[n++] = (char)('0' + v % 10); d[n] = 0; return n; }
static void say(const char *s, int v) { char l[96]; int n = num(l, put(l, 0, s), v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }

/* ---- what is kept ---- */
static int open_hero(int n) { return n < 3 || best >= hero_at[n] || won[n - 3]; }
static int open_field(int n) { return n == 0 || won[n - 1]; }
static int *const slots[] = {&coins, &best, &won[0], &won[1], &won[2], &perk[0], &perk[1], &perk[2], &perk[3], &hero, &field};
static void store(void) {
    char f[200]; int n = put(f, 0, "lantern 1\n");
    for (int i = 0; i < LJ_COUNT(slots); i++) { n = num(f, n, *slots[i]); f[n++] = i + 1 < LJ_COUNT(slots) ? ' ' : '\n'; }
    if (jt_writefile("LANTERN.TXT", f, (unsigned)n) != n) put(note, 0, "The card would not keep that.");
}
static void load(void) {
    char f[200]; int len = jt_readfile("LANTERN.TXT", f, sizeof f - 1);
    if (len <= 0) return;
    const char *head = "lantern 1\n", *p = f; int ok = len < (int)sizeof f - 1, v[LJ_COUNT(slots)];
    f[ok ? len : 0] = 0;
    while (ok && *head) if (*p++ != *head++) ok = 0;
    for (int i = 0; ok && i < LJ_COUNT(slots); i++) {
        int d = 0; v[i] = 0;
        while (*p >= '0' && *p <= '9' && d < 7) { v[i] = v[i] * 10 + *p++ - '0'; d++; }
        if (!d || (*p != ' ' && *p != '\n')) ok = 0; else p++;
    }
    for (int i = 5; ok && i < 9; i++) if (v[i] > PERK_TOP) ok = 0;
    if (ok && (v[9] >= HEROES || v[10] >= 3)) ok = 0;
    if (!ok) { jt_writefile("LANTERN.OLD", f, (unsigned)(len < (int)sizeof f ? len : (int)sizeof f)); put(note, 0, "The saved game could not be read. It is kept as LANTERN.OLD."); say("lantern: could not read ", len); return; }
    for (int i = 0; i < LJ_COUNT(slots); i++) *slots[i] = v[i];
    if (!open_hero(hero)) hero = 0;
    if (!open_field(field)) field = 0;
}

/* ---- drawing ---- */
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
/* A crowd is hundreds of circles a frame, so each is spans of device pixels: jt_disc smooths a rim with 16 samples a pixel at 2x. */
static void disc(int x, int y, int r, unsigned c) {
    if (x + r < 0 || y + r < 0 || x - r >= (int)win.width || y - r >= (int)win.height) return;
    int k = jt_scale(&win), R = (r < 1 ? 1 : r) * k + k / 2;
    for (int dy = -R; dy <= R; dy++) {
        int half = (int)lj_sqrt((float)(R * R - dy * dy + R));
        jt_fill_dev(&win, x * k + k / 2 - half, y * k + k / 2 + dy, 2 * half + 1, 1, c);
    }
}
static int sx(float x) { return (int)win.width / 2 + (int)((x - g.x) * zoom); }
static int sy(float y) { return (int)win.height / 2 + (int)((y - g.y) * zoom); }
static int sr(float r) { int v = (int)(r * zoom + 0.5f); return v < 1 ? 1 : v; }
static void dot(float x, float y, float r, unsigned c) { disc(sx(x), sy(y), sr(r), c); }
static void ring(float x, float y, float r, int n, unsigned c) { for (int i = 0; i < n; i++) disc(sx(x + lj_cos(i * TAU_ / n) * r), sy(y + lj_sin(i * TAU_ / n) * r), 1, c); }
static int text(int face, int x, int y, unsigned c, const char *s) { return jt_text_draw(&win, face, x, y, c, s); }
static void middle(int face, int y, unsigned c, const char *s) { text(face, ((int)win.width - jt_text_width(face, s)) / 2, y, c, s); }

static void monster(const struct lj_enemy *e) {
    const struct lj_kind *k = &lj_kinds[e->kind];
    int x = sx(e->x), y = sy(e->y), r = sr(k->radius);
    if (x + r < 0 || y + r < 0 || x - r >= (int)win.width || y - r >= (int)win.height) return;
    unsigned c = e->flash > 0 ? 0x00FFFFFFu : k->color;
    if (e->kind == BAT || e->kind == WASP) { rect(x - r - r / 2, y - r / 3, 3 * r, r / 2 + 1, c); disc(x, y, r * 2 / 3, c); }
    else disc(x, y, r, c);
    int look = g.x < e->x ? -1 : 1, eye = r / 4 < 1 ? 1 : r / 4;
    unsigned ec = e->kind == ELITE ? 0x003A1E08u : 0x00141414u;
    disc(x + look * r / 3 - r / 4, y - r / 5, eye, ec); disc(x + look * r / 3 + r / 4, y - r / 5, eye, ec);
    if (e->kind == ELITE) { rect(x - r / 2, y + r / 4, r, r / 5 + 1, ec); rect(x - 2, y - r - r / 4, 4, r / 3 + 1, 0x004E6B45u); }   /* Lantern Jack's grin and stalk */
    if (k->tier == 2) ring(e->x, e->y, k->radius + 6, 36, GOLD);
}
static void world(void) {
    const struct lj_field *f = &lj_fields[g.field];
    int W = (int)win.width, H = (int)win.height;
    rect(0, 0, W, H, f->ground);
    float left = g.x - W / 2 / zoom, top = g.y - H / 2 / zoom;
    for (int cy = (int)(top / 96) - 1; cy * 96 < top + H / zoom; cy++)   /* tufts, fixed to the ground, so walking shows */
        for (int cx = (int)(left / 96) - 1; cx * 96 < left + W / zoom; cx++) {
            unsigned h = (unsigned)cx * 73856093u ^ (unsigned)cy * 19349663u;
            int x = sx(cx * 96 + (float)(h % 90)), y = sy(cy * 96 + (float)(h / 97 % 90));
            rect(x, y, 2, sr(9), f->tuft); rect(x + 3, y + sr(3), 2, sr(6), f->tuft);
        }
    if (lv(&g, AURA)) ring(g.x, g.y, aura_radius(&g), 48, lv(&g, AURA) == 6 ? 0x00B8F060u : 0x006FBF5Au);
    for (int i = 0; i < g.n_roots; i++) { const struct lj_root *r = &g.roots[i]; if (r->wait > 0) ring(r->x, r->y, ROOT_REACH, 14, 0x00F0A020u); else dot(r->x, r->y, ROOT_REACH * 0.8f, 0x007B5A38u); }
    for (int i = 0; i < g.n_gems; i++) { const struct lj_gem *m = &g.gems[i]; int x = sx(m->x), y = sy(m->y), s = m->xp > 5 ? 3 : 2; unsigned c = m->xp > 5 ? 0x0066E08Au : 0x006F9BFFu; rect(x - s, y - 1, 2 * s, 2, c); rect(x - 1, y - s, 2, 2 * s, c); }
    for (int i = 0; i < g.n_kegs; i++) { const struct lj_keg *k = &g.kegs[i]; int x = sx(k->x), y = sy(k->y), r = sr(16); disc(x, y, r, k->fuse >= 0 && (int)(k->fuse * 10) % 2 ? GOLD : 0x008A5A30u); rect(x - r, y - 1, 2 * r, 2, 0x00402A14u); }
    for (int i = 0; i < g.n_pickups; i++) {
        const struct lj_pickup *p = &g.pickups[i]; int x = sx(p->x), y = sy(p->y), r = sr(17);
        ring(p->x, p->y, 26, 12, GOLD);
        if (p->kind == PICK_HEART) { disc(x - r / 2, y - r / 4, r / 2 + 1, 0x00FF9A5Cu); disc(x + r / 2, y - r / 4, r / 2 + 1, 0x00FF9A5Cu); disc(x, y + r / 4, r * 2 / 3, 0x00FF9A5Cu); }
        else if (p->kind == PICK_MAGNET) { rect(x - r, y - r, r * 2 / 3 + 1, 2 * r, 0x004DA3FFu); rect(x + r / 3, y - r, r * 2 / 3 + 1, 2 * r, 0x004DA3FFu); rect(x - r, y + r / 3, 2 * r, r * 2 / 3 + 1, 0x004DA3FFu); }
        else if (p->kind == PICK_BOMB) { disc(x, y + 2, r, 0x00101014u); disc(x + r / 2, y - r, r / 3 + 1, GOLD); }
        else if (p->kind == PICK_CHEST) { rect(x - r, y - r / 2, 2 * r, r + r / 2, 0x00D9A62Eu); rect(x - r, y, 2 * r, 2, 0x005A3A10u); }
        else rect(x - r / 2, y - r / 2, r, r, INK);
    }
    for (int i = 0; i < g.n_enemies; i++) monster(&g.enemies[i]);
    for (int i = 0; i < g.n_flares; i++) { const struct lj_flare *fl = &g.flares[i]; dot(fl->x, fl->y, 6 + (FUSE - fl->wait) * 30, 0x00F4805Cu); ring(fl->x, fl->y, 40, 16, 0x00F4805Cu); }
    for (int i = 0; i < g.n_tolls; i++) ring(g.x, g.y, g.tolls[i].r, 56, GOLD);
    for (int i = 0; i < g.n_shots; i++) {
        const struct lj_shot *s = &g.shots[i];
        if (s->art == 0) dot(s->x, s->y, 8, 0x00F7C948u);
        else if (s->art == 1) dot(s->x, s->y, 6, 0x00D98232u);
        else { int x = sx(s->x), y = sy(s->y), r = sr(12); rect(x - r, y - 1, 2 * r, 3, 0x00FFB056u); rect(x - 1, y - r, 3, 2 * r, 0x00FFB056u); }
    }
    for (int i = 0; i < blade_count(&g); i++) { float x, y; blade_pos(&g, i, &x, &y); dot(x, y, 12, INK); dot(x, y, 4, 0x008A8F9Cu); }
    for (int i = 0; i < g.n_embers; i++) dot(g.embers[i].x, g.embers[i].y, 10, 0x00F08A9Au);
    static const unsigned coat[HEROES] = {0x003F6FD0u, 0x009AA4B4u, 0x00506848u, 0x00A0683Au, 0x00D97B29u};
    int x = sx(g.x), y = sy(g.y), r = sr(17);
    disc(x, y + r / 3, r, coat[g.hero]); disc(x, y - r * 2 / 3, r * 2 / 3, 0x00E8C4A0u);
    disc(x + g.facing * r, y + r / 4, r / 3 + 1, GOLD);   /* the lantern */
}
static void hud(void) {
    int W = (int)win.width, H = (int)win.height; char l[96];
    rect(0, 0, W, 6, 0x00101216u); rect(0, 0, W * g.xp / xp_needed(&g), 6, 0x006F9BFFu);
    stamp(l, 0, g.t); middle(JT_FACE_BOLD, 12, INK, l);
    int n = put(l, 0, "Lv "); num(l, n, g.level); text(JT_FACE_BOLD, 12, 12, INK, l);
    n = num(l, 0, g.kills); put(l, n, " down"); text(JT_FACE_BODY, W - 12 - jt_text_width(JT_FACE_BODY, l), 12, HINT, l);
    int hp = g.hp > 0 ? (int)g.hp : 0, top = (int)max_hp(&g);
    rect(12, H - 22, 160, 10, 0x00101216u); rect(12, H - 22, 160 * hp / top, 10, hp * 3 < top ? 0x00FF9A5Cu : 0x006FBF5Au);
    const struct lj_enemy *b = lj_boss(&g);
    if (b) {
        float full = lj_boss_full(&g); int w = W / 2, at = b->hp > 0 ? (int)(w * (b->hp / full)) : 0; if (at > w) at = w;
        middle(JT_FACE_BOLD, 34, GOLD, lj_fields[g.field].boss_name);
        rect((W - w) / 2, 56, w, 8, 0x00101216u); rect((W - w) / 2, 56, at, 8, GOLD);
        if (g.plan) middle(JT_FACE_BODY, 70, 0x00F08A9Au, g.plan == P_CHARGE ? "It is about to charge" : g.plan == P_CALL ? "It is calling for help" : g.plan == P_DRAG ? "It is about to pull you in" : g.plan == P_ROOTS ? "The ground is about to crack" : "Embers are coming");
    }
    if (hurt_t > 0) { rect(0, 0, 4, H, 0x00FF9A5Cu); rect(W - 4, 0, 4, H, 0x00FF9A5Cu); }
}
static void panel(int y, int h) { rect(30, y, (int)win.width - 60, h, PANEL); }
static void row(int y, int on, const char *key, const char *a, const char *b) {
    if (on) rect(44, y - 4, (int)win.width - 88, 26, PICK);
    text(JT_FACE_BOLD, 52, y, GOLD, key); text(JT_FACE_BOLD, 76, y, INK, a); text(JT_FACE_BODY, 220, y, HINT, b);
}
static void title(void) {
    int W = (int)win.width, H = (int)win.height, y = 14; char l[96], k[4];
    rect(0, 0, W, H, lj_fields[field].ground);
    middle(JT_FACE_BOLD, y, GOLD, "Lantern Jack"); y += 24;
    int n = put(l, 0, "Survive ten minutes on "); n = put(l, n, lj_fields[field].name); n = put(l, n, ". Then beat "); put(l, n, lj_fields[field].boss_name);
    middle(JT_FACE_BODY, y, INK, l); y += 26;
    for (int i = 0; i < HEROES; i++, y += 24) {
        k[0] = (char)('1' + i); k[1] = 0;
        if (open_hero(i)) row(y, i == hero, k, hero_name[i], item_name[hero_item[i]]);
        else { n = put(l, 0, "Last "); stamp(l, n, (float)hero_at[i]); row(y, 0, k, hero_name[i], l); }
    }
    y += 8;
    for (int i = 0; i < PERKS; i++, y += 22) {
        k[0] = (char)('6' + i); k[1] = 0;
        if (perk[i] == PERK_TOP) put(l, 0, "as far as it goes");
        else { n = put(l, 0, "level "); n = num(l, n, perk[i]); n = put(l, n, ", "); n = num(l, n, perk_cost(perk[i])); put(l, n, " coins"); }
        row(y, 0, k, perk_name[i], l);
    }
    n = put(l, 0, "Best "); n = stamp(l, n, (float)best); n = put(l, n, "   "); n = num(l, n, coins); put(l, n, " coins");
    middle(JT_FACE_BODY, H - 44, INK, l);
    middle(JT_FACE_BODY, H - 22, note[0] ? GOLD : HINT, note[0] ? note : "Enter starts   tab another field   arrows or WASD walk   P pauses");
}
static void draw(void) {
    if (g.state == LJ_TITLE) { title(); return; }
    world(); hud();
    int H = (int)win.height, y = H / 2 - 90; char l[128], k[4];
    if (g.state == LJ_LEVEL_UP) {
        panel(y, 40 + 46 * g.noffers); middle(JT_FACE_BOLD, y + 10, GOLD, "Level up. Take one.");
        for (int i = 0; i < g.noffers; i++) {
            int it = g.offers[i], grown = lv(&g, it) == 5, at = y + 40 + 46 * i;
            if (i == choice) rect(44, at - 4, (int)win.width - 88, 42, PICK);
            k[0] = (char)('1' + i); k[1] = 0; text(JT_FACE_BOLD, 52, at, GOLD, k);
            int n = put(l, 0, grown ? item_grown[it] : item_name[it]);
            if (!grown) { n = put(l, n, "  level "); num(l, n, lv(&g, it) + 1); }
            text(JT_FACE_BOLD, 76, at, INK, l); text(JT_FACE_BODY, 76, at + 19, HINT, grown ? item_grows[it] : item_says[it]);
        }
    } else if (g.state == LJ_PAUSED) {
        panel(y + 40, 80); middle(JT_FACE_BOLD, y + 54, INK, "Paused"); middle(JT_FACE_BODY, y + 84, HINT, "P goes on   Q leaves the run");
    } else if (g.state == LJ_DEAD || g.state == LJ_WON) {
        panel(y + 20, 130);
        middle(JT_FACE_BOLD, y + 34, GOLD, g.state == LJ_WON ? "Dawn. You held the night." : "The lantern went out.");
        int n = stamp(l, 0, g.t); n = put(l, n, "   level "); n = num(l, n, g.level); n = put(l, n, "   "); n = num(l, n, g.kills); n = put(l, n, " down   +"); n = num(l, n, gain); put(l, n, " coins");
        middle(JT_FACE_BODY, y + 64, INK, l);
        if (note[0]) middle(JT_FACE_BODY, y + 88, GOLD, note);
        middle(JT_FACE_BODY, y + 118, HINT, g.state == LJ_WON ? "Enter stays out past dawn   Esc goes back" : "Enter tries again   Esc goes back");
    }
}

/* ---- playing ---- */
static void begin(void) {
    g.hero = hero; g.field = field;
    for (int i = 0; i < PERKS; i++) g.perks[i] = perk[i];
    lj_start(&g, now() * 2654435761u + 1);
    choice = 0; paid = 0; going = 0; tap_t = 0; owed = 0; hurt_t = 0; note[0] = 0;
    store(); say("lantern: start ", hero * 10 + field);
}
static void settle(void) {   /* the run ended, by a fall or a win: bank it */
    gain = lj_reward(&g) - paid; paid += gain; coins += gain;
    int heroes = 0, fields = 0;
    for (int i = 0; i < HEROES; i++) heroes += open_hero(i);
    for (int i = 0; i < 3; i++) fields += open_field(i);
    if (g.state == LJ_WON) won[g.field] = 1;
    if ((int)g.t > best) best = (int)g.t;
    int more_h = -heroes, more_f = -fields;
    for (int i = 0; i < HEROES; i++) more_h += open_hero(i);
    for (int i = 0; i < 3; i++) more_f += open_field(i);
    note[0] = 0;
    if (more_f) put(note, 0, "A new field is open.");
    else if (more_h) put(note, 0, "Someone new will fight with you.");
    store();
    say(g.state == LJ_WON ? "lantern: won at " : "lantern: died at ", (int)g.t);
}
static void steer(void) {
    int h = jt_held(); float x = 0, y = 0;
    if (h > 0) { x = (h & JT_HELD_RIGHT ? 1.0f : 0) - (h & JT_HELD_LEFT ? 1.0f : 0); y = (h & JT_HELD_DOWN ? 1.0f : 0) - (h & JT_HELD_UP ? 1.0f : 0); }
    if (x != 0 || y != 0) { going = 0; tap_t = 0; }
    else if (tap_t > 0) { x = tap_x; y = tap_y; tap_t -= STEP; }
    else if (going) { float ax = goal_x - g.x, ay = goal_y - g.y; if (lj_len(ax, ay) < 8) going = 0; else { x = ax; y = ay; } }
    float l = lj_len(x, y);
    g.dir_x = l > 0 ? x / l : 0; g.dir_y = l > 0 ? y / l : 0;
}
static int run(unsigned ticks) {   /* how many steps were due: nothing new to draw when none was */
    int n = 0;
    owed += ticks * 0.01f; if (owed > 4 * STEP) owed = 4 * STEP;   /* a long stall does not fast-forward the night */
    while (owed >= STEP && g.state == LJ_PLAYING) {
        float before = g.hp; int level = g.level;
        owed -= STEP; steer(); lj_step(&g, STEP); n++;
        if (g.hp < before - 0.01f) hurt_t = 0.15f; else hurt_t -= STEP;
        if (g.level != level) say("lantern: level ", g.level);
        if (g.state == LJ_LEVEL_UP) choice = 0;
        if (g.state == LJ_DEAD || g.state == LJ_WON) settle();
    }
    return n;
}
static void take(int n) {
    if (n < 0 || n >= g.noffers) return;
    int it = g.offers[n];
    lj_pick(&g, n); choice = 0; owed = 0;
    say("lantern: took ", it);
}
static void pause(void) {
    g.state = LJ_PAUSED;
    say("lantern: paused x ", (int)g.x); say("lantern: paused y ", (int)g.y);
}
static void home(void) { g.state = LJ_TITLE; note[0] = 0; say("lantern: title coins ", coins); }
static void buy(int p) {
    if (perk[p] >= PERK_TOP) return;
    if (coins < perk_cost(perk[p])) { put(note, 0, "Not enough coins yet."); return; }
    coins -= perk_cost(perk[p]); perk[p]++; note[0] = 0; store(); say("lantern: bought ", p * 10 + perk[p]);
}
static int key(int k) {   /* 0 when it did nothing */
    int enter = k == '\n' || k == JT_KEY_ENTER, up = k == JT_KEY_UP || k == 'w', down = k == JT_KEY_DOWN || k == 's', left = k == JT_KEY_LEFT || k == 'a', right = k == JT_KEY_RIGHT || k == 'd';
    switch (g.state) {
    case LJ_TITLE:
        if (k >= '1' && k < '1' + HEROES) { if (open_hero(k - '1')) { hero = k - '1'; note[0] = 0; store(); say("lantern: hero ", hero); } }
        else if (k >= '6' && k < '6' + PERKS) buy(k - '6');
        else if (up || down) { int n = hero; do n = (n + (down ? 1 : HEROES - 1)) % HEROES; while (!open_hero(n)); hero = n; store(); say("lantern: hero ", hero); }
        else if (k == '\t') { int n = (field + 1) % 3; field = open_field(n) ? n : 0; note[0] = 0; store(); }
        else if (enter || k == ' ') begin();
        else return 0;
        return 1;
    case LJ_PLAYING:
        if (k == 'p' || k == JT_KEY_ESC) pause();
        else if (up || down || left || right) { tap_x = right - left; tap_y = down - up; tap_t = 0.15f; going = 0; }
        else return 0;
        return 1;
    case LJ_PAUSED:
        if (k == 'p' || k == ' ' || k == JT_KEY_ESC) { g.state = LJ_PLAYING; owed = 0; }
        else if (k == 'q') home();
        else return 0;
        return 1;
    case LJ_LEVEL_UP:
        if (k >= '1' && k <= '3') take(k - '1');
        else if (up) choice = (choice + g.noffers - 1) % g.noffers;
        else if (down) choice = (choice + 1) % g.noffers;
        else if (enter) take(choice);
        else return 0;
        return 1;
    case LJ_DEAD:
        if (enter) begin(); else if (k == JT_KEY_ESC) home(); else return 0;
        return 1;
    default:   /* won */
        if (enter) { lj_stay(&g); owed = 0; } else if (k == JT_KEY_ESC) home(); else return 0;
        return 1;
    }
}
static int click(int x, int y) {
    if (g.state == LJ_PLAYING) { goal_x = g.x + (x - (int)win.width / 2) / zoom; goal_y = g.y + (y - (int)win.height / 2) / zoom; going = 1; tap_t = 0; return 1; }
    if (g.state == LJ_PAUSED) { g.state = LJ_PLAYING; owed = 0; return 1; }
    if (g.state == LJ_LEVEL_UP) { int at = y - ((int)win.height / 2 - 90 + 36); if (at >= 0 && at / 46 < g.noffers) { take(at / 46); return 1; } return 0; }
    if (g.state == LJ_TITLE) {
        int at = y - 60;
        if (at >= 0 && at < HEROES * 24) return key('1' + at / 24);
        at -= HEROES * 24 + 8;
        if (at >= 0 && at < PERKS * 22) return key('6' + at / 22);
        return y > (int)win.height - 30 ? key('\n') : 0;
    }
    return 0;
}
static void fit(void) {
    zoom = (float)win.width / 1100; if (zoom < 0.45f) zoom = 0.45f;
    g.view_w = win.width / zoom; g.view_h = win.height / zoom;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "lantern: no window\n", 19); jt_exit(1); }
    load(); fit(); g.state = LJ_TITLE; say("lantern: title coins ", coins); draw();
    unsigned flags = JT_POLL_PRESENT, last = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags), dirty = 0;
        flags = 0;
        if (r == 1) {
            if (jt_window_resized(&ev, &win)) { fit(); dirty = 1; }
            else if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; dirty = click(ev.a, ev.b); }
            else if (ev.kind == JT_EV_KEY) {
                if (ev.a == JT_KEY_ESC && g.state == LJ_TITLE) break;
                dirty = key(ev.a) && g.state != LJ_PLAYING;   /* a running night draws itself on the next step */
            }
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t != last) { if (g.state == LJ_PLAYING && run(t - last)) dirty = 1; last = t; }   /* time runs even while events arrive */
        if (dirty) { draw(); flags = JT_POLL_PRESENT; } else if (r != 1) jt_sched_yield();
    }
    jt_write(1, "lantern: closed\n", 16);
    jt_exit(0);
}
