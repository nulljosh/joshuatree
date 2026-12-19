/* Sound Blaster 16 driver. See sb16.h for the contract.

   The DMA buffer is a 64KB NOLOAD section the linker script pins at a
   64KB-aligned physical address (boot/linker.ld's .dmabuf), so a transfer
   never crosses a 64KB boundary and stays under the ISA DMA 16MB ceiling.
   It lives inside the kernel's base map, reachable at the higher-half alias,
   and sits before _kernel_end, so pmm.c never hands its frames out. */
#include "sb16.h"
#include "serial.h"
#include "pic.h"
#include "irq.h"
#include "irqlock.h"
#include "kheap.h"

typedef unsigned int  u32;
typedef unsigned short u16;
typedef unsigned char u8;

static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }

#define SB_BASE      0x220
#define DSP_RESET    (SB_BASE + 0x6)
#define DSP_READ     (SB_BASE + 0xA)
#define DSP_WRITE    (SB_BASE + 0xC)
#define DSP_ACK16    (SB_BASE + 0xF)   /* reading it acks 16-bit IRQs */
#define DSP_RSTATUS  (SB_BASE + 0xE)   /* bit 7: data ready; reading it acks 8-bit IRQs */
#define SB_IRQ       5
#define POLL_LIMIT   100000u

#define DMA_CHUNK    0x8000u   /* 32KB: v86 (the landing demo) plays one full 64KB transfer as a beep; QEMU was fine either way */
extern u8 sb16_dma_buf[];              /* boot/linker.ld, 64KB, 64KB-aligned */
#define KERNEL_VIRTUAL_BASE 0xC0000000u

static int present = 0;
static volatile int irq_done = 0;
static void (*progress_fn)(unsigned int) = 0;
static u32 play_start = 0;

void sb16_set_progress(void (*fn)(unsigned int elapsed_ticks)) { progress_fn = fn; }

static void io_delay(void) { for (int i = 0; i < 16; i++) (void)inb(0x80); }

static void put_uint_serial(unsigned int v) {
    char d[12]; int n = 0;
    if (v == 0) d[n++] = '0';
    while (v) { d[n++] = (char)('0' + v % 10); v /= 10; }
    char out[12]; int o = 0;
    while (n) out[o++] = d[--n];
    out[o] = 0;
    serial_puts(out);
}

static int dsp_write(u8 v) {
    for (u32 t = 0; t < POLL_LIMIT; t++)
        if (!(inb(DSP_WRITE) & 0x80)) { outb(DSP_WRITE, v); return 1; }
    return 0;
}

static int dsp_read(u8 *out) {
    for (u32 t = 0; t < POLL_LIMIT; t++)
        if (inb(DSP_RSTATUS) & 0x80) { *out = inb(DSP_READ); return 1; }
    return 0;
}

static int rings_alloc(void);   /* below, with the rings */

int sb16_init(void) {
    present = 0;
    outb(DSP_RESET, 1);
    io_delay();                        /* spec asks for at least 3 microseconds */
    outb(DSP_RESET, 0);
    u8 v = 0;
    /* An absent card floats the bus to 0xFF, so require the exact 0xAA. */
    for (int tries = 0; tries < 8 && v != 0xAA; tries++)
        if (!dsp_read(&v)) break;
    if (v != 0xAA) { serial_puts("sb16: not found\n"); return 0; }
    if (!rings_alloc()) { serial_puts("sb16: no memory for the rings\n"); return 0; }
    present = 1;
    pic_set_mask(SB_IRQ, 0);
    dsp_write(0xD1);                   /* speaker on */
    serial_puts("sb16: found at 0x220, irq 5, dma 1\n");
    return 1;
}

int sb16_present(void) { return present; }

/* 1.9.26: async queue state (see sb16_queue below). Shared with the IRQ: only touched with
   interrupts off, or from the IRQ itself. */
