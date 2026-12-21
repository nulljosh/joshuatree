/* Host test for user/libjt/mp3.c: golden values, bad headers, then mutation fuzz. Built with ASan+UBSan. */
#include "../../user/libjt/mp3.h"
#include <stdio.h>
const char *__asan_default_options(void) { return "detect_leaks=0"; }   /* the fixture buffers live to exit on purpose; ASan still judges every overrun */
#include <stdlib.h>
#include <string.h>

extern void srand(unsigned int);
extern int rand(void);

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static uint8_t *slurp(const char *dir, const char *n, uint32_t *len) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, n);
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(2); }
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    rewind(f);
    uint8_t *b = malloc(*len ? *len : 1);
    fread(b, 1, *len, f);
    fclose(f);
    return b;
}

static uint8_t *exact(const uint8_t *src, uint32_t n) {
    uint8_t *c = malloc(n ? n : 1);
    memcpy(c, src, n);
    return c;
}

static int count_zero_crossings(const int16_t *pcm, uint32_t n) {
    int crossings = 0;
    for (uint32_t i = 1; i < n; i++) {
        int prev = pcm[i-1], curr = pcm[i];
        if ((prev < 0 && curr >= 0) || (prev >= 0 && curr < 0)) crossings++;
    }
    return crossings;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    uint32_t n;
    struct mp3 m;
    static int16_t out[16384];

    /* golden values: mono at 22050 Hz */
    uint8_t *mono22 = slurp(dir, "mono22.mp3", &n); uint32_t n0 = n;
    CHECK(mp3_open(&m, mono22, n) == MP3_OK);
    CHECK(m.rate == 22050 && m.channels == 1);
    uint32_t samples = 0;
    static int16_t big_out[131072];
    const uint32_t most = 32768, most2 = 65536;   /* frames: mono, then stereo */
    while (samples < most) {
        uint32_t r = mp3_read16(&m, big_out + samples, most - samples);
        if (!r) break;
        samples += r;
    }
    CHECK(samples > 20000 && samples < 25000);
    int lo = 32767, hi = -32768;
    for (uint32_t i = 0; i < samples; i++) {
        if (big_out[i] < lo) lo = big_out[i];
        if (big_out[i] > hi) hi = big_out[i];
    }
    printf("mp3-host: mono peak-to-peak %d\n", hi - lo);
    CHECK(hi - lo > 6400 && hi - lo < 15360);                       /* ffmpeg's default sine is 1/8 scale: about 8192 from bottom to top */
    { int odd = 0; for (uint32_t i = 0; i < samples; i++) odd += (big_out[i] & 255) != 0; CHECK(odd > 15000); }   /* 28.0.0: the low byte is sound too, not 8 bits widened */
    int hz = (int)((uint64_t)count_zero_crossings(big_out + 2304, samples - 2304) * m.rate / (2ull * (samples - 2304)));
    CHECK(hz >= 430 && hz <= 450);                                  /* the 440 Hz sine came back at 440 Hz */

    /* chunked reads must equal one big read: a frame that straddles two calls keeps its tail */
    { struct mp3 a, b; mp3_open(&a, mono22, n0); mp3_open(&b, mono22, n0);
      static int16_t whole[32768], parts[32768]; uint32_t wn = 0, pn = 0, r;
      while ((r = mp3_read16(&a, whole + wn, 32768 - wn)) > 0) wn += r;
      while (pn < 32768 && (r = mp3_read16(&b, parts + pn, 1000 < 32768 - pn ? 1000 : 32768 - pn)) > 0) pn += r;
      CHECK(wn == pn && wn > 20000 && memcmp(whole, parts, wn * 2) == 0); }
    /* total length and seek: 1 s of 22050 Hz, and seeking must land on the same samples as playing through */
    { struct mp3 a, b; static int16_t full[32768], part[4096];
      mp3_open(&a, mono22, n0); uint32_t got = 0, r;
      CHECK(a.frames > 21000 && a.frames < 25000);
      while ((r = mp3_read16(&a, full + got, 32768 - got)) > 0) got += r;
      mp3_open(&b, mono22, n0);
      CHECK(mp3_seek(&b, 9000) == MP3_OK && b.next == 9000);
      uint32_t pr = mp3_read16(&b, part, 4000); CHECK(pr == 4000 && b.next == 13000);
      long diff = 0; for (uint32_t i = 1200; i < 4000; i++) diff += abs((int)part[i] - (int)full[9000 + i]);
      CHECK(diff / 2800 <= 512);                             /* same audio after the first frame of warm-up */
      CHECK(mp3_seek(&b, 0) == MP3_OK && mp3_read16(&b, part, 2000) == 2000);
      CHECK(mp3_seek(&b, 99999999) == MP3_OK);               /* past the end clamps, no crash */
      long diff0 = 0; for (uint32_t i = 1200; i < 2000; i++) diff0 += abs((int)part[i] - (int)full[i]); CHECK(diff0 / 800 <= 512); }
    /* a damaged frame mid-song must not stop the read: mp3_open's header scan counts it, and the player ends a song only
       when it has sent `frames` samples, so a read that stopped short left the song hanging for ever (found in the Music QA) */
    { struct mp3 a, b; static int16_t sink[8192]; uint32_t got = 0, r, all = 0;
      mp3_open(&a, mono22, n0);
      while (got < 576 * 10 && (r = mp3_read16(&a, sink, 576 * 10 - got)) > 0) got += r;   /* a.pos is now the start of frame 10 */
      uint8_t *bad = exact(mono22, n0);
      for (uint32_t k = 4; k < 14 && a.pos + k < n0; k++) bad[a.pos + k] = 0xFF;   /* its side info */
      CHECK(mp3_open(&b, bad, n0) == MP3_OK);
      while ((r = mp3_read16(&b, sink, 8192)) > 0) all += r;
      CHECK(all == b.frames);
      CHECK(mp3_seek(&b, 8000) == MP3_OK && mp3_read16(&b, sink, 2000) == 2000);          /* and a seek past it still lands */
      mp3_close(&a); mp3_close(&b); free(bad); }
    /* stereo at 44100 Hz */
    uint8_t *stereo44 = slurp(dir, "stereo44.mp3", &n);
    CHECK(mp3_open(&m, stereo44, n) == MP3_OK);
    CHECK(m.rate == 44100 && m.channels == 2);
    samples = 0;
    while (samples < most2) {
        uint32_t r = mp3_read16(&m, big_out + samples * 2, most2 - samples);
        if (!r) break;
        samples += r;
    }
    CHECK(samples > 30000);

    /* rewind */
    mp3_rewind(&m);
    uint32_t samples_after_rewind = mp3_read16(&m, out, 1000);
    CHECK(samples_after_rewind > 900);

    /* bad inputs */
    uint8_t *t = exact(mono22, 10);
    CHECK(mp3_open(&m, t, 10) != MP3_OK);
    free(t);

    uint8_t empty[] = {};
    CHECK(mp3_open(&m, empty, 0) != MP3_OK);

    uint8_t garbage[1024];
    memset(garbage, 0xFF, sizeof(garbage));
    CHECK(mp3_open(&m, garbage, sizeof(garbage)) != MP3_OK);

    /* basic error handling: truncated files must error, not crash */
    for (uint32_t truncate = 1; truncate < 100; truncate++) {
        uint8_t *t = exact(mono22, truncate);
        mp3_open(&m, t, truncate);
        free(t);
    }

    printf(fails ? "mp3-host: %d FAILED\n" : "mp3-host: ok\n", fails);

    {   /* ID3 titles: the three tag versions, the three text encodings, a cut-off read, and garbage */
        char t[40], a[28];
        static const uint8_t v23[] = {'I','D','3',3,0,0, 0,0,0,0x23,
            'T','I','T','2', 0,0,0,9, 0,0, 0, 'N','e','v','e','r',' ','G','o',
            'T','P','E','1', 0,0,0,6, 0,0, 0, 'R','i','c','k',' '};
        CHECK(mp3_id3(v23, sizeof v23, t, sizeof t, a, sizeof a) == 1 && !strcmp(t, "Never Go") && !strcmp(a, "Rick"));
        static const uint8_t v24[] = {'I','D','3',4,0,0, 0,0,0,0x1C,
            'T','I','T','2', 0,0,0,6, 0,0, 3, 'C','a','f',0xC3,0xA9,
            'T','P','E','1', 0,0,0,2, 0,0, 3, 'X'};
        CHECK(mp3_id3(v24, sizeof v24, t, sizeof t, a, sizeof a) == 1 && !strcmp(t, "Caf?") && !strcmp(a, "X"));
        static const uint8_t v22[] = {'I','D','3',2,0,0, 0,0,0,0x13,
            'T','T','2', 0,0,5, 0, 'H','i','!','!',
            'T','P','1', 0,0,2, 0, 'Z'};
        CHECK(mp3_id3(v22, sizeof v22, t, sizeof t, a, sizeof a) == 1 && !strcmp(t, "Hi!!") && !strcmp(a, "Z"));
        static const uint8_t u16[] = {'I','D','3',3,0,0, 0,0,0,0x13,
            'T','I','T','2', 0,0,0,9, 0,0, 1, 0xFF,0xFE, 'A',0, 'B',0, 'C',0};
        CHECK(mp3_id3(u16, sizeof u16, t, sizeof t, a, sizeof a) == 1 && !strcmp(t, "ABC") && a[0] == 0);
        CHECK(mp3_id3(v23, 30, t, sizeof t, a, sizeof a) == 1 && !strcmp(t, "Never Go") && a[0] == 0);   /* the read ended inside the artist frame */
        CHECK(mp3_id3(v23, 14, t, sizeof t, a, sizeof a) == 0 && t[0] == 0);
        CHECK(mp3_id3(v23, 5, t, sizeof t, a, sizeof a) == 0);
        CHECK(mp3_id3(v23, sizeof v23, t, 4, a, 3) == 1 && !strcmp(t, "Nev") && !strcmp(a, "Ri"));      /* small outputs stay terminated */
        srand(7);
        for (int it = 0; it < 4000; it++) {                   /* bit-flipped tags never run off the buffer (ASan judges) */
            uint8_t *m = exact(v23, sizeof v23);
            for (int k = 0; k < 4; k++) m[rand() % sizeof v23] = (uint8_t)rand();
            uint32_t n = 1 + (uint32_t)rand() % sizeof v23;
            uint8_t *e = exact(m, n); free(m);
            mp3_id3(e, n, t, sizeof t, a, sizeof a);
            free(e);
        }
    }
    return fails != 0;
}
