/* pan: a graphing calculator, as a ring-3 program (30.43.0, the Pi).
 *
 * Joshua's Pan (pan.jaybulb.com): type an equation on the left and it draws on the right. No network, nothing to load.
 *   x^2, y = sin(x)      a curve: one height for each column
 *   x^2 + y^2 = 9        any equation in x and y: the line where the two sides meet, by marching squares
 *   y > x^2              the same line, with the side where it is true shaded
 *   r = 1 + cos(t)       polar: t runs 0 to 4 pi
 * A line is compiled once into a short program for a stack machine, then run for each point. The line is at most LINE_MAX
 * bytes, so the program, its stack and the parser's depth are all bounded by that; anything that does not parse draws nothing.
 * Not here yet: sliders, lists, f(x) = names, points and Pan's patterns.
 * tools/checks/arm64-pan-check.py types each kind and measures the picture. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/maths.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FAF8F6u)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x0075726Eu)
#define FIELD (dark ? 0x002C2C2Eu : 0x00FFFFFFu)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)

#define ROWS 6
#define LINE_MAX 44
#define SIDE 176    /* the list's width */
#define ROW_H 40
#define FOOT 34
#define CELL 3      /* marching squares: window pixels a side */
#define COLS_MAX 1024

enum { NONE, CURVE, AREA, POLAR, BAD };
enum { NUM, X, Y, T, ADD, SUB, MUL, DIV, POW, NEG, SIN, COS, TAN, ATAN, SQRT, ABS, LN, LOG, EXP };
static const char fname[][5] = {"sin", "cos", "tan", "atan", "sqrt", "abs", "ln", "log", "exp"};   /* in the order of SIN on */
struct op { int code; double v; };
struct row { char s[LINE_MAX + 1]; int n, kind, side, nops; struct op ops[2 * LINE_MAX + 8]; };   /* side: AREA shades where f > 0 */

static struct jt_window_info win JT_DATA;
static struct row rows[ROWS] JT_DATA = {{.s = "sin(x)", .n = 6}, {.s = "x^2 + y^2 = 9", .n = 13}};
static int sel JT_DATA, graph JT_DATA;            /* graph: the arrow keys move the picture, not the list */
static double cx JT_DATA, cy JT_DATA, unit JT_DATA;   /* the middle of the picture, and how much one window pixel is worth */
static int mark JT_DATA, mx JT_DATA, my JT_DATA;  /* a clicked point, in window pixels from the picture's corner */
static int GX JT_DATA, GW JT_DATA, GH JT_DATA;
static double above[COLS_MAX] JT_DATA, below[COLS_MAX] JT_DATA;

static unsigned ink(int i) {
    static const unsigned light[ROWS] = {0x000074D9u, 0x00E0352Bu, 0x001E9E31u, 0x00D96A0Bu, 0x003D9970u, 0x00001F3Fu};
    static const unsigned night[ROWS] = {0x0047A5FFu, 0x00FF6B61u, 0x004FD964u, 0x00FFA04Du, 0x0063C99Cu, 0x00A9C4E0u};
    return dark ? night[i] : light[i];
}
static unsigned mix(unsigned a, unsigned b) {   /* one part a to five of b */
    unsigned o = 0;
    for (int s = 0; s < 24; s += 8) o |= (((a >> s & 255) + 5 * (b >> s & 255)) / 6) << s;
    return o;
}
static int finite_(double v) { return v == v && v < 1e300 && v > -1e300; }
static double floor_(double v) { double i = (double)(long long)v; return i > v ? i - 1 : i; }

