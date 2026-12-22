/* Sound out of the Pi 4's 3.5 mm jack: PWM1 on GPIO 40 (left) and 41 (right). `beep` (cmd.c) is fed by hand from the CPU
   (polled): samples go through a small ring in memory and from the ring into the PWM FIFO. An app's sound (M3e, JT_SYS_AUDIO,
   further down) goes through DMA instead, so the desktop never waits on it. The jack is NEVER touched at boot and GPIO 42
   (the green light) is never touched at all; only `beep`, the volume keys and an app that queues sound reach the hardware.
   Every wait is a counting loop that gives up and returns -1, never a wait on the kernel's tick count. On a build without
   PI_BUILD (QEMU virt) there is no PWM: the ring is filled and drained into nothing, so a check can read back what the
   generator produced. The jack itself is unverified until the real board. */
#include "audio.h"
#ifdef AUDIO_HOST_TEST
unsigned audio_rd(unsigned long addr);
void audio_wr(unsigned long addr, unsigned v);
#define RD(a) audio_rd(a)
#define WR(a, v) audio_wr((a), (v))
#else
#define RD(a) (*(volatile unsigned *)(a))
#define WR(a, v) (*(volatile unsigned *)(a) = (v))
#endif
void kputs(const char *s);   /* main.c: the UART and the log of the window in front */

#define GPIO_BASE 0xFE200000UL   /* GPFSEL4 +0x10 (pins 40 to 49), pull control for pins 32 to 47 at +0xE8 */
#define PWM1_BASE 0xFE20C800UL   /* CTL 0x00, STA 0x04, RNG1 0x10, FIF1 0x18, RNG2 0x20 */
#define CM_BASE   0xFE101000UL   /* PWMCTL +0xA0, PWMDIV +0xA4 */
#define CM_PW 0x5A000000u
#define SPIN 2000000u            /* polls of one hardware flag before giving up (about a tenth of a second or more) */
#define RING_FRAMES 2048u
#define TONE_RATE 44100
#define AMP 6000                 /* under a fifth of full scale: kind to headphones */

static short ring[RING_FRAMES * 2];
static unsigned ring_head, ring_tail, ring_count;   /* frames */
static unsigned sum_hash;                           /* FNV-1a over every sample pushed, low byte first */
static unsigned sum_frames, drained, range;
static unsigned sum_abs;                            /* sum of |sample| over every sample pushed (wraps at 2^32): halves when the volume halves */
static int volume = AUDIO_DEFAULT_VOLUME, last_volume = AUDIO_DEFAULT_VOLUME;   /* percent; last_volume is the level mute returns to */

int audio_volume(void) { return volume; }
void audio_set_volume(int percent) { volume = percent < 0 ? 0 : percent > 100 ? 100 : percent; if (volume) last_volume = volume; }
int audio_mute(void) { audio_set_volume(volume ? 0 : last_volume); return volume; }

static void put_str(const char *s) { kputs(s); }
static void put_dec(unsigned v) { char t[11]; unsigned n = 10; t[n] = 0; do t[--n] = (char)('0' + v % 10); while (v /= 10); kputs(t + n); }
static void put_hex(unsigned v) { char t[9]; for (int i = 0; i < 8; i++) t[i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15]; t[8] = 0; kputs(t); }
static void fail(const char *why) { put_str("audio: "); put_str(why); put_str("\n"); }

static void hash_short(short s) {
    sum_hash = (sum_hash ^ ((unsigned)s & 0xFF)) * 16777619u;
    sum_hash = (sum_hash ^ ((unsigned)s >> 8 & 0xFF)) * 16777619u;
}
static short scale(short s) { return (short)((int)s * volume / 100); }   /* toward zero, never past the input: the PWM range cannot be exceeded */
static unsigned long smooth1024(unsigned long k, unsigned long n) {   /* 8.9.0: frame k of n along a smoothstep (3t^2 - 2t^3), 0..1024 */
    unsigned long t = k * 1024 / n;
    return (3 * t * t * 1024 - 2 * t * t * t) / (1024UL * 1024UL);
}
static void ring_push(short l, short r) {
    l = scale(l); r = scale(r);
    sum_abs += (unsigned)(l < 0 ? -l : l) + (unsigned)(r < 0 ? -r : r);
    ring[ring_head * 2] = l; ring[ring_head * 2 + 1] = r;
    ring_head = (ring_head + 1) % RING_FRAMES; ring_count++;
    hash_short(l); hash_short(r); sum_frames++;
}

