/* lantern_sim.h, 30.58.0: Lantern Jack's whole game with no drawing, so it can be played on the Mac by a check.
 *
 * Ported from Joshua's Lantern Jack (nulljosh/lantern-jack, scripts/sim.gd and rules.gd): three fields, five heroes, fourteen things to
 * take, evolutions, three bosses at ten minutes. Same numbers, same order of work each step; the world is in the game's own pixels.
 * Same seed and same steering give the same run. Fixed arrays, nothing allocated. ponytail: monsters are kept apart by looking at every
 * pair (300 at most, 45,000 looks a step); the Godot game keeps a grid, which is the upgrade if a full crowd is ever slow. */
#ifndef LANTERN_SIM_H
#define LANTERN_SIM_H
#include "libjt/maths.h"

#define LJ_COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define TAU_ 6.2831853f
#define RUN_LENGTH 600.0f
#define ENEMY_CAP 300
#define SHOT_CAP 256
#define HITS 16      /* who a shot has already struck: the last sixteen */
#define GEM_CAP 401  /* past 400 on the ground, new XP folds into the last one */
#define EMBER_CAP 128
#define FUSE 0.55f
#define CHARGE 520.0f
#define WARNING 0.75f
#define ROOT_WAIT 0.8f
#define ROOT_UP 0.5f
#define ROOT_REACH 34.0f

enum { LJ_TITLE, LJ_PLAYING, LJ_LEVEL_UP, LJ_PAUSED, LJ_DEAD, LJ_WON };
enum { BOLT, BLADES, AURA, NOVA, MIGHT, HASTE, BOOTS, HEART, BOOMERANG, FLARE, BELL, BUCKLE, WICK, MAGNET, ITEMS };
static const char *const item_name[ITEMS] = {"Bolt", "Blades", "Aura", "Nova", "Might", "Haste", "Boots", "Heart", "Boomerang", "Flare", "Bell", "Buckle", "Wick", "Magnet"};
static const char *const item_grown[ITEMS] = {"Storm", "Halo", "Blight", "Sunburst", "", "", "", "", "Comet", "Wildfire", "Curfew", "", "", ""};
static const char *const item_says[ITEMS] = {"Fires at the closest enemy", "Blades circle around you", "Burns anything near you", "Bursts in every direction",
    "+15% damage", "Weapons fire 8% faster", "Move 8% faster", "+20 health, slow healing", "Flies out and back, cutting both ways", "Lands on the crowd and bursts",
    "Rings out and shoves everyone back", "Everything hurts you 8% less", "Aura and bursts reach 10% further", "Pick up gems from further"};
static const char *const item_grows[ITEMS] = {"Five at once, straight through", "Ten blades, further out", "Twice as wide, and kills heal you", "Thirty sparks that pass through",
    "", "", "", "", "Six at once, all the way round", "Five bursts, far wider", "A huge toll that leaves them dazed", "", "", ""};
static const signed char item_partner[ITEMS] = {HASTE, BOOTS, HEART, MIGHT, -1, -1, -1, -1, MAGNET, WICK, BUCKLE, -1, -1, -1};

enum { BAT, GHOUL, BONES, BRUTE, ELITE, WARDEN, CROAKER, WISP, MUDLING, MUDLET, SNAG, TOAD, FERRYMAN, WINDFALL, WASP, BUSHEL, ROOTLING, QUEEN, OLDTREE, KINDS };
enum { WALK, HOP, WEAVE };
struct lj_kind { float hp, speed, dmg, radius; int xp, gait, tier; unsigned color; };   /* tier: 0 crowd, 1 drops a chest, 2 boss */
static const struct lj_kind lj_kinds[KINDS] = {
    {8, 95, 5, 13, 1, WALK, 0, 0x6C5B8E}, {18, 62, 8, 15, 1, WALK, 0, 0x8FA88A}, {32, 80, 10, 15, 2, WALK, 0, 0xD8D2C0}, {110, 58, 18, 24, 6, WALK, 0, 0x8A5A44},
    {700, 78, 25, 44, 30, WALK, 1, 0xE8862E}, {2000, 115, 35, 62, 0, WALK, 2, 0x3D5A80}, {7, 78, 5, 14, 1, HOP, 0, 0x5C9A4B}, {13, 74, 6, 13, 1, WEAVE, 0, 0x9FD8E8},
    {36, 64, 10, 18, 2, WALK, 0, 0x7A6248}, {9, 105, 5, 10, 1, WALK, 0, 0x8E7658}, {135, 50, 20, 24, 6, WALK, 0, 0x4E6B45}, {760, 92, 26, 46, 30, HOP, 1, 0x3F8F5A},
    {2300, 108, 35, 66, 0, WALK, 2, 0x2F6F7E}, {9, 74, 6, 14, 1, WALK, 0, 0xC8553D}, {8, 88, 5, 13, 1, WEAVE, 0, 0xE8B22E}, {40, 62, 10, 18, 2, WALK, 0, 0xA9653A},
    {145, 48, 20, 26, 6, WALK, 0, 0x7B5A38}, {800, 86, 26, 46, 30, WEAVE, 1, 0xF0A020}, {2600, 62, 35, 68, 0, WALK, 2, 0x5A4A2E}};

