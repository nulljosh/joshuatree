/* M4: USB keyboards and mice through an xHCI controller, polled.

   The path on a real Pi 4: the BCM2711 PCIe root port, the VIA VL805 xHCI controller behind it, the VL805's own USB
   2.0 hub, then the keyboard or mouse (or a wireless receiver, which is a USB keyboard and mouse too). Under QEMU's
   virt machine the same code drives qemu-xhci, with a usb-hub in between. pci.c finds the controller.

   The shape, in order: reset the controller; give it the device context table (DCBAA), a command ring and one event
   ring segment; start it. Then for every connected root port: reset the port, Enable Slot, Address Device, read the
   device and configuration descriptors, Set Configuration. A hub gets its ports powered and reset and each device
   behind it is enumerated the same way with a route string (the hub port numbers, four bits a tier). A boot-protocol
   keyboard or mouse gets its interrupt IN endpoint configured, SET_PROTOCOL(boot), and one transfer always queued.
   usb_poll() drains the event ring: each completed report becomes Linux input events handed to main.c's input
   handling (kinput), then the transfer is queued again. No interrupts: the main loop calls usb_poll().

   Every structure the controller reads or writes lives in the heap, which is cacheable; the Pi's PCIe is not cache
   coherent, so every hand-over cleans or invalidates the lines (QEMU does not care either way). Every wait is bounded.

   Prior art: the xHCI 1.2 specification (sections 4.2 to 4.6, 6.2 to 6.4), the OSDev wiki's "eXtensible Host
   Controller Interface" page, Circle's lib/usb/xhci*.cpp for the order of operations, Linux's
   xhci_port_state_to_neutral for the PORTSC write mask and hid-input.c for the HID usage to key code table. */
#define R32(a) (*(volatile unsigned *)(unsigned long)(a))
void *kmalloc(unsigned int n);
void kputs(const char *s);
void kdec(unsigned v);
void kx(unsigned v);
void kinput(unsigned type, unsigned code, int value);   /* main.c: one Linux input event (EV_KEY, EV_REL, EV_SYN) */
unsigned long pci_xhci_base(void);

static unsigned long now(void) { unsigned long t; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(t)); return t; }
static unsigned long ticks_per_ms(void) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return (f ? f : 54000000) / 1000; }
static void mdelay(unsigned ms) { unsigned long t0 = now(), n = ticks_per_ms() * ms; while (now() - t0 < n) {} }
static void dma_sync(const volatile void *p, unsigned long n) {   /* clean and invalidate: hand lines to or back from the device */
    for (unsigned long a = (unsigned long)p & ~63UL; a < (unsigned long)p + n; a += 64) __asm__ volatile ("dc civac, %0" :: "r"(a) : "memory");
    __asm__ volatile ("dsb sy" ::: "memory");
}
static void *dma_alloc(unsigned n, unsigned align) {   /* zeroed, aligned, padded to whole cache lines; a 4 KiB alignment also keeps rings inside one 64 KiB boundary */
    n = (n + 63) & ~63u;
    unsigned long p = (unsigned long)kmalloc(n + align);
    if (!p) return 0;
    p = (p + align - 1) & ~((unsigned long)align - 1);
    for (unsigned i = 0; i < n; i++) ((volatile unsigned char *)p)[i] = 0;
    dma_sync((void *)p, n);
    return (void *)p;
}
static unsigned lo32(const volatile void *p) { return (unsigned)(unsigned long)p; }
static unsigned hi32(const volatile void *p) { return (unsigned)((unsigned long)p >> 32); }

/* ---- Registers ---- */
static unsigned long cap, op, rt, db;
static unsigned max_slots, max_ports, csz;
#define USBCMD  (op + 0x00)
#define USBSTS  (op + 0x04)
#define CRCR    (op + 0x18)
#define DCBAAP  (op + 0x30)
#define CONFIG  (op + 0x38)
#define PORTSC(n) (op + 0x400 + 0x10 * ((n) - 1))
#define IR0     (rt + 0x20)
/* PORTSC bits: the read-only and read-write ones that are safe to write back unchanged (Linux's
   xhci_port_state_to_neutral). Writing PED (bit 1) or any change bit (17 to 23) back as read would disable the port
   or acknowledge a change we have not looked at. */
#define PORT_CCS (1u << 0)
#define PORT_PED (1u << 1)
#define PORT_PR  (1u << 4)
#define PORT_PP  (1u << 9)
#define PORT_PRC (1u << 21)
#define PORT_KEEP (1u | (1u << 3) | (0xFu << 10) | (1u << 30) | (0xFu << 5) | (1u << 9) | (3u << 14) | (7u << 25))
#define PORT_CHANGES (0x7Fu << 17)

/* ---- Rings: TRBs are four 32-bit words. The last slot of every ring is a Link TRB back to the start, with the
   toggle-cycle flag, so the producer's cycle bit flips each lap. ---- */
#define RING_N 32
struct ring { volatile unsigned *t; unsigned idx, cycle, n; };
#define TRB_NORMAL 1
#define TRB_ISOCH 5
#define TRB_SETUP 2
#define TRB_DATA 3
#define TRB_STATUS 4
#define TRB_LINK 6
#define TRB_ENABLE_SLOT 9
#define TRB_ADDRESS_DEVICE 11
#define TRB_CONFIGURE_EP 12
#define TRB_EVALUATE_CTX 13
#define EV_TRANSFER 32
#define EV_COMMAND 33
#define TRB_IOC (1u << 5)
#define TRB_ISP (1u << 2)
#define TRB_IDT (1u << 6)
static int ring_init_n(struct ring *r, unsigned n) {   /* n TRBs, the last of them the link: n - 1 usable */
    r->t = dma_alloc(n * 16, 4096);
    if (!r->t) return 0;
    r->idx = 0; r->cycle = 1; r->n = n;
    volatile unsigned *l = r->t + (n - 1) * 4;
    l[0] = lo32(r->t); l[1] = hi32(r->t); l[2] = 0; l[3] = (TRB_LINK << 10) | 2;   /* toggle cycle; its own cycle bit is set when we reach it */
    dma_sync(r->t, n * 16);
    return 1;
}
static int ring_init(struct ring *r) { return ring_init_n(r, RING_N); }
static unsigned long ring_push(struct ring *r, unsigned p0, unsigned p1, unsigned st, unsigned ctl) {
    volatile unsigned *v = r->t + r->idx * 4;
    v[0] = p0; v[1] = p1; v[2] = st;
    __asm__ volatile ("dmb sy" ::: "memory");
    v[3] = (ctl & ~1u) | r->cycle;                 /* the cycle bit last: it hands the TRB over */
    dma_sync(v, 16);
    if (++r->idx == r->n - 1) {                    /* reached the link: hand it over too, wrap, flip */
        volatile unsigned *l = r->t + (r->n - 1) * 4;
        l[3] = (TRB_LINK << 10) | 2 | r->cycle;
        dma_sync(l, 16);
        r->idx = 0; r->cycle ^= 1;
    }
    return (unsigned long)v;
}

static struct ring cmd_ring;
static volatile unsigned *ev_ring;
static unsigned ev_idx, ev_cycle;
#define EV_N 256                                  /* 4 KiB: an audio stream posts an event per millisecond, and the main loop can be slow */
static unsigned long *dcbaa;

#define TRB_DISABLE_SLOT 10
#define TRB_RESET_EP 14
#define TRB_SET_TR_DEQ 16
/* ---- Devices. One slot per device. A device has up to MAX_FN HID functions (a composite keyboard can be a keyboard
   and a mouse and more); each has its own interrupt IN endpoint, ring and report buffer. ---- */
#define MAX_DEV 16
#define MAX_FN 4
#include "ptp.h"   /* 11.0.0: USB precision touchpads */
struct hidfn {
    unsigned kind;                                 /* 1 boot keyboard, 2 boot mouse, 3 a keyboard's other HID interface
                                                      (media keys), 4 a touch screen or tablet (8.14.0), 5 a precision touchpad (11.0.0);
                                                      0 means not running */
    unsigned dci, mps, iface, reqlen;
    struct ring intr;
    unsigned char *buf, last[8];
    int rid, xo, xb, yo, yb, bo;                    /* 8.14.0, kind 4: its report ID (0 none), X and Y's bit offset and width, the touch bit (-1 none) */
    unsigned xmax, ymax;                           /* ...and X and Y's logical maximum */
    struct ptp ptp;                                /* 11.0.0, kind 5: where each finger is in its report */
};
struct usbdev {
    unsigned used, slot, speed, route, root_port, depth;
    unsigned phub, pport;                          /* the hub slot (0 for a root port) and the port this hangs off */
    unsigned tt_slot, tt_port;                     /* the high-speed hub whose transaction translator a LS/FS device sits behind */
    unsigned is_hub, nports, ttt, mtt;
    unsigned up;                                   /* hub ports already handled, one bit per port number */
    unsigned mps0, entries;                        /* entries: the highest endpoint context in use (Context Entries) */
    struct ring ep0;
    void *in_ctx, *out_ctx;
    unsigned nfn;
    struct hidfn fn[MAX_FN];
};
static struct usbdev devs[MAX_DEV];
static unsigned nkbd, nmouse;
#define UBUF 4096                                  /* 30.63.0: a camera's or a sound device's configuration runs past 256 */
static unsigned char *ubuf;                        /* one shared DMA buffer for descriptors and hub status */

