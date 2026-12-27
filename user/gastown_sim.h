/* gastown_sim.h, 30.59.0: Gastown's rules with no drawing, so a check can play them on the Mac.
 *
 * Ported from Joshua's Gastown (nulljosh/gastown, web/js/world.js, systems.js, pathfinder.js, state.js): a 128 by 128 downtown, a crew
 * you send to gather, shelters, generators and drills, and the Steam Clock at 8,000 materials and 1,000 power. Same numbers, same
 * order within a tick. The same seed gives the same town. Fixed arrays, nothing allocated. */
#ifndef GASTOWN_SIM_H
#define GASTOWN_SIM_H

#define GT_SIZE 128
#define GT_CREW 20
#define GT_NODES 256
#define GT_BUILDS 200
#define GT_PATH 512     /* ponytail: a longer way is walked this far and waits for another click */
#define GT_STEPS 2000   /* how far the search looks before it gives up */
#define GT_DAY 240      /* ticks */

enum { T_ROAD, T_SIDEWALK, T_BUILDING, T_BILLBOARD, T_SUBWAY, T_WATER };
enum { R_FOOD, R_MATERIALS, R_POWER, R_KINDS };
enum { B_SHELTER, B_GENERATOR, B_DRILL, B_CLOCK, B_KINDS };
static const char *const gt_build_name[B_KINDS] = {"Shelter", "Generator", "Drill", "Steam Clock"};
static const char *const gt_build_says[B_KINDS] = {"+4 beds", "+1 power now and then", "Beside a resource: mines it, burns power", "Raise it to win"};
static const int gt_cost[B_KINDS][R_KINDS] = {{0, 10, 0}, {0, 15, 0}, {0, 12, 2}, {0, 8000, 1000}};
static const int gt_wide[B_KINDS] = {2, 2, 1, 2};
static const char *const gt_names[30] = {"Alex", "Jordan", "Casey", "Riley", "Morgan", "Sam", "Taylor", "Avery", "Quinn", "Blake", "Charlie", "Drew", "Emery", "Finley", "Harper",
    "Jesse", "Dakota", "Sage", "Rowan", "Phoenix", "Kai", "Reese", "Ellis", "Skyler", "Marley", "Lennox", "River", "Hayden", "Remy", "Kit"};

struct gt_man { short col, row, name, gather, at, len; unsigned short path[GT_PATH]; };
struct gt_node { short col, row, kind, left, gone; };
struct gt_build { short kind, col, row; };

struct gt {
    unsigned seed, rng;
    int tick, level, res[R_KINDS], n_men, n_nodes, n_builds, won;
    signed char grid[GT_SIZE][GT_SIZE];
    struct gt_man men[GT_CREW];
    struct gt_node nodes[GT_NODES];
    struct gt_build builds[GT_BUILDS];
    unsigned short from[GT_SIZE * GT_SIZE], queue[GT_SIZE * GT_SIZE];   /* the search's own room: the square before + 1, 0 unseen */
};

static unsigned gt_rand(struct gt *g) { unsigned s = g->rng; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return g->rng = s; }
static int gt_abs(int v) { return v < 0 ? -v : v; }
static int gt_inside(int c, int r) { return c >= 0 && c < GT_SIZE && r >= 0 && r < GT_SIZE; }
static int gt_walk(const struct gt *g, int c, int r) { if (!gt_inside(c, r)) return 0; int t = g->grid[r][c]; return t == T_ROAD || t == T_SIDEWALK || t == T_SUBWAY; }
static int gt_most(int kind) { return kind == R_FOOD ? 10 : kind == R_MATERIALS ? 15 : 8; }
static int gt_count(const struct gt *g, int kind) { int n = 0; for (int i = 0; i < g->n_builds; i++) n += g->builds[i].kind == kind; return n; }
static int gt_beds(const struct gt *g) { int n = 4 + 4 * gt_count(g, B_SHELTER); return n > GT_CREW ? GT_CREW : n; }
static int gt_hour(const struct gt *g) { return g->tick % GT_DAY / 10; }

