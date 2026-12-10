/* 18.3.0: Keyrate's drill (nulljosh/keyrate dd63a27a, web/score.js drillPool, weakKeys, seenKeys, mergeMisses): a run of
 * 25 words drawn from the words that hold the letters you miss most for how often you type them.
 * Counts are per key slot as keyrate_score.h numbers them (0 space, 1 to 26 a to z) and kept across runs in tenths, so
 * the real app's fade, each run adds its counts and the older ones lose a tenth, is exact in integers.
 * Pure and integer only, so tools/checks/keyrate-drill-check.py runs it on the host against the real app's own tests. */
#ifndef KEYRATE_DRILL_H
#define KEYRATE_DRILL_H

#define KR_DRILL_WORDS 25   /* the real app's drill button: data-n="25" */
#define KR_DRILL_MIN 60     /* drillPool's min: fewer weak words than this and the whole list is used, to stay random */
#define KR_WEAK_MAX 5

/* mergeMisses: saved10 = saved10 * 0.9 + run * 10 (both in tenths of a count) */
static inline void kr_merge(unsigned saved10[27], const unsigned run[27]) {
    for (int i = 0; i < 27; i++) saved10[i] = saved10[i] * 9 / 10 + run[i] * 10;
}

/* seenKeys: how often each letter came up in the text typed (the first n bytes of t), added to run[27] */
static inline void kr_seen(const char *t, int n, unsigned run[27]) {
    for (int i = 0; i < n && t[i]; i++) {
        char c = t[i] >= 'A' && t[i] <= 'Z' ? (char)(t[i] + 32) : t[i];
        if (c >= 'a' && c <= 'z') run[c - 'a' + 1]++;
    }
}

/* weakKeys: letters only (slots 1 to 26) with a miss, ranked by (misses + 0.5) / (seen + 10), so one slip on a rare key
   does not top the list; the top KR_WEAK_MAX slots into out, how many returned. In tenths that is (m + 5) / (s + 100).
   Ties keep slot order (a before b), as a stable sort would. */
static inline int kr_weak(const unsigned m10[27], const unsigned s10[27], int out[KR_WEAK_MAX]) {
    int n = 0;
    for (int k = 1; k <= 26; k++) {
        if (!m10[k]) continue;
        unsigned long a = m10[k] + 5UL, b = s10[k] + 100UL;
        int at = n < KR_WEAK_MAX ? n : KR_WEAK_MAX;
        while (at > 0) {   /* insert after every key that ranks at least as high */
            int j = out[at - 1];
            if ((m10[j] + 5UL) * b >= a * (s10[j] + 100UL)) break;
            at--;
        }
        if (at >= KR_WEAK_MAX) continue;
        for (int i = (n < KR_WEAK_MAX ? n : KR_WEAK_MAX - 1); i > at; i--) out[i] = out[i - 1];
        out[at] = k;
        if (n < KR_WEAK_MAX) n++;
    }
    return n;
}

/* drillPool: indices into words[0..nw) of the words holding at least one weak letter, the highest share of weak letters
   first (so short words count as much as long ones), cut to max(min, ceil(found / 2)); every index in order when fewer
   than min are found or no weak key is a letter. Returns how many went into pool (pool holds nw). Stable, as JS's sort. */
static inline int kr_drill_pool(const char *const *words, int nw, const int *weak, int nweak, unsigned short *pool,
                                unsigned char *share_n, unsigned char *share_d, int min) {
    unsigned set = 0;
    for (int i = 0; i < nweak; i++) if (weak[i] >= 1 && weak[i] <= 26) set |= 1u << weak[i];
    int found = 0;
    if (set) for (int w = 0; w < nw; w++) {
        unsigned hit = 0, len = 0;
        for (const char *p = words[w]; *p; p++, len++) if (*p >= 'a' && *p <= 'z' && (set >> (*p - 'a' + 1) & 1)) hit++;
        if (!hit || !len) continue;
        if (len > 255) len = 255;
        int at = found;   /* insertion: after every word whose share is at least this one's */
        while (at > 0 && (unsigned)share_n[at - 1] * len < hit * share_d[at - 1]) {
            pool[at] = pool[at - 1]; share_n[at] = share_n[at - 1]; share_d[at] = share_d[at - 1]; at--;
        }
        pool[at] = (unsigned short)w; share_n[at] = (unsigned char)hit; share_d[at] = (unsigned char)len;
        found++;
    }
    if (!set || found < min) { for (int w = 0; w < nw; w++) pool[w] = (unsigned short)w; return nw; }
    int keep = (found + 1) / 2;
    return keep > min ? keep : min;
}
#endif
