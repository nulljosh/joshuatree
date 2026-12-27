/* ringtails_sim.h, 30.60.0: Ringtails' party with no drawing, so a check can play whole matches on the Mac.
 *
 * Ported from Joshua's Ringtails (nulljosh/ringtails, raccoon.gd, main.gd and the eight under games): eight small animals, eight quick
 * games, a shove and a jump, soda cans, pies from the knocked out, a twist now and then. Same numbers and the same order within a step.
 * x runs across the room, z towards you, y up. Fixed arrays, nothing allocated. */
#ifndef RINGTAILS_SIM_H
#define RINGTAILS_SIM_H
#include "libjt/maths.h"

#define RT_SEATS 8
#define RT_TAU 6.2831853f
#define RT_PI 3.1415927f
#define SPEED 6.8f
#define JUMP 9.6f
#define GRAVITY 27.0f
#define RADIUS 0.45f
#define GOAL 10.0f

enum { RUMBLE, CRUMBLE, SNACKS, LIGHTS, ALARM, SPIN, PAINT, DOUGHNUT, RT_GAMES };
static const char *const rt_game_name[RT_GAMES] = {"Table Rumble", "Crumbly Floor", "Snack Grab", "Lights On", "Hot Alarm", "Mop Spin", "Paint the Floor", "Golden Doughnut"};
static const char *const rt_game_how[RT_GAMES] = {"Shove everybody off the table. It's getting smaller.", "Tiles crack, then drop. Keep moving, and jump the gaps.",
    "Grab snacks, run them to the glowing window.", "Tiptoe to the fridge. When the light comes on, don't move.", "Got the clock? Touch somebody, quick.",
    "Jump the mops. They only get faster.", "Your feet are wet paint. Cover the most floor.", "Hold the doughnut for ten seconds. Shove whoever has it."};
static const char *const rt_name[RT_SEATS] = {"Biscuit", "Pickles", "Waffles", "Crumb", "Nacho", "Toffee", "Gherkin", "Mochi"};
enum { TW_NONE, TW_MOON, TW_HEADS, TW_ZOOM, TW_SLIP, TW_SHOVE, TW_COUNT };
static const char *const rt_twist_name[TW_COUNT] = {"", "Moon Gravity", "Big Heads", "Zoomies", "Slippery Paws", "Mega Shove"};
static const int rt_prizes[RT_SEATS] = {5, 3, 2, 1, 1, 0, 0, 0};

struct rt_animal {
    float x, y, z, vx, vy, vz, mx, mz, fx, fz;
    float want_jump, safe, stun, lunge, cool, boost, score, skill, jam;
    float wait, tox, toz, nerve, lag, react, grace, when, sore_wait, aimx, aimz;
    int toi, has_to, home, load, greed, bot, out, grounded, want_shove, sore, points, gain;
    unsigned hit;
};
struct rt_loose { float x, y, z, vx, vy, vz, wait; };
struct rt_can { float x, y, z, vx, vy, vz, fuse; int by; };
struct rt_clock { int who; float fuse, full, wait; };
struct rt_pie { float tx, tz, t; int by; };
#define CR_X 13
#define CR_Z 9
#define CR_SIZE 1.25f
#define PA_X 17
#define PA_Z 11
#define PA_SIZE 0.98f
#define RT_LOOSE 48
struct rt {
    unsigned rng;
    int n, game, round, rounds, over, twist, bag[RT_GAMES], nbag;
    float t, limit, kick, pace, grip, punch, pull, noggin;
    struct rt_animal p[RT_SEATS];
    float life[CR_X * CR_Z];
    struct rt_loose loose[RT_LOOSE]; int nloose, spot; float next;
    int state, done; float left;
    struct rt_clock clocks[2]; int nclocks;
    float mop[2]; int nmops;
    signed char own[PA_X * PA_Z]; int live; float cx, cz;
    int who; float dx, dy, dz, dvx, dvy, dvz, dwait;
    struct rt_can cans[2]; int ncans; float next_can;
    struct rt_pie pies[16]; int npies;
    char msg[64]; int said;   /* the last thing called out; said counts up with each */
    int splats, booms;        /* for the screen to shake at */
};