/* ---- a line into a program ---- */
static const char *at JT_DATA;
static struct op *ops JT_DATA;
static int nops JT_DATA, bad JT_DATA, seen JT_DATA;   /* seen: bit 0 x, 1 y, 2 t */
static void emit(int code, double v) {
    if (nops >= 2 * LINE_MAX + 8) { bad = 1; return; }
    ops[nops].code = code; ops[nops++].v = v;
}
static char peek(void) { while (*at == ' ') at++; return *at; }
static int word(const char *w) { int i = 0; while (w[i] && at[i] == w[i]) i++; if (w[i]) return 0; at += i; return 1; }
static void sum(void);
static void factor(void);
static void atom(void) {
    char c = peek();
    if ((c >= '0' && c <= '9') || c == '.') {
        double v = 0, p = 1; int d = 0;
        for (; *at >= '0' && *at <= '9'; at++, d++) v = v * 10 + (*at - '0');
        if (*at == '.') for (at++; *at >= '0' && *at <= '9'; at++, d++) v += (*at - '0') * (p /= 10);
        if (!d) bad = 1;
        emit(NUM, v); return;
    }
    if (c == '(') { at++; sum(); if (peek() == ')') at++; else bad = 1; return; }
    static const char order[] = {3, 4, 0, 1, 2, 5, 7, 6, 8};   /* atan and sqrt before their shorter neighbours */
    for (unsigned i = 0; i < sizeof order; i++) if (word(fname[(int)order[i]])) { factor(); emit(SIN + order[i], 0); return; }
    if (word("theta") || word("t")) { seen |= 4; emit(T, 0); }
    else if (word("pi")) emit(NUM, PI);
    else if (word("e")) emit(NUM, 2.71828182845904523536);
    else if (word("x")) { seen |= 1; emit(X, 0); }
    else if (word("y")) { seen |= 2; emit(Y, 0); }
    else { bad = 1; if (*at) at++; }
}
static void factor(void) {   /* a power, which binds tighter than a minus before it: -x^2 is -(x^2) */
    if (peek() == '-') { at++; factor(); emit(NEG, 0); return; }
    atom();
    if (peek() == '^') { at++; factor(); emit(POW, 0); }
}
static void product(void) {
    factor();
    while (!bad) {
        char c = peek();
        if (c == '*' || c == '/') { at++; factor(); emit(c == '*' ? MUL : DIV, 0); }
        else if (c == '(' || c == '.' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) { factor(); emit(MUL, 0); }   /* 2x, x sin(x) */
        else break;
    }
}
static void sum(void) {
    product();
    while (!bad && (peek() == '+' || *at == '-')) { char c = *at++; product(); emit(c == '+' ? ADD : SUB, 0); }
}
static void compile(struct row *r) {
    static char l[LINE_MAX + 1] JT_DATA;
    int rel = 0, eq = 0;
    for (int i = 0; i <= r->n; i++) l[i] = r->s[i] >= 'A' && r->s[i] <= 'Z' ? (char)(r->s[i] + 32) : r->s[i];
    ops = r->ops; nops = bad = seen = 0; at = l; r->side = 0;
    if (!peek()) { r->kind = NONE; r->nops = 0; return; }
    if (word("y")) { if (peek() == '=') { eq = 1; at++; } else at = l; }   /* y = ... */
    else if (word("r")) { if (peek() == '=') { eq = 2; at++; } else bad = 1; }
    sum();
    if (!eq && (rel = peek()) && !bad) {
        if (rel != '=' && rel != '<' && rel != '>') bad = 1;
        at++; if (rel != '=' && *at == '=') at++;
        sum(); emit(SUB, 0);
        r->side = rel == '>' ? 1 : rel == '<' ? -1 : 0;
    }
    if (peek()) bad = 1;
    r->nops = nops;
    r->kind = eq == 2 ? (seen & 3 ? BAD : POLAR) : rel ? AREA : !(seen & 2) ? CURVE : eq ? AREA : BAD;
    if (r->kind == AREA && eq) { emit(Y, 0); emit(SUB, 0); r->nops = nops; }   /* y = something with y in it */
    if ((r->kind != POLAR && (seen & 4)) || bad) r->kind = BAD;
}
static double run(const struct row *r, double x, double y, double t) {
    double s[2 * LINE_MAX + 9]; int n = 0;
    for (int i = 0; i < r->nops; i++) {
        const struct op *o = &r->ops[i];
        switch (o->code) {
        case NUM: s[n++] = o->v; break;
        case X: s[n++] = x; break;
        case Y: s[n++] = y; break;
        case T: s[n++] = t; break;
        case ADD: n--; s[n - 1] += s[n]; break;
        case SUB: n--; s[n - 1] -= s[n]; break;
        case MUL: n--; s[n - 1] *= s[n]; break;
        case DIV: n--; s[n - 1] /= s[n]; break;
        case POW: n--; s[n - 1] = m_pow(s[n - 1], s[n]); break;
        case NEG: s[n - 1] = -s[n - 1]; break;
        case SIN: s[n - 1] = m_sin(s[n - 1]); break;
        case COS: s[n - 1] = m_cos(s[n - 1]); break;
        case TAN: s[n - 1] = m_sin(s[n - 1]) / m_cos(s[n - 1]); break;
        case ATAN: s[n - 1] = m_atan(s[n - 1]); break;
        case SQRT: s[n - 1] = m_sqrt(s[n - 1]); break;
        case ABS: s[n - 1] = m_abs(s[n - 1]); break;
        case LN: s[n - 1] = m_ln(s[n - 1]); break;
        case LOG: s[n - 1] = m_ln(s[n - 1]) / 2.30258509299404568402; break;
        case EXP: s[n - 1] = m_exp(s[n - 1]); break;
        }
    }
    return s[0];
}

