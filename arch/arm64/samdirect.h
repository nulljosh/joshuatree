/* 15.2.0: Samantha straight from the Pi (ask.c direct_post). The Pi posts the conversation to the AI
   service itself over its own HTTPS (tls.c), in the chat shape both of Turing's servers take:
     {"model":"samantha","stream":false,"messages":[{"role":"system","content":...},{"role":"user","content":...},...]}
   Turing's hosted Worker (turing.jaybulb.com /api/chat) answers in Ollama's shape, {"message":{"content":...}}; Turing's
   own serve.py (/v1/chat/completions) answers in OpenAI's, {"choices":[{"message":
   {"content":...}}]}. samd_content reads either.
   Where the service is comes from the card, JT/SAMANTHA.TXT (tools/gen/card-keys.py writes it), never printed:
     url=https://HOST[:PORT][/PATH]   https only; PATH defaults to /api/chat
     token=TOKEN                      optional: sent as "Authorization: Bearer TOKEN", 16 to 127 printable characters
     model=NAME                       30.32.0, optional: the model another provider is asked for; "samantha" without it
     next                             30.38.0, optional: another service follows, with its own three lines (SAMD_SERVICES at most)
   With no file the Pi asks turing.jaybulb.com/api/chat, which needs no token.
   Everything here is pure (no kernel calls), so tools/checks/sam-direct-check.py runs it on the host under sanitizers.
   Every input is network- or card-shaped and every length is checked. */
#ifndef SAMDIRECT_H
#define SAMDIRECT_H

#define SAMD_HOST_MAX 64       /* with its NUL */
#define SAMD_PATH_MAX 96
#define SAMD_TOKEN_MAX 128
#define SAMD_MODEL_MAX 64
#define SAMD_SERVICES 3        /* the services one card can name */
#define SAMD_FILE_MAX 1536     /* SAMANTHA.TXT, at most: three full services are under 1200 bytes */
#define SAMD_HIST_MAX 28672    /* the conversation kept for the next turn, escaped; the oldest turns drop first. 12288 until 16.2.0: three tries at an app pushed out the question that asked for it */
#define SAMD_TURN_MAX 1500     /* one question's (or action results') text in the history, at most */
#define SAMD_ANSWER_MAX 4096   /* one of her answers, at most: whole enough that the code she is asked to fix is still there */
#define SAMD_DEFAULT_PATH "/api/chat"

struct samd_service { char host[SAMD_HOST_MAX], path[SAMD_PATH_MAX], token[SAMD_TOKEN_MAX], model[SAMD_MODEL_MAX]; unsigned port, token_n; };   /* model: empty for "samantha" */

static inline int samd_starts(const char *s, unsigned n, const char *w) {
    unsigned i = 0;
    for (; w[i]; i++) if (i >= n || s[i] != w[i]) return 0;
    return 1;
}
static inline void samd_wipe(void *p, unsigned n) { volatile char *b = (volatile char *)p; for (unsigned i = 0; i < n; i++) b[i] = 0; }

