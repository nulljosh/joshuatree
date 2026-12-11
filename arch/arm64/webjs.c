/* webjs.c (26.2.0, toward 27's browser, part two): a page's scripts, run before Blackcomb lays it out. The kernel never
   runs a page's JavaScript itself: the page goes to the card as JT/PAGE.HTM, the qjs app (user/qjs_pi.c over
   user/jsdom.c) runs its scripts at EL0, under the promises its own code names, and writes the page they leave as
   JT/PAGEJS.HTM, which comes back here to be drawn. A page with no <script>, no qjs, no card, a script that runs past
   SCRIPT_SECS or any other failure shows the page as it came, the way a browser with scripts off would. Both files are
   deleted once read, so the card keeps no copy of what was browsed. 26.3.0: each <script src> is fetched first (up to
   EXT_MAX, through browser.c's own fetch, so cookies and https are the page's) to S01.JS and on, deleted the same way. */
void kputs(const char *s); void kdec(unsigned v);
void *kmalloc(unsigned int n);
unsigned long cnt_hz(void); unsigned long cnt_now(void);
int sd_write(const char *name, const void *data, unsigned len); int sd_enter_jt(int make);   /* emmc.c */
int fat_read_file(const char *name, void *buf, unsigned bufsize); int fat_delete(const char *name); void fat_cwd_set(unsigned int cluster);
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);   /* main.c */
unsigned long heap_mark(void); void heap_release(unsigned long m);
int browser_resolve(const char *href, unsigned n, char *out, unsigned *num); int browser_get(const char *url, char **body, unsigned *n);   /* browser.c */

#define SCRIPT_SECS 8   /* a page's scripts, start to end */
#define EXT_MAX 16      /* 26.3.0: <script src> files fetched for one page; later ones do not load */
#define EXT_BYTES (2u << 20)   /* and the most one may be */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static unsigned slen_(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static int has_script(const char *h, unsigned n) {
    for (unsigned i = 0; i + 7 < n; i++)
        if (h[i] == '<' && lower(h[i + 1]) == 's' && lower(h[i + 2]) == 'c' && lower(h[i + 3]) == 'r' && lower(h[i + 4]) == 'i'
            && lower(h[i + 5]) == 'p' && lower(h[i + 6]) == 't' && (h[i + 7] == '>' || h[i + 7] == ' ' || h[i + 7] == '\n' || h[i + 7] == '\t')) return 1;
    return 0;
}
/* 26.3.0: the page's <script src> values in the order dom.c meets the elements: comments skipped, and the text of a
   script, style, textarea or title element too, so a "<script src=" inside a script's string is not counted. The k-th
   one goes to the card as S(k+1).JS, where user/qjs_pi.c's loader reads it. */
