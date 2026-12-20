/* arch/arm64/llm.c on an ordinary computer (tools/llm-host/run.sh): the same arithmetic as the Pi's, so a model can be tried
   and timed with no kernel round it. Reads questions, one a line; prints each answer, then its counts.
   run MODEL.LLM [SYSTEM TEXT] < questions       run MODEL.LLM --tokens < text      (the numbers of each line's tokens)
   run MODEL.STT SOUND...      each a 16 kHz, 16-bit, one channel .wav: the words the speech model (stt.c) hears, and its tokens */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include "../../arch/arm64/llm.h"
#include "../../arch/arm64/stt.h"
#define CORES 4
unsigned long host_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long)t.tv_sec * 1000 + (unsigned long)t.tv_nsec / 1000000; }
void llm_rest(void) {}
int llm_stop(void) { return 0; }
static struct { void (*fn)(void *, int); void *arg; int n, next, done; unsigned turn; } job;
static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t go = PTHREAD_COND_INITIALIZER, all = PTHREAD_COND_INITIALIZER;
static void work(void) {   /* the lock held */
    while (job.next < job.n) {
        int i = job.next++; void (*fn)(void *, int) = job.fn; void *arg = job.arg;
        pthread_mutex_unlock(&lk); fn(arg, i); pthread_mutex_lock(&lk);
        if (++job.done == job.n) pthread_cond_signal(&all);
    }
}
static void *core(void *u) { pthread_mutex_lock(&lk); for (;;) { work(); pthread_cond_wait(&go, &lk); } return u; }
void smp_for(void (*fn)(void *, int), void *arg, int n) {
    pthread_mutex_lock(&lk);
    job.fn = fn; job.arg = arg; job.n = n; job.next = job.done = 0; pthread_cond_broadcast(&go);
    work(); while (job.done < job.n) pthread_cond_wait(&all, &lk);
    pthread_mutex_unlock(&lk);
}
extern int stt_made[];
static int hear(unsigned long size, FILE *f, int argc, char **argv) {
    unsigned long room = size * 2 + (64ul << 20); unsigned char *m = aligned_alloc(4096, (room + 4095) & ~4095ul);
    room = room / 64 * 64; if (!m || fread(m + room - size, 1, size, f) != size) return 2;
    unsigned long t0 = host_ms(); int r = stt_open(m, room, size); if (r) { fprintf(stderr, "stt_open %d\n", r); return 1; }
    fprintf(stderr, "%s, opened in %lu ms\n", stt_name(), host_ms() - t0);
    for (int i = 2; i < argc; i++) {
        static short pcm[STT_MAX + 4096]; static unsigned char w[44]; char out[2048]; struct stt_stat st; FILE *s = fopen(argv[i], "rb");
        if (!s || fread(w, 1, 44, s) != 44 || memcmp(w, "RIFF", 4) || memcmp(w + 36, "data", 4) || w[22] != 1 || *(int *)(void *)(w + 24) != 16000 || w[34] != 16) { fprintf(stderr, "%s: not a plain 16 kHz wav\n", argv[i]); return 1; }
        unsigned n = (unsigned)fread(pcm, 2, STT_MAX, s); fclose(s); stt_made[0] = -1;
        int k = stt_hear(pcm, n, out, sizeof out, &st); printf("%s\n", k < 0 ? "" : out);
        for (int j = 0; stt_made[j] >= 0; j++) printf("%s%d", j ? " " : "", stt_made[j]);
        printf("\n"); fflush(stdout); fprintf(stderr, "[%d: %.1f s of sound, %u places in %u ms, %u tokens in %u ms]\n", k, n / 16000.0, st.frames, st.ms_in, st.made, st.ms_out);
    }
    return 0;
}
int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0; if (!f) { fprintf(stderr, "run MODEL.LLM\n"); return 2; }
    fseek(f, 0, SEEK_END); unsigned long size = (unsigned long)ftell(f), room = size + (256ul << 20); rewind(f);
    pthread_t th; for (int i = 1; i < CORES; i++) pthread_create(&th, 0, core, 0);
    char magic[4] = ""; if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "JTST", 4)) { rewind(f); return hear(size, f, argc, argv); }
    rewind(f); unsigned char *m = aligned_alloc(4096, (room + 4095) & ~4095ul);
    if (!m || fread(m, 1, size, f) != size) return 2;
    unsigned long t0 = host_ms(); int r = llm_open(m, size, room); if (r) { fprintf(stderr, "llm_open %d\n", r); return 1; }
    fprintf(stderr, "%s, opened in %lu ms\n", llm_name(), host_ms() - t0);
    static char line[65536], out[4096]; static int tok[65536];
    while (fgets(line, sizeof line, stdin)) {
        unsigned n = (unsigned)strlen(line); if (n && line[n - 1] == '\n') n--;
        if (argc > 2 && !strcmp(argv[2], "--tokens")) {
            for (unsigned i = 0; i < n; i++) if (line[i] == 1) line[i] = '\n';   /* a line end inside the text is sent as byte 1 */
            int k = llm_tokens(line, n, tok, 65536); for (int i = 0; i < k; i++) printf("%s%d", i ? " " : "", tok[i]);
            printf("\n"); continue;
        }
        struct llm_stat st; int k = llm_chat(argc > 2 ? argv[2] : "", line, n, out, sizeof out, &st);
        printf("%.*s\n", k < 0 ? 0 : k, out); fflush(stdout);
        fprintf(stderr, "[%d: read %u, wrote %u, %u ms, %u.%u tokens/s]\n", k, st.prompt, st.made, st.ms, st.tps10 / 10, st.tps10 % 10);
    }
    return 0;
}
