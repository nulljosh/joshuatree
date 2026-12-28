/* llm_card.c: JT/SAMANTHA.LLM, the model llm.c runs, from the card into memory, and the answer to one question (28.1.0).

   The model is half a gigabyte and the kernel's heap is not, so it goes where nothing else does: from 2 GiB up, which every
   4 GB and 8 GB Pi 4 has and no part of this kernel touches (the kernel, the apps and the firmware live in the first GiB,
   the apps' heap addresses end at 2 GiB, the Pi's devices begin near 4 GiB). It is read the first time she is asked something
   with no network, straight from the card in long runs (the sector cache is for small things), and then stays.
   All of this runs as a nettask beside the desktop: llm_rest is where the desktop gets its turn. */
#include "llm.h"
#include "stt.h"
#include "emmc.h"
#include "../../drivers/fat.h"
#define AT   0x80000000UL
#define AT_END 0xC0000000UL             /* the last of it that is mapped as memory */
#define STT_ROOM  (144ul << 20)          /* stt.c's 108 MB of numbers, and what it works in */
#define STT_SOUND (((unsigned long)STT_MAX * 2 + 4095) & ~4095ul)   /* at the end of that: what was said */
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
static unsigned long model_top(void) { static unsigned long top; if (!top) { top = ram_end(); if (top > AT_END) top = AT_END; } return top; }
static unsigned char *stt_memory(void);
unsigned char *llm_memory(unsigned long *room) {
    unsigned long top = model_top();
    *room = top > AT ? top - AT - (stt_memory() ? STT_ROOM : 0) : 0; return *room ? (unsigned char *)AT : 0;
}
int llm_take(unsigned size) {
    unsigned long room; unsigned char *m = llm_memory(&room); loaded = 0;
    int r = size ? llm_open(m, size, room) : 0; loaded = size && !r; spoilt = 0; return r;
}
int llm_have(void) {
    if (loaded) return 1;
    return !spoilt && !llm_getting() && model_on_card(LLM_FILE);   /* while one is arriving, its memory is taken */
}
/* a whole model file into mem, or to the very end of its room (stt.c opens its own out over it). 0, or llm_answer's reasons */
int model_read(const char *file, unsigned magic, unsigned char *mem, unsigned long room, int at_end, unsigned *whole) {
    static unsigned head[64]; unsigned was, at = 0, lba; int r = -3; unsigned char *m = mem;
    if (!into_jt(&was)) return -1;
    if (fat_read_at(file, 0, head, sizeof head) != (int)sizeof head || head[0] != magic) goto out;
    unsigned size = head[21]; r = -2;
    if (size > room) goto out;
    if (at_end) m += room - size; else llm_get_lost();
    r = -5;
    while (at < size) {
        int n = fat_extent(file, at, RUN, &lba);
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
    *whole = size; r = sum == ((unsigned long)head[23] << 32 | head[22]) ? 0 : -3;
out:
    fat_cwd_set(was);
    return r;
}
int model_on_card(const char *file) {
    unsigned was, magic = 0; if (!into_jt(&was)) return 0;
    int n = fat_read_at(file, 0, &magic, 4); fat_cwd_set(was); return n == 4 && (magic == 0x4D4C544A || magic == 0x5453544A);
}
int llm_stock(void) {   /* by the name in its header: a model somebody made and put there has another, and is theirs */
    static const char stock[] = "Qwen2.5-0.5B-Instruct"; char name[sizeof stock]; unsigned was, i = 0;
    if (!model_on_card(LLM_FILE) || !into_jt(&was)) return 0;
    int n = fat_read_at(LLM_FILE, 128, name, sizeof name); fat_cwd_set(was);
    while (n == (int)sizeof name && i < sizeof name && name[i] == stock[i]) i++;
    return i == sizeof name;
}
static int load(void) {
    unsigned long room; unsigned char *m = llm_memory(&room); unsigned size = 0;
    int r = model_read(LLM_FILE, 0x4D4C544A, m, room, 0, &size); if (!r) r = llm_take(size);
    spoilt = r == -3; return r;
}

/* ---- her hearing (28.1.0), stt.c: its own piece of that memory, the last of it, when there is enough for both ---- */
static int ears, deaf;                  /* it is open; deaf: the file is damaged */
static unsigned char *stt_memory(void) { unsigned long top = model_top(); return top > AT && top - AT >= 2 * STT_ROOM ? (unsigned char *)(top - STT_ROOM) : 0; }
#define STT_WORK (STT_ROOM - STT_SOUND - TAPE_N * 2ul)   /* 30.62.0: the numbers' part; the tape lies between them and the sound */
short *stt_tape(void) { unsigned char *m = stt_memory(); return m ? (short *)(void *)(m + STT_WORK) : 0; }
short *stt_sound(void) { unsigned char *m = stt_memory(); return m ? (short *)(void *)(m + STT_ROOM - STT_SOUND) : 0; }
void stt_drop(void) { ears = deaf = 0; }   /* another file is on its way */
int stt_have(void) { return ears || (!deaf && stt_memory() && model_on_card(STT_FILE)); }
int stt_loaded(void) { return ears; }
int stt_words(unsigned n, char *out, unsigned cap, struct stt_stat *st) {   /* what is in stt_sound(), as words */
    if (!ears) {
        unsigned char *m = stt_memory(); unsigned size = 0; if (!m) return -2;
        int r = model_read(STT_FILE, 0x5453544A, m, STT_WORK, 1, &size); if (!r) r = stt_open(m, STT_WORK, size);
        deaf = r == -3; if (r) return r;
        ears = 1;
    }
    return stt_hear(stt_sound(), n, out, cap, st);
}
static const char SYSTEM[] = "You are Samantha, the friendly assistant on a computer whose operating system is called Joshua Tree. You have no internet right now. Answer in one or two short sentences.";
int llm_answer(const char *q, unsigned n, char *out, unsigned cap, struct llm_stat *st) {
    int r = loaded ? 0 : load();
    return r ? r : llm_chat(SYSTEM, q, n, out, cap, st);
}
int llm_loaded(void) { return loaded; }