enum { P_CHARGE = 1, P_RING, P_SPIRAL, P_DRAG, P_CALL, P_ROOTS };
struct lj_field { const char *name, *boss_name; float tough; int cast[4], flock, elite, boss, help, plans[5], np; unsigned ground, tuft; };
static const struct lj_field lj_fields[3] = {
    {"The Field", "The Warden", 1.0f, {BAT, GHOUL, BONES, BRUTE}, BAT, ELITE, WARDEN, BONES, {P_CHARGE, P_RING, P_CALL}, 3, 0x1F2B1E, 0x35482F},
    {"The Marsh", "The Ferryman", 1.12f, {CROAKER, WISP, MUDLING, SNAG}, WISP, TOAD, FERRYMAN, CROAKER, {P_CHARGE, P_SPIRAL, P_DRAG, P_CALL}, 4, 0x17262A, 0x2B4447},
    {"The Orchard", "The Old Tree", 1.2f, {WINDFALL, WASP, BUSHEL, ROOTLING}, WASP, QUEEN, OLDTREE, WINDFALL, {P_ROOTS, P_RING, P_ROOTS, P_CALL, P_SPIRAL}, 5, 0x2A231A, 0x4A3D28}};

#define HEROES 5
static const char *const hero_name[HEROES] = {"Mage", "Knight", "Witch", "Ranger", "Monk"};
static const int hero_item[HEROES] = {BOLT, BLADES, AURA, BOOMERANG, BELL};
static const int hero_at[HEROES] = {0, 0, 0, 300, 480};   /* the best time, in seconds, that brings each along */

enum { PERK_HEALTH, PERK_DAMAGE, PERK_SPEED, PERK_GREED, PERKS };
static const char *const perk_name[PERKS] = {"Health +10", "Damage +5%", "Speed +3%", "Coins +20%"};
#define PERK_TOP 5
static int perk_cost(int level) { return 40 * (level + 1); }

enum { PICK_HEART, PICK_MAGNET, PICK_BOMB, PICK_CHEST, PICK_KEEPSAKE };

struct lj_enemy { float x, y, hp, px, py, dx, dy, bite, blade_cd, flash, daze; int kind, id, toll; };
struct lj_shot { float x, y, vx, vy, dmg, life; int pierce, art, home, nhit; int hit[HITS]; };   /* art: 0 bolt, 1 spark, 2 boomerang */
struct lj_gem { float x, y; int xp, pulled; };
struct lj_pickup { float x, y; int kind; };
struct lj_keg { float x, y, fuse; };
struct lj_ember { float x, y, vx, vy, life; };
struct lj_flare { float x, y, wait; };
struct lj_toll { float r, top, dmg, daze; int serial; };
struct lj_root { float x, y, wait, up; };

struct lj {
    unsigned seed;
    int state, hero, field, dawns, perks[PERKS];
    float view_w, view_h;   /* the world the window shows */
    float x, y, dir_x, dir_y, hp, t;
    int facing, kills, level, xp, pending, coins, levels[ITEMS], offers[3], noffers;
    int n_enemies, n_shots, n_gems, n_pickups, n_kegs, n_embers, n_flares, n_tolls, n_roots;
    struct lj_enemy enemies[ENEMY_CAP];
    struct lj_shot shots[SHOT_CAP];
    struct lj_gem gems[GEM_CAP];
    struct lj_pickup pickups[12];
    struct lj_keg kegs[6];
    struct lj_ember embers[EMBER_CAP];
    struct lj_flare flares[24];
    struct lj_toll tolls[4];
    struct lj_root roots[24];
    int split[ENEMY_CAP]; float split_x[ENEMY_CAP], split_y[ENEMY_CAP];   /* who breaks in two this step */
    int boss;   /* the boss's id, 0 none */
    int plan, elites, made, tolled;
    float plan_t, plan_x, plan_y, rush, rest, spiral, drag, grasp, keg_cd, keepsake_at, spin;
    float spawn_cd, bolt_cd, nova_cd, aura_cd, boomerang_cd, flare_cd, pickup_cd, swarm_cd, bell_cd;
};

/* ---- small sums ---- */
static float lj_abs(float v) { return v < 0 ? -v : v; }
static float lj_sqrt(float v) { return __builtin_sqrtf(v); }
static float lj_sin(float a) { return (float)m_sin((double)a); }
static float lj_cos(float a) { return (float)m_cos((double)a); }
static float lj_len(float x, float y) { return lj_sqrt(x * x + y * y); }
static unsigned lj_rand(struct lj *g) { unsigned s = g->seed; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return g->seed = s; }
static float lj_randf(struct lj *g) { return (float)(lj_rand(g) >> 8) / 16777216.0f; }
static float lj_range(struct lj *g, float a, float b) { return a + (b - a) * lj_randf(g); }
static float lj_angle(struct lj *g) { return lj_randf(g) * TAU_; }