static volatile unsigned *ctx(void *base, unsigned i) { return (volatile unsigned *)((char *)base + i * csz); }

/* ---- Events ---- */
static int cmd_done, ctl_done;
static unsigned cmd_cc, cmd_slot, ctl_cc;
static void hid_report(struct hidfn *f, unsigned len);
static void queue_intr(struct usbdev *d, struct hidfn *f);
static int uac_event(unsigned slot, unsigned dci, unsigned cc, unsigned resid, unsigned ptr);
static int msc_event(unsigned slot, unsigned dci, unsigned cc, unsigned resid);
static int handle_events(void) {   /* everything the controller has posted; returns how many */
    int n = 0;
    for (;;) {
        volatile unsigned *e = ev_ring + ev_idx * 4;
        dma_sync(e, 16);
        if ((e[3] & 1) != ev_cycle) break;
        unsigned st = e[2], c = e[3], type = (c >> 10) & 0x3F, slot = c >> 24;
        if (++ev_idx == EV_N) { ev_idx = 0; ev_cycle ^= 1; }
        n++;
        if (type == EV_COMMAND) { cmd_done = 1; cmd_cc = st >> 24; cmd_slot = slot; }
        else if (type == EV_TRANSFER) {
            unsigned dci = (c >> 16) & 0x1F, cc = st >> 24;
            for (unsigned i = 0; i < MAX_DEV; i++) {
                struct usbdev *d = &devs[i];
                if (!d->used || d->slot != slot) continue;
                if (dci == 1) { ctl_done = 1; ctl_cc = cc; continue; }
                if (uac_event(slot, dci, cc, st & 0xFFFFFF, e[0])) continue;
                if (msc_event(slot, dci, cc, st & 0xFFFFFF)) continue;
                for (unsigned j = 0; j < d->nfn; j++) {
                    struct hidfn *f = &d->fn[j];
                    if (!f->kind || f->dci != dci) continue;
                    if (cc == 1 || cc == 13) { hid_report(f, f->reqlen - (st & 0xFFFFFF)); queue_intr(d, f); }
                    else { kputs("usb transfer error "); kdec(cc); kputs("\n"); }   /* anything else halted the endpoint: stop listening */
                }
            }
        }   /* port status changes and the rest: the scans below read the port registers themselves */
    }
    if (n) {
        unsigned long dq = (unsigned long)(ev_ring + ev_idx * 4);
        R32(IR0 + 0x18) = (unsigned)dq | 8;   /* ERDP, with EHB (write 1 to clear) */
        R32(IR0 + 0x1C) = (unsigned)(dq >> 32);
    }
    return n;
}
static int wait_flag(int *flag, unsigned ms) {
    unsigned long t0 = now(), lim = ticks_per_ms() * ms;
    while (!*flag) { handle_events(); if (now() - t0 > lim) return 0; }
    return 1;
}
static void doorbell(unsigned slot, unsigned target) { __asm__ volatile ("dsb sy" ::: "memory"); R32(db + 4 * slot) = target; }

static int command(unsigned p0, unsigned p1, unsigned ctl) {   /* 1 when it completed with Success */
    cmd_done = 0;
    ring_push(&cmd_ring, p0, p1, 0, ctl);
    doorbell(0, 0);
    if (!wait_flag(&cmd_done, 500)) { kputs("usb xhci command timeout\n"); return 0; }
    return cmd_cc == 1;
}

/* A STALL halts endpoint 0 in the controller: nothing more is transferred until it is reset and told where the ring
   continues. A device is allowed to stall a request it does not support (SET_IDLE is the usual one). */
static void ep0_recover(struct usbdev *d) {
    command(0, 0, (TRB_RESET_EP << 10) | 1u << 16 | d->slot << 24);
    unsigned long dq = (unsigned long)(d->ep0.t + d->ep0.idx * 4) | d->ep0.cycle;
    command((unsigned)dq, (unsigned)(dq >> 32), (TRB_SET_TR_DEQ << 10) | 1u << 16 | d->slot << 24);
}

/* A control transfer on endpoint 0: Setup, optional Data, Status (opposite direction, or IN with no data). */
static int control(struct usbdev *d, unsigned rtype, unsigned req, unsigned val, unsigned idx, unsigned len, void *buf) {
    int in = (rtype & 0x80) != 0;
    if (len) dma_sync(buf, len);
    ctl_done = 0;
    ring_push(&d->ep0, rtype | req << 8 | val << 16, idx | len << 16, 8, (TRB_SETUP << 10) | TRB_IDT | ((len ? (in ? 3u : 2u) : 0u) << 16));
    if (len) ring_push(&d->ep0, lo32(buf), hi32(buf), len, (TRB_DATA << 10) | (in ? 1u << 16 : 0));
    ring_push(&d->ep0, 0, 0, 0, (TRB_STATUS << 10) | TRB_IOC | (len && in ? 0 : 1u << 16));
    doorbell(d->slot, 1);
    if (!wait_flag(&ctl_done, 500)) { kputs("usb control timeout\n"); return 0; }
    if (len) dma_sync(buf, len);
    if (ctl_cc == 6) { ep0_recover(d); return 0; }   /* STALL */
    return ctl_cc == 1 || ctl_cc == 13;
}

/* The slot context: where the device is (root port, route string, speed), whether it is a hub, and for a LS/FS
   device behind a high-speed hub, which hub and port hold its transaction translator. */
static void fill_slot(struct usbdev *d, volatile unsigned *s, unsigned entries) {
    s[0] = d->route | d->speed << 20 | d->mtt << 25 | d->is_hub << 26 | entries << 27;
    s[1] = d->root_port << 16 | d->nports << 24;
    s[2] = d->tt_slot | d->tt_port << 8 | d->ttt << 16;
    s[3] = 0;
}
static void fill_ep0(struct usbdev *d, volatile unsigned *e) {
    e[0] = 0;
    e[1] = 3u << 1 | 4u << 3 | d->mps0 << 16;          /* 3 retries, control endpoint */
    e[2] = lo32(d->ep0.t) | 1; e[3] = hi32(d->ep0.t);   /* dequeue pointer and cycle state */
    e[4] = 8;                                           /* average TRB length */
}
static void clear_in(struct usbdev *d) {
    for (unsigned i = 0; i < 33 * csz; i += 4) *(volatile unsigned *)((char *)d->in_ctx + i) = 0;
}

static void queue_intr(struct usbdev *d, struct hidfn *f) {
    dma_sync(f->buf, 64);
    f->reqlen = f->mps > 64 ? 64 : f->mps;
    ring_push(&f->intr, lo32(f->buf), hi32(f->buf), f->reqlen, (TRB_NORMAL << 10) | TRB_IOC | TRB_ISP);
    doorbell(d->slot, f->dci);
}

/* HID usage IDs (keyboard page) to Linux key codes, the first 128, from Linux's hid-input.c. 0 is no key. */
static const unsigned char hid_keys[128] = {
      0,  0,  0,  0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38,
     50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  2,  3,
      4,  5,  6,  7,  8,  9, 10, 11, 28,  1, 14, 15, 57, 12, 13, 26,
     27, 43, 43, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
     65, 66, 67, 68, 87, 88, 99, 70,119,110,102,104,111,107,109,106,
    105,108,103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
     72, 73, 82, 83, 86,127,116,117,183,184,185,186,187,188,189,190,
    191,192,193,194,134,138,130,132,128,129,131,137,133,135,136,113 };
static const unsigned char mod_keys[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };   /* left ctrl shift alt meta, then right */
/* Echo a key press on the screen too, as its usage code and character: "usb key 0x0d j" */
static void echo_key(unsigned usage, int shift) {
    char c = 0;
    if (usage >= 4 && usage <= 29) c = (char)((shift ? 'A' : 'a') + usage - 4);
    else if (usage >= 30 && usage <= 38) c = (char)('1' + usage - 30);
    else if (usage == 39) c = '0';
    else if (usage == 44) c = '_';
    kputs("usb key 0x"); if (usage < 16) kputs("0"); kx(usage);
    if (c) { char s[3] = { ' ', c, 0 }; kputs(s); }
    kputs("\n");
}
static int has(const unsigned char *r, unsigned char k) { for (int i = 2; i < 8; i++) if (r[i] == k) return 1; return 0; }

void key_raw(const unsigned char *r, unsigned len, unsigned kind);   /* main.c: the dev card's key debug line */
/* One keyboard report into key events; p holds the last one (8 bytes). A boot report is 8 bytes: modifiers, reserved,
   six keys down. A keyboard that ignored SET_PROTOCOL(boot) may put a report ID in front: 9 or more bytes, byte 0
   nonzero. Skip it, or the ID is read as modifiers and the real modifier byte (Ctrl, Cmd) is lost. Exported so
   main.c's KEY_SELFTEST build can feed it made-up reports. */
