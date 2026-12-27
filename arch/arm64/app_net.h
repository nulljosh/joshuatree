/* app_net.h, 30.41.0, cut out of main.c, which includes it: an app's network calls. */
/* 8.5.0: a socket for an app. JT_SYS_CONNECT (host, port) opens a TCP connection to a name or a dotted address and answers
   fd 100; JT_SYS_WRITE, JT_SYS_READ and JT_SYS_CLOSE on fd 100 are that connection. It is net.c's one TCP stream, the same
   one the Browser and TLS use, so it is one socket at a time for the whole box, and when the kernel takes the stream for a
   page the app's next call gets -ECONNRESET (its port is gone: tcp_stream_port). A read with nothing yet parks the thread
   (park_retry) so the desktop keeps going; 0 is the other end closing. -EBUSY with another app's socket open,
   -EHOSTUNREACH when the name does not resolve or the network is not up, -ECONNREFUSED when nobody answers on that port.
   ponytail: the one stream net.c has; a table of streams when two apps need the network at once. */
#define SOCK_FD 100
int http_resolve_host(const char *host, unsigned int *ip);
int tcp_open(unsigned int dest_ip, unsigned short dest_port); int tcp_write(const void *data, unsigned int len);
int tcp_read(void *buf, unsigned int max, unsigned int timeout_ticks); void tcp_close(void); unsigned tcp_stream_port(void);
static unsigned sock_slot, sock_port;   /* the owner's slot + 1 (0: no socket), and its stream's local port */
static int sock_mine(void) { return sock_slot == ap->slot + 1 && sock_port && tcp_stream_port() == sock_port; }
static long sock_connect(unsigned long host, unsigned long port) {
    char h[64]; unsigned n = 0;
    if (!app_running) return -38;
    for (; n < 63; n++) { if (!user_in_range(host + n, 1)) return -14; h[n] = ((const char *)host)[n]; if (!h[n]) break; }
    if (!n || n == 63 || !port || port > 65535) return -22;
    if (sock_slot && sock_slot != ap->slot + 1 && apps[sock_slot - 1].cur) return -16;   /* -EBUSY */
    if (sock_slot == ap->slot + 1 && sock_mine()) tcp_close();
    sock_slot = 0;
    unsigned ip;
    if (!http_resolve_host(h, &ip)) return -113;   /* -EHOSTUNREACH */
    if (!tcp_open(ip, (unsigned short)port)) return -111;   /* -ECONNREFUSED: a reset, or no answer */
    sock_slot = ap->slot + 1; sock_port = tcp_stream_port();
    return SOCK_FD;
}
static long sock_call(const struct frame *f, const unsigned long *fp, unsigned long n) {
    unsigned long p = f->x[1], len = f->x[2];
    if (n == JT_SYS_CLOSE) { if (sock_mine()) tcp_close(); if (sock_slot == ap->slot + 1) sock_slot = 0; return 0; }
    if (sock_slot != ap->slot + 1) return -9;   /* -EBADF: no socket of its own */
    if (!sock_mine()) return -104;              /* -ECONNRESET: the kernel took the stream */
    if (n == JT_SYS_READ) {
        if (!user_writable(p, len)) return -14;
        if (!len) return 0;
        int r = tcp_read((void *)p, len > 1460 ? 1460 : (unsigned)len, 1);
        if (r >= 0) return r;   /* bytes, or 0 when the other end closed */
        park_retry(f, fp);      /* nothing yet: ask again on a later pass */
    }
    if (!user_in_range(p, len)) return -14;
    return tcp_write((const void *)p, (unsigned)len) ? (long)len : -104;
}
static void sock_drop(void) { if (sock_slot == ap->slot + 1) { if (sock_mine()) tcp_close(); sock_slot = 0; } }   /* from app_end */
/* 30.41.0: JT_SYS_HTTP_GET (path, buf, len), kernel/syscall.c's call with its rules: the host is fixed (feeds.c), the app names a
   path of printable ASCII of at most 128 bytes, gets at most 64 KB, and the answer is the bytes that came or -errno, minus the
   status when it was not 200. The PC waits inside the call. Here the fetch runs beside the desktop (nettask.c) and the app is
   parked on its svc (park_retry), asking again each pass, so only the app that asked stands still. One fetch at a time: another
   app's waits its turn. A network somebody else holds for HTTP_TURN_S is -EBUSY. An app that ends mid-fetch leaves it to finish
   with nobody to give it to. */