/* The avenues, the streets, the water at both ends and what grows along the sidewalks. */
static void gt_world(struct gt *g) {
    for (int r = 0; r < GT_SIZE; r++)
        for (int c = 0; c < GT_SIZE; c++) {
            int a = c % 16, s = r % 12, t = T_BUILDING;
            if (a < 4 || s < 3) t = T_ROAD;
            else if (a == 4 || (a == 15 && c > 0) || s == 3 || (s == 11 && r > 0)) t = T_SIDEWALK;
            if (r && r % 12 == 0 && c && c % 16 == 0) t = T_SUBWAY;
            g->grid[r][c] = (signed char)t;
        }
    for (int r = 0; r < GT_SIZE; r++)
        for (int c = 0; c < GT_SIZE; c++) {
            if (g->grid[r][c] != T_BUILDING) continue;
            int beside = 0;
            for (int d = -1; d <= 1; d += 2) { int x = c + d, a = x % 16; if (x >= 0 && (a == 4 || (a == 15 && x > 0))) beside = 1; }
            if (beside && gt_rand(g) % 5 == 0) g->grid[r][c] = T_BILLBOARD;
        }
    for (int r = 0; r < GT_SIZE; r++)
        for (int c = 0; c < GT_SIZE; c++) {
            int creek = r >= 106 && r < 112 && c < 88, bridge = c >= 32 && c < 36;
            if (r < 9 || (creek && !bridge)) g->grid[r][c] = T_WATER;
            else if (r == 9 || ((r == 105 || r == 112) && c < 88 && !bridge)) g->grid[r][c] = T_SIDEWALK;
            else if (creek) g->grid[r][c] = T_ROAD;
        }
    static const short kinds[6] = {R_FOOD, R_FOOD, R_MATERIALS, R_MATERIALS, R_MATERIALS, R_POWER};
    g->n_nodes = 0;
    for (int r = 0; r < GT_SIZE; r++)
        for (int c = 0; c < GT_SIZE; c++)
            if (g->grid[r][c] == T_SIDEWALK && gt_rand(g) % 40 == 0 && g->n_nodes < GT_NODES) {
                struct gt_node *n = &g->nodes[g->n_nodes++];
                n->col = (short)c; n->row = (short)r; n->kind = kinds[gt_rand(g) % 6]; n->left = (short)gt_most(n->kind); n->gone = 0;
            }
}

static int gt_name(struct gt *g) {
    int free[30], n = 0;
    for (int i = 0; i < 30; i++) { int used = 0; for (int k = 0; k < g->n_men; k++) used |= g->men[k].name == i; if (!used) free[n++] = i; }
    return n ? free[gt_rand(g) % (unsigned)n] : 0;
}
static void gt_arrive(struct gt *g, int col, int row) {
    if (g->n_men >= GT_CREW) return;
    int name = gt_name(g);
    struct gt_man *m = &g->men[g->n_men++];
    m->col = (short)col; m->row = (short)row; m->name = (short)name; m->gather = 0; m->at = m->len = 0;
}

/* level 0 easy, 1 medium, 2 hard: what you start with (and, in the program, how fast the clock runs) */
static void gt_new(struct gt *g, unsigned seed, int level) {
    g->seed = g->rng = seed ? seed : 1; g->tick = 0; g->level = level; g->won = 0; g->n_men = g->n_builds = 0;
    gt_world(g);
    static const int start[3][R_KINDS] = {{45, 60, 0}, {30, 40, 0}, {18, 24, 0}};
    for (int i = 0; i < R_KINDS; i++) g->res[i] = start[level][i];
    for (int i = 0; i < 4; i++) {
        int col = 64, row = 64, found = 0;
        for (int dc = 0; dc < 10 && !found; dc++)
            for (int dr = 0; dr < 10 && !found; dr++)
                if (gt_walk(g, 64 + dc + i, 64 + dr)) { col = 64 + dc + i; row = 64 + dr; found = 1; }
        gt_arrive(g, col, row);
    }
}