void hid_kbd(const unsigned char *r, unsigned len, unsigned char *p) {
    if (len > 8 && r[0]) { r++; len--; }   /* ponytail: a 9+ byte report with no ID and modifiers held is misread; none seen yet */
    if (len < 8 || r[2] == 1) return;      /* short, or "too many keys" (rollover error) */
    for (int b = 0; b < 8; b++)
        if ((r[0] ^ p[0]) & (1u << b)) kinput(1, mod_keys[b], (r[0] >> b) & 1);
    for (int i = 2; i < 8; i++) if (p[i] && !has(r, p[i]) && p[i] < 128 && hid_keys[p[i]]) kinput(1, hid_keys[p[i]], 0);
    for (int i = 2; i < 8; i++) if (r[i] && !has(p, r[i])) {
        echo_key(r[i], (r[0] & 0x22) != 0);
        if (r[i] < 128 && hid_keys[r[i]]) kinput(1, hid_keys[r[i]], 1);
    }
    kinput(0, 0, 0);
    for (int i = 0; i < 8; i++) p[i] = r[i];
}
/* A keyboard's media interface (consumer page, usually [report ID, usage low, usage high]). A Mac-mode top row sends
   F1 and F2 as brightness down and up, and some boards have a Spotlight (AC Search) key: those become F1, F2 and F1. Volume
   down (0xEA), up (0xE9) and mute (0xE2) become Linux KEY_VOLUMEDOWN 114, KEY_VOLUMEUP 115 and KEY_MUTE 113 (main.c ui_key).
   ponytail: three usages and the ID-prefixed layout only; the dev card's debug line shows anything else. */
void hid_media(const unsigned char *r, unsigned len) {   /* exported for main.c KEY_SELFTEST */
    unsigned u = len >= 3 ? (unsigned)(r[1] | r[2] << 8) : len == 2 ? (unsigned)(r[0] | r[1] << 8) : 0;
    unsigned code = u == 0x70 || u == 0x221 ? 59 : u == 0x6F ? 60 : u == 0xEA ? 114 : u == 0xE9 ? 115 : u == 0xE2 ? 113 : 0;
    if (code) { kinput(1, code, 1); kinput(1, code, 0); kinput(0, 0, 0); }
}
/* 8.14.0: a touch screen (the kit's HDMI panels send their touch over USB) or a tablet: a HID interface that is neither a
   boot keyboard nor a boot mouse, whose report descriptor has an absolute X and Y on the Generic Desktop page. hid_layout reads
   that descriptor once (short items only: usage page, usages and their range, logical maximum, report size, count and ID, and
   Input); hid_abs then turns each report into the same absolute pointer events the virtio tablet sends (kinput type 3, 0 to
   32767 across the screen) and the tip switch, or button 1, into the left button. */
static unsigned bits_at(const unsigned char *r, unsigned len, int off, int n) {
    unsigned v = 0;
    for (int i = 0; i < n && i < 32; i++) { unsigned b = (unsigned)(off + i); if (b / 8 < len && (r[b / 8] >> (b % 8)) & 1) v |= 1u << i; }
    return v;
}
static int hid_layout(struct hidfn *f, const unsigned char *d, unsigned n) {   /* 1 when it is an absolute pointer */
    unsigned page = 0, size = 0, count = 0, rid = 0, lmax = 0, nu = 0, umin = 0, has_min = 0, u[16];
    int bit = 0;
    f->xo = f->yo = f->bo = -1; f->rid = 0;
    for (unsigned i = 0; i < n; ) {
        unsigned b = d[i];
        if (b == 0xFE) { i += 3 + (i + 1 < n ? d[i + 1] : 0); continue; }   /* a long item: skipped */
        unsigned sz = b & 3; if (sz == 3) sz = 4;
        unsigned v = 0;
        for (unsigned k = 0; k < sz && i + 1 + k < n; k++) v |= (unsigned)d[i + 1 + k] << (8 * k);
        i += 1 + sz;
        switch (b & 0xFC) {
        case 0x04: page = v; break;                                        /* usage page */
        case 0x74: size = v; break;                                        /* report size */
        case 0x94: count = v; break;                                       /* report count */
        case 0x84: rid = v; bit = 0; break;                                /* report ID: offsets start again */
        case 0x24: lmax = v; break;                                        /* logical maximum */
        case 0x08: if (nu < 16) u[nu++] = sz == 4 ? v : page << 16 | v; break;   /* usage */
        case 0x18: umin = v; has_min = 1; break;                           /* usage minimum */
        case 0x80:                                                         /* input */
            for (unsigned c = 0; c < count && c < 64; c++) {
                unsigned us = c < nu ? u[c] : has_min ? (page << 16 | (umin + c)) : nu ? u[nu - 1] : 0;
                if (!(v & 1) && f->xo < 0 && us == (1u << 16 | 0x30) && !(v & 4)) { f->xo = bit; f->xb = (int)size; f->xmax = lmax; f->rid = (int)rid; }
                if (!(v & 1) && f->yo < 0 && us == (1u << 16 | 0x31) && !(v & 4)) { f->yo = bit; f->yb = (int)size; f->ymax = lmax; }
                if (!(v & 1) && f->bo < 0 && (us == (0x0Du << 16 | 0x42) || us == (9u << 16 | 1))) f->bo = bit;   /* tip switch, or button 1 */
                bit += (int)size;
            }
            nu = 0; has_min = 0; break;
        case 0xA0: case 0xB0: case 0xC0: nu = 0; has_min = 0; break;      /* collection, feature, end: the locals are spent */
        }
    }
    return f->xo >= 0 && f->yo >= 0 && f->xmax && f->ymax;
}
static void hid_abs(struct hidfn *f, const unsigned char *r, unsigned len) {
    if (f->rid) { if (!len || r[0] != f->rid) return; r++; len--; }
    unsigned x = bits_at(r, len, f->xo, f->xb), y = bits_at(r, len, f->yo, f->yb);
    if (x > f->xmax) x = f->xmax;
    if (y > f->ymax) y = f->ymax;
    kinput(3, 0, (int)(x * 32767u / f->xmax)); kinput(3, 1, (int)(y * 32767u / f->ymax));
    if (f->bo >= 0) { unsigned down = bits_at(r, len, f->bo, 1); if (down != f->last[0]) kinput(1, 272, (int)down); f->last[0] = (unsigned char)down; }
    kinput(0, 0, 0);
}
static void hid_report(struct hidfn *f, unsigned len) {
    dma_sync(f->buf, 64);
    unsigned char *r = f->buf, *p = f->last;
    if (f->kind == 4) { hid_abs(f, r, len); return; }
    if (f->kind == 5) { ptp_report(&f->ptp, r, len); return; }   /* fingers, as multitouch slots: trackpad.h makes them a mouse */
    if (f->kind != 2) key_raw(r, len, f->kind);
    if (f->kind == 1) hid_kbd(r, len, p);
    else if (f->kind == 3) hid_media(r, len);
    else {                /* boot mouse: buttons, dx, dy (signed) */
        if (len < 3) return;
        for (int b = 0; b < 3; b++)
            if ((r[0] ^ p[0]) & (1u << b)) kinput(1, 272 + b, (r[0] >> b) & 1);   /* BTN_LEFT, BTN_RIGHT, BTN_MIDDLE */
        if (r[1]) kinput(2, 0, (signed char)r[1]);
        if (r[2]) kinput(2, 1, (signed char)r[2]);
        if (len > 3 && r[3]) kinput(2, 8, (signed char)r[3]);   /* 40.5.0: the wheel, which mice send past the boot report */
        kinput(0, 0, 0);
        p[0] = r[0];
    }
}

static const char *speed_name(unsigned s) { return s == 1 ? "full" : s == 2 ? "low" : s == 3 ? "high" : s == 4 ? "super" : "?"; }
static void print_where(struct usbdev *d) {
    kdec(d->root_port);
    for (unsigned i = 0; i < d->depth; i++) { kputs("."); kdec((d->route >> (4 * i)) & 0xF); }
}
static void px4(unsigned v) {   /* exactly four hex digits: hub port status words */
    char s[5];
    for (int i = 0; i < 4; i++) s[i] = "0123456789abcdef"[(v >> (12 - 4 * i)) & 15];
    s[4] = 0; kputs(s);
}

static void enumerate(unsigned root_port, unsigned route, unsigned depth, unsigned speed, struct usbdev *parent, unsigned parent_port);

/* Take a device away: its children first, then the controller forgets its slot. Memory is not given back (a bump heap). */
static void uac_gone(unsigned slot);
static void msc_gone(unsigned slot);
static void remove_dev(struct usbdev *d) {
    uac_gone(d->slot);
    msc_gone(d->slot);
    for (unsigned i = 0; i < MAX_DEV; i++)
        if (devs[i].used && &devs[i] != d && devs[i].phub == d->slot) remove_dev(&devs[i]);
    for (unsigned j = 0; j < d->nfn; j++) if (d->fn[j].kind) { if (d->fn[j].kind == 1) nkbd--; else if (d->fn[j].kind == 2 || d->fn[j].kind >= 4) nmouse--; d->fn[j].kind = 0; }
    command(0, 0, (TRB_DISABLE_SLOT << 10) | d->slot << 24);
    dcbaa[d->slot] = 0; dma_sync(&dcbaa[d->slot], 8);
    d->used = 0;
}

/* ---- Hubs. Class requests: 0xA0 reads the hub descriptor, 0xA3 a port's status, 0x23 sets or clears a port feature.
   Status words are (status, change): status bit 0 connected, 1 enabled, 4 in reset, 8 powered, 9 low speed, 10 high
   speed; change bit 0 is a new connection, bit 4 a finished reset. ---- */
