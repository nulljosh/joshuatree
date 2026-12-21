/* WAV reader for the Music app: parses a RIFF/WAVE file in memory and hands back signed 16-bit
   PCM with the file's own channels, as SYS_AUDIO takes it (JT_AUDIO_S16, JT_AUDIO_STEREO). Never reads outside the buffer it is given. */
#ifndef JT_WAV_H
#define JT_WAV_H
#include <stdint.h>

#define WAV_OK        0
#define WAV_E_FORMAT -1  /* not RIFF/WAVE, or a chunk runs past the file */
#define WAV_E_UNSUP  -2  /* not 8/16-bit PCM, 1-2 channels, 4000..44100 Hz */
#define WAV_E_EMPTY  -3  /* no fmt or no data */

struct wav {
    const uint8_t *pcm;   /* first sample byte inside the caller's buffer */
    uint32_t frames;      /* one frame = one sample per channel */
    uint32_t rate;
    uint16_t channels, bits;
};

int wav_open(struct wav *w, const uint8_t *buf, uint32_t len);
/* The length in ms from the header alone, for a list: buf may hold only the start of the file. 0 when it is not a WAV. */
uint32_t wav_probe_ms(const uint8_t *buf, uint32_t len);
/* Writes up to n frames (w->channels samples each) starting at frame `from`; returns how many. */
uint32_t wav_read16(const struct wav *w, uint32_t from, int16_t *out, uint32_t n);
#endif
