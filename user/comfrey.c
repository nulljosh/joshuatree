/* comfrey: Comfrey as a ring-3 program (30.51.0, the Pi): small habits, what two substances do together, where to press, and a dose log.
 *
 * Joshua's health app (comfrey.jaybulb.com) without the sign-in, the face scan and the drawn maps. The habits, the points, the 200 substances
 * and which of them each warning is about are Comfrey's own (user/comfrey_data.h, made by tools/gen/comfrey-data.mjs), so this never decides
 * for itself that a warning does not apply. A pair with no warning is told "no entry", never "safe". It never goes online and names nothing
 * in the serial log: the plan, the ticks and the doses stay in JT/COMFREY.TXT. A file it cannot read is kept as COMFREY.OLD, not written over.
 * tools/checks/arm64-comfrey-check.py holds every pair of the 200 to Comfrey's own answer. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "comfrey_data.h"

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
#define HABITS COUNT(c_habits)
#define BODIES COUNT(c_bodies)
#define DRUGS COUNT(c_drugs)
#define ROUTES COUNT(c_routes)
#define TRACKS COUNT(c_tracks)
#define DAYS 14          /* of ticks kept; seven are shown */
#define DOSES 300
#define FOUND 100        /* nine warnings each way and nine times nine shared */
#define FILE_MAX 32768   /* DOSES lines of 72, DAYS lines of every habit */
#define MOST 10000000    /* 10000, in thousandths: Comfrey's own limit on a dose */
#define TYPED 40
#define PAD 20
#define TOP 50
#define ROW 44
#define LINE 21

enum { TODAY, CHECK, BODY, LOG };                              /* the pages */
enum { PAGE, LIBRARY, READER, FORM };                          /* what is over the page */
enum { L_NONE, L_TODAY, L_HABITS, L_DRUGS, L_BODY, L_LOG };    /* the list on the screen */
struct found { short a, b; unsigned char bad; };               /* c_warns rows; b is -1 when a names the other one, else both warn of the same thing */
struct dose { int when, amt; char id[24], unit[8], route[20]; char felt; };
struct tick { int day; unsigned long long on; };

static struct jt_window_info win JT_DATA;
static int view JT_DATA, over JT_DATA, under JT_DATA, sel JT_DATA, top JT_DATA, item JT_DATA, scroll JT_DATA, more JT_DATA, nr JT_DATA, tlen JT_DATA;
static int one JT_DATA = -1, two JT_DATA = -1;                 /* the substances on Check, or -1 */
static int today JT_DATA, arm JT_DATA;                         /* days since 1970, 0 until the clock is set; the log row about to go */
static int field JT_DATA, route JT_DATA, felt JT_DATA, alen JT_DATA, from JT_DATA;
static char amount[10] JT_DATA, typed[TYPED + 1] JT_DATA;
static short row[DRUGS > BODIES ? DRUGS : BODIES] JT_DATA;
static short plan[TRACKS][C_PLAN] JT_DATA;
static int pn[TRACKS] JT_DATA, nt JT_DATA, nd JT_DATA, nf JT_DATA;
static struct tick ticks[DAYS] JT_DATA;
static struct dose doses[DOSES] JT_DATA;
static struct found found[FOUND] JT_DATA;
static char file[FILE_MAX] JT_DATA;
static const char *note JT_DATA;
static const char *const views[] = {"Today", "Check", "Body", "Doses"};
static const char *const worst[] = {"Minor", "Moderate", "Major"};
static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return !*a && !*b; }
static void say(const char *a, int v) { char l[64]; int n = put(l, 0, a); if (v < 0) { l[n++] = '-'; v = -v; } n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}

