/* nettask.c (26.19.0): one piece of network work that runs beside the desktop. */
#ifndef NETTASK_H
#define NETTASK_H
int nettask_start(void (*fn)(void));   /* 1 when it is under way; 0 when one is already, or there is no memory */
int nettask_behind(void (*fn)(void));  /* 28.1.0: the same, for long work that gives way: it is stopped when anybody else wants the network or a task */
int nettask_behind_small(void (*fn)(void));   /* 30.64.0: nettask_behind for a small fetch, which takes 2 MiB of the heap, not 15 */
int nettask_local(void (*fn)(void));   /* 28.1.0: the same as nettask_start, for work that never uses the network (the Pi's own model): whoever does need not wait for it */
int nettask_live(void);                /* one that does not give way is under way */
int nettask_net(void);                 /* ... and it wants the network */
int nettask_running(void);             /* any at all */
int nettask_doing(void (*fn)(void));    /* 26.24.0: live, and it is this work */
void nettask_turn(void);               /* the main loop, each pass: until the task's next wait, a tick at most on the network */
void nettask_stop(void);               /* its waits give up at once, and it has ended on return */
void net_own(void);                    /* about to use the network: a live task that uses it finishes first. Nothing to do inside the task */
#endif
