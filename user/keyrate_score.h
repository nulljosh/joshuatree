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

/* consistency (the real app's 2.1.0, score.js consistency, Monkeytype's way): how even the keys per second were, 0 to
   100. per[] holds the keys that landed in each whole second of the run. The real one is
   round(100 * (1 - tanh(cv + cv^3/3 + cv^5/5))) with cv the spread over the mean. No floats here: cv squared is
   (n * sum(b^2) - S^2) / S^2, and KR_CONS_CV2[r - 1] is the largest cv squared, in billionths, that still scores r.
   64-bit multiplies only, never a divide. The caller keeps a second's count at 60 or under and n at 600 or under, so
   nothing overflows. tools/checks/keyrate-consistency-check.py holds it to the formula. */
static const unsigned KR_CONS_CV2[100] = {
    1790414034u, 1527859861u, 1392124835u, 1296750480u, 1221922579u, 1159695950u, 1106045096u, 1058635585u, 1015987477u, 977100993u,
    941267721u, 907966693u, 876803199u, 847470802u, 819726710u, 793375217u, 768256237u, 744237141u, 721206827u, 699071314u,
    677750421u, 657175219u, 637286046u, 618030952u, 599364455u, 581246542u, 563641859u, 546519044u, 529850181u, 513610344u,
    497777210u, 482330744u, 467252916u, 452527478u, 438139755u, 424076479u, 410325635u, 396876333u, 383718695u, 370843753u,
    358243362u, 345910123u, 333837312u, 322018821u, 310449099u, 299123106u, 288036266u, 277184426u, 266563825u, 256171053u,
    246003028u, 236056960u, 226330337u, 216820890u, 207526581u, 198445578u, 189576239u, 180917097u, 172466840u, 164224301u,
    156188444u, 148358350u, 140733210u, 133312309u, 126095022u, 119080800u, 112269167u, 105659710u, 99252071u, 93045943u,
    87041062u, 81237206u, 75634184u, 70231837u, 65030032u, 60028658u, 55227624u, 50626855u, 46226290u, 42025882u,
    38025592u, 34225388u, 30625249u, 27225156u, 24025094u, 21025055u, 18225031u, 15625016u, 13225008u, 11025004u,
    9025001u, 7225000u, 5625000u, 4225000u, 3025000u, 2025000u, 1225000u, 625000u, 225000u, 25000u
};
static inline unsigned kr_consistency(const unsigned char *per, int n) {
    unsigned long long sum = 0, squares = 0;
    if (n < 2) return 100;
    for (int i = 0; i < n; i++) { sum += per[i]; squares += (unsigned)per[i] * per[i]; }
    if (!sum) return 0;
    unsigned long long den = sum * sum, num = (unsigned long long)n * squares - den;
    for (int r = 100; r >= 1; r--) if (num * 1000000000ULL <= (unsigned long long)KR_CONS_CV2[r - 1] * den) return (unsigned)r;
    return 0;
}

#endif
