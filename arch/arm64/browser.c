/* A text browser behind the one command line (cmd.c). `browse URL` fetches the page (https through tls.c, http
   through the shared stack), follows up to 3 redirects, turns the HTML into readable text and prints it in pages of
   PAGE_LINES lines; `more`, `up`, `down`, `top`, `bottom` move through it, `find WORD` jumps to a line, `links` lists
   the numbered links and `open N` follows one. The last 8 pages are history for `back` and `forward`; `reload` fetches
   the page again. Every print ends with one status line: the URL and `line X of Y`. Every line fits the 53-column
   rule through ask.c's say_wrapped; everything goes out through cmd_out, so a Terminal app can own the output later.
   One page at a time: the raw reply up to 4 MiB on the heap (6.12.0, was a 64 KiB cap), chunked transfer undone and a
   gzip body inflated, the text kept to 8 KiB. */
#include "../../drivers/net.h"
#include "../../drivers/http.h"
#include "tls.h"
#include "nettask.h"
#include "../../drivers/inflate.h"
#include "../../drivers/png.h"
#include "../../drivers/jpeg.h"
#include "../../drivers/webp.h"
#include "../../drivers/paint.h"   /* paint_shrink */

extern void (*cmd_out)(const char *s);         /* cmd.c */
void cmd_dec(unsigned v);
#define kputs cmd_out
#define kdec cmd_dec
void say_wrapped(const char *prefix, const char *s, unsigned n);   /* ask.c */
unsigned long heap_mark(void);
void heap_release(unsigned long m);
void *kmalloc(unsigned int n);

int web_load(const char *h, unsigned n);   /* web.c */
int web_scripts(const char *url, const char *page, unsigned n, char **out, unsigned *outn);   /* webjs.c, 26.2.0 */
int web_click(unsigned el, char **out, unsigned *outn);   /* webjs.c, 26.4.0 */
int web_type(unsigned el, const char *t, unsigned tn, char **out, unsigned *outn);   /* webjs.c, 26.7.0 */
#define URL_MAX 1024   /* 13.9.3: was 256; a GitHub release download redirects to a signed address about 900 long, cut short it failed (update said 618) */
#define LINK_MAX 256   /* 26.9.0: was 32; a real site has hundreds, and a form's fields and submit come after them (Wikipedia's search had none left) */
#define LINK_PAGE (LINK_MAX - FIELD_MAX - FORM_MAX)   /* a page's own links stop here: its fields and submits always have room (Wikipedia's search page has over 256 links) */
#define RAW_MAX (6u << 20)  /* the reply as it came, headers and all. 15.2.2: 6 MiB, so a kernel8.img over 4 MB still updates (update_tick holds 6) */
#define PAGE_MAX (8u << 20)  /* the most a gzip body may inflate to (its trailer names the size): with RAW_MAX, 14 of the 32 MiB heap (16 before 20.0.2) */
#define TEXT_MAX 8192       /* the readable text: half the Terminal's log, so a page never pushes itself out */
#define HIST_MAX 8
/* 6.13.0: style marks in the page text, for the Blackcomb window (browser_ui.h); the Terminal prints without them. A line
   that starts with BR_BIG is an h1 or h2, BR_SMALL an h3 to h6; BR_BOLD and BR_PLAIN turn bold on and off inside a line. */
#define BR_BIG '\x01'
#define BR_SMALL '\x02'
#define BR_BOLD '\x03'
#define BR_PLAIN '\x04'
/* 6.14.0: an inline image is a line of its own, BR_IMG then 0x10 + its number. The window draws the picture there. */
#define BR_IMG '\x05'
#define BR_IMG_NO(k) ((char)((k) < 16 ? 0x10 + (k) : 0x80 + (k) - 16))   /* 26.26.0: past sixteen in bytes no page text has: it is ASCII by then */
/* 6.35.0: BR_CENTER and BR_LEFT turn centring on and off; the state runs on across lines until BR_LEFT, and the window
   centres a line when it is on where the line's text starts. */
#define BR_CENTER '\x06'
#define BR_LEFT '\x07'
#define BR_RIGHT '\x08'   /* 6.44.0: as BR_CENTER, flush right; BR_LEFT ends it too */
#define IMG_MAX 64          /* 26.26.0: was 16. They share one pool of 7.5 MiB of BSS, what sixteen at IMG_W x IMG_H took: a page with more keeps
                               each a little smaller, so a page of 54 icons has all of them. */
#define IMG_W 400           /* logical px: an image is kept at most this wide and tall, scaled down to fit, never up */
#define IMG_H 300
static char img_url[IMG_MAX][URL_MAX];
static unsigned nimg, img_w[IMG_MAX], img_h[IMG_MAX];   /* images on the page, and each one's kept size (0 when it did not load) */
#define IMG_POOL (16 * IMG_W * IMG_H)
static unsigned img_pool[IMG_POOL], img_used, img_at[IMG_MAX], img_fw[IMG_MAX], img_fh[IMG_MAX];   /* every picture kept, one after another; where each starts; each one's size on the page */
/* 6.15.0: forms and cookies. A text field or a submit button is a numbered link like any other, its "URL" field:K or
   submit:F; `fill N TEXT` sets a field and opening a submit link sends its form, GET as a query or POST as a body. */
#define FORM_MAX 16   /* 26.9.0: was 4 */
#define FIELD_MAX 64   /* 26.9.0: was 16; hidden fields count (Wikipedia's search sends four) */
static struct { char action[URL_MAX]; int post; unsigned dom; } forms[FORM_MAX];   /* dom: its number among every <form> of the page, hidden ones too, as web.c counts them (26.9.0) */
#define OPT_MAX 8
/* 6.40.0: kind 6 is a <textarea>. The page's first one keeps its text in area, up to AREA_MAX, line breaks and all; the
   window shows each break as " / ". Any later one on the page is a one-line field (kind 0). */
#define AREA_MAX 1024
static char area[AREA_MAX];
static struct { unsigned form, at, len; char name[32], value[64]; unsigned char kind, on, nopt, sel; char opt_v[OPT_MAX][24], opt_l[OPT_MAX][24]; } fields[FIELD_MAX];   /* at, len: what the page text shows of it (6.31.0) */
/* kind 0 text, 1 password, 2 hidden; 6.28.0: 3 checkbox, 4 radio (on: ticked or picked; value: what it sends), 5 select
   (its options' values and labels, sel the chosen one) */
static unsigned nforms, nfields;
static const char *post_body; static unsigned post_len;   /* the next fetch POSTs this, on its first hop only */
/* The cookie jar: name=value per host, sent back to that host alone. A Secure cookie is taken and sent over https only.
   ponytail: no Domain or Path matching; Max-Age=0 or an Expires date in the past deletes. */
#define COOKIE_MAX 24
static struct { char host[128], name[32], value[192]; int secure, keep; } jar[COOKIE_MAX];
static unsigned njar;         /* 0RGB, img_w[k] to a row. ponytail: static, 1.9 MB; the heap is a bump that callers roll back */
#define PAGE_LINES 16       /* ponytail: a fixed page; the Terminal's own rows if its height should set it */
/* Budgets in ticks (100 a second). A fetch answers or fails in about 10 s: 3 s for DNS, 4 s for the SYN-ACK, 8 s for
   each piece of the reply (tls.c's own read budget matches). The stack's defaults are 20 s each, which on a real LAN
   with a dead hop reads as "stuck on fetching". */
#define DNS_TICKS 300
#define CONNECT_TICKS 400
#define HTTP_TICKS 800

static const char *page_url;               /* 26.19.0: the page's own address while cur holds an image's or a script's: the window can be drawn mid-fetch (nettask.c) */
static char cur[URL_MAX];                 /* the page on screen, the base for relative links */
static char links[LINK_MAX][URL_MAX];
static unsigned nlinks;
static char text[TEXT_MAX], title[64];    /* the page as lines of text */
static unsigned tlen, nline, view;        /* text length, its line count, the first line of the view */
static char hist[HIST_MAX][URL_MAX];
static unsigned hn, hi;                   /* pages in history, and which one is on screen */
/* 6.16.0: tabs, up to TAB_MAX. Each keeps its own history; a switch fetches that tab's page again, since one page is held
   in memory at a time. A new tab starts empty, which Blackcomb shows as its start page. */
#define TAB_MAX 4
static struct { char hist[HIST_MAX][URL_MAX]; unsigned hn, hi; char label[48]; } tabs[TAB_MAX];   /* label: 6.39.0, the title it had when it went behind */
static unsigned ntabs = 1, tab_cur;
static unsigned loads;                    /* pages that arrived so far: the Browser window sees a change and re-reads the page */

static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static int starts(const char *s, const char *w) { for (; *w; s++, w++) if ((*s | 32) != (*w | 32)) return 0; return 1; }
static int has_at(const char *h, unsigned n, unsigned i, const char *w) { unsigned l = slen(w); return i + l <= n && starts(h + i, w); }   /* 6.48.2: w at i, inside n */
static void scopy(char *d, const char *s, unsigned n, unsigned max) { if (n >= max) n = max - 1; for (unsigned i = 0; i < n; i++) d[i] = s[i]; d[n] = 0; }

/* scheme://host[:port]/path -> parts. 1 on a URL this browser can fetch. */
struct url { int tls; char host[128]; unsigned short port; const char *path; unsigned path_len; };
static int parse_url(const char *u, struct url *o) {
    if (starts(u, "https://")) { o->tls = 1; u += 8; }
    else if (starts(u, "http://")) { o->tls = 0; u += 7; }
    else return 0;
    unsigned h = 0;
    while (u[h] && u[h] != ':' && u[h] != '/' && u[h] != '?') h++;
    if (!h || h >= sizeof o->host) return 0;
    scopy(o->host, u, h, sizeof o->host);
    u += h; o->port = o->tls ? 443 : 80;
    if (*u == ':') { unsigned p = 0; u++; while (*u >= '0' && *u <= '9') p = p * 10 + (unsigned)(*u++ - '0'); if (!p || p > 65535) return 0; o->port = (unsigned short)p; }
    o->path = *u ? u : "/"; o->path_len = slen(o->path);
    return 1;
}

/* A link target against the current page: absolute, root-relative (/x), or relative (x); "" when it is not a page. */
static void resolve(const char *href, unsigned n, char *out) {
    out[0] = 0;
    if (!n || href[0] == '#' || starts(href, "mailto:") || starts(href, "javascript:")) return;
    if (starts(href, "http://") || starts(href, "https://") || starts(href, "mail:") || starts(href, "spotify:")) { scopy(out, href, n, URL_MAX); return; }   /* 6.29.0: mail: pages too; 13.3.1 spotify: */
    struct url b; if (!parse_url(cur, &b)) return;
    unsigned o = 0;
    const char *pre = b.tls ? "https://" : "http://";
    if (n > 2 && href[0] == '/' && href[1] == '/') {   /* //host/path keeps the page's scheme */
        for (const char *p = pre; p[0] != '/' && o < URL_MAX - 1; p++) out[o++] = *p;
        for (unsigned i = 0; i < n && o < URL_MAX - 1; i++) out[o++] = href[i];
        out[o] = 0; return;
    }
    for (const char *p = pre; *p; p++) out[o++] = *p;
    for (const char *p = b.host; *p; p++) out[o++] = *p;
    if (b.port != (b.tls ? 443 : 80)) { out[o++] = ':'; char t[6]; unsigned k = 0, v = b.port; do t[k++] = (char)('0' + v % 10); while (v /= 10); while (k) out[o++] = t[--k]; }
    if (href[0] == '/') { /* root relative */ }
    else {   /* relative: the directory of the current path */
        unsigned e = b.path_len; while (e && b.path[e - 1] != '/') e--;
        for (unsigned i = 0; i < e && o < URL_MAX - 2; i++) out[o++] = b.path[i];
        if (!e) out[o++] = '/';
    }
    for (unsigned i = 0; i < n && o < URL_MAX - 1; i++) out[o++] = href[i];
    out[o] = 0;
}

/* GET url with up to 3 redirects. Returns the raw reply length in raw (headers included) and leaves cur at the final
   URL, or -1 after printing why. */
int spotify_page(const char *cmd, unsigned n, char *out, unsigned max, int *status);   /* ask.c, 13.3.1 */
int home_active(void); int home_save(const char *name, const void *data, unsigned len);   /* home.c */
int sd_write(const char *name, const void *data, unsigned len);   /* emmc.c */
static int save_here(const char *name, const void *d, unsigned n) { return home_active() ? home_save(name, d, n) == 1 : sd_write(name, d, n) == 1; }
void browser_render(const char *html, unsigned n, const char *name);
/* 6.26.0: the jar is the signed-in person's. A cookie its site marks persistent (Max-Age or Expires) is kept in their
   keychain, sealed, and comes back after a restart; a session cookie never leaves memory. Another sign-in, or nobody,
   empties the jar and loads that person's. 6.30.0: an Expires date in the past deletes, like Max-Age=0. ponytail: a kept
   cookie's own date is not stored, so one that runs out while the Pi is up stays until it is replaced or cleared. */
