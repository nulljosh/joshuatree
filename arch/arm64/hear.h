/* arch/arm64/hear.h: included once, from ask.c, which keeps it under the god-file ceiling. Uses ask.c's statics. */
/* 15.5.0, v16 step 2: the samples go to the service `sam` asks (Turing's /api/stt, Whisper on Workers AI), over the Pi's
   own HTTPS like direct_post, before the Mac's stt.py. The same contract: raw PCM in, one line of words out. A card's
   token goes only to the service the card named. The result as hear_post reads it: the body moved to raw[0], its length,
   or -1 when the service never answered (the relay is tried). */
static int hear_direct(const struct samd_service *sv, const short *pcm, unsigned got, char *raw, int *status) {
    unsigned long mark = heap_mark();          /* the heap only grows: the request goes back when this returns */
    char *req = kmalloc(got * 2 + SAMD_HOST_MAX + SAMD_TOKEN_MAX + 200);
    unsigned ip = 0;
    if (!req) { kputs("hear: out of memory\n"); heap_release(mark); return -1; }
    unsigned k = 0;
    const char *parts[] = {"POST /api/stt HTTP/1.0\r\nHost: ", sv->host, "\r\nContent-Type: application/octet-stream\r\n"};
    for (unsigned i = 0; i < 3; i++) for (const char *p = parts[i]; *p; p++) req[k++] = *p;
    if (sv->token_n) {
        for (const char *p = "Authorization: Bearer "; *p; p++) req[k++] = *p;
        for (unsigned i = 0; i < sv->token_n; i++) req[k++] = sv->token[i];
        req[k++] = '\r'; req[k++] = '\n';
    }
    for (const char *p = "Content-Length: "; *p; p++) req[k++] = *p;
    k += put_dec(req + k, got * 2);
    for (const char *p = "\r\nConnection: close\r\n\r\n"; *p; p++) req[k++] = *p;
    for (unsigned i = 0; i < got * 2; i++) req[k++] = ((const char *)pcm)[i];
    kputs("hear: asking "); kputs(sv->host); kputs("\n");
    int n = -1;
    if (http_resolve_host(sv->host, &ip) && tls_connect(ip, (unsigned short)sv->port, sv->host) == 0 && tls_handshake() == 0)
        n = tls_exchange_timeout(req, k, raw, REPLY_MAX + 2047, ASK_TICKS);
    samd_wipe(req, k);                         /* it held the token */
    heap_release(mark);
    if (n <= 0) return -1;
    *status = http_status_of(raw, (unsigned)n);
    int start = http_body_start(raw, (unsigned)n);
    if (*status != 200 || start < 0) { kputs("hear: "); kputs(sv->host); kputs(" said "); kdec((unsigned)*status); kputs("\n"); return -1; }
    n -= start;
    for (int i = 0; i < n; i++) raw[i] = raw[start + i];
    return n;
}
