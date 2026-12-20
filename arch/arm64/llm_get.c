/* llm_get.c: `llm get`, Samantha's model over the Pi's own Wi-Fi and onto its card (28.1.0), with no computer beside it.

   Half a gigabyte takes a while, so it runs behind everything (nettask_behind): whoever else wants the network has it at once,
   and this goes on from its last byte after, as it does when the connection breaks. The file comes straight into the memory it
   will run from, is held to the hash below, and only then goes to the card, its first piece last: until that one is written
   the file on the card has no header and is nobody's model. */
#include "llm.h"
#include "stt.h"
#include "nettask.h"
#include "emmc.h"
#include "../../drivers/fat.h"
#include "bearssl.h"
#ifndef STT_URL
#ifndef LLM_URL                         /* 28.1.0: her hearing, 54 MB, comes first: the same way, the same button */
#define STT_URL "https://github.com/nulljosh/joshuatree/releases/download/hearing-1/HEARING.STT"
#else
#define STT_URL ""                      /* the check of the chat model's download alone */
#endif
#define STT_SHA "2404d21130dcdab1bf5696eeb58102f6e9c0baac1e2618bce1a311f8c87fa75b"   /* 54,493,696 bytes, as .github/workflows/hearing.yml makes it */
#endif
#ifndef LLM_URL
#define LLM_URL "https://github.com/nulljosh/joshuatree/releases/download/model-1/SAMANTHA.LLM"
#define LLM_SHA "f9c0f1690ea6f2a41cf1ac8c5ac7768c68f5381bf80de4f5055ec39e7ca3bc34"   /* 526,702,912 bytes, as .github/workflows/model.yml makes it */
#endif
#ifndef RUN
#define RUN   (128u << 10)
#endif
#define STUCK 6

extern void (*cmd_out)(const char *s); void cmd_dec(unsigned v); void uart_puts(const char *s);
extern void (*net_idle)(void); extern void (*net_progress)(const char *reply, unsigned have); extern int net_abort;
int browser_get_from(const char *url, char *buf, unsigned cap, unsigned from, unsigned *have, unsigned *whole);   /* browser.c */
int wifi_rejoin(void); unsigned ticks(void); void menubar_notify(const char *message); int sudo_may_write(void);

static enum { IDLE, FETCH, PROVE, ROOM, SAVE } at;
static const struct { const char *url, *sha, *file; } M[2] = { { STT_URL, STT_SHA, STT_FILE }, { LLM_URL, LLM_SHA, LLM_FILE } };
static int which;                       /* the one on its way */
static int missing(void) { return M[0].url[0] && !model_on_card(STT_FILE) && stt_sound() ? 0 : !model_on_card(LLM_FILE) ? 1 : -1; }
int llm_get_left(void) { return missing() >= 0; }
static unsigned have, whole, done, stuck, wait_from, told;
static int waiting;
static unsigned long cap;
static br_sha256_context sha;