/* ---- what two substances do together, as Comfrey's findInteractions has it ---- */
static int about(int w, int d) { return c_warns[w].who[d >> 3] >> (d & 7) & 1; }
static int target(const char *s) { int n = 0; while (s[n] && s[n] != '(') n++; while (n && s[n - 1] == ' ') n--; return n; }   /* what a warning is about: the words before its bracket */
static int within(const char *s, const char *t, int n) { for (; *s; s++) { int j = 0; while (j < n && s[j] && low(s[j]) == low(t[j])) j++; if (j == n) return 1; } return 0; }
static int alike(const char *a, int n, const char *b, int m) { if (n != m) return 0; while (n--) if (low(a[n]) != low(b[n])) return 0; return 1; }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void find(int a, int b) {
    const struct c_drug *A = &c_drugs[a], *B = &c_drugs[b]; nf = 0; if (a == b) return;
    for (int i = A->warn; i < A->warn + A->warns; i++) if (about(i, b)) found[nf++] = (struct found){(short)i, -1, c_warns[i].bad};
    for (int j = B->warn; j < B->warn + B->warns; j++) {
        int k = 0; if (!about(j, a)) continue;
        while (k < nf && !same(c_warns[found[k].a].text, c_warns[j].text)) k++;
        if (k == nf) found[nf++] = (struct found){(short)j, -1, c_warns[j].bad};
    }
    for (int i = A->warn; i < A->warn + A->warns; i++) for (int j = B->warn; j < B->warn + B->warns; j++) {   /* both warn of the same third thing */
        const char *s = c_warns[i].text, *t = c_warns[j].text; int n = target(s), k = 0;
        if (!alike(s, n, t, target(t)) || alike(s, n, A->name, len(A->name)) || alike(s, n, B->name, len(B->name))) continue;
        while (k < nf && !within(c_warns[found[k].a].text, s, n) && (found[k].b < 0 || !within(c_warns[found[k].b].text, s, n))) k++;
        if (k == nf && nf < FOUND) found[nf++] = (struct found){(short)i, (short)j, c_warns[i].bad > c_warns[j].bad ? c_warns[i].bad : c_warns[j].bad};
    }
    for (int i = 1; i < nf; i++) { struct found f = found[i]; int j = i; while (j && found[j - 1].bad < f.bad) { found[j] = found[j - 1]; j--; } found[j] = f; }   /* worst first, else as found */
}

