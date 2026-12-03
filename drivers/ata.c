/* ATA PIO, LBA28, primary bus, master drive only. ponytail: no IRQ (polls the
   BSY/DRQ status bits instead), no slave/secondary-bus support, no LBA48 for
   >128GB disks -- none of that exists yet to need handling. QEMU always
   attaches the boot disk as primary master, which is all this targets. */
#include "ata.h"
#include "blockdev.h"

typedef unsigned short u16;
typedef unsigned char u8;

static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u16 inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }

#define ATA_DATA        0x1F0
#define ATA_ERROR       0x1F1
#define ATA_SECCOUNT    0x1F2
#define ATA_LBA_LOW     0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HIGH    0x1F5
#define ATA_DRIVE_HEAD  0x1F6
#define ATA_STATUS      0x1F7
#define ATA_COMMAND     0x1F7

#define ATA_CMD_READ    0x20
#define ATA_CMD_WRITE   0x30

#define STATUS_ERR 0x01
#define STATUS_DRQ 0x08
#define STATUS_BSY 0x80
#define ATA_ALTSTATUS   0x3F6
#define ERROR_ABRT 0x04

/* 14.2.1: BSY first. Every wait polls the status port, the only clock this driver has with interrupts off (vfs.c's
   entry points run under irq_save). Until now one wait, `!BSY && DRQ` for at most 100000 polls, served three jobs:
   - after CACHE FLUSH, which never raises DRQ, so it always spun out its whole budget and gave up while a slow host
     flush (QEMU's fdatasync of the image, on a busy runner) was still BSY;
   - before the next command, which it never waited for at all: ATA, and QEMU's ide_exec_cmd, drop a command written
     while BSY, so the next sector read or write after such a flush timed out and failed;
   - a read the host served slowly, cut off at the same fixed count.
   ring3stress saw it as R3SYS.TXT short on read-back and missing from the root (CI run 46758385956). Now: wait for BSY
   to clear before a command, after it for DRQ (or the error), and after the flush for BSY to clear and no error. */
#define ATA_POLLS 20000000   /* status reads before a drive counts as gone: tens of seconds under QEMU, ATA allows 30 s */
static int wait_not_busy(void) {   /* 1 once BSY is clear; 0xFF is a floating bus, no drive at all, so it fails at once */
    for (int i = 0; i < ATA_POLLS; i++) { u8 s = inb(ATA_STATUS); if (s == 0xFF) return 0; if (!(s & STATUS_BSY)) return 1; }
    return 0;
}
/* 15.0.2: a real drive may not raise BSY for a new command at once. Wait the ATA 400 ns (four alternate status
   reads) after each command, and wait for DRQ or ERR, not just one read after BSY clears. QEMU sets BSY at once. */
static void delay400(void) { for (int i = 0; i < 4; i++) (void)inb(ATA_ALTSTATUS); }
static int wait_ready(void) {      /* 1 when the command finished without error and wants its data */
    delay400();
    int idle = 0;   /* 15.1.0: status 0x00 (no BSY, no DRDY) is QEMU's empty channel; give up after the old 100000-poll
                       budget instead of ATA_POLLS, which stalled every diskless boot (CI's -kernel runs) for seconds */
    for (int i = 0; i < ATA_POLLS; i++) {
        u8 s = inb(ATA_STATUS);
        if (s == 0xFF) return 0;
        if (s == 0x00) { if (++idle > 100000) return 0; continue; }
        if (s & STATUS_BSY) continue;
        if (s & STATUS_ERR) return 0;
        if (s & STATUS_DRQ) return 1;
    }
    return 0;
}

static void select_lba(unsigned int lba) {
    outb(ATA_DRIVE_HEAD, 0xE0 | ((lba >> 24) & 0x0F)); /* master, LBA mode */
    outb(ATA_SECCOUNT, 1);
    outb(ATA_LBA_LOW,  lba & 0xFF);
    outb(ATA_LBA_MID,  (lba >> 8) & 0xFF);
    outb(ATA_LBA_HIGH, (lba >> 16) & 0xFF);
}

int ata_read_sector(unsigned int lba, void *buf) {
    if (!wait_not_busy()) return 0;   /* a command written while BSY is dropped */
    select_lba(lba);
    outb(ATA_COMMAND, ATA_CMD_READ);
    if (!wait_ready()) return 0;
    u16 *p = (u16 *)buf;
    for (int i = 0; i < 256; i++) p[i] = inw(ATA_DATA);
    return 1;
}

int ata_write_sector(unsigned int lba, const void *buf) {
    if (!wait_not_busy()) return 0;
    select_lba(lba);
    outb(ATA_COMMAND, ATA_CMD_WRITE);
    if (!wait_ready()) return 0;
    const u16 *p = (const u16 *)buf;
    for (int i = 0; i < 256; i++) outw(ATA_DATA, p[i]);
    if (!wait_not_busy()) return 0;   /* the sector is taken */
    outb(ATA_COMMAND, 0xE7); /* CACHE FLUSH, so QEMU actually persists it */
    delay400();
    if (!wait_not_busy()) return 0;   /* it raises no DRQ: done is BSY clear */
    if (!(inb(ATA_STATUS) & STATUS_ERR)) return 1;
    return (inb(ATA_ERROR) & ERROR_ABRT) != 0;   /* a drive without CACHE FLUSH aborts it; the sector is still written */
}

/* v33 (0.33.0): ata's own functions already match struct blockdev_ops's
   signatures exactly, same "no adapter needed" shape as fat.c's own
   vfs_ops registration. */
static const struct blockdev_ops ata_blockdev_ops = { "ata", ata_read_sector, ata_write_sector };

void ata_blockdev_register(void) {
    blockdev_register("ata", &ata_blockdev_ops);
}