static float rt_abs(float v) { return v < 0 ? -v : v; }
static float rt_min(float a, float b) { return a < b ? a : b; }
static float rt_max(float a, float b) { return a > b ? a : b; }
static float rt_clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float rt_sqrt(float v) { return __builtin_sqrtf(v); }
static float rt_len(float x, float z) { return rt_sqrt(x * x + z * z); }
static float rt_sin(float a) { return (float)m_sin((double)a); }
static float rt_cos(float a) { return (float)m_cos((double)a); }
static unsigned rt_rand(struct rt *g) { unsigned s = g->rng; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return g->rng = s; }
static float rt_randf(struct rt *g) { return (float)(rt_rand(g) >> 8) / 16777216.0f; }
static float rt_range(struct rt *g, float a, float b) { return a + (b - a) * rt_randf(g); }
static void rt_norm(float *x, float *z) { float l = rt_len(*x, *z); if (l > 0.0001f) { *x /= l; *z /= l; } }
static void rt_say(struct rt *g, const char *who, const char *what) {
    int n = 0;
    while (who && *who && n < 40) g->msg[n++] = *who++;
    while (*what && n < 63) g->msg[n++] = *what++;
    g->msg[n] = 0; g->said++;
}
static int rt_alive(const struct rt *g) { int n = 0; for (int i = 0; i < g->n; i++) n += !g->p[i].out; return n; }
static int rt_knockout(const struct rt *g) { return g->game == RUMBLE || g->game == CRUMBLE || g->game == ALARM || g->game == SPIN; }
static int rt_fizzy(const struct rt *g) { return g->game == RUMBLE || g->game == SNACKS || g->game == ALARM || g->game == DOUGHNUT; }
static float rt_radius(const struct rt *g) { return 7.0f + (2.4f - 7.0f) * rt_clamp((g->t - 5) / 27, 0, 1); }   /* the table */
static void rt_tile(int i, float *x, float *z) { *x = (i % CR_X - (CR_X - 1) / 2.0f) * CR_SIZE; *z = (i / CR_X - (CR_Z - 1) / 2.0f) * CR_SIZE; }
static void rt_cell(int i, float *x, float *z) { *x = (i % PA_X - (PA_X - 1) / 2.0f) * PA_SIZE; *z = (i / PA_X - (PA_Z - 1) / 2.0f) * PA_SIZE; }
static int rt_floor_int(float v) { int i = (int)v; return v < i ? i - 1 : i; }
static int rt_tile_at(float x, float z) {
    int i = rt_floor_int(x / CR_SIZE + CR_X / 2.0f), k = rt_floor_int(z / CR_SIZE + CR_Z / 2.0f);
    return i >= 0 && i < CR_X && k >= 0 && k < CR_Z ? k * CR_X + i : -1;
}
static float rt_floor(const struct rt *g, float x, float z) {
    if (g->game == RUMBLE) return rt_len(x, z) < rt_radius(g) ? 0.0f : -100.0f;
    if (g->game == CRUMBLE) { int i = rt_tile_at(x, z); return i >= 0 && g->life[i] > 0 ? 0.0f : -100.0f; }
    if (g->game == SPIN) return rt_len(x, z) < 6.6f ? 0.0f : -100.0f;
    return 0;
}
/* The walls of the room. out: somebody knocked out, or a can, that the room lets past. */
static void rt_keep_in(const struct rt *g, float *x, float *y, float *z, int out) {
    switch (g->game) {
    case SNACKS: *x = rt_clamp(*x, -8.6f, 8.6f); *z = rt_clamp(*z, -5.6f, 5.6f); break;
    case LIGHTS: *x = rt_clamp(*x, -10.6f, 9.3f); *z = rt_clamp(*z, -5.1f, 5.1f); break;
    case ALARM: if (!out) { *x = rt_clamp(*x, -7.6f, 7.6f); *z = rt_clamp(*z, -5.1f, 5.1f); } break;
    case PAINT: *x = rt_clamp(*x, -8.1f, 8.1f); *z = rt_clamp(*z, -5.1f, 5.1f); break;
    case SPIN: {   /* the post in the middle */
        float d = rt_len(*x, *z);
        if (d < 1.3f && *y > -0.5f) { if (d > 0.01f) { *x *= 1.3f / d; *z *= 1.3f / d; } else { *x = 1.3f; *z = 0; } }
        break; }
    case DOUGHNUT:
        *x = rt_clamp(*x, -8.1f, 8.1f); *z = rt_clamp(*z, -5.3f, 5.3f);
        for (int i = 0; i < 4; i++) {
            float px = i & 1 ? 4.6f : -4.6f, pz = i & 2 ? 2.6f : -2.6f, ax = *x - px, az = *z - pz, d = rt_len(ax, az);
            if (d < 1.2f && *y < 1.4f) { if (d > 0.01f) { ax *= 1.2f / d; az *= 1.2f / d; } else { ax = 1.2f; az = 0; } *x = px + ax; *z = pz + az; }
        }
        break;
    default: break;
    }
}

static void rt_knock(struct rt_animal *a, float x, float y, float z, float secs) { a->vx = x; a->vy = y; a->vz = z; a->stun = rt_max(a->stun, secs); a->lunge = 0; a->grounded = 0; }
static void rt_mess(struct rt_animal *a) { a->jam = 3.5f; }
static void rt_lose(struct rt *g, int i) {
    struct rt_animal *a = &g->p[i];
    if (a->out) return;
    a->out = 1; a->score = g->t; a->stun = 9;
    rt_say(g, rt_name[i], " is out!");
}
static void rt_finish(struct rt *g) {
    if (g->over) return;
    g->over = 1; g->npies = 0;
    if (rt_knockout(g)) for (int i = 0; i < g->n; i++) if (!g->p[i].out) g->p[i].score = g->t + 1;
}

/* ---- what a shove does in particular ---- */
static void rt_drop_snack(struct rt *g, int from, float x, float y, float z) {
    if (g->nloose >= RT_LOOSE) return;
    struct rt_loose *l = &g->loose[g->nloose++];
    if (!from) { l->x = rt_range(g, -8, 8); l->y = rt_range(g, 7, 11); l->z = rt_range(g, -5, 5); l->vx = l->vy = l->vz = 0; l->wait = 0; }
    else { l->x = x; l->y = y; l->z = z; l->vx = rt_range(g, -4, 4); l->vy = 7; l->vz = rt_range(g, -4, 4); l->wait = 0.6f; }
}
static void rt_daub(struct rt *g, int cell, int seat) {
    int had = g->own[cell];
    if (had == seat) return;
    if (had >= 0) g->p[had].score -= 1;
    g->own[cell] = (signed char)seat; g->p[seat].score += 1;
}
static void rt_splat(struct rt *g, int seat, float x, float z, float wide) {
    for (int i = 0; i < PA_X * PA_Z; i++) { float cx, cz; rt_cell(i, &cx, &cz); if ((cx - x) * (cx - x) + (cz - z) * (cz - z) < wide * wide) rt_daub(g, i, seat); }
}
static void rt_on_hit(struct rt *g, int by, int to) {
    struct rt_animal *a = &g->p[to];
    if (g->game == SNACKS) { for (int k = 0; k < a->load; k++) rt_drop_snack(g, 1, a->x, a->y + 1.6f + k * 0.2f, a->z); a->load = 0; a->boost = 1; }
    else if (g->game == PAINT && by >= 0) rt_splat(g, by, a->x, a->z, 1.5f);
    else if (g->game == DOUGHNUT && to == g->who) {   /* it bounces off towards the open floor */
        g->who = -1; g->dwait = 0.35f;
        float an = rt_randf(g) * RT_TAU;
        g->dvx = rt_clamp((rt_cos(an) * 5.0f - a->x) * 0.85f, -9, 9); g->dvy = 10; g->dvz = rt_clamp((rt_sin(an) * 3.2f - a->z) * 0.85f, -7, 7);
    }
}

