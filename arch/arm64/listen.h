/* listen.h: an app that writes down what it hears (30.62.0, JT_SYS_LISTEN; Echo). ask.c includes it: the microphone and the model are
   the ones she hears with, and only one of the two has them at a time.
   The app starts and stops it and is given words, never sound. Sound goes round a tape above the model (llm_card.c stt_tape, about two
   minutes), hearcut.h cuts it at the pauses and stt.c writes each piece beside the desktop, so words come while the person still talks.
   Nothing leaves this computer: with no model on the card there are no words, and no service is asked. The mark is in the menu bar
   while it records. It ends, and tape and words are wiped, when the app has the last words, when it closes, and at a sign-out. */
#include "hearcut.h"
void uart_puts(const char *s); void uart_dec(unsigned v);
#define LN_Q 32
struct jt_hear { int state; unsigned level, got, all; char words[1008]; };   /* user/jtsys.h's */
static struct {
    int slot, on, busy, done, tries, err, heard, qn; unsigned w, began, fake, level;   /* slot: whose, + 1. fake: the test build's recording, played in as time goes */
    struct cut c; struct { unsigned a, b; } q[LN_Q];
    unsigned piece, n; char words[1008], out[480];
} ln;
static void ln_mic(int on) { usb_mic_arm(on); menubar_mic(on); uart_puts(on ? "listen: on\n" : "listen: off\n"); }
static void ln_work(void) { struct stt_stat st; ln.heard = stt_words(ln.piece, ln.out, sizeof ln.out, &st); ln.done = 1;
    if (ln.heard >= 0) { uart_puts("listen: "); uart_dec(ln.piece / 16); uart_puts(" ms of sound in "); uart_dec(st.ms_in + st.ms_out); uart_puts(" ms\n"); } }
static void ln_drop(void) {
    if (!ln.slot) return;
    if (nettask_doing(ln_work)) nettask_stop();
    if (ln.on) ln_mic(0);
    unsigned used = ln.fake > ln.w ? ln.fake : ln.w; short *tape = stt_tape();
    if (tape && used) { accounts_wipe(tape, (used < TAPE_N ? used : TAPE_N) * 2); accounts_wipe(stt_sound(), STT_MAX * 2); }
    accounts_wipe(&ln, sizeof ln);
}
void listen_gone(unsigned slot) { if (ln.slot == (int)slot + 1) ln_drop(); }   /* main.c: the app ended */
static void ln_take(void) {              /* what the microphone has, onto the tape */
    short *tape = stt_tape();
    if (ln.fake) { unsigned t = (ticks() - ln.began) * 160; ln.w = t < ln.fake ? t : ln.fake; ln.level = 9000; return; }
    for (unsigned room, got = 1; got; ln.w += got) { room = TAPE_N - ln.w % TAPE_N; got = usb_mic_take(tape + ln.w % TAPE_N, room); }
    unsigned p = usb_mic_peak(); ln.level = p > ln.level ? p : ln.level * 7 / 8;
}
static void ln_stop(int err) { if (!ln.on) return; ln_take(); ln.on = 0; ln.err = err; ln_mic(0); }
static void listen_poll(void) {          /* ask_poll, every pass of the main loop */
    if (!ln.slot) return;
    if (ln.on) {
        ln_take();
        if (!ln.fake && !usb_mic_ok()) ln_stop(-19);                                      /* it was pulled out */
        else if (ln.w - (ln.qn ? ln.q[0].a : ln.c.from) > TAPE_N - STT_MAX) ln_stop(-28);   /* two minutes behind: stopping loses nothing, going on would */
    }
    while (ln.qn < LN_Q && cut_next(&ln.c, stt_tape(), TAPE_N, ln.w, !ln.on, &ln.q[ln.qn].a, &ln.q[ln.qn].b)) ln.qn++;
    if (ln.busy && ln.done) {
        ln.busy = 0;
        if (ln.heard == -6 && ++ln.tries < 4) return;   /* somebody else needed the task: this piece again */
        if (ln.heard < 0 && ln.heard != -6) { ln_stop(-5); ln.err = -5; ln.qn = 0; ln.c.from = ln.c.at = ln.w; ln.c.loud = 0; return; }   /* the model is no good: so is every other piece */
        if (ln.heard > 0 && ln.n) ln.words[ln.n++] = ' ';
        for (int i = 0; i < ln.heard; i++) {
            const char *w = ln.out + i;
            if (*w >= 32 && *w < 127) ln.words[ln.n++] = *w;
            else if (i + 2 < ln.heard && (unsigned char)w[0] == 0xE2 && (unsigned char)w[1] == 0x80 && (unsigned char)w[2] == 0x99) ln.words[ln.n++] = '\'';
        }
        ln.tries = 0; ln.qn--; for (int i = 0; i < ln.qn; i++) ln.q[i] = ln.q[i + 1];
    }
    /* her own questions go first, and there has to be room for this piece's words */
    if (ln.busy || !ln.qn || nettask_live() || sam_state || ac->pending || ln.n + sizeof ln.out + 2 > sizeof ln.words) return;
    short *to = stt_sound(), *tape = stt_tape(); ln.piece = ln.q[0].b - ln.q[0].a;
    for (unsigned i = 0; i < ln.piece; i++) to[i] = tape[(ln.q[0].a + i) % TAPE_N];
    ln.busy = 1; ln.done = 0; stop_flag = 0;
    if (!nettask_local(ln_work)) ln_work();
}
/* op 0 looks: how it stands, and the words since the last look. 1 starts. 2 stops: words may still come, until a look says 0. */
long listen_call(unsigned long op, unsigned long buf, unsigned slot) {
    int mine = ln.slot == (int)slot + 1;
    int why = ln.slot && !mine ? -16 : vm_state >= 3 ? -16 : !stt_tape() ? -12 : !stt_have() ? -2 : !hear_fake(0, 0) && !usb_mic_ok() ? -19 : 0;
    if (op == 2) { if (mine) ln_stop(0); return 0; }
    if (op == 1) {
        if (mine || why) return mine ? -16 : why;
        accounts_wipe(&ln, sizeof ln); cut_begin(&ln.c);
        ln.slot = (int)slot + 1; ln.on = 1; ln.began = ticks(); ln.fake = hear_fake(0, 0) ? hear_fake(stt_tape(), TAPE_N) : 0;
        ln_mic(1); return 0;
    }
    if (op) return -22;
    struct jt_hear *h = (struct jt_hear *)buf; int llm_get_where(unsigned *kb, unsigned *all);
    h->level = 0; h->got = h->all = 0; h->words[0] = 0; h->state = why;
    if (why == -2 && llm_get_where(&h->got, &h->all) != 1) h->got = h->all = 0;
    if (!mine) return 0;
    for (unsigned i = 0; i < ln.n; i++) h->words[i] = ln.words[i];
    h->words[ln.n] = 0; ln.n = 0; h->level = ln.on ? ln.level : 0;
    h->state = ln.on ? 1 : ln.busy || ln.qn ? 2 : ln.err;
    if (h->state <= 0) ln_drop();        /* those were the last of them */
    return 0;
}
