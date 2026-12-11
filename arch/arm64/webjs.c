/* webjs.c (26.2.0, toward 27's browser, part two): a page's scripts, run before Blackcomb lays it out. The kernel never
   runs a page's JavaScript itself: the page goes to the card as JT/PAGE.HTM, the qjs app (user/qjs_pi.c over
   user/jsdom.c) runs its scripts at EL0, under the promises its own code names, and writes the page they leave as
   JT/PAGEJS.HTM, which comes back here to be drawn. A page with no <script>, no qjs, no card, a script that runs past
   SCRIPT_SECS or any other failure shows the page as it came, the way a browser with scripts off would. Both files are
   deleted once read, so the card keeps no copy of what was browsed. */
void kputs(const char *s); void kdec(unsigned v);
void *kmalloc(unsigned int n);
unsigned long cnt_hz(void); unsigned long cnt_now(void);
int sd_write(const char *name, const void *data, unsigned len); int sd_enter_jt(int make);   /* emmc.c */
int fat_read_file(const char *name, void *buf, unsigned bufsize); int fat_delete(const char *name); void fat_cwd_set(unsigned int cluster);
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);   /* main.c */

#define SCRIPT_SECS 8   /* a page's scripts, start to end */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int has_script(const char *h, unsigned n) {
    for (unsigned i = 0; i + 7 < n; i++)
        if (h[i] == '<' && lower(h[i + 1]) == 's' && lower(h[i + 2]) == 'c' && lower(h[i + 3]) == 'r' && lower(h[i + 4]) == 'i'
            && lower(h[i + 5]) == 'p' && lower(h[i + 6]) == 't' && (h[i + 7] == '>' || h[i + 7] == ' ' || h[i + 7] == '\n' || h[i + 7] == '\t')) return 1;
    return 0;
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
    unsigned cap = n + n / 2 + (256u << 10);   /* what scripts add, within reason */
    char *buf = kmalloc(cap);
    if (!buf) { kputs("web: scripts skipped, out of memory\n"); return 0; }
    unsigned long st = 1, t0 = cnt_now();
    int r = userrun_wait("qjs", 3, words, w, SCRIPT_SECS, &st);
    unsigned ms = (unsigned)((cnt_now() - t0) * 1000 / cnt_hz());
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