static int hp_status(struct usbdev *h, unsigned p, unsigned *st, unsigned *ch) {
    if (!control(h, 0xA3, 0, 0, p, 4, ubuf)) return 0;
    *st = ubuf[0] | ubuf[1] << 8; *ch = ubuf[2] | ubuf[3] << 8;
    return 1;
}
static void hp_line(unsigned p, int ok, unsigned st, unsigned ch) {   /* one short line per port, for a photo of the screen */
    kputs("usb hp "); kdec(p);
    if (!ok) kputs(" status FAIL");
    else { kputs(st & 1 ? " st " : " empty st "); px4(st); kputs(" ch "); px4(ch); }
    kputs("\n");
}
static void hub_port_connect(struct usbdev *h, unsigned p) {
    unsigned st = 0, ch = 0;
    control(h, 0x23, 3, 4, p, 0, 0);                                      /* SET_FEATURE(PORT_RESET) */
    for (int t = 0; t < 60; t++) {                                        /* up to 600 ms for the reset to finish */
        mdelay(10);
        if (hp_status(h, p, &st, &ch) && (ch & 0x10)) break;              /* C_PORT_RESET */
    }
    int ok = (ch & 0x10) && (st & 2);                                     /* reset done and the port enabled */
    control(h, 0x23, 1, 20, p, 0, 0);                                     /* CLEAR_FEATURE(C_PORT_RESET) */
    control(h, 0x23, 1, 16, p, 0, 0);                                     /* CLEAR_FEATURE(C_PORT_CONNECTION) */
    if (!ok) { kputs("usb hp "); kdec(p); kputs(" reset FAIL st "); px4(st); kputs("\n"); return; }
    mdelay(20);                                                           /* reset recovery */
    if (!hp_status(h, p, &st, &ch)) return;
    unsigned spd = st & 0x200 ? 2 : st & 0x400 ? 3 : 1;
    enumerate(h->root_port, h->route | (p > 15 ? 15u : p) << (4 * h->depth), h->depth + 1, spd, h, p);
}
/* Look at every port once: a new connection is reset and enumerated, a vanished one is removed. Runs after power-up and
   then about once a second, so a device plugged in late (or after boot) is found. */
static void hub_scan(struct usbdev *h) {
    for (unsigned p = 1; p <= h->nports && h->used; p++) {
        unsigned st, ch, bit = 1u << p;
        if (!hp_status(h, p, &st, &ch)) continue;
        if (ch & 1) control(h, 0x23, 1, 16, p, 0, 0);                     /* acknowledge C_PORT_CONNECTION */
        if ((st & 1) && !(h->up & bit)) {
            h->up |= bit;
            kputs("usb port "); print_where(h); kputs("."); kdec(p); kputs(" connected\n");
            hub_port_connect(h, p);
        } else if (!(st & 1) && (h->up & bit)) {
            h->up &= ~bit;
            kputs("usb port "); print_where(h); kputs("."); kdec(p); kputs(" disconnected\n");
            for (unsigned i = 0; i < MAX_DEV; i++)
                if (devs[i].used && devs[i].phub == h->slot && devs[i].pport == p) remove_dev(&devs[i]);
        }
    }
}
static void hub_init(struct usbdev *h) {
    if (!control(h, 0xA0, 6, 0x2900, 0, 8, ubuf)) { kputs("usb hub descriptor FAIL\n"); return; }
    unsigned nports = ubuf[2], chars = ubuf[3] | ubuf[4] << 8, pgood = ubuf[5] * 2u;   /* bPwrOn2PwrGood is in 2 ms units */
    if (nports > 15) nports = 15;
    h->is_hub = 1; h->nports = nports;
    h->ttt = h->speed == 3 ? (chars >> 5) & 3 : 0;
    /* Tell the controller it is a hub: the Slot Context's Hub, port count and TT think time, through Configure Endpoint */
    clear_in(h);
    ctx(h->in_ctx, 0)[1] = 1;                                   /* add: slot context only */
    fill_slot(h, ctx(h->in_ctx, 1), 1);
    dma_sync(h->in_ctx, 33 * csz);
    if (!command(lo32(h->in_ctx), hi32(h->in_ctx), (TRB_CONFIGURE_EP << 10) | h->slot << 24)) kputs("usb hub slot update FAIL\n");
    kputs("usb hub port "); print_where(h); kputs(", "); kdec(nports); kputs(" ports\n");
    for (unsigned p = 1; p <= nports; p++)
        if (!control(h, 0x23, 3, 8, p, 0, 0)) { kputs("usb hp "); kdec(p); kputs(" power FAIL\n"); }   /* SET_FEATURE(PORT_POWER) */
    mdelay(pgood < 100 ? 100 : pgood);
    /* Give devices time to show up: poll every port until 1.5 s are gone, or 300 ms after the first connection */
    unsigned st[16] = { 0 }, ch[16] = { 0 };
    int ok[16] = { 0 };
    unsigned long t0 = now(), first = 0, ms = ticks_per_ms();
    for (;;) {
        int any = 0;
        for (unsigned p = 1; p <= nports; p++) { ok[p] = hp_status(h, p, &st[p], &ch[p]); if (ok[p] && (st[p] & 1)) any = 1; }
        unsigned long t = now();
        if (any && !first) first = t;
        if (t - t0 >= 1500 * ms || (first && t - first >= 300 * ms)) break;
        mdelay(50);
    }
    for (unsigned p = 1; p <= nports; p++) hp_line(p, ok[p], st[p], ch[p]);
    hub_scan(h);
}

/* ---- USB audio class 1 (UAC1): one isochronous stream each way. A microphone (IN, uacs[0]) is boxed down to 16 kHz mono
   and kept in a ring that only fills while something has armed it; a speaker (OUT, uacs[1]) plays a tone for the
   self-test. Each stream is a ring of UAC_TRBS one-millisecond transfers, UAC_FLIGHT of them queued at a time, and
   every completion queues the next one. Prior art: the USB Audio 1.0 specification (sections 4.5 and 4.6), xHCI
   1.2 section 4.14 (isochronous transfers, SIA) and Linux's sound/usb/endpoint.c. ---- */
#define UAC_TRBS 128
#define UAC_FLIGHT 120
struct uac {
    unsigned on, slot, dci, mps, stride, rate, ch, iface, alt, addr;
    struct ring r;
    unsigned char *buf;
    unsigned rd, flight, pkts, errs, lastcc;
};
static struct uac uacs[2];
struct audcand { unsigned found, score, iface, alt, addr, mps, interval, rate, ch; };

