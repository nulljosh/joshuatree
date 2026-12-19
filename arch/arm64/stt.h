/* stt.h: speech to text on the Pi itself (30). stt.c is the arithmetic, stt_card.c brings the model in from the card. */
#ifndef STT_H
#define STT_H
#define STT_FILE "HEARING.STT"
#define STT_MAX (16000 * 12)            /* the longest recording, in samples: 12 seconds at 16 kHz */
struct stt_stat { unsigned frames, made, ms_in, ms_out; };   /* moments of sound, tokens written, the time for each half */
/* stt.c. mem, room: memory to keep for good, 64-byte aligned. The file is at its very end (mem + room - size) and is used up. */
int stt_open(unsigned char *mem, unsigned long room, unsigned long size);   /* 0, or why not: -3 not a model this kernel reads, -2 no room */
int stt_hear(const short *pcm, unsigned n, char *out, unsigned cap, struct stt_stat *st);   /* 16 kHz, one channel: the words, and how many bytes. -6 stopped */
const char *stt_name(void);
#endif
