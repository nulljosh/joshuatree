/* samapps.h, 30.2.0, the first slice of 31: Calendar and Stocks in plain speech, with or without a network. Included by samlocal.h.
 *
 * "add dentist to my calendar on friday", "schedule dinner with mom december 24", "add tesla to my stocks". The day is said back
 * whole, so a wrong one shows. [[event YYYY-MM-DD TEXT]] and [[watch SYMBOL]] (ask.c's plugins) end in the same two functions. */
int event_add(const char *date, const char *t, unsigned n);   /* ufile.c: 1 kept, 2 that day is full, 3 the calendar is, 0 the card refused */
int watch_set(const char *sym, unsigned n, int on);           /* ufile.c: 1 done, 2 the list is full, 3 it was so already, 0 the card refused */
#define EVENT_LEN 39   /* user/calendar.c EVENT_TEXT_MAX - 1 */
static const char *const l_mon[] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"};
static const char *const l_wday[] = {"thursday", "friday", "saturday", "sunday", "monday", "tuesday", "wednesday"};   /* day 0, 1 January 1970, was a Thursday */
static long l_days(int y, int m, int d) {   /* days since 1970 */
    y -= m <= 2; long era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static void l_civil(long z, int *y, int *m, int *d) {
    z += 719468; long era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9); *y = (int)(yoe + era * 400 + (*m <= 2));
}
static int l_real(int y, int m, int d, long *day) { int a, b, c; *day = l_days(y, m, d); l_civil(*day, &a, &b, &c); return m >= 1 && m <= 12 && a == y && b == m && c == d; }   /* no 30 February */
static int l_number(const char **q, unsigned *n, int most) {   /* "24" or "24th" off the front, up to `most` digits; -1 for none */
    static const char *const th[] = {"st", "nd", "rd", "th"};
    int v = 0; unsigned i = 0;
    while (i < *n && i < (unsigned)most && (*q)[i] >= '0' && (*q)[i] <= '9') v = v * 10 + (*q)[i++] - '0';
    if (!i) return -1;
    if (most == 2) for (unsigned k = 0; k < 4; k++) if (l_starts(*q + i, *n - i, th[k])) { i += 2; break; }
    if (i < *n && (*q)[i] != ' ' && (*q)[i] != ',' && (*q)[i] != '-') return -1;
    while (i < *n && ((*q)[i] == ' ' || (*q)[i] == ',' || (*q)[i] == '-')) i++;
    *q += i; *n -= i; return v;
}
static int l_month(const char **q, unsigned *n) {   /* "december", "dec": 1 to 12, or 0 */
    for (int k = 0; k < 12; k++) {
        char s[4] = {l_mon[k][0], l_mon[k][1], l_mon[k][2], 0};
        unsigned i = l_starts(*q, *n, l_mon[k]); if (!i) i = l_starts(*q, *n, k == 8 ? "sept" : s); if (!i) i = l_starts(*q, *n, s);
        if (!i) continue;
        while (i < *n && ((*q)[i] == ' ' || (*q)[i] == ',')) i++;
        *q += i; *n -= i; return k + 1;
    }
    return 0;
}
/* All of q as a day: 1 with it in *day, 2 for "next friday", which people mean two ways (*day is the nearer one), 0 when it is not one. */
static int l_date(const char *q, unsigned n, long today, long *day) {
    static const char *const on[] = {"on the", "on", "for", "this", "the"}, *const next[] = {"next"};
    int y = 0, m, d, two = 0;
    while (l_lead(&q, &n, L_OF(on))) ;
    if (l_starts(q, n, "today") == n || l_starts(q, n, "tonight") == n) { *day = today; return today > 0; }
    if (l_starts(q, n, "tomorrow") == n) { *day = today + 1; return today > 0; }
    if (l_starts(q, n, "the day after tomorrow") == n || l_starts(q, n, "day after tomorrow") == n) { *day = today + 2; return today > 0; }
    two = l_lead(&q, &n, L_OF(next));
    for (int k = 0; k < 7; k++) if (l_starts(q, n, l_wday[k]) == n) {
        if (today <= 0) return 0;
        long w = (k - today % 7 + 7) % 7; *day = today + (w ? w : 7); return two ? 2 : 1;   /* "friday" said on a Friday is the next one */
    }
    if (two) return 0;
    if (n == 10 && q[4] == '-' && q[7] == '-') { y = l_number(&q, &n, 4); m = l_number(&q, &n, 2); d = l_number(&q, &n, 2); return !n && y >= 1970 && m > 0 && d > 0 && l_real(y, m, d, day); }
    if ((m = l_month(&q, &n))) d = l_number(&q, &n, 2);
    else { static const char *const of[] = {"of"}; d = l_number(&q, &n, 2); l_lead(&q, &n, L_OF(of)); m = l_month(&q, &n); }
    if (!m || d < 1) return 0;
    if (n) { y = l_number(&q, &n, 4); return !n && y >= 1970 && l_real(y, m, d, day); }
    if (today <= 0) return 0;                                    /* no year said and no clock to go by */
    int a, b; l_civil(today, &y, &a, &b);
    for (int k = 0; k < 5; k++, y++) if (l_real(y, m, d, day) && *day >= today) return 1;   /* 29 February waits for its year */
    return 0;
}
static void l_cap(const char *s) { char c[2] = {(char)(s[0] - 32), 0}; l_put(c); l_put(s + 1); }
static void l_day(long day, int full) { int y, m, d; l_civil(day, &y, &m, &d); if (full) { l_cap(l_wday[day % 7]); l_put(", "); } l_cap(l_mon[m - 1]); l_put(" "); l_num(d); }
static void l_iso(long day, char *o) {
    int y, m, d; l_civil(day, &y, &m, &d);
    for (int k = 3; k >= 0; k--, y /= 10) o[k] = (char)('0' + y % 10);
    o[4] = o[7] = '-'; o[5] = (char)('0' + m / 10); o[6] = (char)('0' + m % 10); o[8] = (char)('0' + d / 10); o[9] = (char)('0' + d % 10); o[10] = 0;
}
static void l_event(const char *t, unsigned n, long day) {   /* keeps it, and what to tell them */
    char iso[11]; l_iso(day, iso);
    if (!sd_ready()) { l_put("There is no card in, so I can't keep that."); return; }
    int r = event_add(iso, t, n);
    if (r != 1) { l_put(r == 2 ? "There is no room left on that day." : r == 3 ? "Calendar is full. Delete something first." : "The card did not take it."); return; }
    l_put("It's in Calendar, "); l_day(day, 1); l_put("."); if (n > EVENT_LEN) l_put(" A day holds 39 letters, so the end is cut.");
}
static int l_calendar(const char *q, unsigned n) {
    static const char *const add[] = {"add", "put"}, *const what[] = {"an event called", "an event for", "an event", "event"};
    static const char *const plan[] = {"schedule", "create an event called", "create an event for", "create an event", "make an event called", "make an event for", "new event", "add an event called", "add an event for", "add an event"};
    static const char *const cal[] = {"to my calendar", "on my calendar", "in my calendar", "into my calendar", "to the calendar", "on the calendar", "in the calendar", "to calendar"};
    static const char *const end[] = {" please", " thanks", " thank you", " for me"};
    long today = cal_utc() ? (long)(cal_local() / 86400) : 0, day = 0;
    char t[ASK_MAX + 1]; unsigned k = 0, named = 0; int hit = 0;
    const char *p = q; unsigned m = n;
    int asked = l_lead(&p, &m, L_OF(plan));
    if (!asked) { p = q; m = n; if (!l_lead(&p, &m, L_OF(add))) return 0; l_lead(&p, &m, L_OF(what)); }
    for (unsigned i = 0; i < m && k < ASK_MAX; i++) {   /* the words without "to my calendar", wherever it was said */
        unsigned l = 0;
        for (unsigned c = 0; !named && i && p[i - 1] == ' ' && c < sizeof cal / sizeof *cal && !l; c++) l = l_starts(p + i, m - i, cal[c]);
        if (l) { named = 1; i += l; if (i >= m) break; continue; }
        t[k++] = p[i];
    }
    while (l_tail(t, &k, L_OF(end))) ;
    if ((!asked && !named) || !k) return 0;
    for (unsigned i = 1; i < k && !hit; i++) if (t[i - 1] == ' ' && (hit = l_date(t + i, k - i, today, &day))) { k = i; }
    if (!hit) {
        if (!named) return 0;                                    /* "schedule" alone can be about anything */
        l_put(today ? "Which day? Say it like this: add dentist to my calendar on Friday." : "I don't know today's date yet. The clock sets itself once the network is up."); return l_say();
    }
    while (k && (t[k - 1] == ' ' || t[k - 1] == ',')) k--;
    if (hit == 2) { l_put("Do you mean "); l_day(day, 0); l_put(" or "); l_day(day + 7, 0); l_put("? Say it with the date."); return l_say(); }
    l_event(t, k, day); return l_say();
}
static int l_stocks(const char *q, unsigned n) {
    static const char *const add[] = {"add", "put", "watch"}, *const off[] = {"remove", "take", "drop", "delete", "stop watching"};
    static const char *const list[] = {" to my stocks", " to stocks", " to my watchlist", " to my watch list", " to the watchlist", " on my watchlist", " in my stocks"}, *const loose[] = {" in stocks", " stock", " shares"};
    static const char *const from[] = {" off my stocks", " from my stocks", " out of my stocks", " from stocks", " off my watchlist", " from my watchlist", " from my watch list"};
    static const char *const known[][2] = {{"apple", "AAPL"}, {"microsoft", "MSFT"}, {"google", "GOOGL"}, {"alphabet", "GOOGL"}, {"amazon", "AMZN"}, {"tesla", "TSLA"}, {"nvidia", "NVDA"}, {"meta", "META"},
        {"facebook", "META"}, {"netflix", "NFLX"}, {"amd", "AMD"}, {"intel", "INTC"}, {"disney", "DIS"}, {"shopify", "SHOP"}, {"costco", "COST"}, {"nike", "NKE"}, {"starbucks", "SBUX"}, {"walmart", "WMT"},
        {"spotify", "SPOT"}, {"uber", "UBER"}, {"boeing", "BA"}, {"air canada", "AC.TO"}, {"blackberry", "BB"}, {"visa", "V"}, {"mastercard", "MA"}, {"coca cola", "KO"}, {"mcdonalds", "MCD"}};
    int on = l_lead(&q, &n, L_OF(add));
    if (!on && !l_lead(&q, &n, L_OF(off))) return 0;
    int mine = on ? l_tail(q, &n, L_OF(list)) : l_tail(q, &n, L_OF(from));
    if (!mine && !l_tail(q, &n, L_OF(loose))) return 0;
    char s[12]; unsigned k = 0;
    for (unsigned i = 0; i < sizeof known / sizeof *known && !k; i++) if (l_starts(q, n, known[i][0]) == n) for (; known[i][1][k]; k++) s[k] = known[i][1][k];
    if (!k && n && n < 9) for (; k < n; k++) { if (!((q[k] >= 'A' && q[k] <= 'Z') || q[k] == '.' || q[k] == '-')) { k = 0; break; } s[k] = q[k]; }   /* a symbol, as they are written */
    if (!k && !mine) return 0;                                   /* "put the chicken in stock" is hers */
    if (!k) { l_put("I don't know that one's symbol. Say it in capitals: add SHOP to my stocks."); return l_say(); }
    s[k] = 0;
    if (!sd_ready()) { l_put("There is no card in, so I can't keep that."); return l_say(); }
    int r = watch_set(s, k, on);
    if (r == 2) l_put("Stocks holds eight. Take one off first.");
    else if (!r) l_put("The card did not take it.");
    else { l_put(s); l_put(r == 3 ? on ? " is in Stocks already." : " was not in Stocks." : on ? " is in Stocks." : " is out of Stocks."); }
    return l_say();
}
