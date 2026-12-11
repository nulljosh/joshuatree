/* TLS 1.3 for the Pi (22's network you can lean on, 21.1.0): a client after RFC 8446, built from BearSSL's primitives,
   since BearSSL itself stops at TLS 1.2. tls.c opens the TCP stream and readies the X.509 checker (trust anchors, time,
   the host name), then calls tls13_handshake. One full handshake, no resumption, no early data, no client
   certificate (a server that asks gets an empty one):
     - ClientHello: TLS 1.3, with 1.2 listed after it so a 1.2 server answers rather than refuses (supported_versions), TLS_AES_128_GCM_SHA256 and TLS_CHACHA20_POLY1305_SHA256 (both
       SHA-256), key shares for X25519 and P-256 at once so no server needs a HelloRetryRequest, the host name (SNI),
       and signatures by ECDSA P-256/P-384 or RSA-PSS;
     - ServerHello: a reply with no supported_versions is a TLS 1.2 server: 1 goes back and tls.c starts again with
       BearSSL's TLS 1.2 on a new connection. A 1.2 reply whose random ends in DOWNGRD\x01 is refused: the server
       speaks 1.3, so someone in the middle took it out. A HelloRetryRequest also goes to 1.2;
     - the key schedule (HKDF-SHA256 over the ECDHE secret), then the encrypted EncryptedExtensions, Certificate (the
       chain goes through BearSSL's X.509 minimal engine, so it is checked exactly as a TLS 1.2 chain is),
       CertificateVerify (the server's signature over the transcript) and Finished (its MAC), then ours;
     - records after that: application data, close_notify, NewSessionTicket ignored, KeyUpdate followed.
   Errors are BearSSL's codes (tls_last_error): 62 an untrusted chain, 27 a bad signature, 24 a bad Finished.
   Resumption (the 6.45.0 promise, kept under 1.3): a server's NewSessionTicket is kept per host name, four hosts, an
   hour at most, and offered once on the next connection to that exact name (psk_dhe_ke, so a fresh X25519 exchange
   still runs); a server that takes it skips the certificate and its signature, the slow part on a Pi.
   Checked by arm64-tls-check.py (a TLS 1.3 server, and the refusals) and arm64-lossy-check.py with LOSSY_TLS=1. */
#include <stddef.h>
#include "bearssl.h"
#include "../../drivers/net.h"
#include "rng.h"

void kputs(const char *s);
unsigned int ticks(void);   /* ip.c, 100 a second */

#define HS_MAX 24576      /* a handshake message, the server's certificate chain the big one */
#define REC_MAX (16384 + 256)
static unsigned char rec[5 + REC_MAX];             /* one record as it came */
static unsigned char hs[HS_MAX]; static unsigned hs_n;   /* handshake bytes not yet parsed */
static unsigned char app[REC_MAX]; static unsigned app_at, app_n;   /* plaintext read and not yet handed over */
static br_sha256_context tr;                        /* the transcript */
static int t13_err;
static unsigned read_ticks;

struct dir { unsigned char key[32], iv[12]; unsigned long seq; int on; };
static struct dir rd, wr;
static int suite;                                   /* 0x1301 AES-128-GCM or 0x1303 ChaCha20-Poly1305 */
static unsigned char secret_c[32], secret_s[32];    /* the traffic secrets in use, for KeyUpdate */

int tls13_error(void) { return t13_err; }
static int fail(int e) { if (!t13_err) t13_err = e; return -1; }
static void wipe(void *p, unsigned n) { volatile unsigned char *q = p; while (n--) *q++ = 0; }
static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned be24(const unsigned char *p) { return (unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2]; }

/* ---- tickets ---- */
#define TK_MAX 4
#define TK_LEN 512
#define TK_TICKS (60u * 60 * 100)
static struct tk { char host[64]; unsigned at, life, age_add, len; int suite; unsigned char psk[32], t[TK_LEN]; } tk[TK_MAX];
static unsigned char res_master[32]; static char cur[64];
static int tk_find(const char *h) {
    for (int i = 0; i < TK_MAX; i++) {
        unsigned k = 0; while (k < 63 && h[k] && tk[i].host[k] == h[k]) k++;
        if (tk[i].len && (k == 63 || (!h[k] && !tk[i].host[k]))) return i;
    }
    return -1;
}
static void tk_wipe(int i) { volatile unsigned char *b = (volatile unsigned char *)&tk[i]; for (unsigned k = 0; k < sizeof tk[i]; k++) b[k] = 0; }

