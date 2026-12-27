/* M4 SD card: the Pi 4 reads the card it booted from. The slot is wired to EMMC2, the BCM2711's own SD Host Controller
   (spec 3.0) at 0xFE340000, on pins of its own: no GPIO setup here, and the Wi-Fi chip's host (the Arasan at 0xFE300000,
   wifi.c) is never touched. Shape from Circle's lib/sdcard/emmc.cpp and the SD Host Controller and SD Physical Layer specs.
   Bring-up: reset the host, bus power on at 3.3 V, the base clock from the firmware, 400 kHz, CMD0, CMD8 (a version 2
   card echoes 0x1AA), ACMD41 with HCS until the card is ready (its CCS bit then says SDHC or SDXC, block addressed),
   CMD2, CMD3, CMD9 (the size), CMD7, CMD16 512, then 25 MHz on a 1-bit bus. Reads are polled PIO, 32 bits at a time:
   CMD17 for one block, CMD18 with Auto CMD12 for more. Writes (2.57.0) are the same shape the other way: CMD24 for one
   block, CMD25 with Auto CMD12 for more, then a wait while the card is busy programming (transfer done, then CMD13
   until it is back in the transfer state). Every wait ends on the generic counter (never `ticks`), and any failure
   prints one `sd ...` line and returns, so the boot carries on.
   Then the MBR's first FAT partition is mounted through drivers/fat.c, the i386 kernel's own FAT code, which reads and
   writes through blockdev_read_sector and blockdev_write_sector below: sector numbers inside the partition, refused
   past its end, and a write never lands on its boot sectors. The OS's own files go in a JT folder (sd_write, sd_remove,
   sd_mkdir), and no name the firmware boots from is ever written. QEMU's raspi4b models EMMC2 at the same address;
   tools/checks/arm64-sd-check.py plugs a card into it. M3d: on QEMU's virt machine the four emmc_* calls go to the
   virtio disk instead, and everything from the partition up is the same code; the apps' file calls (ufile.c) root
   their paths in JT/ through sd_enter_jt. */
#include "emmc.h"
#include "../../drivers/fat.h"
struct vfs_ops;
void vfs_register(const char *name, const struct vfs_ops *ops) { (void)name; (void)ops; }   /* fat_vfs_register's call: ARM has no VFS yet, cmd.c calls fat_* itself */
void kputs(const char *s); void kdec(unsigned v); void kx(unsigned v);
static unsigned long blocks;   /* the card's size in 512-byte blocks */
#ifdef PI_BUILD
#define R32(a) (*(volatile unsigned *)(unsigned long)(a))
unsigned mbox_clock_rate(unsigned id);   /* main.c: a firmware clock's rate in Hz, 0 when the firmware does not answer */
#define EMMC 0xFE340000UL
#define BLK     0x04   /* block size (11:0) and count (31:16) */
#define ARG     0x08
#define CMDTM   0x0C   /* transfer mode (15:0) and command (31:16): one 32-bit store sends the command */
#define RESP    0x10   /* four words */
#define DATA    0x20
#define STATE   0x24   /* bit 0 command inhibit, bit 1 data inhibit */
#define CTL0    0x28   /* host control (bus width, speed) and power: bit 8 on, 11:9 the voltage, 7 is 3.3 V */
#define CTL1    0x2C   /* clock (15:0), data timeout (19:16), software resets (26:24) */
#define INT     0x30   /* bit 0 command done, 1 transfer done, 4 write ready, 5 read ready, 15 any error */
#define INTMASK 0x34
#define INTEN   0x38
#define CTL2    0x3C
/* Response types, the command half of CMDTM: bits 17:16 the length, 19 check the CRC, 20 check the index, 21 data. */
#define RNONE 0
#define R1    0x1A0000u   /* 48 bits, CRC and index checked: R1, R6, R7 */
#define R1B   0x1B0000u   /* R1 with busy on DAT0 */
#define R2    0x090000u   /* 136 bits, CRC checked: the CID and CSD */
#define R3    0x020000u   /* 48 bits, nothing checked: ACMD41's OCR */
#define DAT   0x200000u
#define TM_READ  0x10u
#define TM_MULTI 0x26u    /* multi-block, Auto CMD12, block count on */

