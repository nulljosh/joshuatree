/* samlocal.h, 15.12.0: what the Pi knows itself is never sent to the service. Included by ask.c, run from the main loop.
 *
 * Sums, the weather, the time, the date and "open X". A question counts only when every word of it is in the list below, so
 * "what's the weather in Paris" or "what time is it in Tokyo" still goes to the service. The weather is the reading the
 * Weather app uses (feeds.c), fetched if it is over ten minutes old.
 */
/* Plain arithmetic is answered on the Pi at once and never sent: digits, spaces, . + - * / ^ and parentheses, with an
   optional "what is" in front, quotes around it and a ? or = behind. The evaluator is the Calculator's (calc.c), so there
   is one parser. A sum it cannot do (1/0, an unbalanced bracket) goes to the service like any question. */
static int has_word(const char *q, unsigned n, const char *w) { unsigned i = 0; for (; w[i]; i++) if (i >= n || q[i] != w[i]) return 0; return 1; }
static int local_math(const char *q, unsigned n) {
    static const char *const lead[] = {"what is ", "what's ", "whats ", "calculate ", "calc "};
    char e[ASK_MAX + 1]; unsigned m = 0, digit = 0, op = 0;
    while (n && (q[0] == ' ' || q[0] == '"' || q[0] == '\'')) { q++; n--; }
    while (n && (q[n - 1] == ' ' || q[n - 1] == '"' || q[n - 1] == '\'' || q[n - 1] == '?' || q[n - 1] == '=')) n--;
    for (unsigned k = 0; k < sizeof lead / sizeof *lead; k++) {
        unsigned w = 0; while (lead[k][w]) w++;
        if (has_word(q, n, lead[k])) { q += w; n -= w; break; }
    }
    for (unsigned i = 0; i < n; i++) {
        char c = q[i];
        if (has_word(q + i, n - i, "% of ")) { for (const char *p = "/100*"; *p; p++) e[m++] = *p; op = 1; i += 4; continue; }   /* 15.12.0: 17% of 240 */
        if (c >= '0' && c <= '9') digit = 1;
        else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') op = 1;
        else if (c != ' ' && c != '.' && c != '(' && c != ')') return 0;
        e[m++] = c;
    }
    if (!digit || !op) return 0;
    e[m] = 0;
    char out[32];
    if (calc_eval_str(e, 0, out)) return 0;
    kputs("sam: "); kputs(out); kputs("\n");
    return 1;
}
int feeds_read(const char *leaf, char *buf, unsigned cap); void feeds_weather(void);   /* feeds.c */
void clock_local(unsigned long utc, unsigned *hh, unsigned *mm, unsigned *mon, unsigned *day);   /* desk.c */
unsigned long cal_utc(void); unsigned long cal_local(void);   /* crash.c and main.c: the Calendar's clock, 0 until the network set it */
enum { L_WEATHER = 1, L_TIME = 2, L_DATE = 4, L_TOMORROW = 8, L_ASKS = 16, L_HERE = 32 };   /* L_HERE: it means now and here, not "what is time" */
static const struct { const char *w; unsigned f; } l_words[] = {
    {"weather", L_WEATHER}, {"forecast", L_WEATHER}, {"temperature", L_WEATHER}, {"time", L_TIME}, {"date", L_DATE}, {"day", L_DATE},
    {"tomorrow", L_TOMORROW | L_HERE}, {"tomorrows", L_TOMORROW | L_HERE}, {"the", L_HERE}, {"it", L_HERE}, {"today", L_HERE}, {"todays", L_HERE}, {"now", L_HERE},
    {"outside", L_HERE}, {"here", L_HERE}, {"current", L_HERE}, {"like", L_HERE}, {"what", L_ASKS}, {"whats", L_ASKS}, {"how", L_ASKS}, {"hows", L_ASKS},
    {"is", 0}, {"right", 0}, {"tell", 0}, {"me", 0}, {"please", 0}, {"hey", 0}, {"sam", 0}, {"samantha", 0}, {"for", 0},
};
static char l_out[200]; static unsigned l_n;
static void l_put(const char *s) { while (*s && *s != '\n' && l_n < sizeof l_out - 1) l_out[l_n++] = *s++; l_out[l_n] = 0; }
static void l_num(int v) { char t[12]; unsigned k = sizeof t - 1; unsigned u = v < 0 ? (unsigned)-v : (unsigned)v; t[k] = 0; do t[--k] = (char)('0' + u % 10); while (u /= 10); if (v < 0) t[--k] = '-'; l_put(t + k); }
static int l_say(void) { said = l_out; said_n = l_n; say_wrapped("sam: ", l_out, l_n); return 1; }
static int l_int(const char **p) { int neg = 0, v = 0; while (**p == ' ') (*p)++; if (**p == '-') { neg = 1; (*p)++; } while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return neg ? -v : v; }
static const char *l_sky(int c) {   /* Open-Meteo's WMO codes */
    return c == 0 ? "clear" : c <= 2 ? "partly cloudy" : c == 3 ? "cloudy" : c <= 48 ? "foggy" : c <= 57 ? "drizzle" : c <= 67 ? "rain" : c <= 77 ? "snow" : c <= 82 ? "showers" : c <= 86 ? "snow showers" : "thunderstorms";
}
static int l_weather(int tomorrow) {
    static char f[1024];
    feeds_weather();
    int n = feeds_read("WEATHER.TXT", f, sizeof f - 1), have = 0, temp = 0, code = 0, days = 0, dc[2] = {0, 0}, hi[2] = {0, 0}, lo[2] = {0, 0};
    const char *city = "";
    f[n > 0 ? n : 0] = 0;
    for (const char *l = f; *l; ) {
        unsigned k = 0; while (l[k] && l[k] != '\n') k++;
        const char *v;
        if (has_word(l, k, "city ")) city = l + 5;
        else if (has_word(l, k, "have ")) { v = l + 5; have = l_int(&v); }
        else if (has_word(l, k, "temp ")) { v = l + 5; temp = l_int(&v); }
        else if (has_word(l, k, "code ")) { v = l + 5; code = l_int(&v); }
        else if (has_word(l, k, "d ") && days < 2) { v = l + 2; l_int(&v); dc[days] = l_int(&v); hi[days] = l_int(&v); lo[days] = l_int(&v); days++; }
        l += k; if (*l) l++;
    }
    if (!have || (tomorrow && days < 2)) { l_put("I can't get the weather right now."); return l_say(); }
    if (tomorrow) l_put("Tomorrow: "); else { l_num(temp); l_put(" degrees and "); }
    l_put(l_sky(tomorrow ? dc[1] : code)); l_put(" in "); l_put(city);
    if (days > tomorrow) { l_put(". High "); l_num(hi[tomorrow]); l_put(", low "); l_num(lo[tomorrow]); }
    l_put(".");
    return l_say();
}
static int l_clock(int date) {
    static const char *const dn[] = {"Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday", "Wednesday"};   /* 1 January 1970 was a Thursday */
    static const char *const mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    unsigned long utc = cal_utc(); unsigned h, m, mo, d;
    if (!utc) { l_put("I don't know yet. The clock sets itself once the network is up."); return l_say(); }
    clock_local(utc, &h, &m, &mo, &d);
    if (!date) { l_num((int)(h % 12 ? h % 12 : 12)); l_put(m < 10 ? ":0" : ":"); l_num((int)m); l_put(h >= 12 ? " PM" : " AM"); return l_say(); }
    l_put(dn[cal_local() / 86400 % 7]); l_put(", "); l_put(mn[mo - 1]); l_put(" "); l_num((int)d); l_put(".");
    return l_say();
}
static int l_open(const char *q, unsigned n) {   /* "open notes", "open the calculator app"; a name the Pi does not have goes to the service */
    char t[24]; unsigned k = 0;
    q += 5; n -= 5;
    if (has_word(q, n, "the ")) { q += 4; n -= 4; }
    if (n > 4 && has_word(q + n - 4, 4, " app")) n -= 4;
    if (!n || n >= sizeof t) return 0;
    for (; k < n; k++) t[k] = q[k];
    t[k] = 0;
    if (!app_open_name(t)) return 0;
    l_put("OK."); return l_say();   /* not "opened": parental controls may have refused it, and say so themselves */
}
static int local_answer(const char *q, unsigned n) {
    char s[ASK_MAX + 1]; unsigned k = 0, got = 0;
    for (unsigned i = 0; i < n && k < ASK_MAX; i++) {   /* lower case, no ' ? . ! or comma, one space between words */
        char c = q[i]; if (c >= 'A' && c <= 'Z') c += 32;
        if (c == '\'' || c == '?' || c == '.' || c == '!' || c == ',') continue;
        if (c == ' ' && (!k || s[k - 1] == ' ')) continue;
        s[k++] = c;
    }
    while (k && s[k - 1] == ' ') k--;
    s[k] = 0; l_n = 0;
    if (k > 5 && has_word(s, k, "open ")) return l_open(s, k);
    for (unsigned i = 0; i < k; ) {
        unsigned e = i, w = 0; while (e < k && s[e] != ' ') e++;
        for (; w < sizeof l_words / sizeof *l_words; w++) if (has_word(s + i, e - i, l_words[w].w) && !l_words[w].w[e - i]) break;
        if (w == sizeof l_words / sizeof *l_words) return 0;
        got |= l_words[w].f; i = e + 1;
    }
    if ((got & L_ASKS) && !(got & L_HERE)) return 0;   /* "what is time" is a question for her */
    unsigned what = got & (L_WEATHER | L_TIME | L_DATE);
    if (what == L_WEATHER) return l_weather((got & L_TOMORROW) != 0);
    if (got & L_TOMORROW) return 0;
    return what == L_TIME ? l_clock(0) : what == L_DATE ? l_clock(1) : 0;
}
