/* jaybulb.h, 30.53.0: one jaybulb.com sign-in for the Pi (jaybulb-api, the server every app of ours signs in to).
 *
 * The password is sent once, over TLS checked against the public roots, then wiped: it is never kept. What stays is the
 * server's renewal token in JT/JAYBULB.TXT, which no app or file command can open (accounts.c accounts_protected). Each
 * use of it gets a new one, so the new one goes to the card at once. The file also says which person on this Pi signed in,
 * and only they see it. The card itself is not locked: whoever takes it has that sign-in until Sign out ends it.
 * Nothing here prints an address, a password or a token. Check: tools/checks/arm64-account-check.py. */
#ifndef JAY_PORT   /* a check builds with its own server: MAINFLAGS=-DJAY_PORT=n means https://10.0.2.2:n, trusted through TLS_TA */
#define JAY_PORT 0
#endif
#define JAY_HOST (JAY_PORT ? "10.0.2.2" : "api.jaybulb.com")
#define JAY_FILE "JAYBULB.TXT"
#define JAY_MAIL 96
#define JAY_PASS 64
#define JAY_TOKEN 160
#define JAY_ACCESS 1024
#define JAY_REPLY 4096
int https_fetch(const char *host, unsigned short port, const void *request, unsigned request_len, char *out, unsigned max);
int http_status_of(const char *raw, unsigned int total);
int http_body_start(const char *raw, unsigned int total);
int fat_replace_file(const char *name, const void *data, unsigned int len);   /* not fat_write_file, which leaves a file that is already there */
int fat_delete(const char *name);
unsigned int fat_cwd_get(void); void fat_cwd_set(unsigned int cluster);
void net_own(void);   /* nettask.h: a task on the network finishes first; nothing inside the task */

static char jay_mail[JAY_MAIL], jay_token[JAY_TOKEN];   /* who is signed in; "" nobody */

static void jay_wipe(void *p, unsigned n) { volatile char *v = p; while (n) v[--n] = 0; }
static unsigned jay_put(char *o, unsigned n, unsigned cap, const char *s) { while (*s && n + 1 < cap) o[n++] = *s++; o[n] = 0; return n; }
static unsigned jay_num(char *o, unsigned n, unsigned cap, unsigned v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k && n + 1 < cap) o[n++] = t[--k]; o[n] = 0; return n; }
static unsigned jay_json(char *o, unsigned n, unsigned cap, const char *s) {   /* s inside a JSON string */
    for (; *s && n + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { o[n++] = '\\'; o[n++] = (char)c; }
        else if (c < 32) { n = jay_put(o, n, cap, "\\u00"); o[n++] = "0123456789abcdef"[c >> 4]; o[n++] = "0123456789abcdef"[c & 15]; }
        else o[n++] = (char)c;
    }
    o[n] = 0; return n;
}
static int jay_has(const char *b, const char *word) { for (; *b; b++) { unsigned k = 0; while (word[k] && b[k] == word[k]) k++; if (!word[k]) return 1; } return 0; }
/* "key":"value" from a reply: 1 when the value is there whole, printable, unescaped and fits, as a token is */
static int jay_field(const char *b, const char *key, char *out, unsigned cap) {
    for (; *b; b++) {
        if (*b != '"') continue;
        unsigned k = 0; while (key[k] && b[1 + k] == key[k]) k++;
        if (key[k] || b[1 + k] != '"') continue;
        const char *p = b + 2 + k; while (*p == ' ') p++;
        if (*p++ != ':') continue;
        while (*p == ' ') p++;
        if (*p++ != '"') continue;
        unsigned n = 0; while (p[n] > 32 && p[n] < 127 && p[n] != '"' && p[n] != '\\' && n + 1 < cap) { out[n] = p[n]; n++; }
        out[n] = 0; return n && p[n] == '"';
    }
    return 0;
}

