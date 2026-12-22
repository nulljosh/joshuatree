/* toroid_life.h: Life on a torus, and the real Toroid's named patterns (16.5.0).
 *
 * The board is one bit per cell, up to 160x80, and both edges wrap. The
 * patterns are nulljosh/toroid's life.js PATTERNS, row for row, and
 * tl_stamp_centred clears the board and centres one the way its play page
 * does. tools/checks/toroid-life-check.py runs that repo's life.test.js
 * cases that apply here (the rules, still lifes, the oscillators' periods,
 * the glider's trip round a 20x20 torus, the gun, the R-pentomino, wrapping
 * stamps, and since 30.26.0 its other rules) against this header on the host. Pure: no globals, no I/O.
 */
#ifndef TOROID_LIFE_H
#define TOROID_LIFE_H

#define TL_MAXW 160
#define TL_MAXH 80
#define TL_ROWB (TL_MAXW / 8)

struct tl_board { int w, h, gen; unsigned char a[TL_MAXH][TL_ROWB], b[TL_MAXH][TL_ROWB]; int rule; };

/* 30.26.0: the real Toroid's seven rules (its Life.swift, Rule). Bit n of born is set when a dead cell with n neighbours
   comes alive, bit n of survive when a live one with n stays. Rule 0 is Conway's, and a cleared board keeps its rule. */
struct tl_rule { const char *name; unsigned short born, survive; };
#define TL_RULE_N 7
#define TL_N(a) (1u << (a))
static const struct tl_rule TL_RULES[TL_RULE_N] = {
    {"Conway's Life", TL_N(3), TL_N(2) | TL_N(3)},
    {"HighLife", TL_N(3) | TL_N(6), TL_N(2) | TL_N(3)},
    {"Day and Night", TL_N(3) | TL_N(6) | TL_N(7) | TL_N(8), TL_N(3) | TL_N(4) | TL_N(6) | TL_N(7) | TL_N(8)},
    {"Seeds", TL_N(2), 0},
    {"Maze", TL_N(3), TL_N(1) | TL_N(2) | TL_N(3) | TL_N(4) | TL_N(5)},
    {"Replicator", TL_N(1) | TL_N(3) | TL_N(5) | TL_N(7), TL_N(1) | TL_N(3) | TL_N(5) | TL_N(7)},
    {"Life without Death", TL_N(3), 0x1FF},
};

static inline int tl_wrap(int v, int n) { v %= n; return v < 0 ? v + n : v; }
static inline int tl_get(const struct tl_board *g, int x, int y) {
    x = tl_wrap(x, g->w); y = tl_wrap(y, g->h);
    return (g->a[y][x >> 3] >> (x & 7)) & 1;
}
static inline void tl_put(unsigned char (*m)[TL_ROWB], int x, int y, int v) {
    if (v) m[y][x >> 3] |= (unsigned char)(1u << (x & 7));
    else   m[y][x >> 3] &= (unsigned char)~(1u << (x & 7));
}
static inline void tl_set(struct tl_board *g, int x, int y, int v) { tl_put(g->a, tl_wrap(x, g->w), tl_wrap(y, g->h), v); }

static inline void tl_clear(struct tl_board *g) {
    for (int y = 0; y < TL_MAXH; y++) for (int i = 0; i < TL_ROWB; i++) g->a[y][i] = 0;
    g->gen = 0;
}
static inline int tl_bit(unsigned char (*m)[TL_ROWB], int x, int y) { return (m[y][x >> 3] >> (x & 7)) & 1; }
static inline void tl_step(struct tl_board *g) {
    const struct tl_rule *r = &TL_RULES[g->rule >= 0 && g->rule < TL_RULE_N ? g->rule : 0];
    for (int y = 0; y < g->h; y++) {
        int yu = (y + g->h - 1) % g->h, yd = (y + 1) % g->h;
        for (int x = 0; x < g->w; x++) {
            int xl = (x + g->w - 1) % g->w, xr = (x + 1) % g->w;
            int n = tl_bit(g->a, xl, yu) + tl_bit(g->a, x, yu) + tl_bit(g->a, xr, yu) + tl_bit(g->a, xl, y) + tl_bit(g->a, xr, y)
                  + tl_bit(g->a, xl, yd) + tl_bit(g->a, x, yd) + tl_bit(g->a, xr, yd);
            tl_put(g->b, x, y, ((tl_bit(g->a, x, y) ? r->survive : r->born) >> n) & 1);
        }
    }
    for (int y = 0; y < g->h; y++) for (int i = 0; i < TL_ROWB; i++) g->a[y][i] = g->b[y][i];
    g->gen++;
}
static inline int tl_population(const struct tl_board *g) {
    int n = 0;
    for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) n += tl_get(g, x, y);
    return n;
}

/* life.js's stamp: rows of "..O", any character but '.' and ' ' is alive, top-left at (x, y), wrapping. */
static inline void tl_stamp(struct tl_board *g, const char *const *rows, int nrows, int x, int y) {
    for (int dy = 0; dy < nrows; dy++)
        for (int dx = 0; rows[dy][dx]; dx++)
            if (rows[dy][dx] != '.' && rows[dy][dx] != ' ') tl_set(g, x + dx, y + dy, 1);
}

static const char *const TL_GLIDER[] = {".O.", "..O", "OOO"};
static const char *const TL_BLINKER[] = {"OOO"};
static const char *const TL_TOAD[] = {".OOO", "OOO."};
static const char *const TL_PULSAR[] = {
    "..OOO...OOO..", ".............", "O....O.O....O", "O....O.O....O",
    "O....O.O....O", "..OOO...OOO..", ".............", "..OOO...OOO..",
    "O....O.O....O", "O....O.O....O", "O....O.O....O", ".............",
    "..OOO...OOO.."};
static const char *const TL_GUN[] = {
    "........................O...........",
    "......................O.O...........",
    "............OO......OO............OO",
    "...........O...O....OO............OO",
    "OO........O.....O...OO..............",
    "OO........O...O.OO....O.O...........",
    "..........O.....O.......O...........",
    "...........O...O....................",
    "............OO......................"};
static const char *const TL_RPENT[] = {".OO", "OO.", ".O."};

struct tl_pattern { const char *name; const char *const *rows; int n; };
#define TL_PATTERN_N 6
static const struct tl_pattern TL_PATTERNS[TL_PATTERN_N] = {
    {"Glider", TL_GLIDER, 3}, {"Blinker", TL_BLINKER, 1}, {"Toad", TL_TOAD, 2},
    {"Pulsar", TL_PULSAR, 13}, {"Gosper gun", TL_GUN, 9}, {"R-pentomino", TL_RPENT, 3},
};

static inline int tl_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
/* The play page's picker: clear, then centre what fits, or start at 0 when the pattern is wider or taller. */
static inline void tl_stamp_centred(struct tl_board *g, int k) {
    const struct tl_pattern *p = &TL_PATTERNS[k];
    int pw = tl_strlen(p->rows[0]), x = (g->w - pw) / 2, y = (g->h - p->n) / 2;
    tl_clear(g);
    tl_stamp(g, p->rows, p->n, x > 0 ? x : 0, y > 0 ? y : 0);
}

#endif
