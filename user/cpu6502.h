/* cpu6502.h: a MOS 6502 processor core of our own (30.34.1), the first part of the Atari-style console in docs/ROADMAP.md.
 *
 * m65_step runs one instruction and returns the cycles it took. All memory goes through the owner's rd and wr, so the
 * picture and sound chip can sit on the same bus. The 151 published instructions are here, with decimal mode as the
 * first 6502s had it. Any other byte sets jam and stops the processor. Not modelled: the extra reads the real chip
 * makes and throws away, and the interrupt pins, which the Atari's 6507 does not have.
 * tools/checks/cpu6502-check.py holds it to the published lengths, cycles and results on the host.
 * Pure: no globals, no I/O, no division.
 */
#ifndef CPU6502_H
#define CPU6502_H

#define M65_C 0x01u
#define M65_Z 0x02u
#define M65_I 0x04u
#define M65_D 0x08u
#define M65_B 0x10u   /* only ever in the copy BRK and PHP push */
#define M65_U 0x20u   /* always reads 1 */
#define M65_V 0x40u
#define M65_N 0x80u

struct m65 {
    unsigned char a, x, y, s, p, jam;
    unsigned short pc;
    unsigned char (*rd)(void *bus, unsigned short at);
    void (*wr)(void *bus, unsigned short at, unsigned char v);
    void *bus;
};

/* Cycles before any page crossing or taken branch; 0 is not an instruction. */
static const unsigned char M65_CYCLES[256] = {
    7, 6, 0, 0, 0, 3, 5, 0, 3, 2, 2, 0, 0, 4, 6, 0,   /* 00 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* 10 */
    6, 6, 0, 0, 3, 3, 5, 0, 4, 2, 2, 0, 4, 4, 6, 0,   /* 20 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* 30 */
    6, 6, 0, 0, 0, 3, 5, 0, 3, 2, 2, 0, 3, 4, 6, 0,   /* 40 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* 50 */
    6, 6, 0, 0, 0, 3, 5, 0, 4, 2, 2, 0, 5, 4, 6, 0,   /* 60 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* 70 */
    0, 6, 0, 0, 3, 3, 3, 0, 2, 0, 2, 0, 4, 4, 4, 0,   /* 80 */
    2, 6, 0, 0, 4, 4, 4, 0, 2, 5, 2, 0, 0, 5, 0, 0,   /* 90 */
    2, 6, 2, 0, 3, 3, 3, 0, 2, 2, 2, 0, 4, 4, 4, 0,   /* A0 */
    2, 5, 0, 0, 4, 4, 4, 0, 2, 4, 2, 0, 4, 4, 4, 0,   /* B0 */
    2, 6, 0, 0, 3, 3, 5, 0, 2, 2, 2, 0, 4, 4, 6, 0,   /* C0 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* D0 */
    2, 6, 0, 0, 3, 3, 5, 0, 2, 2, 2, 0, 4, 4, 6, 0,   /* E0 */
    2, 5, 0, 0, 0, 4, 6, 0, 2, 4, 0, 0, 0, 4, 7, 0,   /* F0 */
};

static inline unsigned m65_rd(struct m65 *c, unsigned at) { return c->rd(c->bus, (unsigned short)at); }
static inline void m65_wr(struct m65 *c, unsigned at, unsigned v) { c->wr(c->bus, (unsigned short)at, (unsigned char)v); }
static inline unsigned m65_rd2(struct m65 *c, unsigned lo, unsigned hi) { unsigned v = m65_rd(c, lo); return v | m65_rd(c, hi) << 8; }
static inline unsigned m65_fetch(struct m65 *c) { return m65_rd(c, c->pc++); }
static inline unsigned m65_fetch2(struct m65 *c) { unsigned v = m65_fetch(c); return v | m65_fetch(c) << 8; }
static inline void m65_push(struct m65 *c, unsigned v) { m65_wr(c, 0x100u + c->s, v); c->s--; }
static inline unsigned m65_pull(struct m65 *c) { c->s++; return m65_rd(c, 0x100u + c->s); }
static inline unsigned m65_pull2(struct m65 *c) { unsigned v = m65_pull(c); return v | m65_pull(c) << 8; }
static inline void m65_flag(struct m65 *c, unsigned f, unsigned on) { c->p = (unsigned char)(on ? c->p | f : c->p & ~f); }
static inline unsigned char m65_nz(struct m65 *c, unsigned v) {   /* N and Z from a result, which it hands back as a byte */
    m65_flag(c, M65_Z, !(v & 0xFFu)); m65_flag(c, M65_N, v & 0x80u);
    return (unsigned char)v;
}

