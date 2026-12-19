/* Intel HD Audio. See hda.h for the contract, and the High Definition Audio Specification 1.0a for the names.
   The controller is a set of registers in memory (BAR0) and two rings: CORB carries commands ("verbs") to the codec, the chip
   with the jacks on it, and RIRB carries its answers. A codec is a graph of widgets: converters (DAC, ADC), mixers, selectors
   and pins (the jacks). find_path walks the connection lists from a pin to a DAC, or from an ADC to the microphone's pin,
   and every widget on the way is powered, pointed at the next one and unmuted at 0 dB. Each stream is a ring of four 4 KB pieces in
   memory that the card reads or writes round and round; LPIB says how far it has got.
   The rings live in the 64 KB the linker script keeps for the Sound Blaster: one card or the other, never both. */
#include "hda.h"
#include "pci.h"
#include "serial.h"
#include "irq.h"
#include "irqlock.h"
#include "kheap.h"
#include "../kernel/paging.h"

typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8;
extern u8 sb16_dma_buf[];
#define PHYS(p) ((u32)(p) - 0xC0000000u)
#define CORB  ((volatile u32 *)(sb16_dma_buf))             /* 256 verbs */
#define RIRB  ((volatile u32 *)(sb16_dma_buf + 0x800))     /* 256 answers of 2 words */
#define BDL_O ((volatile u32 *)(sb16_dma_buf + 0x1000))
#define BDL_I ((volatile u32 *)(sb16_dma_buf + 0x1080))
#define OUT   ((volatile short *)(sb16_dma_buf + 0x4000))
#define IN    ((volatile short *)(sb16_dma_buf + 0x8000))
#define DMA_BYTES 16384u                /* 85 ms of 48 kHz stereo */
#define LEAD      12288u                /* kept ahead of the card: 64 ms, six ticks */
#define RING      131072u               /* an app's bytes waiting, a power of two */
#define REC_RING  32768u

static volatile u8 *mm;
#define R8(o)  (*(volatile u8 *)(mm + (o)))
#define R16(o) (*(volatile u16 *)(mm + (o)))
#define R32(o) (*(volatile u32 *)(mm + (o)))
static u32 so, si;                      /* the output and input stream's registers */
static u8 cad;                          /* the codec's address */
static u8 afg;
static u16 rirb_rp;
static int present, mic;

static void us(u32 n) { while (n--) { u8 v; __asm__ volatile ("inb $0x80,%0" : "=a"(v)); } }   /* about a microsecond each */
static int wait8(u32 reg, u8 mask, u8 want) { for (u32 i = 0; i < 5000; i++) { if ((R8(reg) & mask) == want) return 1; us(10); } return 0; }

/* ---- verbs ---- */
static u32 cmd(u32 nid, u32 verb20) {   /* verb20: a 12-bit verb and 8 bits, or a 4-bit verb and 16 */
    u16 wp = (u16)((R16(0x48) + 1) & 255);
    CORB[wp] = (u32)cad << 28 | nid << 20 | verb20;
    __sync_synchronize();
    R16(0x48) = wp;
    for (u32 i = 0; i < 2000; i++) {
        if ((R16(0x58) & 255) != rirb_rp) {
            rirb_rp = (rirb_rp + 1) & 255;
            u32 v = RIRB[rirb_rp * 2], ex = RIRB[rirb_rp * 2 + 1];
            R8(0x5D) = 5;                /* answered: the controller may send the next */
            if (ex & 16) { i--; continue; }   /* a jack telling us something, not the answer */
            return v;
        }
        us(5);
    }
    return 0;
}
static u32 param(u32 nid, u32 p) { return cmd(nid, 0xF0000 | p); }
static u32 verb(u32 nid, u32 v, u32 arg) { return cmd(nid, v << 8 | arg); }
#define TYPE(c) ((c) >> 20 & 15)        /* a widget's caps: what it is */
enum { W_DAC, W_ADC, W_MIX, W_SEL, W_PIN };

