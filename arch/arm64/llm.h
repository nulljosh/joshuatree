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
int llm_stock(void);                    /* 30.3.0: the model on the card is the untaught one that 28.1.0 to 30.2.0 fetched */
int model_on_card(const char *file);    /* JT/file is there, with a model's header: a save that did not finish has none */
void llm_get_lost(void);                /* llm_get.c: the memory a download arrives in is about to hold something else */
int llm_loaded(void);
#define LLM_FILE "SAMANTHA.LLM"
unsigned char *llm_memory(unsigned long *room);   /* where it goes, 0 when this computer has too little memory */
int llm_take(unsigned size);         /* that many bytes are there now and proved: use them. 0 forgets the one in use. Answers as llm_open */
/* llm_get.c: the model from the internet to the card */
void llm_get(void); void llm_get_stop(void); void llm_get_poll(void); void llm_get_auto(unsigned after);
int llm_getting(void); int llm_get_say(void); int llm_get_left(void);   /* left: something is still to be fetched */
int llm_get_where(unsigned *kb, unsigned *all);   /* 0 not under way, 1 downloading, 2 checking it, 3 saving it: thousands of bytes done, and in all (0 not known) */
const char *llm_get_said(void);      /* why the last one ended, or could not begin */
void llm_get_changed(void);          /* sam_ui.h: draws the page again when it shows */
int llm_have(void);                     /* a model is on the card, or already in memory */
int llm_answer(const char *q, unsigned n, char *out, unsigned cap, struct llm_stat *st);   /* loads it first if it must; -1 no model, -2 no memory, -3 a bad file, -4 too long, -5 the card, -6 stopped */
#endif