/* ---- the picture: window pixels from its own corner, fractions allowed ---- */
static double wx(double px) { return cx + (px - GW / 2) * unit; }
static double wy(double py) { return cy - (py - GH / 2) * unit; }
static double px_(double x) { return (x - cx) / unit + GW / 2; }
static double py_(double y) { return (cy - y) / unit + GH / 2; }
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void grect(int x, int y, int w, int h, unsigned c) {   /* a rectangle in the picture, cut to it */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > GW) w = GW - x;
    if (y + h > GH) h = GH - y;
    if (w > 0 && h > 0) rect(GX + x, y, w, h, c);
}
static void seg(double x0, double y0, double x1, double y1, unsigned c) {   /* a line two pixels thick */
    if (!finite_(x0 + y0 + x1 + y1)) return;
    double lo = -4, hi = GH + 4;
    if ((y0 < lo && y1 < lo) || (y0 > hi && y1 > hi)) return;
    if (y0 < lo) { x0 += (x1 - x0) * (lo - y0) / (y1 - y0); y0 = lo; } else if (y0 > hi) { x0 += (x1 - x0) * (hi - y0) / (y1 - y0); y0 = hi; }
    if (y1 < lo) { x1 = x0 + (x1 - x0) * (lo - y0) / (y1 - y0); y1 = lo; } else if (y1 > hi) { x1 = x0 + (x1 - x0) * (hi - y0) / (y1 - y0); y1 = hi; }
    if ((x0 < -4 && x1 < -4) || (x0 > GW + 4 && x1 > GW + 4) || m_abs(x1 - x0) > 4 * GW) return;
    int k = jt_scale(&win), n = (int)((m_abs(x1 - x0) > m_abs(y1 - y0) ? m_abs(x1 - x0) : m_abs(y1 - y0)) * k) + 1;
    for (int i = 0; i <= n; i++) {
        int x = (int)((x0 + (x1 - x0) * i / n + 8) * k) - 9 * k + k / 2, y = (int)((y0 + (y1 - y0) * i / n + 8) * k) - 9 * k + k / 2;
        if (x < 0 || y < 0 || x + 2 * k > GW * k || y + 2 * k > GH * k) continue;
        jt_fill_dev(&win, GX * k + x, y, 2 * k, 2 * k, c);
    }
}