static u32 conns(u32 nid, u8 *list, u32 max) {   /* what feeds this widget */
    u32 c = param(nid, 9);
    if (!(c & 1u << 8)) return 0;
    u32 len = param(nid, 0x0E), wide = len & 0x80, n = 0, per = wide ? 2 : 4, bits = wide ? 16 : 8; len &= 0x7F;
    for (u32 i = 0; i < len; i += per) {
        u32 e = verb(nid, 0xF02, i);
        for (u32 k = 0; k < per && i + k < len; k++, e >>= bits) {
            u32 v = e & (wide ? 0x7FFF : 0x7F), range = e & (wide ? 0x8000 : 0x80);
            if (range && n) for (u32 from = list[n - 1] + 1u; from < v && n < max; from++) list[n++] = (u8)from;
            if (n < max && v < 256) list[n++] = (u8)v;
        }
    }
    return n;
}
static void amp(u32 nid, int input, u32 index) {   /* unmuted, at 0 dB */
    u32 c = param(nid, 9);
    if (!(c & (input ? 2u : 4u))) return;
    u32 a = param(c & 8 ? nid : afg, input ? 0x0D : 0x12);
    cmd(nid, 3u << 16 | (input ? 0x4000u : 0x8000u) | 0x3000u | index << 8 | (a & 0x7F));
}
static u32 pin_kind(u32 nid) {   /* 0 line out, 1 speaker, 2 headphones, 8 line in, 10 microphone; 255: nothing is wired to it */
    u32 d = verb(nid, 0xF1C, 0);
    return d >> 30 == 1 ? 255 : d >> 20 & 15;
}
static int is_mic(u32 nid, u32 want) { return TYPE(param(nid, 9)) == W_PIN && param(nid, 0x0C) & 32 && pin_kind(nid) == want; }

/* From nid towards a DAC (want < 0) or towards a pin of kind want: 1 and every widget on the way set up, 0 no way. */
static int find_path(u32 nid, int want, u32 depth, u32 *end) {
    u32 t = TYPE(param(nid, 9));
    if (want < 0 ? t == W_DAC : depth && is_mic(nid, (u32)want)) { verb(nid, 0x705, 0); *end = nid; amp(nid, want >= 0, 0); return 1; }
    if (depth > 5 || (depth && (t == W_PIN || t == W_DAC || t == W_ADC))) return 0;
    u8 list[32]; u32 n = conns(nid, list, 32);
    for (u32 i = 0; i < n; i++) {
        if (!find_path(list[i], want, depth + 1, end)) continue;
        verb(nid, 0x705, 0);                              /* awake */
        if (t != W_MIX && n > 1) verb(nid, 0x701, i);     /* listen to that one */
        amp(nid, 1, t == W_MIX || t == W_ADC || t == W_SEL ? i : 0);
        if (t != W_ADC) amp(nid, 0, 0);
        return 1;
    }
    return 0;
}
static int codec_setup(void) {
    u32 sub = param(0, 4); afg = 0;
    for (u32 i = 0; i < (sub & 255); i++) if ((param((sub >> 16 & 255) + i, 5) & 255) == 1) { afg = (u8)((sub >> 16) + i); break; }
    if (!afg) return 0;
    verb(afg, 0x705, 0); us(10000);
    u32 nodes = param(afg, 4), first = nodes >> 16 & 255, count = nodes & 255, end; int out = 0;
    for (u32 n = first; n < first + count; n++) {         /* every speaker, line out and headphone jack gets the same sound */
        if (TYPE(param(n, 9)) != W_PIN || !(param(n, 0x0C) & 16) || pin_kind(n) > 2 || !find_path(n, -1, 0, &end)) continue;
        verb(n, 0x707, pin_kind(n) == 2 ? 0xC0 : 0x40);
        if (param(n, 0x0C) & 1u << 16) verb(n, 0x70C, 2);   /* the outside amplifier, on */
        cmd(end, 2u << 16 | 0x11);                        /* 48 kHz, 16-bit, stereo */
        verb(end, 0x706, 0x10);                           /* stream 1, from channel 0 */
        out = 1;
    }
    static const u8 kinds[2] = { 10, 8 };                 /* a microphone, else line in */
    for (u32 k = 0; k < 2 && !mic; k++) for (u32 n = first; n < first + count && !mic; n++) {
        if (TYPE(param(n, 9)) != W_ADC || !find_path(n, kinds[k], 0, &end)) continue;
        verb(end, 0x707, kinds[k] == 10 ? 0x24 : 0x20);   /* in, with the microphone's supply */
        cmd(n, 2u << 16 | 0x11); verb(n, 0x706, 0x20);    /* stream 2 */
        mic = 1;
    }
    return out;
}