int http_date_past(const char *d, unsigned n);   /* clock.c */
extern char current_user[];   /* login.c */
void accounts_wipe(void *p, unsigned n);
int keychain_get(const char *item, char *out, unsigned max); int keychain_set(const char *item, const char *value);
static char jar_owner[40] = "\x01";   /* never a real name: the first fetch loads */
static char jar_buf[8000];
static void jar_save(void) {   /* the kept cookies into the keychain: host, name, value, secure, one record each */
    unsigned o = 0;
    for (unsigned c = 0; c < njar; c++) if (jar[c].keep) {
        unsigned need = slen(jar[c].host) + slen(jar[c].name) + slen(jar[c].value) + 5;
        if (o + need >= sizeof jar_buf) break;
        for (const char *p = jar[c].host; *p; p++) jar_buf[o++] = *p;
        jar_buf[o++] = '\x1f'; for (const char *p = jar[c].name; *p; p++) jar_buf[o++] = *p;
        jar_buf[o++] = '\x1f'; for (const char *p = jar[c].value; *p; p++) jar_buf[o++] = *p;
        jar_buf[o++] = '\x1f'; jar_buf[o++] = jar[c].secure ? '1' : '0';
        jar_buf[o++] = '\x1e';
    }
    jar_buf[o] = 0;
    keychain_set("cookies", o ? jar_buf : 0);
    accounts_wipe(jar_buf, sizeof jar_buf);
}
static void jar_switch(void) {   /* the jar follows whoever is signed in */
    unsigned m = 0; while (jar_owner[m] && jar_owner[m] == current_user[m]) m++;
    if (!jar_owner[m] && !current_user[m]) return;
    for (unsigned c = 0; c < njar; c++) accounts_wipe(jar[c].value, sizeof jar[c].value);
    njar = 0;
    scopy(jar_owner, current_user, slen(current_user), sizeof jar_owner);
    if (keychain_get("cookies", jar_buf, sizeof jar_buf) == 1) {
        for (unsigned i = 0; jar_buf[i] && njar < COOKIE_MAX;) {
            unsigned f[4], fl[4], k = 0, p = i;
            while (k < 4) { f[k] = p; while (jar_buf[p] && jar_buf[p] != '\x1f' && jar_buf[p] != '\x1e') p++; fl[k] = p - f[k]; k++; if (jar_buf[p] != '\x1f') break; p++; }
            if (k == 4 && fl[0] && fl[1]) {
                scopy(jar[njar].host, jar_buf + f[0], fl[0], sizeof jar[0].host); scopy(jar[njar].name, jar_buf + f[1], fl[1], sizeof jar[0].name);
                scopy(jar[njar].value, jar_buf + f[2], fl[2], sizeof jar[0].value); jar[njar].secure = jar_buf[f[3]] == '1'; jar[njar].keep = 1; njar++;
            }
            while (jar_buf[p] && jar_buf[p] != '\x1e') p++;
            i = jar_buf[p] ? p + 1 : p;
        }
    }
    accounts_wipe(jar_buf, sizeof jar_buf);
}
static void take_cookies(const char *raw, unsigned got, const struct url *u) {   /* Set-Cookie lines of one reply into the jar */
    int hb = http_body_start(raw, got); unsigned h = hb < 0 ? got : (unsigned)hb;
    int kept_changed = 0;
    for (unsigned i = 0; i + 11 < h; i++) {
        if ((i && raw[i - 1] != '\n') || !starts(raw + i, "set-cookie:")) continue;
        unsigned a = i + 11; while (a < h && raw[a] == ' ') a++;
        unsigned eq = a; while (eq < h && raw[eq] != '=' && raw[eq] != ';' && raw[eq] != '\r') eq++;
        if (eq >= h || raw[eq] != '=' || eq == a || eq - a >= sizeof jar[0].name) continue;
        unsigned v = eq + 1, ve = v; while (ve < h && raw[ve] != ';' && raw[ve] != '\r' && raw[ve] != '\n') ve++;
        unsigned le = ve; while (le < h && raw[le] != '\r' && raw[le] != '\n') le++;
        int secure = 0, gone = 0, keep = 0, expired = 0, maxage = 0;
        for (unsigned k = ve; k < le; k++) if (raw[k] == ';') {
            unsigned t = k + 1; while (t < le && raw[t] == ' ') t++;
            if (has_at(raw, le, t, "secure") && (t + 6 == le || raw[t + 6] == ';' || raw[t + 6] == ' ')) secure = 1;   /* 6.48.2: bounded by the line */
            if (has_at(raw, le, t, "max-age=0") || has_at(raw, le, t, "max-age=-")) gone = 1;
            else if (has_at(raw, le, t, "expires=")) {   /* Max-Age wins over Expires when a line carries both */
                unsigned e = t + 8, ee = e; while (ee < le && raw[ee] != ';') ee++;
                while (ee > e && raw[ee - 1] == ' ') ee--;
                if (http_date_past(raw + e, ee - e)) expired = 1; else keep = 1;
            } else if (has_at(raw, le, t, "max-age=")) { keep = 1; maxage = 1; }
        }
        if (expired && !maxage) gone = 1;
        if (secure && !u->tls) continue;   /* a page over plain http may not set a Secure cookie */
        unsigned c = 0;
        for (; c < njar; c++) {   /* the same host and name: replaced */
            unsigned m = 0; while (jar[c].host[m] && jar[c].host[m] == u->host[m]) m++;
            unsigned q = 0; while (a + q < eq && jar[c].name[q] == raw[a + q]) q++;
            if (!jar[c].host[m] && !u->host[m] && a + q == eq && !jar[c].name[q]) break;
        }
        if (gone) { if (c < njar) { kept_changed |= jar[c].keep; jar[c] = jar[--njar]; } continue; }
        if (c == njar) { if (njar == COOKIE_MAX) continue; njar++; }
        scopy(jar[c].host, u->host, slen(u->host), sizeof jar[c].host);
        scopy(jar[c].name, raw + a, eq - a, sizeof jar[c].name);
        scopy(jar[c].value, raw + v, ve - v, sizeof jar[c].value);
        kept_changed |= keep | jar[c].keep;
        jar[c].secure = secure; jar[c].keep = keep;
        kputs("browser: cookie "); kputs(jar[c].name); kputs(secure ? " (secure)" : ""); kputs(keep ? " (kept)\n" : "\n");
    }
    if (kept_changed) jar_save();
}
int mail_page(const char *url, char *out, unsigned max); int mail_form(const char *action, const char *to, const char *subj, const char *body);   /* mail.c, 6.29.0 */
static int range_on; static unsigned range_from;   /* 26.20.0: browser_get_from asks for a file from this byte on, as it is (no gzip) */
static int fetch_once(const char *url, char *raw, unsigned max);
static const char *own_site;   /* 26.25.0: while a page's scripts are fetching, its address: no request leaves for another site */
static int same_site(const struct url *a, const char *page) {   /* the same scheme, host and port */
    struct url b; if (!parse_url(page, &b) || a->tls != b.tls || a->port != b.port) return 0;
    unsigned i = 0; while (a->host[i] && (a->host[i] >= 'A' && a->host[i] <= 'Z' ? a->host[i] + 32 : a->host[i]) == (b.host[i] >= 'A' && b.host[i] <= 'Z' ? b.host[i] + 32 : b.host[i])) i++;
    return !a->host[i] && !b.host[i];
}
static int fetch(const char *url, char *raw, unsigned max) { jar_switch(); int r = fetch_once(url, raw, max); post_body = 0; post_len = 0; return r; }
static int fetch_once(const char *url, char *raw, unsigned max) {
    char next[URL_MAX];
    scopy(cur, url, slen(url), URL_MAX);
    if (starts(url, "mail:")) {   /* 6.29.0: the inbox or a message, built by mail.c, behind a header show() can skip */
        static const char head[] = "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n";
        unsigned h = sizeof head - 1;
        int got = mail_page(url, raw + h, max - h - 1);
        for (unsigned i = 0; i < h; i++) raw[i] = head[i];
        raw[h + (unsigned)got] = 0;
        return (int)h + got;
    }
    if (starts(url, "spotify:")) {   /* 13.3.1: the Spotify remote, from the speech service (16.0.0: no Mac); a bare spotify: is "now" */
        static const char head[] = "HTTP/1.0 200 OK\r\n\r\n";
        unsigned h = sizeof head - 1, n = slen(url + 8); int status;
        const char *c = n ? url + 8 : "now"; if (!n) n = 3;
        if (n > 96) { kputs("browser: spotify command too long\n"); return -1; }   /* one short command */
        kputs("browser: spotify "); kputs(c); kputs("\n");
        int got = spotify_page(c, n, raw + h, max - h, &status);
        if (got <= 0 || status != 200) {   /* the service says why in one short line (no login, no device, bad command) */
            kputs("browser: spotify service "); kputs(got < 0 ? "not reachable" : "refused");
            if (got > 0) { char why[81]; int i = 0; for (; i < got && i < 80 && raw[h + i] >= ' ' && raw[h + i] < 127; i++) why[i] = raw[h + i]; why[i] = 0; kputs(": "); kputs(why); }
            kputs("\n"); return -1;
        }
        for (unsigned i = 0; i < h; i++) raw[i] = head[i];
        raw[h + (unsigned)got] = 0;
        kputs("browser: http 200\n");
        return (int)h + got;
    }
    for (int hop = 0; hop <= 3; hop++) {
        struct url u;
        if (!parse_url(cur, &u)) { kputs("browser: bad url\n"); return -1; }
        if (own_site && !same_site(&u, own_site)) { kputs("browser: another site's, not asked\n"); return -1; }   /* each hop: a redirect away is not followed */
        static char req[URL_MAX + 3072]; unsigned n = 0;
        const char *body = hop == 0 ? post_body : 0; unsigned blen = body ? post_len : 0;
        #define RQ(str) for (const char *p_ = (str); *p_ && n < sizeof req - 1; p_++) req[n++] = *p_
        RQ(body ? "POST " : "GET ");
        for (unsigned i = 0; i < u.path_len; i++) req[n++] = u.path[i];
        RQ(" HTTP/1.1\r\nHost: "); RQ(u.host);
        RQ("\r\nUser-Agent: JoshuaTree/1.0\r\nConnection: close\r\n");
        if (!range_on) RQ("Accept-Encoding: gzip\r\n");
        else if (range_from) {
            char d[10]; unsigned k = 0, v = range_from; do d[k++] = (char)('0' + v % 10); while (v /= 10);
            RQ("Range: bytes="); while (k) req[n++] = d[--k]; RQ("-\r\n");
        }
        for (unsigned c = 0, first = 1; c < njar; c++) {
            unsigned m = 0; while (jar[c].host[m] && jar[c].host[m] == u.host[m]) m++;
            if (jar[c].host[m] || u.host[m] || (jar[c].secure && !u.tls)) continue;
            RQ(first ? "Cookie: " : "; "); RQ(jar[c].name); RQ("="); RQ(jar[c].value); first = 0;
        }
        if (req[n - 1] != '\n') RQ("\r\n");   /* a Cookie line went in */
        if (body) {
            char d[8]; unsigned k = 0, v = blen; do d[k++] = (char)('0' + v % 10); while (v /= 10);
            RQ("Content-Type: application/x-www-form-urlencoded\r\nContent-Length: ");
            while (k) req[n++] = d[--k];
            RQ("\r\n");
        }
        RQ("\r\n");
        for (unsigned i = 0; i < blen && n < sizeof req - 1; i++) req[n++] = body[i];
        #undef RQ
        /* Each stage prints one line when it passes, so a photo of the screen says where a failed fetch stopped. */
        unsigned ip; int got;
        if (!http_resolve_host(u.host, &ip)) {   /* 7.5.4: "no such host" only when the resolver said so (the board said it for example.com) */
            int e = net_last_error();
            if (e == NET_ERR_DNS_TIMEOUT) kputs("browser: dns timeout\n");
            else if (e == NET_ERR_DNS_NXDOMAIN) kputs("browser: no such host\n");
            else { kputs("browser: dns failed, "); kputs(net_error_name(e)); kputs("\n"); }
            return -1;
        }
        kputs("browser: dns ok\n");
        if (u.tls) {
            if (tls_connect(ip, u.port, u.host) < 0) { kputs(tls_last_error() == TLS_ERR_ENTROPY ? "browser: hardware randomness unavailable\n" : "browser: connect timeout\n"); return -1; }
            kputs("browser: tcp ok\n");
            if (tls_handshake() < 0) {
                int e = tls_last_error();
                kputs("browser: ");
                if (e == TLS_ERR_TIMEOUT) kputs("tls timeout\n");
                else if (e == TLS_ERR_CONNECT) kputs("tls connection closed\n");
                else { kputs("tls error "); kdec((unsigned)e); kputs(e == 62 ? " (not trusted)\n" : e == 56 ? " (wrong host name)\n" : "\n"); }
                return -1;
            }
            kputs("browser: tls ok\n");
            got = tls_exchange(req, n, raw, max - 1);
            if (got < 0 && tls_last_error() > 0) { kputs("browser: tls error "); kdec((unsigned)tls_last_error()); kputs("\n"); return -1; }
        } else got = tcp_get_timeout(ip, u.port, req, n, raw, max - 1, HTTP_TICKS);
        if (got <= 0) {
            int e = net_last_error();
            kputs(e == NET_ERR_CONNECT_TIMEOUT ? "browser: connect timeout\n" : e == NET_ERR_REPLY_TIMEOUT ? "browser: reply timeout\n" : got == 0 ? "browser: empty reply\n" : "browser: no reply\n");
            return -1;
        }
        if (!u.tls) kputs("browser: tcp ok\n");
        raw[got] = 0;
        if ((unsigned)got >= max - 1) { kputs("browser: page too big, showing the first "); kdec(max >> 10); kputs(" KiB\n"); }
        take_cookies(raw, (unsigned)got, &u);
        int status = http_status_of(raw, (unsigned)got);
        if (status == 200) kputs("browser: http 200\n");   /* whole, so main.c con_noise knows it */
        else { kputs("browser: http "); kdec((unsigned)status); kputs(status >= 400 ? " (the server refused)\n" : status < 200 ? " (not a page)\n" : "\n"); }
        if (status >= 300 && status < 400) {
            int b = http_body_start(raw, (unsigned)got); if (b < 0) b = got;
            unsigned i = 0, found = 0;
            while ((int)i < b) {   /* the Location header, at a line start */
                if ((i == 0 || raw[i - 1] == '\n') && starts(raw + i, "location:")) {
                    i += 9; while (raw[i] == ' ') i++;
                    unsigned e = i; while ((int)e < b && raw[e] != '\r' && raw[e] != '\n') e++;
                    resolve(raw + i, e - i, next); found = next[0] != 0; break;
                }
                i++;
            }
            if (!found) { kputs("browser: redirect without a location\n"); return -1; }
            if (hop == 3) { kputs("browser: too many redirects\n"); return -1; }
            scopy(cur, next, slen(next), URL_MAX);
            continue;
        }
        return got;
    }
    return -1;
}

/* HTML to text. Tags go; block tags become line breaks, paragraphs and headings get a blank line before them; script
   and style bodies are skipped; the title is kept; common entities and &#NN; are decoded; runs of white space collapse
   to one space; a list item starts "- "; an <a href> ends in its link number, "text [3]". */
static unsigned put(char *t, unsigned o, char c) { if (o < TEXT_MAX - 1) t[o++] = c; return o; }
static unsigned entity(const char *s, unsigned n, char *c) {   /* bytes consumed after '&', 0 when it is not one we know; n bytes are there (6.48.2) */
    static const struct { const char *name; char ch; } ents[] = { {"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'}, {"quot;", '"'}, {"apos;", '\''}, {"nbsp;", ' '} };
    for (unsigned i = 0; i < sizeof ents / sizeof ents[0]; i++) if (slen(ents[i].name) <= n && starts(s, ents[i].name)) { *c = ents[i].ch; return slen(ents[i].name); }
    if (n >= 2 && s[0] == '#') {   /* &#NN; or &#xHH;: ASCII comes through, anything wider prints as '?' */
        unsigned v = 0, i = 1, hex = (s[1] | 32) == 'x'; if (hex) i++;
        unsigned d = i;
        for (; i < d + 7 && i < n; i++) {
            char h = s[i];
            if (h >= '0' && h <= '9') v = v * (hex ? 16 : 10) + (unsigned)(h - '0');
            else if (hex && (h | 32) >= 'a' && (h | 32) <= 'f') v = v * 16 + (unsigned)((h | 32) - 'a' + 10);
            else break;
        }
        if (i == d || i >= n || s[i] != ';') return 0;
        *c = v >= 32 && v < 127 ? (char)v : v == 160 ? ' ' : '?';
        return i + 1;
    }
    return 0;
}
static int is_tag(const char *tag, unsigned tn, const char *w) {   /* the tag name alone: "p" is not "pre" */
    unsigned k = slen(w);
    return tn >= k && starts(tag, w) && (tn == k || tag[k] == ' ' || tag[k] == '\n' || tag[k] == '\t' || tag[k] == '/');
}
static int attr(const char *tag, unsigned tn, const char *name, unsigned *s, unsigned *z) {   /* name= in a tag: value at tag[*s..*z) */
    unsigned k0 = slen(name);
    for (unsigned k = 1; k + k0 <= tn; k++) if (starts(tag + k, name) && (tag[k - 1] == ' ' || tag[k - 1] == '\n' || tag[k - 1] == '\t')) {
        unsigned a = k + k0, b; char q = a < tn ? tag[a] : 0;
        if (q == '"' || q == '\'') { a++; b = a; while (b < tn && tag[b] != q) b++; }
        else { b = a; while (b < tn && tag[b] != ' ' && tag[b] != '\n' && tag[b] != '\t') b++; if (b == tn && b > a && tag[b - 1] == '/') b--; }
        *s = a; *z = b; return 1;
    }
    return 0;
}
static int bare(const char *tag, unsigned tn, const char *w) {   /* a bare attribute (checked, selected), not part of a value */
    unsigned k = slen(w);
    for (unsigned i = 1; i + k <= tn; i++) if ((tag[i - 1] == ' ' || tag[i - 1] == '\n' || tag[i - 1] == '\t') && starts(tag + i, w) && (i + k == tn || tag[i + k] == ' ' || tag[i + k] == '=' || tag[i + k] == '/' || tag[i + k] == '\n')) return 1;
    return 0;
}
static int is_val(const char *tag, unsigned s, unsigned z, const char *w) { return z - s == slen(w) && starts(tag + s, w); }
static unsigned mark(unsigned o, int link) {   /* " [N]" after a link's text */
    o = put(text, o, ' '); o = put(text, o, '['); char d[4]; unsigned k = 0, v = (unsigned)link; do d[k++] = (char)('0' + v % 10); while (v /= 10); while (k) o = put(text, o, d[--k]);
    return put(text, o, ']');
}
static int pseudo_link(const char *kind, unsigned k) {   /* field:K or submit:F as the next link; its number, or 0 when the list is full */
    if (nlinks >= LINK_MAX) return 0;
    unsigned o = 0; for (const char *p = kind; *p; p++) links[nlinks][o++] = *p;
    links[nlinks][o++] = (char)('0' + k); links[nlinks][o] = 0;
    return (int)++nlinks;
}
/* 6.25.0: what the page hides stays hidden. A pass over every <style> block collects the simple selectors (tag, .class,
   #id, tag.class, tag#id) whose rules say display:none; @media and other @-blocks, and selectors with spaces, combinators
   or pseudo-classes, are left out. An element with one of them, with the hidden attribute, or with an inline
   display:none is skipped whole, nested elements and all: the menus, drawers and cookie banners a page keeps out of view.
   6.33.0: a descendant selector of two parts ("header .menu", ".nav ul") too. Each such rule watches for its first part
   opening and counts that tag's own nesting, as a hidden element does, so the second part inside it is hidden.
   6.49.0 adds the child combinator, 6.50.0 three parts, 6.86.0 the sibling combinators ("h2 + p", ".ad ~ div", two parts:
   an element after a sibling, right after it for +). ponytail: no attribute or pseudo-class selectors. */
#define HIDE_MAX 32
static char hide_sel[HIDE_MAX][48]; static unsigned nhide;
static unsigned char hide_act[HIDE_MAX];   /* 6.47.0: what a rule in this table does: 1 hides, 2 bolds, 3 centres, 4 right-aligns; the
   two-part (descendant) bold and align rules share the hide rules' ancestor tracking, one-part ones keep their own tables */