static int number(char *b, double v) {   /* up to four decimals, or a power of ten when that says nothing */
    int n = 0, e = 0;
    if (!finite_(v)) { b[0] = '-'; b[1] = 0; return 1; }
    if (v < 0) { b[n++] = '-'; v = -v; }
    if (v && (v >= 1e6 || v < 1e-3)) { while (v >= 10) { v /= 10; e++; } while (v < 1) { v *= 10; e--; } }
    long long q = (long long)(v * 10000 + 0.5), w = q / 10000, f = q % 10000;
    char t[24]; int k = 0;
    do t[k++] = (char)('0' + w % 10); while ((w /= 10));
    while (k) b[n++] = t[--k];
    if (f) { b[n++] = '.'; for (int d = 1000; f; d /= 10) { b[n++] = (char)('0' + f / d); f %= d; } }
    if (e) { b[n++] = 'e'; if (e < 0) { b[n++] = '-'; e = -e; } if (e > 9) b[n++] = (char)('0' + e / 10); b[n++] = (char)('0' + e % 10); }
    b[n] = 0;
    return n;
}
static void grid(void) {
    double want = 60 * unit, step = 1;   /* lines 1, 2 or 5 times a power of ten apart, at least 60 px */
    while (step > want) step /= 10;
    while (step * 10 <= want) step *= 10;
    step *= want <= step ? 1 : want <= 2 * step ? 2 : want <= 5 * step ? 5 : 10;
    char b[40];
    int ax = (int)px_(0), ay = (int)py_(0);
    if (px_(0) < 0) ax = -9; else if (px_(0) > GW) ax = GW + 9;
    if (py_(0) < 0) ay = -9; else if (py_(0) > GH) ay = GH + 9;
    double x0 = floor_(wx(0) / step), y0 = floor_(wy(GH) / step);
    for (int i = 0; i < 64; i++) { double p = px_((x0 + i) * step); if (p > GW) break; grect((int)p, 0, 1, GH, RULE); }
    for (int i = 0; i < 64; i++) { double p = py_((y0 + i) * step); if (p < 0) break; if (p < GH) grect(0, (int)p, GW, 1, RULE); }
    grect(ax, 0, 1, GH, HINT); grect(0, ay, GW, 1, HINT);
    int ly = ay + 3 < 2 ? 2 : ay + 3 > GH - 20 ? GH - 20 : ay + 3;
    for (int i = 0; i < 64; i++) {
        double p = px_((x0 + i) * step); if (p > GW) break;
        if (x0 + i == 0) continue;
        number(b, (x0 + i) * step); int w = jt_text_width(JT_FACE_BODY, b), l = (int)p - w / 2;
        if (l > 2 && l + w < GW - 2) jt_text_draw(&win, JT_FACE_BODY, GX + l, ly, HINT, b);
    }
    for (int i = 0; i < 64; i++) {
        double p = py_((y0 + i) * step); if (p < 0) break;
        if (y0 + i == 0 || p > GH - 22 || p < 10) continue;
        number(b, (y0 + i) * step); int w = jt_text_width(JT_FACE_BODY, b), l = ax - w - 5;
        l = l < 3 ? 3 : l > GW - w - 3 ? GW - w - 3 : l;
        jt_text_draw(&win, JT_FACE_BODY, GX + l, (int)p - 9, HINT, b);
    }
}
static void curve(const struct row *r, unsigned c) {
    int n = 2 * GW; double pv = run(r, wx(0), 0, 0);
    for (int i = 1; i <= n; i++) {
        double p = i / 2.0, v = run(r, wx(p), 0, 0);
        if (finite_(v) && finite_(pv)) {
            double a = py_(pv), b = py_(v), m = run(r, wx(p - 0.25), 0, 0);
            /* a jump, not a climb: the middle is outside both ends, or still at one of them (tan, 1/x) */
            int jump = m_abs(a - b) > GH / 2 && (!finite_(m) || (m > v && m > pv) || (m < v && m < pv));
            if (!jump) seg(p - 0.5, a, p, b, c);
        }
        pv = v;
    }
}
static void polar(const struct row *r, unsigned c) {
    double ox = 0, oy = 0;
    for (int i = 0; i <= 2880; i++) {
        double t = i * PI / 720, d = run(r, 0, 0, t), x = px_(d * m_cos(t)), y = py_(d * m_sin(t));
        if (!finite_(d)) x = NAN_;
        if (i) seg(ox, oy, x, y, c);
        ox = x; oy = y;
    }
}
static void area(const struct row *r, unsigned c, int shade) {   /* first call: the tint, second: the line over it */
    int n = GW / CELL + 1, m = GH / CELL + 1;
    if (n >= COLS_MAX) n = COLS_MAX - 1;
    for (int i = 0; i <= n; i++) above[i] = run(r, wx(i * CELL), wy(0), 0);
    for (int j = 0; j < m; j++) {
        for (int i = 0; i <= n; i++) below[i] = run(r, wx(i * CELL), wy((j + 1) * CELL), 0);
        for (int i = 0; i < n; i++) {
            double v[4] = {above[i], above[i + 1], below[i + 1], below[i]};   /* round the cell from the top left */
            int pos = 0, ok = 1;
            for (int q = 0; q < 4; q++) { if (!finite_(v[q])) ok = 0; else if (v[q] * (r->side < 0 ? -1 : 1) > 0) pos++; }
            if (shade) {
                unsigned t = mix(c, BG);
                if (ok && pos == 4) grect(i * CELL, j * CELL, CELL, CELL, t);
                else if (pos || !ok) for (int a = 0; a < CELL * CELL; a++) {
                    int x = i * CELL + a % CELL, y = j * CELL + a / CELL; double f = run(r, wx(x + 0.5), wy(y + 0.5), 0) * r->side;
                    if (finite_(f) && f > 0) grect(x, y, 1, 1, t);
                }
                continue;
            }
            if (!ok || !pos || pos == 4) {
                if (!ok || pos) continue;
                int z = 0; for (int q = 0; q < 4; q++) z += v[q] == 0;
                if (!z) continue;
            }
            static const signed char ox[5] = {0, 1, 1, 0, 0}, oy[5] = {0, 0, 1, 1, 0};
            double hx[4], hy[4]; int h = 0;
            for (int q = 0; q < 4; q++) {
                double a = v[q], b = v[(q + 1) & 3];
                if ((a > 0) == (b > 0)) continue;
                double f = a / (a - b), x = (i + ox[q] + (ox[q + 1] - ox[q]) * f) * CELL, y = (j + oy[q] + (oy[q + 1] - oy[q]) * f) * CELL;
                double g = m_abs(run(r, wx(x), wy(y), 0));
                if (!(g <= m_abs(a) || g <= m_abs(b))) continue;   /* the sign flips through infinity: a pole, not a crossing */
                hx[h] = x; hy[h++] = y;
            }
            if (h >= 2) seg(hx[0], hy[0], hx[1], hy[1], c);
            if (h == 4) seg(hx[2], hy[2], hx[3], hy[3], c);
        }
        for (int i = 0; i <= n; i++) above[i] = below[i];
    }
}