static unsigned long now(void) { unsigned long t; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(t)); return t; }
static unsigned long ms(unsigned n) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return (f ? f : 54000000) / 1000 * n; }
static void mdelay(unsigned n) { unsigned long t0 = now(), d = ms(n); while (now() - t0 < d) {} }
static int wait_clear(unsigned reg, unsigned bits, unsigned n) {   /* 1 once `bits` of `reg` read 0, within n ms */
    unsigned long t0 = now(), d = ms(n);
    while (R32(EMMC + reg) & bits) if (now() - t0 > d) return 0;
    return 1;
}
static unsigned last_int;   /* INT when the last wait gave up on an error bit; 0 for a timeout */
static int wait_int(unsigned mask, unsigned n) {   /* 1 when a bit of `mask` fired with no error, within n ms */
    unsigned long t0 = now(), d = ms(n);
    for (;;) {
        unsigned s = R32(EMMC + INT);
        if (s & 0x8000) { last_int = s; R32(EMMC + INT) = s; return 0; }
        if (s & mask) { R32(EMMC + INT) = s & mask; return 1; }
        if (now() - t0 > d) return 0;
    }
}
static void reset_line(unsigned bit) {   /* SRST_CMD (bit 25) or SRST_DAT (bit 26), one at a time */
    R32(EMMC + CTL1) = (R32(EMMC + CTL1) & 0x00FFFFFFu) | bit;
    wait_clear(CTL1, bit, 100);
}
static void recover(void) { R32(EMMC + INT) = 0xFFFFFFFFu; reset_line(1u << 25); reset_line(1u << 26); }
static unsigned resp[4];
static int cmd(unsigned idx, unsigned arg, unsigned type, unsigned mode) {
    last_int = 0;
    if (!wait_clear(STATE, (type & DAT) || type == R1B ? 3 : 1, 100)) return 0;
    R32(EMMC + INT) = 0xFFFFFFFFu;
    R32(EMMC + ARG) = arg;
    R32(EMMC + CMDTM) = idx << 24 | type | mode;
    if (!wait_int(1, 100) || (type == R1B && !wait_int(2, 500))) { recover(); return 0; }
    for (unsigned i = 0; i < 4; i++) resp[i] = R32(EMMC + RESP + 4 * i);
    return 1;
}
static unsigned base_hz;
static int set_clock(unsigned hz) {   /* the spec 3.0 10-bit divider: base / (2 * N), N = 0 is the base itself */
    unsigned n = base_hz <= hz ? 0 : (base_hz + 2 * hz - 1) / (2 * hz);
    if (n > 0x3FF) n = 0x3FF;
    if (!wait_clear(STATE, 3, 100)) return 0;
    R32(EMMC + CTL1) = R32(EMMC + CTL1) & ~4u;                              /* SD clock off while it changes */
    R32(EMMC + CTL1) = 1 | (n & 0xFF) << 8 | (n >> 8) << 6 | 0xEu << 16;    /* internal clock on, the divider, data timeout 2^27 */
    unsigned long t0 = now(), d = ms(100);
    while (!(R32(EMMC + CTL1) & 2)) if (now() - t0 > d) return 0;           /* internal clock stable */
    R32(EMMC + CTL1) = R32(EMMC + CTL1) | 4;                                /* SD clock on */
    mdelay(2);
    return 1;
}
static unsigned rca, ready, sdhc;
static int fail(const char *step) {
    kputs("sd FAIL "); kputs(step);
    if (last_int) { kputs(" int "); kx(last_int); }
    kputs("\n");
    return 0;
}
int emmc_init(void) {
    ready = 0; blocks = 0;
    R32(EMMC + CTL0) = 0xF00;                    /* bus power on at 3.3 V before the reset, as Circle does on the Pi 4 */
    mdelay(3);
    R32(EMMC + CTL1) = 1u << 24;                 /* reset the whole host, clocks off */
    if (!wait_clear(CTL1, 7u << 24, 100)) return fail("reset");
    R32(EMMC + CTL0) = 0xF00;                    /* the reset took the power off: on again, 1-bit bus, default speed */
    R32(EMMC + CTL2) = 0;
    base_hz = mbox_clock_rate(12);               /* the firmware's EMMC2 clock (id 12) */
    if (!base_hz) base_hz = 250000000;           /* no answer: assume a fast base, so the card runs slow rather than too fast */
    if (!set_clock(400000)) return fail("clock");
    R32(EMMC + INTEN) = 0;                       /* polled: nothing goes to the interrupt controller */
    R32(EMMC + INTMASK) = 0xFFFFFFFFu;           /* every status bit latches in INT */
    R32(EMMC + INT) = 0xFFFFFFFFu;
    if (!cmd(0, 0, RNONE, 0)) return fail("cmd0");
    int v2 = cmd(8, 0x1AA, R1, 0);               /* SEND_IF_COND, 2.7 to 3.6 V, pattern 0xAA; no answer means a version 1 card */
    if (v2 && (resp[0] & 0xFFF) != 0x1AA) return fail("cmd8");
    unsigned long t0 = now(), d = ms(1000);
    for (unsigned tries = 0;; tries++) {         /* ACMD41 until the card says it has powered up (bit 31) */
        if (!cmd(55, 0, R1, 0) || !cmd(41, 0x00FF8000u | (v2 ? 1u << 30 : 0), R3, 0)) {
            if (!tries) { kputs("sd no card\n"); return 0; }   /* nothing answered at all: no card in the slot */
            return fail("acmd41");
        }
        if (resp[0] >> 31) break;
        if (now() - t0 > d) return fail("acmd41 busy");
        mdelay(10);
    }
    sdhc = v2 && (resp[0] >> 30 & 1);
    if (!cmd(2, 0, R2, 0)) return fail("cmd2");
    if (!cmd(3, 0, R1, 0)) return fail("cmd3");
    rca = resp[0] >> 16;
    if (!cmd(9, rca << 16, R2, 0)) return fail("cmd9");
    if ((resp[3] >> 22 & 3) == 1) blocks = ((unsigned long)(resp[1] >> 8 & 0x3FFFFF) + 1) * 1024;   /* CSD 2.0: (C_SIZE + 1) x 512 KB */
    else {                                                                                       /* CSD 1.0 */
        unsigned c = resp[1] >> 22 | (resp[2] & 3) << 10, m = resp[1] >> 7 & 7, bl = resp[2] >> 8 & 15;
        blocks = (unsigned long)(c + 1) << (m + 2) << bl >> 9;
    }
    if (!cmd(7, rca << 16, R1B, 0)) return fail("cmd7");
    if (!cmd(16, 512, R1, 0)) return fail("cmd16");
    if (!set_clock(25000000)) return fail("clock 25 MHz");
    ready = 1;
    kputs("sd card "); kputs(sdhc ? "sdhc " : "sdsc "); kdec((unsigned)(blocks / 2048));
    kputs(" MB, base clock "); kdec(base_hz / 1000000); kputs(" MHz\n");
    return 1;
}
unsigned long emmc_blocks(void) { return blocks; }
int emmc_read(unsigned lba, unsigned count, void *buf) {
    unsigned char *p = buf;
    if (!ready || !count || count > 0xFFFF) return 0;
    if (lba >= blocks || count > blocks - lba) { kputs("sd refused block "); kdec(lba); kputs(", past the end of the card\n"); return 0; }
    R32(EMMC + BLK) = count << 16 | 512;
    if (!cmd(count > 1 ? 18 : 17, sdhc ? lba : lba * 512, R1 | DAT, TM_READ | (count > 1 ? TM_MULTI : 0))) goto bad;
    for (unsigned b = 0; b < count; b++, p += 512) {
        if (!wait_int(0x20, 200)) goto bad;      /* read ready: one block sits in the buffer */
        for (unsigned i = 0; i < 512; i += 4) {   /* byte stores: the caller's buffer may be unaligned */
            unsigned w = R32(EMMC + DATA);
            p[i] = (unsigned char)w; p[i + 1] = (unsigned char)(w >> 8); p[i + 2] = (unsigned char)(w >> 16); p[i + 3] = (unsigned char)(w >> 24);
        }
    }
    if (wait_int(2, 200)) return 1;              /* transfer done, after the Auto CMD12 on a CMD18 */
bad:
    recover();
    kputs("sd FAIL read block "); kdec(lba);
    if (last_int) { kputs(" int "); kx(last_int); }
    kputs("\n");
    return 0;
}
int emmc_write(unsigned lba, unsigned count, const void *buf) {
    const unsigned char *p = buf;
    if (!ready || !count || count > 0xFFFF) return 0;
    if (lba >= blocks || count > blocks - lba) { kputs("sd refused write to block "); kdec(lba); kputs(", past the end of the card\n"); return 0; }
    R32(EMMC + BLK) = count << 16 | 512;
    if (!cmd(count > 1 ? 25 : 24, sdhc ? lba : lba * 512, R1 | DAT, count > 1 ? TM_MULTI : 0)) goto bad;
    for (unsigned b = 0; b < count; b++, p += 512) {
        if (!wait_int(0x10, 500)) goto bad;      /* write ready: room in the buffer for one block */
        for (unsigned i = 0; i < 512; i += 4)     /* byte loads: the caller's buffer may be unaligned */
            R32(EMMC + DATA) = p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (unsigned)p[i + 3] << 24;
    }
    if (!wait_int(2, 1000)) goto bad;            /* transfer done: the host saw the card let go of DAT0 (and sent the CMD12 on a CMD25) */
    unsigned long t0 = now(), d = ms(1000);
    for (;;) {                                   /* CMD13 until the card is back in the transfer state, done programming */
        if (!cmd(13, rca << 16, R1, 0)) goto bad;
        if (resp[0] & 0xFDF80000u) { last_int = 0; kputs("sd FAIL write status "); kx(resp[0]); kputs("\n"); return 0; }
        if ((resp[0] >> 9 & 15) == 4 && resp[0] & 0x100) return 1;
        if (now() - t0 > d) goto bad;
    }
bad:
    recover();
    kputs("sd FAIL write block "); kdec(lba);
    if (last_int) { kputs(" int "); kx(last_int); }
    kputs("\n");
    return 0;
}

