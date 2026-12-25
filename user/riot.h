/* riot.h: the memory, timer and controls chip in the manner of the 6532, and the bus that joins it to the processor
 * (user/cpu6502.h), the picture chip (user/tia.h) and a cartridge (30.40.0), the third part of the Atari-style console
 * in docs/ROADMAP.md.
 *
 * console_reset takes a 2048 or 4096 byte cartridge and the picture memory tia.h asks for. console_step runs one
 * instruction, keeps both chips in step with it, and sleeps through a wait for the end of the line. The struct must not
 * move after a reset, as the processor keeps its address.
 * The processor sees 13 address lines: A12 is the cartridge; below it A7 picks this chip over the picture chip, and then
 * A9 picks its ports and timer over its 128 bytes. riot.in holds the joysticks and the switches, a 0 for pressed.
 * Not modelled: the port interrupt, cartridges over 4096 bytes, a read sees the chips as they stood when its
 * instruction began, and of two writes to a chip by one instruction only the last counts.
 * tools/checks/riot-check.py holds it on the host.
 * Pure: no globals, no I/O, no division.
 */
#ifndef RIOT_H
#define RIOT_H

#include "cpu6502.h"
#include "tia.h"

struct riot {
    unsigned char ram[128];
    unsigned char in[2], out[2], ddr[2];   /* port A is the joysticks, port B the switches; a 1 in ddr is an output */
    unsigned char intim, flag;             /* flag: bit 7 set once the timer has passed 0 */
    unsigned left, every;                  /* cycles to the next count, and between counts */
};

static inline void riot_tick(struct riot *r, unsigned cycles) {
    while (cycles--) {
        if (--r->left) continue;
        if (!r->intim--) r->flag = 0x80;
        r->left = r->flag ? 1 : r->every;   /* past 0 it counts every cycle */
    }
}

static inline void riot_write(struct riot *r, unsigned at, unsigned v) {
    static const unsigned short EVERY[4] = {1, 8, 64, 1024};
    if (!(at & 4)) {
        unsigned n = at >> 1 & 1;
        if (at & 1) r->ddr[n] = (unsigned char)v; else r->out[n] = (unsigned char)v;
    } else if (at & 0x10) {   /* the timer counts once straight away */
        r->every = EVERY[at & 3]; r->intim = (unsigned char)v; r->flag = 0; r->left = 1;
        riot_tick(r, 1);
    }
}

static inline unsigned char riot_read(struct riot *r, unsigned at) {
    if (!(at & 4)) {
        unsigned n = at >> 1 & 1;
        if (at & 1) return r->ddr[n];
        if (n) return (unsigned char)((r->out[1] & r->ddr[1]) | (r->in[1] & ~r->ddr[1]));
        return (unsigned char)(r->in[0] & (r->out[0] | ~r->ddr[0]));   /* a joystick can pull an output low */
    }
    if (at & 1) return r->flag;
    unsigned char v = r->intim;
    if (r->flag) { r->flag = 0; r->left = r->every; }   /* reading the count goes back to the slow rate */
    return v;
}

struct console {
    struct m65 cpu;
    struct tia tia;
    struct riot riot;
    const unsigned char *rom;
    unsigned mask;
    unsigned held, held_at, held_v;   /* a chip write waiting for its instruction to finish: 1 picture, 2 riot */
};

static inline unsigned char console_rd(void *bus, unsigned short at) {
    struct console *c = bus;
    if (at & 0x1000) return c->rom[at & c->mask];
    if (!(at & 0x80)) return tia_read(&c->tia, at);
    if (at & 0x200) return riot_read(&c->riot, at);
    return c->riot.ram[at & 127];
}

static inline void console_wr(void *bus, unsigned short at, unsigned char v) {
    struct console *c = bus;
    if (at & 0x1000) return;
    if ((at & 0x280) == 0x80) { c->riot.ram[at & 127] = v; return; }
    c->held = at & 0x80 ? 2 : 1; c->held_at = at; c->held_v = v;
}

static inline void console_reset(struct console *c, const unsigned char *rom, unsigned size, unsigned char *pix) {
    *c = (struct console){0};
    c->rom = rom; c->mask = size - 1;
    c->tia.pix = pix;
    for (int i = 0; i < 6; i++) c->tia.in[i] = 0x80;
    c->riot.in[0] = 0xFF; c->riot.in[1] = 0x0B;   /* nothing pressed, colour on */
    c->riot.left = c->riot.every = 1024;
    c->cpu.rd = console_rd; c->cpu.wr = console_wr; c->cpu.bus = c;
    m65_reset(&c->cpu);
}

/* Returns the instruction's cycles, 0 once the processor has stopped. */
static inline int console_step(struct console *c) {
    c->held = 0;
    int n = m65_step(&c->cpu);
    tia_run(&c->tia, (unsigned)n * 3);
    riot_tick(&c->riot, (unsigned)n);
    if (c->held == 1) tia_write(&c->tia, c->held_at, c->held_v);
    else if (c->held == 2) riot_write(&c->riot, c->held_at, c->held_v);
    while (c->tia.wait) { tia_run(&c->tia, 3); riot_tick(&c->riot, 1); }
    return n;
}

#endif