#ifdef PI_BUILD
static int wait_flag(unsigned long reg, unsigned mask, unsigned want) {   /* until (reg & mask) == want, at most SPIN polls */
    for (unsigned i = 0; i < SPIN; i++) if ((RD(reg) & mask) == want) return 1;
    return 0;
}
static void hw_close(void) {   /* PWM and its clock off, the pins pulled down: the jack goes quiet. Safe to call twice. */
    WR(PWM1_BASE + 0x00, 0);
    WR(GPIO_BASE + 0x10, RD(GPIO_BASE + 0x10) & ~0x3Fu);   /* GPIO 40 and 41 inputs; bits 6 to 8 (GPIO 42) are left as they are */
    /* 8.9.0, the crackle through a restart: the watchdog reset turns the pins back to inputs, but the pull register keeps
       what hw_open wrote. With no pull they floated through the seconds of the firmware's bootloader. Pulled down they
       stay quiet until the next sound. */
    WR(GPIO_BASE + 0xE8, (RD(GPIO_BASE + 0xE8) & ~0x000F0000u) | 0x000A0000u);
    WR(CM_BASE + 0xA0, CM_PW | (RD(CM_BASE + 0xA0) & 0x6F));
}
static int hw_open(void) {
    WR(CM_BASE + 0xA0, CM_PW | (RD(CM_BASE + 0xA0) & 0x6F));   /* stop the clock before changing its divider */
    if (!wait_flag(CM_BASE + 0xA0, 0x80, 0)) { fail("clock will not stop"); return -1; }
    WR(CM_BASE + 0xA4, CM_PW | (2u << 12));                    /* 54 MHz oscillator / 2 = 27 MHz */
    WR(CM_BASE + 0xA0, CM_PW | 1u);
    WR(CM_BASE + 0xA0, CM_PW | 1u | 0x10u);
    if (!wait_flag(CM_BASE + 0xA0, 0x80, 0x80)) { fail("clock will not start"); WR(CM_BASE + 0xA0, CM_PW); return -1; }
    WR(PWM1_BASE + 0x00, 0);
    WR(PWM1_BASE + 0x04, 0x1FC);                               /* clear the sticky error flags */
    WR(PWM1_BASE + 0x10, range); WR(PWM1_BASE + 0x20, range);
    WR(PWM1_BASE + 0x00, 0x40);                                /* CLRF1: empty the FIFO */
    WR(PWM1_BASE + 0x00, 0x2121);                              /* both channels on, both fed from the FIFO */
    WR(GPIO_BASE + 0xE8, RD(GPIO_BASE + 0xE8) & ~0x000F0000u);  /* no pull on pins 40 and 41 only (the old mask took 42 and 43 too) */
    WR(GPIO_BASE + 0x10, (RD(GPIO_BASE + 0x10) & ~0x3Fu) | 0x24u);   /* GPIO 40 and 41 to alt 0 = PWM1 channels 0 and 1 */
    return 0;
}
static int hw_put(short s) {   /* a sample into the FIFO, scaled from -32768..32767 into 0..range */
    if (!wait_flag(PWM1_BASE + 0x04, 1, 0)) { fail("PWM FIFO stays full"); return -1; }
    WR(PWM1_BASE + 0x18, (unsigned)(((int)s + 32768) * (int)range >> 16));
    return 0;
}
static int hw_finish(void) { if (wait_flag(PWM1_BASE + 0x04, 2, 2)) return 0; fail("PWM FIFO never emptied"); return -1; }
#else
static int hw_open(void) { return 0; }
static int hw_put(short s) { (void)s; return 0; }
static int hw_finish(void) { return 0; }
static void hw_close(void) {}
#endif