/* The shortest way over road and sidewalk, written as squares. 0 when there is none, or it is already there. */
static int gt_find(struct gt *g, int c0, int r0, int c1, int r1, unsigned short *path) {
    if ((c0 == c1 && r0 == r1) || !gt_walk(g, c0, r0) || !gt_walk(g, c1, r1)) return 0;
    for (int i = 0; i < GT_SIZE * GT_SIZE; i++) g->from[i] = 0;
    int head = 0, tail = 0, start = r0 * GT_SIZE + c0, end = r1 * GT_SIZE + c1;
    g->from[start] = (unsigned short)(start + 1); g->queue[tail++] = (unsigned short)start;
    static const int dc[4] = {0, 0, 1, -1}, dr[4] = {1, -1, 0, 0};
    for (int steps = 0; head < tail && steps < GT_STEPS && !g->from[end]; steps++) {
        int cur = g->queue[head++], c = cur % GT_SIZE, r = cur / GT_SIZE;
        for (int d = 0; d < 4 && !g->from[end]; d++) {
            int x = c + dc[d], y = r + dr[d];
            if (!gt_walk(g, x, y) || g->from[y * GT_SIZE + x]) continue;
            g->from[y * GT_SIZE + x] = (unsigned short)(cur + 1); g->queue[tail++] = (unsigned short)(y * GT_SIZE + x);
        }
    }
    if (!g->from[end]) return 0;
    int len = 0;
    for (int at = end; at != start; at = g->from[at] - 1) len++;
    int keep = len > GT_PATH ? GT_PATH : len, i = len;
    for (int at = end; at != start; at = g->from[at] - 1) if (--i < keep) path[i] = (unsigned short)at;
    return keep;
}

static struct gt_node *gt_near(struct gt *g, int col, int row) {
    for (int i = 0; i < g->n_nodes; i++) if (gt_abs(g->nodes[i].col - col) + gt_abs(g->nodes[i].row - row) <= 1) return &g->nodes[i];
    return 0;
}
static int gt_node_at(const struct gt *g, int col, int row) {   /* what a click there means: a patch with something left, a square round it */
    for (int i = 0; i < g->n_nodes; i++) if (g->nodes[i].left > 0 && gt_abs(g->nodes[i].col - col) <= 1 && gt_abs(g->nodes[i].row - row) <= 1) return i;
    return -1;
}

/* Send one of the crew: to a patch to gather it, or to a square. 0 when there is no way. */
static int gt_order(struct gt *g, int who, int col, int row) {
    if (who < 0 || who >= g->n_men) return 0;
    struct gt_man *m = &g->men[who];
    int node = gt_node_at(g, col, row), len = 0;
    unsigned short path[GT_PATH];
    if (node < 0) len = gt_find(g, m->col, m->row, col, row, path);
    else {
        static const int dc[5] = {0, 1, -1, 0, 0}, dr[5] = {0, 0, 0, 1, -1};
        int c = g->nodes[node].col, r = g->nodes[node].row;
        if (gt_abs(m->col - c) + gt_abs(m->row - r) <= 1) { m->gather = 1; m->at = m->len = 0; return 1; }   /* already there */
        for (int d = 0; d < 5 && !len; d++) len = gt_find(g, m->col, m->row, c + dc[d], r + dr[d], path);
    }
    if (!len) return 0;
    for (int i = 0; i < len; i++) m->path[i] = path[i];
    m->len = (short)len; m->at = 0; m->gather = node >= 0;
    return 1;
}