/* ---- what the hero has ---- */
static int lv(const struct lj *g, int i) { return g->levels[i]; }
static float max_hp(const struct lj *g) { return 100.0f + 20.0f * lv(g, HEART) + 10.0f * g->perks[PERK_HEALTH]; }
static float might(const struct lj *g) { return (1 + 0.15f * lv(g, MIGHT)) * (1 + 0.05f * g->perks[PERK_DAMAGE]); }
static float rate(float base, int n) { float v = 1; while (n--) v *= base; return v; }
static float haste(const struct lj *g) { return rate(0.92f, lv(g, HASTE)); }
static float guard(const struct lj *g) { return rate(0.92f, lv(g, BUCKLE)); }
static float walk_speed(const struct lj *g) { return 165 * (1 + 0.08f * lv(g, BOOTS) + 0.03f * g->perks[PERK_SPEED]); }
static float reach(const struct lj *g) { return 70 * (1 + 0.4f * lv(g, MAGNET)); }
static int xp_needed(const struct lj *g) { return 5 + (g->level - 1) * 9; }
static float size_up(const struct lj *g) { return 1 + 0.1f * lv(g, WICK); }
static float aura_radius(const struct lj *g) { return (lv(g, AURA) == 6 ? 180.0f : 60.0f + 12 * lv(g, AURA)) * size_up(g); }
static float spawn_radius(const struct lj *g) { return lj_len(g->view_w, g->view_h) / 2 + 60; }
static int blade_count(const struct lj *g) { int o = lv(g, BLADES); return o == 0 ? 0 : o == 6 ? 10 : o + 1; }
static float blade_ring(const struct lj *g) { return lv(g, BLADES) == 6 ? 125.0f : 85.0f; }
static void blade_pos(const struct lj *g, int i, float *x, float *y) { float a = g->spin + (float)i / blade_count(g) * TAU_; *x = g->x + lj_cos(a) * blade_ring(g); *y = g->y + lj_sin(a) * blade_ring(g); }

static void lj_start(struct lj *g, unsigned seed) {   /* hero, field, perks and the view are set by the caller and stay */
    int hero = g->hero, field = g->field, perks[PERKS]; float w = g->view_w, h = g->view_h;
    for (int i = 0; i < PERKS; i++) perks[i] = g->perks[i];
    for (unsigned char *p = (unsigned char *)g, *e = p + sizeof *g; p < e; p++) *p = 0;
    g->hero = hero; g->field = field; g->view_w = w; g->view_h = h;
    for (int i = 0; i < PERKS; i++) g->perks[i] = perks[i];
    g->seed = seed ? seed : 1;
    g->facing = 1; g->level = 1; g->levels[hero_item[hero]] = 1;
    g->hp = max_hp(g);
    g->keg_cd = 18; g->keepsake_at = lj_range(g, 90, 300); g->rest = 3; g->pickup_cd = 12; g->swarm_cd = 60;
    g->state = LJ_PLAYING;
}

static struct lj_enemy *lj_add(struct lj *g, int kind) {
    if (g->n_enemies >= ENEMY_CAP) return 0;
    struct lj_enemy *e = &g->enemies[g->n_enemies++];
    for (unsigned char *p = (unsigned char *)e, *end = p + sizeof *e; p < end; p++) *p = 0;
    float a = lj_angle(g), r = spawn_radius(g);
    e->id = ++g->made; e->kind = kind;
    e->x = g->x + lj_cos(a) * r; e->y = g->y + lj_sin(a) * r;
    e->hp = lj_kinds[kind].hp * lj_fields[g->field].tough * (1 + g->t / 150 + g->t * g->t / 90000);
    return e;
}
static struct lj_enemy *lj_boss(struct lj *g) {
    if (g->boss) for (int i = 0; i < g->n_enemies; i++) if (g->enemies[i].id == g->boss) return &g->enemies[i];
    return 0;
}
static void lj_drop(struct lj *g, int kind, float x, float y) {
    if (g->n_pickups >= LJ_COUNT(g->pickups)) return;
    struct lj_pickup *p = &g->pickups[g->n_pickups++]; p->kind = kind; p->x = x; p->y = y;
}
static void lj_around(struct lj *g, float near, float far, float *x, float *y) { float a = lj_angle(g), r = lj_range(g, near, far); *x = g->x + lj_cos(a) * r; *y = g->y + lj_sin(a) * r; }

/* Keeps a minimum crowd on screen that rises with the clock, so a strong build earns more XP, not a quiet field. */
static void lj_spawn(struct lj *g, float dt) {
    const struct lj_field *f = &lj_fields[g->field];
    float x, y;
    if (!g->boss && g->t >= RUN_LENGTH + g->dawns * 180) {
        if (g->n_enemies >= ENEMY_CAP) g->n_enemies = ENEMY_CAP - 1;   /* the boss always gets a place */
        struct lj_enemy *b = lj_add(g, f->boss); if (b) g->boss = b->id;
    }
    if (g->elites < (int)(g->t / 120) && !g->boss) { g->elites++; lj_add(g, f->elite); }
    g->pickup_cd -= dt; g->swarm_cd -= dt;
    if (g->pickup_cd <= 0 && g->n_pickups < 6) { g->pickup_cd = 20; int what = (int)(lj_rand(g) % 3); lj_around(g, 220, 380, &x, &y); lj_drop(g, what, x, y); }
    g->keg_cd -= dt;
    if (g->keg_cd <= 0 && g->n_kegs < 4) { g->keg_cd = 22; struct lj_keg *k = &g->kegs[g->n_kegs++]; lj_around(g, 240, 420, &k->x, &k->y); k->fuse = -1; }
    if (g->keepsake_at > 0 && g->t >= g->keepsake_at) { g->keepsake_at = 0; lj_around(g, 320, 320, &x, &y); lj_drop(g, PICK_KEEPSAKE, x, y); }
    int flock = 16 + (int)(g->t / 25);
    if (g->swarm_cd <= 0 && g->n_enemies + flock <= ENEMY_CAP) {
        g->swarm_cd = 35;
        float a = lj_angle(g), r = spawn_radius(g);
        for (int i = 0; i < flock; i++) {
            struct lj_enemy *e = lj_add(g, f->flock); if (!e) break;
            float b = lj_angle(g), d = lj_range(g, 0, 130);
            e->x = g->x + lj_cos(a) * r + lj_cos(b) * d; e->y = g->y + lj_sin(a) * r + lj_sin(b) * d;
            e->dx = -lj_cos(a) * 240; e->dy = -lj_sin(a) * 240;
        }
    }
    g->spawn_cd -= dt;
    if (g->spawn_cd > 0) return;
    g->spawn_cd = 0.3f;
    int want = 10 + (int)(g->t * 0.42f); if (want > ENEMY_CAP) want = ENEMY_CAP;
    float m = g->t / 60;
    int more = want - g->n_enemies, most = 2 + (int)(g->t / 45); if (more > most) more = most;
    for (int i = 0; i < more; i++) {
        float r = lj_randf(g);
        lj_add(g, f->cast[m > 4 && r < 0.12f ? 3 : m > 2.5f && r < 0.45f ? 2 : m > 0.8f && r < 0.75f ? 1 : 0]);
    }
}