#define AUD_RING   32768u      /* the microphone's, a power of two */
#define PLAY_RING  131072u     /* 28.0.0: an app's bytes waiting, a power of two: 0.74 s of 16-bit stereo at 44.1 kHz */
#define AUD_CHUNK  4096u       /* bytes per capture transfer, a quarter second at 16 kHz */
/* Bytes per playback DMA transfer. `played` is exact only when a transfer finishes; inside one it is
   extrapolated from the tick counter, so the transfer size bounds how far a picture that follows it
   (Movies) can be out. 1KB is 93 ms at 11 kHz and 23 ms at 44.1 kHz; the old 4KB was 370 ms and 93 ms. */
#define AUD_OUT_CHUNK 1024u
/* 26.21.8: both 32KB rings come from the heap once a card answers (sb16_init), not .bss. The six
   game passes took .bss to 8KB under the ring-3 window (tools/checks/bss-margin-check.py wants 16KB),
   and kernel/memmap.h has no room left to move the window. Every reader and writer is gated on
   `present`, which sb16_init only sets once both rings exist; with no card they are never touched. */
static u8 *aud_ring;
static volatile u32 aud_head, aud_tail;     /* free-running counts; used = head - tail */
static volatile u32 aud_rate = 16000, aud_fmt;   /* 28.0.0: SND_S16 and SND_STEREO */
static volatile int aud_flying;             /* an async transfer is in flight */
static volatile int aud_end;                /* the producer said the clip is complete */
static volatile int aud_blocking;           /* sb16_play/record owns the DMA buffer */
static volatile u32 aud_done;               /* bytes of finished transfers */
static volatile u32 aud_chunk_n, aud_chunk_t0;
static void aud_kick(void);
static void out16_irq(void);
/* 1.9.26: async capture for SYS_AUDIO_RECORD. Mirror of the play queue: a 32KB ring the IRQ fills
   from 4KB single-cycle ADC transfers, a reader that drains it. Shares sb16_dma_buf with playback,
   so it is exclusive with the queue and with sb16_play/record. Touched with irq_save or from the IRQ. */
static u8 *rec_ring;                        /* heap, like aud_ring */
static int rings_alloc(void) {
    if (!aud_ring) aud_ring = kmalloc(PLAY_RING);
    if (!rec_ring) rec_ring = kmalloc(AUD_RING);
    return aud_ring && rec_ring;
}
static volatile u32 rec_head, rec_tail;     /* free-running; used = head - tail; overrun drops the oldest */
static volatile u32 rec_rate = 16000;
static volatile int rec_on;                 /* START seen, STOP not yet: the IRQ chains the next chunk */
static volatile int rec_flying;             /* a capture transfer is in flight */
static void rec_kick(void);
void sb16_irq(void) {
    (void)inb(DSP_RSTATUS);            /* 8-bit transfer acknowledge */
    if (aud_flying && aud_fmt & SND_S16) { (void)inb(DSP_ACK16); out16_irq(); return; }
    if (rec_flying) {                  /* a capture transfer finished: bank it, chain the next */
        rec_flying = 0;
        for (u32 i = 0; i < AUD_CHUNK; i++) rec_ring[(rec_head + i) & (AUD_RING - 1)] = sb16_dma_buf[i];
        rec_head += AUD_CHUNK;
        if (rec_head - rec_tail > AUD_RING) rec_tail = rec_head - AUD_RING;
        rec_kick();
        return;
    }
    if (aud_flying) {                  /* an async queue transfer finished: chain the next */
        aud_flying = 0;
        aud_done += aud_chunk_n;
        aud_kick();
        return;
    }
    irq_done = 1;
}

/* Programs one single-cycle output transfer of n bytes (1..64KB) already sitting in the DMA
   buffer and starts it. Does not wait: play_chunk waits, the async queue's IRQ chains. */
