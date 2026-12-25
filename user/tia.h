/* tia.h: a small picture chip in the manner of Atari's TIA (30.38.0), the second part of the Atari-style console in
 * docs/ROADMAP.md. user/cpu6502.h is the processor that drives it.
 *
 * The chip has no picture memory. It draws a line of 160 dots while the program changes its registers, from two players,
 * two missiles, a ball and a 40-block playfield. A line is 228 clocks, the first 68 of them blank, and the processor gets
 * one cycle for every three. The owner runs a processor instruction, calls tia_run with three times its cycles, and only
 * then hands over what the instruction wrote, as a store writes on its last cycle. If wait is set after a write, the
 * processor sleeps to the end of the line: tia_run(t, TIA_CLOCKS - t->x).
 *
 * pix is the owner's, TIA_W by TIA_LINES bytes, each one a colour as the program wrote it. A picture is complete when
 * frames goes up, and it was tall lines high. in holds the six inputs, bit 7 of each; a pressed fire button reads 0.
 * Not here yet: sound and what the colours look like. Not modelled: RSYNC, HMOVE outside the blank (it does nothing), the
 * input latches, and a player moved in mid-line skipping its first copy on that line.
 * tools/checks/tia-check.py holds it to the published register behaviour on the host.
 * Pure: no globals, no I/O, no division.
 */
#ifndef TIA_H
#define TIA_H

#define TIA_W      160u
#define TIA_LINES  312u   /* the most lines kept; a program that never ends its picture draws no further */
#define TIA_BLANK  68u
#define TIA_CLOCKS 228u

enum {   /* the registers a program writes */
    TIA_VSYNC = 0x00, TIA_VBLANK, TIA_WSYNC, TIA_RSYNC, TIA_NUSIZ0, TIA_NUSIZ1, TIA_COLUP0, TIA_COLUP1, TIA_COLUPF, TIA_COLUBK,
    TIA_CTRLPF, TIA_REFP0, TIA_REFP1, TIA_PF0, TIA_PF1, TIA_PF2, TIA_RESP0, TIA_RESP1, TIA_RESM0, TIA_RESM1, TIA_RESBL,
    TIA_GRP0 = 0x1B, TIA_GRP1, TIA_ENAM0, TIA_ENAM1, TIA_ENABL, TIA_HMP0, TIA_HMP1, TIA_HMM0, TIA_HMM1, TIA_HMBL,
    TIA_VDELP0, TIA_VDELP1, TIA_VDELBL, TIA_RESMP0, TIA_RESMP1, TIA_HMOVE, TIA_HMCLR, TIA_CXCLR
};

/* The objects, in the order of their registers. Each is also a bit in the mask of what covers a dot. */
enum { TIA_P0, TIA_P1, TIA_M0, TIA_M1, TIA_BL, TIA_PF };

struct tia {
    unsigned char reg[64];      /* the last value written to each register */
    unsigned char old[2], oldbl;   /* the delayed copies of both players' shapes and the ball's switch */
    unsigned char at[5];        /* the left edge of each object but the playfield, 0 to 159 */
    unsigned char cx[8], in[6];
    unsigned char comb, wait;   /* comb: HMOVE keeps this line's first 8 dots black */
    unsigned x, line, tall, frames;
    unsigned char *pix;
};

/* Extra copies for the low three bits of NUSIZ: 1 is 16 dots on, 2 is 32, 4 is 64. 5 and 7 are one wide player instead. */
static const unsigned char TIA_COPIES[8] = {0, 1, 2, 3, 4, 0, 6, 0};
/* The two pairs of objects each collision register reports, in bits 7 and 6; 0x40 is no object, so it never matches. */
#define TIA_PAIR(a, b) (1u << (a) | 1u << (b))
static const unsigned char TIA_HITS[8][2] = {
    {TIA_PAIR(TIA_M0, TIA_P1), TIA_PAIR(TIA_M0, TIA_P0)}, {TIA_PAIR(TIA_M1, TIA_P0), TIA_PAIR(TIA_M1, TIA_P1)},
    {TIA_PAIR(TIA_P0, TIA_PF), TIA_PAIR(TIA_P0, TIA_BL)}, {TIA_PAIR(TIA_P1, TIA_PF), TIA_PAIR(TIA_P1, TIA_BL)},
    {TIA_PAIR(TIA_M0, TIA_PF), TIA_PAIR(TIA_M0, TIA_BL)}, {TIA_PAIR(TIA_M1, TIA_PF), TIA_PAIR(TIA_M1, TIA_BL)},
    {TIA_PAIR(TIA_BL, TIA_PF), 0x40},                     {TIA_PAIR(TIA_P0, TIA_P1), TIA_PAIR(TIA_M0, TIA_M1)},
};