static char anc_tag[HIDE_MAX][16]; static unsigned anc_n[HIDE_MAX], anc_d[HIDE_MAX];   /* a descendant rule's open first part: its tag, how deep */
/* 6.50.0: a three-part hiding rule ("header nav .menu") keeps its middle part the same way, opened only inside the first */
static char mid_tag[HIDE_MAX][16]; static unsigned mid_n[HIDE_MAX], mid_d[HIDE_MAX], mid_g[HIDE_MAX];
/* 6.86.0: a sibling rule ("a + b", "a ~ b") remembers that its first part opened, and at which depth (sib_g): a second part
   at that depth hides while the parent stays open, and for + only until any other element opens beside it */
static unsigned char sib_on[HIDE_MAX]; static unsigned sib_g[HIDE_MAX];
static int is_comb(char c) { return c == ' ' || c == '>' || c == '+' || c == '~'; }
/* 6.34.0: a rule whose font-weight is bold (or 600 and up) makes its element bold, as <b> does: the BR_BOLD mark when it
   opens, BR_PLAIN when its own tag's nesting closes. One part selectors only. ponytail: one bold element at a time,
   and the window starts each line plain, so a bold block broken by <br> is bold on its first line only. */
static int is_ws(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r'; }
#define BOLD_MAX 16
static char bold_sel[BOLD_MAX][48]; static unsigned nbold;
static char center_sel[BOLD_MAX][48]; static unsigned ncenter;   /* 6.35.0: one-part selectors whose text-align is center */
static unsigned char center_mode[BOLD_MAX];                          /* 6.44.0: 1 center, 2 right */
static int says_center(const char *d, unsigned n) {   /* "text-align" ":" center (1), or right or end (2, 6.44.0) */
    for (unsigned i = 0; i + 10 <= n; i++) if (starts(d + i, "text-align")) {
        unsigned k = i + 10; while (k < n && is_ws(d[k])) k++;
        if (k >= n || d[k] != ':') continue;
        k++; while (k < n && is_ws(d[k])) k++;
        if (k + 6 <= n && starts(d + k, "center")) return 1;
        if ((k + 5 <= n && starts(d + k, "right")) || (k + 3 <= n && starts(d + k, "end"))) return 2;
    }
    return 0;
}
static int says_bold(const char *d, unsigned n) {   /* "font-weight" ":" bold, bolder, or 600 to 900 */
    for (unsigned i = 0; i + 11 <= n; i++) if (starts(d + i, "font-weight")) {
        unsigned k = i + 11; while (k < n && is_ws(d[k])) k++;
        if (k >= n || d[k] != ':') continue;
        k++; while (k < n && is_ws(d[k])) k++;
        if (k + 4 <= n && starts(d + k, "bold")) return 1;
        if (k + 3 <= n && d[k] >= '6' && d[k] <= '9' && d[k + 1] == '0' && d[k + 2] == '0') return 1;
    }
    return 0;
}
static int says_none(const char *d, unsigned n) {   /* "display" ":" "none" in a declaration block */
    for (unsigned i = 0; i + 7 <= n; i++) if (starts(d + i, "display")) {
        unsigned k = i + 7; while (k < n && is_ws(d[k])) k++;
        if (k < n && d[k] == ':') { k++; while (k < n && is_ws(d[k])) k++; if (k + 4 <= n && starts(d + k, "none")) return 1; }
    }
    return 0;
}
static void css_rules(const char *c, unsigned n) {
    for (unsigned i = 0; i < n;) {
        while (i < n && is_ws(c[i])) i++;
        if (i + 1 < n && c[i] == '/' && c[i + 1] == '*') { i += 2; while (i + 1 < n && !(c[i] == '*' && c[i + 1] == '/')) i++; i += 2; continue; }
        unsigned sel = i; while (i < n && c[i] != '{') i++;
        if (i >= n) return;
        unsigned sel_end = i++, depth = 1, body = i;
        while (i < n && depth) { if (c[i] == '{') depth++; else if (c[i] == '}') depth--; i++; }
        unsigned bl = depth ? i - body : i - 1 - body;   /* 6.48.2: an unclosed last block runs to the end; "a{" at the very end was -1 */
        int none = says_none(c + body, bl), bold = says_bold(c + body, bl), mid = says_center(c + body, bl);
        if (c[sel] == '@' || (!none && !bold && !mid)) continue;   /* @media and friends, or a rule that hides, bolds and centres nothing */
        for (unsigned a = sel; a < sel_end;) {   /* each selector of a comma list */
            while (a < sel_end && is_ws(c[a])) a++;
            unsigned b = a; while (b < sel_end && c[b] != ',') b++;
            unsigned e = b; while (e > a && is_ws(c[e - 1])) e--;
            int simple = e > a, gaps = 0, sib = 0; char one[48]; unsigned on = 0;
            for (unsigned k = a; k < e && simple; k++) {
                if (c[k] == '[' || c[k] == ':' || c[k] == '*') simple = 0;
                else if (c[k] == '>' || c[k] == '+' || c[k] == '~') {   /* 6.49.0 the child combinator, 6.86.0 the sibling ones, kept between the parts, spaces round them dropped */
                    if (c[k] != '>') sib++;
                    if (on && one[on - 1] == ' ') one[on - 1] = c[k]; else if (on && !is_comb(one[on - 1]) && on < sizeof one - 1) { one[on++] = c[k]; gaps++; } else simple = 0;
                }
                else if (is_ws(c[k])) { if (!is_ws(c[k - 1]) && on && !is_comb(one[on - 1])) { gaps++; if (on < sizeof one - 1) one[on++] = ' '; } }   /* one space between the two parts */
                else if (on < sizeof one - 1) one[on++] = c[k]; else simple = 0;
            }
            if (on && is_comb(one[on - 1])) simple = 0;   /* a combinator with nothing after it */
            if (sib && (sib > 1 || gaps != 1)) simple = 0;   /* a sibling rule is two one-part selectors */
            if (none && simple && gaps <= 2 && nhide < HIDE_MAX) { for (unsigned k = 0; k < on; k++) hide_sel[nhide][k] = one[k]; hide_sel[nhide][on] = 0; hide_act[nhide] = 1; mid_d[nhide] = 0; sib_on[nhide] = 0; anc_d[nhide++] = 0; }
            for (int act = 2; act <= 4; act++)   /* 6.47.0: a descendant rule that bolds (2) or aligns (3 centre, 4 right) */
                if (simple && !sib && gaps == 1 && nhide < HIDE_MAX && (act == 2 ? bold : mid == act - 2)) { for (unsigned k = 0; k < on; k++) hide_sel[nhide][k] = one[k]; hide_sel[nhide][on] = 0; hide_act[nhide] = (unsigned char)act; anc_d[nhide++] = 0; }
            if (bold && simple && !gaps && nbold < BOLD_MAX) { for (unsigned k = 0; k < on; k++) bold_sel[nbold][k] = one[k]; bold_sel[nbold++][on] = 0; }
            if (mid && simple && !gaps && ncenter < BOLD_MAX) { for (unsigned k = 0; k < on; k++) center_sel[ncenter][k] = one[k]; center_sel[ncenter][on] = 0; center_mode[ncenter++] = (unsigned char)mid; }
            a = b + 1;
        }
    }
}
static int word_in(const char *list, unsigned n, const char *w, unsigned wn) {   /* w is one of the space-separated words */
    for (unsigned i = 0; i + wn <= n; i++) {
        if (i && !is_ws(list[i - 1])) continue;
        unsigned k = 0; while (k < wn && list[i + k] == w[k]) k++;
        if (k == wn && (i + wn == n || is_ws(list[i + wn]))) return 1;
    }
    return 0;
}
static int sel_match(const char *sel, unsigned sl, const char *tag, unsigned tn, unsigned nl) {   /* one part: tag, .class, #id, tag.class, tag#id */
    unsigned t = 0, cs = 0, cz = 0, is = 0, iz = 0;
    while (t < sl && sel[t] != '.' && sel[t] != '#') t++;   /* the tag part */
    if (t) { if (t != nl) return 0; unsigned m = 0; while (m < t && (tag[m] | 32) == (sel[m] | 32)) m++; if (m < t) return 0; }
    if (t == sl) return 1;   /* a bare tag name */
    const char *w = sel + t + 1; unsigned wn = sl - t - 1;
    if (sel[t] == '.') return attr(tag, tn, "class=", &cs, &cz) && word_in(tag + cs, cz - cs, w, wn);
    return attr(tag, tn, "id=", &is, &iz) && iz - is == wn && starts(tag + is, w);
}
static unsigned gap_of(const char *sel) { unsigned g = 0; while (sel[g] && !is_comb(sel[g])) g++; return g; }   /* where a descendant (' ') or child ('>', 6.49.0) rule's two parts meet */
/* 6.49.0: how many elements are open where the reader is (gdep), and for each child rule how many were open around its
   first part (anc_g): the second part matches only one level below. Unclosed <p> or <li> inside can only make it miss,
   never hide more than the rule says. */
static unsigned gdep, anc_g[HIDE_MAX];
static int rule_under(unsigned r, const char *sel, unsigned g) { return anc_d[r] && (sel[g] != '>' || gdep == anc_g[r] + 1); }
static unsigned gap2_of(const char *sel, unsigned g) { return sel[g] ? g + 1 + gap_of(sel + g + 1) : g; }
static int hidden_tag(const char *tag, unsigned tn, unsigned nl) {   /* tag[0..nl) is its name */
    unsigned s, z;
    for (unsigned k = nl; k + 6 <= tn; k++)   /* the bare hidden attribute */
        if (is_ws(tag[k - 1]) && starts(tag + k, "hidden") && (k + 6 == tn || is_ws(tag[k + 6]) || tag[k + 6] == '=' || tag[k + 6] == '/')) return 1;
    if (attr(tag, tn, "style=", &s, &z) && says_none(tag + s, z - s)) return 1;
    for (unsigned r = 0; r < nhide; r++) {
        const char *sel = hide_sel[r]; unsigned sl = slen(sel), g = gap_of(sel);
        if (hide_act[r] != 1) continue;
        if (sel[g] == '+' || sel[g] == '~') { if (sib_on[r] && sib_g[r] == gdep && sel_match(sel + g + 1, sl - g - 1, tag, tn, nl)) return 1; continue; }
        unsigned g2 = gap2_of(sel, g);
        if (g2 < sl) { if (mid_d[r] && (sel[g2] != '>' || gdep == mid_g[r] + 1) && sel_match(sel + g2 + 1, sl - g2 - 1, tag, tn, nl)) return 1; continue; }
        if (g == sl ? sel_match(sel, sl, tag, tn, nl) : rule_under(r, sel, g) && sel_match(sel + g + 1, sl - g - 1, tag, tn, nl)) return 1;
    }
    return 0;
}
static int desc_rule(int act, const char *tag, unsigned tn, unsigned nl) {   /* 6.47.0: a descendant rule of that action names this element */
    for (unsigned r = 0; r < nhide; r++) {
        const char *sel = hide_sel[r]; unsigned sl = slen(sel), g = gap_of(sel);
        if (hide_act[r] == act && g < sl && gap2_of(sel, g) == sl && rule_under(r, sel, g) && sel_match(sel + g + 1, sl - g - 1, tag, tn, nl)) return 1;
    }
    return 0;
}
static void anc_track(const char *tag, unsigned tn, unsigned nl, int close, int lone) {   /* 6.33.0: each descendant rule's first part, open or not */
    for (unsigned r = 0; r < nhide; r++) {
        const char *sel = hide_sel[r]; unsigned g = gap_of(sel), g2 = gap2_of(sel, g);
        if (!sel[g] || sel[g] == '+' || sel[g] == '~') continue;
        if (sel[g2] && anc_d[r]) {   /* 6.50.0: the middle part, the same way, only while the first is open */
            if (mid_d[r]) { if (nl == mid_n[r]) { unsigned m = 0; while (m < nl && (tag[m] | 32) == mid_tag[r][m]) m++; if (m == nl && !lone) mid_d[r] += close ? -1u : 1u; } }
            else if (!close && !lone && nl < sizeof mid_tag[r] && rule_under(r, sel, g) && sel_match(sel + g + 1, g2 - g - 1, tag, tn, nl)) {
                for (unsigned m = 0; m < nl; m++) mid_tag[r][m] = (char)(tag[m] | 32);
                mid_n[r] = nl; mid_d[r] = 1; mid_g[r] = gdep;
            }
        }
        if (anc_d[r]) {   /* inside it: only its own tag's nesting counts */
            if (nl == anc_n[r]) { unsigned m = 0; while (m < nl && (tag[m] | 32) == anc_tag[r][m]) m++; if (m == nl && !lone) anc_d[r] += close ? -1u : 1u; }
            if (!anc_d[r]) mid_d[r] = 0;
        } else if (!close && !lone && nl < sizeof anc_tag[r] && sel_match(sel, g, tag, tn, nl)) {
            for (unsigned m = 0; m < nl; m++) anc_tag[r][m] = (char)(tag[m] | 32);
            anc_n[r] = nl; anc_d[r] = 1; anc_g[r] = gdep;
        }
    }
}
static void sib_track(const char *tag, unsigned tn, unsigned nl, int close) {   /* 6.86.0: an element opens at depth gdep, or one closed */
    for (unsigned r = 0; r < nhide; r++) {
        const char *sel = hide_sel[r]; unsigned g = gap_of(sel);
        if (sel[g] != '+' && sel[g] != '~') continue;
        if (close) { if (gdep < sib_g[r]) sib_on[r] = 0; }   /* the parent closed */
        else if (sel_match(sel, g, tag, tn, nl)) { sib_on[r] = 1; sib_g[r] = gdep; }
        else if (sel[g] == '+' && sib_g[r] == gdep) sib_on[r] = 0;
    }
}

static const char *fval(unsigned k) { return fields[k].kind == 6 ? area : fields[k].value; }   /* 6.40.0 */
static void field_show(unsigned f);
static void to_text(const char *h, unsigned n) {
    unsigned o = 0, i = 0, skip = 0, space = 1;
    char htag[16]; unsigned hn = 0, hdepth = 0;   /* inside a hidden element: its name, and how deep its own tag is nested */
    nhide = 0; nbold = 0; ncenter = 0; gdep = 0;
    char btag[16]; unsigned bn = 0, bdepth = 0;   /* 6.34.0: the open bold-by-rule element: its name, how deep */
    char ctag[16]; unsigned cn = 0, cdepth = 0;   /* 6.35.0: the open centred element, the same way */
    for (unsigned k = 0; k + 7 < n; k++) if (h[k] == '<' && starts(h + k + 1, "style")) {   /* every <style>'s rules, first */
        unsigned a = k + 6; while (a < n && h[a] != '>') a++;
        unsigned b = ++a; while (b + 7 < n && !(h[b] == '<' && h[b + 1] == '/' && starts(h + b + 2, "style"))) b++;
        css_rules(h + a, b - a); k = b;
    }
    int in_title = 0, link = 0; unsigned tl = 0;
    nlinks = 0; nimg = 0; nforms = nfields = 0; title[0] = 0;
    int in_form = -1, in_select = -1, opt_open = 0; unsigned forms_seen = 0;   /* 6.28.0: inside <select>, and an <option> whose label is being read */
    while (i < n) {
        char c = h[i];
        if (skip) {   /* inside script or style: only the literal closing tag ends it; a '<' in code is not a tag */
            if (c == '<' && i + 1 < n && h[i + 1] == '/' && has_at(h, n, i + 2, skip == 1 ? "script" : "style")) { skip = 0; while (i < n && h[i] != '>') i++; if (!hdepth && gdep) gdep--; }   /* 6.49.0: its open counted */
            i++; continue;
        }
        if (c == '<') {
            unsigned e = i + 1; while (e < n && h[e] != '>') e++;
            const char *tag = h + i + 1; unsigned tn = e - i - 1;
            if (tn >= 3 && tag[0] == '!' && tag[1] == '-' && tag[2] == '-') {   /* a comment: to --> */
                e = i + 4; while (e + 2 < n && !(h[e] == '-' && h[e + 1] == '-' && h[e + 2] == '>')) e++;
                i = e + 3; continue;
            }
            int close = tn && tag[0] == '/'; if (close) { tag++; tn--; }   /* 6.48.2: tn, a page may end on its '<' */
            unsigned nl = 0; while (nl < tn && !is_ws(tag[nl]) && tag[nl] != '/' && tag[nl] != '>') nl++;
            if (hdepth) {   /* inside a hidden element: only its own tag's nesting counts */
                if (nl == hn) { unsigned m = 0; while (m < nl && (tag[m] | 32) == htag[m]) m++; if (m == nl) hdepth += close ? -1u : 1u; }
                if (!close && (is_tag(tag, tn, "script") || is_tag(tag, tn, "style"))) skip = is_tag(tag, tn, "script") ? 1 : 2;
                if (!close && is_tag(tag, tn, "form")) forms_seen++;   /* 26.9.0: a hidden form still has its number on the drawn page */
                i = e + 1; continue;
            }
            static const char *const lone[] = { "img", "input", "br", "hr", "meta", "link", "source", "wbr" };   /* no closing tag to wait for */
            int is_lone = tn && tag[tn - 1] == '/';
            for (unsigned v = 0; v < sizeof lone / sizeof lone[0] && !is_lone; v++) if (is_tag(tag, tn, lone[v])) is_lone = 1;
            if (!close && nl && nl < sizeof htag && tag[0] != '!' && hidden_tag(tag, tn, nl)) {
                if (!is_lone) { for (unsigned m = 0; m < nl; m++) htag[m] = (char)(tag[m] | 32); hn = nl; hdepth = 1; }
                if (is_tag(tag, tn, "form")) forms_seen++;
                sib_track(tag, tn, nl, 0); i = e + 1; continue;   /* a hidden element is still a sibling */
            }
            if (nl && tag[0] != '!') { anc_track(tag, tn, nl, close, is_lone); if (!close) sib_track(tag, tn, nl, 0); if (!is_lone) gdep += close ? (gdep ? -1u : 0) : 1u; if (close) sib_track(tag, tn, nl, 1); }
            if (!close && (is_tag(tag, tn, "a") || is_tag(tag, tn, "span") || is_tag(tag, tn, "button")) && o && text[o - 1] != ' ' && text[o - 1] != '\n') { o = put(text, o, ' '); space = 1; }   /* nav bars space their links with CSS we do not read */
            if (!close && (is_tag(tag, tn, "script") || is_tag(tag, tn, "style"))) skip = is_tag(tag, tn, "script") ? 1 : 2;
            else {
                int heading = tn >= 2 && (tag[0] | 32) == 'h' && tag[1] >= '1' && tag[1] <= '6' && (tn == 2 || tag[2] == ' ' || tag[2] == '\n');
                if (is_tag(tag, tn, "title")) in_title = !close;
                else if (is_tag(tag, tn, "a")) {
                    if (!close) {
                        link = 0;
                        for (unsigned k = 1; k + 5 < tn; k++) if (starts(tag + k, "href=") && (tag[k - 1] == ' ' || tag[k - 1] == '\n' || tag[k - 1] == '\t')) {
                            unsigned s = k + 5; char q = tag[s]; unsigned z;
                            if (q == '"' || q == '\'') { s++; z = s; while (z < tn && tag[z] != q) z++; } else { z = s; while (z < tn && tag[z] != ' ' && tag[z] != '>') z++; }
                            if (nlinks < LINK_PAGE) { resolve(tag + s, z - s, links[nlinks]); if (links[nlinks][0]) link = (int)++nlinks; }
                            break;
                        }
                    } else if (link) {   /* "text [3]" */
                        o = put(text, o, ' '); o = put(text, o, '['); char d[4]; unsigned k = 0, v = (unsigned)link; do d[k++] = (char)('0' + v % 10); while (v /= 10); while (k) o = put(text, o, d[--k]);
                        o = put(text, o, ']'); link = 0; space = 0;
                    }
                }
                else if (is_tag(tag, tn, "form")) {
                    unsigned dom = close ? 0 : forms_seen++;
                    if (close) in_form = -1;
                    else if (nforms >= FORM_MAX) in_form = -1;   /* 26.9.0: past the last kept, its fields join no other form */
                    else {
                        unsigned s, z; forms[nforms].dom = dom;
                        if (attr(tag, tn, "action=", &s, &z) && z > s) resolve(tag + s, z - s, forms[nforms].action); else scopy(forms[nforms].action, cur, slen(cur), URL_MAX);
                        forms[nforms].post = attr(tag, tn, "method=", &s, &z) && is_val(tag, s, z, "post");
                        in_form = (int)nforms++;
                    }
                }
                else if (in_select >= 0 && (is_tag(tag, tn, "option") || is_tag(tag, tn, "select"))) {   /* 6.28.0: the options of a select */
                    unsigned k = (unsigned)in_select, s, z;
                    if (opt_open) {   /* the label read so far is done: trim it, and it is the value too when there was none */
                        unsigned j = fields[k].nopt - 1; char *l = fields[k].opt_l[j]; unsigned ln = slen(l);
                        while (ln && l[ln - 1] == ' ') l[--ln] = 0;
                        if (!fields[k].opt_v[j][0]) scopy(fields[k].opt_v[j], l, ln, sizeof fields[k].opt_v[j]);
                        opt_open = 0;
                    }
                    if (!close && is_tag(tag, tn, "option") && fields[k].nopt < OPT_MAX) {
                        unsigned j = fields[k].nopt++;
                        fields[k].opt_l[j][0] = fields[k].opt_v[j][0] = 0;
                        if (attr(tag, tn, "value=", &s, &z)) scopy(fields[k].opt_v[j], tag + s, z - s, sizeof fields[k].opt_v[j]);
                        if (bare(tag, tn, "selected")) fields[k].sel = (unsigned char)j;
                        opt_open = 1;
                    } else if (close && is_tag(tag, tn, "select")) {   /* "name: Label [N]" */
                        int l = pseudo_link("field:", k);
                        if (o && text[o - 1] != ' ' && text[o - 1] != '\n') o = put(text, o, ' ');
                        for (const char *p = fields[k].name; *p; p++) o = put(text, o, *p);
                        o = put(text, o, ':'); o = put(text, o, ' ');
                        fields[k].at = o;
                        if (fields[k].nopt) for (const char *p = fields[k].opt_l[fields[k].sel]; *p; p++) o = put(text, o, *p);
                        fields[k].len = o - fields[k].at;
                        if (l) o = mark(o, l);
                        in_select = -1; space = 0;
                    }
                }
                else if (!close && in_form >= 0 && is_tag(tag, tn, "select") && nfields < FIELD_MAX) {
                    unsigned s, z;
                    if (attr(tag, tn, "name=", &s, &z) && z > s) {
                        unsigned k = nfields++;
                        fields[k].form = (unsigned)in_form; fields[k].kind = 5; fields[k].nopt = fields[k].sel = 0; fields[k].value[0] = 0;
                        scopy(fields[k].name, tag + s, z - s, sizeof fields[k].name);
                        in_select = (int)k;
                    }
                }
                else if (!close && in_form >= 0 && is_tag(tag, tn, "textarea")) {   /* 6.40.0: "name: text [N]", its text up to </textarea> */
                    unsigned s, z, a = e < n ? e + 1 : n, b = a;   /* 6.48.2: a tag with no '>' ends the page here */
                    while (b + 10 < n && !(h[b] == '<' && h[b + 1] == '/' && starts(h + b + 2, "textarea"))) b++;
                    if (b + 10 >= n) b = n;
                    if (nfields < FIELD_MAX && attr(tag, tn, "name=", &s, &z) && z > s) {
                        int first = 1; for (unsigned g = 0; g < nfields; g++) if (fields[g].kind == 6) first = 0;
                        unsigned k = nfields++;
                        fields[k].form = (unsigned)in_form; fields[k].kind = (unsigned char)(first ? 6 : 0);
                        scopy(fields[k].name, tag + s, z - s, sizeof fields[k].name);
                        while (a < b && (h[a] == '\r' || h[a] == '\n')) a++;   /* the break right after the tag is not text */
                        if (first) scopy(area, h + a, b - a, sizeof area); else scopy(fields[k].value, h + a, b - a, sizeof fields[k].value);
                        for (char *p = first ? area : fields[k].value; *p; p++) if (*p == '\r') *p = ' ';
                        int l = pseudo_link("field:", k);
                        if (o && text[o - 1] != ' ' && text[o - 1] != '\n') o = put(text, o, ' ');
                        for (const char *p = fields[k].name; *p; p++) o = put(text, o, *p);
                        o = put(text, o, ':'); o = put(text, o, ' ');
                        fields[k].at = o; fields[k].len = 0;
                        if (l) o = mark(o, l);
                        unsigned before = tlen; tlen = o; field_show(k); o = tlen; tlen = before;   /* the text, breaks as " / " */
                        space = 0;
                    }
                    while (b < n && h[b] != '>') b++;
                    e = b;   /* past </textarea> */
                }
                else if (!close && in_form >= 0 && is_tag(tag, tn, "input")) {
                    unsigned s, z, ts = 0, tz = 0;
                    int typed = attr(tag, tn, "type=", &ts, &tz);
                    int submit = typed && (is_val(tag, ts, tz, "submit") || is_val(tag, ts, tz, "image"));
                    int hidden = typed && is_val(tag, ts, tz, "hidden"), pw = typed && is_val(tag, ts, tz, "password");
                    int texty = !typed || pw || is_val(tag, ts, tz, "text") || is_val(tag, ts, tz, "search") || is_val(tag, ts, tz, "email") || is_val(tag, ts, tz, "url") || is_val(tag, ts, tz, "tel");
                    int box = typed && is_val(tag, ts, tz, "checkbox"), radio = typed && is_val(tag, ts, tz, "radio");
                    if ((box || radio) && nfields < FIELD_MAX && attr(tag, tn, "name=", &s, &z) && z > s) {   /* 6.28.0: "[x] [N]" or "(o) [N]" */
                        unsigned k = nfields++;
                        fields[k].form = (unsigned)in_form; fields[k].kind = (unsigned char)(box ? 3 : 4); fields[k].on = (unsigned char)bare(tag, tn, "checked");
                        scopy(fields[k].name, tag + s, z - s, sizeof fields[k].name);
                        if (attr(tag, tn, "value=", &s, &z)) scopy(fields[k].value, tag + s, z - s, sizeof fields[k].value); else scopy(fields[k].value, "on", 2, sizeof fields[k].value);
                        int l = pseudo_link("field:", k);
                        if (o && text[o - 1] != ' ' && text[o - 1] != '\n') o = put(text, o, ' ');
                        o = put(text, o, box ? '[' : '('); fields[k].at = o; fields[k].len = 1; o = put(text, o, fields[k].on ? (box ? 'x' : 'o') : ' '); o = put(text, o, box ? ']' : ')');
                        if (l) o = mark(o, l);
                        o = put(text, o, ' '); space = 1;
                    } else if (submit) {
                        int l = pseudo_link("submit:", (unsigned)in_form);
                        if (o && text[o - 1] != ' ' && text[o - 1] != '\n') o = put(text, o, ' ');
                        if (attr(tag, tn, "value=", &s, &z) && z > s) for (unsigned i = s; i < z; i++) o = put(text, o, tag[i]);
                        else for (const char *p = "Submit"; *p; p++) o = put(text, o, *p);
                        if (l) o = mark(o, l);
                        space = 0;
                    } else if ((hidden || texty) && nfields < FIELD_MAX && attr(tag, tn, "name=", &s, &z) && z > s) {
                        unsigned k = nfields++;
                        fields[k].form = (unsigned)in_form; fields[k].kind = (unsigned char)(hidden ? 2 : pw ? 1 : 0);
                        scopy(fields[k].name, tag + s, z - s, sizeof fields[k].name);
                        fields[k].value[0] = 0;
                        if (attr(tag, tn, "value=", &s, &z)) scopy(fields[k].value, tag + s, z - s, sizeof fields[k].value);
                        if (!hidden) {   /* "name: value [N]", a password as stars */
                            int l = pseudo_link("field:", k);
                            if (o && text[o - 1] != ' ' && text[o - 1] != '\n') o = put(text, o, ' ');
                            for (const char *p = fields[k].name; *p; p++) o = put(text, o, *p);
                            o = put(text, o, ':'); o = put(text, o, ' ');
                            fields[k].at = o;
                            if (!fields[k].value[0]) for (int i = 0; i < 8; i++) o = put(text, o, '_');
                            for (const char *p = fields[k].value; *p; p++) o = put(text, o, pw ? '*' : *p);
                            fields[k].len = o - fields[k].at;
                            if (l) o = mark(o, l);
                            space = 0;
                        }
                    }
                }
                else if (in_form >= 0 && is_tag(tag, tn, "button")) {   /* a submit button unless type=button or reset; its text, then [N] */
                    unsigned s, z;
                    if (!close) link = attr(tag, tn, "type=", &s, &z) && (is_val(tag, s, z, "button") || is_val(tag, s, z, "reset")) ? 0 : pseudo_link("submit:", (unsigned)in_form);
                    else if (link) { o = mark(o, link); link = 0; space = 0; }
                }
                else if (!close && is_tag(tag, tn, "img")) {   /* src="..." on a line of its own */
                    for (unsigned k = 1; k + 4 < tn && nimg < IMG_MAX; k++) if (starts(tag + k, "src=") && (tag[k - 1] == ' ' || tag[k - 1] == '\n' || tag[k - 1] == '\t')) {
                        unsigned s = k + 4; char q = tag[s]; unsigned z;
                        if (q == '"' || q == '\'') { s++; z = s; while (z < tn && tag[z] != q) z++; } else { z = s; while (z < tn && tag[z] != ' ' && tag[z] != '\n' && tag[z] != '\t') z++; if (z == tn && z > s && tag[z - 1] == '/') z--; }   /* <img src=x/> */
                        resolve(tag + s, z - s, img_url[nimg]);
                        if (starts(img_url[nimg], "http://") || starts(img_url[nimg], "https://")) {   /* 13.3.1: an <img src="spotify:next"> would press a button just by loading */
                            unsigned same = 0; while (same < nimg && !(slen(img_url[same]) == slen(img_url[nimg]) && starts(img_url[same], img_url[nimg]))) same++;   /* 26.26.0: the same picture twice is fetched once */
                            if (o && text[o - 1] != '\n') o = put(text, o, '\n');
                            o = put(text, o, BR_IMG); o = put(text, o, BR_IMG_NO(same)); o = put(text, o, '\n'); space = 1; if (same == nimg) nimg++;
                        }
                        break;
                    }
                }
                else if (is_tag(tag, tn, "b") || is_tag(tag, tn, "strong")) { if (!in_title) o = put(text, o, close ? BR_PLAIN : BR_BOLD); }
                else if (heading || is_tag(tag, tn, "p") || is_tag(tag, tn, "br") || is_tag(tag, tn, "div") || is_tag(tag, tn, "li") || is_tag(tag, tn, "tr")
                         || is_tag(tag, tn, "ul") || is_tag(tag, tn, "ol") || is_tag(tag, tn, "table") || is_tag(tag, tn, "blockquote") || is_tag(tag, tn, "pre") || is_tag(tag, tn, "hr") || is_tag(tag, tn, "center")) {
                    unsigned lr = o; while (lr && (text[lr - 1] == BR_BOLD || text[lr - 1] == BR_PLAIN || text[lr - 1] == BR_CENTER || text[lr - 1] == BR_LEFT || text[lr - 1] == BR_RIGHT)) lr--;
                    if (lr && text[lr - 1] != '\n') o = put(text, o, '\n');   /* 6.47.0: style marks after a line break are not text, so no blank line for them */
                    if (!close && (heading || is_tag(tag, tn, "p")) && o && text[o - 1] == '\n' && !(o > 1 && text[o - 2] == '\n')) o = put(text, o, '\n');   /* a blank line before */
                    if (!close && is_tag(tag, tn, "li")) { o = put(text, o, '-'); o = put(text, o, ' '); }
                    if (!close && heading) o = put(text, o, tag[1] <= '2' ? BR_BIG : BR_SMALL);   /* 6.13.0: the window draws it as a heading */
                    space = 1;
                }
                if (!in_title && nl && tag[0] != '!' && !is_lone) {   /* 6.34.0: bold from a rule, after the tag's own line break */
                    if (bdepth) {
                        if (nl == bn) { unsigned m = 0; while (m < nl && (tag[m] | 32) == btag[m]) m++; if (m == nl && !(bdepth += close ? -1u : 1u)) o = put(text, o, BR_PLAIN); }
                    } else if (!close && nl < sizeof btag) {
                        int b = desc_rule(2, tag, tn, nl);
                        for (unsigned r = 0; r < nbold && !b; r++) b = sel_match(bold_sel[r], slen(bold_sel[r]), tag, tn, nl);
                        if (b) {
                            for (unsigned m = 0; m < nl; m++) btag[m] = (char)(tag[m] | 32);
                            bn = nl; bdepth = 1; o = put(text, o, BR_BOLD);
                        }
                    }
                    if (cdepth) {   /* 6.35.0: centred until its own tag's nesting closes */
                        if (nl == cn) { unsigned m = 0; while (m < nl && (tag[m] | 32) == ctag[m]) m++; if (m == nl && !(cdepth += close ? -1u : 1u)) o = put(text, o, BR_LEFT); }
                    } else if (!close && nl < sizeof ctag) {
                        unsigned s, z; int mid = is_tag(tag, tn, "center") ? 1 : 0;
                        if (!mid && attr(tag, tn, "align=", &s, &z)) mid = z - s == 6 && starts(tag + s, "center") ? 1 : z - s == 5 && starts(tag + s, "right") ? 2 : 0;
                        if (!mid && attr(tag, tn, "style=", &s, &z)) mid = says_center(tag + s, z - s);
                        for (unsigned r = 0; r < ncenter && !mid; r++) if (sel_match(center_sel[r], slen(center_sel[r]), tag, tn, nl)) mid = center_mode[r];
                        if (!mid) mid = desc_rule(3, tag, tn, nl) ? 1 : desc_rule(4, tag, tn, nl) ? 2 : 0;
                        if (mid) { for (unsigned m = 0; m < nl; m++) ctag[m] = (char)(tag[m] | 32); cn = nl; cdepth = 1; o = put(text, o, mid == 2 ? BR_RIGHT : BR_CENTER); }
                    }
                }
            }
            i = e + 1; continue;
        }
        if (hdepth) { i++; continue; }   /* a hidden element's own text */
        if (in_select >= 0) {   /* 6.28.0: an option's label, not page text */
            if (opt_open) {
                unsigned k = (unsigned)in_select, j = fields[k].nopt - 1, ln = slen(fields[k].opt_l[j]);
                char ch = c == '\n' || c == '\t' || c == '\r' ? ' ' : c;
                if (ch == '&') { char d; unsigned kk = entity(h + i + 1, n - i - 1, &d); if (kk) { ch = d; i += kk; } }
                if (ln + 1 < sizeof fields[k].opt_l[j] && !(ch == ' ' && (!ln || fields[k].opt_l[j][ln - 1] == ' '))) { fields[k].opt_l[j][ln] = ch; fields[k].opt_l[j][ln + 1] = 0; }
            }
            i++; continue;
        }
        if (c == '&') { char d; unsigned k = entity(h + i + 1, n - i - 1, &d); if (k) { c = d; i += k; } }
        i++;
        if ((unsigned char)c >= 0x80) {   /* 6.8.0: one UTF-8 character as one byte, its common punctuation in ASCII, anything else '?' */
            unsigned b = (unsigned char)c, cp, len = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1;
            if (b < 0xC0) continue;   /* a stray continuation byte */
            cp = b & (0x3Fu >> len);
            while (len-- && i < n && ((unsigned char)h[i] & 0xC0) == 0x80) cp = cp << 6 | ((unsigned char)h[i++] & 0x3F);
            c = cp == 0x2018 || cp == 0x2019 || cp == 0x2032 ? '\'' : cp == 0x201C || cp == 0x201D || cp == 0x2033 ? '"'
              : cp == 0x2010 || cp == 0x2011 || cp == 0x2013 || cp == 0x2014 || cp == 0x2212 ? '-' : cp == 0x2022 || cp == 0xB7 ? '*'
              : cp == 0x2026 ? '.' : cp == 0xA0 || cp == 0x2009 || cp == 0x202F ? ' ' : '?';   /* ponytail: one byte out, so an ellipsis is one dot */
        }
        int ws = c == ' ' || c == '\n' || c == '\r' || c == '\t';
        if (in_title) { if (ws) c = ' '; if (tl < 60 && !(ws && (!tl || title[tl - 1] == ' '))) { title[tl++] = c; title[tl] = 0; } continue; }
        if (ws) { if (!space) { o = put(text, o, ' '); space = 1; } continue; }
        o = put(text, o, (c >= 32 && c < 127) ? c : '?'); space = 0;
    }
    while (o && (text[o - 1] == ' ' || text[o - 1] == '\n')) o--;
    while (tl && title[tl - 1] == ' ') title[--tl] = 0;
    tlen = o; nline = 0;
    for (i = 0; i < o; i++) if (text[i] == '\n') nline++;
    if (o) nline++;
}

static unsigned line_start(unsigned k) {   /* the offset of line k */
    unsigned i = 0; for (; k && i < tlen; i++) if (text[i] == '\n') k--;
    return i;
}
/* 6.31.0: a field's change shows on the page at once: what the page text shows of it is swapped for its new state
   ([x], (o), the picked option, the typed text or its stars), and the fields after it move along. */
static void field_show(unsigned f) {
    char now[64]; unsigned n = 0;
    if (fields[f].kind == 3) now[n++] = fields[f].on ? 'x' : ' ';
    else if (fields[f].kind == 4) now[n++] = fields[f].on ? 'o' : ' ';
    else if (fields[f].kind == 5) { if (fields[f].nopt) for (const char *p = fields[f].opt_l[fields[f].sel]; *p; p++) now[n++] = *p; }
    else if (fields[f].kind == 2) return;
    else if (!fval(f)[0]) while (n < 8) now[n++] = '_';
    else for (const char *p = fval(f); *p && n + 3 < sizeof now; p++) {
        if (*p != '\n') { now[n++] = fields[f].kind == 1 ? '*' : *p; continue; }
        now[n++] = ' '; now[n++] = '/'; now[n++] = ' ';
    }
    unsigned at = fields[f].at, old = fields[f].len;
    if (at + old > tlen || tlen - old + n >= TEXT_MAX) return;   /* a page cut short at TEXT_MAX: leave it */
    unsigned tail = tlen - at - old;
    __builtin_memmove(text + at + n, text + at + old, tail);
    for (unsigned i = 0; i < n; i++) text[at + i] = now[i];
    tlen = tlen - old + n; text[tlen] = 0;
    for (unsigned g = 0; g < nfields; g++) if (g != f && fields[g].at > at) fields[g].at = fields[g].at - old + n;
    fields[f].len = n;
}
/* Prints lines [from, from+count) and the status line, and leaves the view at from. */
static void show_lines(unsigned from, unsigned count) {
    if (!cur[0]) { kputs("browser: no page, browse URL first\n"); return; }
    if (from >= nline) from = nline ? nline - 1 : 0;
    view = from;
    unsigned i = line_start(from), k = from;
    for (; k < from + count && i <= tlen && k < nline; k++) {
        unsigned e = i; while (e < tlen && text[e] != '\n') e++;
        static char plain[TEXT_MAX]; unsigned m = 0;   /* the line without its style marks */
        for (unsigned j = i; j < e; j++) if ((unsigned char)text[j] >= 0x20) plain[m++] = text[j];
        if (!m) kputs("\n"); else say_wrapped("", plain, m);
        i = e + 1;
    }
    char st[URL_MAX + 40]; unsigned o = 0;
    for (const char *p = cur; *p; p++) st[o++] = *p;
    for (const char *p = "  line "; *p; p++) st[o++] = *p;
    unsigned v = from + 1; char d[10]; unsigned z = 0; do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) st[o++] = d[--z];
    for (const char *p = " of "; *p; p++) st[o++] = *p;
    v = nline; do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) st[o++] = d[--z];
    say_wrapped("browser: ", st, o);
}