/* ---- one animal ---- */
static float rt_towards(float v, float to, float by) { return v < to ? rt_min(v + by, to) : rt_max(v - by, to); }
static void rt_move(struct rt *g, struct rt_animal *a, float dt) {
    if (a->out) { a->vy -= GRAVITY * dt; a->x += a->vx * dt; a->y += a->vy * dt; a->z += a->vz * dt; if (a->y < -60) { a->y = -60; a->vy = 0; } return; }
    a->safe = rt_max(0, a->safe - dt); a->cool = rt_max(0, a->cool - dt); a->want_jump = rt_max(0, a->want_jump - dt); a->stun = rt_max(0, a->stun - dt); a->jam = rt_max(0, a->jam - dt);
    if (a->lunge > 0 && a->lunge <= dt) { a->vx *= 0.35f; a->vz *= 0.35f; }
    a->lunge = rt_max(0, a->lunge - dt);
    if (a->stun <= 0 && a->lunge <= 0) {
        float ax = a->mx, az = a->mz, l = rt_len(ax, az);
        if (l > 1) { ax /= l; az /= l; l = 1; }
        float grip = (a->grounded ? 60.0f : 26.0f) * g->grip, wx = ax * SPEED * a->boost * g->pace, wz = az * SPEED * a->boost * g->pace;
        float gx = wx - a->vx, gz = wz - a->vz, far = rt_len(gx, gz), step = grip * dt;
        if (far <= step) { a->vx = wx; a->vz = wz; } else { a->vx += gx / far * step; a->vz += gz / far * step; }
        if (l > 0.15f) { float t = rt_min(1, dt * 16); a->fx += (ax / l - a->fx) * t; a->fz += (az / l - a->fz) * t; if (rt_len(a->fx, a->fz) < 0.05f) { a->fx = ax; a->fz = az; } rt_norm(&a->fx, &a->fz); }
        if (a->want_jump > 0 && a->grounded) { a->vy = JUMP; a->grounded = 0; a->want_jump = 0; }
        if (a->want_shove && a->cool <= 0) { a->lunge = 0.2f; a->cool = 0.75f; a->hit = 0; a->vx = a->fx * 12.5f; a->vz = a->fz * 12.5f; }
    } else if (a->grounded && a->lunge <= 0) { a->vx = rt_towards(a->vx, 0, 16 * dt); a->vz = rt_towards(a->vz, 0, 16 * dt); }
    a->want_shove = 0;
    a->vy -= GRAVITY * g->pull * dt;
    float was = a->y;
    a->x += a->vx * dt; a->y += a->vy * dt; a->z += a->vz * dt;
    rt_keep_in(g, &a->x, &a->y, &a->z, a->out);
    float floor = rt_floor(g, a->x, a->z);
    if (a->vy <= 0 && was >= floor - 0.35f && a->y <= floor) {
        if (!a->grounded && a->vy < -4 && a->stun > 0 && a->vy < -7) a->vy = -a->vy * 0.35f; else a->vy = 0;
        a->y = floor; a->grounded = a->vy <= 0;
    } else if (a->y > floor + 0.05f || floor < -50) a->grounded = 0;
}

/* ---- cans and pies ---- */
static void rt_pop(struct rt *g, int c) {
    struct rt_can can = g->cans[c];
    g->cans[c] = g->cans[--g->ncans];
    g->booms++;
    for (int i = 0; i < g->n; i++) {
        struct rt_animal *a = &g->p[i];
        float x = a->x - can.x, z = a->z - can.z, d = rt_len(x, z);
        if (a->out || d >= 3.0f || a->safe > 0) continue;
        if (d > 0.05f) { x /= d; z /= d; } else { x = 1; z = 0; }
        rt_knock(a, x * g->kick * 1.15f, 8, z * g->kick * 1.15f, 0.8f);
        rt_mess(a);
        rt_on_hit(g, can.by, i);
    }
}
static void rt_fizz(struct rt *g, float dt) {
    g->next_can -= dt;
    if (rt_fizzy(g) && g->next_can <= 0 && g->ncans < 2) {
        g->next_can = rt_range(g, 6, 10);
        for (int tries = 0; tries < 12; tries++) {
            float x = rt_range(g, -6, 6), z = rt_range(g, -4, 4), kx = x, ky = 0, kz = z;
            rt_keep_in(g, &kx, &ky, &kz, 0);
            if (rt_floor(g, x, z) > -50 && kx == x && kz == z) { struct rt_can *c = &g->cans[g->ncans++]; c->x = x; c->y = 10; c->z = z; c->vx = c->vy = c->vz = 0; c->fuse = -1; c->by = -1; break; }
        }
    }
    for (int i = g->ncans - 1; i >= 0; i--) {
        if (i >= g->ncans) continue;
        struct rt_can *c = &g->cans[i];
        c->vy -= 24 * dt;
        float was = c->y;
        c->x += c->vx * dt; c->y += c->vy * dt; c->z += c->vz * dt;
        rt_keep_in(g, &c->x, &c->y, &c->z, 0);
        float floor = rt_floor(g, c->x, c->z);
        if (was >= floor - 0.4f && c->y <= floor) { c->y = floor; c->vy = c->vy < -3 ? -c->vy * 0.4f : 0; float less = 1 - rt_min(1, dt * 1.5f); c->vx *= less; c->vz *= less; }
        if (c->y < -12) { g->cans[i] = g->cans[--g->ncans]; continue; }
        if (c->fuse < 0) {
            for (int k = 0; k < g->n; k++) {
                const struct rt_animal *a = &g->p[k];
                float x = c->x - a->x, y = c->y - a->y, z = c->z - a->z, flat = rt_len(x, z);
                if (a->out || a->lunge <= 0 || rt_sqrt(x * x + y * y + z * z) >= 1.35f || flat < 0.01f || (x * a->fx + z * a->fz) / flat <= 0.2f) continue;
                c->fuse = 1.15f; c->by = k; c->vx = a->fx * 10.5f; c->vy = 3.5f; c->vz = a->fz * 10.5f;
                break;
            }
            continue;
        }
        c->fuse -= dt;
        for (int k = 0; k < g->n; k++) if (!g->p[k].out && k != c->by && c->fuse < 1.0f && rt_len(g->p[k].x - c->x, g->p[k].z - c->z) < 0.95f && rt_abs(g->p[k].y - c->y) < 0.95f) c->fuse = 0;
        if (c->fuse <= 0) rt_pop(g, i);
    }
}
static void rt_pie_at(struct rt *g, int by, float x, float z) {
    if (g->npies >= 16) return;
    struct rt_pie *p = &g->pies[g->npies++]; p->tx = x; p->tz = z; p->t = 0; p->by = by;
}
static void rt_grudge(struct rt *g, float dt) {   /* out of the game, not out of the party */
    int gone = g->n - rt_alive(g);
    for (int i = 0; i < g->n; i++) {
        struct rt_animal *a = &g->p[i];
        if (!a->out) continue;
        if (!a->sore) { a->sore = 1; a->aimx = a->aimz = 0; a->sore_wait = a->bot ? rt_range(g, 2, 4) * gone : 1.5f; a->want_shove = 0; }
        a->sore_wait -= dt;
        if (a->bot) {
            if (a->sore_wait <= 0 && rt_alive(g) > 1) {
                a->sore_wait = rt_range(g, 2, 4) * gone;
                int pick = (int)(rt_rand(g) % (unsigned)rt_alive(g));
                for (int k = 0; k < g->n; k++) if (!g->p[k].out && !pick--) { rt_pie_at(g, i, g->p[k].x + rt_range(g, -1.3f, 1.3f), g->p[k].z + rt_range(g, -1.3f, 1.3f)); break; }
            }
            continue;
        }
        a->aimx = rt_clamp(a->aimx + a->mx * 9 * dt, -8, 8); a->aimz = rt_clamp(a->aimz + a->mz * 9 * dt, -5.5f, 5.5f);
        if (a->want_shove && a->sore_wait <= 0) { a->sore_wait = 2.5f; rt_pie_at(g, i, a->aimx, a->aimz); }
        a->want_shove = 0;
    }
    for (int k = g->npies - 1; k >= 0; k--) {
        struct rt_pie p = g->pies[k];
        g->pies[k].t = p.t += dt / 0.8f;
        if (p.t < 1) continue;
        g->pies[k] = g->pies[--g->npies];
        g->splats++;
        for (int i = 0; i < g->n; i++) {
            struct rt_animal *a = &g->p[i];
            float x = a->x - p.tx, z = a->z - p.tz, d = rt_len(x, z);
            if (a->out || rt_abs(a->y) > 1.6f || a->safe > 0 || d >= 1.3f) continue;
            if (d > 0.05f) { x /= d; z /= d; } else { x = a->fx; z = a->fz; }
            rt_knock(a, x * g->kick * 0.6f, 5, z * g->kick * 0.6f, 0.5f);
            rt_mess(a);
        }
    }
}