static void lj_apart(struct lj_enemy *a, struct lj_enemy *b) {
    float ra = lj_kinds[a->kind].radius, rb = lj_kinds[b->kind].radius, r = (ra + rb) * 0.8f;
    float gx = a->x - b->x, gy = a->y - b->y;
    if (lj_abs(gx) > r || lj_abs(gy) > r) return;
    float d = lj_len(gx, gy);
    if (d < r && d > 0.01f) {
        float k = (r - d) * 0.25f / d, share = ra / (ra + rb);
        a->x += gx * (k * (1 - share)); a->y += gy * (k * (1 - share));
        b->x -= gx * (k * share); b->y -= gy * (k * share);
    }
}

static void lj_move_enemies(struct lj *g, float dt) {
    float far = spawn_radius(g) * 1.35f, hurry = 1 + g->t / 1500, shield = guard(g);
    for (int i = 0; i < g->n_enemies; i++) {
        struct lj_enemy *a = &g->enemies[i];
        const struct lj_kind *k = &lj_kinds[a->kind];
        int boss = a->id == g->boss;
        for (int j = 0; j < i; j++) lj_apart(a, &g->enemies[j]);
        float tx = g->x - a->x, ty = g->y - a->y, d = lj_len(tx, ty);
        if (d > far) {
            float an = lj_angle(g), r = spawn_radius(g);
            a->x = g->x + lj_cos(an) * r; a->y = g->y + lj_sin(an) * r; a->dx = a->dy = 0;
            continue;
        }
        float gx = a->dx, gy = a->dy;
        if (boss && (g->plan || g->rush > 0)) { gx = g->rush > 0 ? g->plan_x * CHARGE : 0; gy = g->rush > 0 ? g->plan_y * CHARGE : 0; }
        else if (gx == 0 && gy == 0 && d > 0) {
            float s = k->speed * hurry / d; gx = tx * s; gy = ty * s;
            if (k->gait == HOP) { float beat = g->t * 1.25f + a->id * 0.37f; beat -= (float)(int)beat; float m = beat < 0.42f ? 2.3f : 0.05f; gx *= m; gy *= m; }
            else if (k->gait == WEAVE) { float w = lj_sin(g->t * 3.2f + a->id) * 0.9f, ox = gy, oy = -gx; gx += ox * w; gy += oy * w; }
        }
        if (a->daze > 0 && !boss) { a->daze -= dt; gx *= 0.25f; gy *= 0.25f; }
        a->x += (gx + a->px) * dt; a->y += (gy + a->py) * dt;
        float slow = 1 - 9 * dt; if (slow < 0) slow = 0; a->px *= slow; a->py *= slow;
        a->bite -= dt; a->blade_cd -= dt; a->flash -= dt;
        if (d < k->radius + 12 && a->bite <= 0) { a->bite = 0.6f; g->hp -= k->dmg * shield; }
    }
}

static void lj_hurt(struct lj *g, struct lj_enemy *e, float d, float fx, float fy, float push) {
    float r = lj_kinds[e->kind].radius;
    e->hp -= d * might(g);
    if (r < 40 || e->flash < -0.18f) e->flash = 0.08f;
    float ax = e->x - fx, ay = e->y - fy, l = lj_len(ax, ay);
    if (l > 0) { e->px += ax / l * (push * 14 / r); e->py += ay / l * (push * 14 / r); }
}

static void lj_ember_out(struct lj *g, const struct lj_enemy *b, float a, float speed) {
    if (g->n_embers >= EMBER_CAP) return;
    struct lj_ember *e = &g->embers[g->n_embers++]; e->x = b->x; e->y = b->y; e->vx = lj_cos(a) * speed; e->vy = lj_sin(a) * speed; e->life = 5;
}
static float lj_boss_full(const struct lj *g) {
    float born = RUN_LENGTH + g->dawns * 180;
    return lj_kinds[lj_fields[g->field].boss].hp * lj_fields[g->field].tough * (1 + born / 150 + born * born / 90000);
}