static int dma_start_out(u32 n, u32 rate) {
    u32 phys = (u32)sb16_dma_buf - KERNEL_VIRTUAL_BASE;
    u32 cnt = n - 1;
    irq_done = 0;

    outb(0x0A, 0x05);                  /* mask channel 1 */
    outb(0x0C, 0x00);                  /* reset the byte flip-flop */
    outb(0x0B, 0x49);                  /* single mode, increment, memory to device, channel 1 */
    outb(0x02, (u8)phys);
    outb(0x02, (u8)(phys >> 8));
    outb(0x83, (u8)(phys >> 16));      /* channel 1 page register */
    outb(0x0C, 0x00);
    outb(0x03, (u8)cnt);
    outb(0x03, (u8)(cnt >> 8));
    outb(0x0A, 0x01);                  /* unmask channel 1 */

    if (!dsp_write(0x41) || !dsp_write((u8)(rate >> 8)) || !dsp_write((u8)rate)) return 0;
    if (!dsp_write(0xC0) || !dsp_write(0x00) ||           /* 8-bit single-cycle output, mono unsigned */
        !dsp_write((u8)cnt) || !dsp_write((u8)(cnt >> 8))) return 0;
    return 1;
}

/* 1.9.26: the async queue SYS_AUDIO_PLAY feeds (contract in sb16.h). State shared with the IRQ
   is only touched with interrupts off (irq_save), or from the IRQ itself. */

/* 28.0.0: 16-bit sound goes round and round two blocks (DSP command 0xB6 and DMA channel 5, both in auto-init mode): an IRQ
   as each ends, when the one that has played is filled again while the other sounds. So nothing is heard between blocks, and
   the block's length means the same everywhere: in single-cycle mode QEMU doubles a stereo one, and played every block twice.
   A block is AUD_OUT_CHUNK frames; what there is no sound for is silence, and two silent blocks in a row end it. */
static volatile u32 out16_n[2], out16_at;   /* the app's bytes in each block; the one that sounds */
static volatile int out16_last;             /* told to stop when this block is out */
static u32 out16_bytes(void) { return AUD_OUT_CHUNK * SND_FRAME(aud_fmt); }
static void out16_fill(u32 k) {
    u32 size = out16_bytes(), used = aud_head - aud_tail, n = used > size ? size : used; u8 *d = sb16_dma_buf + k * size;
    for (u32 i = 0; i < size; i++) d[i] = i < n ? aud_ring[(aud_tail + i) & (PLAY_RING - 1)] : 0;
    aud_tail += n; out16_n[k] = n;
}
static int out16_start(void) {
    out16_fill(0); out16_fill(1); out16_at = 0; out16_last = 0;
    u32 phys = (u32)sb16_dma_buf - KERNEL_VIRTUAL_BASE, w = phys >> 1, all = out16_bytes() - 1, one = out16_bytes() / 2 - 1;   /* both blocks, and one, in words */
    outb(0xD4, 0x05); outb(0xD8, 0); outb(0xD6, 0x59);   /* channel 5 masked, the flip-flop, auto-init, memory to device */
    outb(0xC4, (u8)w); outb(0xC4, (u8)(w >> 8)); outb(0x8B, (u8)(phys >> 16));
    outb(0xD8, 0); outb(0xC6, (u8)all); outb(0xC6, (u8)(all >> 8));
    outb(0xD4, 0x01);
    return dsp_write(0x41) && dsp_write((u8)(aud_rate >> 8)) && dsp_write((u8)aud_rate) &&
           dsp_write(0xB6) && dsp_write(aud_fmt & SND_STEREO ? 0x30 : 0x10) && dsp_write((u8)one) && dsp_write((u8)(one >> 8));
}
static void out16_irq(void) {
    u32 k = out16_at;
    aud_done += out16_n[k];
    if (out16_last) { outb(0xD4, 0x05); out16_last = 0; aud_flying = 0; aud_kick(); return; }
    out16_at = k ^ 1; aud_chunk_n = out16_n[k ^ 1]; aud_chunk_t0 = ticks();
    out16_fill(k);
    if (!out16_n[0] && !out16_n[1]) { out16_last = 1; (void)dsp_write(0xD9); }
}

/* Start the next transfer if none is in flight and there is a full chunk (or the tail of an
   ended clip). Caller has interrupts off. */