static int gt_afford(const struct gt *g, int kind) { for (int i = 0; i < R_KINDS; i++) if (g->res[i] < gt_cost[kind][i]) return 0; return 1; }
static int gt_can_place(struct gt *g, int kind, int col, int row) {
    if (kind < 0 || kind >= B_KINDS || g->n_builds >= GT_BUILDS) return 0;
    if (kind == B_DRILL) {   /* one drill to a patch */
        const struct gt_node *n = gt_near(g, col, row);
        if (!n) return 0;
        for (int i = 0; i < g->n_builds; i++) if (g->builds[i].kind == B_DRILL && gt_near(g, g->builds[i].col, g->builds[i].row) == n) return 0;
    }
    for (int r = row; r < row + gt_wide[kind]; r++)
        for (int c = col; c < col + gt_wide[kind]; c++) {
            if (!gt_walk(g, c, r)) return 0;
            for (int k = 0; k < g->n_men; k++) if (g->men[k].col == c && g->men[k].row == r) return 0;   /* never wall anyone in */
        }
    return gt_afford(g, kind);
}
static void gt_fill_tiles(struct gt *g, const struct gt_build *b, int tile) {
    for (int r = b->row; r < b->row + gt_wide[b->kind]; r++) for (int c = b->col; c < b->col + gt_wide[b->kind]; c++) g->grid[r][c] = (signed char)tile;
}
static int gt_place(struct gt *g, int kind, int col, int row) {
    if (!gt_can_place(g, kind, col, row)) return 0;
    for (int i = 0; i < R_KINDS; i++) g->res[i] -= gt_cost[kind][i];
    struct gt_build *b = &g->builds[g->n_builds++]; b->kind = (short)kind; b->col = (short)col; b->row = (short)row;
    gt_fill_tiles(g, b, T_BUILDING);
    for (int k = 0; k < g->n_men; k++) {   /* a way through the new walls is forgotten, not walked into */
        struct gt_man *m = &g->men[k];
        for (int i = m->at; i < m->len; i++) if (!gt_walk(g, m->path[i] % GT_SIZE, m->path[i] / GT_SIZE)) { m->at = m->len = 0; break; }
    }
    if (kind == B_CLOCK) g->won = 1;
    return 1;
}
static int gt_build_at(const struct gt *g, int col, int row) {
    for (int i = 0; i < g->n_builds; i++) { const struct gt_build *b = &g->builds[i]; if (col >= b->col && col < b->col + gt_wide[b->kind] && row >= b->row && row < b->row + gt_wide[b->kind]) return i; }
    return -1;
}
static int gt_demolish(struct gt *g, int col, int row) {
    int i = gt_build_at(g, col, row);
    if (i < 0) return 0;
    gt_fill_tiles(g, &g->builds[i], T_SIDEWALK);
    for (g->n_builds--; i < g->n_builds; i++) g->builds[i] = g->builds[i + 1];
    return 1;
}

/* One tick: machines, then a step each, then gathering, then perhaps someone new. Returns the newcomer's name + 1, or 0. */
static int gt_tick(struct gt *g) {
    int t = ++g->tick;
    for (int i = 0; i < g->n_builds; i++) {
        const struct gt_build *b = &g->builds[i];
        if (b->kind == B_GENERATOR && t % 2 == 0) g->res[R_POWER]++;
        else if (b->kind == B_DRILL && t % 4 == 0 && g->res[R_POWER] >= 1) {
            const struct gt_node *n = gt_near(g, b->col, b->row);
            if (n) { g->res[R_POWER]--; g->res[n->kind]++; }   /* a patch never runs dry under a drill */
        }
    }
    for (int k = 0; k < g->n_men; k++) { struct gt_man *m = &g->men[k]; if (m->at < m->len) { m->col = (short)(m->path[m->at] % GT_SIZE); m->row = (short)(m->path[m->at] / GT_SIZE); m->at++; } }
    for (int i = 0; i < g->n_nodes; i++) { struct gt_node *n = &g->nodes[i]; if (n->left <= 0 && ++n->gone >= 60) { n->left = (short)gt_most(n->kind); n->gone = 0; } }
    if (t % 4 == 0)
        for (int k = 0; k < g->n_men; k++) {
            const struct gt_man *m = &g->men[k];
            if (!m->gather) continue;
            for (int i = 0; i < g->n_nodes; i++) {
                struct gt_node *n = &g->nodes[i];
                if (n->left > 0 && gt_abs(n->col - m->col) + gt_abs(n->row - m->row) <= 1) { n->left--; g->res[n->kind]++; break; }
            }
        }
    if (t % GT_DAY == 0 && g->n_men && g->n_men < gt_beds(g) && g->res[R_FOOD] >= 10) {
        g->res[R_FOOD] -= 10;
        gt_arrive(g, g->men[0].col, g->men[0].row);
        return g->men[g->n_men - 1].name + 1;
    }
    return 0;
}

