/* The PC's sound, whichever card it has. See snd.h. */
#include "snd.h"
#include "hda.h"
#include "sb16.h"
#include "irq.h"
#include "kheap.h"
#include "serial.h"

static int hd;                          /* HD Audio has it */
static void (*progress)(unsigned int);
int snd_init(void) { hd = hda_init(); return hd || sb16_init(); }
int snd_present(void) { return hd || sb16_present(); }
const char *snd_name(void) { return hd ? "Intel HD Audio" : sb16_present() ? "Sound Blaster 16" : "none"; }
unsigned int snd_queue(const unsigned char *pcm, unsigned int len, unsigned int rate, unsigned int flags) { return hd ? hda_queue(pcm, len, rate, flags) : sb16_queue(pcm, len, rate, flags); }
void snd_status(struct snd_stat *st) { if (hd) hda_status(st); else sb16_queue_status(st); }
void snd_stop(void) { if (hd) hda_stop(); else sb16_queue_stop(); }
void snd_set_progress(void (*fn)(unsigned int)) { progress = fn; sb16_set_progress(fn); }
int snd_rec_start(unsigned int rate, int s16) { return hd ? hda_rec_start(rate, s16) : s16 ? 0 : sb16_rec_start(rate); }
unsigned int snd_rec_read(unsigned char *out, unsigned int max) { return hd ? hda_rec_read(out, max) : sb16_rec_read(out, max); }
void snd_rec_stop(void) { if (hd) hda_rec_stop(); else sb16_rec_stop(); }

static int play_wait(const unsigned char *pcm, unsigned int len, unsigned int rate, unsigned int flags) {   /* HD Audio: queued, and back once heard */
    struct snd_stat st; hda_status(&st);
    if (st.playing || !len) return 0;
    unsigned int t0 = ticks(), limit = len / SND_FRAME(flags) * 100 / rate + 200, at = 0;
    while (ticks() - t0 < limit) {
        if (at < len) at += hda_queue(pcm + at, len - at, rate, flags | SND_END);
        if (progress) progress(ticks() - t0);
        __asm__ volatile ("pause");
        hda_status(&st);
        if (at >= len && !st.playing) return 1;
    }
    serial_puts("snd: the card stopped taking sound\n"); hda_stop();
    return 0;
}
int snd_play(const unsigned char *pcm, unsigned int len, unsigned int rate) { return hd ? play_wait(pcm, len, rate, 0) : sb16_play(pcm, len, rate); }

int snd_beep(unsigned int freq, unsigned int ms) {   /* a triangle wave, its strength nearly all in the note itself */
    if (!hd) return sb16_beep(freq, ms);
    unsigned int n = 48 * ms; short *b = kmalloc(n * 4);
    if (!b) return 0;
    for (unsigned int i = 0, ph = 0; i < n; i++, ph += (freq << 16) / 48000) {
        int p = ph & 0xFFFF, v = (p < 0x8000 ? p : 0xFFFF - p) - 0x4000;   /* -16384..16383 */
        b[2 * i] = b[2 * i + 1] = (short)v;
    }
    serial_puts("hda: beep\n");
    int ok = play_wait((const unsigned char *)b, n * 4, 48000, SND_S16 | SND_STEREO);
    kfree(b);
    return ok;
}
static unsigned int record(unsigned char *out, unsigned int max, unsigned int rate, int s16) {
    if (!snd_rec_start(rate, s16)) return 0;
    unsigned int at = 0, t0 = ticks(), limit = max / (s16 ? 2 : 1) * 100 / rate + 100;
    while (at < max && ticks() - t0 < limit) { at += snd_rec_read(out + at, max - at); __asm__ volatile ("pause"); }
    snd_rec_stop();
    return at;
}
int snd_record(unsigned char *out, unsigned int max, unsigned int rate) { return hd ? (int)record(out, max, rate, 0) : sb16_record(out, max, rate); }

/* `mictest`: a second of the microphone at 16 kHz, what is in it, and the same second played back. The pitch is counted from
   rises through a band round the middle, so hum near zero is not taken for a note. hda-check.py plays a tone into it. */
static void (*out_s)(const char *); static void (*out_n)(unsigned int);
static void say(const char *s) { out_s(s); serial_puts(s); }
static void num(unsigned int v) { char d[11]; int i = 10; out_n(v); d[10] = 0; do d[--i] = (char)('0' + v % 10); while (v /= 10); serial_puts(d + i); }
int snd_mictest(void (*to_s)(const char *), void (*to_n)(unsigned int)) {
    out_s = to_s; out_n = to_n;
    const unsigned int rate = 16000, bytes = rate * 2;
    if (!hd || !hda_has_mic()) { say("mictest: no microphone\n"); return 0; }
    short *b = kmalloc(bytes);
    if (!b) { say("mictest: out of memory\n"); return 0; }
    unsigned int n = record((unsigned char *)b, bytes, rate, 1) / 2, skip = rate / 10;   /* the first tenth is the card waking */
    int lo = 32767, hi = -32768;
    for (unsigned int i = skip; i < n; i++) { if (b[i] < lo) lo = b[i]; if (b[i] > hi) hi = b[i]; }
    unsigned int loud = hi > lo ? (unsigned int)(hi - lo) / 2 : 0, rises = 0, first = 0, last = 0; int mid = (hi + lo) / 2, band = (int)loud / 3, low = 0;
    for (unsigned int i = skip; i < n; i++) {
        if (b[i] < mid - band) low = 1;
        else if (low && b[i] > mid + band) { low = 0; if (!rises++) first = i; last = i; }
    }
    say("mictest: samples "); num(n); say(", loudest "); num(loud); say(", pitch ");
    num(loud > 200 && rises > 2 ? ((rises - 1) * rate + (last - first) / 2) / (last - first) : 0); say(" Hz\n");
    int ok = n && play_wait((const unsigned char *)b, n * 2, rate, SND_S16);
    say(ok ? "mictest: played it back\n" : "mictest: nothing played\n");
    kfree(b);
    return ok;
}