#else
/* M3d: QEMU's virt machine has no SD host. Its card is the virtio disk (main.c's blk_*), with the same MBR and FAT
   partition a Pi card has, so everything from here down (the partition bounds, the boot files never written, JT/) is
   the code the Pi runs. With no disk every call answers 0 and nothing is printed. */
int vblk_ready(void); unsigned long vblk_sectors(void); int vblk_rw(unsigned long sector, void *buf, int write);   /* main.c */
int emmc_init(void) {
    blocks = vblk_ready() ? vblk_sectors() : 0;
    if (!blocks) return 0;
    kputs("sd virtio disk "); kdec((unsigned)(blocks / 2048)); kputs(" MB\n");
    return 1;
}
unsigned long emmc_blocks(void) { return blocks; }
static int vblk_span(unsigned lba, unsigned count, unsigned char *p, int write) {
    if (!blocks || !count) return 0;
    if (lba >= blocks || count > blocks - lba) { kputs("sd refused block "); kdec(lba); kputs(", past the end of the card\n"); return 0; }
    for (unsigned b = 0; b < count; b++)
        if (!vblk_rw(lba + b, p + 512UL * b, write)) { kputs(write ? "sd FAIL write block " : "sd FAIL read block "); kdec(lba + b); kputs("\n"); return 0; }
    return 1;
}
int emmc_read(unsigned lba, unsigned count, void *buf) { return vblk_span(lba, count, buf, 0); }
int emmc_write(unsigned lba, unsigned count, const void *buf) { return vblk_span(lba, count, (unsigned char *)buf, 1); }
#endif

