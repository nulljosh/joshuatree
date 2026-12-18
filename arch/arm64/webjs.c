/* webjs.c (26.2.0, toward 27's browser, part two): a page's scripts, run before Blackcomb lays it out. The kernel never
   runs a page's JavaScript itself: the page goes to the card as JT/PAGE.HTM, the qjs app (user/qjs_pi.c over
   user/jsdom.c) runs its scripts at EL0, under the promises its own code names, and writes the page they leave as
   JT/PAGEJS.HTM, which comes back here to be drawn. A page with no <script>, no qjs, no card, a script that runs past
   SCRIPT_SECS or any other failure shows the page as it came, the way a browser with scripts off would. The page's
   files stay on the card only while it is shown (26.4.0, for clicks) and go when the next page comes. 26.3.0: each <script src> is fetched first (up to
   EXT_MAX, through browser.c's own fetch, so cookies and https are the page's) to S01.JS and on, deleted the same way. */
void kputs(const char *s); void kdec(unsigned v);
void *kmalloc(unsigned int n);
unsigned long cnt_hz(void); unsigned long cnt_now(void);
int sd_write(const char *name, const void *data, unsigned len); int sd_enter_jt(int make);   /* emmc.c */
int fat_read_file(const char *name, void *buf, unsigned bufsize); int fat_delete(const char *name); void fat_cwd_set(unsigned int cluster);
int userrun_page(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);   /* main.c */
int page_live(void); void page_end(void); void page_tell(const char *s, unsigned n); const char *page_text(unsigned *n); void page_text_read(void);   /* appwin.c, 26.23.0 */
void app_tick(void); void input_drain(void); void browser_view(int *w, int *h);
unsigned long heap_mark(void); void heap_release(unsigned long m);
int browser_resolve(const char *href, unsigned n, char *out, unsigned *num); int browser_get(const char *url, char **body, unsigned *n);   /* browser.c */
int browser_get_own(const char *url, const char *page, char **body, unsigned *n);   /* browser.c, 26.25.0 */
unsigned page_asked(const char **url); void page_answer(unsigned id, int status, const char *body, unsigned n);   /* appwin.c, 26.25.0 */

#define SCRIPT_SECS 20   /* a page's scripts, start to end */
#define EXT_MAX 16      /* 26.3.0: <script src> files fetched for one page; later ones do not load */
#define EXT_BYTES (2u << 20)   /* and the most one may be */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static unsigned slen_(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static int has_script(const char *h, unsigned n) {
    for (unsigned i = 0; i + 7 < n; i++)
        if (h[i] == '<' && lower(h[i + 1]) == 's' && lower(h[i + 2]) == 'c' && lower(h[i + 3]) == 'r' && lower(h[i + 4]) == 'i'
            && lower(h[i + 5]) == 'p' && lower(h[i + 6]) == 't' && (h[i + 7] == '>' || h[i + 7] == ' ' || h[i + 7] == '\n' || h[i + 7] == '\t')) return 1;
    for (unsigned i = 0; i + 8 < n; i++)   /* 26.6.0: or only an onclick attribute, which is a script too */
        if ((h[i] == ' ' || h[i] == '\t' || h[i] == '\n') && lower(h[i + 1]) == 'o' && lower(h[i + 2]) == 'n' && lower(h[i + 3]) == 'c' && lower(h[i + 4]) == 'l'
            && lower(h[i + 5]) == 'i' && lower(h[i + 6]) == 'c' && lower(h[i + 7]) == 'k' && h[i + 8] == '=') return 1;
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

/* What the card holds for the page on screen: PAGE.HTM and its S01.JS on, kept while it is shown so a click can run it
   again (26.4.0), and deleted when another page comes (drop_page), so the card never keeps an older page. */
static unsigned kept_ext, kept;
/* 26.7.0: the address and the events so far go to qjs in JT/PAGE.ARG (the address, then one event a line: an element
   number for a click, "N<TAB>TEXT" for text typed into it, TEXT with % and line breaks as %25 and %0A), not on its
   argument line, which the kernel caps at 255 bytes and which cut a long address short. */
