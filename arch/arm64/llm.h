/* llm.h: the language model that runs on the Pi itself (29). llm.c is the arithmetic, llm_card.c brings the model in from the card. */
#ifndef LLM_H
#define LLM_H
struct llm_stat { unsigned prompt, made, ms, tps10; };   /* tokens read and written, the time, tokens a second in tenths */
/* llm.c */
int llm_open(unsigned char *file, unsigned long size, unsigned long room);   /* 0, or why not: -3 not a model this kernel reads, -2 no room */
int llm_chat(const char *sys, const char *q, unsigned n, char *out, unsigned cap, struct llm_stat *st);   /* bytes written; -4 the question is too long */
const char *llm_name(void);
void llm_forget(void);                  /* the last conversation is wiped (sign-out) */
int llm_tokens(const char *s, unsigned n, int *tok, int max);   /* the tokenizer alone, for the checks */
/* what llm.c needs from its host */
void llm_rest(void);                    /* between two pieces of work: let the desktop have its turn */
int llm_stop(void);                     /* 1 when nobody wants the answer any more */
void smp_for(void (*fn)(void *, int), void *arg, int n);
/* llm_card.c */
int llm_loaded(void);
int llm_have(void);                     /* a model is on the card, or already in memory */
int llm_answer(const char *q, unsigned n, char *out, unsigned cap, struct llm_stat *st);   /* loads it first if it must; -1 no model, -2 no memory, -3 a bad file, -4 too long, -5 the card, -6 stopped */
#endif