/* ---- 8.9.0: which disk fat.c reads. The card, except inside stick_begin and stick_end, when it is a USB stick
   (xhci.c's mass storage). The Terminal's `stick` commands switch, do their work and switch back in one go, so nothing
   else in the kernel ever writes while the stick is the disk. ---- */
static int src_usb;
unsigned long usb_disk_blocks(void); int usb_disk_read(unsigned lba, unsigned count, void *buf); int usb_disk_write(unsigned lba, unsigned count, const void *buf);
static int dev_read(unsigned lba, unsigned count, void *buf) { return src_usb ? usb_disk_read(lba, count, buf) : emmc_read(lba, count, buf); }
static int dev_write(unsigned lba, unsigned count, const void *buf) { return src_usb ? usb_disk_write(lba, count, buf) : emmc_write(lba, count, buf); }

/* ---- The FAT partition, as drivers/fat.c's block device ---- */
static unsigned part_start, part_blocks;   /* in card blocks */
static unsigned part_reserved, part_fsinfo;   /* the boot sectors fat.c never writes, and the one it may (FAT32's FSInfo) */
static int mounted;
/* 8.8.0: a block cache. fat.c reads the same FAT and folder sectors over and over (every open walks the path, every
   cluster step reads the table), and a card read is the slow part. 128 sectors (64 KiB) are kept, the least recently used
   one replaced. It is write-through: a write goes to the card first and only then into the cache, so the order 4.13.0's
   crash safety rests on (data, then the one folder sector that flips the entry, then the frees) is the card's order still,
   and a pulled plug loses nothing the cache held. sd_mount empties it, since the card may have changed. Only fat.c's
   sectors go through it; boot.c's raw sdtest writes past the partition's end, outside it. `disk` in the Terminal counts. */