/* ---- HKDF-SHA256 and the TLS 1.3 labels ---- */
static void hmac(const unsigned char *key, unsigned klen, const void *a, unsigned alen, const void *b, unsigned blen, unsigned char out[32]) {
    br_hmac_key_context kc; br_hmac_context hc;
    br_hmac_key_init(&kc, &br_sha256_vtable, key, klen);
    br_hmac_init(&hc, &kc, 0);
    if (alen) br_hmac_update(&hc, a, alen);
    if (blen) br_hmac_update(&hc, b, blen);
    br_hmac_out(&hc, out);
}
static void extract(const unsigned char *salt, unsigned slen, const unsigned char *ikm, unsigned ilen, unsigned char prk[32]) {
    static const unsigned char zero[32];
    hmac(slen ? salt : zero, slen ? slen : 32, ikm, ilen, 0, 0, prk);
}
static void expand_label(const unsigned char prk[32], const char *label, const unsigned char *ctx, unsigned clen, unsigned char *out, unsigned len) {
    unsigned char info[2 + 1 + 6 + 32 + 1 + 32]; unsigned n = 0, ll = 0;
    while (label[ll]) ll++;
    info[n++] = (unsigned char)(len >> 8); info[n++] = (unsigned char)len;
    info[n++] = (unsigned char)(6 + ll);
    for (const char *p = "tls13 "; *p; p++) info[n++] = (unsigned char)*p;
    for (unsigned i = 0; i < ll; i++) info[n++] = (unsigned char)label[i];
    info[n++] = (unsigned char)clen;
    for (unsigned i = 0; i < clen; i++) info[n++] = ctx[i];
    unsigned char t[32]; unsigned done = 0, tl = 0;
    for (unsigned char c = 1; done < len; c++) {   /* T(i) = HMAC(PRK, T(i-1) | info | i) */
        unsigned char in[32 + sizeof info + 1]; unsigned m = 0;
        for (unsigned i = 0; i < tl; i++) in[m++] = t[i];
        for (unsigned i = 0; i < n; i++) in[m++] = info[i];
        in[m++] = c;
        hmac(prk, 32, in, m, 0, 0, t); tl = 32;
        for (unsigned i = 0; i < 32 && done < len; i++) out[done++] = t[i];
    }
    wipe(t, sizeof t);
}
static void th(unsigned char out[32]) { br_sha256_out(&tr, out); }   /* the transcript's hash so far; tr goes on */
static void derive(const unsigned char sec[32], const char *label, const unsigned char hash[32], unsigned char out[32]) { expand_label(sec, label, hash, 32, out, 32); }
static void keys_from(struct dir *d, const unsigned char sec[32]) {
    expand_label(sec, "key", 0, 0, d->key, suite == 0x1303 ? 32 : 16);
    expand_label(sec, "iv", 0, 0, d->iv, 12);
    d->seq = 0; d->on = 1;
}