/* ---- keeping it: the seed rebuilds the town, then what has changed is laid over it ---- */
static int gt_put(char *d, int n, int v) { char t[12]; int k = 0; unsigned u = (unsigned)v; do t[k++] = (char)('0' + u % 10); while ((u /= 10)); while (k) d[n++] = t[--k]; d[n++] = ' '; return n; }
static int gt_save(const struct gt *g, char *d) {   /* d holds 8192 */
    const char *head = "gastown 1\n"; int n = 0;
    while (*head) d[n++] = *head++;
    n = gt_put(d, n, (int)(g->seed & 0x7fffffffu)); n = gt_put(d, n, g->level); n = gt_put(d, n, g->tick); n = gt_put(d, n, g->won);
    for (int i = 0; i < R_KINDS; i++) n = gt_put(d, n, g->res[i]);
    n = gt_put(d, n, g->n_men);
    for (int k = 0; k < g->n_men; k++) { n = gt_put(d, n, g->men[k].col); n = gt_put(d, n, g->men[k].row); n = gt_put(d, n, g->men[k].name); n = gt_put(d, n, g->men[k].gather); }
    n = gt_put(d, n, g->n_builds);
    for (int i = 0; i < g->n_builds; i++) { n = gt_put(d, n, g->builds[i].kind); n = gt_put(d, n, g->builds[i].col); n = gt_put(d, n, g->builds[i].row); }
    n = gt_put(d, n, g->n_nodes);
    for (int i = 0; i < g->n_nodes; i++) { n = gt_put(d, n, g->nodes[i].left); n = gt_put(d, n, g->nodes[i].gone); }
    d[n++] = '\n';
    return n;
}
static int gt_get(const char **p, int most, int *ok) {
    int v = 0, d = 0;
    while (**p >= '0' && **p <= '9' && v <= (0x7fffffff - 9) / 10) { v = v * 10 + *(*p)++ - '0'; d++; }
    if (!d || **p != ' ' || v > most) { *ok = 0; return 0; }
    (*p)++;
    return v;
}
/* d ends in a 0. 1 when the whole of it was good; 0 leaves the game to be started again. */
static int gt_load(struct gt *g, const char *d) {
    const char *head = "gastown 1\n", *p = d; int ok = 1;
    while (*head) if (*p++ != *head++) return 0;
    unsigned seed = (unsigned)gt_get(&p, 0x7fffffff, &ok); int level = gt_get(&p, 2, &ok);
    if (!ok || !seed) return 0;
    gt_new(g, seed, level);
    g->tick = gt_get(&p, 100000000, &ok); g->won = gt_get(&p, 1, &ok);
    for (int i = 0; i < R_KINDS; i++) g->res[i] = gt_get(&p, 100000000, &ok);
    int men = gt_get(&p, GT_CREW, &ok); g->n_men = 0;
    for (int k = 0; ok && k < men; k++) {
        struct gt_man *m = &g->men[g->n_men++];
        m->col = (short)gt_get(&p, GT_SIZE - 1, &ok); m->row = (short)gt_get(&p, GT_SIZE - 1, &ok); m->name = (short)gt_get(&p, 29, &ok); m->gather = (short)gt_get(&p, 1, &ok); m->at = m->len = 0;
    }
    int builds = gt_get(&p, GT_BUILDS, &ok);
    for (int i = 0; ok && i < builds; i++) {
        int kind = gt_get(&p, B_KINDS - 1, &ok), col = gt_get(&p, GT_SIZE - 2, &ok), row = gt_get(&p, GT_SIZE - 2, &ok);
        if (!ok) break;
        struct gt_build *b = &g->builds[g->n_builds++]; b->kind = (short)kind; b->col = (short)col; b->row = (short)row;
        gt_fill_tiles(g, b, T_BUILDING);
    }
    int nodes = gt_get(&p, GT_NODES, &ok);
    if (nodes != g->n_nodes) ok = 0;
    for (int i = 0; ok && i < nodes; i++) { g->nodes[i].left = (short)gt_get(&p, 15, &ok); g->nodes[i].gone = (short)gt_get(&p, 60, &ok); }
    return ok;
}
#endif