#define BC_N 128
static struct { unsigned lba, used; int ok; unsigned char d[512]; } bc[BC_N];
static unsigned bc_clock, bc_hits, bc_reads, bc_writes;
static int bc_find(unsigned lba) { for (int i = 0; i < BC_N; i++) if (bc[i].ok && bc[i].lba == lba) return i; return -1; }
static int bc_slot(void) { int k = 0; for (int i = 0; i < BC_N; i++) { if (!bc[i].ok) return i; if (bc[i].used < bc[k].used) k = i; } return k; }
static void bc_put(unsigned lba, const unsigned char *d) {
    int i = bc_find(lba); if (i < 0) i = bc_slot();
    bc[i].lba = lba; bc[i].ok = 1; bc[i].used = ++bc_clock;
    for (int k = 0; k < 512; k++) bc[i].d[k] = d[k];
}
void disk_cache_stats(unsigned *hits, unsigned *reads, unsigned *writes) { *hits = bc_hits; *reads = bc_reads; *writes = bc_writes; }
int blockdev_read_sector(unsigned int lba, void *buf) {   /* fat.c's only way to the card: sector numbers inside the partition */
    if (lba >= part_blocks) { kputs("sd refused block "); kdec(lba); kputs(", past the end of the partition\n"); return 0; }
    unsigned char *o = buf;
    int i = bc_find(lba);
    if (i >= 0) { bc[i].used = ++bc_clock; for (int k = 0; k < 512; k++) o[k] = bc[i].d[k]; bc_hits++; return 1; }
    bc_reads++;
    if (!dev_read(part_start + lba, 1, buf)) return 0;
    bc_put(lba, o);
    return 1;
}
int sd_read_run(unsigned lba, unsigned count, void *buf) {   /* the cache is written through, so the card is never behind it */
    return count && lba < part_blocks && count <= part_blocks - lba && dev_read(part_start + lba, count, buf);
}
int sd_write_run(unsigned lba, unsigned count, const void *buf) {   /* a file's own sectors, as fat_extent gave them: never the boot sectors or the FAT */
    if (!count || lba < part_reserved || lba >= part_blocks || count > part_blocks - lba) return 0;
    for (int i = 0; i < BC_N; i++) if (bc[i].ok && bc[i].lba - lba < count) bc[i].ok = 0;
    return dev_write(part_start + lba, count, buf);
}
int blockdev_write_sector(unsigned int lba, const void *buf) {   /* the same bound, and never the boot sector or its backup */
    if (lba >= part_blocks || (lba < part_reserved && lba != part_fsinfo)) {
        kputs("sd refused write to block "); kdec(lba); kputs(lba >= part_blocks ? ", past the end of the partition\n" : ", a boot sector\n");
        return 0;
    }
    bc_writes++;
    int i = bc_find(lba);
    if (i >= 0) bc[i].ok = 0;   /* whatever happens on the card, the cache never holds a sector it did not take */
    if (!dev_write(part_start + lba, 1, buf)) return 0;
    bc_put(lba, buf);
    return 1;
}
static unsigned rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
/* ---- exFAT, as an external SSD usually comes from the shop: read only, the root folder only, and only on a USB drive.
   The boot sector gives the FAT, the cluster heap and the root folder's first cluster. A file is a run of 32-byte
   entries: 0x85 (attributes, how many follow), 0xC0 (first cluster, sizes, whether its clusters are one after another)
   and 0xC1 (15 UTF-16 characters of the name each). Microsoft's "exFAT file system specification", sections 3, 6, 7.
   ponytail: ASCII names (others show as ?), no folders, no checksums, the first FAT; writing is not attempted. ---- */