static inline void m65_reset(struct m65 *c) {
    c->a = c->x = c->y = c->jam = 0; c->s = 0xFD; c->p = M65_I | M65_U;
    c->pc = (unsigned short)m65_rd2(c, 0xFFFC, 0xFFFD);
}

static inline void m65_adc(struct m65 *c, unsigned m) {
    unsigned a = c->a, t = a + m + (c->p & M65_C);
    m65_nz(c, t);   /* in decimal mode Z still comes from the binary sum */
    if (c->p & M65_D) {
        unsigned l = (a & 15) + (m & 15) + (c->p & M65_C);
        if (l > 9) l = ((l + 6) & 15) + 16;
        t = (a & 0xF0) + (m & 0xF0) + l;
        m65_flag(c, M65_N, t & 0x80u);
    }
    m65_flag(c, M65_V, ~(a ^ m) & (a ^ t) & 0x80u);
    if ((c->p & M65_D) && t > 0x9F) t += 0x60;
    m65_flag(c, M65_C, t > 0xFF);
    c->a = (unsigned char)t;
}
static inline void m65_sbc(struct m65 *c, unsigned m) {   /* every flag is the binary one, in decimal mode too */
    int a = c->a, b = (int)m, borrow = !(c->p & M65_C), t = a - b - borrow, r = t;
    if (c->p & M65_D) {
        int l = (a & 15) - (b & 15) - borrow;
        if (l < 0) l = ((l - 6) & 15) - 16;
        r = (a & 0xF0) - (b & 0xF0) + l;
        if (r < 0) r -= 0x60;
    }
    m65_nz(c, (unsigned)t);
    m65_flag(c, M65_V, (unsigned)((a ^ b) & (a ^ t)) & 0x80u);
    m65_flag(c, M65_C, t >= 0);
    c->a = (unsigned char)r;
}
static inline void m65_cmp(struct m65 *c, unsigned reg, unsigned m) { m65_nz(c, reg - m); m65_flag(c, M65_C, reg >= m); }
static inline unsigned char m65_shift(struct m65 *c, unsigned kind, unsigned v) {   /* 0 ASL, 1 ROL, 2 LSR, 3 ROR */
    unsigned in = (kind & 1) ? c->p & M65_C : 0, out = kind < 2 ? v >> 7 : v & 1;
    v = kind < 2 ? v << 1 | in : v >> 1 | in << 7;
    m65_flag(c, M65_C, out);
    return m65_nz(c, v);
}

/* Where the operand is. The low five bits of the instruction choose how; LDX and STX index by Y where the rest use X. */
static inline unsigned m65_operand(struct m65 *c, unsigned op, unsigned *crossed) {
    unsigned at, by;
    switch (op & 0x1F) {
    case 0x00: case 0x02: case 0x09: at = c->pc++; return at;   /* the byte after the instruction */
    case 0x01: at = (m65_fetch(c) + c->x) & 0xFF; return m65_rd2(c, at, (at + 1) & 0xFF);
    case 0x04: case 0x05: case 0x06: return m65_fetch(c);
    case 0x0C: case 0x0D: case 0x0E: return m65_fetch2(c);
    case 0x14: case 0x15: case 0x16: return (m65_fetch(c) + (op == 0x96 || op == 0xB6 ? c->y : c->x)) & 0xFF;
    case 0x11: at = m65_fetch(c); at = m65_rd2(c, at, (at + 1) & 0xFF); by = c->y; break;
    case 0x19: at = m65_fetch2(c); by = c->y; break;
    default:   at = m65_fetch2(c); by = op == 0xBE ? c->y : c->x; break;   /* 1C, 1D, 1E */
    }
    by = (at + by) & 0xFFFF;
    *crossed = (at ^ by) >> 8 != 0;
    return by;
}