static char kept_url[1024], events[4096];
static unsigned nev;
static void drop_page(void) {
    page_end();   /* 26.23.0: one that stayed up */
    if (!kept) return;
    drop_scripts(kept_ext);
    if (sd_enter_jt(0)) { fat_delete("PAGE.HTM"); fat_delete("PAGEJS.HTM"); fat_delete("PAGE.ARG"); fat_cwd_set(0); }
    kept = 0; kept_ext = 0; nev = 0; events[0] = 0;
}
/* 26.25.0: a module, an import() or a fetch() the page's scripts asked for (JT_PAGE_ASK), fetched here and handed over. Its own
   site only (browser_get_own), and so much at a time, from the load or the last click: a script that asks for ever is told no. The log has the address up to
   its ? alone. */
#define ASK_MAX 400
#define ASK_BYTES (48u << 20)
#define ASK_SECS 60   /* on the network, all told: a server that drips each reply out cannot hold the load for longer */
static unsigned asks, asked_bytes; static unsigned long asked_time;
void page_serve(void) {
    static char url[1024]; const char *u; unsigned id = page_asked(&u), i = 0; if (!id) return;
    for (; u[i] && i < sizeof url - 1; i++) url[i] = u[i];
    url[i] = 0;
    unsigned long mark = heap_mark(), t0 = cnt_now(); char *body = 0; unsigned n = 0;
    int st = ++asks > ASK_MAX || asked_bytes > ASK_BYTES || asked_time > cnt_hz() * ASK_SECS ? -1 : browser_get_own(url, kept_url, &body, &n);
    if (st < 0) n = 0;
    asked_bytes += n; asked_time += cnt_now() - t0;
    page_answer(id, st, body, n);
    heap_release(mark);
    for (i = 0; url[i]; i++) if (url[i] == '?' || url[i] == '#') url[i] = 0;
    kputs("web: page asked for "); kputs(url); if (st < 0) kputs(", nothing came\n"); else { kputs(", "); kdec((unsigned)st); kputs(", "); kdec(n); kputs(" bytes\n"); }
}
/* qjs over the kept page with the events so far: 1 with the page in *out (kmalloc'd, under the caller's mark). */
static int run(unsigned cap, char **out, unsigned *outn) {
    static char arg[sizeof kept_url + sizeof events + 32];
    unsigned a = 0;
    for (const char *p = kept_url; *p; p++) arg[a++] = *p;
    int v[2]; browser_view(&v[0], &v[1]);   /* 26.23.0: the window's size, in CSS px */
    for (int j = 0; j < 2; j++) { char dg[10]; unsigned z = 0, q = (unsigned)v[j]; arg[a++] = ' '; do dg[z++] = (char)('0' + q % 10); while (q /= 10); while (z) arg[a++] = dg[--z]; }
    arg[a++] = '\n';
    for (unsigned i = 0; i < nev; i++) arg[a++] = events[i];
    if (sd_write("PAGE.ARG", arg, a) != 1) { kputs("web: scripts skipped, the card did not take PAGE.ARG\n"); return 0; }
    static const char words[] = "--page PAGE.HTM PAGEJS.HTM @PAGE.ARG";
    char *buf = kmalloc(cap);
    if (!buf) { kputs("web: scripts skipped, out of memory\n"); return 0; }
    asks = asked_bytes = 0; asked_time = 0;
    unsigned long st = 1, t0 = cnt_now();
    int r = userrun_page("qjs", 3, words, sizeof words - 1, SCRIPT_SECS, &st);
    unsigned ms = (unsigned)((cnt_now() - t0) * 1000 / cnt_hz());
    if (r == -6) { kputs("web: scripts ran past "); kdec(SCRIPT_SECS); kputs(" s, the page shows as it came\n"); return 0; }
    if (r < 0) { kputs("web: scripts skipped, qjs would not start\n"); return 0; }
    if (r != 1 && st) { kputs("web: scripts failed, the page shows as it came\n"); return 0; }
    int got = -1;
    if (sd_enter_jt(0)) { got = fat_read_file("PAGEJS.HTM", buf, cap); fat_delete("PAGEJS.HTM"); }
    fat_cwd_set(0);
    if (got <= 0 || (unsigned)got >= cap) { kputs("web: scripts left no page\n"); return 0; }
    kputs("web: scripts ran in "); kdec(ms); kputs(" ms, page "); kdec((unsigned)got); kputs(" bytes\n");
    if (r == 1) kputs("web: the page stays up\n");
    *out = buf; *outn = (unsigned)got;
    return 1;
}
static unsigned kept_cap;
/* 1 with the scripted page in *out (kmalloc'd, under the caller's heap mark) and *outn; 0 to show the page as it came. */
int web_scripts(const char *url, const char *page, unsigned n, char **out, unsigned *outn) {
    drop_page();   /* the last page's files go, whatever this one is */
    if (!has_script(page, n)) return 0;
    unsigned u = 0; for (; url[u] && u < sizeof kept_url - 1; u++) kept_url[u] = url[u];
    kept_url[u] = 0;
    if (sd_write("PAGE.HTM", page, n) != 1) { kputs("web: scripts skipped, the card did not take the page\n"); return 0; }
    kept = 1;
    kept_ext = fetch_scripts(page, n);
    kept_cap = n + n / 2 + (256u << 10);   /* what scripts add, within reason */
    if (run(kept_cap, out, outn)) return 1;
    drop_page();
    return 0;
}
/* 26.4.0: a click on element el (the data-jt-n the last run stamped) of a page whose scripts listen for clicks, or
   (26.7.0) text typed into it: the page runs again from the card with every event so far, this one last. 1 with the
   new page, as web_scripts gives it. A field's text is never logged. */