/* One POST: the status, with the reply's body in *body (in raw, good until the next call), or -1 when nothing answered. */
static int jay_post(const char *path, const char *bearer, const char *json, const char **body) {
    static char req[JAY_ACCESS + 1024], raw[JAY_REPLY];
    net_own();   /* these buffers are shared with jaybulb_temida, which runs beside the desktop */
    unsigned n = 0, len = 0; while (json[len]) len++;
    n = jay_put(req, n, sizeof req, "POST "); n = jay_put(req, n, sizeof req, path);
    n = jay_put(req, n, sizeof req, " HTTP/1.0\r\nHost: "); n = jay_put(req, n, sizeof req, JAY_HOST);
    n = jay_put(req, n, sizeof req, "\r\nUser-Agent: JoshuaTree/1.0\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "); n = jay_num(req, n, sizeof req, len);
    if (bearer) { n = jay_put(req, n, sizeof req, "\r\nAuthorization: Bearer "); n = jay_put(req, n, sizeof req, bearer); }
    n = jay_put(req, n, sizeof req, "\r\n\r\n"); n = jay_put(req, n, sizeof req, json);
    int got = https_fetch(JAY_HOST, JAY_PORT ? JAY_PORT : 443, req, n, raw, sizeof raw - 1);
    jay_wipe(req, sizeof req);   /* it held the password or a token */
    *body = "";
    if (got <= 0) return -1;
    raw[got] = 0;
    int at = http_body_start(raw, (unsigned)got);
    if (at >= 0) *body = raw + at;
    int st = http_status_of(raw, (unsigned)got);
    return st > 0 ? st : -1;
}

static void jay_who(char who[9]) { if (!(home_active() && home_mine(who))) { who[0] = '-'; who[1] = 0; } }   /* the person on this Pi */
static int jay_card(int write, char *b, unsigned n) {   /* JT/JAYBULB.TXT: read gives its length, or -1; written gives 1, or 0 or -1 */
    if (!sd_ready()) return -1;
    unsigned cwd = fat_cwd_get(); int r = -1;   /* this runs beside the desktop too (jaybulb_temida): the folder is left as it was */
    if (sd_enter_jt(write)) r = write ? fat_replace_file(JAY_FILE, b, n) : fat_read_file(JAY_FILE, b, n);
    fat_cwd_set(cwd);
    return r;
}
/* The card's file, "person\nemail\ntoken\n": jay_mail and jay_token when it is this person's, else both "" */
static int jay_load(void) {
    char f[16 + JAY_MAIL + JAY_TOKEN], who[9], *line[3], *p = f;
    jay_wipe(jay_mail, sizeof jay_mail); jay_wipe(jay_token, sizeof jay_token);
    int n = jay_card(0, f, sizeof f - 1), ok = n > 0 && n < (int)sizeof f, i = 0;
    f[ok ? n : 0] = 0; jay_who(who);
    for (; ok && i < 3; i++) { line[i] = p; while (*p && *p != '\n') p++; if (!*p) ok = 0; else *p++ = 0; }
    if (ok) { unsigned k = 0; while (who[k] && line[0][k] == who[k]) k++; ok = !who[k] && !line[0][k] && line[1][0] && line[2][0]; }
    if (ok) { jay_put(jay_mail, 0, sizeof jay_mail, line[1]); jay_put(jay_token, 0, sizeof jay_token, line[2]); }
    jay_wipe(f, sizeof f);
    return ok;
}
static int jay_save(void) {
    char f[16 + JAY_MAIL + JAY_TOKEN], who[9];
    jay_who(who);
    unsigned n = jay_put(f, 0, sizeof f, who); n = jay_put(f, n, sizeof f, "\n"); n = jay_put(f, n, sizeof f, jay_mail);
    n = jay_put(f, n, sizeof f, "\n"); n = jay_put(f, n, sizeof f, jay_token); n = jay_put(f, n, sizeof f, "\n");
    int r = jay_card(1, f, n);
    jay_wipe(f, sizeof f);
    return r > 0;
}
static void jay_forget(void) {
    if (sd_ready()) { unsigned cwd = fat_cwd_get(); if (sd_enter_jt(0)) fat_delete(JAY_FILE); fat_cwd_set(cwd); }
    jay_wipe(jay_mail, sizeof jay_mail); jay_wipe(jay_token, sizeof jay_token);
}

