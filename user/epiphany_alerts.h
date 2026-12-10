/* 18.4.0: Epiphany's price alerts (nulljosh/epiphany Shared/AlertWatcher.swift and 71.0.0's percent-move alerts): set
 * from the command bar, checked against live quotes after every fetch, each one fires once.
 *   above: the price is at or over the target;  below: at or under it;  move: the day's move, up or down, is at least
 *   the target percent ("fire on a day's move that big, up or down").
 * Prices are cents and moves basis points, as user/epiphany.c keeps them; a target is a number with up to two decimals,
 * so "600", "600.5" and "2.5" all read exactly. Sample prices never fire one: only a live fetch is today's market.
 * Pure and integer only, so tools/checks/epiphany-alerts-check.py runs it on the host. */
#ifndef EPIPHANY_ALERTS_H
#define EPIPHANY_ALERTS_H

#define EA_MAX 8
#define EA_ABOVE 1
#define EA_BELOW 2
#define EA_MOVE 3
struct ea_alert { int pool, kind, target, fired; };   /* target: cents (above, below) or basis points (move) */

static inline char ea_up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static inline int ea_kind(const char *s) {   /* ABOVE, BELOW or MOVE, any case; 0 for anything else */
    static const char *const names[3] = { "ABOVE", "BELOW", "MOVE" };
    for (int k = 0; k < 3; k++) {
        const char *a = s, *b = names[k];
        while (*a && *b && ea_up(*a) == *b) { a++; b++; }
        if (!*a && !*b) return k + 1;
    }
    return 0;
}
/* "600", "600.5", "600.25": hundredths into *out, 1 when well formed (digits, at most one point, at most two places,
   above zero and under 10 million, so it fits an int on i386 too); anything else is 0 and leaves *out alone. */
#define EA_NUM_MAX 999999999   /* hundredths: $9,999,999.99 */
static inline int ea_num(const char *s, int *out) {
    int v = 0, digits = 0, places = -1;
    for (; *s; s++) {
        if (*s == '.' && places < 0) { places = 0; continue; }
        if (*s < '0' || *s > '9' || places >= 2 || v > (EA_NUM_MAX - 9) / 10) return 0;
        v = v * 10 + (*s - '0'); digits++;
        if (places >= 0) places++;
    }
    if (!digits) return 0;
    for (int p = places < 0 ? 0 : places; p < 2; p++) { if (v > EA_NUM_MAX / 10) return 0; v *= 10; }
    if (v <= 0) return 0;
    *out = v;
    return 1;
}
/* Adds an alert, or replaces the one already set for the same ticker and kind (re-armed: it may fire again).
   Its index, or -1 when all EA_MAX are taken. */
static inline int ea_add(struct ea_alert *a, int *n, int pool, int kind, int target) {
    for (int i = 0; i < *n; i++)
        if (a[i].pool == pool && a[i].kind == kind) { a[i].target = target; a[i].fired = 0; return i; }
    if (*n >= EA_MAX) return -1;
    a[*n].pool = pool; a[*n].kind = kind; a[*n].target = target; a[*n].fired = 0;
    return (*n)++;
}
/* Removes every alert on one ticker, keeping the others in order; how many went. */
static inline int ea_clear(struct ea_alert *a, int *n, int pool) {
    int k = 0;
    for (int i = 0; i < *n; i++) if (a[i].pool != pool) a[k++] = a[i];
    int gone = *n - k; *n = k;
    return gone;
}
/* Whether the alert's condition holds at this price (cents) and day's move (basis points). */
static inline int ea_hit(const struct ea_alert *e, int price, int bp) {
    if (e->kind == EA_ABOVE) return price >= e->target;
    if (e->kind == EA_BELOW) return price <= e->target;
    if (e->kind == EA_MOVE) return (bp < 0 ? -bp : bp) >= e->target;
    return 0;
}
/* After a fetch: marks and returns the index of the next alert that fires now, -1 when none. Call until -1.
   Nothing fires unless the prices are live. */
static inline int ea_next(struct ea_alert *a, int n, int live, const int *price, const int *bp) {
    if (!live) return -1;
    for (int i = 0; i < n; i++)
        if (!a[i].fired && ea_hit(&a[i], price[a[i].pool], bp[a[i].pool])) { a[i].fired = 1; return i; }
    return -1;
}
/* hundredths as "600.00" */
static inline int ea_fmt(int v, char *b) {
    char t[16]; int n = 0, k = 0;
    if (v < 0) { b[k++] = '-'; v = -v; }
    int whole = v / 100, frac = v % 100;
    do { t[n++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    while (n) b[k++] = t[--n];
    b[k++] = '.'; b[k++] = (char)('0' + frac / 10); b[k++] = (char)('0' + frac % 10); b[k] = 0;
    return k;
}
/* One line, as the real app's summary: "above $600.00", "below $580.00", "moves 2.50% in a day". */
static inline int ea_summary(const struct ea_alert *e, char *b) {
    const char *pre = e->kind == EA_ABOVE ? "above $" : e->kind == EA_BELOW ? "below $" : "moves ";
    int k = 0; while (*pre) b[k++] = *pre++;
    k += ea_fmt(e->target, b + k);
    if (e->kind == EA_MOVE) { const char *s = "% in a day"; while (*s) b[k++] = *s++; b[k] = 0; }
    return k;
}
#endif
