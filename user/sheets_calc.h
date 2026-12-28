/* sheets_calc.h, 42: the sums behind Sheets. A cell holds what was typed; one that starts with = is a formula over + - * /,
   brackets, cells (B7) and SUM, AVG, MIN, MAX and COUNT of cells and ranges (A1:C9).
   Numbers are whole ten-thousandths in 64 bits: apps are built with no floating point, and money adds up exactly.
   ponytail: 8 columns by 40 rows, four decimals, every value worked out again each time it is asked for. */
#define SH_COLS 8
#define SH_ROWS 40
#define SH_LEN 40
#define SH_ONE 10000LL
enum { SH_OK, SH_BAD, SH_DIV0, SH_LOOP, SH_BIG };   /* what a cell shows instead of a number */
struct sheet { char cell[SH_ROWS][SH_COLS][SH_LEN]; unsigned char busy[SH_ROWS][SH_COLS]; };
struct sh_at { struct sheet *s; const char *p; int err, depth; };
static long long sh_expr(struct sh_at *a);
static void sh_fail(struct sh_at *a, int why) { if (!a->err) a->err = why; }
static long long sh_mul(struct sh_at *a, long long x, long long y) {
    long long whole, part, r;
    if (__builtin_mul_overflow(x / SH_ONE, y, &whole) || __builtin_mul_overflow(x % SH_ONE, y, &part) || __builtin_add_overflow(whole, part / SH_ONE, &r)) { sh_fail(a, SH_BIG); return 0; }
    return r;
}
static long long sh_div(struct sh_at *a, long long x, long long y) {
    long long q, r;
    if (!y) { sh_fail(a, SH_DIV0); return 0; }
    if (__builtin_mul_overflow(x / y, SH_ONE, &q) || __builtin_mul_overflow(x % y, SH_ONE, &r) || __builtin_add_overflow(q, r / y, &q)) { sh_fail(a, SH_BIG); return 0; }
    return q;
}
static long long sh_add(struct sh_at *a, long long x, long long y) { long long r; if (__builtin_add_overflow(x, y, &r)) { sh_fail(a, SH_BIG); return 0; } return r; }
/* A plain number, "1250", "-3.5". 1 when the whole string is one. */
static int sh_number(const char **p, long long *out) {
    const char *s = *p; long long v = 0, f = SH_ONE; int neg = 0, any = 0;
    if (*s == '-') { neg = 1; s++; }
    for (; *s >= '0' && *s <= '9'; s++, any = 1) { if (v > 90000000000000LL) return 0; v = v * 10 + (*s - '0'); }
    v *= SH_ONE;
    if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++, any = 1) { f /= 10; v += (*s - '0') * f; }
    if (!any) return 0;
    *p = s; *out = neg ? -v : v; return 1;
}
/* The value of a cell: *isnum is 0 for an empty one or words, which sums pass over. */
static long long sh_value(struct sheet *s, int r, int c, int depth, int *err, int *isnum) {
    const char *t = s->cell[r][c]; long long v = 0;
    *isnum = 0;
    if (*t != '=') { const char *p = t; if (sh_number(&p, &v) && !*p) { *isnum = 1; return v; } return 0; }
    if (s->busy[r][c] || depth > 32) { *err = SH_LOOP; return 0; }
    s->busy[r][c] = 1;
    struct sh_at a = {s, t + 1, SH_OK, depth + 1};
    v = sh_expr(&a);
    while (*a.p == ' ') a.p++;
    if (*a.p) sh_fail(&a, SH_BAD);
    s->busy[r][c] = 0;
    if (a.err) { *err = a.err; return 0; }
    *isnum = 1; return v;
}
static int sh_ref(const char **p, int *r, int *c) {
    const char *s = *p; int col = (*s | 32) - 'a', row = 0;
    if (col < 0 || col >= SH_COLS || s[1] < '0' || s[1] > '9') return 0;
    for (s++; *s >= '0' && *s <= '9' && row <= SH_ROWS; s++) row = row * 10 + (*s - '0');
    if (row < 1 || row > SH_ROWS) return 0;
    *p = s; *r = row - 1; *c = col; return 1;
}
static void sh_skip(struct sh_at *a) { while (*a->p == ' ') a->p++; }
static long long sh_call(struct sh_at *a, int fn) {   /* 0 SUM, 1 AVG, 2 MIN, 3 MAX, 4 COUNT */
    long long sum = 0, lo = 0, hi = 0, n = 0;
    for (;;) {
        sh_skip(a);
        const char *at = a->p; int r, c, r2, c2, range = 0;
        if (sh_ref(&at, &r, &c) && *at == ':') { at++; if (sh_ref(&at, &r2, &c2)) { range = 1; a->p = at; } }
        if (range) {
            for (int i = r < r2 ? r : r2; i <= (r < r2 ? r2 : r); i++)
                for (int j = c < c2 ? c : c2; j <= (c < c2 ? c2 : c); j++) {
                    int isnum; long long v = sh_value(a->s, i, j, a->depth, &a->err, &isnum);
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
    if (fn == 1) { if (!n) { sh_fail(a, SH_DIV0); return 0; } return sum / n; }
    return fn == 2 ? lo : fn == 3 ? hi : fn == 4 ? n * SH_ONE : sum;
}
static long long sh_atom(struct sh_at *a) {
    static const char names[5][7] = {"sum(", "avg(", "min(", "max(", "count("};
    long long v; int r, c;
    sh_skip(a);
    if (a->err || a->depth > 64) { sh_fail(a, SH_BAD); return 0; }
    if (*a->p == '-') { a->p++; a->depth++; v = sh_atom(a); a->depth--; return -v; }
    if (*a->p == '(') { a->p++; a->depth++; v = sh_expr(a); a->depth--; sh_skip(a); if (*a->p != ')') sh_fail(a, SH_BAD); else a->p++; return v; }
    for (int f = 0; f < 5; f++) {
        int i = 0; while (names[f][i] && (a->p[i] | (names[f][i] == '(' ? 0 : 32)) == names[f][i]) i++;
        if (!names[f][i]) { a->p += i; a->depth++; v = sh_call(a, f); a->depth--; return v; }
    }
    if (sh_ref(&a->p, &r, &c)) { int isnum; return sh_value(a->s, r, c, a->depth, &a->err, &isnum); }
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
/* What the grid shows for a cell: its number, its words, or why there is no number. out holds SH_LEN. */
static void sh_show(struct sheet *s, int r, int c, char *out) {
    static const char why[5][8] = {"", "#ERR", "#DIV/0", "#LOOP", "#BIG"};
    int err = SH_OK, isnum; long long v = sh_value(s, r, c, 0, &err, &isnum); int n = 0;
    const char *t = err ? why[err] : s->cell[r][c];
    if (err || !isnum) { while (t[n] && n < SH_LEN - 1) { out[n] = t[n]; n++; } out[n] = 0; return; }
    unsigned long long u = v < 0 ? -(unsigned long long)v : (unsigned long long)v;
    char d[24]; int k = 0; unsigned long long whole = u / SH_ONE, frac = u % SH_ONE;
    do { d[k++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    if (v < 0) out[n++] = '-';
    while (k) out[n++] = d[--k];
    if (frac) { out[n++] = '.'; for (unsigned long long f = SH_ONE / 10; frac; f /= 10) { out[n++] = (char)('0' + frac / f); frac %= f; } }
    out[n] = 0;
}
/* CSV in and out: the formulas are saved as typed, a field with a comma, quote or break in quotes. */
static void sh_load(struct sheet *s, const char *t, int len) {
    for (unsigned i = 0; i < sizeof *s; i++) ((char *)s)[i] = 0;
    int r = 0, c = 0, n = 0, q = 0;
    for (int i = 0; i < len && r < SH_ROWS; i++) {
        char ch = t[i];
        if (q) { if (ch == '"') { if (i + 1 < len && t[i + 1] == '"') i++; else { q = 0; continue; } } }
        else if (ch == '"' && !n) { q = 1; continue; }
        else if (ch == ',') { c++; n = 0; continue; }
        else if (ch == '\n') { r++; c = 0; n = 0; continue; }
        else if (ch == '\r') continue;
        if (c < SH_COLS && n < SH_LEN - 1) s->cell[r][c][n++] = ch;
    }
}
static int sh_save(const struct sheet *s, char *out, int max) {   /* the bytes written; empty cells at a row's end and empty rows at the end are left off */
    int o = 0, last = -1;
    for (int r = 0; r < SH_ROWS; r++) for (int c = 0; c < SH_COLS; c++) if (s->cell[r][c][0]) last = r;
    for (int r = 0; r <= last; r++) {
        int end = 0; for (int c = 0; c < SH_COLS; c++) if (s->cell[r][c][0]) end = c;
        for (int c = 0; c <= end; c++) {
            const char *t = s->cell[r][c]; int q = 0; for (int i = 0; t[i]; i++) if (t[i] == ',' || t[i] == '"') q = 1;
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
