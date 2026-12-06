/* arch/arm64/hear.h: included once, from ask.c, which keeps it under the god-file ceiling. Uses ask.c's statics.
   v16 steps 2 and 3: the Pi's voice both ways goes to the service `sam` asks (Turing: /api/stt, Whisper on Workers AI,
   and /api/speak, ElevenLabs), over the Pi's own HTTPS like direct_post, before the Mac's stt.py and /api/tts. A card's
   token goes only to the service the card named. */

/* One POST to the service: the body moved to raw[0] and its length, or -1 when it never answered or said no (printed). */
static int svc_post(const struct samd_service *sv, const char *who, const char *path, const char *type,
                    const char *body, unsigned blen, char *raw, unsigned max, int *status) {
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
    for (const char *p = "\r\nConnection: close\r\n\r\n"; *p; p++) req[k++] = *p;
    for (unsigned i = 0; i < blen; i++) req[k++] = body[i];
    kputs(who); kputs(": asking "); kputs(sv->host); kputs("\n");
    int n = -1;
    if (http_resolve_host(sv->host, &ip) && tls_connect(ip, (unsigned short)sv->port, sv->host) == 0 && tls_handshake() == 0)
        n = tls_exchange_timeout(req, k, raw, max - 1, ASK_TICKS);
    samd_wipe(req, k);                         /* it held the token */
    heap_release(mark);
    if (n <= 0) return -1;
    *status = http_status_of(raw, (unsigned)n);
    int start = http_body_start(raw, (unsigned)n);
    if (*status != 200 || start < 0) { kputs(who); kputs(": "); kputs(sv->host); kputs(" said "); kdec((unsigned)*status); kputs("\n"); return -1; }
    n -= start;
    for (int i = 0; i < n; i++) raw[i] = raw[start + i];
    return n;
}
static int hear_direct(const struct samd_service *sv, const short *pcm, unsigned got, char *raw, int *status) {   /* 15.5.0 */
    return svc_post(sv, "hear", "/api/stt", "application/octet-stream", (const char *)pcm, got * 2, raw, REPLY_MAX + 2048, status);
}
/* 15.6.0: [[say]] and the reader's lines from the service's /api/speak as 8-bit unsigned 16 kHz PCM ("format":"pcm8"),
   the sound path's own shape, so it goes straight in. body is voice_fetch's {"text":"..."}, with room for the format. */
static int speak_direct(const struct samd_service *sv, char *body, unsigned b) {
    b--;                                       /* the closing brace goes, the format and a new one come */
    for (const char *p = ",\"format\":\"pcm8\"}"; *p; p++) body[b++] = *p;
    unsigned long mark = heap_mark();
    char *raw = kmalloc(VOICE_MAX + 2048);
    int status = 0, n = raw ? svc_post(sv, "voice", "/api/speak", "application/json", body, b, raw, VOICE_MAX + 2048, &status) : -1;
    if (n <= 0) { heap_release(mark); return 0; }
    if ((unsigned)n > VOICE_MAX) n = VOICE_MAX;
    for (int i = 0; i < n; i++) voice_pcm[i] = (unsigned char)raw[i];
    heap_release(mark);
    voice_len = (unsigned)n; voice_pos = 0; voice_rate = SPEAK_RATE;
    kputs("voice: "); kdec(voice_len); kputs(" samples at 16000 Hz\n");
    voice_pump();
    return 1;
}