/* How far dot p is past the start of the last copy of an object that begins at or before it, round the edge of the line. */
static inline unsigned tia_into(const struct tia *t, unsigned who, unsigned p, unsigned copies) {
    unsigned d = p >= t->at[who] ? p - t->at[who] : p + TIA_W - t->at[who];
    if ((copies & 4) && d >= 64) return d - 64;
    if ((copies & 2) && d >= 32) return d - 32;
    if ((copies & 1) && d >= 16) return d - 16;
    return d;
}
static inline unsigned tia_player(const struct tia *t, unsigned n, unsigned p) {
    unsigned size = t->reg[TIA_NUSIZ0 + n] & 7, wide = size == 5 ? 1 : size == 7 ? 2 : 0;
    unsigned shape = (t->reg[TIA_VDELP0 + n] & 1) ? t->old[n] : t->reg[TIA_GRP0 + n];
    unsigned d = tia_into(t, n, p, TIA_COPIES[size]);
    if (wide) d = (d - 1) >> wide;   /* a wide player starts one dot late; before it, d wraps to a huge number */
    if (d > 7) return 0;
    return shape >> ((t->reg[TIA_REFP0 + n] & 8) ? d : 7 - d) & 1;
}
static inline unsigned tia_missile(const struct tia *t, unsigned n, unsigned p) {
    unsigned size = t->reg[TIA_NUSIZ0 + n];
    if (!(t->reg[TIA_ENAM0 + n] & 2) || (t->reg[TIA_RESMP0 + n] & 2)) return 0;
    return tia_into(t, TIA_M0 + n, p, TIA_COPIES[size & 7]) < 1u << (size >> 4 & 3);
}
static inline unsigned tia_ball(const struct tia *t, unsigned p) {
    unsigned on = (t->reg[TIA_VDELBL] & 1) ? t->oldbl : t->reg[TIA_ENABL];
    return (on & 2) && tia_into(t, TIA_BL, p, 0) < 1u << (t->reg[TIA_CTRLPF] >> 4 & 3);
}
static inline unsigned tia_playfield(const struct tia *t, unsigned p) {   /* PF0 and PF2 are drawn low bit first, PF1 high bit first */
    unsigned i = p >> 2;
    if (i >= 20) i = (t->reg[TIA_CTRLPF] & 1) ? 39 - i : i - 20;
    if (i < 4) return t->reg[TIA_PF0] >> (4 + i) & 1;
    if (i < 12) return t->reg[TIA_PF1] >> (11 - i) & 1;
    return t->reg[TIA_PF2] >> (i - 12) & 1;
}

/* One dot: notes what touches what, and gives the colour of whatever is in front. */
static inline unsigned char tia_dot(struct tia *t, unsigned p) {
    unsigned ctl = t->reg[TIA_CTRLPF], from = TIA_COLUBK;
    unsigned m = tia_player(t, 0, p) << TIA_P0 | tia_player(t, 1, p) << TIA_P1 | tia_missile(t, 0, p) << TIA_M0
               | tia_missile(t, 1, p) << TIA_M1 | tia_ball(t, p) << TIA_BL | tia_playfield(t, p) << TIA_PF;
    if (m & (m - 1)) for (int i = 0; i < 8; i++) {
        if ((m & TIA_HITS[i][0]) == TIA_HITS[i][0]) t->cx[i] |= 0x80;
        if ((m & TIA_HITS[i][1]) == TIA_HITS[i][1]) t->cx[i] |= 0x40;
    }
    if ((ctl & 4) && (m & TIA_PAIR(TIA_BL, TIA_PF))) from = TIA_COLUPF;   /* the playfield in front, where score colours do not apply */
    else if (m & TIA_PAIR(TIA_P0, TIA_M0)) from = TIA_COLUP0;
    else if (m & TIA_PAIR(TIA_P1, TIA_M1)) from = TIA_COLUP1;
    else if ((ctl & 2) && (m & 1u << TIA_PF)) from = p < TIA_W / 2 ? TIA_COLUP0 : TIA_COLUP1;   /* score: each half in its player's colour */
    else if (m) from = TIA_COLUPF;
    return t->reg[from] & 0xFE;
}

