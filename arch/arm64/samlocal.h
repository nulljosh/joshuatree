/* samlocal.h, 15.12.0: what the Pi knows itself is never sent to the service. Included by ask.c, run from the main loop.
 *
 * Sums, the weather, the time, the date, opening an app, the volume, a timer, a note and a reminder (16.2.0: in plain speech, l_do). A
 * question about the weather or the clock counts only when every word of it is in the list below, so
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
    {"is", 0}, {"right", 0}, {"tell", 0}, {"me", 0}, {"please", 0}, {"can", 0}, {"you", 0}, {"could", 0}, {"hey", 0}, {"sam", 0}, {"samantha", 0}, {"for", 0},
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
/* 16.2.0: what people say, in their own words: "hey sam, could you open my calendar please", "play chess", "turn it up", "take a
   note buy milk", "remind me to call mom". Matched in any case on the words as typed, so a note keeps its capitals. */
static unsigned l_starts(const char *q, unsigned n, const char *w) {   /* w's length when q starts with it as whole words, else 0 */
    unsigned i = 0;
    for (; w[i]; i++) if (i >= n || (q[i] >= 'A' && q[i] <= 'Z' ? q[i] + 32 : q[i]) != w[i]) return 0;
    return i == n || q[i] == ' ' || q[i] == ',' || q[i] == ':' ? i : 0;
}
static int l_lead(const char **q, unsigned *n, const char *const *w, unsigned words) {   /* drop the first of w that q starts with; never the whole of it */
    for (unsigned k = 0; k < words; k++) {
        unsigned i = l_starts(*q, *n, w[k]);
        if (!i) continue;
        while (i < *n && ((*q)[i] == ' ' || (*q)[i] == ',' || (*q)[i] == ':')) i++;
        if (i == *n) continue;
        *q += i; *n -= i; return 1;
    }
    return 0;
}
static int l_tail(const char *q, unsigned *n, const char *const *w, unsigned words) {   /* the same at its end, each with its space in front */
    while (*n && (q[*n - 1] == ' ' || q[*n - 1] == '.' || q[*n - 1] == '!' || q[*n - 1] == '?' || q[*n - 1] == ',')) (*n)--;
    for (unsigned k = 0; k < words; k++) {
        unsigned m = 0; while (w[k][m]) m++;
        if (*n > m && l_starts(q + *n - m, m, w[k])) { *n -= m; return 1; }
    }
    return 0;
}
#define L_OF(a) a, (unsigned)(sizeof a / sizeof *a)
static int l_open(const char *q, unsigned n) {   /* a name the Pi does not have goes to the service */
    static const char *const verb[] = {"open up", "open", "launch", "start", "run", "show me", "show", "bring up", "pull up", "go to", "switch to", "play"};
    static const char *const the[] = {"a game of", "the", "my", "some", "a"}, *const kind[] = {" app", " game", " window"};
    static const char *const also[][2] = {{"web browser", "browser"}, {"email", "mail"}, {"minesweeper", "mines"}, {"pong", "paddle"}, {"breakout", "bricks"},
        {"calc", "calculator"}, {"pictures", "photos"}, {"videos", "movies"}, {"note", "notes"}, {"reminder", "reminders"}};
    char t[24]; unsigned k = 0;
    if (!l_lead(&q, &n, L_OF(verb))) return 0;
    l_lead(&q, &n, L_OF(the)); l_tail(q, &n, L_OF(kind));
    if (!n || n >= sizeof t) return 0;
    for (; k < n; k++) t[k] = q[k];
    t[k] = 0;
    const char *name = t;
    for (unsigned i = 0; i < sizeof also / sizeof *also; i++) if (l_starts(t, n, also[i][0]) == n) name = also[i][1];
    if (!app_open_name(name)) return 0;
    l_put("OK."); return l_say();   /* not "opened": parental controls may have refused it, and say so themselves */
}
int audio_volume(void); void audio_set_volume(int percent); int audio_mute(void);   /* audio.c */
static int l_volume(const char *q, unsigned n) {
    static const char *const up[] = {"volume up", "turn the volume up", "turn volume up", "turn up the volume", "turn it up", "turn the sound up", "louder", "make it louder"};
    static const char *const down[] = {"volume down", "turn the volume down", "turn volume down", "turn down the volume", "turn it down", "turn the sound down", "quieter", "make it quieter"};
    static const char *const off[] = {"mute", "mute it", "mute the sound", "mute the volume", "turn the sound off"}, *const on[] = {"unmute", "unmute it", "unmute the sound", "turn the sound on"};
    static const char *const set[] = {"set the volume to", "set volume to", "turn the volume to", "put the volume at", "volume to", "volume"};
    int hit = 0, v = audio_volume();
    for (unsigned i = 0; i < sizeof up / sizeof *up; i++) {
        if (l_starts(q, n, up[i]) == n) hit = 1, v += 10;
        if (l_starts(q, n, down[i]) == n) hit = 1, v -= 10;
    }
    for (unsigned i = 0; i < sizeof off / sizeof *off; i++) if (l_starts(q, n, off[i]) == n) { if (v) audio_mute(); l_put("Muted."); return l_say(); }
    for (unsigned i = 0; i < sizeof on / sizeof *on; i++) if (l_starts(q, n, on[i]) == n) { if (!v) audio_mute(); hit = 1; v = audio_volume(); }
    if (!hit && l_lead(&q, &n, L_OF(set))) {
        unsigned i = 0; v = 0;
        for (; i < n && i < 3 && q[i] >= '0' && q[i] <= '9'; i++) v = v * 10 + q[i] - '0';
        if (!i || (i < n && !(i + 1 == n && q[i] == '%')) || v > 100) return 0;
        hit = 1;
    }
    if (!hit) return 0;
    audio_set_volume(v);
    l_put("Volume "); l_num(audio_volume()); l_put("."); return l_say();
}
int note_add(const char *t, unsigned n); int remind_add(const char *t, unsigned n);   /* ufile.c */
#define REMIND_LEN 47
static const char *l_kept(int note, const char *t, unsigned n) {   /* keeps it, and what to tell them */
    if (!sd_ready()) return "There is no card in, so I can't keep that.";
    if (note) return note_add(t, n) ? "It's in Notes." : "The card did not take the note.";
    int r = remind_add(t, n);
    return r == 2 ? "Reminders is full. Delete one first." : !r ? "The card did not take the reminder."
         : n > REMIND_LEN ? "It's in Reminders. A line there holds 47 letters, so the end is cut." : "It's in Reminders.";
}
static int l_keep(const char *q, unsigned n) {
    static const char *const note[] = {"take a note", "take note", "make a note", "add a note", "note down", "note", "write down", "jot down"};
    static const char *const of[] = {"that says", "saying", "that", "of", "to"}, *const not_text[] = {"app", "taking", "called", "named"};
    static const char *const remind[] = {"remind me to", "remind me about", "remind me that", "add a reminder to", "add a reminder", "set a reminder to", "set a reminder", "make a reminder to"};
    static const char *const add[] = {"add", "put"}, *const list[] = {" to my reminders", " to reminders", " to my list", " on my list", " in my reminders", " to my to do list"};
    int is_note = 0;
    if (l_lead(&q, &n, L_OF(remind))) ;
    else if (l_lead(&q, &n, L_OF(note))) {
        is_note = 1;
        for (unsigned i = 0; i < sizeof not_text / sizeof *not_text; i++) if (l_starts(q, n, not_text[i])) return 0;   /* "make a note app" is for her */
        l_lead(&q, &n, L_OF(of));
    } else if (!l_lead(&q, &n, L_OF(add)) || !l_tail(q, &n, L_OF(list))) return 0;
    l_put(l_kept(is_note, q, n)); return l_say();
}
/* 16.2.0: "set a timer for 5 minutes", "remind me in an hour to call mom" (desk.c timer_set rings it). */
int timer_set(unsigned secs, const char *label, unsigned n); unsigned timer_left(void); int timer_stop(void);   /* desk.c */
static unsigned l_secs(const char *q, unsigned n) {   /* "5 minutes", "an hour and 30 minutes", "90 second": every word of it, up to a day, or 0 */
    static const struct { const char *w; unsigned v; } num[] = {{"a", 1}, {"an", 1}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7},
        {"eight", 8}, {"nine", 9}, {"ten", 10}, {"fifteen", 15}, {"twenty", 20}, {"thirty", 30}, {"forty", 40}, {"sixty", 60}, {"ninety", 90}},
        unit[] = {{"seconds", 1}, {"second", 1}, {"secs", 1}, {"sec", 1}, {"minutes", 60}, {"minute", 60}, {"mins", 60}, {"min", 60}, {"hours", 3600}, {"hour", 3600}};
    static const char *const and[] = {"and"};
    unsigned total = 0;
    if (l_starts(q, n, "half an hour") == n) return 1800;
    while (n) {
        unsigned v = 0, i = 0, u = 0;
        while (i < n && i < 5 && q[i] >= '0' && q[i] <= '9') v = v * 10 + (unsigned)(q[i++] - '0');
        for (unsigned k = 0; !i && k < sizeof num / sizeof *num; k++) if ((i = l_starts(q, n, num[k].w))) v = num[k].v;
        if (!i) v = 1;                       /* "set an hour timer": its "an" is gone by now */
        while (i < n && (q[i] == ' ' || q[i] == '-')) i++;
        q += i; n -= i; i = 0;
        for (unsigned k = 0; !i && k < sizeof unit / sizeof *unit; k++) if ((i = l_starts(q, n, unit[k].w))) u = unit[k].v;
        if (!i) return 0;
        total += v * u;                      /* at most 99999 hours a turn, and past a day it ends here */
        if (total > 86400) return 0;
        while (i < n && (q[i] == ' ' || q[i] == ',')) i++;
        q += i; n -= i;
        l_lead(&q, &n, L_OF(and));
    }
    return total;
}
static void l_span(unsigned s) {
    static const struct { unsigned v; const char *w; } u[] = {{3600, " hour"}, {60, " minute"}, {1, " second"}};
    for (unsigned k = 0, any = 0; k < 3; k++) {
        unsigned v = s / u[k].v; s %= u[k].v;
        if (!v) continue;
        if (any++) l_put(" ");
        l_num((int)v); l_put(u[k].w); if (v > 1) l_put("s");
    }
}
static int l_ring(unsigned secs, const char *label, unsigned n) {
    if (!timer_set(secs, label, n)) { l_put("Four timers are running already. Say cancel the timer first."); return l_say(); }
    l_put(n ? "I'll tell you in " : "Timer set for "); l_span(secs); l_put("."); return l_say();
}
static int l_later(const char *q, unsigned n) {   /* "remind me in 10 minutes to check the oven", "remind me to check the oven in 10 minutes" */
    static const char *const in[] = {"remind me in", "tell me in"}, *const to[] = {"remind me to", "remind me about", "tell me to"};
    unsigned s;
    while (n && (q[n - 1] == '.' || q[n - 1] == '!' || q[n - 1] == '?' || q[n - 1] == ' ')) n--;
    if (l_lead(&q, &n, L_OF(in))) {
        for (unsigned i = 1; i + 4 < n; i++)
            if (has_word(q + i, n - i, " to ") && (s = l_secs(q, i))) return l_ring(s, q + i + 4, n - i - 4);
    } else if (l_lead(&q, &n, L_OF(to))) {
        for (unsigned i = n; i-- > 1; )
            if (has_word(q + i, n - i, " in ") && (s = l_secs(q + i + 4, n - i - 4))) return l_ring(s, q, i);
    }
    return 0;
}
static int l_timer(const char *q, unsigned n) {
    static const char *const verb[] = {"set", "start", "make", "give me", "put on"}, *const the[] = {"me a", "a", "an", "the", "another", "my"};
    static const char *const word[] = {"timer for", "timer of", "timer", "countdown for", "countdown of", "countdown"}, *const end[] = {" timer", " countdown"};
    static const char *const stop[] = {"cancel", "stop", "clear", "turn off", "end"}, *const it[] = {"timer", "the timer", "my timer", "all timers", "the timers", "my timers"};
    static const char *const left[] = {"how long is left", "how much time is left", "how long left", "how much time left", "how much longer", "time left", "check"}, *const on[] = {"on", "for"};
    const char *p = q; unsigned m = n, s = 0;
    for (unsigned i = 0; i < sizeof left / sizeof *left; i++) if (l_starts(q, n, left[i]) == n && i + 1 < sizeof left / sizeof *left && timer_left()) s = 1;
    if (!s && l_lead(&p, &m, L_OF(left))) { l_lead(&p, &m, L_OF(on)); for (unsigned i = 0; i < 3; i++) s |= l_starts(p, m, it[i]) == m; }
    if (s) { if (timer_left()) { l_span(timer_left()); l_put(" left."); } else l_put("No timer is running."); return l_say(); }
    p = q; m = n;
    if (l_lead(&p, &m, L_OF(stop))) {
        for (unsigned i = 0; i < sizeof it / sizeof *it; i++) if (l_starts(p, m, it[i]) == m) { l_put(timer_stop() ? "Timer off." : "No timer is running."); return l_say(); }
        return 0;
    }
    int asked = l_lead(&q, &n, L_OF(verb));
    l_lead(&q, &n, L_OF(the));
    if (asked && (l_starts(q, n, "timer") == n || l_starts(q, n, "countdown") == n)) { l_put("For how long? Say: set a timer for 5 minutes."); return l_say(); }
    if (!l_lead(&q, &n, L_OF(word)) && !l_tail(q, &n, L_OF(end))) return 0;
    return (s = l_secs(q, n)) ? l_ring(s, "", 0) : 0;
}
static int l_do(const char *q, unsigned n) {
    static const char *const hello[] = {"hey", "hi", "ok", "okay", "sam", "samantha", "please", "can you", "could you", "would you", "will you", "i want you to", "i need you to", "just"};
    static const char *const bye[] = {" please", " for me", " thanks", " thank you", " sam", " samantha"};
    while (n && q[0] == ' ') { q++; n--; }
    while (n && q[n - 1] == ' ') n--;
    while (l_lead(&q, &n, L_OF(hello))) ;
    if (l_later(q, n) || l_keep(q, n)) return 1;              /* before the end is trimmed: "remind me to call Sam" */
    while (l_tail(q, &n, L_OF(bye))) ;
    return n && (l_timer(q, n) || l_volume(q, n) || l_open(q, n));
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
    if (l_do(q, n)) return 1;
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
