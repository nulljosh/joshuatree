#ifndef SND_H
#define SND_H
/* 28.0.0: the PC's sound, whichever card it has: Intel HD Audio (hda.c) when there is one, else the Sound Blaster 16 (sb16.c),
   which is also what the browser demo has. The system calls, the shell and Samantha's voice come through here. */
#define SND_END    1u   /* the clip's last bytes (JT_AUDIO_END) */
#define SND_S16    2u   /* signed 16-bit samples, not unsigned 8-bit (JT_AUDIO_S16) */
#define SND_STEREO 4u   /* left, right, left, right (JT_AUDIO_STEREO) */
#define SND_FRAME(f) (((f) & SND_S16 ? 2u : 1u) * ((f) & SND_STEREO ? 2u : 1u))   /* bytes in one frame */
struct snd_stat { unsigned int present, playing, queued, space, rate, played; };   /* queued and space in bytes, played in frames heard */
int snd_init(void);
int snd_present(void);
const char *snd_name(void);
unsigned int snd_queue(const unsigned char *pcm, unsigned int len, unsigned int rate, unsigned int flags);   /* bytes taken, whole frames; never waits */
void snd_status(struct snd_stat *st);
void snd_stop(void);
int snd_play(const unsigned char *pcm, unsigned int len, unsigned int rate);   /* 8-bit mono, waits until it has been heard; calls the progress hook */
void snd_set_progress(void (*fn)(unsigned int elapsed_ticks));
int snd_beep(unsigned int freq, unsigned int ms);
int snd_record(unsigned char *out, unsigned int max, unsigned int rate);       /* 8-bit mono, waits; bytes captured */
int snd_rec_start(unsigned int rate, int s16);   /* s16: signed 16-bit mono (HD Audio only), else unsigned 8-bit */
unsigned int snd_rec_read(unsigned char *out, unsigned int max);
void snd_rec_stop(void);
int snd_mictest(void (*say)(const char *), void (*num)(unsigned int));   /* `mictest`: a second of the microphone, its pitch, then played back */
#endif