static void aud_kick(void) {
    if (aud_flying || aud_blocking || rec_on || rec_flying || !present) return;
    u32 used = aud_head - aud_tail;
    if (!used) { aud_end = 0; return; }
    if (aud_fmt & SND_S16) {
        if (used < 2 * out16_bytes() && !aud_end) return;   /* both blocks full, or all there is */
        aud_flying = 1;
        if (!out16_start()) { aud_flying = 0; aud_tail = aud_head; return; }
        aud_chunk_n = out16_n[0]; aud_chunk_t0 = ticks();
        return;
    }
    if (used < AUD_OUT_CHUNK && !aud_end) return;   /* wait for more, no underrun clicks */
    u32 n = used > AUD_OUT_CHUNK ? AUD_OUT_CHUNK : used;
    for (u32 i = 0; i < n; i++) sb16_dma_buf[i] = aud_ring[(aud_tail + i) & (PLAY_RING - 1)];
    aud_tail += n;
    if (!dma_start_out(n, aud_rate)) { aud_tail = aud_head; return; }   /* DSP wedged: drop the clip */
    aud_chunk_n = n; aud_chunk_t0 = ticks(); aud_flying = 1;
}

unsigned int sb16_queue(const unsigned char *pcm, unsigned int len, unsigned int rate, unsigned int flags) {
    if (!present) return 0;
    unsigned int f = irq_save();
    unsigned int fmt = flags & SND_S16 ? flags & (SND_S16 | SND_STEREO) : 0;   /* 8-bit stereo is not offered: the browser demo's card plays it as mono */
    if (aud_blocking || rec_on || rec_flying) { irq_restore(f); return 0; }
    if (!aud_flying && aud_head == aud_tail) {      /* idle: this call picks the rate */
        if (rate < 4000) rate = 4000;
        if (rate > 44100) rate = 44100;
        aud_rate = rate; aud_fmt = fmt; aud_done = 0; aud_end = 0;
    } else if (fmt != aud_fmt) { irq_restore(f); return 0; }   /* another format would come out as noise: it waits until this one is done */
    u32 space = PLAY_RING - (aud_head - aud_tail);
    if (len > space) { len = space; flags &= ~SND_END; }
    len -= len % SND_FRAME(aud_fmt);
    for (u32 i = 0; i < len; i++) aud_ring[(aud_head + i) & (PLAY_RING - 1)] = pcm[i];
    aud_head += len;
    if (flags & SND_END) aud_end = 1;
    aud_kick();
    irq_restore(f);
    return len;
}

void sb16_queue_status(struct snd_stat *st) {
    unsigned int f = irq_save();
    st->present = (u32)present;
    st->playing = (u32)(aud_flying || aud_head != aud_tail);
    st->queued = aud_head - aud_tail;
    st->space = PLAY_RING - st->queued;
    st->rate = aud_rate;
    u32 played = aud_done;
    if (aud_flying) {                               /* progress inside the current transfer */
        u32 in = (ticks() - aud_chunk_t0) * (aud_rate / 100u) * SND_FRAME(aud_fmt);
        played += in > aud_chunk_n ? aud_chunk_n : in;
    }
    st->played = played / SND_FRAME(aud_fmt);
    irq_restore(f);
}

void sb16_queue_stop(void) {
    unsigned int f = irq_save();
    aud_tail = aud_head; aud_end = 0;               /* the transfer in flight finishes, nothing follows */
    if (aud_flying && aud_fmt & SND_S16) {          /* nor the block behind it */
        u32 k = out16_at ^ 1, size = out16_bytes(); out16_n[k] = 0;
        for (u32 i = 0; i < size; i++) sb16_dma_buf[k * size + i] = 0;
    }
    irq_restore(f);
}

