/* 18.5.0: Keyrate's lessons (nulljosh/keyrate 2343c2c, web/score.js LESSON_SETS, lessonPool, FINGER): the home row,
 * then the top row, then the bottom row. A lesson is 25 words made of the letters learned so far, each holding one from
 * the newest row, with the next key lit on a keyboard and the finger that plays it named. 95% accuracy moves you on.
 * The list has too few real words for the home row (under KR_LESSON_MIN), so there it makes up short letter groups.
 * Pure and integer only, so tools/checks/keyrate-lesson-check.py runs it on the host against the real app's own test. */
#ifndef KEYRATE_LESSON_H
#define KEYRATE_LESSON_H

#define KR_LESSONS 3
#define KR_LESSON_WORDS 25   /* the real app's lesson button: data-n="25" */
#define KR_LESSON_MIN 40     /* lessonPool: fewer real words than this and it makes up letter groups */
#define KR_LESSON_PASS 95    /* accuracy that moves you to the next row */

static const char *const KR_LESSON_NAMES[KR_LESSONS] = { "home row", "top row", "bottom row" };
/* Each stage's letters: the rows so far. Each set starts with the one before it, so the newest row's letters
   (lessonPool's fresh) are the tail past the previous set's length. */
static const char *const KR_LESSON_SETS[KR_LESSONS] = { "asdfghjkl", "asdfghjklqwertyuiop", "asdfghjklqwertyuiopzxcvbnm" };

static inline int kr_lesson_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static inline int kr_lesson_has(const char *set, char c) { for (; *set; set++) if (*set == c) return 1; return 0; }
static inline const char *kr_lesson_fresh(int stage) { return KR_LESSON_SETS[stage] + (stage ? kr_lesson_len(KR_LESSON_SETS[stage - 1]) : 0); }

/* lessonPool's real words: those made only of the stage's letters and holding one from its newest row.
   Their indices into words go to out, in list order; how many returned. */
static inline int kr_lesson_words(const char *const *words, int n, int stage, unsigned short *out) {
    const char *all = KR_LESSON_SETS[stage], *fresh = kr_lesson_fresh(stage);
    int k = 0;
    for (int w = 0; w < n; w++) {
        int inside = 1, holds = 0;
        for (const char *c = words[w]; *c; c++) { inside &= kr_lesson_has(all, *c); holds |= kr_lesson_has(fresh, *c); }
        if (inside && holds) out[k++] = (unsigned short)w;
    }
    return k;
}

static inline unsigned kr_lesson_rand(unsigned *r) { *r = *r * 1103515245u + 12345u; return (*r >> 16) & 0x7fff; }

/* lessonPool's made-up group: 2 to 5 letters, the first from the newest row, each after it from the newest row half
   the time and from all the stage's letters otherwise. Writes the group and a 0 to out (6 bytes), returns its length. */
static inline int kr_lesson_group(int stage, unsigned *r, char *out) {
    const char *all = KR_LESSON_SETS[stage], *fresh = kr_lesson_fresh(stage);
    int na = kr_lesson_len(all), nf = kr_lesson_len(fresh), len = 2 + (int)(kr_lesson_rand(r) % 4);
    for (int i = 0; i < len; i++) {
        int new_row = i == 0 || kr_lesson_rand(r) % 2;
        out[i] = new_row ? fresh[kr_lesson_rand(r) % (unsigned)nf] : all[kr_lesson_rand(r) % (unsigned)na];
    }
    out[len] = 0;
    return len;
}

/* The stage after a lesson: up a row at KR_LESSON_PASS accuracy, staying on the bottom row once there. */
static inline int kr_lesson_after(int stage, int accuracy) { return accuracy >= KR_LESSON_PASS && stage < KR_LESSONS - 1 ? stage + 1 : stage; }

/* FINGER: which finger plays each key from the home position; "" for a key no finger is named for. */
static inline const char *kr_finger(char c) {
    static const char *const keys[9] = { "qaz", "wsx", "edc", "rfvtgb", "yhnujm", "ik", "ol", "p", " " };
    static const char *const names[9] = { "left pinky", "left ring", "left middle", "left index", "right index",
                                          "right middle", "right ring", "right pinky", "thumb" };
    if (!c) return "";
    for (int f = 0; f < 9; f++) if (kr_lesson_has(keys[f], c)) return names[f];
    return "";
}

#endif