/* ---- the plan, the ticks and the doses, and the file they live in ------------- */
static int clock(void) { int t = jt_time(0); return t < 1700000000 ? 0 : t; }
static int habit(const char *id) { for (int i = 0; i < HABITS; i++) if (same(c_habits[i].id, id)) return i; return -1; }
static int drug(const char *id) { for (int i = 0; i < DRUGS; i++) if (same(c_drugs[i].id, id)) return i; return -1; }
static int planned(int h) { int t = c_habits[h].track; for (int i = 0; i < pn[t]; i++) if (plan[t][i] == h) return i; return -1; }
static int nth(int i) { for (int t = 0; t < TRACKS; i -= pn[t++]) if (i < pn[t]) return plan[t][i]; return -1; }   /* the plan's i-th habit */
static int size(void) { int n = 0; for (int t = 0; t < TRACKS; t++) n += pn[t]; return n; }
static int ticked(int h, int day) { for (int i = 0; i < nt; i++) if (ticks[i].day == day) return (int)(ticks[i].on >> h & 1); return 0; }
static void start(void) {   /* the plan Comfrey starts you with, and nothing else */
    nt = nd = 0; for (int t = 0; t < TRACKS; t++) pn[t] = 0;
    for (int k = 1; k <= C_PLAN; k++) for (int h = 0; h < HABITS; h++) if (c_habits[h].first == k) { int t = c_habits[h].track; plan[t][pn[t]++] = (short)h; }
}
static int save(void) {
    int n = put(file, 0, "comfrey 1\np");
    for (int i = 0; i < size(); i++) { file[n++] = ' '; n = put(file, n, c_habits[nth(i)].id); }
    file[n++] = '\n';
    for (int i = 0; i < nt; i++) if (ticks[i].on) {
        n = num(file, put(file, n, "t "), ticks[i].day);
        for (int h = 0; h < HABITS; h++) if (ticks[i].on >> h & 1) { file[n++] = ' '; n = put(file, n, c_habits[h].id); }
        file[n++] = '\n';
    }
    for (int i = 0; i < nd; i++) {
        const struct dose *d = &doses[i];
        n = num(file, put(file, n, "d "), d->when); file[n++] = ' '; n = num(file, n, d->amt); file[n++] = ' '; n = put(file, n, d->unit); file[n++] = ' ';
        n = num(file, n, d->felt); file[n++] = ' '; n = put(file, n, d->id); file[n++] = ' '; n = put(file, n, d->route); file[n++] = '\n';
    }
    if (jt_writefile("COMFREY.TXT", file, (unsigned)n) == n) return 1;
    note = "The card would not keep that, so it is only here until you close this."; return 0;
}
static int whole(const char **p, int most) { int v = 0, n = 0; while (**p >= '0' && **p <= '9' && n < 10) { if (v > (2147483647 - 9) / 10) return -1; v = v * 10 + *(*p)++ - '0'; n++; } return n && v <= most ? v : -1; }
static int word(const char **p, char *d, int cap, int spaces) { int n = 0; while (**p > ' ' || (spaces && **p == ' ')) { if (n + 1 >= cap || **p > '~') return 0; d[n++] = *(*p)++; } d[n] = 0; return n; }
static int parse(const char *p) {   /* all of it, or 0 */
    const char *h = "comfrey 1\n"; char id[24]; while (*h) if (*p++ != *h++) return 0;
    while (*p) {
        int kind = *p++; if (kind != 'p' && *p++ != ' ') return 0;
        if (kind == 'p') {
            for (int t = 0; t < TRACKS; t++) pn[t] = 0;
            while (*p == ' ') { p++; if (!word(&p, id, sizeof id, 0)) return 0; int x = habit(id); if (x >= 0 && planned(x) < 0 && pn[c_habits[x].track] < C_PLAN) { int t = c_habits[x].track; plan[t][pn[t]++] = (short)x; } }
        } else if (kind == 't') {
            if (nt == DAYS || (ticks[nt].day = whole(&p, 100000)) < 0) return 0;
            ticks[nt].on = 0; while (*p == ' ') { p++; if (!word(&p, id, sizeof id, 0)) return 0; int x = habit(id); if (x >= 0) ticks[nt].on |= 1ull << x; }
            nt++;
        } else if (kind == 'd') {
            struct dose *d = &doses[nd]; if (nd == DOSES || (d->when = whole(&p, 2147483637)) < 0 || *p++ != ' ' || (d->amt = whole(&p, MOST)) < 1 || *p++ != ' ' || !word(&p, d->unit, sizeof d->unit, 0) || *p++ != ' ') return 0;
            int f = whole(&p, 5); if (f < 0 || *p++ != ' ' || !word(&p, d->id, sizeof d->id, 0) || *p++ != ' ' || !word(&p, d->route, sizeof d->route, 1)) return 0;
            d->felt = (char)f; nd++;
        } else return 0;
        if (*p++ != '\n') return 0;
    }
    return 1;
}
static void load(void) {
    int n = jt_readfile("COMFREY.TXT", file, sizeof file); start(); if (n <= 0) return;
    int fits = n < (int)sizeof file; if (fits) { file[n] = 0; for (int i = 0; i < n; i++) if (!file[i]) fits = 0; }
    if (fits && parse(file)) { say("comfrey: kept ", nd); return; }
    start(); jt_writefile("COMFREY.OLD", file, (unsigned)n); note = "The saved file could not be read. It is kept as COMFREY.OLD, and this starts again."; say("comfrey: could not read ", n);
}
static void tick(int h) {
    int i = 0, old = 0; if (!today) { note = "The clock is not set yet, so there is no day to tick."; return; }
    while (i < nt && ticks[i].day != today) i++;
    if (i == nt) { if (nt == DAYS) { for (int k = 1; k < nt; k++) if (ticks[k].day < ticks[old].day) old = k; i = old; } else nt++; ticks[i].day = today; ticks[i].on = 0; }
    ticks[i].on ^= 1ull << h; save();
}
static int done(void) { int n = 0; for (int i = 0; i < size(); i++) n += ticked(nth(i), today); return n; }
static void swap(int h) {   /* into the plan, or out of it */
    int t = c_habits[h].track, i = planned(h);
    if (i >= 0) { for (pn[t]--; i < pn[t]; i++) plan[t][i] = plan[t][i + 1]; }
    else if (pn[t] == C_PLAN) { note = "Five of each is the most. Take one off first."; return; }
    else plan[t][pn[t]++] = (short)h;
    save(); say("comfrey: plan ", size());
}
static int milli(const char *s) {   /* "12.5" is 12500, or -1 */
    int v = 0, dot = 0, n = 0; for (; *s; s++) { if (*s == '.') { if (dot) return -1; dot = 1; continue; } if (dot > 3 || (dot && dot++ > 3)) return -1; v = v * 10 + *s - '0'; n++; if (v > MOST) return -1; }
    if (!n) return -1;
    for (dot = dot ? dot - 1 : 0; dot < 3; dot++) { if (v > MOST / 10) return -1; v *= 10; }
    return v;
}
static int decimal(char *t, int n, int v) { n = num(t, n, v / 1000); v %= 1000; if (v) { t[n++] = '.'; for (int p = 100; v; p /= 10) { t[n++] = (char)('0' + v / p); v %= p; } } t[n] = 0; return n; }
static int when(char *t, int n, int s) {   /* "Tue Mar 31, 09:15" */
    int z = s / 86400 + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9;
    int h = s % 86400 / 3600, i = s % 3600 / 60;
    n = put(t, n, days[(s / 86400 + 4) % 7]); t[n++] = ' '; n = put(t, n, months[m - 1]); t[n++] = ' '; n = num(t, n, doy - (153 * mp + 2) / 5 + 1); n = put(t, n, ", ");
    t[n++] = (char)('0' + h / 10); t[n++] = (char)('0' + h % 10); t[n++] = ':'; t[n++] = (char)('0' + i / 10); t[n++] = (char)('0' + i % 10); t[n] = 0; return n;
}
static int recent(int i, int d) {   /* the i-th dose is the last of its kind, in the 24 hours up to now, and not of d */
    int t = clock(), x = drug(doses[i].id); if (x < 0 || x == d || doses[i].when > t || t - doses[i].when > 86400) return -1;
    for (int k = i + 1; k < nd; k++) if (same(doses[k].id, doses[i].id)) return -1;
    return x;
}
static int log_it(int d) {
    int t = clock(), a = milli(amount), n = 0; struct dose *x = &doses[nd];
    if (!t) note = "The clock is not set yet, so there is no time to log it at.";
    else if (a < 1) note = "Type a dose above 0, and no more than 10000.";
    else if (nd == DOSES) note = "The log is full. Take an old dose off first.";
    else {
        x->when = t; x->amt = a; x->felt = (char)felt; put(x->id, 0, c_drugs[d].id); put(x->unit, 0, c_drugs[d].unit); put(x->route, 0, c_routes[route]); nd++; n = 1;
        save(); say("comfrey: doses ", nd);
    }
    return n;
}