/* ---- M3e: an app's sound, JT_SYS_AUDIO. main.c answers the call and checks every pointer; this is the queue behind it.
   An app queues PCM into a 128 KB ring (audio_app_queue), as on i386, and the call never waits: unsigned 8-bit mono, or
   since 28.0.0 signed 16-bit, mono or stereo. The desktop's loop calls audio_pump on every pass: what the hardware has taken
   is counted and turned back into silence, and the ring's next frames go into the PWM ring, left and right scaled by the
   master volume, as the PWM's two 32-bit words (0..range). The PWM has only about 600 steps at 44.1 kHz, so 16-bit sound
   carries what each step rounds away into the next one (pwm_word): the error becomes a faint hiss above the music instead
   of grit under its quiet parts. The pump keeps about an eighth of a second ahead of the hardware, no more, so a
   stop is heard quickly. On the Pi a DMA channel (5, paced by DREQ 1, PWM1's on the BCM2711) copies the PWM ring into
   PWM1's FIFO round and round, so the sound never waits for the CPU. QEMU virt has no PWM, so there the generic counter
   takes the ring at the stream's rate and an app's clock runs as it would on the board. (QEMU's raspi4b ignores DREQ and
   would spin on the looping control block: play app sound on virt.) `played` is the app's own frames the hardware has
   taken since the queue was last idle, so a player's clock is the sound actually heard. When all of it has been taken the
   stream ends, the PWM stops and one line says what went out: `audio: app stream N frames at R Hz, ring sum 0x..., abs A,
   volume V, played P` (N frames fed; the FNV-1a sum and the sum of |sample| over them, both channels, as beep's line has).
   beep is refused while a stream runs. */
