/* HTTPS on the Pi: BearSSL (third_party/bearssl) over the stream TCP calls in drivers/net.c. TLS 1.2 only, the
   AES-GCM and AES-CBC suites with ECDHE or RSA key exchange, and every server certificate is checked against the
   trust anchors baked in at build time (tls_ta.h, from the PEM files in arch/arm64/certs by tools/gen/tls-ta.py) and against
   the host name asked for. Nothing is fetched at run time but the page itself. Memory is static: one client context,
   one X.509 context and a 33 KB record buffer. The handshake runs on the kernel stack (linker.ld: 64 KiB). */
#include <stddef.h>
#include "bearssl.h"
#include "../../drivers/net.h"
#include "../../drivers/http.h"
#include "tls.h"
#include "nettask.h"
#include "rng.h"
#include "tls_ta.h"

unsigned int ticks(void);              /* ip.c */
unsigned long net_clock_utc(void);     /* ip.c: 0 until the network set it */
void *kmalloc(unsigned int n);         /* main.c */
unsigned long heap_mark(void);
void heap_release(unsigned long m);

unsigned long net_clock_floor(void);  /* clock.c: the build time, never unauthenticated network time */
#define TLS_READ_TICKS 800       /* 8 s for one piece of the reply to show up; the browser promises an answer in about 10 */

static br_ssl_client_context sc;
static br_x509_minimal_context xc;
static unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
static br_sslio_context ioc;
static int tls_err, last_status;
static unsigned read_ticks = TLS_READ_TICKS;
/* 21.1.0: TLS 1.3 (tls13.c) is tried first on every new connection; mode13 says which engine has this one. */
int tls13_handshake(const br_x509_class **xv, const char *host, unsigned ticks_per_read);
int tls13_write(const void *p, unsigned n);
int tls13_read(void *out, unsigned max, unsigned ticks);
int tls13_error(void);
void tls13_close(void);
static int mode13, want13;
static int io_err(void) { return mode13 ? tls13_error() : br_ssl_engine_last_error(&sc.eng); }
static int io_write(const void *p, unsigned n) { return mode13 ? tls13_write(p, n) : (br_sslio_write_all(&ioc, p, n) == 0 && br_sslio_flush(&ioc) == 0 ? 0 : -1); }
static int io_read(void *p, unsigned n) { return mode13 ? tls13_read(p, n, read_ticks) : br_sslio_read(&ioc, p, n); }

int tls_last_error(void) { return tls_err; }
int https_last_status(void) { return last_status; }

static int sock_read(void *ctx, unsigned char *buf, size_t len) {
    (void)ctx;
    int r = tcp_read(buf, (unsigned)len, read_ticks);
    return r > 0 ? r : -1;
}
static int sock_write(void *ctx, const unsigned char *buf, size_t len) {
    (void)ctx;
    return tcp_write(buf, (unsigned)len) ? (int)len : -1;
}

static void wipe_seed(unsigned char *s, unsigned n) {
    for (unsigned i = 0; i < n; i++) ((volatile unsigned char *)s)[i] = 0;
}
static int platform_seeder(const br_prng_class **ctx) {
    unsigned char seed[32];
    int ok = tls_entropy(seed, sizeof seed);
    if (ok) (*ctx)->update(ctx, seed, sizeof seed);
    wipe_seed(seed, sizeof seed);
    return ok;
}
br_prng_seeder br_prng_seeder_system(const char **name) { if (name) *name = "platform"; return platform_seeder; }

/* 6.45.0: TLS session resumption. After a full handshake the session (its id and master secret) is kept for that host
   name, four hosts at most, for an hour; the next connection to the same name offers it, and a server that agrees skips
   the certificate and key exchange, the slow part on a Pi (a page's images, the next page on the same site). A session
   is only offered to the exact name it was made for, with the same trust anchors, so it never vouches for anyone else. */