/* ---- records ---- */
static int send_raw(const unsigned char *p, unsigned n) { return tcp_write(p, n) ? 0 : fail(BR_ERR_IO); }
static int read_full(unsigned char *p, unsigned n) {
    while (n) {
        int r = tcp_read(p, n, read_ticks);
        if (r <= 0) return fail(BR_ERR_IO);
        p += r; n -= (unsigned)r;
    }
    return 0;
}
static void nonce_of(const struct dir *d, unsigned char nonce[12]) {
    for (int i = 0; i < 12; i++) nonce[i] = d->iv[i];
    for (int i = 0; i < 8; i++) nonce[11 - i] ^= (unsigned char)(d->seq >> (8 * i));
}
static int seal(struct dir *d, unsigned char *body, unsigned n, const unsigned char hdr[5], unsigned char tag[16]) {   /* in place */
    unsigned char nonce[12]; nonce_of(d, nonce);
    if (suite == 0x1303) br_poly1305_ctmul_run(d->key, nonce, body, n, hdr, 5, tag, br_chacha20_ct_run, 1);
    else {
        br_aes_ct_ctr_keys k; br_gcm_context g;
        br_aes_ct_ctr_init(&k, d->key, 16); br_gcm_init(&g, &k.vtable, &br_ghash_ctmul32);
        br_gcm_reset(&g, nonce, 12); br_gcm_aad_inject(&g, hdr, 5); br_gcm_flip(&g);
        br_gcm_run(&g, 1, body, n); br_gcm_get_tag(&g, tag);
    }
    d->seq++;
    return 0;
}
static int open_rec(struct dir *d, unsigned char *body, unsigned n, const unsigned char hdr[5]) {   /* n counts the tag; 0 when it checks */
    if (n < 17) return fail(BR_ERR_BAD_LENGTH);
    unsigned char nonce[12], tag[16]; nonce_of(d, nonce);
    unsigned m = n - 16;
    if (suite == 0x1303) {
        br_poly1305_ctmul_run(d->key, nonce, body, m, hdr, 5, tag, br_chacha20_ct_run, 0);
        unsigned diff = 0; for (int i = 0; i < 16; i++) diff |= tag[i] ^ body[m + (unsigned)i];
        if (diff) return fail(BR_ERR_BAD_MAC);
    } else {
        br_aes_ct_ctr_keys k; br_gcm_context g;
        br_aes_ct_ctr_init(&k, d->key, 16); br_gcm_init(&g, &k.vtable, &br_ghash_ctmul32);
        br_gcm_reset(&g, nonce, 12); br_gcm_aad_inject(&g, hdr, 5); br_gcm_flip(&g);
        br_gcm_run(&g, 0, body, m);
        if (!br_gcm_check_tag(&g, body + m)) return fail(BR_ERR_BAD_MAC);
    }
    d->seq++;
    return 0;
}
static int send_rec(int type, const unsigned char *p, unsigned n) {   /* plaintext before the keys, sealed after */
    static unsigned char out[5 + 16384 + 1 + 16];
    while (1) {
        unsigned c = n > 16384 ? 16384 : n, len = wr.on ? c + 1 + 16 : c;
        out[0] = (unsigned char)(wr.on ? 23 : type); out[1] = 3; out[2] = wr.on ? 3 : 1; out[3] = (unsigned char)(len >> 8); out[4] = (unsigned char)len;
        for (unsigned i = 0; i < c; i++) out[5 + i] = p[i];
        if (wr.on) { out[5 + c] = (unsigned char)type; seal(&wr, out + 5, c + 1, out, out + 5 + c + 1); }
        if (send_raw(out, 5 + len) < 0) return -1;
        p += c; n -= c;
        if (!n) return 0;
    }
}
/* The next record's content type and plaintext (in rec + 5, length *len); change_cipher_spec is skipped. */
static int next_rec(int *type, unsigned *len) {
    for (;;) {
        if (read_full(rec, 5) < 0) return -1;
        unsigned n = be16(rec + 3);
        if (n > REC_MAX) return fail(BR_ERR_TOO_LARGE);
        if (read_full(rec + 5, n) < 0) return -1;
        if (rec[0] == 20) continue;   /* the middlebox-compatibility ChangeCipherSpec: nothing in it */
        if (!rd.on || rec[0] != 23) { *type = rec[0]; *len = n; return 0; }
        if (open_rec(&rd, rec + 5, n, rec) < 0) return -1;
        unsigned m = n - 16;
        while (m && !rec[5 + m - 1]) m--;   /* the padding, then the real type */
        if (!m) return fail(BR_ERR_BAD_PARAM);
        *type = rec[5 + m - 1]; *len = m - 1;
        return 0;
    }
}
static int alert_in(const unsigned char *p, unsigned n) {   /* close_notify ends it quietly (1), anything else is fatal */
    if (n >= 2 && p[1] == 0) return 1;
    return fail(BR_ERR_RECV_FATAL_ALERT + (n >= 2 ? p[1] : 0));
}
/* One whole handshake message: its type and body (in hs, from *at, length *len). Messages may share a record or span
   several; parsed bytes are dropped on the next call. */
static unsigned hs_drop;
static int next_hs(int *type, unsigned *at, unsigned *len) {
    if (hs_drop) { for (unsigned i = hs_drop; i < hs_n; i++) hs[i - hs_drop] = hs[i]; hs_n -= hs_drop; hs_drop = 0; }
    for (;;) {
        if (hs_n >= 4) {
            unsigned l = be24(hs + 1);
            if (4 + l > HS_MAX) return fail(BR_ERR_TOO_LARGE);
            if (hs_n >= 4 + l) { *type = hs[0]; *at = 4; *len = l; hs_drop = 4 + l; return 0; }
        }
        int t; unsigned n;
        if (next_rec(&t, &n) < 0) return -1;
        if (t == 21) { alert_in(rec + 5, n); return fail(t13_err ? t13_err : BR_ERR_RECV_FATAL_ALERT); }
        if (t != 22) return fail(BR_ERR_UNEXPECTED);
        if (hs_n + n > HS_MAX) return fail(BR_ERR_TOO_LARGE);
        for (unsigned i = 0; i < n; i++) hs[hs_n + i] = rec[5 + i];
        hs_n += n;
    }
}