#define AQ_SIZE 131072u         /* the app's ring in bytes (a power of two): 0.74 s of 16-bit stereo at 44.1 kHz */
#define PCM_FRAMES 16384u       /* the PWM ring: frames of two words, 128 KB, 0.37 s at 44.1 kHz */
#define GUARD 64u               /* frames left between the hardware and new sound: what the DMA may have read ahead */
static unsigned char aq[AQ_SIZE];
static unsigned aq_head, aq_tail, aq_rate = 16000;   /* free-running byte counts; queued = head - tail */
static unsigned aq_fmt;                               /* 28.0.0: AUDIO_S16 and AUDIO_STEREO of the clip in the ring */
#define AQ_FRAME ((aq_fmt & AUDIO_S16 ? 2u : 1u) * (aq_fmt & AUDIO_STEREO ? 2u : 1u))
static void aq_peek(short s[2]) {                     /* the ring's next frame as left and right, at the master volume */
    for (unsigned c = 0; c < 2; c++) {
        unsigned at = aq_tail + (aq_fmt & AUDIO_STEREO ? c * 2 : 0);
        s[c] = scale(aq_fmt & AUDIO_S16 ? (short)(aq[at % AQ_SIZE] | aq[(at + 1) % AQ_SIZE] << 8) : (short)(((int)aq[at % AQ_SIZE] - 128) * 256));
    }
}
static int aq_end, app_live;                          /* the clip's last bytes are in; the stream runs (the PWM is on) */
static unsigned pcm[PCM_FRAMES * 2] __attribute__((aligned(64)));
static unsigned long pump_at, pcm_wr, run0;          /* free-running frames: taken at the last pump, the next to write, the current run's first */
static unsigned app_played, app_fed, app_hash, app_abs, silence;
static unsigned fnv_short(unsigned h, short s) { h = (h ^ ((unsigned)s & 0xFF)) * 16777619u; return (h ^ ((unsigned)s >> 8 & 0xFF)) * 16777619u; }
static void pcm_put2(unsigned long k, unsigned l, unsigned r) { unsigned i = (unsigned)(k % PCM_FRAMES) * 2; pcm[i] = l; pcm[i + 1] = r; }
static void pcm_put(unsigned long k, unsigned w) { pcm_put2(k, w, w); }
static unsigned pwm_err[2];
static unsigned pwm_word(short s, unsigned c) {   /* a sample as the PWM's word, 0..range */
    unsigned x = (unsigned)((int)s + 32768) * range;
    if (aq_fmt & AUDIO_S16) { x += pwm_err[c]; pwm_err[c] = x & 0xFFFF; }   /* at most 65535 * (range + 1): never past range */
    return x >> 16;
}
static void app_count(const short s[2]) {         /* a frame fed: the sums the stream's line ends with */
    for (unsigned c = 0; c < 2; c++) { app_abs += (unsigned)(s[c] < 0 ? -s[c] : s[c]); app_hash = fnv_short(app_hash, s[c]); }
    app_fed++;
}
static void pcm_clean(unsigned long from, unsigned long to) {   /* frames [from, to) of the ring out of the data cache, to RAM, where the DMA reads */
#if defined(PI_BUILD) && !defined(AUDIO_HOST_TEST)
    if (to - from > PCM_FRAMES) from = to - PCM_FRAMES;
    while (from < to) {
        unsigned long i = from % PCM_FRAMES, n = PCM_FRAMES - i;
        if (n > to - from) n = to - from;
        for (unsigned long a = (unsigned long)&pcm[i * 2] & ~63UL; a < (unsigned long)&pcm[(i + n) * 2]; a += 64) __asm__ volatile ("dc cvac, %0" :: "r"(a) : "memory");
        from += n;
    }
    __asm__ volatile ("dsb sy" ::: "memory");
#else
    (void)from; (void)to;
#endif
}
#ifdef PI_BUILD
#define DMA_CH 5                                                  /* a channel Linux leaves to the ARM */
#define DMA_REG(o) (0xFE007000UL + DMA_CH * 0x100UL + (o))         /* CS 0x00, CONBLK_AD 0x04, SOURCE_AD 0x0C */
#define DMA_ENABLE 0xFE007FF0UL
#define BUS(p) ((unsigned)(unsigned long)(p) | 0xC0000000u)       /* RAM as the legacy DMA engines see it (the low GiB) */
static struct dma_cb { unsigned ti, src, dst, len, stride, next, pad[2]; } dma_cb __attribute__((aligned(32)));
static unsigned long hw_done;   /* frames the DMA has taken, laps counted */
static unsigned dma_at;         /* the ring frame its source address was at, last look */
static int pcm_start(void) {
    if (hw_open()) { hw_close(); return -1; }
    dma_cb.ti = (1u << 26) | (1u << 16) | (1u << 8) | (1u << 6) | (1u << 3);   /* no wide bursts, PERMAP 1 (PWM1), SRC_INC, DEST_DREQ, WAIT_RESP */
    dma_cb.src = BUS(pcm); dma_cb.dst = 0x7E20C818u;   /* PWM1's FIF1 at its bus address */
    dma_cb.len = sizeof pcm; dma_cb.stride = 0; dma_cb.next = BUS(&dma_cb); dma_cb.pad[0] = dma_cb.pad[1] = 0;   /* round and round */
#ifndef AUDIO_HOST_TEST
    __asm__ volatile ("dc cvac, %0\n dsb sy" :: "r"(&dma_cb) : "memory");
#endif
    hw_done = 0; dma_at = 0;
    WR(DMA_ENABLE, RD(DMA_ENABLE) | 1u << DMA_CH);
    WR(DMA_REG(0x00), 1u << 31);                                  /* reset the channel */
    WR(PWM1_BASE + 0x08, (1u << 31) | (7u << 8) | 7u);            /* DMAC: DMA requests on, panic and DREQ at 7 words */
    WR(DMA_REG(0x04), BUS(&dma_cb));
    WR(DMA_REG(0x00), (1u << 28) | (8u << 20) | (8u << 16) | 1u); /* wait for outstanding writes, priorities 8, active */
    return 0;
}
static unsigned long pcm_done(void) {   /* the DMA's source address, as frames taken; a lap the pump never saw is lost */
    unsigned src = RD(DMA_REG(0x0C)), base = BUS(pcm);
    if (src >= base && src < base + (unsigned)sizeof pcm) {
        unsigned at = (src - base) / 8;
        hw_done += (at + PCM_FRAMES - dma_at) % PCM_FRAMES;
        dma_at = at;
    }
    return hw_done;
}
static void pcm_stop(void) {
    WR(DMA_REG(0x00), 1u << 31);   /* reset: the channel stops */
    WR(PWM1_BASE + 0x08, 0);
    hw_close();
}
#else
static unsigned long pcm_t0;
static unsigned long cnt(void) { unsigned long c; __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c)); return c; }
static unsigned long cnt_freq(void) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 62500000; }
static int pcm_start(void) { pcm_t0 = cnt(); return 0; }
static unsigned long pcm_done(void) { return (cnt() - pcm_t0) * aq_rate / cnt_freq(); }
static void pcm_stop(void) {}
#endif
static void app_finish(void) {
    pcm_stop();
    app_live = 0; aq_end = 0;
    put_str("audio: app stream "); put_dec(app_fed); put_str(" frames at "); put_dec(aq_rate); put_str(" Hz, ring sum 0x"); put_hex(app_hash);
    put_str(", abs "); put_dec(app_abs); put_str(", volume "); put_dec((unsigned)volume); put_str(", played "); put_dec(app_played); put_str("\n");
}
/* 8.9.0: the pop at a song's start and at pause (Joshua, on the board: "only on start and pause, not during"). The PWM's
   silence is its midpoint, half the supply, and the jack sits at the bottom while the PWM is off, so the first frame stepped
   it up and the stop dropped it down. Now a stream rises from the bottom to the midpoint over 20 ms before the app's first
   frame, and at its end falls back over 20 ms and rests at the bottom until the PWM stops. */