/* 6.12.0: real pages. HTTP/1.1 replies may come chunked and gzipped (the request asks for gzip: most pages shrink four
   to ten times). Keep-alive waits: net.c holds one connection, so there is nothing to keep it alive for yet. */
static int header_has(const char *raw, unsigned h, const char *name, const char *val) {   /* name: ...val... in raw[0..h) */
    for (unsigned i = 0; i < h; i++) {
        if ((i && raw[i - 1] != '\n') || !starts(raw + i, name)) continue;
        for (unsigned e = i + slen(name); e < h && raw[e] != '\r' && raw[e] != '\n'; e++) if (starts(raw + e, val)) return 1;
    }
    return 0;
}
static unsigned content_length(const char *raw, unsigned h) {   /* Content-Length: N in raw[0..h), 0 when absent */
    for (unsigned i = 0; i < h; i++) {
        if ((i && raw[i - 1] != '\n') || !starts(raw + i, "content-length:")) continue;
        unsigned e = i + 15, v = 0; while (e < h && raw[e] == ' ') e++;
        for (; e < h && raw[e] >= '0' && raw[e] <= '9' && v < 100000000u; e++) v = v * 10 + (unsigned)(raw[e] - '0');
        return v;
    }
    return 0;
}
/* Transfer-Encoding: chunked, undone in place: the hex size lines go and the chunks close up. The new length, or -1 when
   a size line is not hex or a chunk runs past what arrived. */