/* The boss of the field. Stops, shows what is coming, then does it. Under half health it rests less. */
static void lj_boss_turn(struct lj *g, float dt) {
    int n = 0;
    for (int i = 0; i < g->n_embers; i++) {
        struct lj_ember e = g->embers[i];
        e.x += e.vx * dt; e.y += e.vy * dt; e.life -= dt;
        if (lj_len(e.x - g->x, e.y - g->y) < 20) { e.life = 0; g->hp -= 14 * guard(g); }
        if (e.life > 0) g->embers[n++] = e;
    }
    g->n_embers = n; n = 0;
    for (int i = 0; i < g->n_roots; i++) {
        struct lj_root r = g->roots[i];
        if (r.wait > 0) { r.wait -= dt; if (r.wait <= 0 && lj_len(r.x - g->x, r.y - g->y) < ROOT_REACH + 10) g->hp -= 18 * guard(g); }
        else r.up += dt;
        if (r.up < ROOT_UP) g->roots[n++] = r;
    }
    g->n_roots = n;
    struct lj_enemy *b = lj_boss(g);
    if (!b) return;
    if (g->grasp > 0) {
        int beat = (int)(g->grasp / 0.32f);
        g->grasp -= dt;
        if ((int)(g->grasp / 0.32f) != beat && g->n_roots < LJ_COUNT(g->roots)) {   /* where you are heading */
            struct lj_root *r = &g->roots[g->n_roots++];
            float ahead = walk_speed(g) * ROOT_WAIT * lj_range(g, 0.2f, 1.0f), a = lj_angle(g), off = lj_range(g, 0, 40);
            r->x = g->x + g->dir_x * ahead + lj_cos(a) * off; r->y = g->y + g->dir_y * ahead + lj_sin(a) * off; r->wait = ROOT_WAIT; r->up = 0;
        }
    }
    if (g->drag > 0) {
        g->drag -= dt;
        float ax = b->x - g->x, ay = b->y - g->y, l = lj_len(ax, ay), step = 125 * dt;
        if (l > step) { g->x += ax / l * step; g->y += ay / l * step; }
    }
    if (g->spiral > 0) {
        int was = (int)(g->spiral * 14);
        g->spiral -= dt;
        if ((int)(g->spiral * 14) != was) for (int arm = 0; arm < 3; arm++) lj_ember_out(g, b, g->spiral * 3.4f + arm / 3.0f * TAU_, 170);
    }
    g->rush -= dt;
    if (g->rush > 0) return;
    if (!g->plan) {
        g->rest -= dt;
        if (g->rest <= 0) {
            const struct lj_field *f = &lj_fields[g->field];
            g->plan = f->plans[lj_rand(g) % f->np];
            g->plan_t = WARNING;
            float ax = g->x - b->x, ay = g->y - b->y, l = lj_len(ax, ay);
            g->plan_x = l > 0 ? ax / l : 1; g->plan_y = l > 0 ? ay / l : 0;
        }
        return;
    }
    g->plan_t -= dt;
    if (g->plan_t > 0) return;
    if (g->plan == P_CHARGE) g->rush = 0.75f;
    else if (g->plan == P_RING) { float off = lj_randf(g); for (int i = 0; i < 16; i++) lj_ember_out(g, b, (i + off) / 16 * TAU_, 190); }
    else if (g->plan == P_SPIRAL) g->spiral = 1.8f;
    else if (g->plan == P_ROOTS) g->grasp = 2.9f;
    else if (g->plan == P_DRAG) g->drag = 1.7f;
    else {
        float bx = b->x, by = b->y;
        for (int i = 0; i < 10; i++) { struct lj_enemy *e = lj_add(g, lj_fields[g->field].help); if (!e) break; e->x = bx + lj_cos(i / 10.0f * TAU_) * 95; e->y = by + lj_sin(i / 10.0f * TAU_) * 95; }
        b = lj_boss(g); if (!b) return;
    }
    g->plan = 0;
    g->rest = b->hp < lj_boss_full(g) / 2 ? 2.6f : 4.2f;
}

/* ---- weapons ---- */
static struct lj_shot *lj_shoot(struct lj *g, int art, float a, float speed, float dmg, int pierce) {
    if (g->n_shots >= SHOT_CAP) return 0;
    struct lj_shot *s = &g->shots[g->n_shots++];
    s->x = g->x; s->y = g->y; s->vx = lj_cos(a) * speed; s->vy = lj_sin(a) * speed; s->dmg = dmg; s->pierce = pierce; s->art = art; s->life = 1.6f; s->home = 0; s->nhit = 0;
    return s;
}
static int lj_nearest(struct lj *g, int want, int *out) {   /* the closest `want`, nearest first, inside the spawn ring */
    float dist[24], edge = spawn_radius(g) * spawn_radius(g); int n = 0;
    for (int i = 0; i < g->n_enemies; i++) {
        float dx = g->enemies[i].x - g->x, dy = g->enemies[i].y - g->y, d = dx * dx + dy * dy;
        if (d >= edge || (n == want && d >= dist[n - 1])) continue;
        int at = n < want ? n++ : want - 1;
        while (at > 0 && dist[at - 1] > d) { dist[at] = dist[at - 1]; out[at] = out[at - 1]; at--; }
        dist[at] = d; out[at] = i;
    }
    return n;
}
static float lj_toward(const struct lj *g, const struct lj_enemy *e) { return (float)m_atan2((double)(e->y - g->y), (double)(e->x - g->x)); }