static int fading;              /* the stream's sound is out and the fall to the bottom is queued */
static unsigned long fade_end;  /* the frame after which the fall, and a little bottom, have played */
static unsigned long fade_stop; /* the frame after the last one the fall wrote: the bottom it queued ends here */
static unsigned fade_n(void) { unsigned n = aq_rate / 50; return n < GUARD ? GUARD : n; }
static unsigned fade_at(unsigned k, unsigned n, int up) {   /* frame k of n between bottom and midpoint */
    return (unsigned)(silence * smooth1024(up ? k : n - k, n) / 1024);
}
static void app_begin(void) {
    range = 27000000u / aq_rate;
    silence = (unsigned)(32768 * (int)range >> 16);   /* sample 0: the PWM's midpoint */
    for (unsigned i = 0; i < PCM_FRAMES * 2; i++) pcm[i] = silence;
    unsigned n = fade_n();
    for (unsigned k = 0; k < n; k++) pcm_put(k, fade_at(k, n, 1));   /* the rise, first thing the DMA plays */
    pcm_clean(0, PCM_FRAMES);
    app_hash = 2166136261u; app_abs = app_fed = 0;
    fading = 0; pwm_err[0] = pwm_err[1] = 0;
    pump_at = 0; pcm_wr = run0 = n + GUARD;   /* the rise, then GUARD frames of silence, then the sound */
    if (pcm_start()) { fail("app sound did not start"); aq_tail = aq_head; aq_end = 0; return; }
    app_live = 1;
}
/* 13.0: with Bluetooth headphones ready (btc.c), an app's sound goes to them instead of the jack, while no jack stream
   is already running. The generic counter paces it: 44.1 kHz stereo frames, a tenth of a second ahead of the clock, made
   from the app's ring by stepping through it at its own rate (each output frame takes the frame under it, so 8000 Hz
   repeats each one about five times), with the master volume, 128 frames at a time into btc_audio, which makes them SBC,
   only while btc has room: a radio that falls behind slows the clock instead of losing sound.
   `played` counts the app's frames taken; the stream's line ends ", bluetooth". */
