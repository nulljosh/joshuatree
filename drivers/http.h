#ifndef HTTP_H
#define HTTP_H
/* Thin wrapper over net.c's tcp_get/dns_resolve: takes a host and path,
   hands back just the response body (status line and headers stripped).
   One request, no redirects, no chunked transfer-encoding, HTTP/1.0 with
   Connection: close so the server ends the stream for us. */
int http_get(const char *host, const char *path, unsigned short port,
             void *body_out, unsigned int body_maxlen);

/* http_get with a caller-chosen reply deadline in ticks (0 = net.c's
   default, which is sized for a slow local LLM, far too patient for a
   weather one-liner). */
int http_get_timeout(const char *host, const char *path, unsigned short port,
                     void *body_out, unsigned int body_maxlen,
                     unsigned int reply_timeout_ticks);

/* Status code off the last reply's status line ("HTTP/1.1 403 ..." -> 403),
   0 when there was no parseable status line. The body-only return value
   cannot tell a 200 from a proxy's 403 page; callers that care check this. */
int http_last_status(void);
/* 13.14.0: the last reply's Location header, its path only; "" when it had none. */
const char *http_last_location(void);

/* Takes the one-connection net stack for a whole call (interrupts must be on), waiting up to max_ticks.
   1 = held, 0 = another fetch still held it (the caller reports -EBUSY, not a network error). The holder
   fetches with the _held calls and ends with http_unclaim (22.1.0, http.c). */
int http_claim(unsigned int max_ticks);
void http_unclaim(void);
int http_get_timeout_held(const char *host, const char *path, unsigned short port,
                          void *body_out, unsigned int body_maxlen, unsigned int reply_timeout_ticks);
int http_post_timeout_held(const char *host, const char *path, unsigned short port,
                           const char *body, unsigned int body_len,
                           void *response_out, unsigned int response_maxlen,
                           unsigned int reply_timeout_ticks);

/* Same idea, HTTP/1.0 POST with a Content-Length body (application/json).
   host also accepts a plain dotted-quad IP literal, skipping DNS, which is
   what reaching a service on the host machine itself needs. */
int http_post(const char *host, const char *path, unsigned short port,
              const char *body, unsigned int body_len,
              void *response_out, unsigned int response_maxlen);

/* http_post with a caller-chosen reply deadline in ticks (0 = net.c's
   default SLOW_REPLY_TIMEOUT_TICKS, sized for a slow local LLM). Added
   for Chat (kernel/chat.h): a connected-but-silent host used to hold
   http_post's caller for the full default (minutes) before this. */
int http_post_timeout(const char *host, const char *path, unsigned short port,
                       const char *body, unsigned int body_len,
                       void *response_out, unsigned int response_maxlen,
                       unsigned int reply_timeout_ticks);
/* Authorization: Bearer <token> on the NEXT http_post_timeout only (then cleared). 0 or "" = none. */
void http_post_set_bearer(const char *token);
/* Content-Type for the NEXT POST only (then back to application/json). */
void http_post_set_type(const char *type);

/* The pieces arch/arm64/tls.c reuses (2.31): a dotted quad or a DNS lookup, and the two reply parsers. */
int http_resolve_host(const char *host, unsigned int *ip);
int http_status_of(const char *raw, unsigned int total);
int http_body_start(const char *raw, unsigned int total);
#endif