/* "https://host[:port][/path]" in u[0..n) into s. 1, or 0 when it is not exactly that. */
static inline int samd_url(const char *u, unsigned n, struct samd_service *s) {
    unsigned i = 8, h = 0, port = 443, p = 0;
    if (!samd_starts(u, n, "https://")) return 0;
    for (; i < n && u[i] != ':' && u[i] != '/'; i++) {
        char c = u[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return 0;
        if (h >= SAMD_HOST_MAX - 1) return 0;
        s->host[h++] = c;
    }
    if (!h || s->host[0] == '.' || s->host[0] == '-') return 0;
    s->host[h] = 0;
    if (i < n && u[i] == ':') {
        unsigned d = 0; port = 0;
        for (i++; i < n && u[i] >= '0' && u[i] <= '9'; i++, d++) { port = port * 10 + (unsigned)(u[i] - '0'); if (port > 65535) return 0; }
        if (!d || !port) return 0;
        if (i < n && u[i] != '/') return 0;
    }
    if (i < n) {
        for (; i < n; i++) {
            char c = u[i];
            if (c <= ' ' || c > '~' || p >= SAMD_PATH_MAX - 1) return 0;   /* no space, no control: it goes in the request line */
            s->path[p++] = c;
        }
    } else for (const char *d = SAMD_DEFAULT_PATH; *d; d++) s->path[p++] = *d;
    s->path[p] = 0;
    s->port = port;
    return 1;
}

/* A whole SAMANTHA.TXT in b[0..n) into s: url= (required), token= and model= (optional) lines, blank lines and #
   comments allowed, anything else refused. 1, or 0 (with s wiped) when the file is not well formed. */
static inline int samd_parse(const char *b, unsigned n, struct samd_service *s) {
    int have_url = 0, have_tok = 0;
    samd_wipe(s, sizeof *s);
    for (unsigned i = 0; i < n;) {
        unsigned e = i, z;
        while (e < n && b[e] != '\n') e++;
        z = e;
        while (z > i && (b[z - 1] == '\r' || b[z - 1] == ' ' || b[z - 1] == '\t')) z--;
        const char *l = b + i; unsigned ln = z - i;
        if (!ln || l[0] == '#') { i = e + 1; continue; }
        if (samd_starts(l, ln, "url=") && !have_url) {
            if (!samd_url(l + 4, ln - 4, s)) goto bad;
            have_url = 1;
        } else if (samd_starts(l, ln, "token=") && !have_tok) {
            unsigned t = ln - 6;
            if (t < 16 || t > SAMD_TOKEN_MAX - 1) goto bad;
            for (unsigned k = 0; k < t; k++) { char c = l[6 + k]; if (c <= ' ' || c > '~') goto bad; s->token[k] = c; }
            s->token[t] = 0; s->token_n = t; have_tok = 1;
        } else if (samd_starts(l, ln, "model=") && !s->model[0]) {
            unsigned t = ln - 6;
            if (!t || t > SAMD_MODEL_MAX - 1) goto bad;
            for (unsigned k = 0; k < t; k++) { char c = l[6 + k]; if (c <= ' ' || c > '~' || c == '"' || c == '\\') goto bad; s->model[k] = c; }   /* it goes in the JSON as it is */
            s->model[t] = 0;
        } else goto bad;
        i = e + 1;
    }
    if (have_url) return 1;
bad:
    samd_wipe(s, sizeof *s);
    return 0;
}

/* 30.38.0: a SAMANTHA.TXT with more than one service in it, a line that says only `next` between them, into s[0..max).
   How many, or 0 (with all of s wiped) when any of them is not well formed or there are more than max. */
static inline int samd_parse_all(const char *b, unsigned n, struct samd_service *s, int max) {
    int k = 0;
    for (unsigned i = 0, from = 0;;) {
        unsigned e = i, z;
        while (e < n && b[e] != '\n') e++;
        z = e;
        while (z > i && (b[z - 1] == '\r' || b[z - 1] == ' ' || b[z - 1] == '\t')) z--;
        int cut = z - i == 4 && samd_starts(b + i, 4, "next");
        if (cut || e >= n) {
            if (k >= max || !samd_parse(b + from, (cut ? i : n) - from, &s[k++])) { samd_wipe(s, (unsigned)max * sizeof *s); return 0; }
            if (!cut) return k;
            from = e < n ? e + 1 : n;
        }
        i = e < n ? e + 1 : n;
    }
}

/* s[0..n) as the inside of a JSON string, appended to o at k (cap bytes in all). " and \ escaped, a newline as \n, other
   control bytes and anything past ASCII as a space or '?' (the Pi's text is ASCII; a stray byte must not break the
   JSON). Returns the new k, or cap + 1 when it did not fit. */
static inline unsigned samd_escape(char *o, unsigned k, unsigned cap, const char *s, unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (k + 2 > cap) return cap + 1;
        if (c == '"' || c == '\\') { o[k++] = '\\'; o[k++] = (char)c; }
        else if (c == '\n') { o[k++] = '\\'; o[k++] = 'n'; }
        else o[k++] = c < 32 ? ' ' : c > 126 ? '?' : (char)c;
    }
    return k;
}
static inline unsigned samd_put(char *o, unsigned k, unsigned cap, const char *w) {
    for (; *w; w++) { if (k >= cap) return cap + 1; o[k++] = *w; }
    return k;
}

