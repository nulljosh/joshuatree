/* id3.h: a song's title and artist from the ID3v2 tag at its start. Its own file since 30.4.0: libjt/mp3.c has it for the Music app,
 * and the Pi's kernel (arch/arm64/samfiles.h) to find a song Samantha was asked to play. Never reads outside buf. */
#ifndef LIBJT_ID3_H
#define LIBJT_ID3_H
#include <stdint.h>
/* Copies one ID3 text frame's body (encoding byte first) into out as plain ASCII, stopping at its NUL. */
static void id3_text(const uint8_t *d, uint32_t n, char *out, int cap) {
    int o = 0;
    uint32_t i = 1;
    if (n < 1 || cap < 1) { if (cap > 0) out[0] = 0; return; }
    uint8_t enc = d[0];
    if (enc == 1 || enc == 2) {                         /* UTF-16: a BOM says which byte of each pair is the low one */
        int le = 1;
        if (n >= 3 && d[1] == 0xFE && d[2] == 0xFF) { le = 0; i = 3; }
        else if (n >= 3 && d[1] == 0xFF && d[2] == 0xFE) i = 3;
        else if (enc == 2) le = 0;
        for (; i + 1 < n && o < cap - 1; i += 2) {
            uint8_t lo = d[i + (le ? 0 : 1)], hi = d[i + (le ? 1 : 0)];
            if (lo == 0 && hi == 0) break;
            out[o++] = hi || lo < 0x20 || lo >= 0x7F ? '?' : (char)lo;
        }
    } else {
        for (; i < n && o < cap - 1; i++) {
            uint8_t c = d[i];
            if (c == 0) break;
            if (enc == 3 && c >= 0x80 && c < 0xC0) continue;   /* a UTF-8 continuation byte: the '?' already stands for it */
            out[o++] = c < 0x20 || c >= 0x7F ? '?' : (char)c;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

static int id3_is(const uint8_t *f, const char *w) { for (int i = 0; w[i]; i++) if (f[i] != (uint8_t)w[i]) return 0; return 1; }
static int id3_tags(const uint8_t *buf, uint32_t len, char *title, int tn, char *artist, int an) {
    if (tn > 0) title[0] = 0;
    if (an > 0) artist[0] = 0;
    if (len < 10 || buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3') return 0;
    uint8_t ver = buf[3];
    if (ver < 2 || ver > 4) return 0;
    uint32_t end = 10 + (((uint32_t)buf[6] << 21) | ((uint32_t)buf[7] << 14) | ((uint32_t)buf[8] << 7) | buf[9]);
    if (end > len) end = len;                           /* a short read of a long tag: use what is here */
    uint32_t p = 10;
    int idl = ver == 2 ? 3 : 4, hdr = ver == 2 ? 6 : 10;
    if (ver >= 3 && (buf[5] & 0x40) && p + 4 <= end) {  /* an extended header comes first: skip it */
        uint32_t x = ((uint32_t)buf[10] << 24) | ((uint32_t)buf[11] << 16) | ((uint32_t)buf[12] << 8) | buf[13];
        if (ver == 4) x = ((uint32_t)buf[10] << 21) | ((uint32_t)buf[11] << 14) | ((uint32_t)buf[12] << 7) | buf[13];
        else x += 4;
        if (x > end - p) return 0;
        p += x;
    }
    while (p + hdr <= end && buf[p] != 0) {
        const uint8_t *f = buf + p;
        uint32_t sz = ver == 2 ? ((uint32_t)f[3] << 16) | ((uint32_t)f[4] << 8) | f[5]
                    : ver == 3 ? ((uint32_t)f[4] << 24) | ((uint32_t)f[5] << 16) | ((uint32_t)f[6] << 8) | f[7]
                               : ((uint32_t)f[4] << 21) | ((uint32_t)f[5] << 14) | ((uint32_t)f[6] << 7) | f[7];
        uint32_t body = p + (uint32_t)hdr;
        uint32_t avail = end - body;
        uint32_t use = sz < avail ? sz : avail;         /* the last frame may be cut off by a short read */
        int is_t = idl == 3 ? id3_is(f, "TT2") : id3_is(f, "TIT2");
        int is_a = idl == 3 ? id3_is(f, "TP1") : id3_is(f, "TPE1");
        if (is_t && tn > 0) id3_text(buf + body, use, title, tn);
        if (is_a && an > 0) id3_text(buf + body, use, artist, an);
        if (sz > avail) break;
        p = body + sz;
    }
    return tn > 0 && title[0] != 0;
}
#endif