#define MIC_HZ 16000
#define MIC_N (MIC_HZ * 6)
static short mic_ring[MIC_N];
static unsigned mic_w, mic_r, mic_armed, mic_ph, mic_cnt, mic_peak;
static int mic_sum;
static void mic_feed(struct uac *u, const unsigned char *p, unsigned n) {   /* 16-bit frames of 1 or 2 channels at u->rate in; 16 kHz mono out */
    unsigned fb = 2 * u->ch;
    for (unsigned i = 0; i + fb <= n; i += fb) {
        int v = (short)(p[i] | p[i + 1] << 8);
        if (u->ch == 2) v = (v + (short)(p[i + 2] | p[i + 3] << 8)) / 2;
        mic_sum += v; mic_cnt++; mic_ph += MIC_HZ;
        if (mic_ph < u->rate) continue;
        mic_ph -= u->rate;
        v = mic_sum / (int)mic_cnt; mic_sum = 0; mic_cnt = 0;
        unsigned a = v < 0 ? (unsigned)-v : (unsigned)v;
        if (a > mic_peak) mic_peak = a;
        if (!mic_armed) continue;
        mic_ring[mic_w++ % MIC_N] = (short)v;
        if (mic_w - mic_r > MIC_N) mic_r = mic_w - MIC_N;   /* full: the oldest goes */
    }
}
static void uac_push_in(struct uac *u) {
    unsigned char *b = u->buf + u->r.idx * u->stride;
    dma_sync(b, u->mps);
    ring_push(&u->r, lo32(b), hi32(b), u->mps, (TRB_ISOCH << 10) | TRB_IOC | TRB_ISP | 1u << 31);   /* SIA: start in the next frame that fits */
}
static unsigned spk_freq, spk_total, spk_sent, spk_phase, spk_rem, spk_done;
static void spk_fill(struct uac *u) {
    while (u->flight < UAC_FLIGHT && spk_sent < spk_total) {
        unsigned n = u->rate / 1000, room = u->mps / (2 * u->ch);
        spk_rem += u->rate % 1000;
        if (spk_rem >= 1000) { spk_rem -= 1000; n++; }
        if (n > room) n = room;
        if (n > spk_total - spk_sent) n = spk_total - spk_sent;
        short *b = (short *)(u->buf + u->r.idx * u->stride);
        for (unsigned j = 0; j < n; j++) {
            spk_phase += spk_freq; if (spk_phase >= u->rate) spk_phase -= u->rate;
            short v = spk_phase < u->rate / 2 ? 8000 : -8000;   /* a square wave: loud enough to find, simple enough to count */
            for (unsigned c = 0; c < u->ch; c++) b[j * u->ch + c] = v;
        }
        spk_sent += n;
        dma_sync(b, n * 2 * u->ch);
        ring_push(&u->r, lo32(b), hi32(b), n * 2 * u->ch, (TRB_ISOCH << 10) | TRB_IOC | 1u << 31);
        u->flight++;
    }
    doorbell(u->slot, u->dci);
    if (spk_total && !u->flight && spk_sent == spk_total && !spk_done) {
        spk_done = 1;
        kputs("usb audio out: "); kdec(spk_sent); kputs(" frames played, "); kdec(u->errs); kputs(" errors\n");
    }
}
static int uac_event(unsigned slot, unsigned dci, unsigned cc, unsigned resid, unsigned ptr) {   /* 1 when the event was an audio stream's */
    for (unsigned k = 0; k < 2; k++) {
        struct uac *u = &uacs[k];
        if (!u->on || u->slot != slot || u->dci != dci) continue;
        u->lastcc = cc;
        /* 30.63.0: which TRB finished is what the event points at, never a count. A ring that ran dry (14, 15) or a missed
           interval (23) finishes none, as in Linux's handle_tx_event: counted as packets, they walked the ring out of step
           until it overwrote itself and the microphone, still plugged in, never said another word. */
        unsigned i = (ptr - lo32(u->r.t)) / 16;
        if (cc == 14 || cc == 15 || cc == 23 || i >= UAC_TRBS) {
            u->errs++;
            if (u->flight) doorbell(u->slot, u->dci);   /* what was queued after it ran dry goes now */
            return 1;
        }
        unsigned done = (i + UAC_TRBS - u->rd) % UAC_TRBS + 1;   /* this one, and any the controller skipped before it */
        u->rd = (i + 1) % UAC_TRBS;
        u->pkts++;
        u->flight = u->flight > done ? u->flight - done : 0;
        if (cc != 1 && cc != 13) u->errs++;
        if (k == 0) {
            unsigned char *b = u->buf + i * u->stride;
            if ((cc == 1 || cc == 13) && resid < u->mps) { dma_sync(b, u->mps); mic_feed(u, b, u->mps - resid); }
            while (u->flight < UAC_FLIGHT) { uac_push_in(u); u->flight++; }
            doorbell(u->slot, u->dci);
        } else spk_fill(u);
        return 1;
    }
    return 0;
}
/* After Set Configuration: add the endpoint, pick the alternate setting, tell the device the rate, start the stream. */
static void uac_start(struct usbdev *d, unsigned k, struct audcand *c) {
    struct uac *u = &uacs[k];
    if (!c->found || u->on) return;
    unsigned dci = 2 * (c->addr & 0xF) + (c->addr & 0x80 ? 1 : 0);
    if (!ring_init_n(&u->r, UAC_TRBS + 1)) return;
    u->stride = (c->mps + 63) & ~63u;
    u->buf = dma_alloc(u->stride * UAC_TRBS, 64);
    if (!u->buf) return;
    unsigned ival = d->speed >= 3 ? (c->interval ? c->interval - 1 : 0) : c->interval + 2;   /* FS: 2^(bInterval-1) frames of 8 x 125 us */
    if (ival > 15) ival = 15;
    clear_in(d);
    volatile unsigned *e = ctx(d->in_ctx, dci + 1);
    e[0] = ival << 16;
    e[1] = (k == 0 ? 5u : 1u) << 3 | c->mps << 16;       /* isochronous IN or OUT; no retries, bursts or multiples */
    e[2] = lo32(u->r.t) | 1; e[3] = hi32(u->r.t);
    e[4] = c->mps | c->mps << 16;
    ctx(d->in_ctx, 0)[1] = 1 | 1u << dci;
    if (dci > d->entries) d->entries = dci;
    fill_slot(d, ctx(d->in_ctx, 1), d->entries);
    dma_sync(d->in_ctx, 33 * csz);
    if (!command(lo32(d->in_ctx), hi32(d->in_ctx), (TRB_CONFIGURE_EP << 10) | d->slot << 24)) {
        kputs("usb audio configure endpoint FAIL, code "); kdec(cmd_cc); kputs("\n"); return;
    }
    if (!control(d, 0x01, 11, c->alt, c->iface, 0, 0)) { kputs("usb audio set interface FAIL\n"); return; }
    ubuf[0] = (unsigned char)c->rate; ubuf[1] = (unsigned char)(c->rate >> 8); ubuf[2] = (unsigned char)(c->rate >> 16);
    control(d, 0x22, 0x01, 0x0100, c->addr, 3, ubuf);   /* SET_CUR sampling frequency; a device with one fixed rate may stall it */
    u->slot = d->slot; u->dci = dci; u->mps = c->mps; u->rate = c->rate; u->ch = c->ch; u->iface = c->iface; u->alt = c->alt; u->addr = c->addr;
    u->rd = 0; u->flight = 0; u->on = 1;
    kputs(k == 0 ? "usb audio in" : "usb audio out"); kputs(" addr "); kdec(d->slot); kputs(" port "); print_where(d);
    kputs(" "); kdec(c->rate); kputs(" Hz "); kdec(c->ch); kputs(" ch ep "); kx(c->addr); kputs(" mps "); kdec(c->mps); kputs("\n");
    if (k == 0) {
        for (unsigned i = 0; i < UAC_FLIGHT; i++) uac_push_in(u);
        u->flight = UAC_FLIGHT;
        doorbell(u->slot, u->dci);
    }
}

static void uac_gone(unsigned slot) { for (unsigned k = 0; k < 2; k++) if (uacs[k].on && uacs[k].slot == slot) uacs[k].on = 0; }   /* unplugged: the buffers stay, nobody reads them */

/* The sound layer's way in. usb_mic_record blocks for up to ms milliseconds (it keeps the controller's events drained) and
   returns how many 16 kHz mono samples it got; nothing is kept when nothing has armed the ring. */
int usb_input_count(void) { return nkbd + nmouse; }   /* 7.5.3: the screen sleeps only while one of these can wake it */
int usb_mic_ok(void) { return uacs[0].on; }
unsigned usb_mic_record(short *dst, unsigned max, unsigned ms) {
    if (!uacs[0].on) return 0;
    mic_r = mic_w = 0; mic_armed = 1;
    unsigned long t0 = now(), lim = ticks_per_ms() * ms;
    unsigned got = 0;
    while (got < max && now() - t0 < lim) {
        handle_events();
        while (mic_r != mic_w && got < max) dst[got++] = mic_ring[mic_r++ % MIC_N];
    }
    mic_armed = 0;
    return got;
}
/* Voice mode (ask.c): arm the ring while a key is held, take what it holds without waiting, read the level as it goes. */
void usb_mic_arm(int on) { if (on) mic_r = mic_w = 0; mic_armed = on != 0; }
unsigned usb_mic_take(short *dst, unsigned max) {
    handle_events();
    unsigned got = 0;
    while (mic_r != mic_w && got < max) dst[got++] = mic_ring[mic_r++ % MIC_N];
    return got;
}
unsigned usb_mic_peak(void) { handle_events(); unsigned p = mic_peak; mic_peak = 0; return p; }
void usb_mic_stat(unsigned st[6]) {   /* rate, channels, transfers, errors, last completion code, loudest sample since the last call */
    st[0] = uacs[0].rate; st[1] = uacs[0].ch; st[2] = uacs[0].pkts; st[3] = uacs[0].errs; st[4] = uacs[0].lastcc; st[5] = mic_peak;
    mic_peak = 0;
}
int usb_spk_tone(int freq, int ms) {   /* a USB speaker plays a square wave; 0 started, -1 no speaker */
    struct uac *u = &uacs[1];
    if (!u->on || freq < 20 || freq > 20000 || ms < 1) return -1;
    spk_freq = (unsigned)freq; spk_total = u->rate * (unsigned)ms / 1000; spk_sent = spk_phase = spk_rem = spk_done = 0;
    spk_fill(u);
    return 0;
}

/* ---- 8.9.0: USB mass storage, bulk-only transport (class 8, subclass 6 SCSI, protocol 0x50), one stick at a time.
   Each command is a 31-byte CBW on the bulk OUT endpoint, an optional data stage, and a 13-byte CSW on bulk IN, each a
   Normal TRB waited for in turn (msc_event). READ CAPACITY(10) at plug-in gives the size; READ(10) and WRITE(10) move one
   512-byte sector. emmc.c points fat.c at it for `stick` in the Terminal (usb_disk_read, usb_disk_write). A stick that
   answers a command badly is dropped, not retried.
   ponytail: one sector a command; several at once when copying big files matters. */
