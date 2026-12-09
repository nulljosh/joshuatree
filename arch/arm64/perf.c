/* 15.4.0: `perf`, the kernel benchmark on ARM, the same numbers tools/bench.sh reads from kernel/bench.c on the PC, so
   every build reports one table (docs/ROADMAP.md, Benchmarks). Timed with the generic counter. context_switch is n/a:
   the kernel has no threads of its own to switch between (17 put four cores to work, but on app threads). */
extern void (*cmd_out)(const char *s);
unsigned long cnt_now(void); unsigned long cnt_hz(void);
void *kmalloc(unsigned int n); unsigned long heap_mark(void); void heap_release(unsigned long m);
int sd_ready(void); int emmc_read(unsigned lba, unsigned count, void *buf);
void *memcpy(void *d, const void *s, unsigned long n);

static unsigned long boot_cnt;
void perf_boot_done(void) { if (!boot_cnt) boot_cnt = cnt_now(); }   /* desk.c, at "boot done" */

static char pl[256]; static unsigned pn;
static void pa(const char *s) { while (*s && pn < sizeof pl - 1) pl[pn++] = *s++; pl[pn] = 0; }
static void pd(unsigned long v) { char t[24]; int i = 0; do t[i++] = (char)('0' + v % 10); while (v /= 10); while (i) { char c[2] = { t[--i], 0 }; pa(c); } }
static void row(const char *name, unsigned long v, const char *unit) { pa("perf: "); pa(name); pa(" "); pd(v); pa(" "); pa(unit); pa("\n"); }
static unsigned long us(unsigned long c0) { return (cnt_now() - c0) * 1000000UL / cnt_hz(); }

const char *perf_line(void) {
    pn = 0; pl[0] = 0;
    row("boot_to_desktop", boot_cnt * 1000UL / cnt_hz(), "ms");   /* from power-on, the firmware's part included */
    unsigned long m = heap_mark(), c = cnt_now(), n = 0;
    for (unsigned i = 0; i < 20000; i++) { if (kmalloc(32 + (i % 32) * 32)) n++; heap_release(m); }   /* a bump heap: free is the roll back */
    row("heap_alloc_free", n ? us(c) * 1000UL / n : 0, "ns/op");
    char *a = kmalloc(256 * 1024), *b = kmalloc(256 * 1024);
    unsigned long t = 0;
    if (a && b) { for (unsigned i = 0; i < 256 * 1024; i++) a[i] = (char)i; c = cnt_now(); for (int i = 0; i < 64; i++) memcpy(b, a, 256 * 1024); t = us(c); }
    row("memcpy", t ? 16UL * 1000000UL / t : 0, "MB/s");
    pa("perf: context_switch n/a, the kernel has no threads of its own to switch between yet\n");   /* 17.1.0: four cores since 17, but app threads are not timed here */
    t = 0;
    if (a && sd_ready()) { c = cnt_now(); unsigned lba = 0; for (; lba < 256; lba += 8) if (!emmc_read(lba, 8, a)) break; if (lba >= 256) t = us(c); }
    heap_release(m);
    if (t) row("disk_read", 128UL * 1000000UL / t, "KB/s"); else pa("perf: disk_read n/a, no card\n");
    return pl;
}

int perf_command(const char *q, unsigned n) {   /* cmd.c: `perf` */
    if (n != 4 || q[0] != 'p' || q[1] != 'e' || q[2] != 'r' || q[3] != 'f') return 0;
    cmd_out(perf_line());
    return 1;
}