/* ---- the screen ----------------------------------------------------------------- */
static int kind(void) {
    if (over == LIBRARY) return L_HABITS;
    if (over) return L_NONE;
    if (view == TODAY) return L_TODAY;
    if (view == BODY) return L_BODY;
    if (view == LOG) return tlen ? L_DRUGS : L_LOG;
    return one < 0 || tlen ? L_DRUGS : L_NONE;
}
static int count(void) { int k = kind(); return k == L_TODAY ? size() + 1 : k == L_HABITS ? HABITS + COUNT(c_skips) : k == L_LOG ? nd : k ? nr : 0; }
static int hit(const char *s) { return within(s, typed, tlen); }
static void sift(void) {
    int k = kind(); nr = 0; sel = top = 0;
    if (k == L_DRUGS) { for (int p = 0; p < 2; p++) for (int i = 0; i < DRUGS; i++) { int name = !tlen || hit(c_drugs[i].name); if (p ? !name && hit(c_drugs[i].cat) : name) row[nr++] = (short)i; } }   /* names first, then kinds */
    else if (k == L_BODY) for (int i = 0; i < BODIES; i++) { const struct c_body *b = &c_bodies[i]; if (!tlen || hit(b->name) || hit(b->what) || hit(b->good) || hit(b->kind)) row[nr++] = (short)i; }
}
static int page(void) { return ((int)win.height - TOP - 52 - 36) / LINE; }
/* a label and what it says, wrapped, from line `on` of the reader: the line after it */
static int fact(const char *what, unsigned c, const char *s, int on) {
    const int x = PAD + 84, w = (int)win.width - PAD - x; int i = 0;
    if (!s[0]) return on;
    if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, PAD, TOP + 52 + (on - scroll) * LINE, c, what);
    while (s[i]) {
        char t[164]; int k = 0, cut = 0, j = i;
        while (s[j] && k < 160) { t[k++] = s[j++]; t[k] = 0; if (jt_text_width(JT_FACE_BODY, t) > w) { k--; break; } if (!s[j] || s[j] == ' ') cut = k; }
        if (!cut) cut = k ? k : 1;
        t[cut] = 0; i += cut; while (s[i] == ' ') i++;
        if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, x, TOP + 52 + (on - scroll) * LINE, INK, t);
        on++;
    }
    return on;
}
static unsigned shade(int bad) { return bad == 2 ? RED : bad ? LINK : HINT; }
static int warned(const struct found *f, const char *with, int on) {   /* one line of what find() found */
    char t[1400]; int n = 0; t[0] = 0; const char *s = c_warns[f->a].text;
    if (with) { n = put(t, n, with); n = put(t, n, ": "); }
    if (f->b < 0) put(t, n, s);
    else { n = put(t, n, "both warn of "); for (int i = 0; i < target(s); i++) t[n++] = s[i]; n = put(t, n, ". \""); n = put(t, n, s); n = put(t, n, "\" and \""); n = put(t, n, c_warns[f->b].text); put(t, n, "\""); if (!with) t[0] = 'B'; }
    return fact(worst[f->bad], shade(f->bad), t, on);
}
static int right(const char *s, int face, int y, unsigned c) { int x = (int)win.width - PAD - jt_text_width(face, s); jt_text_draw(&win, face, x, y, c, s); return x; }
static void head(const char *a, const char *b, unsigned c) { int w = (int)win.width - 2 * PAD; fit(a, JT_FACE_BOLD, PAD, TOP, w, INK); fit(b, JT_FACE_BODY, PAD, TOP + 22, w, c); }
static const char *reader(void) {   /* a habit, a thing to skip, a place to press, a substance, or two of them */
    char t[200]; int on = 0, n; const char *foot = "left/right the next one   esc back";
    if (over == READER && view == TODAY) {
        const struct c_habit *h = &c_habits[item]; n = put(t, 0, h->area); n = put(t, n, ", "); n = put(t, n, h->effort); n = put(t, n, ". "); n = put(t, n, h->evidence); if (planned(item) >= 0) put(t, n, ". In your plan"); head(h->title, t, LINK);
        on = fact("Why", HINT, h->summary, on); for (int i = 0; i < COUNT(h->steps) && h->steps[i]; i++) on = fact(i ? "" : "How", HINT, h->steps[i], on);
        on = fact("Know", HINT, h->note, on); foot = planned(item) >= 0 ? "space takes it off your plan   left/right   esc back" : "space puts it in your plan   left/right   esc back";
    } else if (over == READER) {
        const struct c_body *b = &c_bodies[item]; int s = b->kind[0] == 'F' && b->kind[2] == 'r' && !b->kind[3];   /* "For": a complaint, and where to press for it */
        head(b->name, s ? "Where to press for it" : b->what, LINK);
        if (s) { on = fact("Points", HINT, b->what, on); on = fact("Feet", HINT, b->where, on); on = fact("How", HINT, b->how, on); }
        else { on = fact("Where", HINT, b->where, on); on = fact("How", HINT, b->how, on); on = fact("For", HINT, b->time, on); on = fact("Good for", HINT, b->good, on); on = fact("Doctor", RED, b->see, on); }
        on = fact("", HINT, "It eases things. It does not diagnose or cure them.", on + 1);
    } else if (two < 0) {
        const struct c_drug *d = &c_drugs[one]; n = put(t, 0, d->cat); n = put(t, n, ". Half-life: "); put(t, n, d->half); head(d->name, t, LINK);
        for (int i = 0; i < d->warns; i++) { const struct c_warn *w = &c_warns[d->warn + i]; on = fact(worst[w->bad], shade(w->bad), w->text, on); }
        on = fact("Does", HINT, d->effects, on); for (int i = 0; i < COUNT(d->safer) && d->safer[i]; i++) on = fact(i ? "" : "Safer", HINT, d->safer[i], on);
        on = fact("About", HINT, d->notes, on); foot = "type a second one to check them together   enter logs a dose   esc back";
    } else {
        n = put(t, 0, c_drugs[one].name); n = put(t, n, " with "); put(t, n, c_drugs[two].name);
        head(t, nf ? worst[found[0].bad] : "No entry in the list", nf ? shade(found[0].bad) : HINT);
        for (int i = 0; i < nf; i++) on = warned(&found[i], 0, on);
        if (!nf) on = fact("", HINT, "Comfrey's list has nothing on these two. That does not mean they are safe together.", on);
        on = fact("", HINT, "This is a list, not a doctor. Ask a pharmacist.", on + 1); foot = "type another to check   esc back";
    }
    more = on > scroll + page(); if (more || scroll) right("up/down for more", JT_FACE_BODY, TOP + 22, HINT);
    return foot;
}
static void form(void) {
    static const char *const ask[] = {"Dose", "How", "How it felt"}; const struct c_drug *d = &c_drugs[item]; int W = (int)win.width, n, on = 0, left = 0; char t[80];
    head(d->name, "Logged at the time you press enter", HINT);
    for (int r = 0; r < 3; r++) {
        int y = TOP + 54 + r * 30; if (r == field) rect(PAD, y - 4, W - 2 * PAD, 28, PICK);
        jt_text_draw(&win, JT_FACE_BODY, PAD + 14, y, HINT, ask[r]);
        if (!r) { n = put(t, 0, alen ? amount : "type it"); t[n++] = ' '; put(t, n, alen ? d->unit : ""); } else if (r == 1) put(t, 0, c_routes[route]); else if (felt) put(t, num(t, 0, felt), " of 5"); else put(t, 0, "not said");
        jt_text_draw(&win, JT_FACE_BOLD, PAD + 140, y, !r && !alen ? HINT : INK, t);
    }
    scroll = 0; const int first = 5;   /* the reader's line under the fields */
    for (int bad = 2; bad >= 0; bad--) for (int i = nd - 1; i >= 0; i--) {   /* against everything in the last 24 hours, worst first */
        int x = recent(i, item); if (x < 0) continue;
        find(item, x);
        for (int k = 0; k < nf; k++) if (found[k].bad == bad) { if (first + on + 3 > page()) left++; else on = warned(&found[k], c_drugs[x].name, first + on) - first; }
    }
    if (left) { n = num(t, 0, left); put(t, n, " more with what you took today. Look them up in Check."); fact("", HINT, t, page() - 1); }
}
static void entry(int k, int i, char *a, char *b, const char **side) {   /* a list row: its name, the line under it, and what is at the right */
    int n; a[0] = b[0] = 0; *side = "";
    if (k == L_TODAY && i < size()) { const struct c_habit *h = &c_habits[nth(i)]; put(a, 0, h->title); n = put(b, 0, h->effort); n = put(b, n, ". "); put(b, n, h->summary); }
    else if (k == L_TODAY) { put(a, 0, "Choose your habits"); put(b, 0, "Up to five for how you look and five for how you live"); }
    else if (k == L_HABITS && i < HABITS) { const struct c_habit *h = &c_habits[i]; put(a, 0, h->title); n = put(b, 0, h->area); n = put(b, n, ", "); n = put(b, n, h->effort); n = put(b, n, ". "); put(b, n, h->evidence); *side = planned(i) >= 0 ? "in your plan" : ""; }
    else if (k == L_HABITS) { n = put(a, 0, "Leave alone: "); put(a, n, c_skips[i - HABITS][0]); put(b, 0, c_skips[i - HABITS][1]); }
    else if (k == L_DRUGS) { put(a, 0, c_drugs[row[i]].name); put(b, 0, c_drugs[row[i]].cat); }
    else if (k == L_BODY) { const struct c_body *x = &c_bodies[row[i]]; put(a, 0, x->name); put(b, 0, x->kind[0] == 'F' && x->kind[2] == 'r' ? x->how : x->good); *side = x->kind[0] == 'F' && x->kind[2] == 'r' ? "" : x->kind; }
    else if (k == L_LOG) { const struct dose *d = &doses[nd - 1 - i]; int x = drug(d->id); put(a, 0, x < 0 ? d->id : c_drugs[x].name); n = decimal(b, 0, d->amt); b[n++] = ' '; n = put(b, n, d->unit); b[n++] = ' '; n = put(b, n, d->route); n = put(b, n, ".  "); n = when(b, n, d->when); if (d->felt) { n = put(b, n, ".  Felt "); n = num(b, n, d->felt); put(b, n, " of 5"); } }
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, x = PAD, k = kind(), n; const char *foot = "", *side; static char a[1000], b[1000];
    rect(0, 0, W, H, BG);
    for (int i = 0; i < COUNT(views); i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 16, i == view ? LINK : HINT, views[i]) + 18;
    if (over == FORM) { form(); foot = field ? "left/right changes it   up/down   enter logs it   esc back" : "type the dose   up/down   enter logs it   esc back"; }
    else if (!k) foot = reader();
    else {
        int R = (H - TOP - 40 - 36) / ROW, C = count();
        if (k == L_DRUGS || k == L_BODY || k == L_LOG) {
            rect(PAD, TOP - 6, W - 2 * PAD, 30, RULE); rect(PAD + 1, TOP - 5, W - 2 * PAD - 2, 28, FIELD); x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, INK, typed);
            if (tlen) rect(x + 1, TOP, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, TOP, HINT, k == L_LOG ? "type a name to log a dose" : k == L_BODY ? "type headache, sleep, foot, LI-4..." : "type a medicine, a vitamin, a drink...");
        } else if (k == L_HABITS) jt_text_draw(&win, JT_FACE_BODY, PAD, TOP, HINT, "Three that last beat twenty that do not.");
        else { n = today ? num(a, 0, done()) : put(a, 0, "0"); n = put(a, n, " of "); n = num(a, n, size()); put(a, n, today ? " done today" : " done. The clock is not set yet"); jt_text_draw(&win, JT_FACE_BOLD, PAD, TOP, INK, a); right("the last seven days", JT_FACE_BODY, TOP, HINT); }
        if (sel >= C) sel = C ? C - 1 : 0;
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!C) fit(k == L_LOG ? "Nothing logged. It stays on this card and goes nowhere else." : "Nothing in the list has that.", JT_FACE_BODY, PAD, TOP + 42, W - 2 * PAD, HINT);
        for (int i = 0; i < R && top + i < C; i++) {
            int y = TOP + 36 + i * ROW, l = PAD, r = W - PAD, h = k == L_TODAY && top + i < size() ? nth(top + i) : -1; entry(k, top + i, a, b, &side);
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            if (h >= 0) {
                rect(PAD, y + 12, 18, 18, HINT); rect(PAD + 1, y + 13, 16, 16, BG); if (today && ticked(h, today)) rect(PAD + 3, y + 15, 12, 12, LINK);
                l += 30; r -= 7 * 14 + 10; for (int d = 0; d < 7; d++) { int on = today && ticked(h, today - 6 + d); rect(W - PAD - 7 * 14 + d * 14 + 4, y + 16, 10, 10, on ? LINK : RULE); }
            }
            if (side[0]) r = right(side, JT_FACE_BODY, y + 2, HINT) - 10;
            fit(a, JT_FACE_BOLD, l, y + 2, r - l, INK); fit(b, JT_FACE_BODY, l, y + 21, (h >= 0 ? r : W - PAD) - l, HINT);
        }
        foot = k == L_TODAY ? sel < size() ? "enter ticks it   right reads it   tab next page" : "enter opens   tab next page" : k == L_HABITS ? "enter reads it   space puts it in your plan   esc back" :
               k == L_LOG ? nd ? "delete takes one off   tab next page" : "tab next page" : k == L_BODY ? "enter opens   tab next page" : view == LOG ? "enter logs a dose of it   esc clears" : "enter picks it   tab next page";
    }
    fit(note ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, note ? INK : HINT);
}

