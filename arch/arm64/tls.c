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
static struct { char host[128]; int private_only; unsigned at; br_ssl_session_parameters p; } sess[SESS_MAX];
static int sess_slot(const char *host, int private_only) {   /* the slot that holds host's session, or -1 */
    for (int i = 0; i < SESS_MAX; i++) {
        unsigned k = 0; while (k < sizeof sess[i].host - 1 && host[k] && sess[i].host[k] == host[k]) k++;
        if (sess[i].host[0] && !host[k] && !sess[i].host[k] && sess[i].private_only == private_only) return i;
    }
    return -1;
}
static char cur_host[128]; static int cur_private, cur_offered;
static void sess_wipe(int i) { volatile unsigned char *b = (volatile unsigned char *)&sess[i]; for (unsigned k = 0; k < sizeof sess[i]; k++) b[k] = 0; }
static void sess_keep(void) {   /* after a handshake: resumed (logged) or new (kept) */
    br_ssl_session_parameters now;
    br_ssl_engine_get_session_parameters(&sc.eng, &now);
    int i = sess_slot(cur_host, cur_private);
    if (cur_offered && i >= 0 && now.session_id_len && now.session_id_len == sess[i].p.session_id_len) {
        unsigned k = 0; while (k < now.session_id_len && now.session_id[k] == sess[i].p.session_id[k]) k++;
        if (k == now.session_id_len) { kputs("tls: session resumed for "); kputs(cur_host); kputs("\n"); return; }
    }
    if (!now.session_id_len) return;   /* the server keeps no sessions */
    if (i < 0) { i = 0; for (int j = 1; j < SESS_MAX; j++) if (sess[j].at < sess[i].at || !sess[j].host[0]) i = j; }   /* a free slot, else the oldest */
    sess_wipe(i);
    for (unsigned k = 0; k < sizeof sess[i].host - 1 && cur_host[k]; k++) sess[i].host[k] = cur_host[k];
    sess[i].private_only = cur_private; sess[i].at = ticks(); sess[i].p = now;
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
/* 13.19.0: the relay CA from the card (JT/RELAYTA.BIN, cardkeys.h), when there is one, is the only anchor that can vouch
   for the relay: a release image is built with no private anchor at all, and a dev image's built-in one gives way to
   the card's, so a CA renewed on the Mac and written by flash-pi.sh wins without a rebuild. */
#include "cardkeys.h"
static unsigned char card_ta_buf[2048];
static br_x509_trust_anchor card_ta;
static int card_ta_ok;
int tls_card_anchor(const unsigned char *b, unsigned n) {
    struct cardta t;
    if (n > sizeof card_ta_buf || !cardta_parse(b, n, &t)) return 0;
    for (unsigned i = 0; i < n; i++) card_ta_buf[i] = b[i];
    card_ta.dn.data = card_ta_buf + t.dn_at; card_ta.dn.len = t.dn_len;
    card_ta.flags = BR_X509_TA_CA;
    if (t.type == 1) {
        card_ta.pkey.key_type = BR_KEYTYPE_RSA;
        card_ta.pkey.key.rsa.n = card_ta_buf + t.a_at; card_ta.pkey.key.rsa.nlen = t.a_len;
        card_ta.pkey.key.rsa.e = card_ta_buf + t.b_at; card_ta.pkey.key.rsa.elen = t.b_len;
    } else {
        card_ta.pkey.key_type = BR_KEYTYPE_EC;
        card_ta.pkey.key.ec.curve = (int)t.curve;
        card_ta.pkey.key.ec.q = card_ta_buf + t.a_at; card_ta.pkey.key.ec.qlen = t.a_len;
    }
    card_ta_ok = 1;
    return 1;
}
static int setup(const char *host, int private_only) {
    static const uint16_t suites[] = {
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA, BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA,
        BR_TLS_RSA_WITH_AES_128_GCM_SHA256, BR_TLS_RSA_WITH_AES_128_CBC_SHA256, BR_TLS_RSA_WITH_AES_128_CBC_SHA };
    static const br_hash_class *const hashes[] = { &br_md5_vtable, &br_sha1_vtable, &br_sha224_vtable, &br_sha256_vtable, &br_sha384_vtable, &br_sha512_vtable };
    br_ssl_client_zero(&sc);
    br_ssl_engine_set_versions(&sc.eng, BR_TLS12, BR_TLS12);
    /* The relay's own CA (TLS_TA, the anchors from TAS_PRIVATE on) is the only one that can vouch for the relay. */
    if (private_only && card_ta_ok) br_x509_minimal_init(&xc, &br_sha256_vtable, &card_ta, 1);
    else br_x509_minimal_init(&xc, &br_sha256_vtable, private_only ? TAS + TAS_PRIVATE : TAS, private_only ? TAS_NUM - TAS_PRIVATE : TAS_NUM);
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
    int i = sess_slot(host, private_only); cur_offered = 0;
    if (i >= 0 && ticks() - sess[i].at > SESS_TICKS) { sess_wipe(i); i = -1; }   /* an hour old: a full handshake again */
    if (i >= 0) { br_ssl_engine_set_session_parameters(&sc.eng, &sess[i].p); cur_offered = 1; }
    unsigned k = 0; for (; k < sizeof cur_host - 1 && host[k]; k++) cur_host[k] = host[k];
    cur_host[k] = 0; cur_private = private_only;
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
    int e = br_ssl_engine_last_error(&sc.eng);
    tls_err = e != BR_ERR_OK && e != BR_ERR_IO ? e : net_last_error() == NET_ERR_REPLY_TIMEOUT ? TLS_ERR_TIMEOUT : TLS_ERR_CONNECT;
    tcp_close();
    return -1;
}
static int connect_with(unsigned ip, unsigned short port, const char *host, int private_only) {
    kept_lport = 0; kept_port = port;
    tls_err = 0; read_ticks = TLS_READ_TICKS;
    if (!host || !*host) { tls_err = TLS_ERR_CONNECT; return -1; }   /* no name would mean no name check */
    if (!tcp_open(ip, port)) { tls_err = TLS_ERR_CONNECT; return -1; }
    if (!setup(host, private_only)) { tls_err = TLS_ERR_ENTROPY; tcp_close(); return -1; }
    return 0;
}
int tls_connect(unsigned ip, unsigned short port, const char *host) { return connect_with(ip, port, host, 0); }
/* The Claude relay (ask.c): whatever address it was found at, its certificate must name `name` and chain to the
   private CA alone. */
int tls_connect_private(unsigned ip, unsigned short port, const char *name) { return connect_with(ip, port, name, 1); }
int tls_handshake(void) {
    if (br_sslio_flush(&ioc) != 0) {   /* nothing to send yet, so flush runs the handshake and no more */
        int i = sess_slot(cur_host, cur_private); if (cur_offered && i >= 0) sess_wipe(i);   /* a refused resumption is not offered again */
        return failed();
    }
    sess_keep();
    return 0;
}
/* 1 once out[0..n) holds a whole HTTP reply that carries Content-Length: the answer is complete, so there is no need to
   wait for the server to close the connection (a relay that lingers would cost the whole read timeout). */
static int reply_complete(const char *p, unsigned n) {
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
        return n >= h + 4 + v;
    }
    return 0;
}
int tls_exchange(const void *request, unsigned request_len, char *out, unsigned max) {
    if (br_sslio_write_all(&ioc, request, request_len) != 0 || br_sslio_flush(&ioc) != 0) return failed();
    int total = 0;
    while ((unsigned)total < max) {
        int r = br_sslio_read(&ioc, out + total, max - (unsigned)total);
        if (r <= 0) break;
        total += r;
        if (reply_complete(out, (unsigned)total)) break;
    }
    int e = br_ssl_engine_last_error(&sc.eng);
    if (e != BR_ERR_OK && e != BR_ERR_IO) return failed();   /* BR_ERR_IO is the plain FIN an HTTP/1.0 server ends with */
    if (total <= 0 && net_last_error() == NET_ERR_REPLY_TIMEOUT) return failed();
    if (keep_next && (e == BR_ERR_OK) && reply_complete(out, (unsigned)total)) { kept_lport = tcp_stream_port(); kept_at = ticks(); }
    else { kept_lport = 0; tcp_close(); }
    keep_next = 0;
    return total;
}
/* 6.18.0: a conversation (IMAP) over the open connection: send everything, read what arrives within ticks, close. */
int tls_send(const void *buf, unsigned n) { return br_sslio_write_all(&ioc, buf, n) == 0 && br_sslio_flush(&ioc) == 0 ? 0 : failed(); }
int tls_recv(char *buf, unsigned max, unsigned ticks) {   /* bytes read, 0 when the peer closed, -1 on an error or nothing within ticks */
    read_ticks = ticks ? ticks : TLS_READ_TICKS;
    int r = br_sslio_read(&ioc, buf, max);
    read_ticks = TLS_READ_TICKS;
    if (r > 0) return r;
    int e = br_ssl_engine_last_error(&sc.eng);
    return e == BR_ERR_OK || e == BR_ERR_IO ? 0 : failed();
}
void tls_close(void) { tcp_close(); }
/* 6.20.0: STARTTLS. The TCP connection a plain-text protocol opened (SMTP on 587) becomes TLS, checked against host like
   any other; tls_handshake runs next. */
int tls_upgrade(const char *host) {
    tls_err = 0; read_ticks = TLS_READ_TICKS;
    if (!host || !*host) { tls_err = TLS_ERR_CONNECT; tcp_close(); return -1; }
    if (!setup(host, 0)) { tls_err = TLS_ERR_ENTROPY; tcp_close(); return -1; }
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
    int reused = kept_lport && kept_lport == tcp_stream_port() && kept_port == port && ticks() - kept_at < KEEP_TICKS;
    for (unsigned k = 0; reused && (host[k] || cur_host[k]); k++) if (host[k] != cur_host[k]) reused = 0;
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
