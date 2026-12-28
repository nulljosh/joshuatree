/* arch/arm64/hear.h: included once, from ask.c, which keeps it under the god-file ceiling. Uses ask.c's statics.
   v16 steps 2 and 3: the Pi's voice both ways goes to the service `sam` asks (Turing: /api/stt, Whisper on Workers AI,
   and /api/speak, ElevenLabs), over the Pi's own HTTPS like direct_post. A card's
   token goes only to the service the card named. */

/* One POST to the service: the body moved to raw[0] and its length, or -1 when it never answered or said no (printed). */
static char svc_rotated[400];               /* 15.7.0: an X-Spotify-Refresh header's value, or empty */
extern int net_abort;                       /* drivers/net.c: set while nettask_stop ends the task that is asking */
static int svc_post(const struct samd_service *sv, const char *who, const char *path, const char *type,
                    const char *body, unsigned blen, char *raw, unsigned max, int *status) {
    svc_rotated[0] = 0;
    unsigned long mark = heap_mark();          /* the heap only grows: the request goes back when this returns */
    char *req = kmalloc(blen + SAMD_HOST_MAX + SAMD_TOKEN_MAX + 200);
    unsigned ip = 0, k = 0;
    if (!req) { kputs(who); kputs(": out of memory\n"); heap_release(mark); return -1; }
    const char *parts[] = {"POST ", path, " HTTP/1.0\r\nHost: ", sv->host, "\r\nContent-Type: ", type, "\r\n"};
    for (unsigned i = 0; i < 7; i++) for (const char *p = parts[i]; *p; p++) req[k++] = *p;
    if (sv->token_n) {
        for (const char *p = "Authorization: Bearer "; *p; p++) req[k++] = *p;
        for (unsigned i = 0; i < sv->token_n; i++) req[k++] = sv->token[i];
        req[k++] = '\r'; req[k++] = '\n';
    }
    for (const char *p = "Content-Length: "; *p; p++) req[k++] = *p;
    k += put_dec(req + k, blen);
    for (const char *p = "\r\nConnection: keep-alive\r\n\r\n"; *p; p++) req[k++] = *p;   /* 15.8.0: tls_ask keeps it */
    for (unsigned i = 0; i < blen; i++) req[k++] = body[i];
    kputs(who); kputs(": asking "); kputs(sv->host); kputs("\n");
    int n = -1;
    if (http_resolve_host(sv->host, &ip)) n = tls_ask(ip, (unsigned short)sv->port, sv->host, req, k, raw, max - 1, ASK_TICKS, 0);
    samd_wipe(req, k);                         /* it held the token */
    heap_release(mark);
    if (n <= 0 || net_abort) return -1;        /* stopped for somebody else: half a reply is no reply */
    svc_short = tls_reply_wants(raw, (unsigned)n) > (unsigned)n;   /* a dropped connection: she may play it, never keep it */
    *status = http_status_of(raw, (unsigned)n);
    int start = http_body_start(raw, (unsigned)n);
    if (*status != 200 || start < 0) { kputs(who); kputs(": "); kputs(sv->host); kputs(" said "); kdec((unsigned)*status); kputs("\n"); return -1; }
    static const char RH[] = "\r\nX-Spotify-Refresh: ";
    for (int i = 0; i + (int)sizeof RH - 1 < start; i++) {   /* the header block only */
        unsigned j = 0;
        while (j < sizeof RH - 1 && (raw[i + j] | (j > 1 && raw[i + j] >= 'A' && raw[i + j] <= 'Z' ? 32 : 0)) == (RH[j] | (j > 1 && RH[j] >= 'A' && RH[j] <= 'Z' ? 32 : 0))) j++;
        if (j < sizeof RH - 1) continue;
        unsigned v = 0, at = (unsigned)i + j;
        while (at < (unsigned)start && raw[at] > ' ' && raw[at] < 127 && v < sizeof svc_rotated - 1) svc_rotated[v++] = raw[at++];
        svc_rotated[v] = 0;
        break;
    }
    n -= start;
    for (int i = 0; i < n; i++) raw[i] = raw[start + i];
    return n;
}
static int hear_direct(const struct samd_service *sv, const short *pcm, unsigned got, char *raw, int *status) {   /* 15.5.0 */
    return svc_post(sv, "hear", "/api/stt", "application/octet-stream", (const char *)pcm, got * 2, raw, REPLY_MAX + 2048, status);
}
/* 15.6.0: [[say]] and the reader's lines from the service's /api/speak as raw 16 kHz PCM, a shape the sound path takes,
   so it goes straight in. 30.24.0: signed 16-bit ("format":"pcm16", Turing 10.23.0), where "pcm8" crackled. body is voice_fetch's {"text":"..."}, with room for the format. */
