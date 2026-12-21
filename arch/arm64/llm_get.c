/* llm_get.c: `llm get`, Samantha's model over the Pi's own Wi-Fi and onto its card (28.1.0), with no computer beside it.

   Half a gigabyte takes a while, so it runs behind everything (nettask_behind): whoever else wants the network has it at once,
   and this goes on from its last byte after, as it does when the connection breaks. The file comes straight into the memory it
   will run from, is held to the hash below, and only then goes to the card, its first piece last: until that one is written
   the file on the card has no header and is nobody's model.
   2026-12-19: a restart no longer costs the download. Every KEEP bytes the connection is let go and what is new goes to its
   place on the card; HALF_FILE says how much is there, with the header the file itself must not have yet. The next start
   reads it back and goes on. The hash is still taken over the whole, and the whole still written, at the end. */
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
#define LLM_URL "https://github.com/nulljosh/joshuatree/releases/download/model-2/SAMANTHA.LLM"
#define LLM_SHA "ff145ffcceccd25478a98115a4471c2df0eed9cdbba03f9285146e87f4852d4a"   /* 526,702,912 bytes, taught by .github/workflows/samantha.yml, run 50602445821 */
#endif
#ifndef RUN
#define RUN   (128u << 10)
#endif
#define STUCK 12                        /* tries with nothing new, 1 s apart, then 2, 4 and up to a minute: about eight minutes */
#ifndef KEEP
#define KEEP  (32u << 20)
#endif
#define HALF_FILE "MODEL.GET"

extern void (*cmd_out)(const char *s); void cmd_dec(unsigned v); void uart_puts(const char *s); void uart_dec(unsigned v);
extern void (*net_idle)(void); extern void (*net_progress)(const char *reply, unsigned have); extern int net_abort;
int browser_get_from(const char *url, char *buf, unsigned cap, unsigned from, unsigned *have, unsigned *whole);   /* browser.c */
int wifi_rejoin(void); unsigned ticks(void); void menubar_notify(const char *message); int sudo_may_write(void);

static enum { IDLE, FETCH, PROVE, ROOM, SAVE } at;
static const struct { const char *url, *sha, *file; } M[2] = { { STT_URL, STT_SHA, STT_FILE }, { LLM_URL, LLM_SHA, LLM_FILE } };
static int which;                       /* the one on its way */
static int missing(void) { return M[0].url[0] && !model_on_card(STT_FILE) && stt_sound() ? 0 : !model_on_card(LLM_FILE) || llm_stock() ? 1 : -1; }   /* 30.3.0: the untaught model gives way to Samantha's own, and stays until hers is whole */
int llm_get_left(void) { return missing() >= 0; }
static unsigned have, whole, done, stuck, wait_from, told;
static int waiting, look, paused;      /* look: the card may hold the start of it; paused: we let the connection go, to save */
static unsigned kept, mark;             /* how much of it the card holds; what we had when that was last tried */
extern int con_quiet;
static unsigned long cap;
static br_sha256_context sha;

