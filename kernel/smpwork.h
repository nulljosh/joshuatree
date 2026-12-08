/* 16.1.0: one job split between the cores, the same code on all three ports (kernel/smp.c, arch/x86_64/smp.c,
   arch/arm64/main.c each include this once). smp_for(fn, arg, n) calls fn(arg, 0) to fn(arg, n - 1), each once, on whichever
   core is free, and returns when the last is done. Core 0 asks and also works, so a core that is asleep, busy with an app or
   missing only makes the job slower, never stuck.
   The rules for fn: whole numbers only (a PC core's FPU is off), no heap, no printing, no other shared state. It may write
   what its own item owns, or anything under a lock of its own (smp_lock).
   Only core 0 may call smp_for. A call from inside a job, or from an interrupt during one, runs its items in a plain loop.
   The port gives: SMP_PAUSE(), smp_wake() (rouse the others) and smp_count() (cores up); its idle cores call smp_work(core). */
#define SMP_MAX 16
static void smp_lock(volatile unsigned *l) { while (__atomic_exchange_n(l, 1u, __ATOMIC_ACQUIRE)) while (__atomic_load_n(l, __ATOMIC_RELAXED)) SMP_PAUSE(); }
static void smp_unlock(volatile unsigned *l) { __atomic_store_n(l, 0u, __ATOMIC_RELEASE); }

static struct { void (*fn)(void *, int); void *arg; int n, next; } sw_job;   /* under sw_lk */
static volatile unsigned sw_lk;
static volatile int sw_done, sw_on;
static volatile unsigned sw_ran[SMP_MAX * 16] __attribute__((aligned(64)));   /* items core c ran, at [c * 16]: a cache line each */

static int smp_work(int core) {   /* one item of the job, if any is left: 1 when it ran one */
    smp_lock(&sw_lk);
    if (sw_job.next >= sw_job.n) { smp_unlock(&sw_lk); return 0; }
    int i = sw_job.next++;
    void (*fn)(void *, int) = sw_job.fn; void *arg = sw_job.arg;
    smp_unlock(&sw_lk);
    fn(arg, i);
    sw_ran[core * 16]++;
    __atomic_fetch_add(&sw_done, 1, __ATOMIC_RELEASE);   /* after this the caller may return: touch nothing of the job's */
    return 1;
}
void smp_for(void (*fn)(void *, int), void *arg, int n) {
    if (sw_on || n < 2 || smp_count() < 2) { for (int i = 0; i < n; i++) fn(arg, i); return; }
    sw_on = 1;
    smp_lock(&sw_lk);
    sw_done = 0; sw_job.fn = fn; sw_job.arg = arg; sw_job.next = 0; sw_job.n = n;
    smp_unlock(&sw_lk);
    smp_wake();
    while (smp_work(0)) { }
    while (__atomic_load_n(&sw_done, __ATOMIC_ACQUIRE) < n) SMP_PAUSE();
    sw_on = 0;
}

/* The proof, at boot on the PCs and as `smp test` in a Terminal: SWT_N items, each adding SWT_ADD to one shared total with a
   plain ++ under a lock. Every item must have run once and the total be exact; without the lock two cores lose each other's
   adds and it comes out short (SMP_TEST_NOLOCK builds that, for the checks). Rounds repeat, 50 at most, until every core has run an item. */
#define SWT_N 64
#define SWT_ADD 500
static struct { volatile unsigned lk, total; volatile unsigned char hits[SWT_N]; } swt;
static void swt_item(void *arg, int i) {
    (void)arg;
    for (int k = 0; k < SWT_ADD; k++) {
#ifndef SMP_TEST_NOLOCK
        smp_lock(&swt.lk);
#endif
        swt.total++;
#ifndef SMP_TEST_NOLOCK
        smp_unlock(&swt.lk);
#endif
    }
    swt.hits[i]++;
}
int smp_test(void (*say)(const char *), void (*num)(unsigned)) {   /* prints one line; 1 when all is well */
    unsigned was[SMP_MAX], cores = (unsigned)smp_count(), rounds = 0, idle, ok = 1;
    if (cores > SMP_MAX) cores = SMP_MAX;
    for (unsigned c = 0; c < SMP_MAX; c++) was[c] = sw_ran[c * 16];
    swt.total = 0; for (int i = 0; i < SWT_N; i++) swt.hits[i] = 0;
    do {
        smp_for(swt_item, 0, SWT_N); rounds++;
        idle = 0; for (unsigned c = 0, seen = 0; c < SMP_MAX; c++) { seen += sw_ran[c * 16] != was[c]; idle = cores > seen ? cores - seen : 0; }
    } while (idle && cores > 1 && rounds < 50);
    for (int i = 0; i < SWT_N; i++) ok &= swt.hits[i] == (unsigned char)rounds;
    say("smp test: "); num(cores); say(cores == 1 ? " core, " : " cores, "); num(rounds * SWT_N); say(ok ? " items each ran once, total " : " items, some lost or run twice, total ");
    num(swt.total); say(" of "); num(rounds * SWT_N * SWT_ADD);
    if (cores > 1) for (unsigned c = 0; c < SMP_MAX; c++) if (sw_ran[c * 16] != was[c]) { say(", core "); num(c); say(" ran "); num(sw_ran[c * 16] - was[c]); }
    ok &= swt.total == rounds * SWT_N * SWT_ADD && !(idle && cores > 1);
    say(ok ? ": ok\n" : ": FAIL\n");
    return (int)ok;
}