static int speak_direct(const struct samd_service *sv, char *body, unsigned b) {
    b--;                                       /* the closing brace goes, the format and a new one come */
    for (const char *p = ",\"format\":\"pcm16\"}"; *p; p++) body[b++] = *p;
    unsigned long mark = heap_mark();
    char *raw = kmalloc(VOICE_MAX * 2 + 2048);
    int status = 0, n = raw ? svc_post(sv, "voice", "/api/speak", "application/json", body, b, raw, VOICE_MAX * 2 + 2048, &status) : -1;
    n &= ~1;                                   /* whole samples */
    if (n <= 0) { heap_release(mark); return 0; }
    if ((unsigned)n > VOICE_MAX * 2) n = VOICE_MAX * 2;
    for (int i = 0; i < n; i++) voice_pcm[i] = (unsigned char)raw[i];
    heap_release(mark);
    voice_len = (unsigned)n / 2; voice_pos = 0; voice_rate = SPEAK_RATE;
    kputs("voice: "); kdec(voice_len); kputs(" samples at 16000 Hz\n");
    voice_pump();
    return 1;
}

/* 15.7.0, v16 step 4: Spotify in Blackcomb through the service's /api/spotify/page (Turing 10.5.0).
   The card's JT/SPOTIFY.TXT (client_id= and refresh=, from tools/gen/card-keys.py) goes with each command;
   the service keeps nothing. A refresh token Spotify rotates comes back in X-Spotify-Refresh and is written to the card,
   or the next command would spend a dead one. -1 with no file or no answer. */
int fat_replace_file(const char *name, const void *data, unsigned len); int fat_read_file(const char *name, void *buf, unsigned bufsize);
static unsigned spot_len(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static int spotify_direct(const struct samd_service *sv, const char *cmd, unsigned n, char *out, unsigned max, int *status) {
    static char f[600], body[1100];
    if (!sd_ready() || !sd_enter_jt(0)) return -1;
    int r = fat_read_file("SPOTIFY.TXT", f, sizeof f - 1);
    fat_chdir("..");
    if (r <= 0) return -1;
    f[r] = 0;
    const char *id = 0, *rt = 0;
    for (char *p = f; *p; ) {   /* two lines, key=value; each value ends at the line's end */
        char *e = p; while (*e && *e != '\n' && *e != '\r') e++;
        char c = *e; *e = 0;
        if (samd_starts(p, (unsigned)(e - p), "client_id=")) id = p + 10;
        else if (samd_starts(p, (unsigned)(e - p), "refresh=")) rt = p + 8;
        p = c ? e + 1 : e;
    }
    if (!id || !rt || !*id || !*rt) { samd_wipe(f, sizeof f); kputs("spotify: JT/SPOTIFY.TXT needs client_id= and refresh=\n"); return -1; }
    unsigned k = 0;
    k = samd_put(body, k, sizeof body, "{\"cmd\":\"");
    k = samd_escape(body, k, sizeof body, cmd, n);
    k = samd_put(body, k, sizeof body, "\",\"client_id\":\"");
    k = samd_escape(body, k, sizeof body, id, spot_len(id));
    k = samd_put(body, k, sizeof body, "\",\"refresh_token\":\"");
    k = samd_escape(body, k, sizeof body, rt, spot_len(rt));
    k = samd_put(body, k, sizeof body, "\"}");
    int got = svc_post(sv, "spotify", "/api/spotify/page", "application/json", body, k, out, max, status);
    samd_wipe(body, sizeof body);
    if (got >= 0 && svc_rotated[0] && sd_enter_jt(0)) {   /* the new token replaces the old, whole */
        unsigned m = 0;
        m = samd_put(body, m, sizeof body, "client_id="); m = samd_put(body, m, sizeof body, id);
        m = samd_put(body, m, sizeof body, "\nrefresh="); m = samd_put(body, m, sizeof body, svc_rotated);
        m = samd_put(body, m, sizeof body, "\n");
        kputs(fat_replace_file("SPOTIFY.TXT", body, m) ? "spotify: saved the new login\n" : "spotify: could not save the new login\n");
        fat_chdir("..");
        samd_wipe(body, sizeof body);
    }
    samd_wipe(f, sizeof f); samd_wipe(svc_rotated, sizeof svc_rotated);
    return got;
}
