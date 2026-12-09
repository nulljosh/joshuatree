/* keyrate_score.h: Keyrate's scoring, the real app's rules in integer C (16.4.0).
 *
 * The real Keyrate (nulljosh/keyrate) scores in web/score.js and makes every
 * port pass its tests/vectors.json, so a score means the same thing on the
 * web, the iPhone and here. This is that file's stats, missedKey and
 * topMisses with no floats and no 64-bit divides (an i386 ring-3 program has
 * no libgcc). tools/checks/keyrate-score-check.py runs all 30 vectors on the
 * host against this header.
 *
 * Words are every 5 characters typed, spaces included. A typed word scores
 * letter by letter against the word it was meant to be, and the space after
 * it counts as right only if the whole word was. Pure: no globals, no I/O.
 */
#ifndef KEYRATE_SCORE_H
#define KEYRATE_SCORE_H

struct kr_tally { unsigned correct, wrong, words; };   /* words: typed exactly right */
struct kr_stats { unsigned wpm, raw, accuracy, correct, wrong, words; };

/* Adds one typed word (w, wn chars) meant as t (tn chars). space_after: a space
   followed it, which every word but the last one has. */
static inline void kr_word(struct kr_tally *s, const char *w, int wn, const char *t, int tn, int space_after) {
    int same = wn == tn;
    for (int c = 0; c < wn; c++) {
        if (c < tn && w[c] == t[c]) s->correct++;
        else { s->wrong++; same = 0; }
    }
    if (same) s->words++;
    if (space_after) { if (same) s->correct++; else s->wrong++; }
}

/* Math.round(n * 12000 / ms) for n >= 0: wpm is n / 5 per minute. */
static inline unsigned kr_per_min(unsigned n, unsigned ms) { return (2u * n * 12000u + ms) / (2u * ms); }

/* ms: the run's length in milliseconds; under 1 counts as 1, as score.js's 0.001 s floor does. */
static inline void kr_stats(const struct kr_tally *s, unsigned ms, struct kr_stats *o) {
    unsigned total = s->correct + s->wrong;
    if (ms < 1) ms = 1;
    o->wpm = kr_per_min(s->correct, ms);
    o->raw = kr_per_min(total, ms);
    o->accuracy = total ? (2u * s->correct * 100u + total) / (2u * total) : 100u;
    o->correct = s->correct; o->wrong = s->wrong; o->words = s->words;
}

/* The key a keystroke should have been, or 0 if it was right. c is the position
   in the typed word w; c == wn is the space after it. An extra letter should have
   been the space, an early space the next letter. Lower case, like score.js. */
static inline char kr_lower(char k) { return k >= 'A' && k <= 'Z' ? (char)(k + 32) : k; }
static inline char kr_missed(const char *w, int wn, const char *t, int tn, int c) {
    if (c < wn) return (c < tn && w[c] == t[c]) ? 0 : (c < tn ? kr_lower(t[c]) : ' ');
    return c < tn ? kr_lower(t[c]) : 0;
}

/* Miss counts live in 27 slots: 0 is space, 1 to 26 are a to z. */
static inline int kr_slot(char k) { k = kr_lower(k); return k == ' ' ? 0 : (k >= 'a' && k <= 'z') ? k - 'a' + 1 : -1; }
static inline char kr_key(int slot) { return slot == 0 ? ' ' : (char)('a' + slot - 1); }

/* topMisses: up to five keys missed most, worst first, ties in key order (space
   sorts first, as ' ' < 'a'). Writes slots to out, returns how many. */
static inline int kr_top(const unsigned misses[27], int out[5]) {
    int n = 0;
    while (n < 5) {
        int best = -1;
        for (int s = 0; s < 27; s++) {
            int taken = 0;
            for (int i = 0; i < n; i++) if (out[i] == s) taken = 1;
            if (taken || !misses[s]) continue;
            if (best < 0 || misses[s] > misses[best]) best = s;
        }
        if (best < 0) break;
        out[n++] = best;
    }
    return n;
}

#endif