static struct { int on; unsigned slot, din, dout, tag, blocks, bsize; struct ring rin, rout; unsigned char *buf; int done; unsigned cc, resid; } msc;
static int msc_event(unsigned slot, unsigned dci, unsigned cc, unsigned resid) {
    if (!msc.on || slot != msc.slot || (dci != msc.din && dci != msc.dout)) return 0;
    msc.done = 1; msc.cc = cc; msc.resid = resid;
    return 1;
}
static int msc_xfer(int in, unsigned char *p, unsigned n) {   /* one bulk transfer, waited for; 1 when it completed */
    struct ring *r = in ? &msc.rin : &msc.rout;
    dma_sync(p, n);
    msc.done = 0;
    ring_push(r, lo32(p), hi32(p), n, (TRB_NORMAL << 10) | TRB_IOC | (in ? TRB_ISP : 0));
    doorbell(msc.slot, in ? msc.din : msc.dout);
    if (!wait_flag(&msc.done, 2000)) { kputs("usb disk timeout\n"); return 0; }
    dma_sync(p, n);
    return msc.cc == 1 || msc.cc == 13;
}
static int msc_cmd(const unsigned char *cdb, unsigned cl, int in, unsigned n) {   /* the data (n bytes) in or out of msc.buf + 64 */
    unsigned char *w = msc.buf;
    for (unsigned i = 0; i < 31; i++) w[i] = 0;
    w[0] = 'U'; w[1] = 'S'; w[2] = 'B'; w[3] = 'C';
    unsigned t = ++msc.tag;
    w[4] = (unsigned char)t; w[5] = (unsigned char)(t >> 8); w[6] = (unsigned char)(t >> 16); w[7] = (unsigned char)(t >> 24);
    w[8] = (unsigned char)n; w[9] = (unsigned char)(n >> 8); w[10] = (unsigned char)(n >> 16); w[11] = (unsigned char)(n >> 24);
    w[12] = in ? 0x80 : 0; w[14] = (unsigned char)cl;
    for (unsigned i = 0; i < cl; i++) w[15 + i] = cdb[i];
    if (!msc_xfer(0, w, 31)) return 0;
    if (n && !msc_xfer(in, msc.buf + 64, n)) return 0;
    unsigned char *c = msc.buf + 32;
    if (!msc_xfer(1, c, 13)) return 0;
    return c[0] == 'U' && c[1] == 'S' && c[2] == 'B' && c[3] == 'S' && (c[4] | c[5] << 8 | c[6] << 16 | (unsigned)c[7] << 24) == t && c[12] == 0;
}
static void msc_start(struct usbdev *d, unsigned in_ep, unsigned out_ep, unsigned mps, unsigned vid, unsigned pid) {
    if (msc.on) { kputs("usb disk: one stick at a time, this one is left alone\n"); return; }
    msc.din = 2 * (in_ep & 0xF) + 1; msc.dout = 2 * (out_ep & 0xF);
    if (!msc.buf) msc.buf = dma_alloc(64 + 512, 64);
    if (!msc.buf || !ring_init(&msc.rin) || !ring_init(&msc.rout)) return;
    clear_in(d);
    unsigned dcis[2] = { msc.dout, msc.din }; struct ring *rs[2] = { &msc.rout, &msc.rin }; unsigned entries = 1;
    for (unsigned k = 0; k < 2; k++) {
        volatile unsigned *e = ctx(d->in_ctx, dcis[k] + 1);
        e[0] = 0;
        e[1] = 3u << 1 | (k ? 6u : 2u) << 3 | mps << 16;     /* 3 retries, bulk OUT (2) or bulk IN (6) */
        e[2] = lo32(rs[k]->t) | 1; e[3] = hi32(rs[k]->t);
        e[4] = 512;
        if (dcis[k] > entries) entries = dcis[k];
    }
    ctx(d->in_ctx, 0)[1] = 1 | 1u << msc.dout | 1u << msc.din;
    fill_slot(d, ctx(d->in_ctx, 1), entries);
    dma_sync(d->in_ctx, 33 * csz);
    if (!command(lo32(d->in_ctx), hi32(d->in_ctx), (TRB_CONFIGURE_EP << 10) | d->slot << 24)) {
        kputs("usb disk configure endpoint FAIL, code "); kdec(cmd_cc); kputs("\n"); return;
    }
    d->entries = entries;
    msc.slot = d->slot; msc.on = 1; msc.tag = 0;
    static const unsigned char tur[6] = { 0x00 }, cap10[10] = { 0x25 }, sense[6] = { 0x03, 0, 0, 0, 18 };
    /* a drive may want a moment after reset (an external SSD spins up), and says so as CHECK CONDITION: REQUEST SENSE clears
       that unit attention, then the test is tried again. */
    for (unsigned k = 0; k < 20 && !msc_cmd(tur, 6, 0, 0); k++) { msc_cmd(sense, 6, 1, 18); mdelay(100); }
    if (!msc_cmd(cap10, 10, 1, 8)) { kputs("usb disk: no answer to READ CAPACITY, left alone\n"); msc.on = 0; return; }
    unsigned char *c = msc.buf + 64;
    unsigned last = (unsigned)c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3];
    msc.blocks = last == 0xFFFFFFFFu ? last : last + 1;   /* over 2 TB reads as all ones: use what READ(10) reaches, not last + 1 = 0 */
    msc.bsize = (unsigned)c[4] << 24 | c[5] << 16 | c[6] << 8 | c[7];
    if (msc.bsize != 512) { kputs("usb disk: sectors of "); kdec(msc.bsize); kputs(" bytes, only 512 is read\n"); msc.on = 0; return; }
    kputs("usb disk addr "); kdec(d->slot); kputs(" port "); print_where(d); kputs(" "); kputs(speed_name(d->speed)); kputs(" ");
    kx(vid); kputs(":"); kx(pid); kputs(" "); kdec(msc.blocks / 2048); kputs(" MB\n");
}
static void msc_gone(unsigned slot) { if (msc.on && msc.slot == slot) { msc.on = 0; kputs("usb disk removed\n"); } }
unsigned long usb_disk_blocks(void) { return msc.on ? msc.blocks : 0; }
static int msc_rw(unsigned lba, unsigned char *p, int write) {
    if (!msc.on || lba >= msc.blocks) return 0;
    unsigned char cdb[10] = { write ? 0x2A : 0x28, 0, (unsigned char)(lba >> 24), (unsigned char)(lba >> 16), (unsigned char)(lba >> 8), (unsigned char)lba, 0, 0, 1, 0 };
    if (write) for (unsigned i = 0; i < 512; i++) msc.buf[64 + i] = p[i];
    if (!msc_cmd(cdb, 10, !write, 512)) return 0;
    if (!write) for (unsigned i = 0; i < 512; i++) p[i] = msc.buf[64 + i];
    return 1;
}
int usb_disk_read(unsigned lba, unsigned count, void *buf) {
    for (unsigned k = 0; k < count; k++) if (!msc_rw(lba + k, (unsigned char *)buf + 512UL * k, 0)) return 0;
    return 1;
}
int usb_disk_write(unsigned lba, unsigned count, const void *buf) {
    for (unsigned k = 0; k < count; k++) if (!msc_rw(lba + k, (unsigned char *)buf + 512UL * k, 1)) return 0;
    return 1;
}