static int name_is(const char *h, unsigned n, unsigned i, const char *w) {   /* h[i..] starts with w, case aside, then a non-letter */
    unsigned k = 0; for (; w[k]; k++) if (i + k >= n || lower(h[i + k]) != w[k]) return 0;
    return i + k >= n || !((lower(h[i + k]) >= 'a' && lower(h[i + k]) <= 'z'));
}
static unsigned file_of(unsigned k, char *name) { name[0] = 'S'; name[1] = (char)('0' + (k + 1) / 10); name[2] = (char)('0' + (k + 1) % 10); name[3] = '.'; name[4] = 'J'; name[5] = 'S'; name[6] = 0; return 6; }
static unsigned fetch_scripts(const char *h, unsigned n) {   /* how many there were (at most EXT_MAX) */
    unsigned k = 0;
    for (unsigned i = 0; i < n && k < EXT_MAX; i++) {
        if (h[i] != '<') continue;
        if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') { i += 4; while (i + 2 < n && !(h[i] == '-' && h[i + 1] == '-' && h[i + 2] == '>')) i++; continue; }
        static const char *const RAW[] = { "script", "style", "textarea", "title", 0 };
        int raw = -1; for (int r = 0; RAW[r]; r++) if (name_is(h, n, i + 1, RAW[r])) raw = r;
        if (raw < 0) continue;
        unsigned j = i + 1, tl = slen_(RAW[raw]), end = i; char q = 0;
        while (end < n && (q || h[end] != '>')) { if (q) { if (h[end] == q) q = 0; } else if (h[end] == '"' || h[end] == '\'') q = h[end]; end++; }
        if (raw == 0) {   /* the src attribute, if it has one */
            const char *v = 0; unsigned vn = 0;
            for (unsigned a = j + tl; a + 4 < end; a++) {
                if (!(h[a - 1] == ' ' || h[a - 1] == '\t' || h[a - 1] == '\n' || h[a - 1] == '\r')) continue;
                if (!name_is(h, end, a, "src")) continue;
                unsigned b = a + 3; while (b < end && (h[b] == ' ' || h[b] == '\t')) b++;
                if (b >= end || h[b] != '=') continue;
                b++; while (b < end && (h[b] == ' ' || h[b] == '\t')) b++;
                if (b < end && (h[b] == '"' || h[b] == '\'')) { char qq = h[b++]; v = h + b; while (b < end && h[b] != qq) b++; vn = (unsigned)(h + b - v); }
                else { v = h + b; while (b < end && h[b] != ' ' && h[b] != '>') b++; vn = (unsigned)(h + b - v); }
                break;
            }
            if (v) {
                char url[1024], name[8];   /* browser.c URL_MAX */ unsigned num = 0, bn = 0; char *body = 0;
                file_of(k, name);
                unsigned long mark = heap_mark();
                int st = -1;
                if (browser_resolve(v, vn, url, &num) && url[0]) st = browser_get(url, &body, &bn);
                int ok = st == 200 && body && bn <= EXT_BYTES && sd_write(name, body, bn) == 1;
                heap_release(mark);
                if (!ok && sd_enter_jt(0)) { fat_delete(name); fat_cwd_set(0); }
                kputs("web: script "); kdec(k + 1); kputs(ok ? " fetched, " : " did not load"); if (ok) { kdec(bn); kputs(" bytes"); } kputs("\n");
                k++;
            }
        }
        /* then past its text to its own end tag */
        unsigned e = end;
        for (; e + 1 + tl < n; e++) if (h[e] == '<' && h[e + 1] == '/' && name_is(h, n, e + 2, RAW[raw])) break;
        i = e;
    }
    return k;
}
static void drop_scripts(unsigned k) {
    if (!sd_enter_jt(0)) return;
    char name[8]; for (unsigned i = 0; i < k; i++) { file_of(i, name); fat_delete(name); }
    fat_cwd_set(0);
}

/* 1 with the scripted page in *out (kmalloc'd, under the caller's heap mark) and *outn; 0 to show the page as it came. */
int web_scripts(const char *url, const char *page, unsigned n, char **out, unsigned *outn) {
    if (!has_script(page, n)) return 0;
    char words[600]; unsigned w = 0;
    for (const char *p = "--page PAGE.HTM PAGEJS.HTM "; *p; p++) words[w++] = *p;
    for (const char *p = url; *p && w < sizeof words - 1; p++) if (*p != ' ') words[w++] = *p;
    if (sd_enter_jt(1)) fat_delete("PAGEJS.HTM");   /* none from a page before */
    fat_cwd_set(0);
    if (sd_write("PAGE.HTM", page, n) != 1) { kputs("web: scripts skipped, the card did not take the page\n"); return 0; }
    unsigned ext = fetch_scripts(page, n);
    unsigned cap = n + n / 2 + (256u << 10);   /* what scripts add, within reason */
    char *buf = kmalloc(cap);
    if (!buf) { kputs("web: scripts skipped, out of memory\n"); return 0; }
    unsigned long st = 1, t0 = cnt_now();
    int r = userrun_wait("qjs", 3, words, w, SCRIPT_SECS, &st);
    unsigned ms = (unsigned)((cnt_now() - t0) * 1000 / cnt_hz());
    drop_scripts(ext);
    if (r < 0 || st) { if (sd_enter_jt(0)) { fat_delete("PAGE.HTM"); fat_delete("PAGEJS.HTM"); } fat_cwd_set(0); }   /* the same when it did not run */
    if (r == -6) { kputs("web: scripts ran past "); kdec(SCRIPT_SECS); kputs(" s, the page shows as it came\n"); return 0; }
    if (r < 0) { kputs("web: scripts skipped, qjs would not start\n"); return 0; }
    if (st) { kputs("web: scripts failed, the page shows as it came\n"); return 0; }
    int got = -1;
    if (sd_enter_jt(0)) { got = fat_read_file("PAGEJS.HTM", buf, cap); fat_delete("PAGEJS.HTM"); fat_delete("PAGE.HTM"); }   /* no page left on the card */
    fat_cwd_set(0);
    if (got <= 0 || (unsigned)got >= cap) { kputs("web: scripts left no page\n"); return 0; }
    kputs("web: scripts ran in "); kdec(ms); kputs(" ms, page "); kdec((unsigned)got); kputs(" bytes\n");
    *out = buf; *outn = (unsigned)got;
    return 1;
}