/* ---- the handshake ---- */
static unsigned char sk25519[32], sk256[32], pub256[65];
static int offered = -1;   /* the ticket slot this hello offers, or -1 */
static unsigned put(unsigned char *o, unsigned n, const void *p, unsigned len) { for (unsigned i = 0; i < len; i++) o[n + i] = ((const unsigned char *)p)[i]; return n + len; }
static unsigned put16(unsigned char *o, unsigned n, unsigned v) { o[n] = (unsigned char)(v >> 8); o[n + 1] = (unsigned char)v; return n + 2; }
static void expand_label(const unsigned char prk[32], const char *label, const unsigned char *ctx, unsigned clen, unsigned char *out, unsigned len);
static void extract(const unsigned char *salt, unsigned slen, const unsigned char *ikm, unsigned ilen, unsigned char prk[32]);
static void hmac(const unsigned char *key, unsigned klen, const void *a, unsigned alen, const void *b, unsigned blen, unsigned char out[32]);
static const unsigned char empty_hash[32] = { 0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
                                              0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55 };
static int client_hello(const char *host) {
    static unsigned char m[512 + 8 + TK_LEN + 64];
    unsigned char rnd[32], pub25519[32];
    if (!tls_entropy(rnd, 32) || !tls_entropy(sk25519, 32) || !tls_entropy(sk256, 32)) return fail(BR_ERR_BAD_PARAM);
    sk256[0] &= 0x7F;   /* under the P-256 order */
    unsigned char nine[32] = { 9 };
    for (int i = 0; i < 32; i++) pub25519[i] = nine[i];
    if (!br_ec_c25519_m31.mul(pub25519, 32, sk25519, 32, BR_EC_curve25519)) return fail(BR_ERR_BAD_PARAM);
    if (br_ec_p256_m31.mulgen(pub256, sk256, 32, BR_EC_secp256r1) != 65) return fail(BR_ERR_BAD_PARAM);
    unsigned hl = 0; while (host[hl]) hl++;
    if (hl > 200) return fail(BR_ERR_BAD_PARAM);
    unsigned n = 4;
    m[n++] = 3; m[n++] = 3;                        /* legacy_version */
    n = put(m, n, rnd, 32);
    m[n++] = 0;                                    /* no legacy session id */
    static const unsigned short cs[] = { 0x1301, 0x1303, 0xC02B, 0xC02F, 0xC02C, 0xC030 };   /* 1.3's two, then 1.2's ECDHE GCM so a 1.2 server can answer */
    n = put16(m, n, 2 * 6); for (int i = 0; i < 6; i++) n = put16(m, n, cs[i]);
    m[n++] = 1; m[n++] = 0;                        /* compression: null */
    unsigned ext = n; n += 2;
    n = put16(m, n, 0x0000); n = put16(m, n, hl + 5); n = put16(m, n, hl + 3); m[n++] = 0; n = put16(m, n, hl); n = put(m, n, host, hl);   /* server_name */
    n = put16(m, n, 0x000a); n = put16(m, n, 6); n = put16(m, n, 4); n = put16(m, n, 0x001d); n = put16(m, n, 0x0017);   /* supported_groups */
    static const unsigned short sigs[] = { 0x0403, 0x0503, 0x0804, 0x0805, 0x0806, 0x0401, 0x0501, 0x0601 };
    n = put16(m, n, 0x000d); n = put16(m, n, 2 + 2 * 8); n = put16(m, n, 2 * 8);
    for (int i = 0; i < 8; i++) n = put16(m, n, sigs[i]);                                                            /* signature_algorithms */
    n = put16(m, n, 0x002b); n = put16(m, n, 5); m[n++] = 4; n = put16(m, n, 0x0304); n = put16(m, n, 0x0303);        /* supported_versions: 1.3, then 1.2 */
    n = put16(m, n, 0x0033); n = put16(m, n, 2 + 4 + 32 + 4 + 65); n = put16(m, n, 4 + 32 + 4 + 65);
    n = put16(m, n, 0x001d); n = put16(m, n, 32); n = put(m, n, pub25519, 32);
    n = put16(m, n, 0x0017); n = put16(m, n, 65); n = put(m, n, pub256, 65);                                         /* key_share */
    offered = tk_find(host);
    if (offered >= 0 && (ticks() - tk[offered].at > tk[offered].life || (tk[offered].suite != 0x1301 && tk[offered].suite != 0x1303))) { tk_wipe(offered); offered = -1; }
    if (offered >= 0) {   /* the ticket, last of all (RFC 8446 4.2.11), its binder a MAC over the hello so far */
        struct tk *t = &tk[offered];
        n = put16(m, n, 0x002d); n = put16(m, n, 2); m[n++] = 1; m[n++] = 1;                                          /* psk_key_exchange_modes: psk_dhe_ke */
        unsigned age = (ticks() - t->at) * 10 + t->age_add;
        n = put16(m, n, 0x0029); n = put16(m, n, 2 + 2 + t->len + 4 + 2 + 1 + 32);
        n = put16(m, n, 2 + t->len + 4); n = put16(m, n, t->len); n = put(m, n, t->t, t->len);
        m[n++] = (unsigned char)(age >> 24); m[n++] = (unsigned char)(age >> 16); m[n++] = (unsigned char)(age >> 8); m[n++] = (unsigned char)age;
        unsigned binders = n; n += 2 + 1 + 32;
        put16(m, ext, n - ext - 2);
        m[0] = 1; m[1] = (unsigned char)((n - 4) >> 16); m[2] = (unsigned char)((n - 4) >> 8); m[3] = (unsigned char)(n - 4);
        unsigned char early[32], bk[32], fk[32], h[32];
        extract(0, 0, t->psk, 32, early);
        expand_label(early, "res binder", empty_hash, 32, bk, 32);
        expand_label(bk, "finished", 0, 0, fk, 32);
        br_sha256_context c; br_sha256_init(&c); br_sha256_update(&c, m, binders); br_sha256_out(&c, h);
        put16(m, binders, 33); m[binders + 2] = 32; hmac(fk, 32, h, 32, 0, 0, m + binders + 3);
        wipe(early, 32); wipe(bk, 32); wipe(fk, 32);
    } else {
        put16(m, ext, n - ext - 2);
        m[0] = 1; m[1] = (unsigned char)((n - 4) >> 16); m[2] = (unsigned char)((n - 4) >> 8); m[3] = (unsigned char)(n - 4);
    }
    br_sha256_update(&tr, m, n);
    return send_rec(22, m, n);
}
/* 0 TLS 1.3 and the shared secret in ecdhe, 1 a TLS 1.2 (or retry) answer, -1 refused. */
static int resumed;
static int server_hello(unsigned char ecdhe[32]) {
    resumed = 0;
    int t; unsigned at, len;
    if (next_hs(&t, &at, &len) < 0) return -1;
    const unsigned char *p = hs + at;
    if (t != 2 || len < 38) return fail(BR_ERR_UNEXPECTED);
    static const unsigned char hrr[32] = { 0xCF,0x21,0xAD,0x74,0xE5,0x9A,0x61,0x11,0xBE,0x1D,0x8C,0x02,0x1E,0x65,0xB8,0x91,
                                           0xC2,0xA2,0x11,0x16,0x7A,0xBB,0x8C,0x5E,0x07,0x9E,0x09,0xE2,0xC8,0xA8,0x33,0x9C };
    unsigned k = 0; while (k < 32 && p[2 + k] == hrr[k]) k++;
    if (k == 32) return 1;   /* HelloRetryRequest: our two shares did not suit it; TLS 1.2 instead */
    unsigned o = 34, sid = p[o]; o += 1 + sid;
    if (o + 3 > len) return fail(BR_ERR_BAD_LENGTH);
    unsigned cs = be16(p + o); o += 3;
    int v13 = 0; unsigned group = 0; const unsigned char *share = 0; unsigned share_n = 0;
    if (o + 2 <= len) {
        unsigned end = o + 2 + be16(p + o); o += 2;
        if (end > len) return fail(BR_ERR_BAD_LENGTH);
        while (o + 4 <= end) {
            unsigned et = be16(p + o), el = be16(p + o + 2); o += 4;
            if (o + el > end) return fail(BR_ERR_BAD_LENGTH);
            if (et == 0x002b && el == 2 && be16(p + o) == 0x0304) v13 = 1;
            if (et == 0x0029 && el == 2 && be16(p + o) == 0 && offered >= 0) resumed = 1;
            if (et == 0x0033 && el >= 4) { group = be16(p + o); share_n = be16(p + o + 2); share = p + o + 4; if (4 + share_n > el) return fail(BR_ERR_BAD_LENGTH); }
            o += el;
        }
    }
    if (!v13) {   /* TLS 1.2. RFC 8446 4.1.3: a server that speaks 1.3 marks a 1.2 answer; then someone stripped ours */
        static const char down[] = "DOWNGRD\x01";
        unsigned d = 0; while (d < 8 && p[2 + 24 + d] == (unsigned char)down[d]) d++;
        if (d == 8) return fail(BR_ERR_BAD_HANDSHAKE);
        return 1;
    }
    if (cs != 0x1301 && cs != 0x1303) return fail(BR_ERR_BAD_CIPHER_SUITE);
    suite = (int)cs;
    if (resumed && tk[offered].suite != suite) return fail(BR_ERR_BAD_HANDSHAKE);   /* a ticket only goes with its own suite */
    br_sha256_update(&tr, hs, 4 + len);
    if (group == 0x001d && share_n == 32) {
        for (int i = 0; i < 32; i++) ecdhe[i] = share[i];
        if (!br_ec_c25519_m31.mul(ecdhe, 32, sk25519, 32, BR_EC_curve25519)) return fail(BR_ERR_INVALID_ALGORITHM);
        unsigned z = 0; for (int i = 0; i < 32; i++) z |= ecdhe[i];
        if (!z) return fail(BR_ERR_INVALID_ALGORITHM);   /* RFC 7748: an all-zero secret is a bad point */
    } else if (group == 0x0017 && share_n == 65) {
        unsigned char pt[65];
        for (int i = 0; i < 65; i++) pt[i] = share[i];
        if (!br_ec_p256_m31.mul(pt, 65, sk256, 32, BR_EC_secp256r1)) return fail(BR_ERR_INVALID_ALGORITHM);
        for (int i = 0; i < 32; i++) ecdhe[i] = pt[1 + i];
        wipe(pt, sizeof pt);
    } else return fail(BR_ERR_INVALID_ALGORITHM);
    wipe(sk25519, 32); wipe(sk256, 32);
    return 0;
}
/* The chain through BearSSL's X.509 engine, as tls.c has it set up (anchors, time, the host name). */
static int certificate(const br_x509_class **xv, const char *host, const unsigned char *p, unsigned len) {
    if (len < 4) return fail(BR_ERR_BAD_LENGTH);
    unsigned o = 1 + p[0];
    if (o + 3 > len) return fail(BR_ERR_BAD_LENGTH);
    unsigned end = o + 3 + be24(p + o); o += 3;
    if (end > len) return fail(BR_ERR_BAD_LENGTH);
    (*xv)->start_chain(xv, host);
    int certs = 0;
    while (o + 3 <= end) {
        unsigned cl = be24(p + o); o += 3;
        if (o + cl + 2 > end) return fail(BR_ERR_BAD_LENGTH);
        (*xv)->start_cert(xv, cl); (*xv)->append(xv, p + o, cl); (*xv)->end_cert(xv);
        o += cl; o += 2 + be16(p + o);   /* the entry's extensions */
        certs++;
    }
    unsigned e = (*xv)->end_chain(xv);
    if (!certs) return fail(BR_ERR_BAD_HANDSHAKE);
    if (e) return fail((int)e);
    return 0;
}
static int cert_verify(const br_x509_class **xv, const unsigned char *p, unsigned len, const unsigned char hash[32]) {
    if (len < 4) return fail(BR_ERR_BAD_LENGTH);
    unsigned scheme = be16(p), sl = be16(p + 2);
    if (4 + sl > len) return fail(BR_ERR_BAD_LENGTH);
    const unsigned char *sig = p + 4;
    unsigned usages; const br_x509_pkey *pk = (*xv)->get_pkey(xv, &usages);
    if (!pk || !(usages & BR_KEYTYPE_SIGN)) return fail(BR_ERR_BAD_SIGNATURE);
    unsigned char msg[64 + 33 + 1 + 32]; unsigned n = 0;   /* 64 spaces, the context string, a zero, the transcript hash */
    for (int i = 0; i < 64; i++) msg[n++] = ' ';
    for (const char *s = "TLS 1.3, server CertificateVerify"; *s; s++) msg[n++] = (unsigned char)*s;
    msg[n++] = 0;
    for (int i = 0; i < 32; i++) msg[n++] = hash[i];
    const br_hash_class *hc = scheme == 0x0503 || scheme == 0x0805 ? &br_sha384_vtable : scheme == 0x0806 ? &br_sha512_vtable : &br_sha256_vtable;
    br_hash_compat_context c; unsigned char d[64];
    hc->init(&c.vtable); hc->update(&c.vtable, msg, n); hc->out(&c.vtable, d);
    unsigned dl = (unsigned)((hc->desc >> BR_HASHDESC_OUT_OFF) & BR_HASHDESC_OUT_MASK);
    if ((scheme == 0x0403 || scheme == 0x0503) && pk->key_type == BR_KEYTYPE_EC) {
        if (br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, d, dl, &pk->key.ec, sig, sl)) return 0;
    } else if ((scheme == 0x0804 || scheme == 0x0805 || scheme == 0x0806) && pk->key_type == BR_KEYTYPE_RSA) {
        if (br_rsa_i31_pss_vrfy(sig, sl, hc, hc, d, dl, &pk->key.rsa)) return 0;
    }
    return fail(BR_ERR_BAD_SIGNATURE);
}
/* 0: TLS 1.3 is up; 1: the server answered TLS 1.2 (or asked for a retry), so tls.c should start again with BearSSL on
   a new connection; -1: refused, tls13_error says why. */