#define SESS_MAX 4
#define SESS_TICKS (60u * 60 * 100)
unsigned int ticks(void);   /* ip.c, 100 a second */
void kputs(const char *s);
static struct { char host[128]; unsigned at; br_ssl_session_parameters p; } sess[SESS_MAX];
static int sess_slot(const char *host) {   /* the slot that holds host's session, or -1 */
    for (int i = 0; i < SESS_MAX; i++) {
        unsigned k = 0; while (k < sizeof sess[i].host - 1 && host[k] && sess[i].host[k] == host[k]) k++;
        if (sess[i].host[0] && !host[k] && !sess[i].host[k]) return i;
    }
    return -1;
}
static char cur_host[128]; static int cur_offered;
static void sess_wipe(int i) { volatile unsigned char *b = (volatile unsigned char *)&sess[i]; for (unsigned k = 0; k < sizeof sess[i]; k++) b[k] = 0; }
static void sess_keep(void) {   /* after a handshake: resumed (logged) or new (kept) */
    br_ssl_session_parameters now;
    br_ssl_engine_get_session_parameters(&sc.eng, &now);
    int i = sess_slot(cur_host);
    if (cur_offered && i >= 0 && now.session_id_len && now.session_id_len == sess[i].p.session_id_len) {
        unsigned k = 0; while (k < now.session_id_len && now.session_id[k] == sess[i].p.session_id[k]) k++;
        if (k == now.session_id_len) { kputs("tls: session resumed for "); kputs(cur_host); kputs("\n"); return; }
    }
    if (!now.session_id_len) return;   /* the server keeps no sessions */
    if (i < 0) { i = 0; for (int j = 1; j < SESS_MAX; j++) if (sess[j].at < sess[i].at || !sess[j].host[0]) i = j; }   /* a free slot, else the oldest */
    sess_wipe(i);
    for (unsigned k = 0; k < sizeof sess[i].host - 1 && cur_host[k]; k++) sess[i].host[k] = cur_host[k];
    sess[i].at = ticks(); sess[i].p = now;
    for (unsigned k = 0; k < sizeof now; k++) ((volatile unsigned char *)&now)[k] = 0;
}
/* 13.9.3, Joshua's board test (tls error 54 on every site, the clock stuck at --:--): with no battery clock, a card checks
   certificates at its build time, so once the time server's certificate is newer than the build nothing verifies, the
   clock never sets, and `update` cannot reach the fix. While the clock is being bootstrapped the chain is checked
   without the time: only a certificate that expired before the build is refused, and the chain's validity window is
   kept, so net_clock_sync accepts the server's Date only inside it, the same as checking the chain at that Date. */