static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height;
    GX = W >= 420 ? SIDE : W * 2 / 5; GW = W - GX; GH = H - FOOT;
    if (!(unit > 0)) unit = 20.0 / GW;
    rect(0, 0, W, H, BG);
    for (int i = 0; i < ROWS; i++) if (rows[i].kind == AREA && rows[i].side) area(&rows[i], ink(i), 1);
    grid();
    for (int i = 0; i < ROWS; i++) {
        if (rows[i].kind == CURVE) curve(&rows[i], ink(i));
        else if (rows[i].kind == POLAR) polar(&rows[i], ink(i));
        else if (rows[i].kind == AREA) area(&rows[i], ink(i), 0);
    }
    char b[96];
    if (mark && mx < GW && my < GH) {
        double x = wx(mx), y = wy(my);
        if (rows[sel].kind == CURVE) { double v = run(&rows[sel], x, 0, 0); if (finite_(v)) y = v; }   /* on the picked curve */
        double p = py_(y);
        if (p > 5 && p < GH - 5) jt_disc(&win, GX + mx, (int)p, 5, ink(sel));
        int n = 0; b[n++] = 'x'; b[n++] = ' '; n += number(b + n, x);
        b[n++] = ' '; b[n++] = ' '; b[n++] = ' '; b[n++] = 'y'; b[n++] = ' '; number(b + n, y);
        int w = jt_text_width(JT_FACE_BODY, b);
        grect(GW - w - 20, 6, w + 14, 24, FIELD); jt_text_draw(&win, JT_FACE_BODY, GX + GW - w - 13, 9, INK, b);
    }
    rect(0, 0, GX, H, BG); rect(GX - 1, 0, 1, GH, RULE); rect(0, GH, W, 1, RULE);
    for (int i = 0; i < ROWS; i++) {
        int y = 8 + i * ROW_H; const char *s = rows[i].s;
        if (y + ROW_H > GH) break;
        if (i == sel) { rect(6, y, GX - 14, ROW_H - 6, graph ? RULE : ink(i)); rect(7, y + 1, GX - 16, ROW_H - 8, FIELD); }
        jt_disc(&win, 18, y + 17, 5, rows[i].kind == NONE || rows[i].kind == BAD ? RULE : ink(i));
        while (*s && jt_text_width(JT_FACE_BODY, s) > GX - 50) s++;   /* the end of a long line, where the typing is */
        int x = jt_text_draw(&win, JT_FACE_BODY, 30, y + 8, INK, s);
        if (i == sel && !graph) rect(x + 1, y + 8, 2, 18, ink(i));
    }
    const char *f = rows[sel].kind == BAD ? "that does not read as an equation yet   up/down picks a line"
        : graph ? "arrows move   + and - zoom   0 starts over   tab types again" : "type an equation   up/down picks a line   tab moves the graph   drag and scroll work too";
    jt_text_draw(&win, JT_FACE_BODY, 14, H - 26, HINT, jt_text_hints(JT_FACE_BODY, f, W - 28, b));
}

