/* samlocal.h, 15.12.0: what the Pi knows itself is never sent to the service. Included by ask.c, run from the main loop.
 *
 * Sums, the weather, the time, the date, opening an app, the volume, a timer, a note and a reminder (16.2.0: in plain speech, l_do). A
 * question about the weather or the clock counts only when every word of it is in the list below, so
 * "what time is it in Tokyo" still goes to the service. The weather is the reading the Weather app uses (feeds.c), fetched
 * if it is over ten minutes old; the weather in a town is asked for by its name (26.24.0).
 */
/* Plain arithmetic is answered on the Pi at once and never sent: digits, spaces, . + - * / ^ and parentheses, with an
   optional "what is" in front, quotes around it and a ? or = behind. The evaluator is the Calculator's (calc.c), so there
   is one parser. A sum it cannot do (1/0, an unbalanced bracket) goes to the service like any question. */
static int has_word(const char *q, unsigned n, const char *w) { unsigned i = 0; for (; w[i]; i++) if (i >= n || q[i] != w[i]) return 0; return 1; }
static int is_word(const char *q, unsigned n, const char *w) { unsigned i = 0; while (i < n && w[i] && q[i] == w[i]) i++; return i == n && !w[i]; }   /* the whole word, not its start */
/* 26.24.0: the words of a sum as its signs and digits, "nine plus ten" as "9+10", "twenty five times 4" as "25*4". The length in
   o, or 0 when any word is not one of these (then it is not a sum, or not one the Pi can do). */