static void lj_fire(struct lj *g, float dt) {
    int b = lv(g, BOLT), n = lv(g, NOVA), a = lv(g, AURA), o = lv(g, BLADES), m = lv(g, BOOMERANG), fl = lv(g, FLARE), bl = lv(g, BELL);
    int near[24];
    g->bolt_cd -= dt; g->nova_cd -= dt; g->aura_cd -= dt; g->boomerang_cd -= dt; g->flare_cd -= dt; g->bell_cd -= dt;
    if (b > 0 && g->bolt_cd <= 0 && g->n_enemies) {
        g->bolt_cd = (b == 6 ? 0.4f : 0.75f) * haste(g);
        int got = lj_nearest(g, b == 6 ? 5 : (b + 1) / 2, near);
        for (int i = 0; i < got; i++) lj_shoot(g, 0, lj_toward(g, &g->enemies[near[i]]), 480, 9 + 4 * b, b == 6 ? 8 : b / 2);
    }
    if (n > 0 && g->nova_cd <= 0) {
        g->nova_cd = 2.4f * haste(g);
        int count = n == 6 ? 30 : 6 + 2 * n; float off = lj_randf(g);
        for (int i = 0; i < count; i++) lj_shoot(g, 1, (i + off) / count * TAU_, 300, 8 + 4 * n, n == 6 ? 6 : 1);
    }
    if (a > 0 && g->aura_cd <= 0) {
        g->aura_cd = 0.4f * haste(g);
        float r = aura_radius(g);
        for (int i = 0; i < g->n_enemies; i++) {
            struct lj_enemy *e = &g->enemies[i];
            if (lj_len(e->x - g->x, e->y - g->y) < r + lj_kinds[e->kind].radius) {
                lj_hurt(g, e, 2 + 2 * a, g->x, g->y, 25);
                if (a == 6 && e->hp <= 0) { g->hp += 0.4f; if (g->hp > max_hp(g)) g->hp = max_hp(g); }
            }
        }
    }
    if (m > 0 && g->boomerang_cd <= 0 && g->n_enemies && lj_nearest(g, 1, near)) {
        g->boomerang_cd = (m == 6 ? 0.95f : 1.1f) * haste(g);
        int count = m == 6 ? 6 : 1 + m / 2; float aim = lj_toward(g, &g->enemies[near[0]]);
        for (int i = 0; i < count; i++) {
            float an = aim + (m == 6 ? i / 6.0f * TAU_ : (i - (count - 1) / 2.0f) * 0.5f);
            struct lj_shot *s = lj_shoot(g, 2, an, 430, 13 + 6 * m, 9999); if (s) s->life = 6;
        }
    }
    if (fl > 0 && g->flare_cd <= 0 && g->n_enemies) {
        g->flare_cd = 2.3f * haste(g);
        int got = lj_nearest(g, 24, near), count = fl == 6 ? 5 : 1 + fl / 2; if (count > got) count = got;
        for (int i = 0; i < count && g->n_flares < LJ_COUNT(g->flares); i++) {
            const struct lj_enemy *e = &g->enemies[near[lj_rand(g) % got]];
            struct lj_flare *f = &g->flares[g->n_flares++]; f->x = e->x; f->y = e->y; f->wait = FUSE;
        }
    }
    int keep = 0;
    for (int i = 0; i < g->n_flares; i++) {
        struct lj_flare f = g->flares[i];
        f.wait -= dt;
        if (f.wait <= 0) {
            float r = (fl == 6 ? 105.0f : 58.0f + 5 * fl) * size_up(g);
            for (int j = 0; j < g->n_enemies; j++) { struct lj_enemy *e = &g->enemies[j]; if (lj_len(e->x - f.x, e->y - f.y) < r + lj_kinds[e->kind].radius) lj_hurt(g, e, 14 + 7 * fl, f.x, f.y, 90); }
        } else g->flares[keep++] = f;
    }
    g->n_flares = keep;
    if (bl > 0 && g->bell_cd <= 0 && g->n_tolls < LJ_COUNT(g->tolls)) {
        g->bell_cd = (bl == 6 ? 1.7f : 1.9f) * haste(g);
        struct lj_toll *t = &g->tolls[g->n_tolls++];
        t->r = 0; t->top = (bl == 6 ? 240.0f : 100.0f + 14 * bl) * size_up(g); t->dmg = 11 + 7 * bl; t->daze = bl == 6 ? 1.4f : 0; t->serial = ++g->tolled;
    }
    keep = 0;
    for (int i = 0; i < g->n_tolls; i++) {
        struct lj_toll t = g->tolls[i];
        t.r += 430 * dt;
        for (int j = 0; j < g->n_enemies; j++) {
            struct lj_enemy *e = &g->enemies[j];
            if (e->toll >= t.serial || lj_len(e->x - g->x, e->y - g->y) > t.r + lj_kinds[e->kind].radius) continue;
            e->toll = t.serial;
            if (e->daze < t.daze) e->daze = t.daze;
            lj_hurt(g, e, t.dmg, g->x, g->y, 230);
        }
        if (t.r < t.top) g->tolls[keep++] = t;
    }
    g->n_tolls = keep;
    if (o > 0) {
        g->spin += 3.2f / haste(g) * dt;
        float ring = blade_ring(g), bx[10], by[10]; int count = blade_count(g);
        for (int i = 0; i < count; i++) blade_pos(g, i, &bx[i], &by[i]);
        for (int j = 0; j < g->n_enemies; j++) {
            struct lj_enemy *e = &g->enemies[j];
            if (e->blade_cd > 0) continue;
            float touch = lj_kinds[e->kind].radius + 14;
            if (lj_abs(lj_len(e->x - g->x, e->y - g->y) - ring) >= touch) continue;
            for (int i = 0; i < count; i++) if (lj_len(e->x - bx[i], e->y - by[i]) < touch) { e->blade_cd = 0.35f; lj_hurt(g, e, 8 + 4 * o, g->x, g->y, 130); break; }
        }
    }
}

