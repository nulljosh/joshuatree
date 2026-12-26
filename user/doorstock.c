/* doorstock: Doorstock as a ring-3 program (30.52.0, the Pi): the parts on a garage door shop's shelf, its jobs, and what today needs.
 *
 * Joshua's shop app (doorstock.jaybulb.com) without the sign-in, the crew and the label scanner. What it keeps, JT/STOCK.JSN, is the phone's
 * own backup file, so a shop can carry it from one to the other: tools/checks/arm64-doorstock-check.py has the phone's Swift read what this
 * writes and this read what the phone writes. Counts never go below zero, a job takes its parts off the shelf once, when it is completed,
 * and every change is in the history. It never goes online and the serial log has counts, no names.
 * A file it cannot read is kept as STOCK.OLD; one with more in it than fits here is left alone and nothing is written over it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F2F4F7u)
#define RULE  (dark ? 0x0038383Au : 0x00D5DBE3u)
#define LINK  (dark ? 0x0085BDF2u : 0x00235F9Cu)
#define PICK  (dark ? 0x00223A52u : 0x00DDEBF8u)
#define RED   (dark ? 0x00FF8A80u : 0x00B51616u)

#define COUNT(a) ((int)(sizeof (a) / sizeof (a)[0]))
#define FILE_MAX (384 * 1024)   /* JT/STOCK.JSN, in and out */
#define POOL_MAX (64 * 1024)    /* what is typed; a save empties it back into the file's text */
#define PARTS 600
#define JOBS 600
#define NEEDS 2400              /* a part on a job */
#define CHANGES 1500            /* of the history: past this the oldest goes */
#define MOST 99999              /* of anything: past it the file is not one this counts with */
#define EPOCH 978307200         /* the phone counts from 2001 */
#define NONE (-2147483647 - 1)
#define TYPED 40
#define LONG 240                /* the longest field typed here; a longer one is shown and kept, not edited */
#define PAD 20
#define TOP 50
#define ROW 44
#define LINE 26

struct part { char *id, *name, *cat, *wire, *across, *length, *wind; int qty, low, cost; };   /* cost in cents or -1; the spring's sizes as the file has them */
struct job { char *id, *who, *where, *notes, *crew; int status, made, at, done; char taken; };
struct need { short job; char *part; int qty, cost; };
struct change { char *id, *what, *why; int at, by; };
enum { TODAY, SHELF, WORK, PAST, MORE };                          /* the pages */
enum { LEAD, QUOTE, SCHEDULED, COMPLETE, PAID };
enum { PAGE, PART_FORM, JOB_FORM, PICKER };                       /* what is over the page */

static struct jt_window_info win JT_DATA;
static char file[FILE_MAX + 1] JT_DATA, out[FILE_MAX + 1] JT_DATA, pool[POOL_MAX] JT_DATA;
static struct part parts[PARTS] JT_DATA;
static struct job jobs[JOBS] JT_DATA;
static struct need needs[NEEDS] JT_DATA;
static struct change past[CHANGES] JT_DATA;                       /* newest first, as the phone has it */
static int np JT_DATA, nj JT_DATA, nn JT_DATA, nc JT_DATA, pooled JT_DATA, locked JT_DATA;
static int view JT_DATA, over JT_DATA, sel JT_DATA, top JT_DATA, nr JT_DATA, tlen JT_DATA, arm JT_DATA, month JT_DATA, kept JT_DATA, editing JT_DATA, field JT_DATA;
static int jrow[JOBS + PARTS + 2] JT_DATA;                        /* the list on the screen: parts, jobs, or on Today jobs and then ~part */
static char typed[TYPED + 1] JT_DATA, buf[8][LONG + 4] JT_DATA;
static int blen[8] JT_DATA, stuck[8] JT_DATA, wind JT_DATA, opened JT_DATA;
static unsigned seed JT_DATA;
static const char *note JT_DATA;
static const char *const views[] = {"Today", "Parts", "Jobs", "History", "More"};
static const char *const stages[] = {"Lead", "Quote", "Scheduled", "Complete", "Paid"};
static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
/* the shelf the phone starts you with */
static const struct { const char *name, *cat; int qty; } starter[] = {
    {"Torsion Spring .225 x 24\"", "Springs", 6}, {"Torsion Spring .250 x 30\"", "Springs", 4}, {"Extension Spring 120 lb", "Springs", 3}, {"Cable 8' Door", "Cables", 10}, {"Cable 7' Door", "Cables", 8},
    {"Roller 2\" Nylon", "Rollers", 20}, {"Roller 3\" Steel", "Rollers", 12}, {"Hinge #1", "Hardware", 15}, {"Hinge #2", "Hardware", 15}, {"Bottom Bracket Pair", "Hardware", 5},
    {"LiftMaster 87504-267", "Openers", 2}, {"LiftMaster 84602", "Openers", 2}, {"LiftMaster Remote 893MAX", "Openers", 8}, {"Weather Seal 9'", "Seals", 6}, {"Weather Seal 16'", "Seals", 4},
};

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }

/* ---- words and numbers -------------------------------------------------------- */
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, long long v) { char t[24]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static int two(char *d, int n, int v) { d[n++] = (char)('0' + v / 10 % 10); d[n++] = (char)('0' + v % 10); d[n] = 0; return n; }
static int money(char *d, int n, long long c) { n = num(d, n, c / 100); d[n++] = '.'; return two(d, n, (int)(c % 100)); }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return !*a && !*b; }   /* ids too: the phone's are capitals */
static int within(const char *s, const char *t) { for (; *s; s++) { int j = 0; while (t[j] && low(s[j]) == low(t[j])) j++; if (!t[j]) return 1; } return !*t; }
static int before(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return low((unsigned char)*a) < low((unsigned char)*b); }
/* a number in the file, times 10^scale and rounded: 1 when there was one that fits an int. *p is left after it. */
static int number(const char **p, int scale, int *v) {
    const char *s = *p; int neg = 0, exp = 0, got = 0, drop = 0; long long m = 0;
    if (*s == '-') { neg = 1; s++; }
    for (; *s >= '0' && *s <= '9'; s++) { got = 1; if (m < 100000000000000000ll) m = m * 10 + *s - '0'; else drop++; }
    if (!got) return 0;
    if (*s == '.') for (s++, got = 0; *s >= '0' && *s <= '9'; s++) { got = 1; if (m < 100000000000000000ll) { m = m * 10 + *s - '0'; drop--; } }
    if (!got) return 0;
    if (*s == 'e' || *s == 'E') { int en = 0; s++; if (*s == '-' || *s == '+') en = *s++ == '-'; if (*s < '0' || *s > '9') return 0; while (*s >= '0' && *s <= '9') { if (exp < 1000) exp = exp * 10 + *s - '0'; s++; } if (en) exp = -exp; }
    exp += drop + scale; int half = 0;
    for (; exp < 0 && m; exp++) { half = m % 10 >= 5; m /= 10; }
    if (half) m++;
    for (; exp > 0 && m; exp--) { m *= 10; if (m > 2147483647) return 0; }
    if (m > 2147483647) return 0;
    *v = neg ? -(int)m : (int)m; *p = s; return 1;
}
static int amount(const char *s, int scale) {   /* what was typed: "$12.50", "12,99", ".225"; -1 when it is nothing or not a number */
    char t[LONG + 4]; int n = 0, v; for (; *s && n < LONG; s++) if (*s != ' ' && *s != '$' && *s != '"') { if (!n && (*s == '.' || *s == ',')) t[n++] = '0'; t[n++] = *s == ',' ? '.' : *s; }
    if (n && t[n - 1] == '.') n--;
    t[n] = 0; const char *p = t; return n && t[0] != '-' && number(&p, scale, &v) && !*p ? v : -1;
}
static int thousandths(char *d, int n, int v) { n = num(d, n, v / 1000); v %= 1000; if (v) { d[n++] = '.'; for (int p = 100; v; p /= 10) { d[n++] = (char)('0' + v / p); v %= p; } } d[n] = 0; return n; }
static int specs(char *d, int n, const struct part *a) {   /* .225 x 2" ID x 24" x LH, as the phone writes it */
    const char *p; int v, from = n;
    if (a->wire && (p = a->wire, number(&p, 3, &v))) { if (v >= 1000) n = num(d, n, v / 1000); d[n++] = '.'; d[n++] = (char)('0' + v / 100 % 10); n = two(d, n, v % 100); }
    if (a->across && (p = a->across, number(&p, 3, &v))) { if (n > from) n = put(d, n, " x "); n = put(d, thousandths(d, n, v), "\" ID"); }
    if (a->length && (p = a->length, number(&p, 3, &v))) { if (n > from) n = put(d, n, " x "); n = put(d, thousandths(d, n, v), "\""); }
    if (a->wind) { if (n > from) n = put(d, n, " x "); n = put(d, n, a->wind); }
    d[n] = 0; return n;
}