static int boot_on; static unsigned long boot_nb, boot_na;
void tls_time_bootstrap(int on) { boot_on = on; if (on) { boot_nb = 0; boot_na = ~0UL; } }
int tls_time_window(unsigned long *nb, unsigned long *na) { *nb = boot_nb; *na = boot_na; return boot_na != ~0UL; }
static unsigned long epoch_of(uint32_t days, uint32_t secs) { return days < 719528 ? 0 : (unsigned long)(days - 719528) * 86400UL + secs; }
static int boot_time(void *ctx, uint32_t nbd, uint32_t nbs, uint32_t nad, uint32_t nas) {
    (void)ctx;
    unsigned long nb = epoch_of(nbd, nbs), na = epoch_of(nad, nas);
    if (na < net_clock_floor()) return 1;   /* expired before this kernel was built: expired now */
    if (nb > boot_nb) boot_nb = nb;
    if (na < boot_na) boot_na = na;
    return 0;
}
static int setup(const char *host) {
    static const uint16_t suites[] = {
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA, BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA,
        BR_TLS_RSA_WITH_AES_128_GCM_SHA256, BR_TLS_RSA_WITH_AES_128_CBC_SHA256, BR_TLS_RSA_WITH_AES_128_CBC_SHA };
    static const br_hash_class *const hashes[] = { &br_md5_vtable, &br_sha1_vtable, &br_sha224_vtable, &br_sha256_vtable, &br_sha384_vtable, &br_sha512_vtable };
    br_ssl_client_zero(&sc);
    br_ssl_engine_set_versions(&sc.eng, BR_TLS12, BR_TLS12);
    br_x509_minimal_init(&xc, &br_sha256_vtable, TAS, TAS_NUM);   /* the public roots, plus a check's TLS_TA test CA */
    unsigned long now = net_clock_utc(), floor = net_clock_floor();
    if (now < floor) now = floor;
    br_x509_minimal_set_time(&xc, (uint32_t)(now / 86400 + 719528), (uint32_t)(now % 86400));
    if (boot_on) br_x509_minimal_set_time_callback(&xc, 0, boot_time);
    br_ssl_engine_set_suites(&sc.eng, suites, sizeof suites / sizeof suites[0]);
    br_ssl_client_set_rsapub(&sc, br_rsa_i31_public);
    br_ssl_engine_set_rsavrfy(&sc.eng, br_rsa_i31_pkcs1_vrfy);
    br_ssl_engine_set_ec(&sc.eng, &br_ec_all_m31);
    br_ssl_engine_set_ecdsa(&sc.eng, br_ecdsa_i31_vrfy_asn1);
    br_x509_minimal_set_rsa(&xc, br_rsa_i31_pkcs1_vrfy);
    br_x509_minimal_set_ecdsa(&xc, &br_ec_all_m31, br_ecdsa_i31_vrfy_asn1);
    for (int id = br_md5_ID; id <= br_sha512_ID; id++) {
        br_ssl_engine_set_hash(&sc.eng, id, hashes[id - 1]);
        br_x509_minimal_set_hash(&xc, id, hashes[id - 1]);
    }
    br_ssl_engine_set_x509(&sc.eng, &xc.vtable);
    br_ssl_engine_set_prf10(&sc.eng, &br_tls10_prf);
    br_ssl_engine_set_prf_sha256(&sc.eng, &br_tls12_sha256_prf);
    br_ssl_engine_set_prf_sha384(&sc.eng, &br_tls12_sha384_prf);
    br_ssl_engine_set_aes_cbc(&sc.eng, &br_aes_ct_cbcenc_vtable, &br_aes_ct_cbcdec_vtable);
    br_ssl_engine_set_cbc(&sc.eng, &br_sslrec_in_cbc_vtable, &br_sslrec_out_cbc_vtable);
    br_ssl_engine_set_aes_ctr(&sc.eng, &br_aes_ct_ctr_vtable);
    br_ssl_engine_set_ghash(&sc.eng, &br_ghash_ctmul32);
    br_ssl_engine_set_gcm(&sc.eng, &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
    br_ssl_engine_set_buffer(&sc.eng, iobuf, sizeof iobuf, 1);
    unsigned char seed[32];
    if (!tls_entropy(seed, sizeof seed)) { wipe_seed(seed, sizeof seed); return 0; }
    br_ssl_engine_inject_entropy(&sc.eng, seed, sizeof seed);
    wipe_seed(seed, sizeof seed);
    int i = sess_slot(host); cur_offered = 0;
    if (i >= 0 && ticks() - sess[i].at > SESS_TICKS) { sess_wipe(i); i = -1; }   /* an hour old: a full handshake again */
    if (i >= 0) { br_ssl_engine_set_session_parameters(&sc.eng, &sess[i].p); cur_offered = 1; }
    unsigned k = 0; for (; k < sizeof cur_host - 1 && host[k]; k++) cur_host[k] = host[k];
    cur_host[k] = 0;
    if (!br_ssl_client_reset(&sc, host, cur_offered)) return 0;
    br_sslio_init(&ioc, &sc.eng, sock_read, 0, sock_write, 0);
    return 1;
}

/* A fetch in three steps, so a caller can say where it got to (the Pi browser prints a line after each):
   tls_connect opens TCP to ip:port and readies the engine for host; tls_handshake runs the handshake; tls_exchange sends
   the request and reads the whole reply (status line, headers, body) into out, then closes. Each returns -1 with
   tls_last_error set: a BearSSL code (BR_ERR_X509_NOT_TRUSTED is 62, BR_ERR_X509_BAD_SERVER_NAME 56), or TLS_ERR_CONNECT,
   TLS_ERR_TIMEOUT for the network under it. */
/* 15.8.0: one connection kept open after a reply (tls_ask), so the next question to the same host skips the handshake.
   Turing's Cloudflare front resumes only from session tickets, which BearSSL lacks, so without this every `sam` paid a
   full handshake (6 to 7 s on the board). net.c has one TCP stream: anyone else's tcp_open changes tcp_stream_port and
   the kept one is dropped. ponytail: one kept connection, reused only within KEEP_TICKS; per-host pools if more hosts matter. */
#define KEEP_TICKS 6000   /* 60 s: within a conversation, and short of Cloudflare's idle close */
static unsigned kept_lport, kept_at; static unsigned short kept_port; static int keep_next;
unsigned tcp_stream_port(void);   /* net.c */
static int failed(void) {   /* -1, with the engine's error or the network's in tls_err; closes the connection */
    kept_lport = 0;
    int e = io_err();
    tls_err = e != BR_ERR_OK && e != BR_ERR_IO ? e : net_last_error() == NET_ERR_REPLY_TIMEOUT ? TLS_ERR_TIMEOUT : TLS_ERR_CONNECT;
    tcp_close();
    return -1;
}
static unsigned cur_ip; static unsigned short cur_port;
/* Hosts that answered TLS 1.2 to a 1.3 hello: they go straight to BearSSL next time, saving the second connection. */
#define OLD_MAX 8
static char old_host[OLD_MAX][64]; static unsigned old_next;
static int host_is(const char *a, const char *b) { unsigned k = 0; while (k < 63 && a[k] && a[k] == b[k]) k++; return k == 63 || a[k] == b[k]; }
static int speaks12(const char *h) { for (int i = 0; i < OLD_MAX; i++) if (old_host[i][0] && host_is(old_host[i], h)) return 1; return 0; }
int tls_connect(unsigned ip, unsigned short port, const char *host) {
    net_own();
    kept_lport = 0; kept_port = port; cur_ip = ip; cur_port = port; mode13 = 0; want13 = host && *host && !speaks12(host);
    tls_err = 0; read_ticks = TLS_READ_TICKS;
    if (!host || !*host) { tls_err = TLS_ERR_CONNECT; return -1; }   /* no name would mean no name check */
    if (!tcp_open(ip, port)) { tls_err = TLS_ERR_CONNECT; return -1; }
    if (!setup(host)) { tls_err = TLS_ERR_ENTROPY; tcp_close(); return -1; }
    return 0;
}
int tls_handshake(void) {
    net_own();
    if (want13) {   /* 21.1.0: TLS 1.3 first */
        want13 = 0;
        int r = tls13_handshake(&xc.vtable, cur_host, read_ticks);
        if (r == 0) { mode13 = 1; return 0; }
        if (r < 0) {
            int e = tls13_error();
            tls_err = e == BR_ERR_IO ? (net_last_error() == NET_ERR_REPLY_TIMEOUT ? TLS_ERR_TIMEOUT : TLS_ERR_CONNECT) : e;
            tcp_close();
            return -1;
        }
        unsigned k = 0; char *slot = old_host[old_next++ % OLD_MAX];   /* a TLS 1.2 server: remember it, start again with BearSSL */
        for (; k < 63 && cur_host[k]; k++) slot[k] = cur_host[k];
        slot[k] = 0;
        kputs("tls: "); kputs(cur_host); kputs(" speaks TLS 1.2\n");
        tcp_close();
        if (!tcp_open(cur_ip, cur_port)) { tls_err = TLS_ERR_CONNECT; return -1; }
        if (!setup(cur_host)) { tls_err = TLS_ERR_ENTROPY; tcp_close(); return -1; }
    }
    if (br_sslio_flush(&ioc) != 0) {   /* nothing to send yet, so flush runs the handshake and no more */
        int i = sess_slot(cur_host); if (cur_offered && i >= 0) sess_wipe(i);   /* a refused resumption is not offered again */
        return failed();
    }
    sess_keep();
    return 0;
}
/* The bytes an HTTP reply promises, head and body, by its Content-Length: 0 while the head is still arriving, or when it
   names none. More than came means the reply was cut short (hear.h never keeps one of those). */
unsigned tls_reply_wants(const char *p, unsigned n) {
    unsigned h = 0;
    while (h + 3 < n && !(p[h] == '\r' && p[h + 1] == '\n' && p[h + 2] == '\r' && p[h + 3] == '\n')) h++;
    if (h + 3 >= n) return 0;
    for (unsigned i = 0; i + 15 < h; i++) {
        if ((p[i] | 32) != 'c' || i && p[i - 1] != '\n') continue;
        static const char key[] = "content-length:";
        unsigned k = 0; while (key[k] && (p[i + k] | 32) == key[k]) k++;
        if (key[k]) continue;
        unsigned j = i + k, v = 0;
        while (j < h && p[j] == ' ') j++;
        for (; j < h && p[j] >= '0' && p[j] <= '9' && v < 100000000; j++) v = v * 10 + (unsigned)(p[j] - '0');
        return h + 4 + v;
    }
    return 0;
}
/* 1 once out[0..n) holds a whole HTTP reply that carries Content-Length: the answer is complete, so there is no need to
   wait for the server to close the connection (a relay that lingers would cost the whole read timeout). */
static int reply_complete(const char *p, unsigned n) { unsigned w = tls_reply_wants(p, n); return w && n >= w; }
extern void (*net_progress)(const char *reply, unsigned have);   /* drivers/net.c */
void uart_puts(const char *s); void uart_dec(unsigned v);
int tls_exchange(const void *request, unsigned request_len, char *out, unsigned max) {
    net_own();
    if (io_write(request, request_len) != 0) return failed();
    int total = 0;
    while ((unsigned)total < max) {
        int r = io_read(out + total, max - (unsigned)total);
        if (r <= 0) break;
        total += r;
        if (net_progress) net_progress(out, (unsigned)total);
        if (reply_complete(out, (unsigned)total)) break;
    }
    int e = io_err();
    if (e != BR_ERR_OK && e != BR_ERR_IO && net_progress && total > 0) {   /* 2026-12-19, a long download (llm_get.c, update.c): every byte here came out of
        a record that checked, and whoever asked goes on from it and proves the whole. It used to go with the connection: on the board the model fell from
        tens of MB back to 1, again and again (Joshua) */
        uart_puts("tls: the connection broke, error "); uart_dec((unsigned)e); uart_puts("; what came is kept\n");
        kept_lport = 0; keep_next = 0; tcp_close(); return total;
    }
    if (e != BR_ERR_OK && e != BR_ERR_IO) return failed();   /* BR_ERR_IO is the plain FIN an HTTP/1.0 server ends with */
    if (total <= 0 && net_last_error() == NET_ERR_REPLY_TIMEOUT) return failed();
    if (keep_next && (e == BR_ERR_OK) && reply_complete(out, (unsigned)total)) { kept_lport = tcp_stream_port(); kept_at = ticks(); }
    else { kept_lport = 0; tcp_close(); }
    keep_next = 0;
    return total;
}
/* 6.18.0: a conversation (IMAP) over the open connection: send everything, read what arrives within ticks, close. */
int tls_send(const void *buf, unsigned n) { return io_write(buf, n) == 0 ? 0 : failed(); }
int tls_recv(char *buf, unsigned max, unsigned ticks) {   /* bytes read, 0 when the peer closed, -1 on an error or nothing within ticks */
    read_ticks = ticks ? ticks : TLS_READ_TICKS;
    int r = io_read(buf, max);
    read_ticks = TLS_READ_TICKS;
    if (r > 0) return r;
    int e = io_err();
    return e == BR_ERR_OK || e == BR_ERR_IO ? 0 : failed();
}
void tls_close(void) { if (mode13) tls13_close(); mode13 = 0; tcp_close(); }
/* 6.20.0: STARTTLS. The TCP connection a plain-text protocol opened (SMTP on 587) becomes TLS, checked against host like
   any other; tls_handshake runs next. */
int tls_upgrade(const char *host) {
    net_own();
    tls_err = 0; read_ticks = TLS_READ_TICKS; mode13 = want13 = 0;   /* STARTTLS stays on TLS 1.2: there is no second connection to fall back on */
    if (!host || !*host) { tls_err = TLS_ERR_CONNECT; tcp_close(); return -1; }
    if (!setup(host)) { tls_err = TLS_ERR_ENTROPY; tcp_close(); return -1; }
    return 0;
}
/* The three steps in one, after a DNS lookup of host (TLS_ERR_DNS when that fails). */
int https_fetch_timeout(const char *host, unsigned short port, const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks) {
    unsigned ip;
    tls_err = 0;
    if (!http_resolve_host(host, &ip)) { tls_err = TLS_ERR_DNS; return -1; }
    if (tls_connect(ip, port, host) < 0 || tls_handshake() < 0) return -1;
    return tls_exchange_timeout(request, request_len, out, max, reply_ticks);
}
int tls_exchange_timeout(const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks) {
    read_ticks = reply_ticks ? reply_ticks : TLS_READ_TICKS;
    int got = tls_exchange(request, request_len, out, max);
    read_ticks = TLS_READ_TICKS;
    return got;
}
/* 15.8.0: one request to host over the kept connection when it is still ours, else a new one (its handshake ticks in
   *hs). A kept connection the server has since closed answers nothing: the request goes once more on a new one. The
   request must not say Connection: close. */
int tls_ask(unsigned ip, unsigned short port, const char *host, const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks, unsigned *hs) {
    net_own();   /* 26.19.0: before `reused` is read: a page load under way may open a connection of its own */
    int reused = kept_lport && kept_lport == tcp_stream_port() && kept_port == port && ticks() - kept_at < KEEP_TICKS;
    for (unsigned k = 0; reused && (host[k] || cur_host[k]); k++) if (host[k] != cur_host[k]) reused = 0;
    if (reused && !tcp_alive(100)) {   /* 21.2.0 keep-alive: the server closed it or went quiet, so a new one straight away */
        kputs("tls: kept connection gone, a new one\n");
        kept_lport = 0; if (mode13) tls13_close(); mode13 = 0; tcp_close(); reused = 0;
    }
    for (int tries = reused ? 2 : 1; tries; tries--, reused = 0) {
        if (reused) kputs("tls: kept connection reused\n");
        else {
            unsigned t0 = ticks();
            int ok = tls_connect(ip, port, host) == 0 && tls_handshake() == 0;
            if (hs) *hs += ticks() - t0;
            if (!ok) return -1;
        }
        keep_next = 1;
        int got = tls_exchange_timeout(request, request_len, out, max, reply_ticks);
        if (got > 0 || !reused) return got;
    }
    return -1;
}
int https_fetch(const char *host, unsigned short port, const void *request, unsigned request_len, char *out, unsigned max) {
    return https_fetch_timeout(host, port, request, request_len, out, max, TLS_READ_TICKS);
}

/* The body of GET https://host/path, like drivers/http.c's http_get. Returns its length, -1 on any failure. */
int https_get(const char *host, unsigned short port, const char *path, char *body, unsigned max) {
    static const char *const parts[] = { "GET ", 0, " HTTP/1.0\r\nHost: ", 0, "\r\nUser-Agent: JoshuaTree/1.0\r\nConnection: close\r\n\r\n" };
    char req[1024]; unsigned n = 0;
    last_status = 0;
    for (int p = 0; p < 5; p++)
        for (const char *s = p == 1 ? path : p == 3 ? host : parts[p]; *s && n < sizeof req - 1; s++) req[n++] = *s;
    unsigned long mark = heap_mark();
    char *raw = kmalloc(max + 2048);
    if (!raw) return -1;
    int got = https_fetch(host, port, req, n, raw, max + 2047), r = -1;
    if (got > 0) {
        raw[got] = 0;
        last_status = http_status_of(raw, (unsigned)got);
        int b = http_body_start(raw, (unsigned)got);
        if (b >= 0) {
            r = got - b; if ((unsigned)r > max) r = (int)max;
            for (int i = 0; i < r; i++) body[i] = raw[b + i];
        } else r = 0;
    }
    heap_release(mark);
    return r;
}

/* 21.1.0: GET http(s)://host:port/path streamed through SHA-256, the body never held whole: `fetch` in the Terminal and
   the lossy-network proof (tools/checks/arm64-lossy-check.py), which sends 100 MB through a link that drops 5% of
   segments. Returns the body's length and fills sha and *status; -1 when the connection or the handshake failed or
   the reply stopped before its Content-Length. */
long net_fetch_sha(const char *host, unsigned short port, const char *path, int tls, unsigned char sha[32], int *status) {
    unsigned ip;
    tls_err = 0; *status = 0;
    if (!http_resolve_host(host, &ip)) { tls_err = TLS_ERR_DNS; return -1; }
    char req[512]; unsigned n = 0;
    static const char *const parts[] = { "GET ", 0, " HTTP/1.1\r\nHost: ", 0, "\r\nUser-Agent: JoshuaTree/1.0\r\nConnection: close\r\n\r\n" };
    for (int p = 0; p < 5; p++)
        for (const char *s = p == 1 ? path : p == 3 ? host : parts[p]; *s && n < sizeof req - 1; s++) req[n++] = *s;
    if (tls) {
        if (tls_connect(ip, port, host) < 0 || tls_handshake() < 0) return -1;
        if (io_write(req, n) != 0) return failed();
    } else {
        if (!tcp_open(ip, port) || !tcp_write(req, n)) return -1;
    }
    static unsigned char buf[4096];
    static char head[1024];
    unsigned hn = 0; int in_body = 0; long body = 0, want = -1;
    br_sha256_context h; br_sha256_init(&h);
    /* 22.0.0: a download waits up to 60 s for its next bytes. Under heavy loss a sender's resend timer doubles each time
       the resend is lost too (1, 2, 4, 8 s), so 10 s ended the 100 MB gate run at 13 MB; real stacks wait minutes. */
    enum { DL_TICKS = 6000 };
    for (;;) {
        int r;
        if (tls) {
            read_ticks = DL_TICKS;
            r = io_read(buf, sizeof buf);
            read_ticks = TLS_READ_TICKS;
            if (r <= 0) { int e = io_err(); if (e != BR_ERR_OK && e != BR_ERR_IO) { failed(); return -1; } break; }
        } else {
            r = tcp_read(buf, sizeof buf, DL_TICKS);
            if (r < 0) { tcp_close(); return -1; }
            if (r == 0) break;
        }
        unsigned i = 0;
        while (!in_body && i < (unsigned)r) {   /* the header, up to its blank line */
            if (hn < sizeof head - 1) head[hn++] = (char)buf[i];
            i++;
            if (hn >= 4 && head[hn - 4] == '\r' && head[hn - 3] == '\n' && head[hn - 2] == '\r' && head[hn - 1] == '\n') {
                head[hn] = 0; in_body = 1;
                *status = http_status_of(head, hn);
                for (unsigned k = 0; k + 16 < hn; k++) {   /* Content-Length, any case */
                    const char *w = "content-length:"; unsigned j = 0;
                    while (w[j] && (head[k + j] | 32) == w[j]) j++;
                    if (w[j]) continue;
                    k += j; while (head[k] == ' ') k++;
                    want = 0; while (head[k] >= '0' && head[k] <= '9') want = want * 10 + (head[k++] - '0');
                    break;
                }
            }
        }
        if (in_body && i < (unsigned)r) { br_sha256_update(&h, buf + i, (unsigned)r - i); body += (long)((unsigned)r - i); }
        if (want >= 0 && body >= want) break;
    }
    if (tls) { kept_lport = 0; tcp_close(); } else tcp_close();
    br_sha256_out(&h, sha);
    if (!in_body || (want >= 0 && body < want)) return -1;
    return body;
}