static void read_row(int i) {
    static const char *const kinds[] = {"empty", "curve", "equation", "polar", "unread"};
    compile(&rows[i]);
    char l[32]; int n = 0;
    for (const char *s = "pan: row "; *s; s++) l[n++] = *s;
    l[n++] = (char)('1' + i); l[n++] = ' ';
    for (const char *s = kinds[rows[i].kind]; *s; s++) l[n++] = *s;
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
static void zoom(double by) { double u = unit * by; if (u > 1e-7 && u < 1e5) unit = u; }
static void slide(double dx, double dy) {
    double x = cx + dx * unit, y = cy + dy * unit;
    if (m_abs(x) < 1e6 && m_abs(y) < 1e6) { cx = x; cy = y; }
}
static int graph_key(int k) {
    if (k == JT_KEY_LEFT) slide(-40, 0);
    else if (k == JT_KEY_RIGHT) slide(40, 0);
    else if (k == JT_KEY_UP) slide(0, 40);
    else if (k == JT_KEY_DOWN) slide(0, -40);
    else if (k == '+' || k == '=') zoom(0.8);
    else if (k == '-') zoom(1.25);
    else if (k == '0') { cx = cy = 0; unit = 0; }
    else return 0;
    mark = 0;
    return 1;
}
static int type_key(int k) {
    struct row *r = &rows[sel];
    if (k == '\n' || k == JT_KEY_ENTER || k == JT_KEY_DOWN) { if (sel < ROWS - 1) sel++; return 1; }
    if (k == JT_KEY_UP) { if (sel) sel--; return 1; }
    if (k == '\b' || k == 127) { if (r->n) r->s[--r->n] = 0; }
    else if (k >= ' ' && k <= '~' && r->n < LINE_MAX) { r->s[r->n++] = (char)k; r->s[r->n] = 0; }
    else return 0;
    read_row(sel);
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "pan: no window\n", 15); jt_exit(1); }
    for (int i = 0; i < ROWS; i++) if (rows[i].n) read_row(i);
    draw();
    unsigned flags = JT_POLL_PRESENT;
    int lx = 0, ly = 0, held = 0;   /* where a drag of the picture was last */
    int stale = 0;                  /* the picture waits until no key or move does: one drawing for a burst of them */
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (stale || jt_dark() != dark) { stale = 0; draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        int inside = ev.a >= GX && ev.b >= 0 && ev.b < GH;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            held = inside;
            if (inside) { mark = 1; mx = lx = ev.a - GX; my = ly = ev.b; if (my >= GH) my = GH - 1; lx += GX; }
            else if (ev.b >= 8 && (ev.b - 8) / ROW_H < ROWS && ev.b < GH) { sel = (ev.b - 8) / ROW_H; graph = 0; }
            else continue;
        } else if (ev.kind == JT_EV_DRAG && held) { slide(lx - ev.a, ev.b - ly); lx = ev.a; ly = ev.b; mark = 0; }
        else if (ev.kind == JT_EV_WHEEL) { zoom(ev.a > 0 ? 0.8 : 1.25); mark = 0; }
        else if (ev.kind == JT_EV_KEY) {
            if (ev.a == JT_KEY_ESC) break;
            if (ev.a == '\t') graph = !graph;
            else if (!(graph ? graph_key(ev.a) : type_key(ev.a))) continue;
        } else continue;
        stale = 1;
    }
    jt_write(1, "pan: closed\n", 12);
    jt_exit(0);
}