static int dechunk(char *b, unsigned n) {
    unsigned r = 0, w = 0;
    for (;;) {
        unsigned size = 0, digits = 0;
        for (; r < n; r++, digits++) {
            char c = (char)(b[r] | 32);
            unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10) : 16;
            if (d == 16) break;
            if (size >> 27) return -1;
            size = size * 16 + d;
        }
        if (!digits) return -1;
        while (r < n && b[r] != '\n') r++;   /* chunk extensions, then the line end */
        if (r++ >= n) return -1;
        if (!size) return (int)w;             /* the last chunk; trailers are not read */
        if (size > n - r) return -1;
        for (unsigned i = 0; i < size; i++) b[w++] = b[r++];
        if (r < n && b[r] == '\r') r++;
        if (r < n && b[r] == '\n') r++;
    }
}
/* Content-Encoding: gzip (RFC 1952): past the header, the deflate stream inflates into a buffer the size the trailer
   names. The page and its length in *n, or 0 with the reason printed. ponytail: the CRC-32 is not checked; inflate_raw
   already refuses a stream that does not come out at exactly that size. */
static char *gunzip(const unsigned char *g, unsigned *n) {
    unsigned len = *n, p = 10, size;
    char *out;
    if (len < 18 || g[0] != 0x1f || g[1] != 0x8b || g[2] != 8) goto bad;
    if (g[3] & 4) p += 2 + (g[10] | (unsigned)g[11] << 8);                 /* FEXTRA */
    if (g[3] & 8) { while (p < len && g[p]) p++; p++; }                     /* FNAME */
    if (g[3] & 16) { while (p < len && g[p]) p++; p++; }                    /* FCOMMENT */
    if (g[3] & 2) p += 2;                                                   /* FHCRC */
    if (p + 8 > len) goto bad;
    size = g[len - 4] | (unsigned)g[len - 3] << 8 | (unsigned)g[len - 2] << 16 | (unsigned)g[len - 1] << 24;
    /* 7.5.4: deflate grows at most 1032 times, so a bigger size means these last four bytes are not the trailer: the reply
       stopped early (the board read Wikipedia's that way and called it too big). */
    if ((unsigned long)size > (unsigned long)len * 1032) { kputs("browser: reply cut short, "); kdec(len); kputs(" bytes came\n"); return 0; }
    if (size > PAGE_MAX) { kputs("browser: page too big\n"); return 0; }
    if (!(out = kmalloc(size + 1))) { kputs("browser: out of memory\n"); return 0; }
    if (inflate_raw(g + p, len - 8 - p, (unsigned char *)out, size) != 0) goto bad;
    out[size] = 0; *n = size;
    return out;
bad:
    kputs("browser: gzip reply is damaged\n");
    return 0;
}
/* The page out of a raw reply: past the headers, chunks joined, gzip undone. 0 when it could not be read. */
static char *page_body(char *raw, unsigned got, unsigned *n) {
    int b = http_body_start(raw, got); if (b < 0) b = 0;
    char *body = raw + b; int len = (int)got - b;
    if (b && header_has(raw, (unsigned)b, "transfer-encoding:", "chunked") && (len = dechunk(body, (unsigned)len)) < 0) {
        kputs("browser: chunked reply cut short\n"); return 0;
    }
    body[len] = 0; *n = (unsigned)len;
    unsigned want = b ? content_length(raw, (unsigned)b) : 0;   /* 7.5.4: fewer bytes than the server promised is a cut, not a page */
    if (want && (unsigned)len < want) { kputs("browser: reply cut short, "); kdec((unsigned)len); kputs(" of "); kdec(want); kputs(" bytes\n"); return 0; }
    if (b && header_has(raw, (unsigned)b, "content-encoding:", "gzip")) body = gunzip((const unsigned char *)body, n);
    if (body) { kputs("browser: body "); kdec(*n); kputs(" bytes\n"); }
    return body;
}

/* 6.14.0: the page's images, after its text: each fetched like a page (quietly), decoded (PNG or baseline JPEG) and scaled
   to fit IMG_W x IMG_H. One line each on the log: "browser: image N WxH" or "browser: image N failed". */
static void sink(const char *s) { (void)s; }
static int jpeg_size(const unsigned char *d, unsigned n, unsigned *w, unsigned *h) {   /* the frame's size off its SOF marker */
    for (unsigned i = 2; i + 9 < n;) {
        if (d[i] != 0xFF) return 0;
        unsigned m = d[i + 1], len = (unsigned)d[i + 2] << 8 | d[i + 3];
        if (m >= 0xC0 && m <= 0xC3) { *h = (unsigned)d[i + 5] << 8 | d[i + 6]; *w = (unsigned)d[i + 7] << 8 | d[i + 8]; return *w && *h; }
        i += 2 + len;
    }
    return 0;
}
static void fit(unsigned sw, unsigned sh, unsigned *dw, unsigned *dh) {   /* scaled down to fit, aspect kept, never up */
    *dw = sw; *dh = sh;
    if (*dw > IMG_W) { *dh = *dh * IMG_W / *dw; *dw = IMG_W; }
    if (*dh > IMG_H) { *dw = *dw * IMG_H / *dh; *dh = IMG_H; }
    if (!*dw) *dw = 1;
    if (!*dh) *dh = 1;
}
static unsigned *keep_image(unsigned k, unsigned sw, unsigned sh) {   /* its size on the page, and room for it in the pool: an even share of it, smaller where that asks for it */
    unsigned share = IMG_POOL / (nimg > 16 ? nimg : 16), dw, dh; fit(sw, sh, &dw, &dh); img_fw[k] = dw; img_fh[k] = dh;
    while (dw * dh > share) { dw -= dw / 16 + 1; dh = dw * img_fh[k] / img_fw[k]; if (!dh) dh = 1; }
    if (!dw || dw * dh > IMG_POOL - img_used) return 0;
    img_at[k] = img_used; img_used += dw * dh; img_w[k] = dw; img_h[k] = dh; return img_pool + img_at[k];
}
static int decode_image(unsigned k, const unsigned char *d, unsigned n) {   /* 1 with it in the pool */
    unsigned sw, sh, ch = 4, *o; unsigned char *px;
    if (n > 3 && d[0] == 0xFF && d[1] == 0xD8) {
        if (!jpeg_size(d, n, &sw, &sh) || !(o = keep_image(k, sw, sh))) return 0;
        if (jpeg_decode_scaled32(d, n, o, img_w[k], img_h[k], &sw, &sh) != 0) { img_w[k] = img_h[k] = 0; return 0; }
        for (unsigned i = 0; i < img_w[k] * img_h[k]; i++) o[i] &= 0xFFFFFF;
        return 1;
    }
    unsigned dw = 1, dh; if (webp_size(d, n, &sw, &sh)) fit(sw, sh, &dw, &dh); else sw = 0;   /* 28.1.0: shrunk most of the way as it is decoded: whole, a 1920 x 1080 one is 8 MiB, and a page with scripts has less than that left on a full-size screen */
    if (sw ? webp_decode_by(d, n, sw / dw, &px, &sw, &sh) != 0 : png_decode(d, n, &px, &sw, &sh, &ch) != 0) return 0;
    if (!(o = keep_image(k, sw, sh))) return 0;
    paint_shrink(px, (int)ch, (int)sw, (int)sh, o, (int)img_w[k], (int)img_h[k]);
    return 1;
}
unsigned int ticks(void);   /* ip.c, 100 a second */

unsigned int ticks(void);   /* ip.c, 100 a second */
/* 6.86.0: the images come after the page shows, one each pass of the desktop loop (browser_image_tick), so the window
   answers between them instead of blocking until all are in. A page's images get 60 s in all (5 s while they blocked, 20 s while there were sixteen at most). */
#define IMG_TICKS 6000
static unsigned img_next, img_t0;   /* the next image to fetch, and when its page came */
void uart_puts(const char *s); extern int con_quiet;
static void img_log(const char *s) { con_quiet = 1; uart_puts(s); }   /* a pass has no Terminal line to print on: the UART only */
int browser_images_pending(void) { return img_next < nimg; }
/* 7.6.0: the reply buffer as big as the heap allows, RAW_MAX down to 256 KiB. A flat RAW_MAX needs 4 MiB free in one
   piece; with the desktop holding much of the heap (the magnified dock keeps a copy of its band) a 19 KB page said out of
   memory on the board. */
