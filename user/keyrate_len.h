/* 18.8.0: Keyrate's lengths, the real app's plain runs (nulljosh/keyrate apple/Keyrate/Session.swift `modes`): 15, 30
 * or 60 seconds, or 25 or 50 words. A timed run ends on the clock; a words run when its last word is typed, five
 * minutes at most. Words come a screen at a time, 25 at most and never past the target buffer, so a 50-word run of long
 * words is three screens and still exactly 50 words. Each length keeps its best wpm while the app is open, as the real
 * app's recordRun does per mode. Pure and integer only, so tools/checks/keyrate-length-check.py runs it on the host. */
#ifndef KEYRATE_LEN_H
#define KEYRATE_LEN_H

#define KR_LENS 5
#define KR_LEN_DEFAULT 1        /* 30 seconds, the run Keyrate always had */
#define KR_LEN_SCREEN 25        /* words dealt per screen at most */
#define KR_LEN_WORD_MAX 23      /* a dealt word is cut to this many letters, so a screen's room check holds */
#define KR_WORDS_TICKS 30000u   /* a words run: five minutes at most, at 100 Hz */

static const struct { int secs, words; const char *name; } KR_LEN[KR_LENS] = {
    { 15, 0, "15 seconds" }, { 30, 0, "30 seconds" }, { 60, 0, "60 seconds" }, { 0, 25, "25 words" }, { 0, 50, "50 words" },
};

/* Left and right before the first key: one step, wrapping. */
static inline int kr_len_step(int len, int d) { return ((len + d) % KR_LENS + KR_LENS) % KR_LENS; }
/* The clock's limit for a run of this length, in 100 Hz ticks. */
static inline unsigned kr_len_ticks(int len) { return KR_LEN[len].words ? KR_WORDS_TICKS : (unsigned)KR_LEN[len].secs * 100u; }

/* The next screen of a words run: up to KR_LEN_SCREEN words of list (n of them, picked by the same LCG as the timed
   run's), space-separated, into buf of cap bytes, stopping while a whole word still fits. *left drops by the words dealt
   and the length is returned. *left of 0 deals nothing. */
static inline int kr_len_fill(char *buf, int cap, const char *const *list, int n, unsigned *rng, int *left) {
    int len = 0, k = 0;
    while (k < KR_LEN_SCREEN && k < *left && len + 1 + KR_LEN_WORD_MAX < cap) {
        if (k) buf[len++] = ' ';
        *rng = *rng * 1103515245u + 12345u;
        const char *w = list[((*rng >> 16) & 0x7fff) % (unsigned)n];
        for (int c = 0; w[c] && c < KR_LEN_WORD_MAX; c++) buf[len++] = w[c];
        k++;
    }
    buf[len] = 0;
    *left -= k;
    return len;
}

/* The best wpm per length this session: returns the best after this run's wpm. */
static inline int kr_len_best(int *best, int len, int wpm) { if (wpm > best[len]) best[len] = wpm; return best[len]; }

#endif