static int lc(int c);
static struct { unsigned at, fat, heap, count, root, shift; } ex;   /* at: the volume's first block; shift: log2 of blocks a cluster */
struct exfile { unsigned first, attr, contig; unsigned long size, valid; };
static unsigned long rd64(const unsigned char *p) { return rd32(p) | (unsigned long)rd32(p + 4) << 32; }
static int ex_at(unsigned at) {   /* 1, and ex filled in, when an exFAT volume starts at block at */
    static unsigned char b[512];
    static const char sig[8] = { 'E', 'X', 'F', 'A', 'T', ' ', ' ', ' ' };
    unsigned long nb = usb_disk_blocks();
    if (at >= nb || !dev_read(at, 1, b) || b[510] != 0x55 || b[511] != 0xAA) return 0;
    for (unsigned i = 0; i < 8; i++) if (b[3 + i] != sig[i]) return 0;
    unsigned long size = rd64(b + 72);
    unsigned fat = rd32(b + 80), heap = rd32(b + 88), count = rd32(b + 92), shift = b[109];
    if (b[108] != 9 || shift > 16 || !count || size > nb - at) return 0;   /* 512-byte sectors, and inside the disk */
    if (heap + ((unsigned long)count << shift) > size || fat + (count + 129UL) / 128 > size) return 0;
    ex.at = at; ex.fat = fat; ex.heap = heap; ex.count = count; ex.root = rd32(b + 96); ex.shift = shift;
    return 1;
}
static int ex_ok(unsigned c) { return c >= 2 && c - 2 < ex.count; }
static unsigned ex_block(unsigned c) { return ex.at + ex.heap + ((c - 2) << ex.shift); }
static unsigned ex_next(unsigned c) {   /* the FAT's entry for cluster c; 0 (never a cluster) when it cannot be read */
    static unsigned char s[512];
    return dev_read(ex.at + ex.fat + c / 128, 1, s) ? rd32(s + 4 * (c % 128)) : 0;
}
/* The root folder, a file at a time: with cb, every one is listed; with want, the one of that name fills f and 1 comes back. */
static int ex_walk(const char *want, struct exfile *f, void (*cb)(const char *, unsigned, int)) {
    static unsigned char s[512];
    static char name[256];
    static struct exfile e;
    unsigned left = 0, len = 0, k = 0, stream = 0, seen = 0;
    for (unsigned c = ex.root; ex_ok(c); c = ex_next(c)) {
        for (unsigned i = 0; i < 1u << ex.shift; i++) {
            if (seen++ >= 524288 || !dev_read(ex_block(c) + i, 1, s)) return 0;   /* 256 MB, the most a folder may be */
            for (unsigned j = 0; j < 512; j += 32) {
                const unsigned char *d = s + j;
                if (!d[0]) return 0;   /* the end of the folder */
                if (d[0] == 0x85) { left = d[1]; e.attr = d[4]; len = k = stream = 0; continue; }
                if (!left) continue;
                if ((d[0] & 0xC0) != 0xC0) { left = 0; continue; }   /* not a secondary entry in use: the set is broken */
                if (d[0] == 0xC0) {
                    stream = 1; e.contig = d[1] & 2; len = d[3];
                    e.valid = rd64(d + 8); e.first = rd32(d + 20); e.size = rd64(d + 24);
                } else if (d[0] == 0xC1) {
                    for (unsigned t = 0; t < 15 && k < len; t++) {
                        unsigned u = d[2 + 2 * t] | d[3 + 2 * t] << 8;
                        name[k++] = u >= 32 && u < 127 ? (char)u : '?';
                    }
                }
                if (--left || !stream || !len || k < len) continue;
                name[k] = 0;
                if (cb) cb(name, e.size > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned)e.size, (e.attr & 0x10) != 0);
                if (want) {
                    unsigned m = 0;
                    while (name[m] && lc(name[m]) == lc(want[m])) m++;
                    if (!name[m] && !want[m]) { *f = e; return 1; }
                }
            }
        }
    }
    return 0;
}
static int ex_read(const char *name, unsigned char *out, unsigned max) {   /* as fat_read_file: the bytes read, or -1 */
    static unsigned char s[512];
    struct exfile f;
    if (!ex_walk(name, &f, 0) || (f.attr & 0x10)) return -1;
    unsigned want = f.size < max ? (unsigned)f.size : max, got = 0, c = f.first;
    while (got < want) {
        if (!ex_ok(c)) return -1;
        for (unsigned i = 0; i < 1u << ex.shift && got < want; i++) {
            if (got < f.valid && !dev_read(ex_block(c) + i, 1, s)) return -1;
            for (unsigned k = 0; k < 512 && got < want; k++, got++) out[got] = got < f.valid ? s[k] : 0;   /* past the valid length a file reads as zeros */
        }
        if (got < want) c = f.contig ? c + 1 : ex_next(c);
    }
    return (int)got;
}
/* 18.x: a GPT disk, as an external SSD usually is. Its MBR has one 0xEE entry; block 1 is the GPT header and the entries
   follow it, 128 bytes each. A Microsoft basic data partition is the type a Mac's MS-DOS FAT gets, and exFAT and NTFS
   get it too, so the first one whose boot sector reads as FAT is taken (512 bytes a sector and at least one FAT; exFAT and
   NTFS leave those zero). Sets *start and *size in blocks and returns 1, or 0 when there is none. b is 1024 bytes.
   With exfat set it takes the first one that is exFAT instead (ex_at fills ex). */
