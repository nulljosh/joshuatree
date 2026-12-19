/* llm_card.c: JT/SAMANTHA.LLM, the model llm.c runs, from the card into memory, and the answer to one question (29.0.0).

   The model is half a gigabyte and the kernel's heap is not, so it goes where nothing else does: from 2 GiB up, which every
   4 GB and 8 GB Pi 4 has and no part of this kernel touches (the kernel, the apps and the firmware live in the first GiB,
   the apps' heap addresses end at 2 GiB, the Pi's devices begin near 4 GiB). It is read the first time she is asked something
   with no network, straight from the card in long runs (the sector cache is for small things), and then stays.
   All of this runs as a nettask beside the desktop: llm_rest is where the desktop gets its turn. */
#include "llm.h"
#include "emmc.h"
#include "../../drivers/fat.h"
#define AT   0x80000000UL
#define AT_END 0xC0000000UL             /* the last of it that is mapped as memory */
#define RUN  (128u << 10)               /* read in one go: about 8 ms of the card, then the desktop's turn */

void kputs(const char *s); void kdec(unsigned v);
extern void (*net_idle)(void); extern int net_abort;
int llm_quit(void);                     /* ask.c: Esc, or a sign-out */
static int loaded, spoilt;              /* spoilt: the card's file is damaged, as good as none until another comes */

void llm_rest(void) { if (net_idle) net_idle(); }
int llm_stop(void) { return net_abort || llm_quit(); }

#ifdef PI_BUILD
extern volatile unsigned mbox[36]; int mbox_call(void);
static unsigned long ram_end(void) {    /* the board's revision code says how much memory it has: bits 20 to 22, 256 MB doubled that often */
    mbox[0] = 7 * 4; mbox[1] = 0; mbox[2] = 0x00010002; mbox[3] = 4; mbox[4] = 0; mbox[5] = 0; mbox[6] = 0;
    if (!mbox_call() || !(mbox[4] & 0x80000000u) || !(mbox[5] >> 23 & 1)) return 0;
    return 256UL << 20 << (mbox[5] >> 20 & 7);
}
#else
unsigned long virt_ram_end(void);       /* main.c */
static unsigned long ram_end(void) { return virt_ram_end(); }
#endif

static int into_jt(unsigned *was) { if (!sd_ready()) return 0; *was = fat_cwd_get(); fat_cwd_set(0); if (sd_enter_jt(0)) return 1; fat_cwd_set(*was); return 0; }
unsigned char *llm_memory(unsigned long *room) {
    static unsigned long top; if (!top) { top = ram_end(); if (top > AT_END) top = AT_END; }
    *room = top > AT ? top - AT : 0; return *room ? (unsigned char *)AT : 0;
}
int llm_take(unsigned size) {
    unsigned long room; unsigned char *m = llm_memory(&room); loaded = 0;
    int r = size ? llm_open(m, size, room) : 0; loaded = size && !r; spoilt = 0; return r;
}
int llm_have(void) {
    unsigned was, lba; if (loaded) return 1;
    if (spoilt || llm_getting()) return 0;        /* its memory is where the new one is arriving */
    if (!into_jt(&was)) return 0;
    int n = fat_extent(LLM_FILE, 0, 512, &lba); fat_cwd_set(was);
    return n > 0;
}
static int load(void) {                 /* 0, or llm_answer's reasons */
    unsigned long room; unsigned char *m = llm_memory(&room);
    static unsigned head[64]; unsigned was, at = 0, lba; int r = -3;
    if (!into_jt(&was)) return -1;
    if (fat_read_at(LLM_FILE, 0, head, sizeof head) != (int)sizeof head || head[0] != 0x4D4C544A) goto out;
    unsigned size = head[21]; r = -2;
    if (size > room) goto out;
    r = -5;
    while (at < size) {
        int n = fat_extent(LLM_FILE, at, RUN, &lba);
        if (n <= 0) { r = -3; goto out; }   /* shorter than its header says: a copy that did not finish */
        if (!sd_read_run(lba, ((unsigned)n + 511) / 512, m + at)) goto out;
        at += (unsigned)n; llm_rest();
        if (llm_stop()) { r = -6; goto out; }
    }
    unsigned long sum = 0;              /* a card can return the wrong bytes with no error: the header says what they add up to */
    for (unsigned long i = 256; i < size; i += 8) {
        if (i + 8 <= size) sum += *(unsigned long *)(void *)(m + i);
        else for (unsigned k = 0; i + k < size; k++) sum += (unsigned long)m[i + k] << 8 * k;
        if (!(i & 0x7FFFFF)) llm_rest();
    }
    r = sum == ((unsigned long)head[23] << 32 | head[22]) ? llm_take(size) : -3;
out:
    spoilt = r == -3;
    fat_cwd_set(was);
    return r;
}
static const char SYSTEM[] = "You are Samantha, the friendly assistant on a computer whose operating system is called Joshua Tree. You have no internet right now. Answer in one or two short sentences.";
int llm_answer(const char *q, unsigned n, char *out, unsigned cap, struct llm_stat *st) {
    int r = loaded ? 0 : load();
    return r ? r : llm_chat(SYSTEM, q, n, out, cap, st);
}
int llm_loaded(void) { return loaded; }
