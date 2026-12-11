/* Intel 8254x (e1000) wired Ethernet for PCs (21.2.0), polled like rtl8139.c and ne2k.c: the card most PC boards and
   every hypervisor offer (QEMU's -net nic,model=e1000 is the 82540EM). Registers are BAR0's memory window, mapped with
   paging_map_region (QEMU's I/O BAR is a stub that reads 0, so IOADDR/IODATA is no use); descriptors and buffers are kernel .bss, handed to the card as physical
   addresses (the low 4 MiB is mapped twice, see rtl8139.c). 8 receive and 8 transmit descriptors (a ring is a multiple of
   128 bytes), legacy format, 2 KiB buffers, one for sending since each send waits; the card strips the CRC. Small, as
   .bss sits close under the ring-3 window (bss-margin-check.py). Checked by e1000-check.py: 72 ring-3 GETs through it. */
#include "e1000.h"
#include "pci.h"
#include "../kernel/paging.h"

typedef unsigned int   u32;
typedef unsigned short u16;
typedef unsigned char  u8;
typedef unsigned long long u64;


#define KVIRT_TO_PHYS(addr) ((u32)(addr) - 0xC0000000)

#define CTRL  0x0000
#define STATUS 0x0008
#define EERD  0x0014
#define IMC   0x00D8
#define RCTL  0x0100
#define TCTL  0x0400
#define TIPG  0x0410
#define RDBAL 0x2800
#define RDBAH 0x2804
#define RDLEN 0x2808
#define RDH   0x2810
#define RDT   0x2818
#define TDBAL 0x3800
#define TDBAH 0x3804
#define TDLEN 0x3808
#define TDH   0x3810
#define TDT   0x3818
#define MTA   0x5200
#define RAL0  0x5400
#define RAH0  0x5404

#define NRX 16  /* 22.1.0: 16 (8 before), room for a burst from QEMU's user network */
#define NTX 8   /* the ring must be a multiple of 128 bytes: 8 descriptors */
#define BUF 2048

struct rxd { volatile u64 addr; volatile u16 len, csum; volatile u8 status, errors; volatile u16 special; };
struct txd { volatile u64 addr; volatile u16 len; volatile u8 cso, cmd, status, css; volatile u16 special; };
static struct rxd rx[NRX] __attribute__((aligned(128)));
static struct txd tx[NTX] __attribute__((aligned(128)));
static u8 rxbuf[NRX][BUF] __attribute__((aligned(16)));
static u8 txbuf[BUF] __attribute__((aligned(16)));   /* one buffer: a send waits until the card is done with it */
static volatile u32 *io;   /* BAR0, identity-mapped */
static unsigned rx_cur, tx_cur;
static u8 mac[6];

static void wr(u32 reg, u32 v) { io[reg / 4] = v; }
static u32 rd(u32 reg) { return io[reg / 4]; }

static const u16 ids[] = { 0x100E, 0x100F, 0x1004, 0x100C, 0x1015, 0x1026, 0x1076, 0x107C };   /* 82540EM (QEMU), 82545EM, 82543GC, 82544GC, 82540EM LOM, 82545GM, 82541GI, 82541PI */