/* ---- the bots ---- */
static void rt_go(struct rt_animal *a, float x, float z, float pace) {
    float dx = x - a->x, dz = z - a->z, d = rt_len(dx, dz);
    if (d <= 0.15f) { a->mx = a->mz = 0; return; }
    if (d > 1) { dx /= d; dz /= d; }
    a->mx = dx * pace; a->mz = dz * pace;
}
static int rt_nearest(const struct rt *g, int me, int alive_only) {
    int best = -1; float far = 1e9f;
    for (int i = 0; i < g->n; i++) {
        if (i == me || (alive_only && g->p[i].out)) continue;
        float x = g->p[i].x - g->p[me].x, z = g->p[i].z - g->p[me].z, d = x * x + z * z;
        if (d < far) { far = d; best = i; }
    }
    return best;
}
static void rt_swing(struct rt *g, struct rt_animal *a, int at, float dt, float eager) {   /* shove if it would land */
    if (at < 0 || a->cool > 0) return;
    float x = g->p[at].x - a->x, z = g->p[at].z - a->z, d = rt_len(x, z);
    if (d < 1.5f && d > 0.001f && (x * a->fx + z * a->fz) / d > 0.6f && rt_randf(g) < dt * eager * a->skill) a->want_shove = 1;
}
static int rt_has_clock(const struct rt *g, int i) { for (int k = 0; k < g->nclocks; k++) if (g->clocks[k].who == i) return 1; return 0; }
static float rt_gap(const struct rt *g, const struct rt_animal *a, int m) {   /* seconds until this mop gets here */
    float way = m ? -1.0f : 1.0f, d = ((float)m_atan2((double)a->z, (double)a->x) - g->mop[m]) * way, speed = rt_min(4.3f, 1.5f + g->t * 0.075f);
    while (d < 0) d += RT_TAU;
    while (d >= RT_TAU) d -= RT_TAU;
    return d / speed;
}
static void rt_think(struct rt *g, int i, float dt) {
    struct rt_animal *r = &g->p[i];
    switch (g->game) {
    case RUMBLE: {
        float here = rt_len(r->x, r->z); int foe = rt_nearest(g, i, 1);
        if (here > rt_radius(g) - 1.3f) rt_go(r, 0, 0, 1);
        else if (foe >= 0) { float ox = g->p[foe].x, oz = g->p[foe].z; rt_norm(&ox, &oz); rt_go(r, g->p[foe].x - ox * 0.7f, g->p[foe].z - oz * 0.7f, 1); }
        if (g->t > 1.5f && rt_len(r->x + r->fx * 2.8f, r->z + r->fz * 2.8f) < rt_radius(g)) rt_swing(g, r, foe, dt, 3);   /* don't dive off the edge */
        if (foe >= 0 && g->p[foe].lunge > 0 && rt_randf(g) < dt * 5) r->want_jump = 0.1f;
        break; }
    case CRUMBLE: {
        r->wait -= dt;
        int mine = rt_tile_at(r->x, r->z);
        if (r->wait <= 0 || !r->has_to || g->life[r->toi] <= 0) {
            r->wait = 0.22f + (1 - r->skill) * 0.4f;
            float best = -1e9f;
            for (int k = 0; k < CR_X * CR_Z; k++) {
                if (g->life[k] <= 0 || k == mine) continue;
                float x, z; rt_tile(k, &x, &z);
                float d = rt_len(x - r->x, z - r->z);
                if (d > 5) continue;
                float good = g->life[k] - d * 1.1f + rt_randf(g);
                static const int side[4] = {-1, 1, -CR_X, CR_X};
                for (int o = 0; o < 4; o++) if (k + side[o] >= 0 && k + side[o] < CR_X * CR_Z && g->life[k + side[o]] > 0) good += 0.5f;
                if (good > best) { best = good; r->toi = k; r->has_to = 1; }
            }
        }
        if (r->has_to) { float x, z; rt_tile(r->toi, &x, &z); rt_go(r, x, z, 1); }
        if (r->grounded && rt_floor(g, r->x + r->vx * 0.13f, r->z + r->vz * 0.13f) < -50 && rt_randf(g) < 0.4f + r->skill * 0.5f) r->want_jump = 0.1f;
        break; }
    case SNACKS: {
        static const float wx[3] = {0, 7.2f, -7.2f}, wz[3] = {-4.6f, 0.5f, 0.5f};
        if (!r->greed) r->greed = 2 + (int)(rt_rand(g) % 4);
        int rich = -1;
        for (int k = 0; k < g->n; k++) if (k != i && g->p[k].load >= 2 && rt_len(g->p[k].x - r->x, g->p[k].z - r->z) < 2.6f) rich = k;
        if (r->load >= r->greed || (r->load > 0 && g->limit - g->t < 4)) rt_go(r, wx[g->spot], wz[g->spot], 1);
        else if (rich >= 0 && r->load < 2) { rt_go(r, g->p[rich].x, g->p[rich].z, 1); rt_swing(g, r, rich, dt, 6); }
        else {
            int best = -1; float far = 1e9f;
            for (int k = 0; k < g->nloose; k++) { float d = rt_len(g->loose[k].x - r->x, g->loose[k].z - r->z) + rt_max(0, g->loose[k].y - 1) * 0.6f + (k + i) % 5 * 0.4f; if (d < far) { far = d; best = k; } }
            if (best >= 0) rt_go(r, g->loose[best].x, g->loose[best].z, 1);
        }
        break; }
    case LIGHTS:
        if (r->home) { r->mx = r->mz = 0; break; }
        if (g->state == 0) {
            r->nerve = rt_randf(g);
            r->lag = rt_range(g, 0.05f, 0.42f) + (1 - r->skill) * 0.15f;
            if (g->t > (r->react > 0 ? r->react : 0.3f)) rt_go(r, r->x + 3, r->z, 1);
            rt_swing(g, r, rt_nearest(g, i, 0), dt, 0.25f);
        } else if (g->state == 1) { if (r->nerve < 0.45f * r->skill) r->mx = r->mz = 0; }
        else { r->lag -= dt; r->react = g->t + rt_range(g, 0.1f, 0.3f); if (r->lag <= 0) r->mx = r->mz = 0; }
        break;
    case ALARM: {
        if (rt_has_clock(g, i)) {
            int best = -1; float far = 1e9f;
            for (int k = 0; k < g->n; k++) { if (k == i || g->p[k].out || rt_has_clock(g, k)) continue; float d = rt_len(g->p[k].x - r->x, g->p[k].z - r->z); if (d < far) { far = d; best = k; } }
            if (best >= 0) rt_go(r, g->p[best].x, g->p[best].z, 1); else rt_go(r, 0, 0, 1);
            break;
        }
        float ax = 0, az = 0;
        for (int k = 0; k < g->nclocks; k++) { float x = r->x - g->p[g->clocks[k].who].x, z = r->z - g->p[g->clocks[k].who].z, d = rt_len(x, z); if (d < 5 && d > 0.001f) { ax += x / d * (5.5f - d); az += z / d * (5.5f - d); } }
        if (rt_len(ax, az) < 0.3f) {
            if (!r->has_to || rt_randf(g) < dt * 0.7f) { r->tox = rt_range(g, -6, 6); r->toz = rt_range(g, -4, 4); r->has_to = 1; }
            rt_go(r, r->tox, r->toz, 0.6f);
            break;
        }
        ax += -r->x / 7.6f * 2.6f; az += -r->z / 5.1f * 2.6f;
        float sx = -r->z, sz = r->x; rt_norm(&sx, &sz); ax += sx * 0.8f; az += sz * 0.8f;
        rt_norm(&ax, &az);
        rt_go(r, r->x + ax * 3, r->z + az * 3, 0.75f + r->skill * 0.25f);
        rt_swing(g, r, rt_nearest(g, i, 1), dt, 1.5f);
        break; }
    case SPIN: {
        float soon = 1e9f;
        for (int m = 0; m < g->nmops; m++) soon = rt_min(soon, rt_gap(g, r, m));
        if (r->when <= 0) r->when = rt_range(g, 0.17f, 0.27f);
        if (r->grounded && soon < r->when) { r->want_jump = 0.05f; r->when = rt_randf(g) < 0.03f + g->t * 0.0045f + (1 - r->skill) * 0.08f ? 0.02f : rt_range(g, 0.14f, 0.28f); }
        float hx = r->x, hz = r->z; rt_norm(&hx, &hz);
        if (!r->grounded) r->mx = r->mz = 0; else rt_go(r, hx * 3.9f, hz * 3.9f, 0.5f);
        rt_swing(g, r, rt_nearest(g, i, 1), dt, 0.5f);
        break; }
    case PAINT: {
        r->wait -= dt;
        if (g->live && rt_len(g->cx - r->x, g->cz - r->z) < 3 + r->skill * 4) { rt_go(r, g->cx, g->cz, 1); break; }
        float tx = 0, tz = 0;
        if (r->has_to) rt_cell(r->toi, &tx, &tz);
        if (r->wait <= 0 || !r->has_to || rt_len(r->x - tx, r->z - tz) < 0.6f) {
            r->wait = 1.2f;
            float best = 1e9f;
            for (int k = 0; k < PA_X * PA_Z; k++) {
                if (g->own[k] == i) continue;
                float x, z; rt_cell(k, &x, &z);
                float d = rt_len(x - r->x, z - r->z) + rt_randf(g) * 2.5f - (g->own[k] >= 0 ? 0.8f : 0);
                if (d > 1 && d < best) { best = d; r->toi = k; r->has_to = 1; }
            }
        }
        if (r->has_to) { rt_cell(r->toi, &tx, &tz); rt_go(r, tx, tz, 1); }
        rt_swing(g, r, rt_nearest(g, i, 0), dt, 1.2f);
        break; }
    default:   /* the doughnut */
        if (g->who == i) {
            float a = r->x / 8, b = r->z / 5, ax = -a * a * a * 7, az = -b * b * b * 7;
            for (int k = 0; k < g->n; k++) { float x = r->x - g->p[k].x, z = r->z - g->p[k].z, d = rt_len(x, z); if (k != i && d < 5 && d > 0.001f) { ax += x / d * (5.2f - d) * 0.6f; az += z / d * (5.2f - d) * 0.6f; } }
            float sx = -r->z, sz = r->x; rt_norm(&sx, &sz); ax += sx * 0.9f; az += sz * 0.9f;
            rt_norm(&ax, &az);
            rt_go(r, r->x + ax * 3, r->z + az * 3, 1);
            rt_swing(g, r, rt_nearest(g, i, 0), dt, 1);
        } else if (g->who >= 0) {
            const struct rt_animal *w = &g->p[g->who];
            if (i % 2 == 0 || g->n < 4 || rt_len(w->x - r->x, w->z - r->z) < 3.2f) rt_go(r, w->x + w->vx * 0.2f * r->skill, w->z + w->vz * 0.2f * r->skill, 1);
            else rt_go(r, (w->x + w->vx * 0.6f) * 0.72f + rt_cos(i * 1.7f) * 1.4f, (w->z + w->vz * 0.6f) * 0.72f + rt_sin(i * 1.7f) * 1.4f, 1);
            rt_swing(g, r, g->who, dt, 3.5f);
            rt_swing(g, r, rt_nearest(g, i, 0), dt, 0.6f);
        } else rt_go(r, g->dx + g->dvx * 0.35f, g->dz + g->dvz * 0.35f, 1);
        break;
    }
    /* nobody can resist a can */
    for (int k = 0; k < g->ncans; k++) {
        const struct rt_can *c = &g->cans[k];
        if (c->fuse >= 0 || c->y > 0.5f) continue;
        float x = c->x - r->x, z = c->z - r->z, d = rt_len(x, z);
        if (d < 2.4f) { rt_go(r, c->x, c->z, 1); if (d < 1.3f && d > 0.001f && (x * r->fx + z * r->fz) / d > 0.6f && rt_randf(g) < dt * 6) r->want_shove = 1; break; }
    }
}

