#ifndef ARM64_AUDIO_H
#define ARM64_AUDIO_H
/* Sound out of the Pi 4's 3.5 mm jack. Never called at boot. audio_play and audio_tone are polled (no DMA) and only cmd.c calls
   them (`beep` and the volume keys); both return 0 on success and -1 after printing one `audio:` line, and neither can hang. */
int audio_play(const short *samples, int frames, int rate);   /* interleaved stereo, 16-bit, 8000 to 48000 frames a second */
int audio_chime(void);                                       /* 7.7.0: the restart and shut down chime, faded in and out */
int audio_tone(int freq_hz, int ms);                          /* a triangle wave at 44100 Hz, freq 20 to 20000, ms 1 to 5000 */
/* Master volume, 0 (silence) to 100, applied as samples enter the ring. Default AUDIO_DEFAULT_VOLUME: change it here when the
   real jack and speaker are tuned. */
#define AUDIO_DEFAULT_VOLUME 70
int audio_volume(void);
void audio_set_volume(int percent);   /* clamped to 0..100; a nonzero level is remembered for audio_mute */
int audio_mute(void);                 /* toggles between 0 and the last nonzero level; returns the new volume */
/* M3e: an app's sound (JT_SYS_AUDIO, answered in main.c, which checks the app's pointers first). Nothing here waits. */
#define AUDIO_END    1u   /* JT_AUDIO_END: the clip's last bytes */
#define AUDIO_S16    2u   /* JT_AUDIO_S16: signed 16-bit samples, not unsigned 8-bit */
#define AUDIO_STEREO 4u   /* JT_AUDIO_STEREO: left, right, left, right (16-bit only) */
int audio_app_queue(const unsigned char *pcm, unsigned len, unsigned rate, unsigned flags);   /* bytes taken, whole frames; 0: the ring is full, or a stream of another format is still playing */
void audio_app_status(unsigned st[7]);   /* struct jt_audio_status: version, size, playing, queued, space (bytes), rate, played (frames) */
void audio_app_stop(void);               /* drop what is queued; the PWM ring plays out */
/* 28.0.0: her voice and an app's song take turns. A clip waits for what the app has queued (under a second), has the sound to itself,
   and the app's next bytes are taken once she is done. */
int audio_voice_queue(const unsigned char *pcm, unsigned len, unsigned rate);   /* bytes of a 16-bit mono clip taken (30.24.0; 8-bit until then) */
void audio_voice_stop(void);             /* she stops in the middle of it */
int audio_voice_turn(void);              /* 0: the apps' turn, 1: she waits, 2: she is speaking */
void audio_pump(void);                   /* the desktop's loop, every pass: the ring into the PWM, the stream's end */
int audio_busy(void);                    /* a stream is queued or running (beep is refused then) */
#endif