static int add_event(unsigned el, const char *text, unsigned tn, char **out, unsigned *outn) {
    if (!kept) return 0;
    char num[12]; unsigned k = 0, e = el; do num[k++] = (char)('0' + e % 10); while (e /= 10);
    unsigned need = k + 2 + (text ? tn * 3 + 1 : 0);
    if (nev + need >= sizeof events) { kputs("web: too many clicks and keys on one page, reload it\n"); return 0; }
    unsigned was = nev;
    while (k) events[nev++] = num[--k];
    if (text) {
        events[nev++] = '\t';
        for (unsigned i = 0; i < tn; i++) {
            unsigned char c = (unsigned char)text[i];
            if (c == '%' || c == '\n' || c == '\r' || c == '\t') { events[nev++] = '%'; events[nev++] = "0123456789ABCDEF"[c >> 4]; events[nev++] = "0123456789ABCDEF"[c & 15]; }
            else events[nev++] = (char)c;
        }
    }
    events[nev++] = '\n'; events[nev] = 0;
    unsigned lines = 0; for (unsigned i = 0; i < nev; i++) lines += events[i] == '\n';
    kputs(text ? "web: typed into element " : "web: click on element "); kdec(el); kputs(", event "); kdec(lines); kputs("\n");
    if (page_live()) {   /* 26.23.0: the page is running: it hears this one event, and what it leaves comes straight from it */
        page_text_read();
        page_tell(events + was, nev - was - 1);
        nev = was; events[was] = 0; asks = asked_bytes = 0; asked_time = 0;
        unsigned long end = cnt_now() + cnt_hz() * 2;
        const char *t = 0; unsigned tl = 0;
        while (page_live() && !(t = page_text(&tl)) && cnt_now() < end) {
            app_tick(); input_drain();
            if (page_asked(0)) { unsigned long f = cnt_now(); page_serve(); end += cnt_now() - f; }   /* 26.25.0: what the click set off asks for something */
        }
        char *b = t ? kmalloc(tl) : 0;
        if (!b) return 0;
        for (unsigned i = 0; i < tl; i++) b[i] = t[i];
        page_text_read(); *out = b; *outn = tl;
        return 1;
    }
    if (run(kept_cap, out, outn)) return 1;
    nev = was; events[was] = 0;   /* an event that did not run is not replayed */
    return 0;
}
int web_click(unsigned el, char **out, unsigned *outn) { return add_event(el, 0, 0, out, outn); }
int web_type(unsigned el, const char *text, unsigned n, char **out, unsigned *outn) { return add_event(el, text, n, out, outn); }