/* ---- time: kept in UTC as the phone keeps it, shown in Vancouver's ------------- */
#define SUMMER 1772964000   /* 8 March 2026, when Vancouver stopped changing its clocks */
static int zone(int utc) { return (utc >= SUMMER ? 7 : 8) * 3600; }   /* ponytail: a summer before 2026 shows an hour early; arch/arm64/desk.c has the whole rule */
static int now(void) {   /* the clock, or with none yet the last thing the file knows of, so a count can always be made */
    int t = jt_time(0); if (t >= 1700000000) return t + zone(t + 7 * 3600);
    int last = 1798300000; for (int i = 0; i < nc; i++) if (past[i].at > last) last = past[i].at;
    for (int i = 0; i < nj; i++) if (jobs[i].made > last) last = jobs[i].made;
    return last;
}
static int today(void) { int t = jt_time(0); return t < 1700000000 ? -1 : t / 86400; }
static int local(int utc) { return utc - zone(utc); }
static void civil(int day, int *y, int *m, int *d) { int z = day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153; *d = doy - (153 * mp + 2) / 5 + 1; *m = mp < 10 ? mp + 3 : mp - 9; *y = yoe + era * 400 + (*m <= 2); }
static int when(char *t, int n, int utc) {   /* "Tue Mar 31, 09:15" */
    int s = local(utc), y, m, d; if (s < 0) return put(t, n, "long ago"); civil(s / 86400, &y, &m, &d);
    n = put(t, n, days[(s / 86400 + 4) % 7]); t[n++] = ' '; n = put(t, n, months[m - 1]); t[n++] = ' '; n = put(t, num(t, n, d), ", "); n = two(t, n, s / 3600 % 24); t[n++] = ':'; return two(t, n, s / 60 % 60);
}

