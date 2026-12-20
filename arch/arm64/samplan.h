/* samplan.h, for 34: several things asked in one breath, done one at a time and each one checked. Included by ask.c.
 *
 * "Set my weather to Squamish, remind me to pack the skis and play Blue Harbour" is cut into steps the Pi can do (p_cut), or she sends
 * [[plan STEP | STEP]] for a task that has to be thought out. The steps are listed, then run as if each had been typed. A step is done
 * when what it should have left behind is there: read back off the card (ufile.c proof_holds), or the sound, the timer or the app
 * itself. What she said about it counts for nothing. One that fails is tried once more, then said to have failed; the rest still run.
 * The menu bar says which step it is at, whatever window is over the Terminal. Esc, or stop, ends it before the next one.
 * A plan of hers runs only what the Pi does by itself, never a question back to her, and no step may mail, remember or forget what the
 * person did not say themselves: a page she has read cannot order things through it. */
#define PLAN_N 8
#define PLAN_LEN 100
static char p_text[PLAN_N][PLAN_LEN + 1]; static unsigned p_n, p_at, p_done, p_tries; static int p_on, p_hers; static unsigned long p_next; static char p_bad[PLAN_N];
static int p_doing, p_again;                                     /* a step is under way; it is only to be looked at again, not run again */
void proof_clear(void); int proof_holds(void);                   /* ufile.c: 1 it is on the card, 0 it is not, -1 the step left nothing there */
int app_named(const char *name); int app_is_up(const char *name);   /* appwin.c */
unsigned long cnt_now(void); unsigned long cnt_hz(void);
static const char *const p_free[] = {"remind me", "take a note", "make a note", "add a note", "note", "write down", "jot down", "email", "send an email", "write an email", "remember", "don't forget"};   /* the rest of these is the person's own words, and may hold an "and" */
static int p_has(const char *s, unsigned n, const char *w) { for (unsigned i = 0; i < n; i++) if ((!i || s[i - 1] == ' ') && l_starts(s + i, n - i, w)) return 1; return 0; }
/* Can the Pi do this one? 2 for sure, 1 when it reads like it ("play Something" with no such song), 0 when it is only words. */
static int p_able(const char *s, unsigned n) {
    static const char *const sure[] = {"remind me to", "remind me about", "set my weather to", "set the weather to", "change my weather to", "change the weather to", "set a timer", "start a timer", "take a note", "make a note", "add a note", "write down", "remember that",
        "set the volume", "turn the volume", "turn up the volume", "turn down the volume", "turn the sound", "turn it up", "turn it down", "mute", "unmute", "play music", "play some music", "put on some music", "pause the music", "cancel the timer", "stop the timer"};
    static const char *const go[] = {"open up", "open", "launch", "start", "show me"}, *const the[] = {"the", "my"}, *const kind[] = {" app", " game"}, *const play[] = {"play", "put on", "listen to"};
    static const char *const keep[] = {"add", "put", "schedule", "watch"}, *const in[] = {"my calendar", "the calendar", "my stocks", "my reminders", "my list", "my watchlist", "my to do list"}, *const mail[] = {"email", "send an email to", "write an email to", "draft an email to"};
    const char *p = s; unsigned m = n; char t[24]; unsigned k = 0; int sk, sv;
    for (unsigned i = 1; i <= n; i++) if ((i == n || s[i] == ',' || l_starts(s + i, n - i, " and")) && t_parse(s, i, &sk, &sv) == 1) return 2;   /* 30.8.0: "make the dock bigger", with or without what follows */
    for (unsigned i = 0; i < sizeof sure / sizeof *sure; i++) if (l_starts(s, n, sure[i])) return 2;
    if (l_lead(&p, &m, L_OF(mail))) return p_has(p, m, "saying") || p_has(p, m, "about") ? 2 : 0;
    if (l_lead(&p, &m, L_OF(keep))) { for (unsigned i = 0; i < sizeof in / sizeof *in; i++) if (p_has(p, m, in[i])) return 2; return 0; }
    if (l_lead(&p, &m, L_OF(go))) {
        l_lead(&p, &m, L_OF(the)); l_tail(p, &m, L_OF(kind));
        if (!m || m >= sizeof t) return 0;
        for (; k < m; k++) t[k] = p[k];
        t[k] = 0; return app_named(t) ? 2 : 0;
    }
    if (l_lead(&p, &m, L_OF(play))) { char path[80], title[40]; if (m < sizeof t) { for (; k < m; k++) t[k] = p[k]; t[k] = 0; if (app_named(t)) return 2; } return sd_ready() && song_find(p, m, path, title) ? 2 : m < 40; }
    return 0;
}
static int p_add(const char *s, unsigned n) {
    static const char *const soft[] = {"and then", "then", "and", "also", "please", "first", "finally", "after that"};
    while (n && (*s == ' ' || *s == ',')) { s++; n--; }
    while (l_lead(&s, &n, L_OF(soft))) ;
    while (n && (s[n - 1] == ' ' || s[n - 1] == ',' || s[n - 1] == '.' || s[n - 1] == ';')) n--;
    if (!n) return 1;
    if (n > PLAN_LEN || p_n == PLAN_N) return 0;
    for (unsigned i = 0; i < n; i++) p_text[p_n][i] = s[i];
    p_text[p_n++][n] = 0; return 1;
}
static int p_cut(const char *q, unsigned n) {                    /* the steps in q, when there are two or more and the first is one */
    static const char *const hello[] = {"hey", "hi", "ok", "okay", "sam", "samantha", "please", "can you", "could you", "would you", "first"};
    static const struct { const char *w; int hard; } by[] = {{", and then ", 1}, {" and then ", 1}, {", then ", 1}, {" then ", 1}, {", and ", 1}, {"; ", 1}, {". ", 1}, {", ", 1}, {" and ", 0}};
    unsigned from = 0; p_n = 0;
    while (n && (q[n - 1] == ' ' || q[n - 1] == '.' || q[n - 1] == '!')) n--;
    while (l_lead(&q, &n, L_OF(hello))) ;
    for (unsigned i = 1; i < n; i++) {
        unsigned l = 0, k = 0;
        for (; k < sizeof by / sizeof *by && !l; k++) { unsigned j = 0; while (by[k].w[j] && i + j < n && (q[i + j] | (q[i + j] >= 'A' && q[i + j] <= 'Z' ? 32 : 0)) == by[k].w[j]) j++; if (!by[k].w[j]) l = j; }
        if (!l) continue;
        int able = p_able(q + i + l, n - i - l), own = 0;
        for (unsigned f = 0; f < sizeof p_free / sizeof *p_free; f++) own |= l_starts(q + from, i - from, p_free[f]) > 0;
        if (!p_able(q + from, i - from)) continue;                /* what is before it has to be a step as well */
        if (!able || (!by[k - 1].hard && ((own && p_n < 2) || able < 2))) {   /* "remind me to wash and open the tent" is one reminder, "wash and remind me to" is two, and the last "and" of a list is the list's */
            static const char *const loud[] = {"remind me to", "set my weather to", "set the weather to", "set a timer", "take a note", "make a note"}; int cut = 0;
            for (unsigned f = 0; able == 2 && f < sizeof loud / sizeof *loud; f++) cut |= l_starts(q + i + l, n - i - l, loud[f]) > 0;
            if (!cut) continue;
        }
        if (!p_add(q + from, i - from)) return p_n = 0;
        from = i + l; i = from;
    }
    if (!p_n || !p_add(q + from, n - from)) return p_n = 0;
    return p_n > 1 && p_able(p_text[0], l_len(p_text[0])) == 2;
}
static void p_bar(const char *a, const char *b) {
    char t[48]; unsigned o = 0; char d[8];
    d[put_dec(d, p_at + 1)] = 0; for (const char *p = d; *p; p++) t[o++] = *p;
    for (const char *p = " of "; *p; p++) t[o++] = *p;
    d[put_dec(d, p_n)] = 0; for (const char *p = d; *p; p++) t[o++] = *p;
    for (; *a && o < 47; a++) t[o++] = *a;
    for (; *b && o < 47; b++) t[o++] = *b;
    t[o] = 0; menubar_notify(t);
}
static void p_line(unsigned i, const char *mark) { char d[8]; d[put_dec(d, i + 1)] = 0; kputs("plan: "); kputs(d); kputs(mark); say_wrapped("", p_text[i], l_len(p_text[i])); }
static void p_begin(int hers) {                                  /* the list, before anything is done */
    p_on = 1; p_hers = hers; p_at = p_done = p_tries = 0;
    for (unsigned i = 0; i < p_n; i++) p_bad[i] = 0;
    l_n = 0; l_put("That is "); l_num((int)p_n); l_put(" steps. Esc stops me."); l_say();
    for (unsigned i = 0; i < p_n; i++) p_line(i, ". ");
    p_next = cnt_now() + cnt_hz();                               /* a second to read it, and to stop it */
}
static int p_end(const char *why) {                              /* what got done, by what was found and not by what was said */
    l_n = 0; p_on = 0;
    if (why) { l_put(why); l_put(" "); }
    if (p_done == p_n) { l_put("All "); l_num((int)p_n); l_put(" are done, and I checked each one."); }
    else {
        l_num((int)p_done); l_put(" of "); l_num((int)p_n); l_put(" done. Not done: "); int first = 1;
        for (unsigned i = 0; i < p_n; i++) if (p_bad[i] != 1) { if (l_n + PLAN_LEN + 4 > sizeof l_out) break; if (!first) l_put("; "); l_put(p_text[i]); first = 0; }
        l_put(".");
    }
    menubar_notify(p_done == p_n ? "All done, and checked" : "Not all of it was done");
    l_say(); return 0;
}
static void p_judge(void) {                                     /* after a step: is it there? */
    int held = proof_holds(), ok = held > 0 || (held < 0 && l_sure && l_sure());
    p_doing = 0;
    if (!ok && !p_tries && !stop_flag && (held == 0 || l_sure)) { p_tries = 1; p_again = held != 0; p_next = cnt_now() + cnt_hz(); kputs("plan: not there yet, looking again\n"); return; }
    p_bad[p_at] = ok ? 1 : 2; p_done += (unsigned)ok; p_line(p_at, ok ? " done, checked: " : " did not work: "); p_bar(ok ? " done: " : " failed: ", p_text[p_at]);
    p_tries = p_again = 0; p_at++; p_next = cnt_now() + cnt_hz() * 7 / 10;
}
static int p_mine(const char *s, unsigned n) {                  /* a step of hers that mails, remembers or forgets holds only words the person used */
    static const char *const own[] = {"email", "send", "write an email", "draft", "remember", "forget", "keep in mind"}; char w[24]; int must = 0;
    for (unsigned i = 0; i < sizeof own / sizeof *own; i++) must |= l_starts(s, n, own[i]) > 0;
    for (unsigned i = 0; must && k_word(s, n, &i, w); ) if (!k_in(w, K_SMALL " saying email send write draft ") && !k_has(sam_q, sam_qn, w)) return 0;
    return 1;
}
void plan_act(const char *q, unsigned n) {                       /* [[plan STEP | STEP]] */
    if (p_on || turn_step != 1) { act_said("plan", "refused, only as the first answer to a question"); return; }
    p_n = 0;
    for (unsigned i = 0, e; i < n; i = e + 1) {
        for (e = i; e < n && q[e] != '|'; ) e++;
        unsigned a = i, b = e; while (a < b && q[a] == ' ') a++; while (b > a && q[b - 1] == ' ') b--;
        if (a == b) continue;
        if (!p_able(q + a, b - a) || !p_mine(q + a, b - a)) { p_n = 0; act_said("plan", "refused, a step is not something the Pi does by itself, or not what the person said"); return; }
        if (!p_add(q + a, b - a)) { p_n = 0; act_said("plan", "refused, too long: eight steps of a hundred letters"); return; }
    }
    if (p_n < 2) { p_n = 0; act_said("plan", "refused, a plan has two steps or more"); return; }
    p_begin(1);
}