/* ---- each game's own step ---- */
static void rt_arm(struct rt *g) {
    int free[RT_SEATS], n = 0;
    for (int i = 0; i < g->n; i++) if (!g->p[i].out && !rt_has_clock(g, i)) free[n++] = i;
    if (!n || g->nclocks >= 2) return;
    struct rt_clock *c = &g->clocks[g->nclocks++];
    c->full = rt_range(g, 5.0f, 8.5f) + (rt_alive(g) < 4 ? 4.0f : 0); c->who = free[rt_rand(g) % (unsigned)n]; c->fuse = c->full; c->wait = 0.5f;
}
static void rt_tick_game(struct rt *g, float dt) {
    switch (g->game) {
    case RUMBLE: { float ramp = rt_min(1, g->t / 9); g->kick = 2.8f + (4.6f + rt_min(1.6f, g->n * 0.2f) - 2.8f) * ramp + g->t * 0.14f; break; }
    case CRUMBLE:
        for (int i = 0; i < g->n; i++) {
            const struct rt_animal *r = &g->p[i];
            int k = rt_tile_at(r->x, r->z);
            if (!r->out && g->t > 1 && r->grounded && k >= 0 && g->life[k] > 0) g->life[k] -= dt * (4.2f + g->t * 0.12f);
        }
        break;
    case SNACKS: {
        static const float wx[3] = {0, 7.2f, -7.2f}, wz[3] = {-4.6f, 0.5f, 0.5f};
        g->next -= dt;
        if (g->next <= 0 && g->nloose < 16) { g->next = 0.45f; rt_drop_snack(g, 0, 0, 0, 0); }
        int spot = (int)(g->t / 10) % 3;
        if (spot != g->spot) { g->spot = spot; rt_say(g, 0, "New window!"); }
        for (int i = g->nloose - 1; i >= 0; i--) {
            struct rt_loose *l = &g->loose[i];
            l->wait -= dt; l->vy -= 20 * dt;
            l->x += l->vx * dt; l->y += l->vy * dt; l->z += l->vz * dt;
            if (l->y < 0.25f) { l->y = 0.25f; l->vx = l->vy = l->vz = 0; }
            rt_keep_in(g, &l->x, &l->y, &l->z, 0);
            if (l->wait > 0 || l->y > 1.6f) continue;
            for (int k = 0; k < g->n; k++) {
                struct rt_animal *r = &g->p[k];
                float x = l->x - r->x, y = l->y - (r->y + 0.5f), z = l->z - r->z;
                if (r->stun > 0 || r->load >= 5 || x * x + y * y + z * z >= 0.95f * 0.95f) continue;
                r->load++; r->boost = 1.0f - r->load * 0.05f;
                g->loose[i] = g->loose[--g->nloose];
                break;
            }
        }
        for (int k = 0; k < g->n; k++) { struct rt_animal *r = &g->p[k]; if (r->load > 0 && rt_len(r->x - wx[g->spot], r->z - wz[g->spot]) < 1.7f) { r->score += r->load; r->load = 0; r->boost = 1; } }
        break; }
    case LIGHTS:
        g->left -= dt;
        if (g->left <= 0) {
            g->state = (g->state + 1) % 3;
            if (g->state == 0) g->left = rt_range(g, 1.2f, 3.0f);
            else if (g->state == 1) { g->left = rt_range(g, 0.35f, 0.8f); rt_say(g, 0, "..."); }
            else { g->left = rt_range(g, 1.2f, 1.9f); rt_say(g, 0, "FREEZE!"); for (int i = 0; i < g->n; i++) g->p[i].grace = 0.3f; }
        }
        for (int i = 0; i < g->n; i++) {
            struct rt_animal *r = &g->p[i];
            r->grace -= dt;
            if (r->home) continue;
            if (g->state == 2 && r->grace <= 0 && r->stun <= 0 && r->safe <= 0 && r->x > -9 && (rt_len(r->vx, r->vz) > 0.8f || !r->grounded)) {
                rt_knock(r, -8, 9, 0, 1.1f); r->safe = 1.1f;
                rt_say(g, rt_name[i], " was caught!");
            }
            if (r->x >= 8.4f) {
                r->home = 1; r->score = 1000 - g->t; r->mx = r->mz = 0; g->done++;
                rt_say(g, rt_name[i], " made it!");
                if (g->done == 1) g->limit = rt_min(g->limit, g->t + 7);
            } else r->score = r->x + 11;
        }
        if (g->done == g->n) rt_finish(g);
        break;
    case ALARM:
        for (int i = 0; i < g->n; i++) g->p[i].boost = rt_has_clock(g, i) ? 1.16f : 1.0f;
        for (int k = g->nclocks - 1; k >= 0; k--) {
            if (k >= g->nclocks) continue;
            struct rt_clock *c = &g->clocks[k];
            struct rt_animal *h = &g->p[c->who];
            c->fuse -= dt; c->wait -= dt;
            if (c->wait <= 0 && h->stun <= 0)
                for (int i = 0; i < g->n; i++) {
                    const struct rt_animal *o = &g->p[i];
                    float x = o->x - h->x, y = o->y - h->y, z = o->z - h->z;
                    if (o->out || i == c->who || rt_has_clock(g, i) || x * x + y * y + z * z >= 1.15f * 1.15f) continue;
                    c->who = i; c->wait = 0.8f;
                    break;
                }
            if (c->fuse <= 0) {
                int r = c->who; h = &g->p[r];
                g->clocks[k] = g->clocks[--g->nclocks];
                g->booms++;
                for (int i = 0; i < g->n; i++) {
                    struct rt_animal *o = &g->p[i];
                    float x = o->x - h->x, z = o->z - h->z, d = rt_len(x, z);
                    if (i != r && !o->out && d < 3.5f && d > 0.001f) rt_knock(o, x / d * 8, 6, z / d * 8, 0.55f);
                }
                rt_lose(g, r);
                h->vx = rt_range(g, -6, 6); h->vy = 19; h->vz = rt_range(g, 3, 7);
                if (rt_alive(g) > 1 && g->nclocks < (rt_alive(g) > 4 ? 2 : 1)) rt_arm(g);
            }
        }
        break;
    case SPIN: {
        float speed = rt_min(4.3f, 1.5f + g->t * 0.075f);
        if (g->nmops == 1 && g->t > 13) { g->mop[1] = g->mop[0] + RT_PI * 0.9f; if (g->mop[1] > RT_PI) g->mop[1] -= RT_TAU; g->nmops = 2; rt_say(g, 0, "Second mop!"); }
        for (int m = 0; m < g->nmops; m++) {
            float way = m ? -1.0f : 1.0f;
            g->mop[m] += way * speed * dt;
            if (g->mop[m] > RT_PI) g->mop[m] -= RT_TAU;
            if (g->mop[m] < -RT_PI) g->mop[m] += RT_TAU;
            for (int i = 0; i < g->n; i++) {
                struct rt_animal *r = &g->p[i];
                if (r->out) continue;
                float reach = rt_len(r->x, r->z), side = (float)m_atan2((double)r->z, (double)r->x) - g->mop[m];
                while (side > RT_PI) side -= RT_TAU;
                while (side < -RT_PI) side += RT_TAU;
                side *= reach;
                if (rt_abs(side) < 0.42f && r->y < 0.62f && r->y > -0.5f && r->stun <= 0.2f && r->safe <= 0) {
                    float a = g->mop[m] + way * RT_PI / 2, hx = r->x, hz = r->z, hard = 4.5f + speed * 1.6f;
                    rt_norm(&hx, &hz);
                    rt_knock(r, rt_cos(a) * hard + hx * 6, 7, rt_sin(a) * hard + hz * 6, 0.7f);
                }
            }
        }
        break; }
    case PAINT:
        for (int i = 0; i < g->n; i++) { const struct rt_animal *r = &g->p[i]; if (r->grounded && r->stun <= 0) rt_splat(g, i, r->x, r->z, 0.72f); }
        g->next -= dt;
        if (g->next <= 0 && !g->live) { g->live = 1; g->cx = rt_range(g, -6, 6); g->cz = rt_range(g, -4, 4); }
        if (g->live)
            for (int i = 0; i < g->n; i++) {
                const struct rt_animal *r = &g->p[i];
                if (r->stun > 0 || rt_abs(r->y) > 1.1f || rt_len(r->x - g->cx, r->z - g->cz) >= 1.1f) continue;
                g->live = 0; g->next = 4.5f; rt_splat(g, i, g->cx, g->cz, 2.9f); g->splats++;
                rt_say(g, rt_name[i], ": SPLAT!");
                break;
            }
        break;
    default:
        g->dwait -= dt;
        for (int i = 0; i < g->n; i++) g->p[i].boost = i == g->who ? 1.06f : 1.0f;
        if (g->who >= 0) {
            struct rt_animal *w = &g->p[g->who];
            g->dx = w->x; g->dy = w->y + 2.1f; g->dz = w->z;
            w->score = rt_min(GOAL, w->score + dt);
            if (w->score >= GOAL) rt_finish(g);
            break;
        }
        g->dvy -= 22 * dt;
        g->dx += g->dvx * dt; g->dy += g->dvy * dt; g->dz += g->dvz * dt;
        rt_keep_in(g, &g->dx, &g->dy, &g->dz, 0);
        if (g->dy < 0.4f) { g->dy = 0.4f; g->dvx = g->dvy = g->dvz = 0; }
        if (g->dwait <= 0) {
            int best = -1; float far = 1.15f * 1.15f;
            for (int i = 0; i < g->n; i++) {
                const struct rt_animal *r = &g->p[i];
                float x = g->dx - r->x, y = g->dy - (r->y + 0.7f), z = g->dz - r->z, d = x * x + y * y + z * z;
                if (r->stun <= 0 && d < far) { far = d; best = i; }
            }
            if (best >= 0) { g->who = best; g->p[best].safe = 1.3f; rt_say(g, rt_name[best], " has the doughnut!"); }
        }
        break;
    }
}