#ifndef AUDIO_HOST_TEST
int btc_audio_live(void); int btc_audio_room(void); void btc_audio(const short *pcm);
static unsigned long bt_now(void) { unsigned long c; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(c)); return c; }
static unsigned long bt_hz(void) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 54000000; }
#else
static int btc_audio_live(void) { return 0; }
static int btc_audio_room(void) { return 0; }
static void btc_audio(const short *pcm) { (void)pcm; }
static unsigned long bt_now(void) { return 0; }
static unsigned long bt_hz(void) { return 1; }
#endif
static int bt_run; static unsigned long bt_t0, bt_out; static unsigned bt_frac;
static void bt_pump(void) {
    if (aq_head == aq_tail) {
        if (bt_run && (aq_end || (bt_now() - bt_t0) * 44100 / bt_hz() >= bt_out)) {   /* all of it out, and heard */
            bt_run = 0; aq_end = 0;
            put_str("audio: app stream "); put_dec(app_fed); put_str(" frames at "); put_dec(aq_rate); put_str(" Hz, ring sum 0x"); put_hex(app_hash);
            put_str(", abs "); put_dec(app_abs); put_str(", volume "); put_dec((unsigned)volume); put_str(", played "); put_dec(app_played); put_str(", bluetooth\n");
        }
        return;
    }
    if (!bt_run) { bt_run = 1; bt_t0 = bt_now(); bt_out = 0; bt_frac = 0; app_hash = 2166136261u; app_abs = app_fed = 0; }
    unsigned long due = (bt_now() - bt_t0) * 44100 / bt_hz() + 4410;
    while (bt_out + 128 <= due && aq_head != aq_tail && btc_audio_room()) {
        short blk[256];
        for (unsigned i = 0; i < 128; i++) {
            short *s = blk + 2 * i;
            if (aq_head != aq_tail) aq_peek(s); else s[0] = s[1] = 0;
            for (bt_frac += aq_rate; bt_frac >= 44100 && aq_head != aq_tail; bt_frac -= 44100) { aq_tail += AQ_FRAME; app_played++; app_count(s); }
        }
        btc_audio(blk); bt_out += 128;
    }
    if (due > bt_out + 22050) bt_t0 += (due - bt_out - 4410) * bt_hz() / 44100;   /* the radio fell half a second behind: the clock waits for it, no sound is dropped */
}
void audio_pump(void) {
    if (!app_live && (bt_run || btc_audio_live())) { bt_pump(); return; }
    if (!app_live) {
        unsigned queued = aq_head - aq_tail;
        if (queued < 1024 * AQ_FRAME && !(aq_end && queued)) return;   /* as on i386: start at 1024 frames, or at once with the clip's last bytes */
        app_begin();
        if (!app_live) return;
    }
    unsigned long done = pcm_done(), from = done - pump_at > PCM_FRAMES ? done - PCM_FRAMES : pump_at;
    unsigned long lo = pump_at > run0 ? pump_at : run0, hi = done < pcm_wr ? done : pcm_wr;
    if (hi > lo) app_played += (unsigned)(hi - lo);       /* the app's own frames the hardware took since the last pump */
    for (unsigned long k = from; k < done; k++) pcm_put(k, silence);   /* behind it, silence again, for its next lap */
    pcm_clean(from, done);
    pump_at = done;
    if (aq_head == aq_tail) {   /* all of it sent: once the hardware has taken it, the fall to the bottom, then the stream ends */
        if (done < pcm_wr) return;
        if (!fading) {
            unsigned long at = done + GUARD; unsigned n = fade_n(), rest = aq_rate / 4;
            for (unsigned k = 0; k < n; k++) pcm_put(at + k, fade_at(k, n, 0));
            for (unsigned k = 0; k < rest; k++) pcm_put(at + n + k, 0);   /* the bottom, until the PWM stops */
            fade_stop = at + n + rest; fade_end = at + n + GUARD; fading = 1;
            pcm_clean(at, fade_stop);
            return;
        }
        if (done >= fade_end) app_finish();
        return;
    }
    if (fading) {   /* more sound came while it fell: it carries on (a short dip, not a pop to the bottom and back) */
        unsigned long from = done + GUARD;   /* the queued fall and bottom ahead go back to silence, or a later run dry would play them */
        if (from < fade_stop) { for (unsigned long k = from; k < fade_stop; k++) pcm_put(k, silence); pcm_clean(from, fade_stop); }
        fading = 0;
    }
    if (pcm_wr < done) pcm_wr = run0 = done + GUARD;      /* it ran dry: carry on just ahead of it */
    unsigned long wr0 = pcm_wr, ahead = done + aq_rate / 8;
    while (pcm_wr < ahead && aq_head != aq_tail) {
        short s[2]; aq_peek(s); aq_tail += AQ_FRAME;
        pcm_put2(pcm_wr++, pwm_word(s[0], 0), pwm_word(s[1], 1));
        app_count(s);
    }
    pcm_clean(wr0, pcm_wr);
}
int audio_app_queue(const unsigned char *p, unsigned len, unsigned rate, unsigned flags) {   /* bytes taken, 0 when the ring is full */
    unsigned fmt = flags & AUDIO_S16 ? flags & (AUDIO_S16 | AUDIO_STEREO) : 0; int end = flags & AUDIO_END;
    if (!app_live && !bt_run && aq_head == aq_tail) {   /* idle: this call picks the rate and the format, and played starts again from 0 */
        aq_rate = rate < 4000 ? 4000 : rate > 44100 ? 44100 : rate; aq_fmt = fmt;
        app_played = 0; aq_end = 0;
    } else if (fmt != aq_fmt) { audio_pump(); return 0; }   /* another format would come out as noise: it waits until the stream is done */
    unsigned space = AQ_SIZE - (aq_head - aq_tail);
    if (len > space) { len = space; end = 0; }   /* cut short: the END goes with the rest */
    len -= len % AQ_FRAME;
    for (unsigned i = 0; i < len; i++) aq[(aq_head + i) % AQ_SIZE] = p[i];
    aq_head += len;
    if (end) aq_end = 1;
    audio_pump();
    return (int)len;
}
void audio_app_status(unsigned st[7]) {   /* struct jt_audio_status: version, size, playing, queued, space, rate, played */
    audio_pump();
    unsigned q = aq_head - aq_tail;
    st[0] = 1; st[1] = 28; st[2] = app_live || bt_run || q; st[3] = q; st[4] = AQ_SIZE - q; st[5] = aq_rate; st[6] = app_played;
}
void audio_app_stop(void) { aq_tail = aq_head; aq_end = 0; }   /* what is queued goes; what is in the PWM ring plays out */
int audio_busy(void) { return app_live || bt_run || aq_head != aq_tail; }
static int voice_turn;
int audio_voice_turn(void) { if (voice_turn == 2 && !audio_busy()) voice_turn = 0; return voice_turn; }
int audio_voice_queue(const unsigned char *p, unsigned len, unsigned rate) {
    if (audio_voice_turn() != 2) {
        audio_pump();
        if (audio_busy()) { voice_turn = 1; return 0; }
        voice_turn = 2;
    }
    return audio_app_queue(p, len, rate, AUDIO_END | AUDIO_S16);   /* 30.24.0: her clip is 16-bit, mono */
}

