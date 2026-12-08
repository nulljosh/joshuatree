/* 15.9.0: every PC core awake, the i386 half of version 17's first step (arch/arm64/main.c smp_start did it for the Pi in
   8.2.0). The MADT (acpi_cpus) names each processor's local APIC; for every one but ours, smp_start copies
   smp_tramp.S to 0x8000, gives it a stack, and sends INIT, then two Startup IPIs with vector 8 through the local APIC.
   The core comes up in real mode, turns on protection and paging with the kernel's own page directory, and lands in
   ap_main, which marks it up and waits there for a share of smp_for's work (16.1.0, kernel/smpwork.h), on the kernel's own
   page directory: an item must not touch an app's memory. App threads on these cores are the next step of 17. tools/checks/i386-smp-check.py boots -smp 4 and -smp 1.
   ponytail: one INIT-SIPI-SIPI per core in turn, waits counted in 100 Hz ticks; parallel wake-up if boot time matters. */
#include "acpi.h"
#include "paging.h"
#include "serial.h"

#define MAX_CPUS 16
#define TRAMP 0x8000u
extern char smp_tramp_start[], smp_tramp_end[], smp_tramp_cr3[], smp_tramp_stack[], smp_tramp_entry[];
unsigned int ticks(void);   /* irq.c, 100 a second */

static volatile unsigned *lapic;
static unsigned char ap_id[MAX_CPUS];
static volatile int ap_up[MAX_CPUS];
static unsigned char ap_stack[MAX_CPUS][4096] __attribute__((aligned(16)));
static int cores = 1;
int smp_cores(void) { return cores; }
static int smp_count(void) { return cores; }
static void smp_wake(void);
#define SMP_PAUSE() __asm__ volatile ("pause")
#include "smpwork.h"

/* 16.1.0: a core waits for work with interrupts on only while it halts. smp_wake's IPI ends the hlt; the gate is a bare iret,
   and the loop tells the APIC once it is back. "sti; hlt" cannot be split, so a call that lands just before it still wakes it.
   Its own IDT, since the trampoline's GDT is not the kernel's: anything but the wake-up is a kernel bug, said once on the serial line. */
#define WAKE 0xF0
__asm__ (".text\nap_iret: iret\nap_bad: cld\n call ap_fault\n");
extern char ap_iret[], ap_bad[];
__attribute__((used)) static void ap_fault(void) { serial_puts("smp: a core faulted\n"); for (;;) __asm__ volatile ("cli; hlt"); }
static struct { unsigned short lo, sel; unsigned char zero, type; unsigned short hi; } ap_idt[256];
static void ap_gates(void) {   /* core 0, before the first core starts */
    for (int v = 0; v < 256; v++) {
        unsigned h = (unsigned)(v == WAKE || v == 0xFF ? ap_iret : ap_bad);
        ap_idt[v].lo = (unsigned short)h; ap_idt[v].sel = 0x08; ap_idt[v].zero = 0; ap_idt[v].type = 0x8E; ap_idt[v].hi = (unsigned short)(h >> 16);
    }
}

static void ap_main(void) {   /* on the new core, paging on, its own stack, interrupts off */
    unsigned id = lapic[0x20 / 4] >> 24;
    int me = 0;
    struct { unsigned short n; unsigned at; } __attribute__((packed)) idtr = { sizeof ap_idt - 1, (unsigned)ap_idt };
    __asm__ volatile ("lidt %0" :: "m"(idtr));
    lapic[0xF0 / 4] = 0x1FF;   /* this core's APIC on, spurious vector 0xFF */
    for (int i = 0; i < MAX_CPUS - 1; i++) if (ap_id[i] == id) { me = i + 1; ap_up[i] = 1; break; }
    for (;;) {
        while (me && smp_work(me)) { }
        __asm__ volatile ("sti; hlt; cli");
        lapic[0xB0 / 4] = 0;   /* end of interrupt */
    }
}
static void ipi(unsigned id, unsigned cmd) {
    lapic[0x310 / 4] = id << 24;
    lapic[0x300 / 4] = cmd;
    for (int t = 0; t < 1000000 && (lapic[0x300 / 4] & (1u << 12)); t++) __asm__ volatile ("pause");   /* delivery status */
}
static void smp_wake(void) { for (int k = 0; k < MAX_CPUS; k++) if (ap_up[k]) ipi(ap_id[k], 0x4000 | WAKE); }   /* fixed, edge */
static void wait_ticks(unsigned n) { unsigned t0 = ticks(); for (unsigned k = 0; ticks() - t0 < n && k < 50000000u; k++) __asm__ volatile ("pause"); }
static void dec(unsigned v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = (char)('0' + v % 10); while (v /= 10); serial_puts(b + i); }

void smp_start(void) {
    unsigned base = 0; unsigned char ids[MAX_CPUS];
    int n = acpi_cpus(&base, ids, MAX_CPUS);
    if (n < 2 || !base || !paging_map_region(base, 4096)) { serial_puts("smp: 1 core\n"); return; }
    lapic = (volatile unsigned *)base;
    lapic[0xF0 / 4] |= 0x100;   /* spurious vector register: the APIC on */
    unsigned me = lapic[0x20 / 4] >> 24, cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    ap_gates();
    unsigned char *t = (unsigned char *)TRAMP;
    for (char *p = smp_tramp_start; p < smp_tramp_end; p++) t[p - smp_tramp_start] = (unsigned char)*p;
    *(unsigned *)(t + (smp_tramp_cr3 - smp_tramp_start)) = cr3;
    *(unsigned *)(t + (smp_tramp_entry - smp_tramp_start)) = (unsigned)ap_main;
    for (int i = 0, k = 0; i < n; i++) {
        if (ids[i] == me) continue;
        ap_id[k] = ids[i]; ap_up[k] = 0;
        *(unsigned *)(t + (smp_tramp_stack - smp_tramp_start)) = (unsigned)&ap_stack[k][4096];
        __asm__ volatile ("" ::: "memory");
        ipi(ids[i], 0x4500);                              /* INIT, asserted */
        wait_ticks(1);
        ipi(ids[i], 0x4600 | (TRAMP >> 12));              /* Startup, twice, as the MP spec says */
        wait_ticks(1);
        if (!ap_up[k]) ipi(ids[i], 0x4600 | (TRAMP >> 12));
        for (unsigned t0 = ticks(); !ap_up[k] && ticks() - t0 < 20; ) __asm__ volatile ("pause");
        serial_puts("smp: core "); dec((unsigned)k + 1); serial_puts(", apic "); dec(ids[i]);
        serial_puts(ap_up[k] ? " up\n" : " did not answer\n");
        if (ap_up[k]) cores++;
        k++;
    }
    serial_puts("smp: "); dec((unsigned)cores); serial_puts(" cores\n");
    smp_test(serial_puts, dec);
}