/* The conversation so far: whole message objects, {"role":"user","content":"..."}, one per line ('\n' never appears in
   an escaped string, so it is a safe separator). */
struct samd_hist { char buf[SAMD_HIST_MAX]; unsigned n; };
static inline void samd_hist_clear(struct samd_hist *h) { samd_wipe(h->buf, sizeof h->buf); h->n = 0; }
/* Adds one message ("user" cut to SAMD_TURN_MAX, "assistant" to SAMD_ANSWER_MAX), dropping the oldest whole messages
   until it fits. 1, or 0 when the role is not one of those two. */
static inline int samd_hist_add(struct samd_hist *h, const char *role, const char *s, unsigned n) {
    static char m[2 * SAMD_ANSWER_MAX + 64];
    unsigned k = 0;
    int user = role[0] == 'u' && samd_starts(role, 5, "user") && !role[4], bot = role[0] == 'a' && samd_starts(role, 10, "assistant") && !role[9];
    if (!user && !bot) return 0;
    if (n > (user ? SAMD_TURN_MAX : SAMD_ANSWER_MAX)) n = user ? SAMD_TURN_MAX : SAMD_ANSWER_MAX;
    k = samd_put(m, k, sizeof m, "{\"role\":\"");
    k = samd_put(m, k, sizeof m, role);
    k = samd_put(m, k, sizeof m, "\",\"content\":\"");
    k = samd_escape(m, k, sizeof m, s, n);
    k = samd_put(m, k, sizeof m, "\"}\n");
    if (k > sizeof m) return 0;   /* cannot happen: m holds a whole turn escaped twice over */
    while (h->n && h->n + k > sizeof h->buf) {   /* drop the oldest message */
        unsigned e = 0; while (e < h->n && h->buf[e] != '\n') e++;
        e = e < h->n ? e + 1 : h->n;
        for (unsigned i = e; i < h->n; i++) h->buf[i - e] = h->buf[i];
        h->n -= e;
    }
    for (unsigned i = 0; i < k; i++) h->buf[h->n + i] = m[i];
    h->n += k;
    return 1;
}

/* Takes the newest message back out: a question the service never answered leaves the turns before it as they were. */
static inline void samd_hist_pop(struct samd_hist *h) {
    unsigned e = h->n ? h->n - 1 : 0;   /* buf[n - 1] is the newest message's '\n' */
    while (e && h->buf[e - 1] != '\n') e--;
    samd_wipe(h->buf + e, h->n - e);
    h->n = e;
}


/* The request body: the model (empty: samantha), the system text, then the history. Its length, or 0 when it does not fit in cap. */
static inline unsigned samd_body(char *o, unsigned cap, const char *model, const char *sys, unsigned sn, const struct samd_hist *h) {
    unsigned k = samd_put(o, 0, cap, "{\"model\":\"");
    k = k > cap ? k : samd_put(o, k, cap, model[0] ? model : "samantha");
    k = k > cap ? k : samd_put(o, k, cap, "\",\"stream\":false,\"messages\":[{\"role\":\"system\",\"content\":\"");
    k = k > cap ? k : samd_escape(o, k, cap, sys, sn);
    k = k > cap ? k : samd_put(o, k, cap, "\"}");
    for (unsigned i = 0; k <= cap && i < h->n; i++) {
        if (i == 0 || h->buf[i - 1] == '\n') { if (k >= cap) return 0; o[k++] = ','; }
        if (h->buf[i] == '\n') continue;
        if (k >= cap) return 0;
        o[k++] = h->buf[i];
    }
    k = k > cap ? k : samd_put(o, k, cap, "]}");
    return k > cap ? 0 : k;
}