static char *raw_alloc(unsigned *cap) {
    for (unsigned c = RAW_MAX; c >= (256u << 10); c >>= 1) { char *r = kmalloc(c); if (r) { *cap = c; return r; } }
    *cap = 0; return 0;
}
int browser_image_tick(void) {   /* 0 nothing to do, 1 an image was tried, 2 it was the page's last */
    if (img_next >= nimg) return 0;
    unsigned k = img_next++;
    void (*was)(const char *) = cmd_out; cmd_out = img_log;
    img_w[k] = img_h[k] = 0;
    unsigned long mark = heap_mark();
    int late = ticks() - img_t0 > IMG_TICKS;
    unsigned cap = 0; char *raw = late ? 0 : raw_alloc(&cap);
    if (!raw) { kputs("browser: image "); kdec(k + 1); kputs(late ? " skipped, too slow\n" : " failed, out of memory\n"); }
    else {
        char page[URL_MAX]; scopy(page, cur, slen(cur), URL_MAX);   /* fetch moves cur to the image's address */
        cmd_out = sink; page_url = page;
        unsigned n = 0; char *body = 0;
        int got = fetch(img_url[k], raw, cap);
        if (got > 0 && http_status_of(raw, (unsigned)got) == 200) body = page_body(raw, (unsigned)got, &n);
        cmd_out = img_log;
        if (body && body >= raw && body < raw + cap) heap_release((unsigned long)(body + n + 1));   /* 28.1.0: the reply's empty end goes back first. With all 6 MiB of it held there can be under 2 left to decode in */
        int ok = body && decode_image(k, (const unsigned char *)body, n);
        scopy(cur, page, slen(page), URL_MAX); page_url = 0;
        kputs("browser: image "); kdec(k + 1);
        if (ok) { kputs(" "); kdec(img_w[k]); kputs("x"); kdec(img_h[k]); kputs("\n"); } else kputs(" failed\n");
    }
    heap_release(mark);
    cmd_out = was;
    return img_next == nimg ? 2 : 1;
}

/* 6.17.0: downloads. A reply that is not text (an image, a zip, a PDF) is saved where an app's files live, not shown,
   and `fetch URL` saves any reply. The name is the address's last part as an 8.3 name, DOWNLOAD.BIN when nothing is left. */
static int want_file;   /* the next show() saves its reply whatever it is */
/* 6.23.1: a download goes in a DOWNLOAD folder (~/DOWNLOAD, or JT/DOWNLOAD with no accounts) and never over a file
   that is there. Saved beside the system's own files, a page could have written JT/WIFI.TXT (the Pi would join the
   page's network at its next start), USERS.TXT, SUDOERS.TXT or a keychain by naming its link after one. A name that is
   taken becomes NAME~1 to NAME~9; then it is refused. 1 with the name used in saved, -3 all taken, else 0 or less. */
int home_expand(const char *in, char *out, unsigned cap); int home_op(int op, const char *path, const void *data, unsigned len);
int home_walk(char *path, int keep, char **leaf); void home_back(void);
int fat_read_at(const char *name, unsigned int off, void *buf, unsigned int len);
static int dl_exists(const char *path) {
    char walk[96], *leaf; unsigned n = slen(path);
    if (n >= sizeof walk) return 1;
    for (unsigned i = 0; i <= n; i++) walk[i] = path[i];
    if (home_walk(walk, 1, &leaf) != 1) return 0;
    char c; int r = fat_read_at(leaf, 0, &c, 1);
    home_back();
    return r >= 0;
}
int store_from_page(const char *url, const char *img, unsigned il);   /* store.c */
static int dl_save(const char *name, const void *d, unsigned n, char saved[13]) {
    char dir[96]; unsigned dn;
    if (home_active()) { if (home_expand("~/DOWNLOAD", dir, sizeof dir) <= 0) return 0; }
    else scopy(dir, "JT/DOWNLOAD", 11, sizeof dir);
    home_op(2, dir, 0, 0);   /* the folder, made when missing (an error when it is there) */
    dn = slen(dir);
    unsigned dot = 0; while (name[dot] && name[dot] != '.') dot++;
    for (unsigned k = 0; k < 10; k++) {
        char nm[13]; unsigned o = 0;
        if (!k) { scopy(nm, name, slen(name), sizeof nm); }
        else {   /* the base cut to six, then ~k, then the extension */
            for (unsigned i = 0; i < dot && i < 6; i++) nm[o++] = name[i];
            nm[o++] = '~'; nm[o++] = (char)('0' + k);
            for (unsigned i = dot; name[i] && o < 12; i++) nm[o++] = name[i];
            nm[o] = 0;
        }
        char path[112]; scopy(path, dir, dn, sizeof path); path[dn] = '/'; scopy(path + dn + 1, nm, slen(nm), sizeof path - dn - 1);
        if (dl_exists(path)) continue;
        int r = home_op(0, path, d, n);
        if (r == 1) scopy(saved, nm, slen(nm), 13);
        return r;
    }
    return -3;
}
static void file_name(const char *url, char out[13]) {
    const char *p = url, *seg = url;
    for (; *p && *p != '?' && *p != '#'; p++) if (*p == '/') seg = p + 1;
    const char *dot = 0; for (const char *q = seg; q < p; q++) if (*q == '.') dot = q;
    unsigned o = 0;
    for (const char *q = seg; q < (dot ? dot : p) && o < 8; q++) {
        char c = *q; if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') out[o++] = c;
    }
    if (!o) for (const char *w = "DOWNLOAD"; *w; w++) out[o++] = *w;
    unsigned e0 = o; out[o++] = '.';
    for (const char *q = dot ? dot + 1 : p; q < p && o < e0 + 4; q++) {
        char c = *q; if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out[o++] = c;
    }
    if (o == e0 + 1) for (const char *w = "BIN"; *w; w++) out[o++] = *w;
    out[o] = 0;
}

/* 6.27.0: history you can search. Every page that loads goes to the top of HISTWORD.TXT where an app's files live (the
   home folder, else JT/): one line each, "count\turl\ttitle\twords", the words being the page's first 300 characters of
   text, lower case, in one line. The same address again moves up and counts one more; 40 pages at most. `history` lists
   the newest, `history WORDS` the pages holding every word (in the title, address or words), `history top` the most
   visited, `history clear` empties it. */
#define HW_FILE "HISTWORD.TXT"
#define HW_MAX 40
#define HW_CAP (HW_MAX * 900)
static char hw_buf[HW_CAP], hw_new[HW_CAP];
int sd_ready(void); int sd_enter_jt(int make); int fat_read_file(const char *name, void *buf, unsigned bufsize); void fat_cwd_set(unsigned int cluster); int fat_chdir(const char *name);
static int here_read(const char *name, char *buf, unsigned cap) {   /* name, where an app's files live, into buf: its length, 0 when there is none */
    int got = -1; char path[96], *leaf;
    if (!sd_ready() || !sd_enter_jt(0)) return 0;
    if (home_active()) {
        char tilde[24] = "~/"; scopy(tilde + 2, name, slen(name), sizeof tilde - 2);
        if (home_expand(tilde, path, sizeof path) > 0 && home_walk(path, 1, &leaf) == 1) { got = fat_read_file(leaf, buf, cap - 1); home_back(); }
        fat_cwd_set(0);
    } else { got = fat_read_file(name, buf, cap - 1); fat_chdir(".."); }
    if (got < 0) got = 0;
    buf[got] = 0;
    return got;
}
static int hw_read(void) { return here_read(HW_FILE, hw_buf, HW_CAP); }
static int hw_save(const char *d, unsigned n) { return save_here(HW_FILE, d, n); }
static unsigned hw_field(const char *l, unsigned ln, unsigned k, const char **f) {   /* field k of a line: its length */
    unsigned i = 0; for (unsigned t = 0; t < k; t++) { while (i < ln && l[i] != '\t') i++; if (i < ln) i++; }
    unsigned e = i; while (e < ln && l[e] != '\t') e++;
    *f = l + i; return e - i;
}
static void hist_add(void) {
    if (!cur[0] || starts(cur, "mail:") || starts(cur, "spotify:")) return;   /* a mail message is not a page you visited; a spotify: press is an action (13.3.1) */
    int got = hw_read(); unsigned o = 0, count = 1, kept = 1;
    for (unsigned i = 0; i < (unsigned)got;) {   /* this address's old line: its count, and it is dropped */
        unsigned e = i; while (e < (unsigned)got && hw_buf[e] != '\n') e++;
        const char *u; unsigned un = hw_field(hw_buf + i, e - i, 1, &u);
        if (un == slen(cur)) { unsigned m = 0; while (m < un && u[m] == cur[m]) m++; if (m == un) { unsigned c = 0; for (unsigned k = i; k < e && hw_buf[k] >= '0' && hw_buf[k] <= '9'; k++) c = c * 10 + (unsigned)(hw_buf[k] - '0'); count = c + 1; } }
        i = e + 1;
    }
    char d[10]; unsigned z = 0, v = count; do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) hw_new[o++] = d[--z];
    hw_new[o++] = '\t'; for (const char *p = cur; *p; p++) hw_new[o++] = *p;
    hw_new[o++] = '\t'; for (const char *p = title; *p && o < 512; p++) hw_new[o++] = *p == '\t' ? ' ' : *p;
    hw_new[o++] = '\t';
    for (unsigned i = 0, w = 0, sp = 1; i < tlen && w < 300; i++) {   /* the words: printable, lower case, one space between */
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == ' ') { if (!sp) { hw_new[o++] = ' '; w++; sp = 1; } continue; }
        hw_new[o++] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); w++; sp = 0;
    }
    hw_new[o++] = '\n';
    for (unsigned i = 0; i < (unsigned)got && kept < HW_MAX;) {   /* the rest, newest first, without this address */
        unsigned e = i; while (e < (unsigned)got && hw_buf[e] != '\n') e++;
        const char *u; unsigned un = hw_field(hw_buf + i, e - i, 1, &u);
        int same_url = un == slen(cur); for (unsigned m = 0; same_url && m < un; m++) if (u[m] != cur[m]) same_url = 0;
        if (!same_url && e > i && o + (e - i) + 1 < HW_CAP) { for (unsigned k = i; k <= e && k < (unsigned)got; k++) hw_new[o++] = hw_buf[k]; if (hw_new[o - 1] != '\n') hw_new[o++] = '\n'; kept++; }
        i = e + 1;
    }
    hw_save(hw_new, o);
}
static int hw_has(const char *l, unsigned ln, const char *w, unsigned wn) {   /* w, any case, anywhere in the line */
    for (unsigned i = 0; i + wn <= ln; i++) { unsigned k = 0; while (k < wn && (l[i + k] | 32) == (w[k] | 32)) k++; if (k == wn) return 1; }
    return 0;
}
static void hist_line(unsigned n, const char *l, unsigned ln) {   /* "N  title  url" */
    const char *t, *u; unsigned tn = hw_field(l, ln, 2, &t), un = hw_field(l, ln, 1, &u);
    char b[URL_MAX + 120]; unsigned o = 0; char d[4]; unsigned z = 0, v = n;
    do d[z++] = (char)('0' + v % 10); while (v /= 10); while (z) b[o++] = d[--z];
    b[o++] = ' '; b[o++] = ' ';
    for (unsigned i = 0; i < tn && i < 80; i++) b[o++] = t[i];
    if (tn) { b[o++] = ' '; b[o++] = ' '; }
    for (unsigned i = 0; i < un && o < sizeof b - 1; i++) b[o++] = u[i];
    say_wrapped("", b, o);
}
static unsigned hw_count(unsigned i, unsigned e) { unsigned c = 0; while (i < e && hw_buf[i] >= '0' && hw_buf[i] <= '9') c = c * 10 + (unsigned)(hw_buf[i++] - '0'); return c; }
static unsigned hw_nth_top(unsigned got, unsigned r, unsigned *bi, unsigned *be) {   /* the line ranked r by visits (ties: newest first); its count, 0 when none */
    for (unsigned i = 0; i < got;) {
        unsigned e = i; while (e < got && hw_buf[e] != '\n') e++;
        unsigned c = hw_count(i, e), rank = 0;
        for (unsigned j = 0; j < got && c;) {
            unsigned f = j; while (f < got && hw_buf[f] != '\n') f++;
            unsigned d = hw_count(j, f);
            if (d > c || (d == c && j < i)) rank++;
            j = f + 1;
        }
        if (c && rank == r) { *bi = i; *be = e; return c; }
        i = e + 1;
    }
    return 0;
}
/* 6.37.0: Top Sites for Blackcomb's start page: the r-th most visited page that has been visited twice or more. */
int browser_top_site(unsigned r, char *url, unsigned um, char *ttl, unsigned tm) {
    unsigned bi, be, got = (unsigned)hw_read();
    if (hw_nth_top(got, r, &bi, &be) < 2) return 0;
    const char *u, *t; unsigned un = hw_field(hw_buf + bi, be - bi, 1, &u), tn = hw_field(hw_buf + bi, be - bi, 2, &t);
    scopy(url, u, un, um); scopy(ttl, t, tn, tm);
    return 1;
}
static int hw_words(const char *l, unsigned ln, const char *q, unsigned n) {   /* every word of q is in the line, any case */
    for (unsigned a = 0; a < n;) {
        while (a < n && q[a] == ' ') a++;
        unsigned b = a; while (b < n && q[b] != ' ') b++;
        if (b > a && !hw_has(l, ln, q + a, b - a)) return 0;
        a = b;
    }
    return 1;
}
/* 6.38.0: Blackcomb's address bar searches history as you type: the r-th page, newest first, holding every typed word in
   its title, address or words. r 0 reads the file afresh. ponytail: one card read a keystroke; cache it if the Pi lags. */
int browser_history_match(const char *q, unsigned r, char *url, unsigned um, char *ttl, unsigned tm) {
    static unsigned got;
    if (!r) got = (unsigned)hw_read();
    unsigned n = slen(q);
    for (unsigned i = 0; i < got;) {
        unsigned e = i; while (e < got && hw_buf[e] != '\n') e++;
        if (e > i && hw_words(hw_buf + i, e - i, q, n) && !r--) {
            const char *u, *t; unsigned un = hw_field(hw_buf + i, e - i, 1, &u), tn = hw_field(hw_buf + i, e - i, 2, &t);
            scopy(url, u, un, um); scopy(ttl, t, tn, tm);
            return 1;
        }
        i = e + 1;
    }
    return 0;
}
static void history_command(const char *q, unsigned n) {   /* q is what follows "history" */
    while (n && *q == ' ') { q++; n--; }
    if (n == 5 && starts(q, "clear")) { kputs(hw_save("", 0) ? "browser: history cleared\n" : "browser: no card to clear it on\n"); return; }
    int got = hw_read(); unsigned shown = 0;
    if (n == 3 && starts(q, "top")) {   /* the five most visited, most first */
        unsigned bi, be;
        for (unsigned r = 0; r < 5 && hw_nth_top((unsigned)got, r, &bi, &be); r++) hist_line(++shown, hw_buf + bi, be - bi);
    } else {
        for (unsigned i = 0; i < (unsigned)got && shown < 10;) {
            unsigned e = i; while (e < (unsigned)got && hw_buf[e] != '\n') e++;
            if (e > i && hw_words(hw_buf + i, e - i, q, n)) hist_line(++shown, hw_buf + i, e - i);
            i = e + 1;
        }
    }
    kputs("browser: "); kdec(shown); kputs(shown == 1 ? " page\n" : " pages\n");
}