int e1000_init(void) {
    /* 22.1.0: once. net_init runs before every fetch, and a second reset here wrote RCTL again, after which QEMU's e1000
       takes no frame for 1000 ms (its flush_queue_timer): every GET waited a second, and a reset mid-burst lost frames
       (one GET in 72 came back -EIO in CI). The card keeps its rings; later calls only report it is there. */
    if (io) return 1;
    struct pci_device dev; int found = 0;
    for (unsigned i = 0; i < sizeof ids / sizeof ids[0] && !found; i++) found = pci_find_device_vid(0x8086, ids[i], &dev);
    if (!found) return 0;
    io = 0;
    if (dev.bar0_is_io || !dev.bar0 || !paging_map_region(dev.bar0, 0x20000)) return 0;   /* 128 KiB of registers */
    io = (volatile u32 *)dev.bar0;
    pci_enable_device(&dev);

    wr(IMC, 0xFFFFFFFF);
    wr(CTRL, rd(CTRL) | (1u << 26));   /* reset */
    for (int t = 0; t < 1000000 && (rd(CTRL) & (1u << 26)); t++) {}
    wr(IMC, 0xFFFFFFFF);
    wr(CTRL, (rd(CTRL) | (1u << 6) | (1u << 5)) & ~((1u << 3) | (1u << 31) | (1u << 7)));   /* link up, auto speed; no PHY reset, no VLAN */

    u32 lo = rd(RAL0), hi = rd(RAH0);
    if (!lo && !(hi & 0xFFFF)) {   /* nothing loaded: read the EEPROM's three words */
        u16 w[3];
        for (u32 k = 0; k < 3; k++) {
            wr(EERD, (k << 8) | 1);
            int t = 0; u32 v;
            while (!((v = rd(EERD)) & (1u << 4)) && ++t < 100000) {}
            w[k] = (u16)(v >> 16);
        }
        lo = (u32)w[0] | (u32)w[1] << 16; hi = w[2];
        wr(RAL0, lo); wr(RAH0, hi | (1u << 31));
    }
    for (int k = 0; k < 4; k++) mac[k] = (u8)(lo >> (8 * k));
    mac[4] = (u8)hi; mac[5] = (u8)(hi >> 8);
    for (u32 k = 0; k < 128; k++) wr(MTA + 4 * k, 0);

    for (int k = 0; k < NRX; k++) { rx[k].addr = KVIRT_TO_PHYS(rxbuf[k]); rx[k].status = 0; }
    wr(RDBAL, KVIRT_TO_PHYS(rx)); wr(RDBAH, 0); wr(RDLEN, sizeof rx);
    wr(RDH, 0); wr(RDT, NRX - 1); rx_cur = 0;
    wr(RCTL, (1u << 1) | (1u << 15) | (1u << 26));   /* on, broadcasts, strip the CRC; 2 KiB buffers */

    for (int k = 0; k < NTX; k++) { tx[k].addr = KVIRT_TO_PHYS(txbuf); tx[k].status = 1; tx[k].cmd = 0; }
    wr(TDBAL, KVIRT_TO_PHYS(tx)); wr(TDBAH, 0); wr(TDLEN, sizeof tx);
    wr(TDH, 0); wr(TDT, 0); tx_cur = 0;
    wr(TIPG, 10 | (8u << 10) | (6u << 20));
    wr(TCTL, (1u << 1) | (1u << 3) | (0x10u << 4) | (0x40u << 12));   /* on, pad short frames, collision values */
    return 1;
}

void e1000_get_mac(unsigned char out[6]) { for (int k = 0; k < 6; k++) out[k] = mac[k]; }

int e1000_send(const void *data, unsigned int len) {
    if (!io || len > BUF) return 0;
    struct txd *d = &tx[tx_cur];
    for (int t = 0; !(d->status & 1); t++) if (t > 1000000) return 0;   /* the card still owns this slot */
    const u8 *p = data;
    for (unsigned k = 0; k < len; k++) txbuf[k] = p[k];
    d->len = (u16)len; d->cso = 0; d->status = 0; d->css = 0; d->special = 0;
    d->cmd = 1 | 2 | 8;   /* end of packet, insert the CRC, report status */
    tx_cur = (tx_cur + 1) % NTX;
    wr(TDT, tx_cur);
    for (int t = 0; !(d->status & 1); t++) if (t > 1000000) return 0;
    return 1;
}

unsigned int e1000_receive(void *buf, unsigned int maxlen) {
    if (!io) return 0;
    struct rxd *d = &rx[rx_cur];
    if (!(d->status & 1)) return 0;
    unsigned n = d->len;
    int whole = (d->status & 2) && !d->errors;   /* one buffer per frame (2 KiB holds 1518): anything else is dropped */
    if (n > maxlen) n = maxlen;
    if (whole) { u8 *o = buf; for (unsigned k = 0; k < n; k++) o[k] = rxbuf[rx_cur][k]; }
    d->status = 0;
    wr(RDT, rx_cur);
    rx_cur = (rx_cur + 1) % NRX;
    return whole ? n : 0;
}