/* ---- the phone's file ------------------------------------------------------------ */
static char *keep(const char *s) { int n = len(s); if (pooled + n + 1 > POOL_MAX) return 0; char *d = pool + pooled; put(d, 0, s); pooled += n + 1; return d; }
static char *fresh(void) {   /* an id as the phone's are; only its own list has to tell them apart */
    char t[40]; int n = 0; seed ^= (unsigned)jt_time(0) * 2654435761u + (unsigned)(np + nj + nc + pooled) * 40503u; if (!seed) seed = 1;
    for (int i = 0; i < 36; i++) { if (i == 8 || i == 13 || i == 18 || i == 23) { t[n++] = '-'; continue; } seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; unsigned v = seed >> 11 & 15; t[n++] = "0123456789ABCDEF"[i == 14 ? 4 : i == 19 ? 8 + v % 4 : v]; }
    t[n] = 0; return keep(t);
}
static int uuid(const char *s) { for (int i = 0; i < 36; i++) { int c = low(s[i]); if (i == 8 || i == 13 || i == 18 || i == 23 ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0; } return !s[36]; }
static char *at JT_DATA;                                          /* where in the file it is reading */
static int big JT_DATA;                                           /* it is good, and there is more of it than fits */
static void space(void) { while (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t') at++; }
static int fair(int v) { return v >= -MOST && v <= MOST; }
static int is(char c) { space(); if (*at != c) return 0; at++; return 1; }
static int hex4(const char *s) { int v = 0; for (int i = 0; i < 4; i++) { int c = low(s[i]); if (c >= '0' && c <= '9') v = v * 16 + c - '0'; else if (c >= 'a' && c <= 'f') v = v * 16 + c - 'a' + 10; else return -1; } return v; }
static char *string(void) {   /* unescaped where it lies: it only ever gets shorter */
    if (!is('"')) return 0;
    char *s = at, *d = at;
    while (*at != '"') {
        unsigned char c = (unsigned char)*at++; if (c < ' ') return 0;
        if (c != '\\') { *d++ = (char)c; continue; }
        c = (unsigned char)*at++; static const char from[] = "\"\\/bfnrt", to[] = "\"\\/\b\f\n\r\t"; int k = 0;
        if (c != 'u') { while (from[k] && from[k] != c) k++; if (!from[k]) return 0; *d++ = to[k]; continue; }
        int u = hex4(at); if (u <= 0) return 0; at += 4;
        if (u >= 0xD800 && u < 0xDC00) { int l = at[0] == '\\' && at[1] == 'u' ? hex4(at + 2) : -1; if (l < 0xDC00 || l > 0xDFFF) return 0; at += 6; u = 0x10000 + ((u - 0xD800) << 10) + l - 0xDC00; } else if (u >= 0xDC00 && u < 0xE000) return 0;
        if (u < 0x80) *d++ = (char)u; else if (u < 0x800) { *d++ = (char)(0xC0 | u >> 6); *d++ = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { *d++ = (char)(0xE0 | u >> 12); *d++ = (char)(0x80 | (u >> 6 & 63)); *d++ = (char)(0x80 | (u & 63)); }
        else { *d++ = (char)(0xF0 | u >> 18); *d++ = (char)(0x80 | (u >> 12 & 63)); *d++ = (char)(0x80 | (u >> 6 & 63)); *d++ = (char)(0x80 | (u & 63)); }
    }
    at++; *d = 0; return s;
}
static int literal(const char *w) { space(); int n = len(w); for (int i = 0; i < n; i++) if (at[i] != w[i]) return 0; at += n; return 1; }
static int integer(int scale, int *v) { space(); const char *p = at; if (!number(&p, scale, v)) return 0; at = (char *)p; return 1; }
static char *figure(void) {   /* a number kept as the file has it. The byte after it ends it, so it is moved back one, over the colon or the space before it */
    space(); const char *p = at; int v; if (!number(&p, 3, &v)) return 0;
    char *s = at - 1, *d = s; while (at < p) *d++ = *at++; *d = 0; return s;
}
static int date(int *v) { int s; if (!integer(0, &s) || s > 2147483647 - EPOCH) return 0; *v = s + EPOCH; return 1; }
static int skip(int deep) {   /* a value this does not know */
    space(); int v; if (deep > 24) return 0;
    if (*at == '"') return string() != 0;
    if (*at == '{' || *at == '[') {
        char shut = *at == '{' ? '}' : ']'; at++; if (is(shut)) return 1;
        do { if (shut == '}' && (!string() || !is(':'))) return 0; if (!skip(deep + 1)) return 0; } while (is(','));
        return is(shut);
    }
    if (literal("true") || literal("false") || literal("null")) return 1;
    const char *p = at; if (*p != '-' && (*p < '0' || *p > '9')) return 0;
    if (!number(&p, 0, &v)) { while ((*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '+' || *p == 'e' || *p == 'E') p++; }
    at = (char *)p; return 1;
}
#define EACH(body) do { if (!is('{')) return 0; if (!is('}')) { do { char *k = string(); if (!k || !is(':')) return 0; if (literal("null")) continue; body else if (!skip(0)) return 0; } while (is(',')); if (!is('}')) return 0; } } while (0)
#define IS(w) same(k, w)
static int read_part(void) {
    struct part a = {.qty = NONE, .low = NONE, .cost = -1};
    EACH(if (IS("id")) { if (!(a.id = string())) return 0; } else if (IS("name")) { if (!(a.name = string())) return 0; } else if (IS("category")) { if (!(a.cat = string())) return 0; }
         else if (IS("quantity")) { if (!integer(0, &a.qty)) return 0; } else if (IS("lowStockThreshold")) { if (!integer(0, &a.low)) return 0; } else if (IS("costCents")) { if (!integer(0, &a.cost)) return 0; }
         else if (IS("wire")) { if (!(a.wire = figure())) return 0; } else if (IS("insideDiameter")) { if (!(a.across = figure())) return 0; } else if (IS("length")) { if (!(a.length = figure())) return 0; }
         else if (IS("wind")) { if (!(a.wind = string()) || (!same(a.wind, "LH") && !same(a.wind, "RH"))) return 0; });
    if (!a.id || !uuid(a.id) || !a.name || !a.cat || a.qty == NONE || a.low == NONE) return 0;
    if (np == PARTS || !fair(a.qty) || !fair(a.low) || a.cost < -1) { big = 1; return 1; }
    parts[np++] = a; return 1;
}
static int read_need(void) {
    struct need a = {(short)nj, 0, NONE, -1};
    EACH(if (IS("partID")) { if (!(a.part = string())) return 0; } else if (IS("quantity")) { if (!integer(0, &a.qty)) return 0; } else if (IS("unitCostCents")) { if (!integer(0, &a.cost)) return 0; });
    if (!a.part || !uuid(a.part) || a.qty == NONE) return 0;
    if (nn == NEEDS || !fair(a.qty) || a.cost < -1) { big = 1; return 1; }
    needs[nn++] = a; return 1;
}
static int read_job(void) {
    struct job a = {.where = "", .notes = "", .made = NONE, .at = NONE, .done = NONE};
    EACH(if (IS("id")) { if (!(a.id = string()) || !uuid(a.id)) return 0; } else if (IS("customer")) { if (!(a.who = string())) return 0; } else if (IS("address")) { if (!(a.where = string())) return 0; }
         else if (IS("detail")) { if (!(a.notes = string())) return 0; } else if (IS("assignee")) { if (!(a.crew = string())) return 0; }
         else if (IS("status")) { char *s = string(); a.status = -1; for (int i = 0; s && i <= PAID; i++) if (same(s, stages[i])) a.status = i; if (a.status < 0) return 0; }
         else if (IS("created")) { if (!date(&a.made)) return 0; } else if (IS("scheduled")) { if (!date(&a.at)) return 0; } else if (IS("completed")) { if (!date(&a.done)) return 0; }
         else if (IS("stockDeducted")) { if (literal("true")) a.taken = 1; else if (!literal("false")) return 0; }
         else if (IS("parts")) { if (!is('[')) return 0; if (!is(']')) { do if (!read_need()) return 0; while (is(',')); if (!is(']')) return 0; } });
    if (!a.who) return 0;
    if (nj == JOBS) { big = 1; return 1; }
    if (!a.id && !(a.id = fresh())) return 0;
    if (a.made == NONE) a.made = now();
    jobs[nj++] = a; return 1;
}
static int read_change(void) {
    struct change a = {.at = NONE, .by = NONE};
    EACH(if (IS("id")) { if (!(a.id = string())) return 0; } else if (IS("partName")) { if (!(a.what = string())) return 0; } else if (IS("reason")) { if (!(a.why = string())) return 0; }
         else if (IS("date")) { if (!date(&a.at)) return 0; } else if (IS("delta")) { if (!integer(0, &a.by)) return 0; });
    if (!a.id || !uuid(a.id) || !a.what || !a.why || a.at == NONE || a.by == NONE) return 0;
    if (nc < CHANGES) past[nc++] = a; else big = 1;
    return 1;
}
#define LIST(read) { if (!is('[')) return 0; if (!is(']')) { do if (!read()) return 0; while (is(',')); if (!is(']')) return 0; } }
static int parse(void) {   /* all of it, or 0 */
    int found = 0; at = file; np = nj = nn = nc = big = 0;
    EACH(if (IS("parts")) { found = 1; LIST(read_part) } else if (IS("jobs")) LIST(read_job) else if (IS("history")) LIST(read_change));
    space(); return found && !*at;
}
static int o JT_DATA;                                             /* how much of out is written */
static void raw(const char *s) { while (*s && o < FILE_MAX) out[o++] = *s++; }
static void quoted(const char *s) {
    raw("\""); for (; *s; s++) { unsigned char c = (unsigned char)*s; char t[8]; if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; t[2] = 0; } else if (c < ' ') { put(t, 0, "\\u00"); t[4] = "0123456789abcdef"[c >> 4]; t[5] = "0123456789abcdef"[c & 15]; t[6] = 0; } else { t[0] = (char)c; t[1] = 0; } raw(t); } raw("\"");
}
static void words(const char *k, const char *s) { raw(k); quoted(s); }
static void value(const char *k, int v) { char t[16]; num(t, 0, v); raw(k); raw(t); }
static int write_out(void) {   /* how long it came to, or 0 when it does not fit */
    o = 0; raw("{\"parts\":[");
    for (int i = 0; i < np; i++) {
        const struct part *a = &parts[i]; words(i ? ",{\"id\":" : "{\"id\":", a->id); words(",\"name\":", a->name); words(",\"category\":", a->cat); value(",\"quantity\":", a->qty); value(",\"lowStockThreshold\":", a->low); if (a->cost >= 0) value(",\"costCents\":", a->cost);
        if (a->wire) { raw(",\"wire\":"); raw(a->wire); } if (a->across) { raw(",\"insideDiameter\":"); raw(a->across); } if (a->length) { raw(",\"length\":"); raw(a->length); } if (a->wind) words(",\"wind\":", a->wind); raw("}");
    }
    raw("],\"jobs\":[");
    for (int i = 0, k = 0; i < nj; i++) {
        const struct job *a = &jobs[i]; words(i ? ",{\"id\":" : "{\"id\":", a->id); words(",\"customer\":", a->who); words(",\"address\":", a->where); words(",\"detail\":", a->notes); words(",\"status\":", stages[a->status]); value(",\"created\":", a->made - EPOCH);
        if (a->at != NONE) value(",\"scheduled\":", a->at - EPOCH); if (a->crew) words(",\"assignee\":", a->crew); if (a->done != NONE) value(",\"completed\":", a->done - EPOCH);
        raw(a->taken ? ",\"stockDeducted\":true,\"parts\":[" : ",\"stockDeducted\":false,\"parts\":["); k = 0;
        for (int j = 0; j < nn; j++) if (needs[j].job == i) { words(k++ ? ",{\"partID\":" : "{\"partID\":", needs[j].part); value(",\"quantity\":", needs[j].qty); if (needs[j].cost >= 0) value(",\"unitCostCents\":", needs[j].cost); raw("}"); }
        raw("]}");
    }
    raw("],\"history\":[");
    for (int i = 0; i < nc; i++) { const struct change *a = &past[i]; words(i ? ",{\"id\":" : "{\"id\":", a->id); value(",\"date\":", a->at - EPOCH); words(",\"partName\":", a->what); value(",\"delta\":", a->by); words(",\"reason\":", a->why); raw("}"); }
    raw("]}"); if (o >= FILE_MAX) return 0;
    out[o] = 0; return o;
}
static int save(void) {
    if (locked) { note = "The file on the card cannot be used here, so nothing is changed."; return 0; }
    int n = write_out(); if (!n) { note = "That is more than the file can hold. Take old jobs off first."; return 0; }
    if (jt_writefile("STOCK.JSN", out, (unsigned)n) != n) { note = "The card would not keep that, so it is only here until you close this."; return 0; }
    if (pooled > POOL_MAX / 2) { for (int i = 0; i <= n; i++) file[i] = out[i]; pooled = 0; parse(); }   /* what was typed is in the file's text now */
    return 1;
}
static int add_change(const char *what, int by, const char *why) {
    char *w = keep(why), *id = fresh(); if (!w || !id) return 0;
    if (nc == CHANGES) nc--;
    for (int i = nc++; i > 0; i--) past[i] = past[i - 1];
    past[0] = (struct change){id, (char *)what, w, now(), by}; return 1;
}
static void restock(void) { np = 0; for (int i = 0; i < COUNT(starter); i++) { char *id = fresh(); if (id) parts[np++] = (struct part){.id = id, .name = (char *)starter[i].name, .cat = (char *)starter[i].cat, .qty = starter[i].qty, .low = 2, .cost = -1}; } }
static void load(void) {
    int n = jt_readfile("STOCK.JSN", file, FILE_MAX), good = 0; locked = n < 0 && n != -2;   /* -ENOENT is a new shop; anything else is a card that would not read */
    if (locked) { note = "The card could not be read, so nothing is changed."; return; }
    if (n > 0) {
        int nul = n >= FILE_MAX; for (int i = 0; i < n && !nul; i++) if (!file[i]) nul = 1;
        file[n < FILE_MAX ? n : FILE_MAX] = 0;
        if (n >= FILE_MAX) { locked = 1; np = nj = nn = nc = 0; } else if (!nul) { good = parse(); locked = good && big; }
    }
    if (locked) { note = "There is more on the card than fits here, so nothing is changed."; return; }
    if (good) { kept = 1; return; }
    np = nj = nn = nc = 0; pooled = 0;
    if (n > 0) { n = jt_readfile("STOCK.JSN", file, FILE_MAX); if (n <= 0 || jt_writefile("STOCK.OLD", file, (unsigned)n) != n) { locked = 1; note = "The saved file could not be read, or kept safe, so nothing is changed."; return; } note = "The saved file could not be read. It is kept as STOCK.OLD."; }
    restock();
}

/* ---- the shop's rules, as the phone has them ----------------------------------- */
static int part_of(const char *id) { for (int i = 0; i < np; i++) if (same(parts[i].id, id)) return i; return -1; }
static int due(const struct job *j) { return j->status == SCHEDULED && j->at != NONE && today() >= 0 && local(j->at) / 86400 == today(); }
static void adjust(int i, int by, const char *why) {   /* never below nothing, and always in the history */
    int to = parts[i].qty + by; if (to < 0) to = 0; if (to > MOST) to = MOST;
    by = to - parts[i].qty; if (!by) return;
    parts[i].qty = to; add_change(parts[i].name, by, why);
}
static void advance(int i) {   /* into Complete takes its parts off the shelf, once */
    struct job *j = &jobs[i]; if (j->status == PAID || locked) return;
    if (j->status + 1 == COMPLETE && !j->taken) {
        char t[LONG + 8]; int m = 0; while (j->who[m] && m < LONG) m++;
        while (m && ((unsigned char)j->who[m] & 0xC0) == 0x80) m--;   /* a long name is cut between letters */
        int n = put(t, 0, "Job: "); for (int k = 0; k < m; k++) t[n++] = j->who[k]; t[n] = 0;
        for (int k = 0; k < nn; k++) if (needs[k].job == i) { int p = part_of(needs[k].part); needs[k].cost = p < 0 ? -1 : parts[p].cost; if (p >= 0) adjust(p, -needs[k].qty, t); }
        j->taken = 1; j->done = now();
    }
    j->status++;
}
static int wanted(int p) { int n = 0; for (int k = 0; k < nn; k++) if (due(&jobs[needs[k].job]) && !jobs[needs[k].job].taken && same(needs[k].part, parts[p].id)) n += needs[k].qty; return n; }   /* what today's jobs need of it */
static void drop_need(int k) { for (nn--; k < nn; k++) needs[k] = needs[k + 1]; }
static void drop_job(int i) { for (int k = nn - 1; k >= 0; k--) if (needs[k].job == i) drop_need(k); else if (needs[k].job > i) needs[k].job--; for (nj--; i < nj; i++) jobs[i] = jobs[i + 1]; }
static int add_job(const char *who) {   /* at the front, as the phone puts it */
    char *w = keep(who), *id = fresh(); if (!w || !id || nj == JOBS) return 0;
    for (int i = nj++; i > 0; i--) jobs[i] = jobs[i - 1];
    for (int k = 0; k < nn; k++) needs[k].job++;
    jobs[0] = (struct job){.id = id, .who = w, .where = "", .notes = "", .made = now(), .at = NONE, .done = NONE}; return 1;
}
static void cell(const char *s) { raw("\""); for (; *s; s++) { char t[3] = {*s, *s == '"' ? '"' : 0, 0}; raw(t); } raw("\""); }
static int shelf_csv(void) {
    char t[20]; o = 0; raw("Name,Category,Quantity,Low stock at,Cost each");
    for (int i = 0; i < np; i++) { raw("\n"); cell(parts[i].name); raw(","); cell(parts[i].cat); value(",", parts[i].qty); value(",", parts[i].low); raw(","); if (parts[i].cost >= 0) { money(t, 0, parts[i].cost); raw(t); } }
    return o;
}
static int used_at(const struct job *j) { return j->done != NONE ? j->done : j->at != NONE ? j->at : j->made; }
static int month_csv(int ym) {   /* ym is year * 12 + month - 1: the parts that month's finished jobs used, oldest first */
    char t[24]; o = 0; raw("Date,Job,Customer,Item,Category,Qty,Unit Cost,Amount"); int lines = 0, last = NONE, li = -1;
    for (;;) {
        int best = -1; for (int i = 0; i < nj; i++) { int u = used_at(&jobs[i]), y, m, d; if (!jobs[i].taken || local(u) < 0) continue; civil(local(u) / 86400, &y, &m, &d); if (y * 12 + m - 1 != ym || u < last || (u == last && i <= li)) continue; if (best < 0 || u < used_at(&jobs[best])) best = i; }
        if (best < 0) return lines;
        const struct job *j = &jobs[best]; int y, m, d, n; last = used_at(j); li = best; civil(local(last) / 86400, &y, &m, &d);
        for (int k = 0; k < nn; k++) if (needs[k].job == best) {
            int p = part_of(needs[k].part), c = needs[k].cost >= 0 ? needs[k].cost : p >= 0 ? parts[p].cost : -1;
            raw("\n"); n = num(t, 0, y); t[n++] = '-'; n = two(t, n, m); t[n++] = '-'; two(t, n, d); raw(t); raw(","); for (n = 0; n < 8; n++) t[n] = j->id[n]; t[8] = 0; raw(t); raw(","); cell(j->who); raw(","); cell(p < 0 ? "Removed part" : parts[p].name); raw(","); cell(p < 0 ? "" : parts[p].cat); value(",", needs[k].qty);
            raw(","); if (c >= 0) { money(t, 0, c); raw(t); } raw(","); if (c >= 0) { money(t, 0, (long long)c * needs[k].qty); raw(t); } lines++;
        }
    }
}

/* ---- the screen ------------------------------------------------------------------- */
static void say(const char *a, int v) { char l[64]; int n = num(l, put(l, 0, a), v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int ascii(char *t, const char *s, int most) {   /* the text as the Pi's font can draw it */
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy"; int n = 0;
    while (*s && n < most) {
        unsigned char c = (unsigned char)*s++; if (c < 0x80) { t[n++] = c < ' ' || c == 127 ? ' ' : (char)c; continue; }
        if (c == 0xC3 && ((unsigned char)*s & 0xC0) == 0x80) { t[n++] = latin[(unsigned char)*s++ & 63]; continue; }
        if (c == 0xE2 && (unsigned char)s[0] == 0x80 && s[1]) { unsigned char q = (unsigned char)s[1]; s += 2; t[n++] = q == 0x93 || q == 0x94 ? '-' : q == 0x98 || q == 0x99 ? '\'' : q == 0x9C || q == 0x9D ? '"' : '?'; continue; }
        t[n++] = '?'; while (((unsigned char)*s & 0xC0) == 0x80) s++;
    }
    t[n] = 0; return n;
}
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[LONG + 8]; int n = ascii(t, s, LONG);
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static int tail(const char *s, int face, int x, int y, int w, unsigned c) { char t[LONG + 8]; ascii(t, s, LONG); const char *p = t; while (*p && jt_text_width(face, p) > w) p++; return jt_text_draw(&win, face, x, y, c, p); }   /* the end of it, where the typing is */
static int right(const char *s, int face, int y, unsigned c) { int x = (int)win.width - PAD - jt_text_width(face, s); jt_text_draw(&win, face, x, y, c, s); return x; }
static int low_one(const struct part *a) { return a->qty <= a->low; }
static int earlier(int a, int b) { const struct part *x = &parts[a], *y = &parts[b]; return same(x->cat, y->cat) ? 0 : before(x->cat, y->cat); }
static void sift(void) {   /* the rows of the list on the screen */
    nr = 0; if (over == PICKER || (!over && view == SHELF)) {
        for (int i = 0; i < np; i++) {
            char t[80]; int used = 0; specs(t, 0, &parts[i]); if (over == PICKER) for (int k = 0; k < nn; k++) if (needs[k].job == editing && same(needs[k].part, parts[i].id)) used = 1;
            if (used || !(within(parts[i].name, typed) || within(parts[i].cat, typed) || within(t, typed))) continue;
            int j = nr++; while (j && earlier(i, jrow[j - 1])) { jrow[j] = jrow[j - 1]; j--; } jrow[j] = i;
        }
    } else if (view == WORK) { for (int s = 0; s <= PAID; s++) for (int i = 0; i < nj; i++) if (jobs[i].status == s && (within(jobs[i].who, typed) || within(jobs[i].where, typed) || within(stages[s], typed))) jrow[nr++] = i; }
    else if (view == TODAY) {
        for (int i = 0; i < nj; i++) if (due(&jobs[i])) { int j = nr++; while (j && jobs[i].at < jobs[jrow[j - 1]].at) { jrow[j] = jrow[j - 1]; j--; } jrow[j] = i; }
        for (int i = 0; i < np; i++) if (wanted(i)) jrow[nr++] = ~i;
    }
}
static int count(void) { return !over && view == PAST ? nc : !over && view == MORE ? 3 : nr + (!over && (view == SHELF || view == WORK)); }   /* the last row of Parts and Jobs adds one */
static int spring(void) { return within(buf[1], "spring"); }
static int fields(void) {   /* how many lines the form has */
    if (over == PART_FORM) return spring() ? 9 : 5;
    int n = 6; for (int k = 0; k < nn; k++) n += needs[k].job == editing; return n + 1;   /* name, address, notes, day, time, add a part, its parts, and move on */
}
static int nth_need(int i) { for (int k = 0; k < nn; k++) if (needs[k].job == editing && !i--) return k; return -1; }
static void form(void) {
    static const char *const ask[] = {"Name", "Category", "On the shelf", "Low stock at", "Cost each", "Wire size", "Inside diameter", "Length", "Wind"}, *const job_ask[] = {"Customer", "Address", "Notes", "Day", "Time"};
    int W = (int)win.width, n = fields(), R = ((int)win.height - TOP - 34 - 40) / LINE, from = field >= R ? field - R + 1 : 0; char t[LONG + 8]; const struct job *j = &jobs[editing];
    if (over == PART_FORM) fit(editing < 0 ? "A new part" : parts[editing].name, JT_FACE_BOLD, PAD, TOP, W - 2 * PAD, INK);
    else { int x = PAD; for (int s = 0; s <= PAID; s++) x = jt_text_draw(&win, s == j->status ? JT_FACE_BOLD : JT_FACE_BODY, x, TOP, s <= j->status ? LINK : HINT, stages[s]) + 16; }
    for (int i = from; i < n && i < from + R; i++) {
        int y = TOP + 34 + (i - from) * LINE, k = -1, text = 0; const char *a = "", *b = ""; unsigned c = INK; if (i == field) rect(PAD - 6, y - 3, W - 2 * PAD + 12, LINE - 1, PICK);
        if (over == PART_FORM) { a = ask[i]; if (i == 8) b = wind == 0 ? "not set" : wind == 1 ? "left" : "right"; else { b = buf[i]; text = 1; if (!blen[i]) { b = i == 0 ? "type it" : i == 1 ? "Other" : i < 4 ? "0" : i == 4 ? "0.00" : "inches"; c = HINT; } } }
        else if (i < 3) { a = job_ask[i]; b = buf[i]; text = 1; if (!blen[i]) { b = "type it"; c = HINT; } }
        else if (i < 5) { a = job_ask[i]; if (j->at == NONE) { b = i == 3 ? "not set" : ""; c = HINT; } else { int m = when(t, 0, j->at); if (i == 3) t[m - 7] = 0; b = i == 3 ? t : t + m - 5; } }
        else if (i < n - 2) { k = nth_need(i - 5); int p = part_of(needs[k].part), m = num(t, 0, needs[k].qty); m = put(t, m, " x "); ascii(t + m, p < 0 ? "Removed part" : parts[p].name, 120); a = i == 5 ? "Parts" : ""; b = t; if (p >= 0 && !j->taken && parts[p].qty < needs[k].qty) c = RED; }
        else if (i == n - 2) { a = nn && n > 7 ? "" : "Parts"; b = j->taken ? "taken off the shelf" : "add a part"; c = j->taken ? HINT : LINK; }
        else { if (j->status == PAID) { b = "paid, and done"; c = HINT; } else { put(t, put(t, 0, "move to "), stages[j->status + 1]); b = t; c = LINK; } }
        jt_text_draw(&win, JT_FACE_BODY, PAD, y, HINT, a);
        int x = (text && i == field && blen[i] ? tail : fit)(b, i == field ? JT_FACE_BOLD : JT_FACE_BODY, PAD + 124, y, W - 2 * PAD - 130, c);
        if (text && i == field && blen[i] && !stuck[i]) rect(x + 1, y, 2, 18, LINK);
    }
}
static int stock(char *t, int n, int have, int want) { n = put(t, n, "need "); n = num(t, n, want); n = put(t, n, ", have "); return num(t, n, have); }
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD, list = !over || over == PICKER, R = (H - TOP - 40 - 36) / ROW, C, n; const char *foot = ""; char t[400], s[100];
    rect(0, 0, W, H, BG); sift(); C = count(); if (sel >= C) sel = C ? C - 1 : 0;
    for (int i = 0; i < COUNT(views); i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 16, i == view ? LINK : HINT, views[i]) + 18;
    if (!list) {
        form(); int f = fields();
        foot = over == PART_FORM ? field == 2 || field == 3 || field == 8 ? "left/right changes it   enter saves it   esc leaves it as it was" : "type it   up/down   enter saves it   esc leaves it as it was" :
               field < 3 ? "type it   up/down   esc back" : field == 3 ? "left/right a day   delete clears it   esc back" : field == 4 ? "left/right a quarter hour   esc back" : field < f - 2 ? "left/right how many   delete takes it off   esc back" : "enter does it   esc back";
    } else {
        if (over == PICKER || view == SHELF || view == WORK) {
            rect(PAD, TOP - 6, W - 2 * PAD, 30, RULE); rect(PAD + 1, TOP - 5, W - 2 * PAD - 2, 28, FIELD); x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, INK, typed);
            if (tlen) rect(x + 1, TOP, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, HINT, view == WORK && !over ? "type a customer or a street" : "type spring, cable, 893...");
        } else if (view == TODAY) { int d = 0; for (int i = 0; i < nj; i++) d += due(&jobs[i]); if (today() < 0) put(t, 0, "The clock is not set yet, so today is not known"); else if (!d) put(t, 0, "Nothing scheduled today"); else { n = num(t, 0, d); put(t, n, d == 1 ? " job today" : " jobs today"); } jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, t); }
        else if (view == PAST) jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, nc ? "Every change to the shelf" : "No stock changes yet");
        else { int all = 0, l = 0, open = 0, paid = 0; for (int i = 0; i < np; i++) { all += parts[i].qty; l += low_one(&parts[i]); } for (int i = 0; i < nj; i++) { open += jobs[i].status < COMPLETE; paid += jobs[i].status == PAID; }
            n = num(t, 0, all); n = put(t, n, " parts in stock, "); n = num(t, n, l); n = put(t, n, " running low, "); n = num(t, n, open); n = put(t, n, " open jobs, "); n = num(t, n, paid); put(t, n, " paid"); jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, t); }
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        for (int i = top; i < C && i < top + R; i++) {
            int y = TOP + 36 + (i - top) * ROW, r = W - PAD; const char *a = "", *side = ""; unsigned c = HINT; t[0] = s[0] = 0;
            if (i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            if (!over && view == PAST) { const struct change *h = &past[i]; a = h->what; n = ascii(t, h->why, 120); n = put(t, n, ".  "); when(t, n, h->at); if (h->by > 0) s[0] = '+'; num(s, h->by > 0, h->by); side = s; c = h->by < 0 ? RED : LINK; }
            else if (!over && view == MORE) {
                a = i == 0 ? "Stock list for a spreadsheet" : i == 1 ? "Parts used, for the accountant" : "Start the shelf again";
                if (i == 0) put(t, 0, "Enter writes STOCK.CSV on the card"); else if (i == 1) { put(t, 0, "Left and right pick the month, enter writes it on the card"); n = put(s, 0, months[month % 12]); s[n++] = ' '; num(s, n, month / 12); side = s; c = LINK; } else put(t, 0, "Puts back the fifteen parts it came with. Your jobs stay");
            } else if (i == nr) { a = view == SHELF ? "Add a part" : tlen ? "Add a job" : "Add a job: type the customer's name first"; if (tlen) { n = put(t, 0, view == SHELF ? "called " : "for "); put(t, n, typed); } }
            else if (!over && view == TODAY && jrow[i] < 0) { const struct part *p = &parts[~jrow[i]]; int w = wanted(~jrow[i]); a = p->name; put(t, 0, "to load today"); stock(s, 0, p->qty, w); side = s; c = p->qty < w ? RED : HINT; }
            else if (over == PICKER || view == SHELF) { const struct part *p = &parts[jrow[i]]; a = p->name; n = ascii(t, p->cat, 60); char q[80]; if (specs(q, 0, p)) { n = put(t, n, ".  "); n = put(t, n, q); } if (p->cost >= 0) { n = put(t, n, ".  $"); money(t, n, p->cost); } n = put(s, 0, low_one(p) ? "low   " : ""); num(s, n, p->qty); side = s; c = low_one(p) ? RED : INK; }
            else { const struct job *j = &jobs[jrow[i]]; int k = 0; a = j->who; n = 0; if (j->at != NONE) { n = when(t, n, j->at); n = put(t, n, ".  "); } for (int q = 0; q < nn; q++) if (needs[q].job == jrow[i]) k += needs[q].qty; if (k) { n = num(t, n, k); n = put(t, n, k == 1 ? " part.  " : " parts.  "); } ascii(t + n, j->where, 120); side = stages[j->status]; c = j->status == PAID ? HINT : LINK; }
            if (side[0]) r = right(side, JT_FACE_BOLD, y + 2, c) - 12;
            fit(a, JT_FACE_BOLD, PAD, y + 2, r - PAD, INK); fit(t, JT_FACE_BODY, PAD, y + 21, W - 2 * PAD, HINT);
        }
        int add = !over && sel == nr; foot = over ? "enter puts it on the job   esc back" : view == TODAY ? nr ? "enter opens it   right completes a job   tab next page" : "tab next page" : view == SHELF ? add ? "enter adds one   tab next page" : "left/right counts it   enter opens it   delete   tab" : view == WORK ? add ? "enter adds one   tab next page" : "enter opens it   right moves it on   delete   tab" : view == MORE ? "enter does it   tab next page" : "up/down   tab next page";
    }
    fit(note ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, note ? INK : HINT);
}

/* ---- the keys --------------------------------------------------------------------- */
static void clear(void) { typed[tlen = 0] = 0; sel = top = 0; }
static void hold(int i, const char *s) { int n = len(s); stuck[i] = n > LONG; blen[i] = n > LONG ? LONG : n; for (int k = 0; k < blen[i]; k++) buf[i][k] = s[k]; while (stuck[i] && blen[i] && ((unsigned char)buf[i][blen[i]] & 0xC0) == 0x80) blen[i]--; buf[i][blen[i]] = 0; }
static void open_part(int i) {
    static const struct part none = {.name = "", .cat = "", .low = 2, .cost = -1}; const struct part *a = i < 0 ? &none : &parts[i]; char t[16]; int v; const char *p;
    over = PART_FORM; editing = i; field = 0; hold(0, i < 0 ? typed : a->name); hold(1, a->cat); num(t, 0, a->qty); hold(2, t); num(t, 0, a->low); hold(3, t); t[0] = 0; if (a->cost >= 0) money(t, 0, a->cost); hold(4, t);
    const char *const size[] = {a->wire, a->across, a->length}; for (int k = 0; k < 3; k++) { t[0] = 0; if (size[k] && (p = size[k], number(&p, 3, &v))) thousandths(t, 0, v); hold(5 + k, t); }
    wind = !a->wind ? 0 : same(a->wind, "LH") ? 1 : 2; opened = a->qty; clear(); say("doorstock: part ", i);
}
static void sized(char **to, const char *s) {   /* a spring's size: left as the file had it unless it was changed */
    int was = -1, v = amount(s, 3); const char *p = *to; if (p) number(&p, 3, &was);
    if (v == was) return;
    char t[16]; if (v < 0) { *to = 0; return; } thousandths(t, 0, v); *to = keep(t);
}
static int blank(const char *s) { while (*s == ' ') s++; return !*s; }
static int save_part(void) {
    if (locked) { save(); return 0; }
    if (blank(buf[0])) { note = "It needs a name."; field = 0; return 0; }
    int q = amount(buf[2], 0), l = amount(buf[3], 0), c = amount(buf[4], 2);
    if (q < 0 || q > MOST || l < 0 || l > MOST || (blen[4] && (c < 0 || c > 99999999))) { note = "One of those numbers cannot be read."; field = q < 0 || q > MOST ? 2 : l < 0 || l > MOST ? 3 : 4; return 0; }
    if (spring()) for (int k = 5; k < 8; k++) if (blen[k] && amount(buf[k], 3) < 0) { note = "One of those numbers cannot be read."; field = k; return 0; }
    int added = editing < 0; if (added && np == PARTS) { note = "The shelf is full here."; return 0; }
    struct part a = added ? (struct part){.id = fresh()} : parts[editing];
    if (!stuck[0]) a.name = keep(buf[0]);
    if (!stuck[1]) a.cat = keep(blen[1] ? buf[1] : "Other");
    a.low = l; a.cost = blen[4] ? c : -1; if (spring()) { sized(&a.wire, buf[5]); sized(&a.across, buf[6]); sized(&a.length, buf[7]); a.wind = wind == 0 ? 0 : wind == 1 ? "LH" : "RH"; }
    if (!a.id || !a.name || !a.cat) { note = "There is no room for that."; return 0; }
    if (added) { a.qty = q; parts[np++] = a; add_change(a.name, q, "Added"); } else { parts[editing] = a; adjust(editing, q - opened, "Count"); }
    over = PAGE; save(); say("doorstock: parts ", np); return 1;
}
static void open_job(int i) { over = JOB_FORM; editing = i; field = 0; hold(0, jobs[i].who); hold(1, jobs[i].where); hold(2, jobs[i].notes); clear(); say("doorstock: job ", i); }
static void settle(void) {   /* what was typed on the job, kept as the phone keeps it: at once */
    struct job *j = &jobs[editing]; char **const to[] = {&j->who, &j->where, &j->notes}; int changed = 0; if (over != JOB_FORM || locked) return;
    for (int i = 0; i < 3; i++) { int k = 0; const char *was = *to[i]; if (stuck[i] || (!i && blank(buf[0]))) continue; while (was[k] && was[k] == buf[i][k]) k++; if (was[k] == buf[i][k]) continue; char *s = keep(buf[i]); if (s) { *to[i] = s; changed = 1; } }
    if (changed) save();
}
static void look(int v) { settle(); view = v; over = PAGE; clear(); if (!month && now()) { int y, m, d; civil(local(now()) / 86400, &y, &m, &d); month = y * 12 + m - 1; } sift(); say("doorstock: page ", v); }
static int move_on(int i) { int was = jobs[i].status; advance(i); if (jobs[i].status == was) return 0; save(); say("doorstock: status ", jobs[i].status); return 1; }
static int enter(void) {
    if (over == PART_FORM) { save_part(); return 1; }
    if (over == JOB_FORM) {
        int n = fields(); settle(); if (field == n - 1) return move_on(editing);
        if (field == n - 2 && !jobs[editing].taken && !locked) { over = PICKER; clear(); return 1; }
        if (field < n - 1) field++;
        return 1;
    }
    sift(); if (sel >= count()) return 0;
    if (over == PICKER) { if (nn == NEEDS) { note = "There is no room for another."; return 1; } needs[nn++] = (struct need){(short)editing, parts[jrow[sel]].id, 1, -1}; over = JOB_FORM; clear(); field = fields() - 3; save(); say("doorstock: needs ", nn); return 1; }
    if (view == MORE) {
        if (sel == 2) { if (locked) { save(); return 1; } if (arm != 3) { arm = 3; note = "Press enter again to put back the parts it came with."; return 1; } arm = 0; restock(); save(); say("doorstock: parts ", np); return 1; }
        char f[16]; int n; if (sel) { n = put(f, 0, "JOBS"); n = two(f, n, month / 12 % 100); n = two(f, n, month % 12 + 1); put(f, n, ".CSV"); n = month_csv(month); if (!n) { note = "No finished job used a part that month."; return 1; } n = o; } else { put(f, 0, "STOCK.CSV"); n = shelf_csv(); }
        note = n >= FILE_MAX || jt_writefile(f, out, (unsigned)n) != n ? "The card would not take it." : sel ? "Written on the card, as JOBS, the year and the month." : "Written on the card as STOCK.CSV."; say("doorstock: wrote ", n); return 1;
    }
    if (view == PAST) return 0;
    if (sel == nr) {
        if (view == SHELF) { open_part(-1); return 1; }
        if (blank(typed)) return 0;
        if (locked) { save(); return 1; }
        if (!add_job(typed)) { note = "There is no room for another job."; return 1; }
        save(); open_job(0); say("doorstock: jobs ", nj); return 1;
    }
    if (view == SHELF) open_part(jrow[sel]); else if (jrow[sel] < 0) open_part(~jrow[sel]); else open_job(jrow[sel]);
    return 1;
}
static int back(void) { if (over == PICKER) { over = JOB_FORM; clear(); } else if (over) { settle(); over = PAGE; } else if (tlen) clear(); else return 0; return 1; }
static int click(int x, int y) {
    if (y < TOP - 8) { int p = PAD; for (int i = 0; i < COUNT(views); i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { look(i); return 1; } p += w + 18; } return 0; }
    if (over && over != PICKER) { int R = ((int)win.height - TOP - 34 - 40) / LINE, i = (y - TOP - 31) / LINE + (field >= R ? field - R + 1 : 0); if (y < TOP + 31 || i >= fields()) return 0; settle(); field = i; return over == JOB_FORM && i >= fields() - 2 ? enter() : 1; }
    int i = (y - TOP - 36) / ROW; if (y < TOP + 36 || i >= ((int)win.height - TOP - 40 - 36) / ROW || top + i >= count()) return 0;
    if (sel != top + i) { sel = top + i; return 1; }
    return enter();
}
static int type(int k, char *s, int *n, int most) {   /* a letter, or a rub out of a whole one */
    if (k == '\b' || k == 127) { if (!*n) return 0; do (*n)--; while (*n && ((unsigned char)s[*n] & 0xC0) == 0x80); } else if (k >= ' ' && k < 127 && *n < most) s[(*n)++] = (char)k; else return 0;
    s[*n] = 0; return 1;
}
static int form_key(int k, int side) {
    int rub = k == '\b' || k == 127 || k == JT_KEY_DELETE;
    if (over == PART_FORM) {
        if (field == 8) { if (!side) return 0; wind = (wind + 3 + side) % 3; return 1; }
        if (side && (field == 2 || field == 3)) { int v = amount(buf[field], 0) + side; char t[16]; if (v < 0) v = 0; num(t, 0, v); hold(field, t); return 1; }
        return side || stuck[field] ? 0 : type(k, buf[field], &blen[field], LONG);
    }
    struct job *j = &jobs[editing]; int n = fields();
    if (field < 3) { if (stuck[field]) { note = "That is too long to change here. It is kept."; return 1; } return side ? 0 : type(k, buf[field], &blen[field], LONG); }
    if (locked) { save(); return 1; }
    if (field < 5) {
        if (rub) j->at = NONE; else if (!side) return 0;
        else if (j->at == NONE) { int t = now(), l = local(t); j->at = t - l % 86400 + 9 * 3600; }   /* nine this morning */
        else j->at += side * (field == 3 ? 86400 : 900);
        save(); return 1;
    }
    if (field >= n - 2 || j->taken) return 0;
    int i = nth_need(field - 5); if (rub) { drop_need(i); save(); return 1; }
    if (!side || needs[i].qty + side < 1 || needs[i].qty + side > 99) return 0;
    needs[i].qty += side; save(); return 1;
}
static int key(int k) {   /* 0 when it did nothing */
    int up = k == JT_KEY_UP, down = k == JT_KEY_DOWN, side = k == JT_KEY_RIGHT ? 1 : k == JT_KEY_LEFT ? -1 : 0, armed = arm; if (k != '\n' && k != JT_KEY_ENTER) arm = 0;
    if (k == '\t') { look((view + 1) % COUNT(views)); return 1; }
    if (k == '\n' || k == JT_KEY_ENTER) return enter();
    if (over && over != PICKER) { if (up || down) { settle(); if (up && field) field--; else if (down && field + 1 < fields()) field++; return 1; } return form_key(k, side); }
    sift(); if (up) { if (sel) sel--; return 1; } if (down) { if (sel + 1 < count()) sel++; return 1; }
    if (over == PICKER) { if (side || !type(k, typed, &tlen, TYPED)) return 0; sel = top = 0; return 1; }
    int i = sel < nr ? jrow[sel] : -1;
    if (view == MORE) { if (sel != 1 || !side) return 0; month += side; return 1; }
    if (side && view == SHELF && sel < nr) { if (locked) save(); else if (parts[i].qty + side >= 0) { adjust(i, side, "Count"); save(); say("doorstock: count ", parts[i].qty); } return 1; }
    if (side > 0 && (view == WORK || view == TODAY) && sel < nr && i >= 0) { if (locked) { save(); return 1; } char *id = jobs[i].id; move_on(i); sift(); for (int r = 0; r < nr; r++) if (jrow[r] >= 0 && view == WORK && jobs[jrow[r]].id == id) sel = r; return 1; }
    if (side) return 0;
    if (k == JT_KEY_DELETE && (view == SHELF || view == WORK) && sel < nr) {
        if (locked) { save(); return 1; }
        if (armed != sel + 10) { arm = sel + 10; note = view == SHELF ? "Press delete again to take that part away." : "Press delete again to take that job away."; return 1; }
        if (view == SHELF) { for (np--; i < np; i++) parts[i] = parts[i + 1]; } else drop_job(i);
        save(); say(view == SHELF ? "doorstock: parts " : "doorstock: jobs ", view == SHELF ? np : nj); return 1;
    }
    if (view != SHELF && view != WORK) return 0;
    if (!type(k, typed, &tlen, TYPED)) return 0;
    sel = top = 0; sift(); say("doorstock: list ", nr); return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "doorstock: no window\n", 21); jt_exit(1); }
    seed = 0x9E3779B9u; load(); say(locked ? "doorstock: too big " : kept ? "doorstock: kept " : "doorstock: starts with ", np); int day = today(); look(TODAY); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0; seed += 2654435769u;   /* how long each key took to come makes the next id */
        if (r == -11) {   /* -EAGAIN */
            if (today() != day) { day = today(); draw(); flags = JT_POLL_PRESENT; continue; }   /* the clock was set, or it is tomorrow */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; note = 0; arm = 0; click(ev.a, ev.b); draw(); flags = JT_POLL_PRESENT; continue; }
        if (ev.kind != JT_EV_KEY) continue;
        note = 0;
        if (ev.a == JT_KEY_ESC) { arm = 0; if (!back()) break; }
        else if (!key(ev.a)) continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    settle(); jt_write(1, "doorstock: closed\n", 18);
    jt_exit(0);
}