static int play_chunk(u32 n, u32 rate) {
    if (!dma_start_out(n, rate)) return 0;

    /* Wait for IRQ 5, bounded by the clip length plus one second of slack
       (ticks() runs at 100Hz). */
    u32 limit = (n * 100u) / rate + 100u, start = ticks();
    while (!irq_done && ticks() - start < limit) {
        if (progress_fn) progress_fn(ticks() - play_start);
        __asm__ volatile("pause");
    }
    if (!irq_done) { serial_puts("sb16: transfer timed out\n"); return 0; }
    return 1;
}

static int sb16_play_locked(const unsigned char *pcm, unsigned int len, unsigned int rate);
int sb16_play(const unsigned char *pcm, unsigned int len, unsigned int rate) {
    if (!present || !pcm || !len) return 0;
    { unsigned int f = irq_save(); int busy = aud_flying || aud_head != aud_tail || rec_on || rec_flying; if (!busy) aud_blocking = 1; irq_restore(f); if (busy) return 0; }
    int ok = sb16_play_locked(pcm, len, rate);
    aud_blocking = 0;
    return ok;
}
static int sb16_play_locked(const unsigned char *pcm, unsigned int len, unsigned int rate) {
    if (rate < 4000) rate = 4000;
    if (rate > 44100) rate = 44100;
    play_start = ticks();
    while (len) {
        u32 n = len > DMA_CHUNK ? DMA_CHUNK : len;
        if (pcm != sb16_dma_buf)
            for (u32 i = 0; i < n; i++) sb16_dma_buf[i] = pcm[i];
        if (!play_chunk(n, rate)) return 0;
        pcm += n; len -= n;
    }
    return 1;
}

/* One single-cycle ADC (record) transfer of n bytes into sb16_dma_buf,
   the mirror of play_chunk but with the DMA controller programmed for
   "write to memory" (mode 0x45: same single/increment/no-autoinit/
   channel-1 bits as play_chunk's 0x49, transfer-type bits flipped from
   10 (read, memory->device) to 01 (write, device->memory)), and the
   DSP's old-style ADC pair (0x40 time constant, then 0x24 length-1 lo/hi)
   instead of play_chunk's new-style 0x41 rate / 0xC0 mode / length pair.
   The old pair is DSP-2.xx compatible, so it is the one command every
   real SB16 and QEMU's `-device sb16` both honor identically. */
static int record_chunk(u32 n, u32 rate) {
    u32 phys = (u32)sb16_dma_buf - KERNEL_VIRTUAL_BASE;
    u32 cnt = n - 1;
    irq_done = 0;

    outb(0x0A, 0x05);                  /* mask channel 1 */
    outb(0x0C, 0x00);                  /* reset the byte flip-flop */
    outb(0x0B, 0x45);                  /* single mode, increment, write to memory, channel 1 */
    outb(0x02, (u8)phys);
    outb(0x02, (u8)(phys >> 8));
    outb(0x83, (u8)(phys >> 16));      /* channel 1 page register */
    outb(0x0C, 0x00);
    outb(0x03, (u8)cnt);
    outb(0x03, (u8)(cnt >> 8));
    outb(0x0A, 0x01);                  /* unmask channel 1 */

    /* time constant = 256 - 1000000/rate (8-bit DSP-2.xx formula). */
    u8 tc = (u8)(256u - 1000000u / rate);
    if (!dsp_write(0x40) || !dsp_write(tc)) return 0;
    if (!dsp_write(0x24) || !dsp_write((u8)cnt) || !dsp_write((u8)(cnt >> 8))) return 0;

    u32 limit = (n * 100u) / rate + 100u, start = ticks();
    while (!irq_done && ticks() - start < limit) __asm__ volatile("pause");
    if (!irq_done) { serial_puts("sb16: record timed out\n"); return 0; }
    return 1;
}