static const char *said = "";
int llm_getting(void) { return at != IDLE; }
const char *llm_get_said(void) { return said; }
int llm_get_where(unsigned *kb, unsigned *all) { *kb = done / 1000; *all = whole / 1000; return at == IDLE ? 0 : at == FETCH ? 1 : at == PROVE ? 2 : 3; }
static void end(const char *why) { at = IDLE; said = why; uart_puts("llm get: "); uart_puts(why); uart_puts("\n"); menubar_notify(why); llm_get_changed(); }
static void progress(const char *reply, unsigned n) { (void)reply; done = have + n; }
static void prove(void) { at = PROVE; done = 0; br_sha256_init(&sha); }
void llm_get_lost(void) { if (at == IDLE) have = whole = 0; }
static void fetch(void) {
    unsigned was = have; net_progress = progress;
    int st = browser_get_from(M[which].url, (char *)llm_memory(&cap), (unsigned)cap, have, &have, &whole);
    net_progress = 0; done = have;
    if (st > 0 && st != 200 && st != 206) { end(st == 404 ? "The model isn't there to download" : "The model's download was refused"); return; }
    if (st > 0 && whole && have >= whole) { prove(); return; }
    if (whole > cap) { end("The model needs a Pi with 4 GB of memory"); return; }
    if (net_abort) return;              /* somebody else's turn on the network: nothing is wrong with it */
    stuck = have > was ? 0 : stuck + 1;
    if (stuck >= STUCK) { end("The model's download stopped. Type llm get to go on"); return; }
    if (stuck == 2 || stuck == 4) wifi_rejoin();
    waiting = 1; wait_from = ticks();
}
static void work(void) {
    unsigned char *m = llm_memory(&cap);
    if (at == FETCH) fetch();
    while (at == PROVE && !net_abort) {
        unsigned n = whole - done < RUN ? whole - done : RUN;
        br_sha256_update(&sha, m + done, n); done += n; llm_rest();
        if (done < whole) continue;
        unsigned char d[32]; br_sha256_out(&sha, d); int same = 1;
        for (int i = 0; i < 32; i++) same &= M[which].sha[2 * i] == "0123456789abcdef"[d[i] >> 4] && M[which].sha[2 * i + 1] == "0123456789abcdef"[d[i] & 15];
        if (!same) { have = whole = 0; end("The download isn't the right file, so it was thrown away"); return; }
        at = ROOM;
    }
    if (at == SAVE || at == ROOM) {
        unsigned was = fat_cwd_get(), lba; fat_cwd_set(0);
        if (!sd_enter_jt(1)) end("There's no card to save the model on");
        else if (at == ROOM) {
            static const unsigned char none[512] __attribute__((aligned(64)));   /* an older file's header may still lie there */
            if (!fat_reserve(M[which].file, whole)) end("The card has no room for the model");
            else if (fat_extent(M[which].file, 0, 512, &lba) <= 0 || !sd_write_run(lba, 1, none)) end("The card stopped taking the model");
            else { at = SAVE; done = 0; for (unsigned i = whole; i & 511; i++) m[i] = 0; }
        }
        while (at == SAVE && !net_abort) {   /* RUN to the end, then 0 to RUN */
            int last = done + RUN >= whole; unsigned from = last ? 0 : done + RUN, most = last && RUN > whole ? whole : RUN;
            int n = fat_extent(M[which].file, from, most, &lba);
            if (n <= 0 || !sd_write_run(lba, ((unsigned)n + 511) / 512, m + from)) { end("The card stopped taking the model"); break; }
            if (last) {   /* the header's piece may itself lie in two places */
                for (unsigned o = (unsigned)n; o < most && n > 0; o += (unsigned)n)
                    if ((n = fat_extent(M[which].file, o, most - o, &lba)) <= 0 || !sd_write_run(lba, ((unsigned)n + 511) / 512, m + o)) { end("The card stopped taking the model"); n = 0; }
                if (n <= 0) break;
                have = 0;
                if (which == 0) {       /* her ears are in: on to the rest of her, if that is still to come */
                    stt_drop();
                    if (missing() == 1) { uart_puts("llm get: Samantha can hear without the internet now\n"); which = 1; whole = done = stuck = told = 0; at = FETCH; }
                    else end("Samantha can hear without the internet now");
                } else end(llm_take(whole) ? "The model on the card doesn't fit this version" : "Samantha can answer without the internet now");
                break;
            }
            done += (unsigned)n; llm_rest();
        }
        fat_cwd_set(was);
    }
}
static void mb(unsigned b) { cmd_dec(b / 1000000); cmd_out("."); cmd_dec(b / 100000 % 10); }
int llm_get_say(void) {   /* `llm` and `llm get`, while one is under way */
    if (at == IDLE) return 0;
    if (at == FETCH) { cmd_out("llm: "); mb(done); if (whole) { cmd_out(" of "); mb(whole); } cmd_out(" MB of the model is here\n"); }
    else cmd_out(at == PROVE ? "llm: checking the model\n" : "llm: saving the model on the card\n");
    return 1;
}
/* It comes by itself (Joshua, 2026-12-19): once a start, a minute after the desktop, when the Pi is online, has the memory
   and something is missing. Stop is remembered on the card (NOMODEL.TXT); Download, or `llm get`, forgets that. */