int tls13_handshake(const br_x509_class **xv, const char *host, unsigned ticks_per_read) {
    t13_err = 0; hs_n = hs_drop = 0; app_at = app_n = 0; rd.on = wr.on = 0; read_ticks = ticks_per_read;
    br_sha256_init(&tr);
    if (client_hello(host) < 0) return -1;
    unsigned char ecdhe[32], early[32], der[32], hsec[32], ms[32], h[32], c_hs[32], s_hs[32];
    static const unsigned char zeros[32];
    unsigned hl = 0; for (; hl < 63 && host[hl]; hl++) cur[hl] = host[hl];
    cur[hl] = 0;
    int r = server_hello(ecdhe);
    if (offered >= 0) { int was = offered; if (r) { tk_wipe(was); offered = -1; return r; } }   /* a ticket is offered once */
    if (r) return r;
    extract(0, 0, resumed ? tk[offered].psk : zeros, 32, early);
    if (offered >= 0) { tk_wipe(offered); offered = -1; }
    derive(early, "derived", empty_hash, der);
    extract(der, 32, ecdhe, 32, hsec);
    th(h);
    derive(hsec, "c hs traffic", h, c_hs); derive(hsec, "s hs traffic", h, s_hs);
    keys_from(&rd, s_hs);
    int t; unsigned at, len, asked = 0, have_cert = 0;
    for (;;) {   /* EncryptedExtensions, maybe CertificateRequest, Certificate, CertificateVerify, Finished */
        if (next_hs(&t, &at, &len) < 0) return -1;
        if (t == 20) break;
        if (t == 8) { br_sha256_update(&tr, hs, 4 + len); continue; }                 /* EncryptedExtensions */
        if (t == 13) { asked = 1; br_sha256_update(&tr, hs, 4 + len); continue; }     /* CertificateRequest: we have none */
        if (t == 11) {
            if (resumed) return fail(BR_ERR_UNEXPECTED);
            if (certificate(xv, host, hs + at, len) < 0) return -1;
            br_sha256_update(&tr, hs, 4 + len); have_cert = 1; continue;
        }
        if (t == 15) {
            if (!have_cert) return fail(BR_ERR_UNEXPECTED);
            th(h);
            if (cert_verify(xv, hs + at, len, h) < 0) return -1;
            br_sha256_update(&tr, hs, 4 + len); have_cert = 2; continue;
        }
        return fail(BR_ERR_UNEXPECTED);
    }
    if (have_cert != 2 && !resumed) return fail(BR_ERR_BAD_HANDSHAKE);   /* no certificate, or no proof the server holds its key */   /* no certificate, or no proof the server holds its key */
    unsigned char fk[32], want[32];
    expand_label(s_hs, "finished", 0, 0, fk, 32);
    th(h); hmac(fk, 32, h, 32, 0, 0, want);
    unsigned diff = len != 32; for (unsigned i = 0; i < 32 && i < len; i++) diff |= want[i] ^ hs[at + i];
    if (diff) return fail(BR_ERR_BAD_FINISHED);
    br_sha256_update(&tr, hs, 4 + len);
    th(h);   /* the transcript through the server's Finished: the application secrets come from it */
    derive(hsec, "derived", empty_hash, der);
    extract(der, 32, zeros, 32, ms);
    derive(ms, "c ap traffic", h, secret_c); derive(ms, "s ap traffic", h, secret_s);
    keys_from(&wr, c_hs);
    if (asked) {   /* an empty Certificate: no client certificate, a server that needs one says so with an alert */
        unsigned char ec[8] = { 11, 0, 0, 4, 0, 0, 0, 0 };
        br_sha256_update(&tr, ec, 8);
        if (send_rec(22, ec, 8) < 0) return -1;
    }
    unsigned char fin[4 + 32] = { 20, 0, 0, 32 };
    expand_label(c_hs, "finished", 0, 0, fk, 32);
    th(h); hmac(fk, 32, h, 32, 0, 0, fin + 4);
    if (send_rec(22, fin, sizeof fin) < 0) return -1;
    br_sha256_update(&tr, fin, sizeof fin);
    th(h); derive(ms, "res master", h, res_master);   /* for the tickets that follow */
    if (resumed) { kputs("tls: session resumed for "); kputs(cur); kputs("\n"); }
    keys_from(&wr, secret_c); keys_from(&rd, secret_s);
    wipe(ecdhe, 32); wipe(early, 32); wipe(hsec, 32); wipe(ms, 32); wipe(c_hs, 32); wipe(s_hs, 32); wipe(fk, 32);
    return 0;
}
int tls13_write(const void *p, unsigned n) { return send_rec(23, p, n); }
/* Bytes read, 0 once the server closed (close_notify or the TCP FIN), -1 on an error or nothing within ticks. */
int tls13_read(void *out, unsigned max, unsigned wait) {
    read_ticks = wait;
    while (app_at == app_n) {
        int t; unsigned n;
        if (next_rec(&t, &n) < 0) return t13_err == BR_ERR_IO && net_last_error() != NET_ERR_REPLY_TIMEOUT ? (t13_err = 0, 0) : -1;
        if (t == 23) { for (unsigned i = 0; i < n; i++) app[i] = rec[5 + i]; app_at = 0; app_n = n; break; }
        if (t == 21) return alert_in(rec + 5, n) > 0 ? 0 : -1;
        if (t != 22) return fail(BR_ERR_UNEXPECTED);
        for (unsigned o = 0; o + 4 <= n;) {   /* after the handshake: NewSessionTicket (4) is dropped, KeyUpdate (24) followed */
            unsigned l = be24(rec + 5 + o + 1);
            if (rec[5 + o] == 4 && l >= 13 && o + 4 + l <= n) {   /* NewSessionTicket: kept for the next connection to this host */
                const unsigned char *q = rec + 5 + o + 4;
                unsigned life = (unsigned)q[0] << 24 | (unsigned)q[1] << 16 | (unsigned)q[2] << 8 | q[3];
                unsigned add = (unsigned)q[4] << 24 | (unsigned)q[5] << 16 | (unsigned)q[6] << 8 | q[7];
                unsigned nl = q[8], tl = 9 + nl + 2 <= l ? be16(q + 9 + nl) : 0;
                if (nl <= 32 && tl && tl <= TK_LEN && 9 + nl + 2 + tl <= l && life && cur[0]) {
                    int i = tk_find(cur);
                    if (i < 0) { i = 0; for (int j = 1; j < TK_MAX; j++) if (!tk[j].len || tk[j].at < tk[i].at) i = j; }
                    tk_wipe(i);
                    for (unsigned k = 0; k < 63 && cur[k]; k++) tk[i].host[k] = cur[k];
                    tk[i].at = ticks(); tk[i].life = life > 3600 ? TK_TICKS : life * 100; tk[i].age_add = add; tk[i].suite = suite;
                    expand_label(res_master, "resumption", q + 9, nl, tk[i].psk, 32);
                    for (unsigned k = 0; k < tl; k++) tk[i].t[k] = q[9 + nl + 2 + k];
                    tk[i].len = tl;
                }
            }
            if (rec[5 + o] == 24 && l == 1) {
                int want_ours = rec[5 + o + 4] == 1;
                unsigned char nx[32];
                expand_label(secret_s, "traffic upd", 0, 0, nx, 32);
                for (int i = 0; i < 32; i++) secret_s[i] = nx[i];
                keys_from(&rd, secret_s);
                if (want_ours) {
                    unsigned char ku[5] = { 24, 0, 0, 1, 0 };
                    if (send_rec(22, ku, 5) < 0) return -1;
                    expand_label(secret_c, "traffic upd", 0, 0, nx, 32);
                    for (int i = 0; i < 32; i++) secret_c[i] = nx[i];
                    keys_from(&wr, secret_c);
                }
                wipe(nx, 32);
            }
            o += 4 + l;
        }
    }
    unsigned c = app_n - app_at < max ? app_n - app_at : max;
    for (unsigned i = 0; i < c; i++) ((unsigned char *)out)[i] = app[app_at + i];
    app_at += c;
    return (int)c;
}
void tls13_close(void) {   /* close_notify, best effort; the keys go */
    if (wr.on) { unsigned char a[2] = { 1, 0 }; send_rec(21, a, 2); }
    wipe(&rd, sizeof rd); wipe(&wr, sizeof wr); wipe(secret_c, 32); wipe(secret_s, 32); wipe(res_master, 32);
}
