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
/* 30.4.0, the rest of 31: Weather's town, a draft in Mail, a song in Music. */
int mail_draft(const char *to, unsigned tn, const char *sj, unsigned sn, const char *body, unsigned bn);   /* ufile.c: 1 kept, 2 Mail is full, 0 the card refused */
int song_find(const char *words, unsigned n, char *path, char *title);                                     /* ufile.c: the best match in Files and MUSIC/ */
int app_tell(const char *name, const char *words, unsigned n); void ufile_args_next(const char *s, unsigned n);   /* appwin.c, ufile.c */
static int l_town_ok(const char *t, unsigned n) {   /* what may go to the weather service as a town */
    if (n < 2 || n > 40) return 0;
    for (unsigned i = 0; i < n; i++) if (!((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || t[i] == ' ' || t[i] == '-' || t[i] == '\'')) return 0;
    return 1;
}
static int l_town_set(const char *q, unsigned n) {   /* "set my weather to Squamish": asked of the service first, kept once it knows the town */
    static const char *const set[] = {"set my weather to", "set the weather to", "set weather to", "set my weather town to", "set the weather town to", "set my weather for", "set the weather app to", "set my weather app to",
        "change my weather to", "change the weather to", "change my weather town to", "change the weather town to", "change the weather app to", "switch my weather to", "switch the weather to", "make my weather town"};
    static const char *const end[] = {" please", " thanks", " thank you", " for me", " instead", " from now on"};
    static const char *const here[] = {"here", "where i am", "my location", "my own location", "my place", "wherever i am"};
    if (!l_lead(&q, &n, L_OF(set))) return 0;
    while (l_tail(q, &n, L_OF(end))) ;
    for (unsigned i = 0; i < sizeof here / sizeof *here; i++) if (l_starts(q, n, here[i]) == n) {
        if (!sd_ready() || !town_set("", 0)) { l_put("The card did not take it."); return l_say(); }
        wx_town[0] = 0; wx_tomorrow = 0; wx_keep = 2;
        if (feeds_weather_stale()) { wx_want = 1; return 1; }
        return l_weather_say();
    }
    if (!l_town_ok(q, n) || l_starts(q, n, "celsius") || l_starts(q, n, "fahrenheit")) return 0;
    if (!sd_ready()) { l_put("There is no card in, so I can't keep that."); return l_say(); }
    l_weather(0, q, n); wx_keep = 1; return 1;
}
static int l_address(const char *a, unsigned n) {   /* one plain address, as mail.c's addr_ok */
    unsigned at = 0, dot = 0;
    for (unsigned i = 0; i < n; i++) { if (a[i] <= ' ' || a[i] > 126 || a[i] == '<' || a[i] == '>' || a[i] == ',' || a[i] == '|' || a[i] == '"') return 0; if (a[i] == '@') { if (at || !i) return 0; at = i; } if (at && i > at + 1 && a[i] == '.') dot = 1; }
    return at && dot && n < 64 && a[n - 1] != '.';
}
static const char *l_drafted(const char *to, unsigned tn, const char *sj, unsigned sn, const char *b, unsigned bn) {   /* writes it and never sends it */
    char s[48]; unsigned k = 0;
    if (!sd_ready()) return "There is no card in, so I can't keep that.";
    if (!sn) { sj = b; for (sn = 0; sn < bn && sn < 40 && b[sn] != '.' && b[sn] != '!' && b[sn] != '?'; ) sn++; if (sn == 40) while (sn && b[sn] != ' ') sn--; if (!sn) sn = bn < 40 ? bn : 40; }   /* no subject said: its first words */
    for (; k < sn && k < 47; k++) s[k] = sj[k];
    if (k && s[0] >= 'a' && s[0] <= 'z') s[0] -= 32;
    int r = mail_draft(to, tn, s, k, b, bn);
    return r == 1 ? "It's written in Mail, not sent. Open Mail to read it and send it." : r == 2 ? "Mail is full. Delete something first." : "The card did not take it.";
}
static int l_mail(const char *q, unsigned n) {   /* "email sam@example.com saying I'm running late", "write an email to X about Y saying Z" */
    static const char *const what[] = {"write an email to", "write a mail to", "write an e-mail to", "send an email to", "send an e-mail to", "send a mail to", "draft an email to", "draft an e-mail to", "compose an email to", "start an email to"};
    static const char *const verb[] = {"email", "e-mail", "mail", "write to"}, *const about[] = {"about", "with the subject", "subject"}, *const say[] = {"saying that", "saying", "that says", "to say that", "to say", "and say that", "and say", "that"};
    int sure = l_lead(&q, &n, L_OF(what)); unsigned a = 0, sn = 0, sb = 0, i;
    if (!sure && !l_lead(&q, &n, L_OF(verb))) return 0;
    while (a < n && q[a] != ' ') a++;
    unsigned e = a; while (e && (q[e - 1] == ',' || q[e - 1] == ':' || q[e - 1] == '.')) e--;
    if (!l_address(q, e)) {
        if (!sure) return 0;                                     /* "email is slow today" is hers */
        l_put("I need the address. Say it like this: email sam@example.com saying I'm running late."); return l_say();
    }
    const char *p = q + a; unsigned m = n - a; while (m && *p == ' ') { p++; m--; }
    if (l_lead(&p, &m, L_OF(about))) {
        for (i = 1; i < m && !sb; i++) if (p[i - 1] == ' ') for (unsigned k = 0; k + 1 < sizeof say / sizeof *say && !sb; k++) if (l_starts(p + i, m - i, say[k])) { sn = i - 1; sb = i; }   /* not a bare "that": a subject may hold one */
        if (!sb) sn = sb = m;
    }
    const char *b = p + sb; unsigned bn = m - sb; l_lead(&b, &bn, L_OF(say));
    while (sn && (p[sn - 1] == ' ' || p[sn - 1] == ',')) sn--;
    if (!bn && !sn) { l_put("What should it say? Like this: email sam@example.com saying I'm running late."); return l_say(); }
    l_put(l_drafted(q, e, p, sn, b, bn)); return l_say();
}
static int l_music(const char *q, unsigned n) {   /* the player's own buttons, said; with Music closed "pause" and "next" are not about it */
    static const char *const play[] = {"play music", "play some music", "play my music", "play a song", "play something", "put on some music", "put some music on"};
    static const char *const btn[][2] = {{"pause", "pause"}, {"pause the music", "pause"}, {"pause the song", "pause"}, {"pause music", "pause"}, {"stop the music", "pause"}, {"stop the song", "pause"}, {"stop playing", "pause"},
        {"resume", "play"}, {"resume the music", "play"}, {"keep playing", "play"}, {"unpause", "play"}, {"next song", "next"}, {"next track", "next"}, {"play the next song", "next"}, {"skip this song", "next"}, {"skip this", "next"}, {"skip", "next"},
        {"previous song", "prev"}, {"last song", "prev"}, {"go back a song", "prev"}, {"play the previous song", "prev"}, {"play the last song", "prev"}};
    char w[8] = "!";
    for (unsigned i = 0; i < sizeof play / sizeof *play; i++) if (l_starts(q, n, play[i]) == n) {
        if (!app_tell("music", "!play", 5)) { ufile_args_next("!play", 5); int r = app_open_name("music"); ufile_args_next("", 0); if (!r) return 0; }
        sure_is("music"); l_put("OK."); return l_say();
    }
    for (unsigned i = 0; i < sizeof btn / sizeof *btn; i++) if (l_starts(q, n, btn[i][0]) == n) {
        unsigned k = 0; for (; btn[i][1][k]; k++) w[k + 1] = btn[i][1][k];
        if (!app_tell("music", w, k + 1)) { unsigned s = 0; while (btn[i][0][s] && btn[i][0][s] != ' ') s++; if (!btn[i][0][s]) return 0; l_put("Music isn't open."); return l_say(); }
        l_put("OK."); return l_say();
    }
    return 0;
}
static int l_played(const char *t, unsigned n) {   /* plays it, or 0 when no song here is called that */
    char path[80], title[40]; unsigned k = 0;
    if (!sd_ready() || !song_find(t, n, path, title)) return 0;
    while (path[k]) k++;
    if (!app_tell("music", path, k)) { ufile_args_next(path, k); int r = app_open_name("music"); ufile_args_next("", 0); if (!r) return 0; }
    sure_is("music"); l_put("Music has "); l_put(title); l_put(" on."); return 1;
}
static int l_song(const char *q, unsigned n) {   /* after l_open: "play chess" is the game */
    static const char *const verb[] = {"play", "put on", "listen to"}, *const named[] = {"the song", "a song called", "the track", "my song"}, *const some[] = {"some"}, *const in[] = {" in music", " on music", " in the music app"};
    if (!l_lead(&q, &n, L_OF(verb))) return 0;
    int sure = l_lead(&q, &n, L_OF(named)); if (!sure) l_lead(&q, &n, L_OF(some));
    sure |= l_tail(q, &n, L_OF(in));                             /* only a song that was called one is said to be missing: "play some jazz" may mean anything */
    if (l_played(q, n)) return l_say();
    if (!sure) return 0;
    l_put("There is no song called that in Music. It plays the songs in Files and its MUSIC folder."); return l_say();
}
