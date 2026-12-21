/* samknow.h, 30.5.0, the first of 32: "remember that my sister is called Ana", and what she does with it. Included by samlocal.h.
 *
 * What is kept is the person's own sentence (sammem.h), so it is said back with my as your. A question about it ("what is my
 * sister's name") is answered here, with or without a network; every other question to the service carries the list (ask.c). "Forget
 * that" drops the one just told or just used, by name, so a wrong one shows. No passwords: the list leaves the Pi with a question. */
int mem_load(void); const char *mem_fact(int k, unsigned *n); int mem_keep(const char *t, unsigned n); int mem_forget(int gone);   /* ufile.c */
#define MEM_LEN 100
static char k_last[MEM_LEN + 1];                                 /* "that": the fact told or used last, until a question about something else */
static unsigned k_word(const char *s, unsigned n, unsigned *i, char *o) {   /* the next word, small, "sister's" as sister; its length, 0 at the end */
    unsigned k = 0;
    while (*i < n && !((s[*i] | 32) >= 'a' && (s[*i] | 32) <= 'z') && !(s[*i] >= '0' && s[*i] <= '9')) (*i)++;
    for (; *i < n; (*i)++) {
        char c = s[*i]; if (c >= 'A' && c <= 'Z') c += 32;
        if (c == '\'') { if (*i + 1 < n && (s[*i + 1] | 32) == 's' && (*i + 2 >= n || (s[*i + 2] | 32) < 'a')) { *i += 2; break; } continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) break;
        if (k < 23) o[k++] = c;
    }
    o[k] = 0; return k;
}
static int k_in(const char *w, const char *list) {   /* w in " a b c " */
    for (; *list; list++) if (*list == ' ') { unsigned k = 0; while (w[k] && list[k + 1] == w[k]) k++; if (!w[k] && list[k + 1] == ' ') return 1; }
    return 0;
}
static int k_like(const char *a, const char *b) {   /* the same word, give or take an ending: likes and like, colours and colour */
    unsigned i = 0; while (a[i] && a[i] == b[i]) i++;
    if (!a[i] && !b[i]) return 1;
    return i >= 3 && ((!a[i] && k_in(b + i, " s es d ed ")) || (!b[i] && k_in(a + i, " s es d ed ")));
}
static int k_has(const char *t, unsigned n, const char *w) { char o[24]; for (unsigned i = 0; k_word(t, n, &i, o); ) if (k_like(o, w)) return 1; return 0; }
#define K_SMALL " a an the is are was were be am i im ive my me mine our we us you your do does did have has had to of in on at for and or that this it its what whats who whos when whens where wheres which how old many much s about can tell remember know say said told called ask asked again " \
                "would should could will not no so if then please sam samantha "