/* ---- the two streams ---- */
static int stream_setup(u32 s, u32 tag, volatile u32 *bdl, volatile short *buf) {
    R8(s) = 0; if (!wait8(s, 2, 0)) return 0;
    R8(s) = 1; if (!wait8(s, 1, 1)) return 0;
    R8(s) = 0; if (!wait8(s, 1, 0)) return 0;
    for (u32 i = 0; i < 4; i++) { bdl[i * 4] = PHYS(buf) + i * 4096; bdl[i * 4 + 1] = 0; bdl[i * 4 + 2] = 4096; bdl[i * 4 + 3] = 0; }
    R8(s + 2) = (u8)(tag << 4); R32(s + 8) = DMA_BYTES; R16(s + 0xC) = 3; R16(s + 0x12) = 0x11;
    R32(s + 0x18) = PHYS(bdl); R32(s + 0x1C) = 0;
    return 1;
}
int hda_present(void) { return present; }
int hda_has_mic(void) { return mic; }

static u8 *ring, *rec;                  /* from the heap once a card answers */
static volatile u32 head, tail, rate = 48000, fmt, ended, running;
static u32 hw, wr, lpib, sound_end;     /* out, in bytes since the stream started: played by the card, written, the register last time, after the last real sound */
static volatile u32 fed;                /* frames taken out of the ring since it was last idle */
static int cur[2], nxt[2], loaded; static u32 frac;
static volatile u32 rhead, rtail, rrate, rs16, rec_on; static u32 rlpib, rfrac, rcount; static int rsum;