static void rt_step(struct rt *g, float dt) {
    if (g->over) return;
    g->t += dt;
    for (int i = 0; i < g->n; i++) if (g->p[i].bot && !g->p[i].out) rt_think(g, i, dt);
    rt_tick_game(g, dt);
    if (g->over) return;
    for (int i = 0; i < g->n; i++) rt_move(g, &g->p[i], dt);
    for (int i = 0; i < g->n; i++) {
        struct rt_animal *a = &g->p[i];
        if (a->out) continue;
        if (a->lunge > 0)
            for (int k = 0; k < g->n; k++) {
                struct rt_animal *b = &g->p[k];
                if (k == i || b->out || (a->hit >> k & 1) || b->safe > 0 || rt_abs(b->y - a->y) > 1.3f) continue;
                float x = b->x - a->x, z = b->z - a->z, d = rt_len(x, z);
                if (d > 0.0001f) { x /= d; z /= d; }
                if (d >= 1.35f + (g->noggin - 1) * 0.4f || (d >= 0.5f && x * a->fx + z * a->fz <= 0.35f)) continue;
                a->hit |= 1u << k;
                float dx = d > 0.05f ? x + a->fx : a->fx, dz = d > 0.05f ? z + a->fz : a->fz;
                rt_norm(&dx, &dz);
                rt_knock(b, dx * g->kick * g->punch, 5.5f, dz * g->kick * g->punch, 0.55f);
                if (g->game != PAINT) rt_mess(b);
                g->splats++;
                rt_on_hit(g, i, k);
            }
        for (int k = i + 1; k < g->n; k++) {
            struct rt_animal *o = &g->p[k];
            if (o->out || rt_abs(o->y - a->y) > 1.2f) continue;
            float x = o->x - a->x, z = o->z - a->z, d = rt_len(x, z);
            if (d >= RADIUS * 2) continue;
            float px = d > 0.01f ? x / d : 1, pz = d > 0.01f ? z / d : 0, push = (RADIUS * 2 - d) * 0.5f;
            a->x -= px * push; a->z -= pz * push; o->x += px * push; o->z += pz * push;
            rt_keep_in(g, &a->x, &a->y, &a->z, 0); rt_keep_in(g, &o->x, &o->y, &o->z, 0);
        }
    }
    rt_fizz(g, dt);
    if (rt_knockout(g) && !g->over) {
        rt_grudge(g, dt);
        for (int i = 0; i < g->n; i++) if (!g->p[i].out && g->p[i].y < -3) rt_lose(g, i);
        if (rt_alive(g) <= 1) rt_finish(g);
    }
    if (g->t >= g->limit) rt_finish(g);
}

