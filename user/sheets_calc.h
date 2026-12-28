/* sheets_calc.h, 42: the sums behind Sheets. A cell holds what was typed; one that starts with = is a formula over + - * /,
   brackets, cells (B7) and SUM, AVG, MIN, MAX and COUNT of cells and ranges (A1:C9).
   Numbers are whole millionths in 64 bits, shown to four places: apps are built with no floating point, money adds up
   exactly, and =1/3*3 still reads 1. A formula is worked out once and kept until a cell changes, so a column that leans on
   the one above it costs one pass, not two to the fortieth.
   ponytail: 8 columns by 40 rows, numbers up to nine million million. */
#define SH_COLS 8
#define SH_ROWS 40
#define SH_LEN 40
#define SH_ONE 1000000LL
enum { SH_OK, SH_BAD, SH_DIV0, SH_LOOP, SH_BIG };   /* what a cell shows instead of a number */
struct sheet {
    char cell[SH_ROWS][SH_COLS][SH_LEN];
    long long val[SH_ROWS][SH_COLS];          /* a formula's answer, once worked out */
    unsigned char state[SH_ROWS][SH_COLS];    /* 0 not yet, 1 being worked out, 2 + the error after */
};
struct sh_at { struct sheet *s; const char *p; int err, deep; };   /* deep: brackets and minus signs open in this cell */
#define SH_DEEP 8   /* 320 cells each leaning on the next stay inside the app's 1 MiB stack */
static long long sh_expr(struct sh_at *a);
static void sh_fail(struct sh_at *a, int why) { if (!a->err) a->err = why; }
static long long sh_add(struct sh_at *a, long long x, long long y) { long long r; if (__builtin_add_overflow(x, y, &r)) { sh_fail(a, SH_BIG); return 0; } return r; }
/* x * y in millionths without 128 bits: each is split into its whole and its part. Halves round away from nothing. */
static long long sh_mul(struct sh_at *a, long long x, long long y) {
    long long xw = x / SH_ONE, xp = x % SH_ONE, yw = y / SH_ONE, yp = y % SH_ONE, low = xp * yp, t, r;
    low = (low + (low < 0 ? -SH_ONE : SH_ONE) / 2) / SH_ONE;
    if (__builtin_mul_overflow(xw, yw, &t) || __builtin_mul_overflow(t, SH_ONE, &r) || __builtin_mul_overflow(xw, yp, &t) || __builtin_add_overflow(r, t, &r)
        || __builtin_mul_overflow(xp, yw, &t) || __builtin_add_overflow(r, t, &r) || __builtin_add_overflow(r, low, &r)) { sh_fail(a, SH_BIG); return 0; }
    return r;
}
/* x / y, a digit at a time past the point, so a big divisor does not overflow. */
static long long sh_div(struct sh_at *a, long long x, long long y) {
    if (!y) { sh_fail(a, SH_DIV0); return 0; }
    unsigned long long ux = x < 0 ? -(unsigned long long)x : (unsigned long long)x, uy = y < 0 ? -(unsigned long long)y : (unsigned long long)y;
    unsigned long long q = ux / uy, r = ux % uy;
    if (uy > 1000000000000000000ULL || q > 9000000000000ULL) { sh_fail(a, SH_BIG); return 0; }
    for (int i = 0; i < 6; i++) { r *= 10; q = q * 10 + r / uy; r %= uy; }
    if (r * 2 >= uy) q++;
    return (x < 0) != (y < 0) ? -(long long)q : (long long)q;
}
/* A plain number, "1250", "-3.5". 1 when the whole string is one. */
static int sh_number(const char **p, long long *out) {
    const char *s = *p; long long v = 0, f = SH_ONE; int neg = 0, any = 0;
    if (*s == '-') { neg = 1; s++; }
    for (; *s >= '0' && *s <= '9'; s++, any = 1) { if (v > 900000000000LL) return 0; v = v * 10 + (*s - '0'); }
    v *= SH_ONE;
    if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++, any = 1) { f /= 10; v += (*s - '0') * f; }
    if (!any) return 0;
    *p = s; *out = neg ? -v : v; return 1;
}
/* The value of a cell: *isnum is 0 for an empty one or words, which sums pass over. */
static long long sh_value(struct sheet *s, int r, int c, int *err, int *isnum) {
    const char *t = s->cell[r][c]; long long v = 0;
    *isnum = 0;
    if (*t != '=') { const char *p = t; if (sh_number(&p, &v) && !*p) { *isnum = 1; return v; } return 0; }
    if (s->state[r][c] == 1) { *err = SH_LOOP; return 0; }
    if (!s->state[r][c]) {
        s->state[r][c] = 1;
        struct sh_at a = {s, t + 1, SH_OK, 0};
        v = sh_expr(&a);
        while (*a.p == ' ') a.p++;
        if (*a.p) sh_fail(&a, SH_BAD);
        s->val[r][c] = a.err ? 0 : v;
        s->state[r][c] = (unsigned char)(2 + a.err);
    }
    if (s->state[r][c] > 2) { *err = s->state[r][c] - 2; return 0; }
    *isnum = 1; return s->val[r][c];
}
static int sh_ref(const char **p, int *r, int *c) {
    const char *s = *p; int col = (*s | 32) - 'a', row = 0;
    if (col < 0 || col >= SH_COLS || s[1] < '0' || s[1] > '9') return 0;
    for (s++; *s >= '0' && *s <= '9' && row <= SH_ROWS; s++) row = row * 10 + (*s - '0');
    if (row < 1 || row > SH_ROWS) return 0;
    *p = s; *r = row - 1; *c = col; return 1;
}
static void sh_skip(struct sh_at *a) { while (*a->p == ' ') a->p++; }
static long long sh_call(struct sh_at *a, int fn) {   /* 0 SUM, 1 AVG, 2 MIN, 3 MAX, 4 COUNT, 5 AVERAGE */
    long long sum = 0, lo = 0, hi = 0, n = 0;
    for (;;) {
        sh_skip(a);
        const char *at = a->p; int r, c, r2, c2, range = 0;
        if (sh_ref(&at, &r, &c) && *at == ':') { at++; if (sh_ref(&at, &r2, &c2)) { range = 1; a->p = at; } }
        if (range) {
            for (int i = r < r2 ? r : r2; i <= (r < r2 ? r2 : r); i++)
                for (int j = c < c2 ? c : c2; j <= (c < c2 ? c2 : c); j++) {
                    int isnum; long long v = sh_value(a->s, i, j, &a->err, &isnum);
                    if (!isnum) continue;
                    sum = sh_add(a, sum, v); if (!n || v < lo) lo = v; if (!n || v > hi) hi = v; n++;
                }
        } else {
            long long v = sh_expr(a);
            sum = sh_add(a, sum, v); if (!n || v < lo) lo = v; if (!n || v > hi) hi = v; n++;
        }
        sh_skip(a);
        if (*a->p != ',' || a->err) break;
        a->p++;
    }
    if (*a->p != ')') { sh_fail(a, SH_BAD); return 0; }
    a->p++;
    if (fn == 1 || fn == 5) return sh_div(a, sum, n * SH_ONE);
    return fn == 2 ? lo : fn == 3 ? hi : fn == 4 ? n * SH_ONE : sum;
}
static long long sh_atom(struct sh_at *a) {
    static const char names[6][9] = {"sum(", "avg(", "min(", "max(", "count(", "average("};
    long long v; int r, c;
    sh_skip(a);
    if (a->err) return 0;
    if (*a->p == '-' || *a->p == '(') {
        if (a->deep == SH_DEEP) { sh_fail(a, SH_BAD); return 0; }
        a->deep++;
        if (*a->p++ == '-') v = -sh_atom(a);
        else { v = sh_expr(a); sh_skip(a); if (*a->p != ')') sh_fail(a, SH_BAD); else a->p++; }
        a->deep--;
        return v;
    }
    for (int f = 0; f < 6; f++) {
        int i = 0; while (names[f][i] && (a->p[i] | (names[f][i] == '(' ? 0 : 32)) == names[f][i]) i++;
        if (!names[f][i]) { a->p += i; return sh_call(a, f); }
    }
    if (sh_ref(&a->p, &r, &c)) {
        int isnum; v = sh_value(a->s, r, c, &a->err, &isnum);
        if (!isnum && a->s->cell[r][c][0]) sh_fail(a, SH_BAD);   /* a word is not 0; an empty cell is */
        return v;
    }
    if (sh_number(&a->p, &v)) return v;
    sh_fail(a, SH_BAD); return 0;
}
static long long sh_term(struct sh_at *a) {
    long long v = sh_atom(a);
    for (sh_skip(a); !a->err && (*a->p == '*' || *a->p == '/'); sh_skip(a)) {
        char op = *a->p++; long long y = sh_atom(a);
        v = op == '*' ? sh_mul(a, v, y) : sh_div(a, v, y);
    }
    return v;
}
static long long sh_expr(struct sh_at *a) {
    long long v = sh_term(a);
    for (sh_skip(a); !a->err && (*a->p == '+' || *a->p == '-'); sh_skip(a)) {
        char op = *a->p++; long long y = sh_term(a);
        v = sh_add(a, v, op == '+' ? y : -y);
    }
    return v;
}
/* What the grid shows for a cell: its number, its words, or why there is no number. out holds SH_LEN. 1 for a number. */
static int sh_show(struct sheet *s, int r, int c, char *out) {
    static const char why[5][8] = {"", "#ERR", "#DIV/0", "#LOOP", "#BIG"};
    int err = SH_OK, isnum; long long v = sh_value(s, r, c, &err, &isnum); int n = 0;
    const char *t = err ? why[err] : s->cell[r][c];
    if (err || !isnum) { while (t[n] && n < SH_LEN - 1) { out[n] = t[n]; n++; } out[n] = 0; return 0; }
    unsigned long long u = v < 0 ? -(unsigned long long)v : (unsigned long long)v;
    u = (u + 50) / 100;   /* to four places */
    char d[24]; int k = 0; unsigned long long whole = u / 10000, frac = u % 10000;
    if (v < 0 && u) out[n++] = '-';
    do { d[k++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    while (k) out[n++] = d[--k];
    if (frac) { out[n++] = '.'; for (unsigned long long f = 1000; frac; f /= 10) { out[n++] = (char)('0' + frac / f); frac %= f; } }
    out[n] = 0;
    return 1;
}
static void sh_forget(struct sheet *s) { for (int r = 0; r < SH_ROWS; r++) for (int c = 0; c < SH_COLS; c++) s->state[r][c] = 0; }
static void sh_set(struct sheet *s, int r, int c, const char *t) {
    int i = 0; for (; t[i] && i < SH_LEN - 1; i++) s->cell[r][c][i] = t[i];
    s->cell[r][c][i] = 0; sh_forget(s);
}
/* CSV in and out: the formulas are saved as typed, a field with a comma, quote or break in quotes. sh_load is 0 when the
   file holds more than the grid does: saving it then would throw that away. */
static int sh_load(struct sheet *s, const char *t, int len) {
    for (unsigned i = 0; i < sizeof *s; i++) ((char *)s)[i] = 0;
    int r = 0, c = 0, n = 0, q = 0, whole = 1;
    for (int i = 0; i < len; i++) {
        char ch = t[i];
        if (q) { if (ch == '"') { if (i + 1 < len && t[i + 1] == '"') i++; else { q = 0; continue; } } }
        else if (ch == '"' && !n) { q = 1; continue; }
        else if (ch == ',') { c++; n = 0; continue; }
        else if (ch == '\n') { r++; c = 0; n = 0; continue; }
        else if (ch == '\r') continue;
        if (ch && r < SH_ROWS && c < SH_COLS && n < SH_LEN - 1) s->cell[r][c][n++] = ch;
        else whole = 0;
    }
    return whole;
}
static int sh_save(const struct sheet *s, char *out, int max) {   /* the bytes written; empty cells at a row's end and empty rows at the end are left off */
    int o = 0, last = -1;
    for (int r = 0; r < SH_ROWS; r++) for (int c = 0; c < SH_COLS; c++) if (s->cell[r][c][0]) last = r;
    for (int r = 0; r <= last; r++) {
        int end = 0; for (int c = 0; c < SH_COLS; c++) if (s->cell[r][c][0]) end = c;
        for (int c = 0; c <= end; c++) {
            const char *t = s->cell[r][c]; int q = 0; for (int i = 0; t[i]; i++) if (t[i] == ',' || t[i] == '"' || t[i] == '\n' || t[i] == '\r') q = 1;
            if (o + 2 * SH_LEN + 4 > max) return o;
            if (c) out[o++] = ',';
            if (q) out[o++] = '"';
            for (int i = 0; t[i]; i++) { if (t[i] == '"') out[o++] = '"'; out[o++] = t[i]; }
            if (q) out[o++] = '"';
        }
        out[o++] = '\n';
    }
    return o;
}