static int gpt_fat(unsigned char *b, unsigned *start, unsigned *size, int exfat) {
    static const unsigned char basic[16] = { 0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44, 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7 };
    static const unsigned char sig[8] = { 'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T' };
    if (!dev_read(1, 1, b)) return 0;
    for (unsigned i = 0; i < 8; i++) if (b[i] != sig[i]) return 0;
    unsigned ent = rd32(b + 72), n = rd32(b + 80), esz = rd32(b + 84);
    if (esz != 128 || !n || ent < 2) return 0;
    if (n > 128) n = 128;
    for (unsigned s = 0; s * 4 < n; s++) {   /* four entries to a block */
        if (!dev_read(ent + s, 1, b)) return 0;
        for (unsigned j = 0; j < 4 && s * 4 + j < n; j++) {
            const unsigned char *e = b + 128 * j;
            unsigned first = rd32(e + 32), last = rd32(e + 40);
            int isbasic = 1;
            for (unsigned k = 0; k < 16; k++) if (e[k] != basic[k]) isbasic = 0;
            if (isbasic && first && last >= first && !rd32(e + 36) && !rd32(e + 44) && (exfat ? ex_at(first)
                : dev_read(first, 1, b + 512) && !b[512 + 11] && b[512 + 12] == 2 && b[512 + 16])) { *start = first; *size = last - first + 1; return 1; }
        }
    }
    return 0;
}
int sd_mount(void) {
    static unsigned char b[1024];
    mounted = 0; part_blocks = 0; part_reserved = 0xFFFFFFFFu;
    for (int i = 0; i < BC_N; i++) bc[i].ok = 0;   /* 8.8.0: a new mount, perhaps a new card: nothing cached is trusted */
    if (src_usb ? !usb_disk_blocks() : !emmc_init()) return 0;
    unsigned long nb = src_usb ? usb_disk_blocks() : blocks;   /* the disk's size in 512-byte blocks */
    if (!dev_read(0, 1, b)) return 0;
    const char *who = src_usb ? "usb disk " : "sd ";
    if (b[510] != 0x55 || b[511] != 0xAA) { kputs(who); kputs("no partition table\n"); return 0; }
    unsigned start = 0, size = 0;
    for (unsigned i = 0; i < 4 && !size; i++) {   /* the first FAT partition: 0x0B and 0x0C are FAT32, 0x04, 0x06 and 0x0E FAT16 */
        const unsigned char *e = b + 446 + 16 * i;
        if (e[4] == 0x0B || e[4] == 0x0C || e[4] == 0x04 || e[4] == 0x06 || e[4] == 0x0E) { start = rd32(e + 8); size = rd32(e + 12); }
    }
    if (!size && src_usb) for (unsigned i = 0; i < 4; i++) if (b[446 + 16 * i + 4] == 0xEE) { gpt_fat(b, &start, &size, 0); break; }   /* a GPT USB disk (an SSD); the card stays MBR-only */
    if (!size) { if (!src_usb) kputs("sd no FAT partition\n"); return 0; }   /* a USB drive may still be exFAT: stick_begin looks */
    if (start >= nb || size > nb - start) { kputs(who); kputs("FAIL partition runs past the disk\n"); return 0; }
    if (!dev_read(start, 2, b)) return 0;        /* its boot sector and the block after it in one CMD18 */
    if (b[510] != 0x55 || b[511] != 0xAA) { kputs("sd FAIL boot sector\n"); return 0; }
    int f32 = !(b[22] | b[23]);
    if (f32 && b[48] == 1 && !b[49] && rd32(b + 512) != 0x41615252) { kputs("sd FAIL second block of a CMD18 (no FSInfo)\n"); return 0; }
    part_start = start; part_blocks = size;
    part_reserved = b[14] | b[15] << 8;
    part_fsinfo = f32 ? (unsigned)(b[48] | b[49] << 8) : 0xFFFFFFFFu;
    if (!part_fsinfo) part_fsinfo = 0xFFFFFFFFu;  /* sector 0 is the boot sector, never FSInfo */
    if (!fat_mount()) { part_blocks = 0; kputs("sd FAIL fat mount\n"); return 0; }
    mounted = 1;
    kputs(who); kputs(f32 ? "fat32" : "fat16"); kputs(" partition at block "); kdec(start);
    kputs(", "); kdec(size / 2048); kputs(src_usb ? " MB\n" : " MB, writes go in JT/\n");
    return 1;
}
int sd_ready(void) { return mounted; }
static int ex_mount(void) {   /* the drive's first exFAT volume: the whole disk, an MBR partition (type 0x07) or a GPT one */
    static unsigned char m[512], g[1024];
    unsigned start, size;
    if (ex_at(0)) return 1;
    if (!dev_read(0, 1, m) || m[510] != 0x55 || m[511] != 0xAA) return 0;
    for (unsigned i = 0; i < 4; i++) {
        const unsigned char *e = m + 446 + 16 * i;
        if (e[4] == 0x07 && ex_at(rd32(e + 8))) return 1;
        if (e[4] == 0xEE) return gpt_fat(g, &start, &size, 1);
    }
    return 0;
}
static int stick_exfat;   /* between stick_begin and stick_end: the drive is exFAT, so fat.c is not on it */
int stick_begin(void) {   /* the USB drive's first FAT partition (fat.c, at its root), else its first exFAT one; 0 with neither */
    if (!usb_disk_blocks()) return 0;
    src_usb = 1; stick_exfat = 0;
    if (sd_mount()) return 1;
    if (ex_mount()) { stick_exfat = 1; kputs("usb disk exfat at block "); kdec(ex.at); kputs(", read only\n"); return 1; }
    src_usb = 0; sd_mount();
    return 0;
}
void stick_list(void (*cb)(const char *name, unsigned size, int is_dir)) { if (stick_exfat) ex_walk(0, 0, cb); else fat_list(cb); }
int stick_read(const char *name, void *buf, unsigned max) { return stick_exfat ? ex_read(name, buf, max) : fat_read_file(name, buf, max); }
void stick_end(void) { src_usb = 0; sd_mount(); }   /* back to the card, mounted afresh */