static int wake(struct pci_device *d) {   /* one controller: 1 and a codec of its that has a way out, set up */
    if (d->bar0_is_io || !d->bar0) return 0;
    if (!paging_map_region(d->bar0, 0x4000)) { serial_puts("hda: no room to map it\n"); return 0; }
    pci_enable_device(d); mm = (volatile u8 *)d->bar0;
    R32(8) = 0; for (u32 i = 0; i < 1000 && R32(8) & 1; i++) us(10);
    us(200); R32(8) = 1; for (u32 i = 0; i < 1000 && !(R32(8) & 1); i++) us(10);
    if (!(R32(8) & 1)) { serial_puts("hda: the controller did not wake\n"); return 0; }
    us(2000);                           /* codecs announce themselves within 521 us */
    u32 who = R16(0x0E) & 0x7FFF, gcap = R16(0);
    if (!who) { serial_puts("hda: no codec\n"); return 0; }
    si = 0x80; so = 0x80 + (gcap >> 8 & 15) * 0x20;
    R32(0x20) = 0;                      /* no interrupts */
    R8(0x4C) = 0; R8(0x5C) = 0; wait8(0x4C, 2, 0); wait8(0x5C, 2, 0);
    R8(0x4E) = 2; R8(0x5E) = 2;         /* 256 entries each */
    R32(0x40) = PHYS(CORB); R32(0x44) = 0; R32(0x50) = PHYS(RIRB); R32(0x54) = 0;
    R16(0x4A) = 0x8000; us(100); R16(0x4A) = 0; R16(0x48) = 0; R16(0x58) = 0x8000; R16(0x5A) = 1; rirb_rp = 0;
    R8(0x4C) = 2; R8(0x5C) = 3;
    for (cad = 0; cad < 15; cad++) {    /* the first codec may be the HDMI one, with no jack we drive */
        mic = 0;
        if (!(who & 1u << cad)) continue;
        if (!codec_setup()) { serial_puts("hda: no way out of the codec\n"); continue; }
        if (stream_setup(so, 1, BDL_O, OUT) && (!mic || stream_setup(si, 2, BDL_I, IN))) return 1;
        serial_puts("hda: a stream did not reset\n");
    }
    R8(0x4C) = 0; R8(0x5C) = 0; R32(8) = 0; mic = 0;   /* asleep again: the next card has this memory now */
    return 0;
}
int hda_init(void) {
    struct pci_device d; u32 n = 0;
    if (present) return 1;
    do if (!pci_find_nth(4, 3, n, &d)) return 0; while (!wake(&d) && ++n < 8);   /* Intel's graphics often carry a second one, for HDMI, and it comes first */
    if (n == 8) return 0;
    ring = kmalloc(RING); rec = kmalloc(REC_RING);
    if (!ring || !rec) { serial_puts("hda: no memory for the rings\n"); return 0; }
    present = 1;
    serial_puts(mic ? "hda: found, sound out and a microphone\n" : "hda: found, sound out\n");
    return 1;
}

static int take(int s[2]) {             /* the next frame of the app's sound, as 16-bit stereo */
    u32 n = SND_FRAME(fmt);
    if (head - tail < n) return 0;
    for (u32 c = 0; c < 2; c++) {
        u32 at = tail + (fmt & SND_STEREO && c ? n / 2 : 0);
        s[c] = fmt & SND_S16 ? (short)(ring[at % RING] | ring[(at + 1) % RING] << 8) : ((int)ring[at % RING] - 128) * 256;
    }
    tail += n; fed++;
    return 1;
}
static void pump(void) {                /* interrupts off */
    if (running) { u32 at = R32(so + 4) % DMA_BYTES; hw += (at - lpib) % DMA_BYTES; lpib = at; }
    else {
        u32 q = head - tail;
        if (!q || (q < 1024 && !ended)) return;   /* as the Sound Blaster: start at 1 KB, or at once with a clip's last bytes */
        hw = wr = lpib = R32(so + 4) % DMA_BYTES; sound_end = 0; loaded = 0; frac = 0;
    }
    if ((int)(wr - hw) < 0) wr = (hw + 256) & ~3u;   /* the timer came late and the card ran past: carry on ahead of it */
    for (; wr - hw < LEAD; wr += 4) {
        int l = 0, r = 0;
        if (!loaded && take(cur)) { if (!take(nxt)) { nxt[0] = cur[0]; nxt[1] = cur[1]; } loaded = 1; }
        if (loaded) {
            l = cur[0] + (nxt[0] - cur[0]) * (int)(frac >> 4) / 3000; r = cur[1] + (nxt[1] - cur[1]) * (int)(frac >> 4) / 3000;
            for (frac += rate; frac >= 48000; frac -= 48000) { cur[0] = nxt[0]; cur[1] = nxt[1]; if (!take(nxt)) { loaded = 0; break; } }
            if (!loaded) frac = 0;
            sound_end = wr + 4;
        }
        OUT[wr % DMA_BYTES / 2] = (short)l; OUT[wr % DMA_BYTES / 2 + 1] = (short)r;
    }
    __sync_synchronize();
    if (!running) { R8(so) = 2; running = 1; return; }
    if (head == tail && !loaded && hw - sound_end < 0x80000000u && hw - sound_end >= DMA_BYTES) { R8(so) = 0; running = 0; ended = 0; serial_puts("hda: rest\n"); }   /* a lap of silence */
}
static void pump_in(void) {
    u32 at = R32(si + 4) % DMA_BYTES & ~3u;
    for (; rlpib != at; rlpib = (rlpib + 4) % DMA_BYTES) {
        rsum += (IN[rlpib / 2] + IN[rlpib / 2 + 1]) / 2; rcount++;
        for (rfrac += rrate; rfrac >= 48000; rfrac -= 48000) {
            int v = rcount ? rsum / (int)rcount : 0; rsum = 0; rcount = 0;
            if (rs16) { rec[rhead++ % REC_RING] = (u8)v; rec[rhead++ % REC_RING] = (u8)(v >> 8); }
            else rec[rhead++ % REC_RING] = (u8)((v >> 8) + 128);
        }
    }
    if (rhead - rtail > REC_RING) rtail = rhead - REC_RING;   /* nobody read it: the oldest goes */
}
void hda_tick(void) { if (!present) return; if (running || head != tail) pump(); if (rec_on) pump_in(); }

