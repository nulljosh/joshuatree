#ifndef HDA_H
#define HDA_H
/* 28.0.0: Intel HD Audio, the sound in every PC since about 2005 (QEMU: -device intel-hda -device hda-duplex). Always 48 kHz,
   16-bit, stereo to and from the card; what an app plays or asks for is converted here. drivers/snd.c picks this card or the
   Sound Blaster. No interrupt of its own: hda_tick, from the 100 Hz timer, keeps each ring ahead of the card.
   flags and struct snd_stat are snd.h's. Every wait is bounded, so a PC without the card goes on as it was. */
#include "snd.h"
int hda_init(void);                  /* 1: a card, a codec and a way out (a microphone is a bonus) */
int hda_present(void);
int hda_has_mic(void);
void hda_tick(void);                 /* irq.c, every tick, interrupts off */
unsigned int hda_queue(const unsigned char *pcm, unsigned int len, unsigned int rate, unsigned int flags);
void hda_status(struct snd_stat *st);
void hda_stop(void);
int hda_rec_start(unsigned int rate, int s16);   /* mono, box-averaged down from 48 kHz; 1 armed, 0 no microphone */
unsigned int hda_rec_read(unsigned char *out, unsigned int max);
void hda_rec_stop(void);
#endif