/* ---- a match ---- */
static void rt_open(struct rt *g, int game) {
    g->game = game; g->t = 0; g->over = 0; g->nloose = g->nclocks = g->ncans = g->npies = g->done = g->state = g->spot = g->live = 0;
    g->next = 0; g->next_can = 5; g->left = 2.5f; g->who = -1; g->dwait = 0; g->msg[0] = 0;
    g->kick = game == RUMBLE ? 6 : game == SPIN ? 7 : 9;
    static const float limits[RT_GAMES] = {45, 60, 40, 45, 75, 55, 35, 40};
    g->limit = limits[game];
    for (int i = 0; i < CR_X * CR_Z; i++) g->life[i] = 3;
    for (int i = 0; i < PA_X * PA_Z; i++) g->own[i] = -1;
    g->mop[0] = 0; g->nmops = 1; g->dx = 0; g->dy = 6; g->dz = 0; g->dvx = g->dvy = g->dvz = 0;
    for (int i = 0; i < g->n; i++) {
        struct rt_animal *a = &g->p[i];
        int bot = a->bot, points = a->points; float skill = a->skill;
        for (unsigned char *b = (unsigned char *)a, *e = b + sizeof *a; b < e; b++) *b = 0;
        a->bot = bot; a->points = points; a->skill = skill; a->boost = 1; a->grounded = 1; a->fz = 1;
        float an = RT_TAU * i / g->n + RT_PI / 2;
        a->x = rt_cos(an) * 3.8f; a->z = rt_sin(an) * 3.8f;
        if (game == LIGHTS) { a->x = -9.6f; a->z = -4.55f + (i + (8 - g->n) / 2.0f) * 1.3f; a->fx = 1; a->fz = 0; a->boost = 0.5f; }
        else if (game == SPIN) { float s = RT_TAU * (i + 0.7f) / g->n; a->x = rt_cos(s) * 4.4f; a->z = rt_sin(s) * 4.4f; }
        else if (game == PAINT) { float s = RT_TAU * i / g->n; a->x = rt_cos(s) * 6.5f; a->z = rt_sin(s) * 4; }
        else if (game == DOUGHNUT) { float s = RT_TAU * i / g->n; a->x = rt_cos(s) * 6.8f; a->z = rt_sin(s) * 4.4f; }
    }
    if (game == SNACKS) for (int k = 0; k < 10; k++) rt_drop_snack(g, 0, 0, 0, 0);
    if (game == ALARM) { rt_arm(g); if (g->n > 5) rt_arm(g); }
}
static void rt_next(struct rt *g) {
    g->round++;
    if (!g->nbag) {
        for (int i = 0; i < RT_GAMES; i++) g->bag[i] = i;
        for (int i = RT_GAMES - 1; i > 0; i--) { int j = (int)(rt_rand(g) % (unsigned)(i + 1)), h = g->bag[i]; g->bag[i] = g->bag[j]; g->bag[j] = h; }
        g->nbag = RT_GAMES;
    }
    int game = g->bag[--g->nbag], last = g->twist, odd[TW_COUNT], n = 0;
    for (int t = 1; t < TW_COUNT; t++) {
        int ruins = (t == TW_ZOOM && game == LIGHTS) || (t == TW_SLIP && (game == LIGHTS || game == CRUMBLE || game == RUMBLE)) || (t == TW_SHOVE && (game == RUMBLE || game == SPIN));
        if (!ruins && t != last) odd[n++] = t;
    }
    g->twist = g->round > 1 && rt_randf(g) < 0.5f && n ? odd[rt_rand(g) % (unsigned)n] : TW_NONE;
    g->pull = g->twist == TW_MOON ? 0.5f : 1; g->pace = g->twist == TW_ZOOM ? 1.35f : 1; g->grip = g->twist == TW_SLIP ? 0.14f : 1;
    g->punch = g->twist == TW_SHOVE ? 1.5f : 1; g->noggin = g->twist == TW_HEADS ? 1.75f : 1;
    rt_open(g, game);
}
/* humans: how many of the first seats are played; the rest are bots */
static void rt_party(struct rt *g, unsigned seed, int n, int humans) {
    g->rng = seed ? seed : 1; g->n = n < 2 ? 2 : n > RT_SEATS ? RT_SEATS : n; g->round = 0; g->rounds = 5; g->nbag = 0; g->twist = 0; g->said = g->splats = g->booms = 0;
    for (int i = 0; i < g->n; i++) { g->p[i].bot = i >= humans; g->p[i].points = 0; g->p[i].skill = rt_range(g, 0.65f, 1.0f); }
    rt_next(g);
}
static void rt_award(struct rt *g) {
    for (int i = 0; i < g->n; i++) {
        int place = 0;
        for (int k = 0; k < g->n; k++) place += g->p[k].score > g->p[i].score + 0.0001f;
        g->p[i].gain = rt_prizes[place] * (g->round == g->rounds ? 2 : 1);
        g->p[i].points += g->p[i].gain;
    }
}
#endif