static void lj_kegs(struct lj *g, float dt) {
    for (int i = 0; i < g->n_kegs; i++) {
        struct lj_keg *k = &g->kegs[i];
        if (lj_len(k->x - g->x, k->y - g->y) > spawn_radius(g) * 1.6f) lj_around(g, 300, 460, &k->x, &k->y);
        if (k->fuse < 0) {
            for (int j = 0; j < g->n_shots; j++) if (lj_len(g->shots[j].x - k->x, g->shots[j].y - k->y) < 24) k->fuse = 0;
            for (int j = 0; j < blade_count(g); j++) { float x, y; blade_pos(g, j, &x, &y); if (lj_len(x - k->x, y - k->y) < 26) k->fuse = 0; }
            if (k->fuse < 0 && lj_len(k->x - g->x, k->y - g->y) < 30) k->fuse = 0.9f;
        } else if (k->fuse > 0) { k->fuse -= dt; if (k->fuse < 0) k->fuse = 0; }
        if (k->fuse == 0) {
            for (int j = 0; j < g->n_enemies; j++) { struct lj_enemy *e = &g->enemies[j]; if (e->hp > 0 && lj_len(e->x - k->x, e->y - k->y) < 150 + lj_kinds[e->kind].radius) lj_hurt(g, e, 60 + g->t * 0.4f, k->x, k->y, 220); }
            for (int j = 0; j < g->n_kegs; j++) if (j != i && g->kegs[j].fuse < 0 && lj_len(g->kegs[j].x - k->x, g->kegs[j].y - k->y) < 150) g->kegs[j].fuse = 0.12f;   /* one sets off the next */
        }
    }
    int n = 0;
    for (int i = 0; i < g->n_kegs; i++) if (g->kegs[i].fuse != 0) g->kegs[n++] = g->kegs[i];
    g->n_kegs = n;
}

static void lj_strike(struct lj *g, struct lj_shot *s, struct lj_enemy *e) {
    if (e->hp <= 0 || s->pierce < 0) return;
    float r = lj_kinds[e->kind].radius + 7, dx = e->x - s->x, dy = e->y - s->y;
    if (lj_abs(dx) >= r || lj_abs(dy) >= r || dx * dx + dy * dy >= r * r) return;
    int held = s->nhit < HITS ? s->nhit : HITS;
    for (int i = 0; i < held; i++) if (s->hit[i] == e->id) return;
    s->hit[s->nhit++ % HITS] = e->id;
    lj_hurt(g, e, s->dmg, s->x - s->vx * 0.05f, s->y - s->vy * 0.05f, 90);
    if (--s->pierce < 0) s->life = 0;
}
static void lj_move_shots(struct lj *g, float dt) {
    int keep = 0;
    for (int i = 0; i < g->n_shots; i++) {
        struct lj_shot s = g->shots[i];
        if (s.art == 2) {   /* slows, turns, then heads for wherever you are now; a second pass can hit the same one */
            float v = lj_len(s.vx, s.vy);
            if (!s.home) {
                float less = v - 760 * dt;
                if (less <= 0) { s.vx = s.vy = 0; s.home = 1; s.nhit = 0; } else { s.vx *= less / v; s.vy *= less / v; }
            } else {
                float ax = g->x - s.x, ay = g->y - s.y, l = lj_len(ax, ay), more = v + 1100 * dt; if (more > 560) more = 560;
                if (l > 0) { s.vx = ax / l * more; s.vy = ay / l * more; }
                if (l < 20) s.life = 0;
            }
        }
        s.x += s.vx * dt; s.y += s.vy * dt; s.life -= dt;
        for (int j = 0; j < g->n_enemies; j++) lj_strike(g, &s, &g->enemies[j]);
        if (s.life > 0) g->shots[keep++] = s;
    }
    g->n_shots = keep;
}

/* ---- deaths, gems, pickups ---- */
static void lj_add_gem(struct lj *g, float x, float y, int xp) {
    if (g->n_gems >= GEM_CAP) { g->gems[g->n_gems - 1].xp += xp; return; }
    struct lj_gem *m = &g->gems[g->n_gems++]; m->x = x; m->y = y; m->xp = xp; m->pulled = 0;
}
static void lj_reap(struct lj *g) {
    int *split = g->split; float *sx = g->split_x, *sy = g->split_y;
    int n = 0, ns = 0, won = 0;
    for (int i = 0; i < g->n_enemies; i++) {
        struct lj_enemy e = g->enemies[i];
        if (e.hp > 0) { g->enemies[n++] = e; continue; }
        g->kills++;
        if (e.id == g->boss) { won = 1; continue; }
        if (lj_kinds[e.kind].tier == 1) lj_drop(g, PICK_CHEST, e.x, e.y);
        int into = e.kind == MUDLING ? MUDLET : e.kind == BUSHEL ? WINDFALL : 0;
        if (into) { split[ns] = into; sx[ns] = e.x; sy[ns] = e.y; ns++; }
        lj_add_gem(g, e.x, e.y, lj_kinds[e.kind].xp);
    }
    g->n_enemies = n;
    if (won) {   /* dawn: whatever is still out there burns */
        g->state = LJ_WON; g->dawns++; g->boss = 0;
        g->n_embers = g->n_roots = g->n_enemies = 0; g->plan = 0; g->rush = g->spiral = g->drag = g->grasp = 0;
        return;
    }
    for (int i = 0; i < ns && g->n_enemies < ENEMY_CAP - 1; i++) for (int side = -1; side <= 1; side += 2) { struct lj_enemy *c = lj_add(g, split[i]); if (c) { c->x = sx[i] + side * 12; c->y = sy[i]; } }
}