#define NO_FILE "NOMODEL.TXT"
int sd_write(const char *name, const void *data, unsigned len); unsigned net_get_gateway(void);
static int by_itself;
static int unwanted(void) { char b[2]; unsigned was = fat_cwd_get(); fat_cwd_set(0); int r = sd_enter_jt(0) && fat_read_file(NO_FILE, b, sizeof b) >= 0; fat_cwd_set(was); return r; }
static void want(int on) { if (sd_ready() && on == unwanted()) { if (on) sd_remove(NO_FILE); else sd_write(NO_FILE, "stopped\n", 8); } }
void llm_get(void) {
    if (llm_get_say()) return;
    if (!by_itself && sudo_may_write()) want(1);
    said = !by_itself && !sudo_may_write() ? "Only an admin adds the model" : !sd_ready() ? "There's no card to save the model on" : !llm_memory(&cap) ? "The model needs a Pi with 4 GB of memory" : "";
    if (said[0]) { cmd_out("llm: "); cmd_out(said); cmd_out("\n"); return; }
    int next = missing(); if (next < 0) next = 1;      /* both are here: the chat model again */
    if (next != which) { which = next; have = whole = 0; }
    llm_take(0);
    stuck = waiting = 0; done = have; at = FETCH; told = 0;
    if (whole && have >= whole) { prove(); cmd_out("llm: the model is here already, checking it and saving it on the card\n"); return; }   /* the card was full, or out */
    cmd_out(have ? "llm: going on with the model's download\n" : which ? "llm: downloading the model, about 530 MB. You can go on working; llm says how far it is\n"
        : "llm: downloading her hearing, about 55 MB, and then the model. You can go on working; llm says how far it is\n");
}
void llm_get_stop(void) {
    if (at == IDLE) { cmd_out("llm: nothing is downloading\n"); return; }
    if (!sudo_may_write()) { cmd_out("llm: only an admin stops it\n"); return; }
    if (nettask_doing(work)) nettask_stop();
    want(0);
    int f = at == FETCH; at = IDLE;
    cmd_out(f ? "llm: stopped. llm get goes on from here until you restart\n" : "llm: stopped\n");
}
void llm_get_auto(unsigned after) {   /* the Pi's main loop: after so many ticks online */
    static int tried; static unsigned since;
    if (tried || at != IDLE || nettask_running() || !net_get_gateway()) return;
    if (!since) since = ticks() | 1;
    if (ticks() - since < after) return;
    tried = 1;
    if (!sd_ready() || missing() < 0 || !llm_memory(&cap) || unwanted()) return;
    by_itself = 1; llm_get(); by_itself = 0;
    if (at != IDLE) menubar_notify("Downloading Samantha for offline use");
}
void llm_get_poll(void) {   /* ask_poll, every pass of the main loop */
    static unsigned drawn;
    if (at != IDLE && ticks() - drawn >= 50) { drawn = ticks(); llm_get_changed(); }
    if (at == IDLE || nettask_running() || (waiting && ticks() - wait_from < 100)) return;
    waiting = 0;
    if (at == FETCH && whole && have / (whole / 10 + 1) != told) { told = have / (whole / 10 + 1); llm_get_say();
        if (told) { char b[] = "Samantha's hearing: 00%"; const char *m = "Samantha's model: 00%"; if (which) for (int i = 0; (b[i] = m[i]); i++) {} for (int i = 0; b[i]; i++) if (b[i] == '0') { b[i] = (char)('0' + told); break; } menubar_notify(b); } }
    llm_take(0);                        /* a question asked just before may have loaded the old model there since */
    nettask_behind(work);
}