/* ---- The OS's own files: JT/NAME, never a file the firmware needs ---- */
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int match(const char *p, const char *s) {   /* p may hold one '*', any run of characters; case does not matter */
    for (; *p && *p != '*'; p++, s++) if (lc(*p) != lc(*s)) return 0;
    if (!*p) return !*s;
    unsigned np = 0, ns = 0;
    while (p[1 + np]) np++;
    while (s[ns]) ns++;
    return ns >= np && match(p + 1, s + ns - np);
}
static const char *const boot_files[] = { "bootcode.bin", "start*.elf", "fixup*.dat", "*.dtb", "config.txt", "cmdline.txt",
                                          "kernel*.img", "armstub*", "overlays" };
static int sd_name_ok(const char *name) {   /* 1 for an 8.3 name that is not a boot file; else one `sd refused` line */
    unsigned base = 0, ext = 0, dot = 0;
    for (const char *c = name; *c; c++) {
        int ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-' || *c == '~';
        if (*c == '.' && !dot) dot = 1;
        else if (!ok) { base = 99; break; }
        else if (dot) ext++;
        else base++;
    }
    if (!base || base > 8 || ext > 3 || (dot && !ext)) { kputs("sd refused "); kputs(name); kputs(", not an 8.3 name\n"); return 0; }
    for (unsigned i = 0; i < sizeof boot_files / sizeof boot_files[0]; i++)
        if (match(boot_files[i], name)) { kputs("sd refused "); kputs(name); kputs(", the firmware boots from it\n"); return 0; }
    return 1;
}
static int jt_open(int make) {   /* into JT/, made on the first write; fat.c works on its current directory */
    if (fat_chdir("JT")) return 1;
    return make && fat_mkdir("JT") && fat_chdir("JT");
}
int sd_enter_jt(int make) { return mounted && jt_open(make); }
int sd_write(const char *name, const void *data, unsigned len) {
    if (!mounted) return 0;
    if (!sd_name_ok(name)) return -1;
    if (!jt_open(1)) return 0;
    int ok = fat_replace_file(name, data, len);   /* creates it too */
    fat_chdir("..");
    return ok;
}
int sd_remove(const char *name) {
    if (!mounted) return 0;
    if (!sd_name_ok(name)) return -1;
    if (!jt_open(0)) return 0;
    int ok = fat_delete(name);
    fat_chdir("..");
    return ok;
}
int sd_mkdir(const char *name) {
    if (!mounted) return 0;
    if (!sd_name_ok(name)) return -1;
    if (!jt_open(1)) return 0;
    int ok = fat_mkdir(name);
    fat_chdir("..");
    return ok;
}