static inline int m65_step(struct m65 *c) {
    static const unsigned char TESTS[4] = {M65_N, M65_V, M65_C, M65_Z};   /* what each pair of branches looks at */
    if (c->jam) return 0;
    unsigned op = m65_fetch(c), at, v, crossed = 0;
    int n = M65_CYCLES[op];
    if (!n) { c->pc--; c->jam = 1; return 0; }
    if ((op & 0x1F) == 0x10) {
        v = m65_fetch(c);
        if (((c->p & TESTS[op >> 6]) != 0) == ((op >> 5) & 1)) {
            at = (c->pc + v - ((v & 0x80) << 1)) & 0xFFFF;
            n += (at ^ c->pc) >> 8 ? 2 : 1;
            c->pc = (unsigned short)at;
        }
        return n;
    }
    switch (op) {
    case 0x00:   /* BRK skips the byte after it */
        c->pc++;
        m65_push(c, c->pc >> 8); m65_push(c, c->pc & 0xFFu); m65_push(c, c->p | M65_B | M65_U);
        m65_flag(c, M65_I, 1);
        c->pc = (unsigned short)m65_rd2(c, 0xFFFE, 0xFFFF);
        return n;
    case 0x20:   /* JSR pushes the address of its own last byte */
        at = m65_fetch(c);
        m65_push(c, c->pc >> 8); m65_push(c, c->pc & 0xFFu);
        at |= m65_fetch(c) << 8; c->pc = (unsigned short)at;
        return n;
    case 0x40: c->p = (unsigned char)((m65_pull(c) & ~M65_B) | M65_U); c->pc = (unsigned short)m65_pull2(c); return n;
    case 0x60: c->pc = (unsigned short)(m65_pull2(c) + 1); return n;
    case 0x4C: c->pc = (unsigned short)m65_fetch2(c); return n;
    case 0x6C:   /* the pointer's second byte comes from the same page, as on the real chip */
        at = m65_fetch2(c);
        c->pc = (unsigned short)m65_rd2(c, at, (at & 0xFF00) | ((at + 1) & 0xFF));
        return n;
    case 0x08: m65_push(c, c->p | M65_B | M65_U); return n;
    case 0x28: c->p = (unsigned char)((m65_pull(c) & ~M65_B) | M65_U); return n;
    case 0x48: m65_push(c, c->a); return n;
    case 0x68: c->a = m65_nz(c, m65_pull(c)); return n;
    case 0x18: m65_flag(c, M65_C, 0); return n;
    case 0x38: m65_flag(c, M65_C, 1); return n;
    case 0x58: m65_flag(c, M65_I, 0); return n;
    case 0x78: m65_flag(c, M65_I, 1); return n;
    case 0xB8: m65_flag(c, M65_V, 0); return n;
    case 0xD8: m65_flag(c, M65_D, 0); return n;
    case 0xF8: m65_flag(c, M65_D, 1); return n;
    case 0x88: c->y = m65_nz(c, c->y - 1u); return n;
    case 0xC8: c->y = m65_nz(c, c->y + 1u); return n;
    case 0xCA: c->x = m65_nz(c, c->x - 1u); return n;
    case 0xE8: c->x = m65_nz(c, c->x + 1u); return n;
    case 0x8A: c->a = m65_nz(c, c->x); return n;
    case 0x98: c->a = m65_nz(c, c->y); return n;
    case 0xA8: c->y = m65_nz(c, c->a); return n;
    case 0xAA: c->x = m65_nz(c, c->a); return n;
    case 0xBA: c->x = m65_nz(c, c->s); return n;
    case 0x9A: c->s = c->x; return n;   /* TXS alone sets no flags */
    case 0xEA: return n;
    case 0x0A: case 0x2A: case 0x4A: case 0x6A: c->a = m65_shift(c, op >> 5, c->a); return n;
    }
    at = m65_operand(c, op, &crossed);
    switch (op) {   /* the stores, which must not read first */
    case 0x81: case 0x85: case 0x8D: case 0x91: case 0x95: case 0x99: case 0x9D: m65_wr(c, at, c->a); return n;
    case 0x86: case 0x8E: case 0x96: m65_wr(c, at, c->x); return n;
    case 0x84: case 0x8C: case 0x94: m65_wr(c, at, c->y); return n;
    }
    v = m65_rd(c, at);
    if ((op & 3) == 2 && op >> 5 != 5) {   /* shifts, DEC and INC: the old value is written back before the new one */
        m65_wr(c, at, v);
        m65_wr(c, at, op >> 5 < 4 ? m65_shift(c, op >> 5, v) : m65_nz(c, op >> 5 == 6 ? v - 1 : v + 1));
        return n;
    }
    if ((op & 3) == 1) {
        switch (op >> 5) {
        case 0: c->a = m65_nz(c, c->a | v); break;
        case 1: c->a = m65_nz(c, c->a & v); break;
        case 2: c->a = m65_nz(c, c->a ^ v); break;
        case 3: m65_adc(c, v); break;
        case 5: c->a = m65_nz(c, v); break;
        case 6: m65_cmp(c, c->a, v); break;
        case 7: m65_sbc(c, v); break;
        }
    } else if ((op & 3) == 2) c->x = m65_nz(c, v);   /* LDX */
    else switch (op >> 5) {
        case 1: m65_flag(c, M65_Z, !(c->a & v)); m65_flag(c, M65_N, v & 0x80u); m65_flag(c, M65_V, v & 0x40u); break;   /* BIT */
        case 5: c->y = m65_nz(c, v); break;
        case 6: m65_cmp(c, c->y, v); break;
        case 7: m65_cmp(c, c->x, v); break;
    }
    return n + (int)crossed;   /* only a read pays for crossing a page: the rest always take the longer time */
}

#endif