/* 0 when signed in, else the line that says why not. */
static const char *jay_sign_in(const char *mail, const char *pass) {
    static char json[2 * (JAY_MAIL + JAY_PASS) + 64];
    char token[JAY_TOKEN]; const char *body;
    if (!mail[0] || !pass[0]) return "Type your email and your password.";
    unsigned n = jay_put(json, 0, sizeof json, "{\"email\":\""); n = jay_json(json, n, sizeof json, mail);
    n = jay_put(json, n, sizeof json, "\",\"password\":\""); n = jay_json(json, n, sizeof json, pass); jay_put(json, n, sizeof json, "\"}");
    int st = jay_post("/auth/token?grant_type=password", 0, json, &body);
    jay_wipe(json, sizeof json);
    if (st < 0) return "Could not reach jaybulb.com. Check the network.";
    if (st == 429) return "Too many tries. Wait a minute.";
    if (st == 400) return jay_has(body, "not confirmed") ? "Confirm your email first." : "Wrong email or password.";
    if (st != 200 || !jay_field(body, "refresh_token", token, sizeof token)) return "jaybulb.com could not sign you in just now.";
    jay_put(jay_mail, 0, sizeof jay_mail, mail); jay_put(jay_token, 0, sizeof jay_token, token);
    jay_wipe(token, sizeof token);
    return jay_save() ? 0 : "Signed in until you restart: the card would not keep it.";
}
/* Trade the renewal token for a new one and a pass good for an hour, in access. 1 when it worked. A token the server
   no longer takes is forgotten here too. */
static int jay_renew(char access[JAY_ACCESS]) {
    char json[JAY_TOKEN + 32], token[JAY_TOKEN]; const char *body;
    if (!jay_token[0]) return 0;
    unsigned n = jay_put(json, 0, sizeof json, "{\"refresh_token\":\""); n = jay_json(json, n, sizeof json, jay_token); jay_put(json, n, sizeof json, "\"}");
    int st = jay_post("/auth/token?grant_type=refresh_token", 0, json, &body);
    jay_wipe(json, sizeof json);
    if (st == 401) jay_forget();
    if (st != 200 || !jay_field(body, "refresh_token", token, sizeof token) || !jay_field(body, "access_token", access, JAY_ACCESS)) return 0;
    jay_put(jay_token, 0, sizeof jay_token, token); jay_wipe(token, sizeof token);
    jay_save();   /* the old one is already dead at the server */
    return 1;
}
/* Ends the sign-in here, and at the server when it can be told. */
static const char *jay_sign_out(void) {
    static char access[JAY_ACCESS]; const char *body;
    int told = jay_renew(access) && jay_post("/auth/logout", access, "{}", &body) == 200;
    int gone = !jay_token[0] && !told;   /* the server had already ended it */
    jay_wipe(access, sizeof access); jay_forget();
    return told || gone ? "Signed out." : "Signed out here. The server was not reached: it ends by itself in 30 days.";
}
/* 30.56.0: the signed-in person's Temida case, for Temida on the Pi alone (app_net.h says who may ask, at /me/temida). One
   fixed read of their own row, with a pass the app never sees, into the kernel's buffer: the length of the reply's JSON, or
   -13 when nobody is signed in here, -5 when the server did not answer, or minus its status. Nothing is kept or printed. */
long jaybulb_temida(char *out, unsigned cap) {
    static char access[JAY_ACCESS], req[JAY_ACCESS + 256];
    if (!jay_load()) return -13;
    if (!jay_renew(access)) { jay_wipe(access, sizeof access); return jay_token[0] ? -5 : -13; }
    unsigned n = jay_put(req, 0, sizeof req, "GET /rest/v1/brief_data?select=value&key=eq.cases HTTP/1.0\r\nHost: "); n = jay_put(req, n, sizeof req, JAY_HOST);
    n = jay_put(req, n, sizeof req, "\r\nUser-Agent: JoshuaTree/1.0\r\nConnection: close\r\nAuthorization: Bearer "); n = jay_put(req, n, sizeof req, access); n = jay_put(req, n, sizeof req, "\r\n\r\n");
    int got = https_fetch(JAY_HOST, JAY_PORT ? JAY_PORT : 443, req, n, out, cap - 1);
    jay_wipe(req, sizeof req); jay_wipe(access, sizeof access);
    if (got <= 0) return -5;
    out[got] = 0;
    int at = http_body_start(out, (unsigned)got), st = http_status_of(out, (unsigned)got);
    if (st != 200 || at < 0) { jay_wipe(out, cap); return st > 0 && st != 200 ? -st : -5; }
    for (int i = 0; i <= got - at; i++) out[i] = out[at + i];
    jay_wipe(out + got - at + 1, (unsigned)at);   /* what the move left behind */
    return got - at;
}
