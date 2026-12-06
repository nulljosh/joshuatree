/* 15.9.1: every x86-64 core awake, as kernel/smp.c does for i386 (15.9.0) and the Pi since 8.2.0 (version 17). The MADT
   names each processor's local APIC; for each one but ours, smp_start copies smp_tramp.S to 0x8000 and sends INIT then two
   Startup IPIs with vector 8. The core reaches long mode on the kernel's PML4 and parks in ap_main: cli, hlt.
   Everything below 4 GiB is identity mapped (boot.S), so the tables and the APIC are read where they are.
   ponytail: the RSDP is searched for in the BIOS area only, so a UEFI boot (no legacy area) says 1 core; the EFI system
   table's ACPI entry is the upgrade when the real PC from USB needs its cores. */
typedef unsigned char u8; typedef unsigned int u32; typedef unsigned long long u64;
void ser_puts(const char *s); void ser_dec(u64 v);   /* main.c */
u64 jt_ticks(void);                                  /* main.c, 100 a second */
extern char smp_tramp_start[], smp_tramp_end[], smp_tramp_cr3[], smp_tramp_stack[], smp_tramp_entry[];
extern u64 pml4[512];                                /* boot.S */

#define MAX_CPUS 16
#define TRAMP 0x8000u
static volatile u32 *lapic;
static u8 ap_id[MAX_CPUS];
static volatile int ap_up[MAX_CPUS];
static u8 ap_stack[MAX_CPUS][4096] __attribute__((aligned(16)));

static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static int sig(const u8 *p, const char *s) { for (int i = 0; s[i]; i++) if (p[i] != (u8)s[i]) return 0; return 1; }
static int sum_ok(const u8 *p, u32 n) { u8 s = 0; while (n--) s += *p++; return s == 0; }
static const u8 *rsdp_in(u64 from, u64 len) {
    for (u64 a = from; a + 20 <= from + len; a += 16) if (sig((const u8 *)a, "RSD PTR ") && sum_ok((const u8 *)a, 20)) return (const u8 *)a;
    return 0;
}
static int cpus(u32 *base, u8 *ids) {   /* the MADT's processors, enabled ones only */
    u64 ebda = (u64)*(const unsigned short *)0x40E << 4;
    const u8 *rsdp = ebda >= 0x80000 && ebda < 0xA0000 ? rsdp_in(ebda, 1024) : 0;
    if (!rsdp) rsdp = rsdp_in(0xE0000, 0x20000);
    const u8 *rsdt = rsdp ? (const u8 *)(u64)rd32(rsdp + 16) : 0, *m = 0;
    if (!rsdt || !sig(rsdt, "RSDT") || !sum_ok(rsdt, rd32(rsdt + 4))) return 0;
    for (u32 i = 36; i + 4 <= rd32(rsdt + 4) && !m; i += 4) {
        const u8 *t = (const u8 *)(u64)rd32(rsdt + i);
        if (sig(t, "APIC") && sum_ok(t, rd32(t + 4))) m = t;
    }
    if (!m) return 0;
    *base = rd32(m + 36);
    int n = 0;
    for (u32 i = 44, len = rd32(m + 4); i + 2 <= len && m[i + 1] >= 2; i += m[i + 1])
        if (m[i] == 0 && m[i + 1] >= 8 && (rd32(m + i + 4) & 1) && n < MAX_CPUS) ids[n++] = m[i + 3];
    return n;
}
static void ap_main(void) {
    u32 id = lapic[0x20 / 4] >> 24;
    for (int i = 0; i < MAX_CPUS; i++) if (ap_id[i] == id) { ap_up[i] = 1; break; }
    for (;;) __asm__ volatile ("cli; hlt");
}
static void ipi(u32 id, u32 cmd) {
    lapic[0x310 / 4] = id << 24;
    lapic[0x300 / 4] = cmd;
    for (int t = 0; t < 1000000 && (lapic[0x300 / 4] & (1u << 12)); t++) __asm__ volatile ("pause");
}
static void wait_ticks(u64 n) { u64 t0 = jt_ticks(); for (u64 k = 0; jt_ticks() - t0 < n && k < 50000000ull; k++) __asm__ volatile ("pause"); }

void smp_start(void) {
    u32 base = 0; u8 ids[MAX_CPUS];
    int n = cpus(&base, ids), cores = 1;
    if (n < 2 || !base) { ser_puts("JT64 smp: 1 core\n"); return; }
    lapic = (volatile u32 *)(u64)base;
    lapic[0xF0 / 4] |= 0x100;
    u32 me = lapic[0x20 / 4] >> 24;
    u8 *t = (u8 *)(u64)TRAMP;
    for (char *p = smp_tramp_start; p < smp_tramp_end; p++) t[p - smp_tramp_start] = (u8)*p;
    *(u64 *)(t + (smp_tramp_cr3 - smp_tramp_start)) = (u64)pml4;
    *(u64 *)(t + (smp_tramp_entry - smp_tramp_start)) = (u64)ap_main;
    for (int i = 0, k = 0; i < n; i++) {
        if (ids[i] == me) continue;
        ap_id[k] = ids[i]; ap_up[k] = 0;
        *(u64 *)(t + (smp_tramp_stack - smp_tramp_start)) = (u64)&ap_stack[k][4096];
        __asm__ volatile ("" ::: "memory");
        ipi(ids[i], 0x4500);
        wait_ticks(1);
        ipi(ids[i], 0x4600 | (TRAMP >> 12));
        wait_ticks(1);
        if (!ap_up[k]) ipi(ids[i], 0x4600 | (TRAMP >> 12));
        for (u64 t0 = jt_ticks(); !ap_up[k] && jt_ticks() - t0 < 20; ) __asm__ volatile ("pause");
        ser_puts("JT64 smp: core "); ser_dec((u64)k + 1); ser_puts(", apic "); ser_dec(ids[i]);
        ser_puts(ap_up[k] ? " up\n" : " did not answer\n");
        cores += ap_up[k] != 0;
        k++;
    }
    ser_puts("JT64 smp: "); ser_dec((u64)cores); ser_puts(" cores\n");
}