int limits_web_ok(void);   /* limits.c (12.0): parental controls' web=0 */
static void show(const char *url, int push) {
    if (!limits_web_ok()) { kputs("browser: the web is off for this account\n"); return; }
    unsigned long mark = heap_mark();
    unsigned cap; char *raw = raw_alloc(&cap);
    if (!raw) { kputs("browser: out of memory\n"); heap_release(mark); return; }
    if (!net_get_gateway()) { kputs("browser: no network\n"); heap_release(mark); return; }
    kputs("browser: fetching\n");
    unsigned dns_was = net_dns_wait_ticks, connect_was = net_connect_wait_ticks;
    net_dns_wait_ticks = DNS_TICKS; net_connect_wait_ticks = CONNECT_TICKS;
    char was[URL_MAX]; scopy(was, cur, slen(cur), URL_MAX);
    int got = fetch(url, raw, cap);
    net_dns_wait_ticks = dns_was; net_connect_wait_ticks = connect_was;
    unsigned blen = 0;
    char *body = got > 0 ? page_body(raw, (unsigned)got, &blen) : 0;
    int hb = got > 0 ? http_body_start(raw, (unsigned)got) : -1;
    if (body && (want_file || (hb > 0 && header_has(raw, (unsigned)hb, "content-type:", "/") && !header_has(raw, (unsigned)hb, "content-type:", "text/") && !header_has(raw, (unsigned)hb, "content-type:", "html")))) {   /* xhtml is a page too */
        char name[13]; file_name(cur, name);
        int st = http_status_of(raw, (unsigned)got);
        if (st == 200 && store_from_page(cur, body, blen)) ;   /* 13.4.0: a signed app installs, an unsigned one is dropped */
        else if (st != 200) { kputs("browser: not saved, the server said "); kdec((unsigned)st); kputs("\n"); }
        else {
            char saved[13]; int r = dl_save(name, body, blen, saved);
            if (r == 1) { kputs("browser: saved "); kputs(saved); kputs(", "); kdec(blen); kputs(home_active() ? " bytes in your DOWNLOAD folder\n" : " bytes in JT/DOWNLOAD\n"); }
            else kputs(r == -3 ? "browser: not saved, ten files already have that name\n" : "browser: could not save the file\n");
        }
        scopy(cur, was, slen(was), URL_MAX);   /* the page on screen stays */
        want_file = 0; heap_release(mark); return;
    }
    want_file = 0;
    if (body) {
        char *js; unsigned jn;
        if (web_scripts(cur, body, blen, &js, &jn)) { body = js; blen = jn; }   /* 26.2.0: the page its scripts leave (qjs at EL0) */
        to_text(body, blen);
        web_load(body, blen);   /* 26.0.0: the window draws it with the engine */
        img_used = 0; for (unsigned k = 0; k < IMG_MAX; k++) img_w[k] = img_h[k] = 0;   /* 6.86.0: none drawn until browser_image_tick has it */
        img_next = starts(cur, "mail:") ? nimg : 0; img_t0 = ticks();   /* a mail message's remote images (trackers) are never fetched */
        if (push) {   /* a new page: it follows the one on screen, anything after that is forgotten */
            if (hn && hi + 1 < hn) hn = hi + 1;
            if (hn == HIST_MAX) { for (unsigned k = 1; k < HIST_MAX; k++) scopy(hist[k - 1], hist[k], slen(hist[k]), URL_MAX); hn--; }
            if (starts(cur, "spotify:")) scopy(hist[hn], "spotify:", 8, URL_MAX); else scopy(hist[hn], cur, slen(cur), URL_MAX);   /* 13.3.1: a press is not kept to replay */
            hi = hn++;
        }
        loads++;
        hist_add();   /* 6.27.0 */
        say_wrapped("browser: ", title[0] ? title : cur, slen(title[0] ? title : cur));
        show_lines(0, PAGE_LINES);
        kputs("links: "); kdec(nlinks); kputs(nlinks ? ", open N follows one\n" : "\n");
    } else scopy(cur, was, slen(was), URL_MAX);   /* the old page stays */
    heap_release(mark);
}

static unsigned number(const char *q, unsigned n, unsigned s, unsigned *end) {
    unsigned k = 0; while (s < n && q[s] >= '0' && q[s] <= '9') k = k * 10 + (unsigned)(q[s++] - '0');
    *end = s; return k;
}
static int word(const char *q, unsigned n, const char *w) { unsigned k = slen(w); return n == k && starts(q, w); }

/* 6.15.0: a form's named fields as name=value&..., percent-encoded, into out; then GET action?query or POST it. */
static unsigned urlenc(char *out, unsigned o, unsigned max, const char *v) {
    static const char hex[] = "0123456789ABCDEF";
    for (; *v && o + 3 < max; v++) {
        unsigned char c = (unsigned char)*v;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') out[o++] = (char)c;
        else if (c == ' ') out[o++] = '+';
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
    }
    return o;
}
static void submit(unsigned f) {
    static char query[1024]; unsigned o = 0;
    if (starts(forms[f].action, "mail:")) {   /* 6.29.0: Send and Reply on a mail page go to mail.c, not to a server */
        /* 30.4.0: and only from Mail's own pages. A web page could name mail:send as its form's action, and its button then sent its words from
           this person's address. A message may hold a form too, so it can only be answered: everything else is the inbox's. */
        if (!starts(cur, "mail:") || (cur[5] && !starts(forms[f].action, "mail:reply:"))) { cmd_out("browse: only the inbox sends mail, nothing was sent\n"); return; }
        const char *to = "", *sj = "", *body = "";
        for (unsigned k = 0; k < nfields; k++) if (fields[k].form == f) {
            if (!__builtin_strcmp(fields[k].name, "to")) to = fval(k);
            else if (!__builtin_strcmp(fields[k].name, "subject")) sj = fval(k);
            else if (!__builtin_strcmp(fields[k].name, "body")) body = fval(k);
        }
        mail_form(forms[f].action, to, sj, body);
        show("mail:", 1);
        return;
    }
    for (unsigned k = 0; k < nfields; k++) if (fields[k].form == f) {
        if ((fields[k].kind == 3 || fields[k].kind == 4) && !fields[k].on) continue;   /* 6.28.0: an unticked box or unpicked radio sends nothing */
        if (fields[k].kind == 5 && !fields[k].nopt) continue;
        if (o + 4 >= sizeof query) break;   /* 26.9.0: full; the '&' was written past the end once urlenc had filled it */
        if (o) query[o++] = '&';
        o = urlenc(query, o, sizeof query, fields[k].name);
        if (o < sizeof query - 1) query[o++] = '=';
        o = urlenc(query, o, sizeof query, fields[k].kind == 5 ? fields[k].opt_v[fields[k].sel] : fval(k));
    }
    query[o] = 0;
    if (starts(forms[f].action, "spotify:")) { kputs("browser: a form cannot send a spotify: command\n"); return; }   /* 13.3.1: only a link the user picks */
    char url[URL_MAX]; scopy(url, forms[f].action, slen(forms[f].action), URL_MAX);
    kputs(forms[f].post ? "browser: post " : "browser: get "); kputs(url); kputs("\n");
    if (forms[f].post) { post_body = query; post_len = o; }
    else {   /* the query replaces any the action had */
        unsigned u = 0; while (url[u] && url[u] != '?') u++;
        if (u >= URL_MAX - 1) u = URL_MAX - 2;   /* 26.9.0: an action URL_MAX - 1 long put the 0 one past the end */
        url[u++] = '?';
        for (unsigned i = 0; i < o && u < URL_MAX - 1; i++) url[u++] = query[i];
        url[u] = 0;
    }
    show(url, 1);
}

static void tab_keep(void) {   /* the current tab's history, into its slot */
    for (unsigned k = 0; k < hn; k++) scopy(tabs[tab_cur].hist[k], hist[k], slen(hist[k]), URL_MAX);
    tabs[tab_cur].hn = hn; tabs[tab_cur].hi = hi;
    const char *l = title[0] ? title : cur; scopy(tabs[tab_cur].label, l, slen(l), sizeof tabs[0].label);
}
static void tab_take(unsigned t) {   /* tab t in front: its history back, its page fetched again, or the empty page */
    tab_cur = t; hn = tabs[t].hn; hi = tabs[t].hi;
    for (unsigned k = 0; k < hn; k++) scopy(hist[k], tabs[t].hist[k], slen(tabs[t].hist[k]), URL_MAX);
    cur[0] = 0; tlen = 0; nline = 0; view = 0; nlinks = 0; nimg = 0; nforms = nfields = 0; title[0] = 0; text[0] = 0;
    kputs("browser: tab "); kdec(t + 1); kputs(" of "); kdec(ntabs); kputs("\n");
    if (hn) { char url[URL_MAX]; scopy(url, hist[hi], slen(hist[hi]), URL_MAX); show(url, 0); }
    else loads++;
}
/* 12.0: tab groups, as in Safari. `tab group save NAME` keeps the open tabs' pages under NAME in TABGROUP.TXT, where an
   app's files live, one line a tab ("NAME\tURL"); `tab group NAME` swaps the open tabs for that group's; `tab groups`
   lists them; `tab group rm NAME` drops one. A name is 1 to 12 of a-z, 0-9 and -, typed in any case. */
#define TG_FILE "TABGROUP.TXT"
#define TG_CAP 4096
static char tg_buf[TG_CAP], tg_new[TG_CAP];
static int tg_arg(const char *q, unsigned n, unsigned s, char *nm) {   /* the name after s into nm, lower case: 1 when it is a good one */
    while (s < n && q[s] == ' ') s++;
    unsigned k = 0;
    for (; s < n && k < 12; s++, k++) nm[k] = (char)(q[s] >= 'A' && q[s] <= 'Z' ? q[s] + 32 : q[s]);
    nm[k] = 0;
    if (s != n || !k) return 0;
    for (unsigned i = 0; i < k; i++) if (!((nm[i] >= 'a' && nm[i] <= 'z') || (nm[i] >= '0' && nm[i] <= '9') || nm[i] == '-')) return 0;
    return 1;
}
static int tg_is(const char *l, unsigned ln, const char *nm) { unsigned k = slen(nm); return ln > k && l[k] == '\t' && starts(l, nm); }
static unsigned tg_drop(unsigned got, const char *nm, unsigned *dropped) {   /* every line but nm's, into tg_new: its length */
    unsigned o = 0; *dropped = 0;
    for (unsigned i = 0; i < got;) {
        unsigned e = i; while (e < got && tg_buf[e] != '\n') e++;
        if (tg_is(tg_buf + i, e - i, nm)) (*dropped)++;
        else if (e > i) { for (unsigned k = i; k < e; k++) tg_new[o++] = tg_buf[k]; tg_new[o++] = '\n'; }
        i = e + 1;
    }
    return o;
}
static int group_command(const char *q, unsigned n) {
    char nm[13]; unsigned dropped;
    if (word(q, n, "tab groups")) {
        unsigned got = (unsigned)here_read(TG_FILE, tg_buf, TG_CAP), shown = 0, run = 0; char last[13] = "";
        for (unsigned i = 0; i <= got;) {   /* a group's lines sit together (save writes them in one go): each name once, with its count */
            unsigned e = i; while (e < got && tg_buf[e] != '\n') e++;
            unsigned t = i; while (t < e && tg_buf[t] != '\t') t++;
            int line = t < e && t - i <= 12, same = line && last[0] && tg_is(tg_buf + i, e - i, last);
            if (last[0] && !same) { kputs("  "); kputs(last); kputs(", "); kdec(run); kputs(run == 1 ? " tab\n" : " tabs\n"); shown++; last[0] = 0; }
            if (line && !same) { scopy(last, tg_buf + i, t - i, sizeof last); run = 0; }
            if (line) run++;
            i = e + 1;
        }
        if (!shown) kputs("browser: no tab groups\n");
        return 1;
    }
    if (n > 15 && starts(q, "tab group save ")) {
        if (!tg_arg(q, n, 15, nm)) { kputs("browser: a group name is 1 to 12 of a-z, 0-9 and -\n"); return 1; }
        tab_keep();
        unsigned o = tg_drop((unsigned)here_read(TG_FILE, tg_buf, TG_CAP), nm, &dropped), saved = 0;
        for (unsigned t = 0; t < ntabs; t++) {
            if (!tabs[t].hn) continue;   /* an empty tab has no page to keep */
            const char *u = tabs[t].hist[tabs[t].hi]; unsigned un = slen(u), nn = slen(nm);
            if (o + nn + un + 2 > TG_CAP) { kputs("browser: tab groups full, remove one first\n"); return 1; }
            for (unsigned k = 0; k < nn; k++) tg_new[o++] = nm[k];
            tg_new[o++] = '\t'; for (unsigned k = 0; k < un; k++) tg_new[o++] = u[k]; tg_new[o++] = '\n';
            saved++;
        }
        if (!saved) { kputs("browser: no pages open to keep\n"); return 1; }
        if (!save_here(TG_FILE, tg_new, o)) { kputs("browser: could not save the group\n"); return 1; }
        kputs("browser: group "); kputs(nm); kputs(" saved, "); kdec(saved); kputs(saved == 1 ? " tab\n" : " tabs\n");
        return 1;
    }
    if (n > 13 && starts(q, "tab group rm ")) {
        if (!tg_arg(q, n, 13, nm)) { kputs("browser: no such group\n"); return 1; }
        unsigned o = tg_drop((unsigned)here_read(TG_FILE, tg_buf, TG_CAP), nm, &dropped);
        if (!dropped) { kputs("browser: no such group\n"); return 1; }
        if (!save_here(TG_FILE, tg_new, o)) { kputs("browser: could not save the groups\n"); return 1; }
        kputs("browser: group "); kputs(nm); kputs(" removed\n");
        return 1;
    }
    if (n > 10 && starts(q, "tab group ")) {
        if (!tg_arg(q, n, 10, nm)) { kputs("browser: no such group\n"); return 1; }
        unsigned got = (unsigned)here_read(TG_FILE, tg_buf, TG_CAP), k = 0;
        static char urls[TAB_MAX][URL_MAX];
        for (unsigned i = 0; i < got && k < TAB_MAX;) {
            unsigned e = i; while (e < got && tg_buf[e] != '\n') e++;
            unsigned u = i + slen(nm) + 1;
            if (tg_is(tg_buf + i, e - i, nm) && e - u < URL_MAX) { scopy(urls[k], tg_buf + u, e - u, URL_MAX); k++; }
            i = e + 1;
        }
        if (!k) { kputs("browser: no such group\n"); return 1; }
        for (unsigned t = 0; t < k; t++) { scopy(tabs[t].hist[0], urls[t], slen(urls[t]), URL_MAX); tabs[t].hn = 1; tabs[t].hi = 0; tabs[t].label[0] = 0; }
        ntabs = k;
        kputs("browser: group "); kputs(nm); kputs(", "); kdec(k); kputs(k == 1 ? " tab\n" : " tabs\n");
        tab_take(0);
        return 1;
    }
    return 0;
}
static int tab_command(const char *q, unsigned n) {   /* tab new, tab N, tab close, tabs, and the groups */
    if (group_command(q, n)) return 1;
    if (word(q, n, "tabs")) {
        tab_keep();
        for (unsigned t = 0; t < ntabs; t++) {
            kputs(t == tab_cur ? "* " : "  "); kdec(t + 1); kputs(" ");
            kputs(tabs[t].hn ? tabs[t].hist[tabs[t].hi] : "(empty)"); kputs("\n");
        }
        return 1;
    }
    if (word(q, n, "tab new")) {
        if (ntabs == TAB_MAX) { kputs("browser: tabs full, close one first\n"); return 1; }
        tab_keep(); tabs[ntabs].hn = tabs[ntabs].hi = 0; tabs[ntabs].label[0] = 0; ntabs++;
        tab_take(ntabs - 1);
        return 1;
    }
    if (word(q, n, "tab close")) {
        if (ntabs == 1) { hn = hi = 0; tab_keep(); tab_take(0); return 1; }   /* the last tab: emptied, not gone */
        for (unsigned t = tab_cur; t + 1 < ntabs; t++) tabs[t] = tabs[t + 1];
        ntabs--;
        tab_take(tab_cur < ntabs ? tab_cur : ntabs - 1);
        return 1;
    }
    if (n > 4 && starts(q, "tab ")) {
        unsigned e, t = number(q, n, 4, &e);
        if (e != n || !t || t > ntabs) { kputs("browser: no such tab\n"); return 1; }
        if (t - 1 != tab_cur) { tab_keep(); tab_take(t - 1); }
        return 1;
    }
    return 0;
}

