/* 28.0.0: the note in a stretch of sound, for the two microphone tests: `mictest` on a PC (drivers/snd.c) and `mic` on the Pi
   (arch/arm64/cmd.c). It counts the rises through a band round the middle, so a hum near zero is not taken for a note. Good
   for one clear tone, whistled or played; a voice reads near its own pitch. tools/checks/hda-check.py plays tones into it. */
#ifndef PITCH_H
#define PITCH_H
static unsigned int pitch_of(const short *b, unsigned int n, unsigned int rate, unsigned int *loud) {   /* Hz, 0 when there is no note; loud: half of top to bottom */
    int lo = 32767, hi = -32768;
    for (unsigned int i = 0; i < n; i++) { if (b[i] < lo) lo = b[i]; if (b[i] > hi) hi = b[i]; }
    *loud = hi > lo ? (unsigned int)(hi - lo) / 2 : 0;
    unsigned int rises = 0, first = 0, last = 0; int mid = (hi + lo) / 2, band = (int)*loud / 3, low = 0;
    for (unsigned int i = 0; i < n; i++) {
        if (b[i] < mid - band) low = 1;
        else if (low && b[i] > mid + band) { low = 0; if (!rises++) first = i; last = i; }
    }
    return *loud > 200 && rises > 2 ? ((rises - 1) * rate + (last - first) / 2) / (last - first) : 0;
}
#endif
