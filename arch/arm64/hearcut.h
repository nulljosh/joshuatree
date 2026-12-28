/* hearcut.h: a long recording cut at its pauses, into pieces the speech model can take (30.62.0). stt.c hears twelve seconds at most.
   The sound lies on a round tape, `size` samples long at 16 kHz; places on it are counted from the start of the recording and never
   wrap. A piece ends after a pause of 0.4 s once it is 3 s long, after 0.8 s at any length, and at 11 s at the quietest moment since
   its seventh second. Quiet is measured against the room: the softest 20 ms so far, forgotten slowly. Silence is not a piece: a model
   given nothing makes words up. tools/checks/arm64-echo-check.py runs this on the Mac. */
#ifndef HEARCUT_H
#define HEARCUT_H
#define CUT_FRAME 320u                  /* 20 ms */
#define CUT_LEAD (10 * CUT_FRAME)       /* the sound kept before the first word */
#define CUT_LONG (11 * 16000u)
struct cut { unsigned from, at, floor, loud, hush, low, low_at; };   /* floor: the room, times 256; loud, hush: frames of this piece with sound, and quiet ones in a row */

static void cut_piece(struct cut *c, unsigned from, unsigned hush) { c->from = from; c->loud = 0; c->hush = hush; c->low = ~0u; }
static void cut_begin(struct cut *c) { c->at = 0; c->floor = 200 << 8; cut_piece(c, 0, 0); }

/* One piece more, [*a, *b), out of the w samples recorded so far; 0 when there is none yet. last: the recording is over. */
static int cut_next(struct cut *c, const short *tape, unsigned size, unsigned w, int last, unsigned *a, unsigned *b) {
    while (w - c->at >= CUT_FRAME) {
        int mean = 0; unsigned m = 0;
        for (unsigned i = 0; i < CUT_FRAME; i++) mean += tape[(c->at + i) % size];
        mean /= (int)CUT_FRAME;
        for (unsigned i = 0; i < CUT_FRAME; i++) { int v = tape[(c->at + i) % size] - mean; m += (unsigned)(v < 0 ? -v : v); }
        m = m / CUT_FRAME << 8;
        c->floor = m < c->floor ? m : c->floor + c->floor / 2048 + 4;
        c->at += CUT_FRAME;
        if (m < (60 << 8) + c->floor / 2 * 5) c->hush++; else { c->hush = 0; c->loud++; }
        unsigned len = c->at - c->from;
        if (c->loud < 5) {              /* nobody has spoken yet; a click is not speech */
            if (c->hush >= 10) { c->loud = 0; if (len > CUT_LEAD) c->from = c->at - CUT_LEAD; }
            continue;
        }
        if (len >= 7 * 16000 && m <= c->low) { c->low = m; c->low_at = c->at; }
        if (c->hush >= 40 || (c->hush >= 20 && len >= 3 * 16000)) { *a = c->from; *b = c->at - (c->hush - 10) * CUT_FRAME; cut_piece(c, c->at - CUT_LEAD, 10); return 1; }
        if (len >= CUT_LONG) { *a = c->from; *b = c->at = c->low_at; cut_piece(c, c->at, 0); return 1; }
    }
    if (!last || c->loud < 5 || w - c->from < 4000) return 0;
    *a = c->from; *b = c->at = w; cut_piece(c, w, 0); return 1;
}
#endif