/* The fact that has every telling word of q, the newest first: its number or -1. "name" is a telling word only when it is the only one. */
static int k_find(const char *q, unsigned n, int k) {
    for (int f = k - 1; f >= 0; f--) {
        unsigned l, words = 0, miss = 0, names = 0, i = 0; const char *t = mem_fact(f, &l); char w[24];
        while (k_word(q, n, &i, w)) {
            if (k_in(w, K_SMALL)) continue;
            if (k_in(w, " name names ")) { names++; continue; }
            words++; miss += !k_has(t, l, w);
        }
        if (words ? !miss : names && l_starts(t, l, "my name") > 0) return f;
    }
    return -1;
}
static void k_yours(const char *t, unsigned n) {   /* the fact, said back to them: my is your, I am is you are */
    static const char *const flip[][2] = {{"my", "your"}, {"mine", "yours"}, {"i", "you"}, {"i'm", "you're"}, {"im", "you're"}, {"i've", "you've"}, {"i'll", "you'll"}, {"i'd", "you'd"}, {"me", "you"}, {"am", "are"}, {"myself", "yourself"}, {"our", "your"}, {"we", "you"}, {"us", "you"}};
    int was_i = 0;
    for (unsigned i = 0; i < n; ) {
        char c[2] = {t[i], 0}; unsigned e = i, hit = 0;
        while (e < n && (((t[e] | 32) >= 'a' && (t[e] | 32) <= 'z') || t[e] == '\'')) e++;
        if (e == i) { l_put(c); i++; continue; }
        for (unsigned k = 0; k < sizeof flip / sizeof *flip && !hit; k++) if (l_starts(t + i, e - i, flip[k][0]) == e - i) { l_put(flip[k][1]); hit = 1; }
        if (!hit && was_i && l_starts(t + i, e - i, "was") == e - i) { l_put("were"); hit = 1; }
        was_i = l_starts(t + i, e - i, "i") == e - i;
        if (!hit) for (; i < e; i++) { c[0] = t[i]; l_put(c); }
        i = e;
    }
}
static void k_that(const char *t, unsigned n) { unsigned i = 0; for (; i < n && i < MEM_LEN; i++) k_last[i] = t[i]; k_last[i] = 0; }
static int k_secret(const char *t, unsigned n) {
    static const char *const s[] = {"password", "passcode", "passwords", "pin", "passphrase", "cvv"}; char w[24];
    for (unsigned i = 0; k_word(t, n, &i, w); ) for (unsigned k = 0; k < sizeof s / sizeof *s; k++) if (k_like(w, s[k])) return 1;
    unsigned run = 0; for (unsigned i = 0; i < n; i++) { if (t[i] >= '0' && t[i] <= '9') run++; else if (t[i] != ' ' && t[i] != '-') run = 0; if (run >= 13) return 1; }   /* a card's number */
    return 0;
}
static const char *k_keep(const char *t, unsigned n) {
    while (n && (t[n - 1] == '.' || t[n - 1] == ' ' || t[n - 1] == '!')) n--;
    if (!sd_ready()) return "There is no card in, so I can't keep that.";
    if (k_secret(t, n)) return "I don't keep passwords or card numbers. What I remember goes along with your questions.";
    if (n > MEM_LEN) return "That is too long for me to keep. Say it in under a hundred letters.";
    int r = mem_keep(t, n);
    if (r == 1 || r == 3) k_that(t, n);
    return r == 1 ? "I'll remember that." : r == 3 ? "I remember that already." : r == 2 ? "I can keep twenty things. Tell me to forget one first, or pick one in Settings, Samantha." : "The card did not take it.";
}
static int k_forget(int f) {   /* drops it and says which it was */
    unsigned n; const char *t = mem_fact(f, &n); char was[MEM_LEN + 1]; unsigned i = 0;
    for (; i < n; i++) was[i] = t[i];
    was[i] = 0;
    if (!mem_forget(f)) l_put("The card did not take it."); else { l_put("Forgotten: "); k_yours(was, n); l_put("."); }
    k_last[0] = 0; return 1;
}
static int k_forget_all(void) { int k = mem_load(); l_put(!k ? "I remember nothing about you." : mem_forget(-1) ? "Forgotten, all of it." : "The card did not take it."); k_last[0] = 0; return 1; }
static int l_known(const char *q, unsigned n) {
    static const char *const keep[] = {"remember that", "remember this", "keep in mind that", "keep in mind", "don't forget that", "dont forget that", "remember"}, *const task[] = {"remember to", "don't forget to", "dont forget to", "don't let me forget to", "dont let me forget to"};
    static const char *const mine[] = {"my", "i", "i'm", "im", "i've", "our", "we", "mine"}, *const named[] = {"my name is", "call me"};
    static const char *const all[] = {"forget everything", "forget everything about me", "forget everything you know about me", "forget everything i told you", "forget all of it", "forget all of that", "forget about me"};
    static const char *const that[] = {"forget that", "forget what i just told you", "forget what i told you", "forget the last thing i told you", "forget that please"};
    static const char *const drop[] = {"forget that", "forget about", "forget what i said about", "forget what i told you about", "forget"};
    static const char *const list[] = {"what do you remember", "what do you remember about me", "what do you know about me", "what have i told you", "what did i ask you to remember", "what did i tell you to remember", "what have i asked you to remember", "tell me what you remember", "list what you remember"};
    static const char *const ask[] = {"what", "what's", "whats", "who", "who's", "whos", "when", "when's", "where", "where's", "which", "how", "do you remember", "do you know", "remind me what", "remind me who", "remind me where", "remind me when", "tell me"};
    const char *p = q; unsigned m = n; int k, f;
    while (n && (q[n - 1] == '?' || q[n - 1] == '.' || q[n - 1] == '!' || q[n - 1] == ' ')) n--;
    m = n;
    if (l_lead(&p, &m, L_OF(task))) { l_put(l_kept(0, p, m)); return l_say(); }
    if (l_starts(q, n, "my name is") && n > 11 && n < 40) { l_put(k_keep(q, n)); return l_say(); }
    if (l_lead(&p, &m, L_OF(named)) && m < 24) {                 /* "call me Josh", and not "call me a taxi" or "call me later" */
        for (unsigned i = 0; i < m; i++) if (p[i] == ' ') return 0;
        if (p[0] < 'A' || p[0] > 'Z') return 0;
        char t[40] = "my name is "; unsigned o = 11; for (unsigned i = 0; i < m; i++) t[o++] = p[i];
        l_put(k_keep(t, o)); return l_say();
    }
    p = q; m = n;
    if (l_lead(&p, &m, L_OF(keep))) {
        int sure = p - q > 9, own = 0;                           /* "remember my sister is Ana" is a fact; "remember the Alamo" is hers to answer */
        for (unsigned i = 0; i < sizeof mine / sizeof *mine; i++) own |= l_starts(p, m, mine[i]) > 0;
        if (!sure && !own) return 0;
        l_put(k_keep(p, m)); return l_say();
    }
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) if (l_starts(q, n, all[i]) == n) { k_forget_all(); return l_say(); }
    for (unsigned i = 0; i < sizeof that / sizeof *that; i++) if (l_starts(q, n, that[i]) == n) {
        if ((k = mem_load()) <= 0) { l_put("I remember nothing about you."); return l_say(); }
        for (f = k - 1; f >= 0 && k_last[0]; f--) { unsigned l, j = 0; const char *t = mem_fact(f, &l); while (j < l && t[j] == k_last[j]) j++; if (j == l && !k_last[j]) break; }
        if (!k_last[0] || f < 0) { l_put("Forget which one? Say forget and what it is about, or pick it in Settings, Samantha."); return l_say(); }   /* nothing was just told or used: never guess */
        k_forget(f); return l_say();
    }
    p = q; m = n;
    if (l_lead(&p, &m, L_OF(drop))) {
        k = mem_load(); f = k > 0 ? k_find(p, m, k) : -1;
        if (f < 0) { if (p - q < 8) return 0; l_put("I don't remember anything about that."); return l_say(); }
        k_forget(f); return l_say();
    }
    for (unsigned i = 0; i < sizeof list / sizeof *list; i++) if (l_starts(q, n, list[i]) == n) {
        k = mem_load();
        if (k <= 0) { l_put("Nothing yet. Tell me something to keep: remember that my sister is called Ana."); return l_say(); }
        l_put("You told me: ");
        for (f = k - 1; f >= 0; f--) {
            unsigned l; const char *t = mem_fact(f, &l);
            if (l_n + l + 40 > sizeof l_out) { l_put("and "); l_num(f + 1); l_put(" more, in Settings, Samantha"); break; }
            k_yours(t, l); if (f) l_put("; ");
        }
        l_put("."); return l_say();
    }
    p = q; m = n;
    if (!l_lead(&p, &m, L_OF(ask))) return 0;
    {   char w[24]; unsigned i = 0, me = 0; while (k_word(p, m, &i, w)) me |= (unsigned)k_in(w, " my i me our we mine im ");
        if (!me || (k = mem_load()) <= 0 || (f = k_find(p, m, k)) < 0) return 0; }
    {   unsigned l; const char *t = mem_fact(f, &l); k_that(t, l); l_put("You told me "); k_yours(t, l); l_put("."); return l_say(); }
}
/* What goes to the service with a question, after her instructions (ask.c): the list, as the person's words. */
static unsigned k_told(char *o, unsigned room) {
    unsigned n = 0; int k = mem_load();
    static const char head[] = " The person asked you to remember, in their own words: ";
    if (k <= 0 || room < sizeof head + 2) return 0;
    for (const char *p = head; *p; p++) o[n++] = *p;
    for (int f = 0; f < k; f++) { unsigned l; const char *t = mem_fact(f, &l); if (n + l + 3 > room) break; if (f) { o[n++] = ';'; o[n++] = ' '; } for (unsigned j = 0; j < l; j++) o[n++] = t[j]; }
    o[n++] = '.'; return n;
}