void audio_voice_stop(void) { if (voice_turn == 2) audio_app_stop(); voice_turn = 0; }   /* 30.19.0: she is talked over */

static int drain(void) {   /* the ring into the sink, a frame at a time */
    while (ring_count) {
        if (hw_put(ring[ring_tail * 2]) || hw_put(ring[ring_tail * 2 + 1])) return -1;
        ring_tail = (ring_tail + 1) % RING_FRAMES; ring_count--; drained++;
    }
    return 0;
}

/* Push `frames` frames through the ring from `src` (stereo) or, when src is 0, a triangle wave of `freq` Hz. With
   `ramp_out` (8.9.0, the chime) it ends on a fade from the midpoint down to the pin's off level (below). */
static int stream(const short *src, int frames, int rate, int freq, int ramp_out) {
    unsigned phase = 0, step = freq ? (unsigned)(((unsigned long)freq << 32) / (unsigned)rate) : 0;
    int bad = 0;
    if (audio_busy()) { fail("busy, an app is playing"); return -1; }   /* M3e: the PWM is the app's until its stream ends */
    ring_head = ring_tail = ring_count = 0; sum_hash = 2166136261u; sum_abs = 0; sum_frames = drained = 0;
    range = 27000000u / (unsigned)rate;
    if (hw_open()) { hw_close(); return -1; }
    for (int i = 0; i < frames && !bad; ) {
        while (i < frames && ring_count < RING_FRAMES) {
            short l, r;
            if (src) { l = src[i * 2]; r = src[i * 2 + 1]; }
            else {
                int p = (int)(phase >> 18) - 8192;           /* -8192..8191 */
                int t = p < 0 ? -p : p;                      /* 0..8192, a triangle */
                l = r = (short)((t - 4096) * AMP / 4096);
                phase += step;
            }
            ring_push(l, r); i++;
        }
        bad = drain();
    }
    /* 8.9.0: the crack after the chime (Joshua, on the board: "the crackle happens after the nice chime") was hw_close
       dropping the pin from the PWM's midpoint, half the supply, to off in one step. A clip that asks for it ends on a
       quarter second's smooth slide (3t^2 - 2t^3) from the midpoint to the bottom, raw, past the volume, so the pin is
       already at the level hw_close leaves it at. */
    if (!bad && ramp_out) {
        int n = rate / 4;
        for (int k = 0; k < n && !bad; ) {
            while (k < n && ring_count < RING_FRAMES) {
                short v = (short)(-32768L * (long)smooth1024((unsigned long)k + 1, (unsigned long)n) / 1024);
                ring[ring_head * 2] = ring[ring_head * 2 + 1] = v;
                ring_head = (ring_head + 1) % RING_FRAMES; ring_count++; k++;
            }
            bad = drain();
        }
    }
    if (!bad && hw_finish()) bad = -1;
    hw_close();
    put_str("audio: "); put_dec(sum_frames); put_str(" frames, ring sum 0x"); put_hex(sum_hash);
    put_str(", abs "); put_dec(sum_abs); put_str(", volume "); put_dec((unsigned)volume); put_str("\n");
    if (bad) return -1;
#ifndef PI_BUILD
    fail("no PWM on this machine, samples went nowhere");
    return -1;
#else
    put_str("audio: played "); put_dec(drained); put_str(" frames\n");
    return 0;
#endif
}

