/* 15.9.1: every x86-64 core awake, as kernel/smp.c does for i386 (15.9.0) and the Pi since 8.2.0 (version 17). The MADT
   names each processor's local APIC; for each one but ours, smp_start copies smp_tramp.S to 0x8000 and sends INIT then two
   Startup IPIs with vector 8. The core reaches long mode on the kernel's PML4 and parks in ap_main: cli, hlt.
   Everything below 4 GiB is identity mapped (boot.S), so the tables and the APIC are read where they are.
   15.12.1: a UEFI boot has no BIOS area, so efi.c hands the RSDP over (handoff.h) and the XSDT is followed when there is
   one. Firmware may leave the local APIC in x2APIC mode, where its registers are MSRs: ipi and apic_id speak both. */
#include "handoff.h"
typedef unsigned char u8; typedef unsigned int u32; typedef unsigned long long u64;
void ser_puts(const char *s); void ser_dec(u64 v);   /* main.c */
u64 jt_ticks(void);                                  /* main.c, 100 a second */
extern char smp_tramp_start[], smp_tramp_end[], smp_tramp_cr3[], smp_tramp_stack[], smp_tramp_entry[];
extern u64 pml4[512];                                /* boot.S */

#define MAX_CPUS 16
#define TRAMP SMP_TRAMP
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
static const u8 *bios_rsdp(void) {
    u64 ebda = (u64)*(const unsigned short *)0x40E << 4;
    const u8 *rsdp = ebda >= 0x80000 && ebda < 0xA0000 ? rsdp_in(ebda, 1024) : 0;
    return rsdp ? rsdp : rsdp_in(0xE0000, 0x20000);
}
static u64 rd64(const u8 *p) { return rd32(p) | (u64)rd32(p + 4) << 32; }
static const u8 *table(u64 a, const char *name) {   /* a whole, named table under 4 GiB, or 0 */
    const u8 *t = (const u8 *)a;
    if (!a || a > 0xFFFFF000ull || !sig(t, name)) return 0;
    u32 n = rd32(t + 4);
    return n >= 36 && a + n <= 1ull << 32 && sum_ok(t, n) ? t : 0;
}
static int cpus(const u8 *rsdp, u32 *base, u8 *ids) {   /* the MADT's processors, enabled ones only */
    if (!rsdp || !sig(rsdp, "RSD PTR ") || !sum_ok(rsdp, 20)) return 0;
    const u8 *m = 0, *x = rsdp[15] >= 2 ? table(rd64(rsdp + 24), "XSDT") : 0;   /* ACPI 2.0: 64-bit entries */
    u32 step = x ? 8 : 4;
    if (!x) x = table(rd32(rsdp + 16), "RSDT");
    if (!x) return 0;
    for (u32 i = 36; i + step <= rd32(x + 4) && !m; i += step) m = table(step == 8 ? rd64(x + i) : rd32(x + i), "APIC");
    if (!m) return 0;
    *base = rd32(m + 36);
    int n = 0;
    for (u32 i = 44, len = rd32(m + 4); i + 2 <= len && m[i + 1] >= 2; i += m[i + 1])
        if (m[i] == 0 && m[i + 1] >= 8 && (rd32(m + i + 4) & 1) && n < MAX_CPUS) ids[n++] = m[i + 3];
    return n;
}
static u64 rdmsr(u32 r) { u32 a, d; __asm__ volatile ("rdmsr" : "=a"(a), "=d"(d) : "c"(r)); return a | (u64)d << 32; }
static int x2apic(void) { return (rdmsr(0x1B) >> 10 & 1) != 0; }   /* this core's own mode */
static u32 apic_id(void) { return x2apic() ? (u32)rdmsr(0x802) : lapic[0x20 / 4] >> 24; }
static void ap_main(void) {
    u32 id = apic_id();
    for (int i = 0; i < MAX_CPUS; i++) if (ap_id[i] == id) { ap_up[i] = 1; break; }
    for (;;) __asm__ volatile ("cli; hlt");
}
static void ipi(u32 id, u32 cmd) {
    if (x2apic()) { __asm__ volatile ("mfence; lfence; wrmsr" :: "a"(cmd), "d"(id), "c"(0x830)); return; }   /* the ICR in one write, no delivery bit */
    lapic[0x310 / 4] = id << 24;
    lapic[0x300 / 4] = cmd;
    for (int t = 0; t < 1000000 && (lapic[0x300 / 4] & (1u << 12)); t++) __asm__ volatile ("pause");
}
static void wait_ticks(u64 n) { u64 t0 = jt_ticks(); for (u64 k = 0; jt_ticks() - t0 < n && k < 50000000ull; k++) __asm__ volatile ("pause"); }

void smp_start(int efi, u64 rsdp) {
    u32 base = 0; u8 ids[MAX_CPUS];
    int n = cpus(efi ? (const u8 *)rsdp : bios_rsdp(), &base, ids), cores = 1;
    if (n < 2 || !base) { ser_puts("JT64 smp: 1 core\n"); return; }
    lapic = (volatile u32 *)(u64)base;
    if (!x2apic()) lapic[0xF0 / 4] |= 0x100;   /* in x2APIC mode main.c's apic_quiet turned it on */
    u32 me = apic_id();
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