/* A code point the Pi's ASCII fonts can show: the curly quotes, dashes and ellipsis models like, else '?'. */
static inline char samd_ascii(unsigned cp) {
    if (cp < 128) return cp < 32 && cp != '\n' ? ' ' : (char)cp;
    if (cp == 0x2018 || cp == 0x2019 || cp == 0x201A || cp == 0x2032) return '\'';
    if (cp == 0x201C || cp == 0x201D || cp == 0x201E || cp == 0x2033) return '"';
    if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) return '-';
    if (cp == 0x2026) return '.';
    if (cp == 0xA0) return ' ';
    return '?';
}
static inline int samd_hex4(const char *b, unsigned n, unsigned at, unsigned *v) {
    *v = 0;
    if (at + 4 > n) return 0;
    for (unsigned i = 0; i < 4; i++) {
        char c = b[at + i]; unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0'); else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10); else return 0;
        *v = *v << 4 | d;
    }
    return 1;
}
/* The answer in a reply body b[0..n): the first "content" string (Ollama's message.content or OpenAI's
   choices[0].message.content), unescaped into plain ASCII in out (cap bytes, no NUL). Its length, 0 when there is none. */
static inline unsigned samd_content(const char *b, unsigned n, char *out, unsigned cap) {
    static const char key[] = "\"content\"";
    for (unsigned i = 0; i + sizeof key - 1 <= n; i++) {
        if (!samd_starts(b + i, n - i, key)) continue;
        unsigned c = i + sizeof key - 1, m = 0;
        while (c < n && (b[c] == ' ' || b[c] == '\t' || b[c] == '\r' || b[c] == '\n')) c++;
        if (c >= n || b[c] != ':') continue;
        c++;
        while (c < n && (b[c] == ' ' || b[c] == '\t' || b[c] == '\r' || b[c] == '\n')) c++;
        if (c >= n || b[c] != '"') continue;   /* "content": null and the like: look on */
        for (c++; c < n && b[c] != '"' && m < cap; c++) {
            unsigned char ch = (unsigned char)b[c];
            if (ch == '\\') {
                if (++c >= n) break;
                char e = b[c]; unsigned cp;
                if (e == 'n') out[m++] = '\n';
                else if (e == 't') out[m++] = ' ';
                else if (e == 'r' || e == 'b' || e == 'f') continue;
                else if (e == 'u' && samd_hex4(b, n, c + 1, &cp)) {
                    c += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && c + 2 < n && b[c + 1] == '\\' && b[c + 2] == 'u') { unsigned lo; if (samd_hex4(b, n, c + 3, &lo)) c += 6; }
                    out[m++] = samd_ascii(cp);
                } else out[m++] = e == '\n' || (unsigned char)e < 32 ? ' ' : e;   /* \" \\ \/ */
            } else if (ch < 0x80) out[m++] = ch < 32 ? ' ' : (char)ch;
            else if (ch >= 0xC0) {   /* raw UTF-8 (the Worker sends it as is): one character, its continuation bytes skipped */
                unsigned len = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : 1, cp = ch & (ch >= 0xF0 ? 7 : ch >= 0xE0 ? 15 : 31), k = 0;
                for (; k < len && c + 1 < n && ((unsigned char)b[c + 1] & 0xC0) == 0x80; k++) cp = cp << 6 | ((unsigned char)b[++c] & 63);
                out[m++] = k == len ? samd_ascii(cp) : '?';
            }   /* a stray continuation byte is dropped */
        }
        return m;
    }
    return 0;
}
#endif