/* One command line, after cmd.c trimmed it. 1 when it was a browser command. */
int browse_command(const char *q, unsigned n) {
    net_own();   /* 26.19.0: a page still loading finishes first, unless this is that load */
    if (tab_command(q, n)) return 1;
    if (n > 7 && starts(q, "browse ")) {
        unsigned s = 7; while (s < n && q[s] == ' ') s++;
        if (n - s >= URL_MAX) { kputs("browser: url too long\n"); return 1; }
        char url[URL_MAX]; scopy(url, q + s, n - s, URL_MAX);
        if (!starts(url, "http://") && !starts(url, "https://") && !starts(url, "mail:") && !starts(url, "spotify:")) {   /* a bare host: https (6.29.0: mail: is its own, 13.3.1 spotify:) */
            char full[URL_MAX]; unsigned o = 0;
            for (const char *p = "https://"; *p; p++) full[o++] = *p;
            for (unsigned i = 0; url[i] && o < URL_MAX - 1; i++) full[o++] = url[i];
            full[o] = 0; scopy(url, full, o, URL_MAX);
        }
        show(url, 1);
        return 1;
    }
    if (n > 5 && starts(q, "open ")) {
        unsigned e, k = number(q, n, 5, &e);
        if (e != n || !k || k > nlinks) { kputs("browser: no such link\n"); return 1; }
        if (starts(links[k - 1], "field:")) {
            unsigned f = (unsigned)(links[k - 1][6] - '0');
            if (fields[f].kind == 3) { fields[f].on = !fields[f].on; field_show(f); kputs("browser: "); kputs(fields[f].name); kputs(fields[f].on ? " ticked\n" : " unticked\n"); return 1; }
            if (fields[f].kind == 4) {   /* one radio of a name in a form is picked */
                for (unsigned g = 0; g < nfields; g++) if (fields[g].kind == 4 && fields[g].form == fields[f].form && !__builtin_strcmp(fields[g].name, fields[f].name) && fields[g].on) { fields[g].on = 0; field_show(g); }
                fields[f].on = 1; field_show(f); kputs("browser: "); kputs(fields[f].name); kputs(" is "); kputs(fields[f].value); kputs("\n"); return 1;
            }
            if (fields[f].kind == 5 && fields[f].nopt) { fields[f].sel = (unsigned char)((fields[f].sel + 1) % fields[f].nopt); field_show(f); kputs("browser: "); kputs(fields[f].name); kputs(" is "); kputs(fields[f].opt_l[fields[f].sel]); kputs("\n"); return 1; }
            kputs("browser: field "); kputs(fields[f].name); kputs(", fill "); kdec(k); kputs(" TEXT sets it\n");
            return 1;
        }
        if (starts(links[k - 1], "submit:")) { submit((unsigned)(links[k - 1][7] - '0')); return 1; }
        char url[URL_MAX]; scopy(url, links[k - 1], slen(links[k - 1]), URL_MAX);
        show(url, 1);
        return 1;
    }
    if (n > 6 && starts(q, "fetch ")) {   /* 6.17.0: fetch URL saves the reply as a file */
        unsigned s = 6; while (s < n && q[s] == ' ') s++;
        if (n - s >= URL_MAX) { kputs("browser: url too long\n"); return 1; }
        char url[URL_MAX]; scopy(url, q + s, n - s, URL_MAX);
        want_file = 1; show(url, 0); want_file = 0;
        return 1;
    }
    if (word(q, n, "history") || (n > 8 && starts(q, "history "))) { history_command(q + 7, n - 7); return 1; }   /* 6.27.0 */
    if (word(q, n, "cookies") || word(q, n, "cookies clear")) {   /* 6.26.0: names only, never a value */
        jar_switch();
        if (n > 7) {
            for (unsigned c = 0; c < njar; c++) accounts_wipe(jar[c].value, sizeof jar[c].value);
            njar = 0; keychain_set("cookies", 0); kputs("browser: cookies cleared\n"); return 1;
        }
        for (unsigned c = 0; c < njar; c++) { kputs("  "); kputs(jar[c].host); kputs(" "); kputs(jar[c].name); kputs(jar[c].secure ? " secure" : ""); kputs(jar[c].keep ? " kept\n" : "\n"); }
        kputs("browser: "); kdec(njar); kputs(njar == 1 ? " cookie\n" : " cookies\n");
        return 1;
    }
    if (n > 5 && starts(q, "fill ")) {   /* 6.15.0: fill N TEXT, N a field's link number */
        unsigned e, k = number(q, n, 5, &e);
        if (!k || k > nlinks || !starts(links[k - 1], "field:") || (e < n && q[e] != ' ')) { kputs("browser: no such field\n"); return 1; }
        unsigned f = (unsigned)(links[k - 1][6] - '0'), t = e < n ? e + 1 : n;
        if (fields[f].kind == 5) {   /* 6.28.0: the option whose label or value is TEXT, any case */
            for (unsigned j = 0; j < fields[f].nopt; j++) {
                const char *a = fields[f].opt_l[j], *b = fields[f].opt_v[j];
                if ((slen(a) == n - t && starts(q + t, a)) || (slen(b) == n - t && starts(q + t, b))) { fields[f].sel = (unsigned char)j; field_show(f); kputs("browser: "); kputs(fields[f].name); kputs(" is "); kputs(a); kputs("\n"); return 1; }
            }
            kputs("browser: "); kputs(fields[f].name); kputs(" has no such option\n"); return 1;
        }
        if (fields[f].kind == 3 || fields[f].kind == 4) { kputs("browser: open "); kdec(k); kputs(" ticks it\n"); return 1; }
        if (fields[f].kind == 6) {   /* 6.40.0: "\n" typed at the Terminal is a line break; the window sends real ones */
            unsigned w = 0;
            for (unsigned i = t; i < n && w < AREA_MAX - 1; i++) {
                if (q[i] == '\\' && i + 1 < n && q[i + 1] == 'n') { area[w++] = '\n'; i++; } else area[w++] = q[i];
            }
            area[w] = 0;
        } else scopy(fields[f].value, q + t, n - t, sizeof fields[f].value);
        field_show(f);
        kputs("browser: field "); kputs(fields[f].name); kputs(" set\n");   /* never the value: it may be a password */
        return 1;
    }
    if (word(q, n, "back") || word(q, n, "forward")) {
        int fwd = q[0] == 'f';
        if (fwd ? hi + 1 >= hn : !hi) { kputs(fwd ? "browser: nothing ahead\n" : "browser: nothing behind\n"); return 1; }
        hi += fwd ? 1 : -1;
        char url[URL_MAX]; scopy(url, hist[hi], slen(hist[hi]), URL_MAX);
        show(url, 0);
        return 1;
    }
    if (word(q, n, "reload")) {
        if (!cur[0]) { kputs("browser: no page, browse URL first\n"); return 1; }
        char url[URL_MAX];
        if (starts(cur, "spotify:")) scopy(url, "spotify:", 8, URL_MAX); else scopy(url, cur, slen(cur), URL_MAX);   /* 13.3.1: reload asks again, never presses again */
        show(url, 0);
        return 1;
    }
    if (word(q, n, "links")) {
        if (!cur[0]) { kputs("browser: no page, browse URL first\n"); return 1; }
        for (unsigned k = 0; k < nlinks; k++) { kputs("["); kdec(k + 1); kputs("] "); say_wrapped("", links[k], slen(links[k])); }
        kputs("links: "); kdec(nlinks); kputs("\n");
        return 1;
    }
    if (word(q, n, "top")) { show_lines(0, PAGE_LINES); return 1; }
    if (word(q, n, "bottom")) { show_lines(nline > PAGE_LINES ? nline - PAGE_LINES : 0, PAGE_LINES); return 1; }
    if (word(q, n, "more") || word(q, n, "down")) {
        if (cur[0] && view + PAGE_LINES >= nline) { kputs("browser: end of page\n"); return 1; }
        show_lines(view + PAGE_LINES, PAGE_LINES); return 1;
    }
    if (word(q, n, "up")) { show_lines(view > PAGE_LINES ? view - PAGE_LINES : 0, PAGE_LINES); return 1; }
    if (n > 5 && starts(q, "find ")) {
        if (!cur[0]) { kputs("browser: no page, browse URL first\n"); return 1; }
        const char *w = q + 5; unsigned wn = n - 5;
        unsigned i = line_start(view + 1), k = view + 1;   /* from the line after the top of the view, round to the top */
        for (unsigned tries = 0; tries <= nline; tries++, k++) {
            if (k >= nline) { k = 0; i = 0; }
            unsigned e = i; while (e < tlen && text[e] != '\n') e++;
            for (unsigned p = i; p + wn <= e; p++) {
                unsigned m = 0; while (m < wn && (text[p + m] | 32) == (w[m] | 32)) m++;
                if (m == wn) { kputs("browser: found\n"); show_lines(k, PAGE_LINES); return 1; }
            }
            i = e + 1;
        }
        kputs("browser: not found\n");
        return 1;
    }
    return 0;
}

/* The Browser window (browser_ui.h) reads the page through these instead of the printed lines. */
const char *browser_text(unsigned *len) { *len = tlen; return text; }   /* the page as lines of text, '\n' between them, "[N]" after a link */
const char *browser_title(void) { return title; }                     /* its <title>, up to 60 characters, "" when it has none */
const char *browser_url(void) { return page_url ? page_url : cur; }                          /* the page on screen, "" before the first */
/* 26.0.0, for web.c: the page's image k for an <img src> (the same address to_text kept), or -1; and how many have loaded */
int browser_image_of(const char *src, unsigned n) {
    char u[URL_MAX]; resolve(src, n, u);
    if (!u[0]) return -1;
    for (unsigned k = 0; k < nimg; k++) { unsigned i = 0; while (u[i] && img_url[k][i] == u[i]) i++; if (!u[i] && !img_url[k][i]) return (int)k; }
    return -1;
}
unsigned browser_images_loaded(void) { unsigned c = 0; for (unsigned k = 0; k < nimg; k++) if (img_w[k]) c++; return c; }
/* 26.0.0: a link the engine drew, for the window: its href against the page's address into out (URL_MAX), and its
   number among the page's links (the one `open N` takes) in *num, 0 when the text view did not number it. 0 for no URL. */
int browser_resolve(const char *href, unsigned n, char *out, unsigned *num) {
    resolve(href, n, out);
    *num = 0;
    if (!out[0]) return 0;
    for (unsigned k = 0; k < nlinks; k++) if (slen(links[k]) == slen(out) && starts(links[k], out)) { *num = k + 1; break; }
    return 1;
}
const unsigned *browser_image(unsigned k, unsigned *w, unsigned *h) { if (k >= nimg || !img_w[k]) return 0; *w = img_w[k]; *h = img_h[k]; return img_pool + img_at[k]; }   /* 6.14.0; 26.26.0: words of 0xTTRRGGBB, T how see-through */
int browser_image_size(unsigned k, unsigned *w, unsigned *h) { if (k >= nimg || !img_w[k]) return 0; *w = img_fw[k]; *h = img_fh[k]; return 1; }   /* what it measures on the page, however small it is kept */
unsigned browser_tabs(unsigned *front) { *front = tab_cur + 1; return ntabs; }   /* 6.16.0: how many tabs, and which is in front */
const char *browser_tab_label(unsigned t) {   /* 6.39.0: tab t (0-based) for Blackcomb's tab strip */
    const char *l = t == tab_cur ? (title[0] ? title : cur) : t < ntabs ? tabs[t].label : "";
    return l[0] ? l : "New Tab";
}
/* 6.18.0: a page made somewhere else (mail.c's message): shown as a page named name, with no history and its images never
   fetched (a remote image in a mail tells its sender it was opened). */
/* 26.4.0: a click on element el of a page whose scripts listen for clicks: the page runs again with it (webjs.c) and the
   window draws what it leaves, at the same place. 1 when it did. */
/* 26.7.0: text typed into a field the page's scripts numbered, sent to them as browser_script_click sends a click */
int browser_script_type(unsigned el, const char *t, unsigned tn) {
    net_own();
    unsigned long mark = heap_mark();
    char *out; unsigned n;
    int ok = web_type(el, t, tn, &out, &n) && web_load(out, n);
    heap_release(mark);
    return ok;
}
/* 26.7.0: the link number of the nth field called name (as the text view numbers it: field:K), or of form F's submit
   button (submit:F); 0 when the text view has none, as for a field outside any form. */
/* 26.9.0: by the form's number among every form of the page and nth among its fields of that name, as web.c counts them;
   before, a hidden form (which the text view skips) shifted every number after it, and a drawn submit could send the
   wrong form, or typed text fill another form's field. */
int browser_field_named(const char *name, unsigned nth, int form) {
    if (form < 0) return 0;
    for (unsigned i = 0; i < nlinks; i++) if (starts(links[i], "field:")) {
        unsigned f = (unsigned)(links[i][6] - '0');
        if (forms[fields[f].form].dom != (unsigned)form) continue;
        const char *a = fields[f].name; unsigned j = 0;
        while (a[j] && name[j] && a[j] == name[j]) j++;
        if (!a[j] && !name[j] && !nth--) return (int)i + 1;
    }
    return 0;
}
int browser_submit_of(unsigned form) {
    for (unsigned r = 0; r < nforms; r++) if (forms[r].dom == form)
        for (unsigned i = 0; i < nlinks; i++) if (starts(links[i], "submit:") && (unsigned)(links[i][7] - '0') == r) return (int)i + 1;
    return 0;
}
int browser_script_click(unsigned el) {
    net_own();
    unsigned long mark = heap_mark();
    char *out; unsigned n;
    int ok = web_click(el, &out, &n) && web_load(out, n);
    heap_release(mark);
    return ok;
}
void browser_render(const char *html, unsigned n, const char *name) {
    net_own();
    scopy(cur, name, slen(name), URL_MAX);
    to_text(html, n);
    { void page_end(void); page_end(); }   /* 26.23.0 */
    web_load(html, n);
    img_used = 0; for (unsigned k = 0; k < IMG_MAX; k++) img_w[k] = img_h[k] = 0;
    img_next = nimg;   /* 6.86.0: a message's remote images are never fetched, so browser_image_tick has none to do */
    loads++;
    say_wrapped("browser: ", title[0] ? title : cur, slen(title[0] ? title : cur));
    show_lines(0, PAGE_LINES);
}
/* 6.19.0: GET url quietly for another part of the kernel (ics.c): its body, chunks joined and gzip undone, in a buffer the
   caller's heap mark covers. The HTTP status, or -1 when nothing came back; the page on screen is left alone. */
int browser_get(const char *url, char **body, unsigned *n) {
    net_own();
    char was[URL_MAX]; scopy(was, cur, slen(cur), URL_MAX);
    *body = 0; *n = 0;
    unsigned cap; char *raw = raw_alloc(&cap);
    if (!raw) return -1;
    void (*out)(const char *) = cmd_out; cmd_out = sink;
    const char *shown = page_url; if (!shown) page_url = was;
    int got = fetch(url, raw, cap), st = got > 0 ? http_status_of(raw, (unsigned)got) : -1;
    if ((unsigned)got >= cap - 1) got = -1;   /* 7.6.0: a reply that filled the buffer was cut there; a caller (a calendar, a download) never keeps half of one */
    if (got > 0) *body = page_body(raw, (unsigned)got, n);
    cmd_out = out; page_url = shown;
    scopy(cur, was, slen(was), URL_MAX);
    return *body ? st : -1;
}
/* 26.25.0: browser_get for a page's own scripts, only from the site the page came from. mail: and spotify: are not sites. */
int browser_get_own(const char *url, const char *page, char **body, unsigned *n) {
    struct url u; *body = 0; *n = 0;
    if (!parse_url(url, &u) || !same_site(&u, page)) return -1;
    net_own();   /* before own_site is set: a load under way is not held to this page's site */
    own_site = page; int st = browser_get(url, body, n); own_site = 0;
    return st;
}
/* 26.20.0: one try at the rest of a file. buf holds its first `from` bytes; what this try brings goes after them, and stays
   when the connection breaks, so the next try goes on from there (update.c). *have is what buf then holds and *whole the
   file's size (0 when the server does not say). A server that knows no ranges answers 200 and the file starts again at 0.
   The HTTP status, or -1 when nothing usable came (*have is then left alone, or 0 when the file has to start again). */
int browser_get_from(const char *url, char *buf, unsigned cap, unsigned from, unsigned *have, unsigned *whole) {
    net_own();
    char was[URL_MAX]; scopy(was, cur, slen(cur), URL_MAX);
    void (*out)(const char *) = cmd_out; cmd_out = sink;
    const char *shown = page_url; if (!shown) page_url = was;
    char *raw = buf + from; unsigned room = cap - from;
    range_on = 1; range_from = from;
    int got = fetch(url, raw, room);
    range_on = 0; range_from = 0;
    cmd_out = out; page_url = shown;
    scopy(cur, was, slen(was), URL_MAX);
    if (got > 0 && (unsigned)got >= room - 1 && from && http_status_of(raw, (unsigned)got) == 200) *have = 0;   /* all of it again, behind what was there: the next try has the whole buffer */
    if (got <= 0 || (unsigned)got >= room - 1) return -1;
    int b = http_body_start(raw, (unsigned)got), st = http_status_of(raw, (unsigned)got);
    if (b <= 0) return -1;
    if (st != 200 && st != 206) return st;
    if (header_has(raw, (unsigned)b, "transfer-encoding:", "chunked")) return -1;
    if (st == 206) {   /* the piece asked for, or none of it is kept */
        char at[24] = "bytes "; unsigned o = 6, k = 0, v = from; char d[10];
        do d[k++] = (char)('0' + v % 10); while (v /= 10);
        while (k) at[o++] = d[--k];
        at[o++] = '-'; at[o] = 0;
        if (!header_has(raw, (unsigned)b, "content-range:", at)) return -1;
    } else from = 0;
    unsigned len = (unsigned)got - (unsigned)b, want = content_length(raw, (unsigned)b);
    for (unsigned i = 0; i < len; i++) buf[from + i] = raw[(unsigned)b + i];   /* down over its own header */
    *have = from + len; *whole = want ? from + want : 0;
    return st;
}
int browser_field_kind(unsigned n) { return n && n <= nlinks && starts(links[n - 1], "field:") ? fields[links[n - 1][6] - '0'].kind : -1; }   /* 6.28.0 */
int browser_field_secret(unsigned n) { return n && n <= nlinks && starts(links[n - 1], "field:") && fields[links[n - 1][6] - '0'].kind == 1; }   /* 6.15.0: a password field */
const char *browser_link(unsigned n) { return n && n <= nlinks ? links[n - 1] : 0; }
unsigned browser_loads(void) { return loads; }
