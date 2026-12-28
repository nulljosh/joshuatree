/* nettask.c (26.19.0): one piece of work that waits on the network beside the desktop. A Blackcomb page used to hold the
   main loop from Enter to the last byte, so the pointer, the keys and every window stood still (Joshua, on the board,
   2026-12-13). Now browser_ui.h hands the load to nettask_start: it runs on a stack of its own, and each time net.c
   waits (net_idle) it steps aside for one pass of the main loop, a hundred times a second, and goes on after.

   Nothing runs at the same time as anything else: a switch happens only inside a network wait, so what either side does
   between two waits is whole, as before. What the two would share is swapped at each switch: the bump heap (the task has
   its own piece off the top, so neither side's heap_release can free the other's), the command sink, the wait hook and
   limits, and the card's current folder. The network has one connection and one TLS session, so anyone else who wants it
   while a task is live first lets the task finish (net_own, called by net.c and tls.c at every way in): that waits as it
   always did, and is never wrong. nettask_stop makes every wait give up at once and runs the task to its end. */
#include "nettask.h"

void *kmalloc(unsigned int n);
unsigned long heap_mark(void); void heap_release(unsigned long m);
unsigned long heap_limit(void); void heap_set_limit(unsigned long end);
unsigned int ticks(void);
void uart_puts(const char *s); void uart_dec(unsigned v); extern int con_quiet;   /* main.c: this line stays off the Terminal */
unsigned int fat_cwd_get(void); void fat_cwd_set(unsigned int cluster);
extern void (*cmd_out)(const char *);
extern void (*net_idle)(void); extern void (*net_enter)(void); extern int net_abort;   /* drivers/net.c */
extern unsigned net_dns_wait_ticks, net_connect_wait_ticks;
void co_switch(unsigned long *from_sp, unsigned long to_sp);   /* vectors.S */
void co_first(void);                                           /* vectors.S: calls task_main on the new stack */

#define TASK_STACK (192u << 10)   /* the boot stack is 128 KiB for the same handshake and page code */
#define TASK_HEAP  (15u << 20)    /* a 6 MiB reply, the same unpacked, and a script's page; less when the heap has less */
#define TASK_LEAST (2u << 20)

static struct side { unsigned long next, limit; void (*out)(const char *), (*idle)(void); unsigned dns, conn, cwd; } other;
static unsigned long main_sp, task_sp, old_limit;
static int live, inside, behind, local;   /* behind: it gives way (nettask_behind); local: it never uses the network */
static void (*work)(void);
static unsigned long wants = TASK_HEAP;   /* what the next task takes off the top of the heap */
static unsigned slice, stood;   /* the tick this turn began on; the longest the main loop waited for the task, in ticks */

static void swap(void) {
    struct side s = { heap_mark(), heap_limit(), cmd_out, net_idle, net_dns_wait_ticks, net_connect_wait_ticks, fat_cwd_get() };
    heap_set_limit(other.limit); heap_release(other.next); cmd_out = other.out; net_idle = other.idle;
    net_dns_wait_ticks = other.dns; net_connect_wait_ticks = other.conn; fat_cwd_set(other.cwd);
    other = s;
}
static void aside(void) { inside = 0; co_switch(&task_sp, main_sp); inside = 1; slice = ticks(); }   /* back to the main loop, until its next turn */
static void idle(void) { if (ticks() != slice) aside(); }   /* net_idle for the task: the rest of this tick is the network's */
void task_main(void) { slice = ticks(); work(); live = 0; aside(); for (;;) {} }
void nettask_turn(void) {
    if (!live || inside) return;
    unsigned t = ticks();
    inside = 1; swap(); co_switch(&main_sp, task_sp); swap();
    t = ticks() - t; if (t > stood) stood = t;
    if (live) return;
    heap_set_limit(old_limit); net_abort = 0;
    con_quiet = 1; uart_puts("nettask: done, longest turn "); uart_dec(stood * 10); uart_puts(" ms\n");
}
static void finish(void) { while (live && !inside) nettask_turn(); }
int nettask_running(void) { return live; }
int nettask_live(void) { return live && !behind; }
int nettask_net(void) { return live && !behind && !local; }
int nettask_doing(void (*fn)(void)) { return live && work == fn; }
int nettask_start(void (*fn)(void)) {
    if (live && behind && !inside) nettask_stop();
    if (live || net_idle) return 0;   /* one at a time, and never inside somebody else's wait */
    unsigned long end = heap_limit(), room = end - heap_mark(), take = room > wants + TASK_LEAST ? wants : room / 4 * 3;
    if (take < TASK_LEAST) return 0;
    unsigned long base = (end - take) & ~15UL;
    old_limit = end; heap_set_limit(base);
    other = (struct side){ base + TASK_STACK, end, cmd_out, idle, net_dns_wait_ticks, net_connect_wait_ticks, fat_cwd_get() };
    unsigned long *sp = (unsigned long *)(base + TASK_STACK) - 20;   /* what co_switch takes back: x19 to x30, d8 to d15 */
    for (int i = 0; i < 20; i++) sp[i] = 0;
    sp[11] = (unsigned long)co_first;   /* x30 */
    task_sp = (unsigned long)sp; work = fn; stood = 0; live = 1; behind = local = 0; net_abort = 0; net_enter = net_own;
    return 1;
}
void nettask_stop(void) { if (live && !inside) { net_abort = 1; finish(); net_abort = 0; } }
void net_own(void) { if (behind) nettask_stop(); else if (!local) finish(); }
int nettask_behind(void (*fn)(void)) { return !live && nettask_start(fn) ? behind = 1 : 0; }
int nettask_local(void (*fn)(void)) { return nettask_start(fn) ? local = 1 : 0; }
int nettask_behind_small(void (*fn)(void)) { wants = TASK_LEAST; int on = nettask_behind(fn); wants = TASK_HEAP; return on; }