static inline void tia_run(struct tia *t, unsigned clocks) {
    while (clocks--) {
        if (t->x >= TIA_BLANK) {
            unsigned p = t->x - TIA_BLANK;
            unsigned char c = t->comb && p < 8 ? 0 : tia_dot(t, p);
            if (t->reg[TIA_VBLANK] & 2) c = 0;
            if (t->line < TIA_LINES) t->pix[t->line * TIA_W + p] = c;
        }
        if (++t->x == TIA_CLOCKS) {
            t->x = 0; t->comb = t->wait = 0;
            if (t->line < TIA_LINES) t->line++;
        }
    }
}

static inline void tia_put(struct tia *t, unsigned who, int p) {   /* p is at most one line's width out of range */
    t->at[who] = (unsigned char)(p < 0 ? p + (int)TIA_W : p >= (int)TIA_W ? p - (int)TIA_W : p);
}

static inline void tia_write(struct tia *t, unsigned at, unsigned v) {
    unsigned n, size;
    at &= 63; v &= 0xFF;
    switch (at) {
    case TIA_VSYNC:   /* the end of the sync pulse starts a new picture */
        if ((t->reg[at] & 2) && !(v & 2)) { t->tall = t->line; t->line = 0; t->frames++; }
        break;
    case TIA_WSYNC: t->wait = t->x != 0; break;   /* right at the start of a line there is nothing to wait for */
    case TIA_RESP0: case TIA_RESP1: case TIA_RESM0: case TIA_RESM1: case TIA_RESBL:   /* put it where the beam is, a few dots late */
        n = at - TIA_RESP0; size = n < TIA_M0 ? 5 : 4;
        tia_put(t, n, (int)(t->x < TIA_BLANK ? size - 2 : t->x - TIA_BLANK + size));
        break;
    case TIA_GRP0: t->old[1] = t->reg[TIA_GRP1]; break;   /* writing one player's shape lets the other's delayed one through */
    case TIA_GRP1: t->old[0] = t->reg[TIA_GRP0]; t->oldbl = t->reg[TIA_ENABL]; break;
    case TIA_RESMP0: case TIA_RESMP1:   /* a missile let go starts from the middle of its player */
        n = at - TIA_RESMP0; size = t->reg[TIA_NUSIZ0 + n] & 7;
        if ((t->reg[at] & 2) && !(v & 2)) tia_put(t, TIA_M0 + n, t->at[n] + (size == 5 ? 8 : size == 7 ? 16 : 4));
        break;
    case TIA_HMOVE:   /* each object moves by its top four bits: 7 left to 8 right */
        if (t->x >= TIA_BLANK) break;
        for (n = 0; n < 5; n++) tia_put(t, n, t->at[n] - ((t->reg[TIA_HMP0 + n] >> 4 ^ 8) - 8));
        t->comb = 1;
        break;
    case TIA_HMCLR: for (n = 0; n < 5; n++) t->reg[TIA_HMP0 + n] = 0; break;
    case TIA_CXCLR: for (n = 0; n < 8; n++) t->cx[n] = 0; break;
    }
    t->reg[at] = (unsigned char)v;
}

static inline unsigned char tia_read(const struct tia *t, unsigned at) {   /* 0 to 7 are the collisions, 8 to 13 the inputs */
    at &= 15;
    return at < 8 ? t->cx[at] : at < 14 ? t->in[at - 8] & 0x80 : 0;
}

#endif
