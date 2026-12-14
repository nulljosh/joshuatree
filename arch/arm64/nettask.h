/* nettask.c (26.19.0): one piece of network work that runs beside the desktop. */
#ifndef NETTASK_H
#define NETTASK_H
int nettask_start(void (*fn)(void));   /* 1 when it is under way; 0 when one is already, or there is no memory */
int nettask_live(void);
int nettask_doing(void (*fn)(void));    /* 26.21.0: live, and it is this work */
void nettask_turn(void);               /* the main loop, each pass: until the task's next wait, a tick at most on the network */
void nettask_stop(void);               /* its waits give up at once, and it has ended on return */
void net_own(void);                    /* about to use the network: a live task finishes first. Nothing to do inside the task */
#endif
