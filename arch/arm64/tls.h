#ifndef TLS_H
#define TLS_H
/* HTTPS for the Pi (tls.c): BearSSL over drivers/net.c's TCP stream. See tls.c for the rules. */
#define TLS_ERR_DNS     -1   /* the name did not resolve */
#define TLS_ERR_CONNECT -2   /* no TCP connection */
#define TLS_ERR_TIMEOUT -3   /* connected, nothing came back in time */
#define TLS_ERR_ENTROPY -4   /* hardware random generator unavailable or unhealthy */
int tls_connect(unsigned ip, unsigned short port, const char *host);   /* the three steps of https_fetch, for a caller that reports progress */
int tls_connect_private(unsigned ip, unsigned short port, const char *name);   /* the relay: name checked, TLS_TA anchors only */
int tls_handshake(void);
int tls_card_anchor(const unsigned char *b, unsigned n);   /* 13.19.0: JT/RELAYTA.BIN, then the only anchor for the relay; 1 taken */
void tls_time_bootstrap(int on);   /* 13.9.3: clock.c, check the chain without the time while the clock is unset */
int tls_time_window(unsigned long *nb, unsigned long *na);   /* the bootstrapped chain's validity, 0 when none was checked */
int tls_exchange(const void *request, unsigned request_len, char *out, unsigned max);
int tls_ask(unsigned ip, unsigned short port, const char *host, const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks, unsigned *hs);   /* 15.8.0: over a kept connection when it can */
int tls_exchange_timeout(const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks);
int https_fetch(const char *host, unsigned short port, const void *request, unsigned request_len, char *out, unsigned max);
int https_fetch_timeout(const char *host, unsigned short port, const void *request, unsigned request_len, char *out, unsigned max, unsigned reply_ticks);
int https_get(const char *host, unsigned short port, const char *path, char *body, unsigned max);
int https_last_status(void);
int tls_send(const void *buf, unsigned n);                      /* 6.18.0: a conversation over the open connection (IMAP) */
int tls_recv(char *buf, unsigned max, unsigned ticks);
void tls_close(void);
int tls_upgrade(const char *host);   /* 6.20.0: STARTTLS on the open TCP connection */
int tls_last_error(void);   /* after a -1: a TLS_ERR_* above, or BearSSL's own code (62 = certificate not trusted) */
#endif
