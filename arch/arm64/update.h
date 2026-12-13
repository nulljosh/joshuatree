/* update.c's side that Settings' About page draws (26.18.0). */
#ifndef UPDATE_H
#define UPDATE_H
enum { UP_IDLE, UP_CHECKING, UP_NEWEST, UP_OUT, UP_LOADING, UP_SAVING, UP_FAILED };
int update_phase(void);
const char *update_said(void);      /* the line for this phase, a failure's reason with it */
const char *update_latest(void);    /* the version that is out, "" with none */
const char *update_news(void);      /* and what is new in it */
unsigned update_kb(unsigned *all);  /* downloaded so far, and of how much (0 until the reply says) */
void update_ask(int put_it_on);     /* 0 checks, 1 downloads and restarts; the main loop runs it */
extern int update_busy;             /* 1 while either runs: key presses and clicks wait it out */
#endif