static void enumerate(unsigned root_port, unsigned route, unsigned depth, unsigned speed, struct usbdev *parent, unsigned parent_port) {
    if (depth > 5) return;
    struct usbdev *d = 0;
    for (unsigned i = 0; i < MAX_DEV && !d; i++) if (!devs[i].used) d = &devs[i];
    if (!d) { kputs("usb too many devices\n"); return; }
    unsigned char *b = ubuf;
    if (!command(0, 0, TRB_ENABLE_SLOT << 10)) { kputs("usb enable slot FAIL\n"); return; }
    *d = (struct usbdev){ 0 };
    d->used = 1; d->slot = cmd_slot; d->speed = speed; d->route = route; d->root_port = root_port; d->depth = depth;
    d->phub = parent ? parent->slot : 0; d->pport = parent_port;
    if (parent && speed < 3) {   /* LS/FS: the transaction translator lives in the nearest high-speed hub above */
        if (parent->speed == 3) { d->tt_slot = parent->slot; d->tt_port = parent_port; }
        else { d->tt_slot = parent->tt_slot; d->tt_port = parent->tt_port; }
    }
    d->mps0 = speed == 4 ? 512 : speed == 3 ? 64 : 8;
    d->in_ctx = dma_alloc(33 * csz, 4096); d->out_ctx = dma_alloc(32 * csz, 4096);
    if (!d->in_ctx || !d->out_ctx || !ring_init(&d->ep0)) return;
    dcbaa[d->slot] = (unsigned long)d->out_ctx;
    dma_sync(&dcbaa[d->slot], 8);
    /* Address Device: slot and endpoint 0 */
    ctx(d->in_ctx, 0)[1] = 3;
    fill_slot(d, ctx(d->in_ctx, 1), 1);
    fill_ep0(d, ctx(d->in_ctx, 2));
    dma_sync(d->in_ctx, 33 * csz);
    if (!command(lo32(d->in_ctx), hi32(d->in_ctx), (TRB_ADDRESS_DEVICE << 10) | d->slot << 24)) {
        kputs("usb address device FAIL, code "); kdec(cmd_cc); kputs("\n"); return;
    }
    /* The first 8 bytes of the device descriptor carry endpoint 0's real packet size; tell the controller */
    if (!control(d, 0x80, 6, 0x0100, 0, 8, b)) { kputs("usb device descriptor FAIL\n"); return; }
    if (speed < 4 && b[7] && b[7] != d->mps0) {
        d->mps0 = b[7];
        clear_in(d);
        ctx(d->in_ctx, 0)[1] = 2;
        fill_ep0(d, ctx(d->in_ctx, 2));
        dma_sync(d->in_ctx, 33 * csz);
        if (!command(lo32(d->in_ctx), hi32(d->in_ctx), (TRB_EVALUATE_CTX << 10) | d->slot << 24)) kputs("usb evaluate context FAIL\n");
    }
    if (!control(d, 0x80, 6, 0x0100, 0, 18, b)) { kputs("usb device descriptor FAIL\n"); return; }
    unsigned dev_class = b[4], vid = b[8] | b[9] << 8, pid = b[10] | b[11] << 8;
    if (!control(d, 0x80, 6, 0x0200, 0, 9, b)) { kputs("usb config descriptor FAIL\n"); return; }
    unsigned total = b[2] | b[3] << 8;
    if (total > UBUF) total = UBUF;
    if (!control(d, 0x80, 6, 0x0200, 0, total, b)) { kputs("usb config descriptor FAIL\n"); return; }
    unsigned cfg_value = b[5], is_hub = dev_class == 9;
    /* Walk the configuration: every HID boot interface (subclass 1, protocol 1 keyboard or 2 mouse) of the first
       alternate setting, on any interface number, with its interrupt IN endpoint. Other HID interfaces are only reported. */
    struct { unsigned kind, iface, addr, mps, interval, rdlen; } cand[MAX_FN];
    unsigned nc = 0, want = 0, c_if = 0, c_proto = 0, has_kbd = 0, has_other = 0, c_rdlen = 0;
    struct audcand ac[2] = { { 0 }, { 0 } };               /* the best audio stream each way: [0] in (a microphone), [1] out */
    unsigned a_on = 0, a_good = 0, a_if = 0, a_alt = 0, a_rate = 0, a_ch = 0;
    unsigned m_on = 0, m_in = 0, m_out = 0, m_mps = 0;   /* 8.9.0: a mass storage interface and its two bulk endpoints */
    for (unsigned i = 0; i + 2 <= total && b[i] >= 2 && i + b[i] <= total; i += b[i]) {
        if (b[i + 1] == 4 && b[i] >= 9) {   /* interface: number, alternate, class, subclass, protocol at 2, 3, 5, 6, 7 */
            c_if = b[i + 2]; c_proto = b[i + 7]; want = 0; c_rdlen = 0;
            a_on = b[i + 5] == 1 && b[i + 6] == 2 && b[i + 3] != 0; a_good = 0; a_if = b[i + 2]; a_alt = b[i + 3];   /* an audio streaming interface, alternate 1 or more */
            if (b[i + 5] == 9) is_hub = 1;
            m_on = b[i + 3] == 0 && b[i + 5] == 8 && b[i + 6] == 6 && b[i + 7] == 0x50;
            if (b[i + 3] == 0 && b[i + 5] == 3) {
                if (b[i + 6] == 1 && (b[i + 7] == 1 || b[i + 7] == 2)) { want = 1; if (b[i + 7] == 1) has_kbd = 1; }
                else if (has_kbd && !has_other) { want = 1; c_proto = 3; has_other = 1; }   /* a Mac-style top row: media keys */
                else { want = 1; c_proto = 4; }   /* 8.14.0: maybe a touch screen; its report descriptor decides, after the configure */
            }
        } else if (b[i + 1] == 0x21 && b[i] >= 9 && want) {   /* 8.14.0: the HID descriptor: how long its report descriptor is */
            c_rdlen = b[i + 7] | b[i + 8] << 8;
        } else if (b[i + 1] == 0x24 && a_on && b[i] >= 8 && b[i + 2] == 2 && b[i + 3] == 1) {   /* FORMAT_TYPE_I: channels, bytes a sample, bits, rates */
            unsigned nf = b[i + 7], ok48 = 0, ok44 = 0;
            if (nf == 0 && b[i] >= 14) {
                unsigned lo = b[i + 8] | b[i + 9] << 8 | b[i + 10] << 16, hi = b[i + 11] | b[i + 12] << 8 | b[i + 13] << 16;
                ok48 = lo <= 48000 && 48000 <= hi; ok44 = lo <= 44100 && 44100 <= hi;
            } else for (unsigned n = 0; n < nf && i + 11 + 3 * n <= i + b[i]; n++) {
                unsigned r = b[i + 8 + 3 * n] | b[i + 9 + 3 * n] << 8 | b[i + 10 + 3 * n] << 16;
                if (r == 48000) ok48 = 1;
                if (r == 44100) ok44 = 1;
            }
            a_rate = ok48 ? 48000 : ok44 ? 44100 : 0; a_ch = b[i + 4];
            a_good = a_rate && b[i + 5] == 2 && b[i + 6] == 16 && a_ch >= 1 && a_ch <= 2;   /* 16-bit PCM, mono or stereo, 48 or 44.1 kHz */
        } else if (b[i + 1] == 5 && a_on && a_good && b[i] >= 7 && (b[i + 3] & 3) == 1 && (b[i + 3] & 0x30) == 0) {   /* isochronous data endpoint (not the feedback one) */
            unsigned dir = (b[i + 2] & 0x80) ? 0 : 1, score = (a_rate == 48000) * 2 + (a_ch == 1);
            if (!ac[dir].found || score > ac[dir].score) {
                ac[dir] = (struct audcand){ 1, score, a_if, a_alt, b[i + 2], (b[i + 4] | b[i + 5] << 8) & 0x7FF, b[i + 6], a_rate, a_ch };
            }
        } else if (b[i + 1] == 5 && m_on && b[i] >= 7 && (b[i + 3] & 3) == 2) {   /* a bulk endpoint of the mass storage interface */
            if (b[i + 2] & 0x80) m_in = b[i + 2]; else m_out = b[i + 2];
            m_mps = (b[i + 4] | b[i + 5] << 8) & 0x7FF;
        } else if (b[i + 1] == 5 && want && b[i] >= 7 && (b[i + 2] & 0x80) && (b[i + 3] & 3) == 3 && nc < MAX_FN) {   /* interrupt IN endpoint */
            cand[nc].kind = c_proto; cand[nc].iface = c_if; cand[nc].addr = b[i + 2];
            cand[nc].mps = (b[i + 4] | b[i + 5] << 8) & 0x7FF; cand[nc].interval = b[i + 6]; cand[nc].rdlen = c_rdlen;
            nc++; want = 0;
        }
    }
    if (!control(d, 0x00, 9, cfg_value, 0, 0, 0)) { kputs("usb set configuration FAIL\n"); return; }
    if (is_hub) {
        kputs("usb hub addr "); kdec(d->slot); kputs(" port "); print_where(d); kputs(" "); kputs(speed_name(speed)); kputs(" ");
        kx(vid); kputs(":"); kx(pid); kputs("\n");
        hub_init(d);
        return;
    }
    d->entries = 1;
    if (!nc && m_in && m_out) { msc_start(d, m_in, m_out, m_mps ? m_mps : 512, vid, pid); return; }
    if (!nc && !ac[0].found && !ac[1].found) {
        kputs("usb other addr "); kdec(d->slot); kputs(" port "); print_where(d); kputs(" "); kputs(speed_name(speed)); kputs(" ");
        kx(vid); kputs(":"); kx(pid); kputs("\n");
        return;
    }
    if (!nc) { uac_start(d, 0, &ac[0]); uac_start(d, 1, &ac[1]); return; }
    /* Configure every chosen interrupt IN endpoint at once: DCI = 2 * number + 1. The interval is in 125 us frames, as a power of two. */
    clear_in(d);
    unsigned flags = 1, entries = 1;
    for (unsigned k = 0; k < nc; k++) {
        struct hidfn *f = &d->fn[k];
        f->dci = 2 * (cand[k].addr & 0xF) + 1; f->mps = cand[k].mps ? cand[k].mps : 8; f->iface = cand[k].iface;
        unsigned ival, bi = cand[k].interval;
        if (speed >= 3) ival = bi ? bi - 1 : 0;
        else { unsigned fr = (bi ? bi : 1) * 8; ival = 0; while ((2u << ival) <= fr) ival++; if (ival < 3) ival = 3; if (ival > 10) ival = 10; }
        if (ival > 15) ival = 15;
        f->buf = dma_alloc(64, 64);
        if (!f->buf || !ring_init(&f->intr)) return;
        flags |= 1u << f->dci; if (f->dci > entries) entries = f->dci;
        volatile unsigned *e = ctx(d->in_ctx, f->dci + 1);
        e[0] = ival << 16;
        e[1] = 3u << 1 | 7u << 3 | f->mps << 16;            /* 3 retries, interrupt IN */
        e[2] = lo32(f->intr.t) | 1; e[3] = hi32(f->intr.t);
        e[4] = f->mps | f->mps << 16;                       /* average TRB length, max ESIT payload */
    }
    ctx(d->in_ctx, 0)[1] = flags;
    fill_slot(d, ctx(d->in_ctx, 1), entries);
    dma_sync(d->in_ctx, 33 * csz);
    if (!command(lo32(d->in_ctx), hi32(d->in_ctx), (TRB_CONFIGURE_EP << 10) | d->slot << 24)) {
        kputs("usb configure endpoint FAIL, code "); kdec(cmd_cc); kputs("\n"); return;
    }
    d->nfn = nc; d->entries = entries;
    for (unsigned k = 0; k < nc; k++) {
        struct hidfn *f = &d->fn[k];
        int ptp = 0;
        if (cand[k].kind == 4 || cand[k].kind == 2) {   /* 8.14.0: no boot protocol for a touch screen; its own report layout, read once */
            static unsigned char *rd;   /* 11.0.0: a touchpad's descriptor runs past 256 bytes (a finger collection is about 40) */
            if (!rd) rd = dma_alloc(1024, 64);
            unsigned dl = cand[k].rdlen;   /* from its HID descriptor, read in the walk above */
            if (!dl || dl > 1024) dl = 1024;
            int got = rd && control(d, 0x81, 6, 0x2200, f->iface, dl, rd);
            if (got && ptp_layout(&f->ptp, rd, dl)) {   /* 11.0.0: a precision touchpad, a boot mouse until told otherwise */
                ptp = 1;
                if (f->ptp.has_mode) {   /* SET_REPORT(Feature, Input Mode = 3): fingers, not the mouse it starts as */
                    rd[0] = (unsigned char)f->ptp.mode_rid; rd[1] = 3;
                    if (!control(d, 0x21, 0x09, 0x0300u | (unsigned)f->ptp.mode_rid, f->iface, f->ptp.mode_rid ? 2 : 1, f->ptp.mode_rid ? rd : rd + 1))
                        { kputs("usb trackpad if "); kdec(f->iface); kputs(": input mode refused, left a mouse\n"); ptp = 0; }
                }
            }
            if (!ptp && cand[k].kind == 4 && (!got || !hid_layout(f, rd, dl))) {
                kputs("usb hid if "); kdec(f->iface); kputs(": no absolute pointer, left alone\n"); continue;
            }
        }
        if (!ptp && cand[k].kind != 4 && cand[k].kind != 3 && !control(d, 0x21, 0x0B, 0, f->iface, 0, 0)) {   /* SET_PROTOCOL(boot); a touchpad stays in report protocol */
            kputs("usb set protocol refused if "); kdec(f->iface); kputs("\n");   /* reports may then carry a report ID */
        }
        control(d, 0x21, 0x0A, 0, f->iface, 0, 0);          /* SET_IDLE(0): report only on change; a stall here is fine */
        f->kind = ptp ? 5 : cand[k].kind;
        if (f->kind == 1) nkbd++; else if (f->kind == 2 || f->kind >= 4) nmouse++;
        kputs(f->kind == 1 ? "usb kbd" : f->kind == 2 ? "usb mouse" : f->kind == 4 ? "usb touch" : f->kind == 5 ? "usb trackpad" : "usb media"); kputs(" addr "); kdec(d->slot);
        kputs(" port "); print_where(d); kputs(" "); kputs(speed_name(speed)); kputs(" "); kx(vid); kputs(":"); kx(pid);
        kputs(" if "); kdec(f->iface); kputs(" ep "); kx(cand[k].addr); kputs("\n");
        queue_intr(d, f);
    }
    uac_start(d, 0, &ac[0]); uac_start(d, 1, &ac[1]);
}