/* ---- the keys ------------------------------------------------------------------- */
static void clear(void) { typed[tlen = 0] = 0; sift(); }
static void look(int v) { view = v; over = PAGE; one = two = -1; scroll = 0; clear(); say("comfrey: page ", v); }
static void read_it(int i) { if (over != READER) under = over; over = READER; item = i; scroll = 0; say("comfrey: reads ", i); }
static void fill_in(int d) { from = over == PAGE && view == CHECK; over = FORM; item = d; field = felt = alen = 0; amount[0] = 0; route = 0; while (route < ROUTES - 1 && !(c_drugs[d].routes >> route & 1)) route++; say("comfrey: form ", d); }
static int enter(void) {
    int k = kind(); if (k && sel >= count()) return 0;
    if (over == FORM) { if (log_it(item)) { const char *keep = note; look(LOG); note = keep; } return 1; }
    if (k == L_TODAY) { if (sel < size()) { tick(nth(sel)); say("comfrey: done ", done()); } else { over = LIBRARY; sel = top = 0; } }
    else if (k == L_HABITS) { if (sel >= HABITS) return 0; read_it(sel); }
    else if (k == L_BODY) read_it(row[sel]);
    else if (k == L_DRUGS) {
        int d = row[sel]; if (view == LOG) { typed[tlen = 0] = 0; fill_in(d); return 1; }
        scroll = 0; if (one < 0) one = d; else if (d == one) { note = "Pick a different second one."; return 1; } else two = d;
        clear(); if (two >= 0) { find(one, two); say("comfrey: found ", nf); say("comfrey: worst ", nf ? found[0].bad : -1); } else say("comfrey: about ", one);
    } else if (!over && view == CHECK && two < 0) fill_in(one);
    else return 0;
    return 1;
}
static int back(void) {   /* 0 when there is nothing to go back from */
    if (over == READER) { over = under; scroll = 0; } else if (over == FORM) { over = PAGE; scroll = 0; if (!from) clear(); } else if (over) { over = PAGE; sel = size(); top = 0; }
    else if (tlen) clear(); else if (two >= 0) { two = -1; scroll = 0; } else if (one >= 0) { one = -1; clear(); } else return 0;
    return 1;
}
static void step(int by) {   /* the reader's next or last one */
    if (view == TODAY) { if (item + by >= 0 && item + by < HABITS) { sel = under == LIBRARY ? item + by : sel; read_it(item + by); } }
    else if (sel + by >= 0 && sel + by < nr) { sel += by; read_it(row[sel]); }
}
static int click(int x, int y) {
    if (y < TOP - 8) { int p = PAD; for (int i = 0; i < COUNT(views); i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { look(i); return 1; } p += w + 18; } return 0; }
    if (over == FORM) { int r = (y - TOP - 50) / 30; if (y < TOP + 50 || r > 2) return 0; field = r; return 1; }
    int i = (y - TOP - 36) / ROW; if (!kind() || y < TOP + 36 || i >= ((int)win.height - TOP - 40 - 36) / ROW || top + i >= count()) return 0;
    sel = top + i; if (kind() != L_LOG) enter();
    return 1;
}
static int key(int k) {   /* 0 when it did nothing */
    int up = k == JT_KEY_UP, down = k == JT_KEY_DOWN, side = k == JT_KEY_RIGHT ? 1 : k == JT_KEY_LEFT ? -1 : 0, rub = k == '\b' || k == 127, l = kind(), armed = arm; arm = 0;
    if (k == '\t') { look((view + 1) % COUNT(views)); return 1; }
    if (k == '\n' || k == JT_KEY_ENTER) return enter();
    if (over == FORM) {
        if (up) { if (field) field--; } else if (down) { if (field < 2) field++; }
        else if (side && field == 1) { for (int r = route + side; r >= 0 && r < ROUTES; r += side) if (c_drugs[item].routes >> r & 1) { route = r; break; } }
        else if (side && field == 2) { if (felt + side >= 0 && felt + side <= 5) felt += side; }
        else if (rub) { if (!alen) return back(); field = 0; amount[--alen] = 0; }
        else if ((k >= '0' && k <= '9') || k == '.') { if (alen > 8) return 0; amount[alen++] = (char)k; amount[alen] = 0; field = 0; if (milli(amount) < 0 && !(alen == 1 && k == '.')) amount[--alen] = 0; }
        else return 0;
        return 1;
    }
    if (l == L_LOG && (k == JT_KEY_DELETE || rub)) {
        if (!nd) return 0;
        if (armed != sel + 1) { arm = sel + 1; note = "Press delete again to take that dose off the log."; return 1; }
        for (int i = nd - 1 - sel; i < nd - 1; i++) doses[i] = doses[i + 1];
        nd--; save(); say("comfrey: doses ", nd); return 1;
    }
    if (!l) {   /* reading */
        if (down) { if (more) scroll++; } else if (up) { if (scroll) scroll--; }
        else if (rub) return back();
        else if (over == READER) { if (side) step(side); else if (k == ' ' && view == TODAY) swap(item); else return 0; }
        else if (k > ' ' && k < 127) { two = -1; scroll = 0; typed[0] = (char)low(k); typed[tlen = 1] = 0; sift(); }
        else return 0;
        return 1;
    }
    if (up) { if (sel) sel--; } else if (down) { if (sel + 1 < count()) sel++; }
    else if (l == L_TODAY) { if (sel >= size()) return 0; if (k == ' ') return enter(); if (side <= 0) return 0; read_it(nth(sel)); }
    else if (l == L_HABITS) { if (rub) return back(); if (k != ' ' || sel >= HABITS) return 0; swap(sel); }
    else if (rub) { if (!tlen) return back(); typed[--tlen] = 0; sift(); }
    else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; sift(); say("comfrey: list ", nr); }
    else return 0;
    return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "comfrey: no window\n", 19); jt_exit(1); }
    today = clock() / 86400; load(); say("comfrey: done ", today ? done() : 0); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            int d = clock() / 86400; if (d != today) { today = d; draw(); flags = JT_POLL_PRESENT; continue; }   /* the clock was set, or it is tomorrow */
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
    jt_write(1, "comfrey: closed\n", 16);
    jt_exit(0);
}
