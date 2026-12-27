/* stt.h: speech to text on the Pi itself (30). stt.c is the arithmetic, llm_card.c brings the model in from the card. */
#ifndef STT_H
#define STT_H
#define STT_FILE "HEARING.STT"
#define STT_MAX (16000 * 12)            /* the longest recording, in samples: 12 seconds at 16 kHz */
struct stt_stat { unsigned frames, made, ms_in, ms_out; };   /* moments of sound, tokens written, the time for each half */
/* stt.c. mem, room: memory to keep for good, 64-byte aligned. The file is at its very end (mem + room - size) and is used up. */
int stt_open(unsigned char *mem, unsigned long room, unsigned long size);   /* 0, or why not: -3 not a model this kernel reads, -2 no room */
int stt_hear(const short *pcm, unsigned n, char *out, unsigned cap, struct stt_stat *st);   /* 16 kHz, one channel: the words, and how many bytes. -6 stopped */
const char *stt_name(void);
/* llm_card.c, which shares the memory out */
short *stt_sound(void);                 /* where what was said goes, STT_MAX samples; 0 when this computer has too little memory */
int stt_have(void); int stt_loaded(void);
int stt_words(unsigned n, char *out, unsigned cap, struct stt_stat *st);   /* those n samples as words, loading the model first if it must: stt_hear's answers, or llm_answer's reasons */
short *stt_tape(void);                  /* 30.62.0: TAPE_N samples more, for a recording as it comes (listen.h); 0 as above */
#define TAPE_N (2u << 20)               /* 131 seconds */
void stt_drop(void);
#endif