static u32 unheard(void) { return running && (int)(sound_end - hw) > 0 ? (sound_end - hw) / 4 : 0; }   /* 48 kHz frames written and not yet played */
unsigned int hda_queue(const unsigned char *pcm, unsigned int len, unsigned int r, unsigned int flags) {
    if (!present) return 0;
    unsigned int f = irq_save();
    if (head == tail && !loaded && !unheard()) {   /* idle: this call picks the rate and the format, and played starts again */
        rate = r < 4000 ? 4000 : r > 48000 ? 48000 : r; fmt = flags & (SND_S16 | SND_STEREO); fed = 0; ended = 0;
    } else if ((flags & (SND_S16 | SND_STEREO)) != fmt) { irq_restore(f); return 0; }   /* another format would come out as noise: it waits until this one is done */
    u32 room = RING - (head - tail);
    if (len > room) { len = room; flags &= ~SND_END; }
    len -= len % SND_FRAME(fmt);
    for (u32 i = 0; i < len; i++) ring[(head + i) % RING] = pcm[i];
    head += len;
    if (flags & SND_END) ended = 1;
    pump();
    irq_restore(f);
    return len;
}
void hda_status(struct snd_stat *st) {
    unsigned int f = irq_save();
    if (running) pump();
    u32 late = unheard(), wait = late * (rate / 100) / 480;
    st->present = (u32)present; st->queued = head - tail; st->space = RING - st->queued; st->rate = rate;
    st->playing = st->queued || loaded || late; st->played = fed > wait ? fed - wait : 0;
    irq_restore(f);
}
void hda_stop(void) { unsigned int f = irq_save(); tail = head; ended = 1; irq_restore(f); }   /* the 64 ms already with the card plays out */

int hda_rec_start(unsigned int r, int s16) {
    if (!present || !mic) return 0;
    unsigned int f = irq_save();
    rrate = r < 4000 ? 4000 : r > 48000 ? 48000 : r; rs16 = s16 != 0;
    rhead = rtail = rfrac = rcount = 0; rsum = 0;
    R8(si) = 2; rlpib = R32(si + 4) % DMA_BYTES & ~3u; rec_on = 1;
    irq_restore(f);
    return 1;
}
unsigned int hda_rec_read(unsigned char *out, unsigned int max) {
    unsigned int f = irq_save();
    u32 n = rhead - rtail; if (n > max) n = max;
    if (rs16) n &= ~1u;
    for (u32 i = 0; i < n; i++) out[i] = rec[(rtail + i) % REC_RING];
    rtail += n; irq_restore(f);
    return n;
}
void hda_rec_stop(void) { unsigned int f = irq_save(); if (rec_on) { pump_in(); R8(si) = 0; rec_on = 0; } irq_restore(f); }