int sb16_record(unsigned char *out, unsigned int max_len, unsigned int rate) {
    if (!present || !out || !max_len) return 0;
    if (rate < 4000) rate = 4000;
    if (rate > 44100) rate = 44100;
    { unsigned int f = irq_save(); int busy = aud_flying || aud_head != aud_tail || rec_on || rec_flying; if (!busy) aud_blocking = 1; irq_restore(f); if (busy) return 0; }
    unsigned int captured = 0;
    serial_puts("sb16: record start\n");
    while (captured < max_len) {
        u32 n = (max_len - captured) > DMA_CHUNK ? DMA_CHUNK : (max_len - captured);
        if (!record_chunk(n, rate)) break;
        for (u32 i = 0; i < n; i++) out[captured + i] = sb16_dma_buf[i];
        captured += n;
    }
    aud_blocking = 0;
    serial_puts("sb16: record done n="); put_uint_serial(captured); serial_puts("\n");
    return (int)captured;
}

/* One capture transfer of AUD_CHUNK bytes into sb16_dma_buf, started and not waited on (the
   record_chunk setup minus the poll). The IRQ banks it. Caller has interrupts off. */
static void rec_kick(void) {
    if (!rec_on || rec_flying || aud_flying || aud_blocking || !present) return;
    u32 phys = (u32)sb16_dma_buf - KERNEL_VIRTUAL_BASE, cnt = AUD_CHUNK - 1;
    outb(0x0A, 0x05); outb(0x0C, 0x00); outb(0x0B, 0x45);
    outb(0x02, (u8)phys); outb(0x02, (u8)(phys >> 8)); outb(0x83, (u8)(phys >> 16));
    outb(0x0C, 0x00); outb(0x03, (u8)cnt); outb(0x03, (u8)(cnt >> 8));
    outb(0x0A, 0x01);
    u8 tc = (u8)(256u - 1000000u / rec_rate);
    if (!dsp_write(0x40) || !dsp_write(tc) ||
        !dsp_write(0x24) || !dsp_write((u8)cnt) || !dsp_write((u8)(cnt >> 8))) { rec_on = 0; return; }
    rec_flying = 1;
}

int sb16_rec_start(unsigned int rate) {
    if (!present) return 0;
    if (rate < 4000) rate = 4000;
    if (rate > 44100) rate = 44100;
    unsigned int f = irq_save();
    if (aud_blocking || aud_flying || aud_head != aud_tail || (rec_flying && !rec_on)) { irq_restore(f); return 0; }
    rec_head = rec_tail = 0;                        /* a fresh take (also restarts one left on) */
    rec_rate = rate; rec_on = 1;
    rec_kick();
    int ok = rec_on;
    irq_restore(f);
    return ok;
}

unsigned int sb16_rec_read(unsigned char *out, unsigned int max_len) {
    unsigned int f = irq_save();
    u32 n = rec_head - rec_tail;
    if (n > max_len) n = max_len;
    for (u32 i = 0; i < n; i++) out[i] = rec_ring[(rec_tail + i) & (AUD_RING - 1)];
    rec_tail += n;
    irq_restore(f);
    return n;
}

void sb16_rec_stop(void) {
    unsigned int f = irq_save();
    rec_on = 0;                                     /* the chunk in flight still lands in the ring */
    irq_restore(f);
}

int sb16_rec_active(void) { return rec_on || rec_flying; }

int sb16_beep(unsigned int freq, unsigned int ms) {
    if (!present || !freq || aud_flying) return 0;
    const u32 rate = 22050;
    u32 n = rate * ms / 1000;
    if (n > DMA_CHUNK) n = DMA_CHUNK;
    if (!n) return 0;
    /* Triangle wave from a 16.16 phase accumulator: no floating point, and
       its energy sits almost entirely on the fundamental. */
    if (freq > rate / 2) freq = rate / 2;
    u32 step = (freq << 16) / rate, phase = 0;
    for (u32 i = 0; i < n; i++) {
        u32 p = phase & 0xFFFF;                                        /* 0..65535 */
        int tri = p < 0x8000 ? (int)(p >> 7) : (int)((0xFFFF - p) >> 7); /* 0..255 */
        sb16_dma_buf[i] = (u8)(28 + tri * 200 / 255);                  /* 28..228, centred on 128 */
        phase += step;
    }
    serial_puts("sb16: beep\n");
    return sb16_play(sb16_dma_buf, n, rate);
}