static unsigned sum_words(const char *q, unsigned n, char *o, unsigned cap) {
    static const struct { const char *w; unsigned v; } num[] = {{"zero", 0}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8},
        {"nine", 9}, {"ten", 10}, {"eleven", 11}, {"twelve", 12}, {"thirteen", 13}, {"fourteen", 14}, {"fifteen", 15}, {"sixteen", 16}, {"seventeen", 17}, {"eighteen", 18}, {"nineteen", 19},
        {"twenty", 20}, {"thirty", 30}, {"forty", 40}, {"fifty", 50}, {"sixty", 60}, {"seventy", 70}, {"eighty", 80}, {"ninety", 90}, {"hundred", 100}, {"thousand", 1000}, {"million", 1000000}};
    static const struct { const char *w, *s; } sign[] = {{"plus", "+"}, {"add", "+"}, {"minus", "-"}, {"times", "*"}, {"multiplied", "*"}, {"x", "*"}, {"divided", "/"}, {"over", "/"},
        {"squared", "^2"}, {"cubed", "^3"}, {"by", ""}, {"and", ""}, {"equals", ""}};
    unsigned k = 0, total = 0, part = 0, open = 0, last = 0;
    for (unsigned i = 0; i <= n;) {
        unsigned e = i, j, hit = 0; char w[16];
        while (e < n && q[e] != ' ' && !(q[e] == '-' && e > i && q[e - 1] >= 'A')) e++;   /* twenty-five is two words */
        unsigned m = e - i;
        if (m && m < sizeof w) {
            for (j = 0; j < m; j++) w[j] = q[i + j] >= 'A' && q[i + j] <= 'Z' ? (char)(q[i + j] + 32) : q[i + j];
            w[m] = 0;
            for (j = 0; j < sizeof num / sizeof *num && !hit; j++) if (is_word(w, m, num[j].w)) {
                unsigned v = num[j].v; hit = 1;
                if (v >= 1000) { if (!part || total) return 0; total = part * v; part = 0; }
                else if (v == 100) { if (!part || part > 9) return 0; part *= 100; }
                else { if (open && last < 20 ) return 0; if (open && last < 100 && v > 9) return 0; part += v; }   /* "two three" is no number */
                last = v; open = 1;
            }
        } else if (m) return 0;
        if (m && !hit) {
            const char *s = 0;
            for (j = 0; j < sizeof sign / sizeof *sign && !s; j++) if (is_word(w, m, sign[j].w)) s = sign[j].s;
            if (!s) { for (j = 0; j < m; j++) if (w[j] >= 'a' && w[j] <= 'z') return 0; s = w; }   /* digits and signs as typed */
            if (open && *s) { if (k + 12 >= cap || (k && o[k - 1] >= '0' && o[k - 1] <= '9')) return 0; unsigned v = total + part; char d[11]; unsigned dn = 0; do { d[dn++] = (char)('0' + v % 10); v /= 10; } while (v); while (dn) o[k++] = d[--dn]; open = total = part = 0; }
            if (s == w && w[0] >= '0' && w[0] <= '9' && k && o[k - 1] >= '0' && o[k - 1] <= '9') return 0;   /* "10 and 5" is not 105 */
            while (*s && k + 1 < cap) o[k++] = *s++;
        }
        i = e + 1;
    }
    if (open) { if (k + 12 >= cap || (k && o[k - 1] >= '0' && o[k - 1] <= '9')) return 0; unsigned v = total + part; char d[11]; unsigned dn = 0; do { d[dn++] = (char)('0' + v % 10); v /= 10; } while (v); while (dn) o[k++] = d[--dn]; }
    return k;
}
static int local_math(const char *q, unsigned n) {
    static const char *const lead[] = {"what is ", "what's ", "whats ", "how much is ", "calculate ", "calc "};
    char e[ASK_MAX + 1]; unsigned m = 0, digit = 0, op = 0;
    while (n && (q[0] == ' ' || q[0] == '"' || q[0] == '\'')) { q++; n--; }
    while (n && (q[n - 1] == ' ' || q[n - 1] == '"' || q[n - 1] == '\'' || q[n - 1] == '?' || q[n - 1] == '=')) n--;
    for (unsigned k = 0; k < sizeof lead / sizeof *lead; k++) {
        unsigned w = 0; while (lead[k][w]) w++;
        unsigned i = 0; while (i < w && i < n && (q[i] >= 'A' && q[i] <= 'Z' ? q[i] + 32 : q[i]) == lead[k][i]) i++;
        if (i == w) { q += w; n -= w; break; }
    }
    char words[ASK_MAX + 1]; unsigned wn = sum_words(q, n, words, sizeof words);   /* 26.24.0: "nine plus ten" */
    if (wn) { q = words; n = wn; }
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
    for (m = 0; out[m]; m++) ;
    talk_hear(out, m); kputs("sam: "); kputs(out); kputs("\n");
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
/* 30.7.0: how to tell that what was just asked happened, when it is not a file: the sound, a timer, an app (samplan.h asks). */
int audio_volume(void); unsigned timer_left(void); int app_is_up(const char *name);
static int (*l_sure)(void); static int sure_v; static char sure_app[24];
static int sure_vol(void) { return audio_volume() == sure_v; }
static int sure_timer(void) { return timer_left() > 0; }
static int sure_up(void) { return app_is_up(sure_app); }
static void sure_is(const char *app) { unsigned i = 0; for (; app[i] && i < sizeof sure_app - 1; i++) sure_app[i] = app[i]; sure_app[i] = 0; l_sure = sure_up; }
static char l_out[520]; static unsigned l_n;
static unsigned l_len(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void l_put(const char *s) { while (*s && *s != '\n' && l_n < sizeof l_out - 1) l_out[l_n++] = *s++; l_out[l_n] = 0; }
static void l_num(int v) { char t[12]; unsigned k = sizeof t - 1; unsigned u = v < 0 ? (unsigned)-v : (unsigned)v; t[k] = 0; do t[--k] = (char)('0' + u % 10); while (u /= 10); if (v < 0) t[--k] = '-'; l_put(t + k); }
static int l_say(void) { said = l_out; said_n = l_n; say_wrapped("sam: ", l_out, l_n); return 1; }
static int l_int(const char **p) { int neg = 0, v = 0; while (**p == ' ') (*p)++; if (**p == '-') { neg = 1; (*p)++; } while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return neg ? -v : v; }
static const char *l_sky(int c) {   /* Open-Meteo's WMO codes */
    return c == 0 ? "clear" : c <= 2 ? "partly cloudy" : c == 3 ? "cloudy" : c <= 48 ? "foggy" : c <= 57 ? "drizzle" : c <= 67 ? "rain" : c <= 77 ? "snow" : c <= 82 ? "showers" : c <= 86 ? "snow showers" : "thunderstorms";
}
/* 26.24.0: the reading is fetched beside the desktop (ask.c, sam_net): l_weather says what is wanted, wx_fetch gets it there,
   l_weather_say answers. A town comes from the same place, asked by name. */
int feeds_weather_of(const char *town, char *out, unsigned cap); int feeds_weather_stale(void); int feeds_weather_put(const char *txt);   /* feeds.c */
int town_set(const char *t, unsigned n); void app_reload(const char *name);   /* ufile.c, appwin.c */
static int wx_want, wx_tomorrow, wx_keep;   /* wx_keep, 30.4.0: this town is to be Weather's own, once the service knows it */
static char wx_town[41], wx_text[1024];
static void wx_fetch(void) { wx_text[0] = 0; if (wx_town[0]) wx_text[feeds_weather_of(wx_town, wx_text, sizeof wx_text - 1)] = 0; else feeds_weather(); }
static int l_weather_say(void);
static int l_weather(int tomorrow, const char *town, unsigned tn) {
    unsigned k = 0; for (; k < tn && k < sizeof wx_town - 1; k++) wx_town[k] = town[k];
    wx_town[k] = 0; wx_tomorrow = tomorrow; wx_keep = 0;
    if (k || feeds_weather_stale()) { wx_want = 1; return 1; }
    return l_weather_say();
}
static void l_weather_text(void) {   /* into l_out: what to tell them */
    static char f[1024];
    int tomorrow = wx_tomorrow, n;
    if (wx_town[0]) { for (n = 0; wx_text[n]; n++) f[n] = wx_text[n]; } else n = feeds_read("WEATHER.TXT", f, sizeof f - 1);
    int have = 0, temp = 0, code = 0, days = 0, dc[2] = {0, 0}, hi[2] = {0, 0}, lo[2] = {0, 0};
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
    if (wx_keep == 2) { wx_keep = 0; app_reload("weather"); l_put("Weather shows wherever you are again"); if (!have) { l_put("."); return; } l_put(": "); }
    if (wx_keep) {
        wx_keep = 0;
        if (!have) { l_put("I can't find the weather for "); l_put(wx_town); l_put(", so nothing is changed."); return; }
        unsigned k = 0; while (wx_town[k]) k++;
        if (!town_set(wx_town, k)) { l_put("The card did not take it."); return; }
        feeds_weather_put(wx_text); app_reload("weather");
        l_put("Weather shows "); l_put(city); l_put(" now: ");
    }
    if (!have || (tomorrow && days < 2)) { l_put("I can't get the weather "); if (wx_town[0]) { l_put("for "); l_put(wx_town); l_put(" "); } l_put("right now."); return; }
    if (tomorrow) l_put("Tomorrow: "); else { l_num(temp); l_put(" degrees and "); }
    l_put(l_sky(tomorrow ? dc[1] : code)); l_put(" in "); l_put(city);
    if (days > tomorrow) { l_put(". High "); l_num(hi[tomorrow]); l_put(", low "); l_num(lo[tomorrow]); }
    l_put(".");
}
static int l_weather_say(void) { l_weather_text(); return l_say(); }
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
    sure_is(name); l_put("OK."); return l_say();   /* not "opened": parental controls may have refused it, and say so themselves */
}
int audio_volume(void); void audio_set_volume(int percent); int audio_mute(void);   /* audio.c */
void settings_save(void);                                        /* settings.c: 30.8.0, a spoken volume lasts past a restart */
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
    for (unsigned i = 0; i < sizeof off / sizeof *off; i++) if (l_starts(q, n, off[i]) == n) { if (v) audio_mute(); settings_save(); sure_v = 0; l_sure = sure_vol; l_put("Muted."); return l_say(); }
    for (unsigned i = 0; i < sizeof on / sizeof *on; i++) if (l_starts(q, n, on[i]) == n) { if (!v) audio_mute(); hit = 1; v = audio_volume(); }
    if (!hit && l_lead(&q, &n, L_OF(set))) {
        unsigned i = 0; v = 0;
        for (; i < n && i < 3 && q[i] >= '0' && q[i] <= '9'; i++) v = v * 10 + q[i] - '0';
        if (!i || (i < n && !(i + 1 == n && q[i] == '%')) || v > 100) return 0;
        hit = 1;
    }
    if (!hit) return 0;
    audio_set_volume(v); settings_save(); sure_v = v < 0 ? 0 : v > 100 ? 100 : v; l_sure = sure_vol;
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
    l_sure = sure_timer; l_put(n ? "I'll tell you in " : "Timer set for "); l_span(secs); l_put("."); return l_say();
}
static int l_later(const char *q, unsigned n) {   /* "remind me in 10 minutes to check the oven", "remind me to check the oven in 10 minutes" */
    static const char *const in[] = {"remind me in", "tell me in", "wake me up in", "wake me in"}, *const to[] = {"remind me to", "remind me about", "tell me to"};
    unsigned s;
    while (n && (q[n - 1] == '.' || q[n - 1] == '!' || q[n - 1] == '?' || q[n - 1] == ' ')) n--;
    if (l_lead(&q, &n, L_OF(in))) {
        static const char *const end[] = {" please", " thanks"}; unsigned m = n;
        l_tail(q, &m, L_OF(end)); if ((s = l_secs(q, m))) return l_ring(s, "", 0);   /* 30.3.0: "wake me in ten minutes" */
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
#include "samapps.h"   /* 30.2.0: Calendar and Stocks; 30.4.0: Weather, Mail and Music */
#include "samknow.h"     /* 30.5.0: what she was asked to remember */
#include "samset.h"      /* 30.8.0: the settings, by talking */
const char *see_type(const char *s, unsigned n);   /* samsee.h */
static int l_type(const char *q, unsigned n) {   /* 30.11.0, for 40: "type buy milk", "dictate Dear Ann, I am running late" */
    static const char *const typ[] = {"type out", "type in", "type", "dictate"};
    if (!l_lead(&q, &n, L_OF(typ)) || l_starts(q, n, "of")) return 0;   /* "type of cloud" is a question */
    while (n && (q[0] == '"' || q[0] == '\'')) { q++; n--; }
    while (n && (q[n - 1] == '"' || q[n - 1] == '\'')) n--;
    if (!n) return 0;
    const char *w = see_type(q, n); l_n = 0;
    if (!w) { l_put("There is no app open to type into."); return l_say(); }
    l_put("Typing it into "); l_put(w); l_put("."); return l_say();
}
/* 30.12.0, for 40: "close this", "scroll down": the app in front, as its red dot and the wheel move it. Whole phrases only, so
   "close the door behind you" and "scroll down to the part about bees" stay hers. */
const char *see_close(void); const char *see_scroll(int down); const char *see_back(int *can);   /* samsee.h */
static int l_whole(const char *q, unsigned n, const char *const *w, unsigned words) { for (unsigned k = 0; k < words; k++) if (l_starts(q, n, w[k]) == n) return 1; return 0; }
static int l_front(const char *q, unsigned n) {
    static const char *const shut[] = {"close this", "close it", "close that", "close the app", "close this app", "close the window", "close this window", "quit this", "quit the app"};
    static const char *const down[] = {"scroll down", "scroll down a bit", "page down"};
    static const char *const up[] = {"scroll up", "scroll up a bit", "scroll back up", "page up"};
    static const char *const back[] = {"go back", "go back one", "go back a step", "go back a page", "take me back"};
    while (n && (q[n - 1] == '.' || q[n - 1] == '!')) n--;
    if (l_whole(q, n, L_OF(back))) {   /* 30.15.0 */
        int can; const char *t = see_back(&can); l_n = 0;
        if (!t) { l_put("There is no app open."); return l_say(); }
        if (can) l_put("Going back in "); l_put(t); l_put(can ? "." : " has nowhere to go back to."); return l_say();
    }
    int k = l_whole(q, n, L_OF(shut)) ? 1 : l_whole(q, n, L_OF(down)) ? 2 : l_whole(q, n, L_OF(up)) ? 3 : 0;
    if (!k) return 0;
    const char *t = k == 1 ? see_close() : see_scroll(k == 2); l_n = 0;
    if (!t) { l_put("There is no app open."); return l_say(); }
    l_put(k == 1 ? "Closing " : "Scrolling "); l_put(t); l_put(k == 1 ? "." : k == 2 ? " down." : " up."); return l_say();
}
static int l_do(const char *q, unsigned n) {
    static const char *const hello[] = {"hey", "hi", "ok", "okay", "sam", "samantha", "please", "can you", "could you", "would you", "will you", "i want you to", "i need you to", "just"};
    static const char *const bye[] = {" please", " for me", " thanks", " thank you", " sam", " samantha"};
    while (n && q[0] == ' ') { q++; n--; }
    while (n && q[n - 1] == ' ') n--;
    while (l_lead(&q, &n, L_OF(hello))) ;
    if (l_type(q, n)) return 1;                /* before anything else reads the words: they are to be typed as they are */
    if (l_known(q, n) || l_later(q, n) || l_calendar(q, n) || l_stocks(q, n) || l_town_set(q, n) || l_mail(q, n) || l_keep(q, n)) return 1;              /* before the end is trimmed: "remind me to call Sam" */
    while (l_tail(q, &n, L_OF(bye))) ;
    return n && (l_front(q, n) || l_timer(q, n) || l_volume(q, n) || l_set(q, n) || l_music(q, n) || l_open(q, n) || l_song(q, n));
}
/* "weather in langley", "the forecast for salt spring island tomorrow": where the town's name is in s, its length, or 0. Every
   word before it must be one of l_words, so "what is the best weather for skiing in banff" is still hers. */
static unsigned l_town(const char *s, unsigned k, unsigned *at, unsigned *got) {
    static const char *const end[] = {" tomorrow", " today", " right now", " now", " please", " like"};
    unsigned i = 0, n = k;
    while (l_tail(s, &n, L_OF(end))) ;
    *got = 0;
    while (i < n) {
        unsigned e = i, w = 0; while (e < n && s[e] != ' ') e++;
        if (e < n && (*got & L_WEATHER) && (is_word(s + i, e - i, "in") || is_word(s + i, e - i, "for") || is_word(s + i, e - i, "at"))) {
            unsigned t = e + 1;
            if (n - t < 2 || n - t > 40) return 0;
            for (unsigned c = t; c < n; c++) if (!((s[c] >= 'a' && s[c] <= 'z') || s[c] == ' ' || s[c] == '-')) return 0;
            for (unsigned c = n; c + 9 <= k; c++) if (has_word(s + c, k - c, " tomorrow")) *got |= L_TOMORROW;
            /* a word no town's name has: "vancouver this weekend", "paris on friday", "langley in celsius" are hers */
            static const char *const no[] = {"the", "my", "me", "this", "next", "today", "tomorrow", "here", "a", "tonight", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday", "skiing",
                "on", "in", "at", "for", "and", "or", "if", "during", "after", "before", "until", "around", "later", "week", "weekend", "month", "hour", "hours", "days", "morning", "afternoon", "evening", "night", "celsius", "fahrenheit", "degrees"};
            for (unsigned c = t; c < n; ) {
                unsigned x = c; while (x < n && s[x] != ' ') x++;
                for (unsigned k2 = 0; k2 < sizeof no / sizeof *no; k2++) if (is_word(s + c, x - c, no[k2])) return 0;
                c = x + 1;
            }
            *at = t; return n - t;
        }
        for (; w < sizeof l_words / sizeof *l_words; w++) if (is_word(s + i, e - i, l_words[w].w)) break;
        if (w == sizeof l_words / sizeof *l_words) return 0;
        *got |= l_words[w].f; i = e + 1;
    }
    return 0;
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
    { unsigned at, f, tn = l_town(s, k, &at, &f); if (tn) return l_weather((f & L_TOMORROW) != 0, s + at, tn); }
    for (unsigned i = 0; i < k; ) {
        unsigned e = i, w = 0; while (e < k && s[e] != ' ') e++;
        for (; w < sizeof l_words / sizeof *l_words; w++) if (is_word(s + i, e - i, l_words[w].w)) break;
        if (w == sizeof l_words / sizeof *l_words) return 0;
        got |= l_words[w].f; i = e + 1;
    }
    if ((got & L_ASKS) && !(got & L_HERE)) return 0;   /* "what is time" is a question for her */
    unsigned what = got & (L_WEATHER | L_TIME | L_DATE);
    if (what == L_WEATHER) return l_weather((got & L_TOMORROW) != 0, "", 0);
    if (got & L_TOMORROW) return 0;
    return what == L_TIME ? l_clock(0) : what == L_DATE ? l_clock(1) : 0;
}