static void lj_take(struct lj *g, int kind) {
    if (kind == PICK_HEART) { g->hp += 30; if (g->hp > max_hp(g)) g->hp = max_hp(g); }
    else if (kind == PICK_MAGNET) for (int i = 0; i < g->n_gems; i++) g->gems[i].pulled = 1;
    else if (kind == PICK_BOMB) {
        float r = spawn_radius(g);
        for (int i = 0; i < g->n_enemies; i++) { struct lj_enemy *e = &g->enemies[i]; if (lj_len(e->x - g->x, e->y - g->y) < r) { e->hp -= lj_kinds[e->kind].hp >= 500 ? 400.0f : e->hp; e->flash = 0.1f; } }
    } else if (kind == PICK_CHEST) { g->pending += lj_randf(g) < 0.25f ? 3 : 1; g->coins += 10; }
    else g->coins += 25;
}
static void lj_collect(struct lj *g, float dt) {
    int n = 0; float r = reach(g);
    for (int i = 0; i < g->n_gems; i++) {
        struct lj_gem m = g->gems[i];
        float ax = g->x - m.x, ay = g->y - m.y, d = lj_len(ax, ay);
        if (d < r) m.pulled = 1;
        if (m.pulled) { float step = 460 * dt; if (d <= step) { m.x = g->x; m.y = g->y; } else { m.x += ax / d * step; m.y += ay / d * step; } }
        if (d < 18) g->xp += m.xp; else g->gems[n++] = m;
    }
    g->n_gems = n;
    for (int i = 0; i < g->n_pickups; ) {
        struct lj_pickup p = g->pickups[i];
        if (lj_len(p.x - g->x, p.y - g->y) < 34) { g->pickups[i] = g->pickups[--g->n_pickups]; lj_take(g, p.kind); } else i++;
    }
    while (g->xp >= xp_needed(g)) { g->xp -= xp_needed(g); g->level++; g->pending++; }
}

/* ---- level up ---- */
static int lj_can_take(const struct lj *g, int i) { int l = lv(g, i), p = item_partner[i]; return l < 5 || (l == 5 && p >= 0 && lv(g, p) > 0); }
static void lj_offer(struct lj *g) {
    int pool[ITEMS], n = 0;
    for (int i = 0; i < ITEMS; i++) if (lj_can_take(g, i)) pool[n++] = i;
    for (int i = n - 1; i > 0; i--) { int j = (int)(lj_rand(g) % (unsigned)(i + 1)), h = pool[i]; pool[i] = pool[j]; pool[j] = h; }
    g->noffers = 0;
    for (int evolved = 1; evolved >= 0; evolved--)   /* an evolution always makes the list once it is earned */
        for (int i = 0; i < n && g->noffers < 3; i++) if ((lv(g, pool[i]) == 5) == evolved) g->offers[g->noffers++] = pool[i];
    if (!g->noffers) { g->pending = 0; g->hp += 30; if (g->hp > max_hp(g)) g->hp = max_hp(g); return; }
    g->state = LJ_LEVEL_UP;
}
static void lj_pick(struct lj *g, int n) {
    if (g->state != LJ_LEVEL_UP || n < 0 || n >= g->noffers) return;
    int i = g->offers[n];
    g->levels[i]++; g->pending--;
    if (i == HEART) g->hp += 20;
    g->state = LJ_PLAYING;
    if (g->pending > 0) lj_offer(g);
}

static void lj_step(struct lj *g, float dt) {
    g->t += dt;
    float w = walk_speed(g);
    g->x += g->dir_x * w * dt; g->y += g->dir_y * w * dt;
    if (g->dir_x != 0) g->facing = g->dir_x < 0 ? -1 : 1;
    g->hp += 0.35f * lv(g, HEART) * dt; if (g->hp > max_hp(g)) g->hp = max_hp(g);
    lj_spawn(g, dt);
    lj_move_enemies(g, dt);
    lj_boss_turn(g, dt);
    lj_fire(g, dt);
    lj_move_shots(g, dt);
    lj_kegs(g, dt);
    lj_reap(g);
    lj_collect(g, dt);
    if (g->state != LJ_PLAYING) return;   /* the boss fell this step: a win stands even at no health */
    if (g->hp <= 0) g->state = LJ_DEAD;
    else if (g->pending > 0) lj_offer(g);
}
static void lj_stay(struct lj *g) { if (g->state == LJ_WON) { g->hp = max_hp(g); g->state = LJ_PLAYING; } }
static int lj_reward(const struct lj *g) { return (int)((g->coins + g->kills / 10 + 100 * g->dawns) * (1 + 0.2f * g->perks[PERK_GREED])); }
#endif