int audio_play(const short *samples, int frames, int rate) {
    if (!samples || frames < 1 || rate < 8000 || rate > 48000) { fail("bad samples or rate"); return -1; }
    return stream(samples, frames, rate, 0, 0);
}
/* 7.7.0: the restart and shut down chime, two soft bell notes (E5, then A5 over it), instead of the jack's crackle when
   the reset cut the PWM mid-sample. Each note rises over 6 ms and fades to silence; the clip starts and ends on the
   PWM's midpoint, so nothing steps. Sine by Bhaskara's formula, integer only. */
#define CHIME_RATE 22050
#define CHIME_FRAMES (CHIME_RATE * 45 / 100)
static short chime_buf[CHIME_FRAMES * 2];
static int chime_sin(unsigned phase) {   /* phase 0..65535 is one turn; -4096..4096 */
    unsigned x = phase & 32767; unsigned long a = (unsigned long)x * (32768 - x);
    int v = (int)(16UL * a * 4096 / (5UL * 32768 * 32768 - 4 * a));
    return phase & 32768 ? -v : v;
}
static int chime_note(int i, int start, int len, unsigned freq) {   /* frame i of a note that starts at frame start */
    int t = i - start, rise = CHIME_RATE * 6 / 1000;
    if (t < 0 || t >= len) return 0;
    int env = t < rise ? t * 1024 / rise : (len - t) * 1024 / (len - rise);   /* up over 6 ms, then down to nothing */
    return chime_sin((unsigned)((unsigned long)t * freq * 65536 / CHIME_RATE)) * env / 1024;
}
int audio_chime(void) {
    if (!volume) { put_str("audio: chime skipped, muted\n"); return 0; }   /* 8.9.0: muted means no chime, and the jack is never touched before a restart */
    for (int i = 0; i < CHIME_FRAMES; i++) {
        int v = chime_note(i, 0, CHIME_FRAMES, 659) + chime_note(i, CHIME_RATE * 12 / 100, CHIME_FRAMES - CHIME_RATE * 12 / 100, 880);
        short s = (short)(v * AMP / 8192);   /* both notes at once stay under AMP */
        chime_buf[i * 2] = chime_buf[i * 2 + 1] = s;
    }
    put_str("audio: chime\n");
    return stream(chime_buf, CHIME_FRAMES, CHIME_RATE, 0, 1);
}
int audio_tone(int freq_hz, int ms) {
    if (freq_hz < 20 || freq_hz > 20000 || ms < 1 || ms > 5000) { fail("tone needs 20..20000 Hz and 1..5000 ms"); return -1; }
    put_str("audio: tone "); put_dec((unsigned)freq_hz); put_str(" Hz "); put_dec((unsigned)ms); put_str(" ms\n");
    return stream(0, (int)((long)TONE_RATE * ms / 1000), TONE_RATE, freq_hz, 0);
}