static const char *said = "";
static void no_use(const char *why);
int llm_getting(void) { return at != IDLE; }
const char *llm_get_said(void) { return said; }
int llm_get_where(unsigned *kb, unsigned *all) { *kb = done / 1000; *all = (whole ? whole : M[which].url[0] && M[which].url[4] == 's' ? which ? 526702912u : 54493696u : 0) / 1000;   /* before the server has said: what the release holds */ return at == IDLE ? 0 : at == FETCH ? 1 : at == PROVE ? 2 : 3; }
static void end(const char *why) { at = IDLE; said = why; uart_puts("llm get: "); uart_puts(why); uart_puts("\n"); menubar_notify(why); llm_get_changed(); }
static void progress(const char *reply, unsigned n) { (void)reply; done = have + n; if (have + n - mark >= KEEP && !net_abort) paused = net_abort = 1; }   /* 30.19.2: since the last save, not in this one piece: a hand on the mouse cuts pieces short */
static const unsigned char none[512] __attribute__((aligned(64)));   /* an older file's header may still lie there */
static struct { char sha[64]; unsigned have, whole; unsigned char pad[440], first[512]; } half __attribute__((aligned(64)));
static void keep(void) {                /* what has come since the last time, to its place on the card */
    unsigned upto = have & ~511u, from = kept ? kept : 512, lba; unsigned char *m = llm_memory(&cap); const char *f = M[which].file;
    if (!whole || upto >= whole || upto <= from || model_on_card(f)) return;   /* a model that works stays until the new one is whole */
    unsigned was = fat_cwd_get(); fat_cwd_set(0);
    if (!sd_enter_jt(1)) goto out;
    if (!kept) {
        fat_delete(HALF_FILE);
        if (!fat_reserve(f, whole)) { no_use("The card has no room for the model"); goto out; }
        if (fat_extent(f, 0, 512, &lba) <= 0 || !sd_write_run(lba, 1, none)) goto out;
    }
    while (from < upto) {
        int n = fat_extent(f, from, upto - from < RUN ? upto - from : RUN, &lba);
        if (n <= 0 || !sd_write_run(lba, (unsigned)n / 512, m + from)) { kept = 0; goto out; }
        from += (unsigned)n; llm_rest();
    }
    for (int i = 0; i < 64; i++) half.sha[i] = M[which].sha[i];
    for (int i = 0; i < 512; i++) half.first[i] = m[i];
    half.have = upto; half.whole = whole;
    if (fat_replace_file(HALF_FILE, &half, sizeof half)) { kept = upto; con_quiet = 1; uart_puts("llm get: on the card so far, "); uart_dec(kept); uart_puts(" bytes\n"); }
out:
    fat_cwd_set(was);
}
static void find(void) {                /* the start of it, from before a restart */
    unsigned was = fat_cwd_get(), lba, at_ = 512; unsigned char *m = llm_memory(&cap); const char *f = M[which].file;
    kept = 0; fat_cwd_set(0);
    int ok = sd_enter_jt(0) && fat_read_at(HALF_FILE, 0, &half, sizeof half) == (int)sizeof half;
    for (int i = 0; ok && i < 64; i++) ok = half.sha[i] == M[which].sha[i];
    ok = ok && half.whole <= cap && half.have < half.whole && half.have > 512 && !(half.have & 511) && fat_extent(f, half.have, 512, &lba) > 0;
    while (ok && at_ < half.have && !net_abort) {
        int n = fat_extent(f, at_, half.have - at_ < RUN ? half.have - at_ : RUN, &lba);
        ok = n > 0 && sd_read_run(lba, (unsigned)n / 512, m + at_); at_ += ok ? (unsigned)n : 0; llm_rest();
    }
    fat_cwd_set(was);
    if (net_abort) return;              /* somebody else's turn: from the top after it */
    look = 0;
    if (!ok) return;
    for (int i = 0; i < 512; i++) m[i] = half.first[i];
    kept = done = have = mark = half.have; whole = half.whole;
}
static void prove(void) { at = PROVE; done = 0; br_sha256_init(&sha); }
static int alone;                       /* nobody asked for this one */
static int sd_flag(int on);
static void no_use(const char *why) { if (alone) sd_flag(0); end(why); }   /* trying again by itself would only fetch it all again */
void llm_get_lost(void) { if (at == IDLE) have = whole = 0; }
static void fetch(void) {
    unsigned was = have; paused = 0; net_progress = progress;
    int st = browser_get_from(M[which].url, (char *)llm_memory(&cap), (unsigned)cap, have, &have, &whole);
    net_progress = 0; done = have; if (paused) net_abort = 0;
    if (st == 404) { end("The model isn't there to download"); return; }
    int refused = st > 0 && st != 200 && st != 206;   /* a busy server says this too: it counts as a try */
    if (st > 0 && whole && have >= whole) { prove(); return; }
    if (whole > cap) { no_use("The model needs a Pi with 4 GB of memory"); return; }
    if (net_abort) return;              /* somebody else's turn on the network: nothing is wrong with it */
    stuck = have > was ? 0 : stuck + 1;
    keep(); mark = have; if (at != FETCH || (paused && !stuck)) return;
    if (stuck >= STUCK) { end(refused ? "The model's download was refused. Type llm get to try again" : "The model's download stopped. Type llm get to go on"); return; }
    if (!alone && !refused && (stuck == 2 || stuck == 4)) wifi_rejoin();   /* it holds the desktop, so only for somebody who asked */
    waiting = 1; wait_from = ticks();
}
static void work(void) {
    unsigned char *m = llm_memory(&cap);
    if (at == FETCH && look) find();
    if (at == FETCH && !look) fetch();
    while (at == PROVE && !net_abort) {
        unsigned n = whole - done < RUN ? whole - done : RUN;
        br_sha256_update(&sha, m + done, n); done += n; llm_rest();
        if (done < whole) continue;
        unsigned char d[32]; br_sha256_out(&sha, d); int same = 1;
        for (int i = 0; i < 32; i++) same &= M[which].sha[2 * i] == "0123456789abcdef"[d[i] >> 4] && M[which].sha[2 * i + 1] == "0123456789abcdef"[d[i] & 15];
        if (!same) { if (kept) { sd_remove(HALF_FILE); sd_remove(M[which].file); } have = whole = kept = 0; no_use("The download isn't the right file, so it was thrown away"); return; }
        at = ROOM;
    }
    if (at == SAVE || at == ROOM) {
        unsigned was = fat_cwd_get(), lba; fat_cwd_set(0);
        if (!sd_enter_jt(1)) end("There's no card to save the model on");
        else if (at == ROOM) {
            if (!fat_reserve(M[which].file, whole)) no_use("The card has no room for the model");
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
                have = kept = 0; fat_delete(HALF_FILE);
                if (which == 0) {       /* her ears are in: on to the rest of her, if that is still to come */
                    stt_drop();
                    if (missing() == 1) { uart_puts("llm get: Samantha can hear without the internet now\n"); which = look = 1; whole = done = stuck = told = 0; at = FETCH; }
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
    if (at == IDLE) { if (said[0]) { cmd_out("llm: "); cmd_out(said); cmd_out("\n"); } return 0; }   /* how the last one ended */
    if (at == FETCH) { cmd_out("llm: "); mb(done); if (whole) { cmd_out(" of "); mb(whole); } cmd_out(" MB of the model is here\n"); }
    else cmd_out(at == PROVE ? "llm: checking the model\n" : "llm: saving the model on the card\n");
    return 1;
}
/* It comes by itself (Joshua, 2026-12-19): a minute after the Pi is online, when it has the memory and something is missing,
   and ten minutes after a try that the network ended. No room, or a wrong file, counts as Stop: it would only go wrong again. Stop is remembered on the card (NOMODEL.TXT); Download, or `llm get`, forgets that. */
#define NO_FILE "NOMODEL.TXT"
int sd_write(const char *name, const void *data, unsigned len); unsigned net_get_gateway(void);
static int by_itself;
static int unwanted(void) { char b[2]; unsigned was = fat_cwd_get(); fat_cwd_set(0); int r = sd_enter_jt(0) && fat_read_file(NO_FILE, b, sizeof b) >= 0; fat_cwd_set(was); return r; }
static int sd_flag(int on) { unsigned was = fat_cwd_get(); fat_cwd_set(0); if (sd_ready() && on == unwanted()) { if (on) sd_remove(NO_FILE); else sd_write(NO_FILE, "stopped\n", 8); } fat_cwd_set(was); return on; }
void llm_get(void) {
    if (llm_get_say()) return;
    if (!by_itself && sudo_may_write()) sd_flag(1);
    said = !by_itself && !sudo_may_write() ? "Only an admin adds the model" : !sd_ready() ? "There's no card to save the model on" : !llm_memory(&cap) ? "The model needs a Pi with 4 GB of memory" : "";
    if (said[0]) { cmd_out("llm: "); cmd_out(said); cmd_out("\n"); return; }
    int next = missing(); if (next < 0) next = 1;      /* both are here: the chat model again */
    if (next != which) { which = next; have = whole = 0; }
    llm_take(0); alone = by_itself;
    stuck = waiting = 0; done = have; at = FETCH; told = 0; look = !have;
    if (whole && have >= whole) { prove(); cmd_out("llm: the model is here already, checking it and saving it on the card\n"); return; }   /* the card was full, or out */
    cmd_out(have ? "llm: going on with the model's download\n" : which ? "llm: downloading the model, about 530 MB. You can go on working; llm says how far it is\n"
        : "llm: downloading her hearing, about 55 MB, and then the model. You can go on working; llm says how far it is\n");
}
void llm_get_stop(void) {
    if (at == IDLE) { cmd_out("llm: nothing is downloading\n"); return; }
    if (!sudo_may_write()) { cmd_out("llm: only an admin stops it\n"); return; }
    if (nettask_doing(work)) nettask_stop();
    sd_flag(0);
    int f = at == FETCH; at = IDLE;
    cmd_out(f ? "llm: stopped. llm get goes on from here\n" : "llm: stopped\n");
}
void llm_get_auto(unsigned after) {   /* the Pi's main loop: after so many ticks online */
    static unsigned since, gap;
    if (at != IDLE) { since = 0; gap = 60000; return; }
    if (nettask_running() || !net_get_gateway()) return;
    if (!since) since = ticks() | 1;
    if (ticks() - since < (gap ? gap : after)) return;
    since = 0; gap = 60000;
    if (!sd_ready() || missing() < 0 || !llm_memory(&cap) || unwanted()) return;
    by_itself = 1; llm_get(); by_itself = 0;
    if (at != IDLE) menubar_notify("Downloading Samantha for offline use");
}
void llm_get_poll(void) {   /* ask_poll, every pass of the main loop */
    static unsigned drawn;
    unsigned input_quiet_cs(void); int busy = input_quiet_cs() < 300;
    /* 30.19.2: and a piece under way ends at the first touch, keeping what came. The wait below was only asked before a
       piece, and one is 32 MB: once started it starved the mouse until it was through (the board, 2026-12-21). Reading the
       start of it back off the card (look) leaves the radio alone, so that goes on. */
    if (busy && at == FETCH && !look && nettask_doing(work)) nettask_stop();
    if (at != IDLE && ticks() - drawn >= 50) { drawn = ticks(); llm_get_changed(); }
    if (at == IDLE || nettask_running() || (waiting && ticks() - wait_from < (stuck > 6 ? 6000 : 100u << (stuck ? stuck - 1 : 0)))) return;
    waiting = 0;
    if (at == FETCH && whole && have / (whole / 10 + 1) != told) { told = have / (whole / 10 + 1); llm_get_say();
        if (told) { char b[] = "Samantha's hearing: 00%"; const char *m = "Samantha's model: 00%"; if (which) for (int i = 0; (b[i] = m[i]); i++) {} for (int i = 0; b[i]; i++) if (b[i] == '0') { b[i] = (char)('0' + told); break; } menubar_notify(b); } }
    /* 30.7.2: Wi-Fi and Bluetooth share the Pi 4's one radio, and her 530 MB starved the mouse: two seconds behind, then
       jumps (the board, 2026-12-20). The next piece waits until nobody has moved, clicked or typed for 3 s.
       ponytail: one quiet window for every input; a rate cap if someone works for hours and it never gets a turn. */
    if (busy) return;
    llm_take(0);                        /* a question asked just before may have loaded the old model there since */
    nettask_behind(work);
}