#include "nettask.h"
#define JT_SYS_HTTP_GET 387
#define HTTP_PATH 128
#define HTTP_BIG 65536u
#define HTTP_TURN_S 20
int feeds_get(const char *path, char *out, unsigned cap);   /* feeds.c */
unsigned net_get_gateway(void);
/* 30.56.0: "/me/..." is the signed-in person's own data, fetched with their jaybulb.com pass (jaybulb.h). One path, for one app:
   Temida may read its case. Any other app, or any other /me/ path, is refused, and none of them reaches the site's server. */
long jaybulb_temida(char *out, unsigned cap);   /* desk.c, jaybulb.h */
static int me_path(const char *p) { return p[0] == '/' && p[1] == 'm' && p[2] == 'e' && p[3] == '/'; }
static int me_allowed(const char *app, const char *p) {
    const char *a = "temida", *b = "/me/temida";
    while (*a && *app == *a) app++, a++;
    while (*b && *p == *b) p++, b++;
    return !*a && !*app && !*b && !*p;
}
static struct { unsigned pid; volatile int state; long ans; char path[HTTP_PATH + 1]; } hg;   /* state: 0 idle, 1 under way, 2 answered; pid 0: nobody wants it any more */
static char hg_body[HTTP_BIG];
static struct { unsigned pid; unsigned long since; } hg_wait[APP_SLOTS];   /* since when this app has waited to start one */
static void app_http_work(void) {   /* the network task */
    hg.ans = me_path(hg.path) ? jaybulb_temida(hg_body, sizeof hg_body) : feeds_get(hg.path, hg_body, sizeof hg_body);
    if (me_path(hg.path) && !hg.pid) for (unsigned i = 0; i < sizeof hg_body; i++) ((volatile char *)hg_body)[i] = 0;   /* its app has gone */
    hg.state = hg.pid ? 2 : 0;
    for (unsigned i = 0; i < APP_SLOTS; i++) if (hg.pid && apps[i].cur && apps[i].pid == hg.pid) apps[i].kick = 1;
}
static long app_http(const struct frame *f, const unsigned long *fp, unsigned long upath, unsigned long buf, unsigned long len) {
    char path[HTTP_PATH + 1]; unsigned n = 0;
    if (!app_running) return -38;
    for (;; n++) {
        if (n > HTTP_PATH) return -22;
        if (!user_in_range(upath + n, 1)) return -14;
        char c = path[n] = ((const char *)upath)[n];
        if (!c) break;
        if (c < 0x21 || c > 0x7E) return -22;   /* a space, CR or LF would let it write its own request */
    }
    if (path[0] != '/') return -22;
    if (me_path(path) && !me_allowed(app_cur ? app_cur->name : "", path)) return -1;   /* -EPERM */
    if (len > HTTP_BIG) len = HTTP_BIG;
    if (!user_writable(buf, len ? len : 1)) return -14;
    if (hg.state && hg.pid == ap->pid) {
        unsigned i = 0; while (path[i] && path[i] == hg.path[i]) i++;
        if (hg.state == 1 || path[i] != hg.path[i]) park_retry(f, fp);   /* still coming, or another thread's */
        long r = hg.ans;
        hg.state = 0; hg.pid = 0;
        if (r > (long)len) r = (long)len;
        for (long k = 0; k < r; k++) ((char *)buf)[k] = hg_body[k];
        if (me_path(path)) for (unsigned k = 0; k < sizeof hg_body; k++) ((volatile char *)hg_body)[k] = 0;   /* kept nowhere */
        return r;
    }
    if (!net_get_gateway()) return -19;   /* -ENODEV, as the PC with no card */
    if (!hg.state) {
        for (unsigned i = 0; i <= n; i++) hg.path[i] = path[i];
        hg.pid = ap->pid; hg.state = 1;
        if (nettask_start(app_http_work)) { hg_wait[ap->slot].pid = 0; park_retry(f, fp); }
        hg.pid = 0; hg.state = 0;
    }
    if (hg_wait[ap->slot].pid != ap->pid) { hg_wait[ap->slot].pid = ap->pid; hg_wait[ap->slot].since = cnt_now(); }
    if (cnt_now() - hg_wait[ap->slot].since > HTTP_TURN_S * cnt_hz()) { hg_wait[ap->slot].pid = 0; return -16; }   /* -EBUSY */
    park_retry(f, fp);
    return 0;
}
static void app_http_drop(void) {
    if (!hg.state || hg.pid != ap->pid) return;
    hg.pid = 0;
    if (hg.state != 2) return;
    hg.state = 0;
    if (me_path(hg.path)) for (unsigned k = 0; k < sizeof hg_body; k++) ((volatile char *)hg_body)[k] = 0;
}   /* from app_end */