/* ---- Root ports: the same idea. A new connection is reset and enumerated, a vanished one removed. ---- */
static unsigned rport_up;   /* root ports already handled, one bit per port number */
static void root_connect(unsigned p) {
    mdelay(100);                                          /* debounce: let the connection settle before the reset */
    unsigned s = R32(PORTSC(p));
    if (!(s & PORT_PED)) {                                /* USB 2 ports need a reset to become enabled; USB 3 ones train themselves */
        R32(PORTSC(p)) = (s & PORT_KEEP) | PORT_PR;
        unsigned long t0 = now();
        while (!(R32(PORTSC(p)) & PORT_PRC) && now() - t0 < ticks_per_ms() * 500) {}
        mdelay(50);                                       /* reset recovery, generously */
    }
    s = R32(PORTSC(p));
    R32(PORTSC(p)) = (s & PORT_KEEP) | (s & PORT_CHANGES);   /* acknowledge what changed */
    if (!(s & PORT_PED)) { kputs("usb port "); kdec(p); kputs(" would not enable\n"); return; }
    enumerate(p, 0, 0, (s >> 10) & 0xF, 0, 0);
}
static void root_scan(void) {
    for (unsigned p = 1; p <= max_ports && p < 32; p++) {
        unsigned s = R32(PORTSC(p)), bit = 1u << p;
        if (s & PORT_CHANGES) R32(PORTSC(p)) = (s & PORT_KEEP) | (s & PORT_CHANGES);
        if ((s & PORT_CCS) && !(rport_up & bit)) {
            rport_up |= bit;
            kputs("usb port "); kdec(p); kputs(" connected\n");
            root_connect(p);
        } else if (!(s & PORT_CCS) && (rport_up & bit)) {
            rport_up &= ~bit;
            kputs("usb port "); kdec(p); kputs(" disconnected\n");
            for (unsigned i = 0; i < MAX_DEV; i++)
                if (devs[i].used && !devs[i].phub && devs[i].root_port == p) remove_dev(&devs[i]);
        }
    }
}

/* Returns 1 when the controller is up and running (devices may come later), 0 when there is no controller. */
int usb_init(void) {
    unsigned long base = pci_xhci_base();
    if (!base) return 0;
    cap = base;
    unsigned w0 = R32(cap);
    op = cap + (w0 & 0xFF);
    unsigned hcs1 = R32(cap + 4), hcs2 = R32(cap + 8), hcc1 = R32(cap + 0x10);
    rt = cap + (R32(cap + 0x18) & ~0x1Fu);
    db = cap + (R32(cap + 0x14) & ~0x3u);
    max_slots = hcs1 & 0xFF; max_ports = hcs1 >> 24; csz = hcc1 & 4 ? 64 : 32;   /* HCCPARAMS1 bit 2 (CSZ): 64-byte contexts */
    if (max_slots > MAX_DEV) max_slots = MAX_DEV;
    kputs("usb xhci v"); kx(w0 >> 16); kputs(", "); kdec(max_ports); kputs(" ports, ctx "); kdec(csz); kputs("\n");
    /* BIOS hand-off, if a firmware claimed the controller (extended capability 1) */
    for (unsigned long x = hcc1 >> 16 ? cap + ((hcc1 >> 16) << 2) : 0; x; ) {
        unsigned v = R32(x);
        if ((v & 0xFF) == 1) {
            R32(x) = v | 1u << 24;
            for (int t = 0; t < 100 && (R32(x) & 1u << 16); t++) mdelay(10);
        }
        x = (v >> 8) & 0xFF ? x + (((v >> 8) & 0xFF) << 2) : 0;
    }
    /* Halt, reset, wait for Controller Not Ready to clear */
    unsigned long t0 = now(), lim = ticks_per_ms() * 1000;
    R32(USBCMD) = R32(USBCMD) & ~1u;
    while (!(R32(USBSTS) & 1)) if (now() - t0 > lim) { kputs("usb xhci will not halt\n"); return 0; }
    R32(USBCMD) = 2;
    while ((R32(USBCMD) & 2) || (R32(USBSTS) & 1u << 11)) if (now() - t0 > 2 * lim) { kputs("usb xhci reset timeout\n"); return 0; }
    R32(CONFIG) = max_slots;
    /* Device context table; entry 0 is the scratchpad array if the controller asks for one */
    dcbaa = dma_alloc(8 * 256, 4096);
    unsigned nscratch = ((hcs2 >> 27) & 0x1F) | ((hcs2 >> 21) & 0x1F) << 5;
    ubuf = dma_alloc(UBUF, UBUF);   /* aligned to its size: no transfer crosses a 64 KiB line */
    if (!dcbaa || !ubuf) return 0;
    if (nscratch) {
        unsigned long *arr = dma_alloc(8 * nscratch, 4096);
        if (!arr) return 0;
        for (unsigned i = 0; i < nscratch; i++) { void *pg = dma_alloc(4096, 4096); if (!pg) return 0; arr[i] = (unsigned long)pg; }
        dma_sync(arr, 8 * nscratch);
        dcbaa[0] = (unsigned long)arr;
        dma_sync(dcbaa, 8);
    }
    R32(DCBAAP) = lo32(dcbaa); R32(DCBAAP + 4) = hi32(dcbaa);
    if (!ring_init(&cmd_ring)) return 0;
    R32(CRCR) = lo32(cmd_ring.t) | 1; R32(CRCR + 4) = hi32(cmd_ring.t);   /* ring cycle state 1 */
    /* One event ring segment for interrupter 0: size, dequeue pointer, then the table address last */
    ev_ring = dma_alloc(EV_N * 16, 4096);
    volatile unsigned *erst = dma_alloc(16, 64);
    if (!ev_ring || !erst) return 0;
    ev_idx = 0; ev_cycle = 1;
    erst[0] = lo32(ev_ring); erst[1] = hi32(ev_ring); erst[2] = EV_N; erst[3] = 0;
    dma_sync(erst, 16);
    R32(IR0 + 0x08) = 1;
    R32(IR0 + 0x18) = lo32(ev_ring); R32(IR0 + 0x1C) = hi32(ev_ring);
    R32(IR0 + 0x10) = lo32(erst); R32(IR0 + 0x14) = hi32(erst);
    R32(IR0 + 0x00) = 0;                                  /* interrupter off: we poll */
    R32(USBCMD) = 1;                                      /* run */
    for (t0 = now(); R32(USBSTS) & 1; ) if (now() - t0 > lim) { kputs("usb xhci will not run\n"); return 0; }
    kputs("usb xhci run\n");
    /* Ports: power any that are off, give devices time to connect, then enumerate whatever is there */
    int powered = 0;
    for (unsigned p = 1; p <= max_ports; p++)
        if (!(R32(PORTSC(p)) & PORT_PP)) { R32(PORTSC(p)) = (R32(PORTSC(p)) & PORT_KEEP) | PORT_PP; powered = 1; }
    mdelay(powered ? 300 : 50);
    handle_events();
    root_scan();
    kputs("usb ready: "); kdec(nkbd); kputs(" kbd, "); kdec(nmouse); kputs(" mouse\n");
    if (!nkbd) kputs("Keyboard: none found. Plug it straight into a Pi port.\n");   /* the quiet console hides "usb" lines; a missing keyboard must still show */
    return 1;
}

/* Called from the main loop. Drains the event ring, and about once a second looks at every port for devices that came
   or went (hot-plug), including the ports of every hub. */
void usb_poll(void) {
    static unsigned long next;
    if (!ev_ring) return;
    handle_events();
    unsigned long t = now();
    if (!next) next = t + ticks_per_ms() * 1000;
    if (t < next) return;
    next = t + ticks_per_ms() * 1000;
#ifndef USB_NO_RESCAN
    root_scan();
    for (unsigned i = 0; i < MAX_DEV; i++) if (devs[i].used && devs[i].is_hub) hub_scan(&devs[i]);
#endif
}
