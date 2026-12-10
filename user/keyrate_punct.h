/* 18.9.0: Keyrate's punctuation and numbers, the real app's toggle (nulljosh/keyrate apple/Keyrate/Session.swift
 * `decorate`): with it on, a plain run's word is a number from 0 to 999 one time in 25, else capitalised about one time
 * in 8, then ends in 's one time in 25, joins a second word with a hyphen 3 in 100, or takes a full stop (10 in 100),
 * a comma (10), a question mark (3) or an exclamation mark (2). Off, it is the word as it was, from the same single draw
 * the timed run always made, so plain runs are unchanged. Every word picked for a timed or words run comes from here.
 * Pure and integer only, so tools/checks/keyrate-punct-check.py runs it on the host. */
#ifndef KEYRATE_PUNCT_H
#define KEYRATE_PUNCT_H

#define KR_PICK_MAX 31   /* room for the longest word kr_pick writes, its NUL aside: two words of 13 and a hyphen is 27 */
#define KR_PICK_PART 13  /* each word of the list is cut to this many letters */

/* The app's LCG: one step, then a value from 0 to m - 1. */
static inline unsigned kr_draw(unsigned *rng, unsigned m) { *rng = *rng * 1103515245u + 12345u; return ((*rng >> 16) & 0x7fff) % m; }

static inline int kr_put(char *out, int k, const char *w) { for (int c = 0; w[c] && c < KR_PICK_PART; c++) out[k++] = w[c]; return k; }

/* One word of list (n of them) into out, which holds KR_PICK_MAX + 1 bytes, decorated when punct. Returns its length. */
static inline int kr_pick(const char *const *list, int n, unsigned *rng, int punct, char *out) {
    int k = kr_put(out, 0, list[kr_draw(rng, (unsigned)n)]);
    if (punct) {
        unsigned r = kr_draw(rng, 1000);
        if (r < 40) {   /* a number, 0 to 999: replaces the word */
            unsigned v = kr_draw(rng, 1000); k = 0;
            if (v >= 100) out[k++] = (char)('0' + v / 100);
            if (v >= 10) out[k++] = (char)('0' + v / 10 % 10);
            out[k++] = (char)('0' + v % 10);
        } else {
            if (r < 160 && out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
            unsigned e = kr_draw(rng, 1000);
            if (e < 40) { out[k++] = '\''; out[k++] = 's'; }
            else if (e < 70) { out[k++] = '-'; k = kr_put(out, k, list[kr_draw(rng, (unsigned)n)]); }
            else if (e < 170) out[k++] = '.';
            else if (e < 270) out[k++] = ',';
            else if (e < 300) out[k++] = '?';
            else if (e < 320) out[k++] = '!';
        }
    }
    out[k] = 0;
    return k;
}

#endif
