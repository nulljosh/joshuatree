/* arch/arm64/llm.c on an ordinary computer (tools/llm-host/run.sh): the same arithmetic as the Pi's, so a model can be tried
   and timed with no kernel round it. Reads questions, one a line; prints each answer, then its counts.
   run MODEL.LLM [SYSTEM TEXT] < questions       run MODEL.LLM --tokens < text      (the numbers of each line's tokens) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include "../../arch/arm64/llm.h"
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
int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0; if (!f) { fprintf(stderr, "run MODEL.LLM\n"); return 2; }
    fseek(f, 0, SEEK_END); unsigned long size = (unsigned long)ftell(f), room = size + (256ul << 20); rewind(f);
    unsigned char *m = aligned_alloc(4096, (room + 4095) & ~4095ul);
    if (!m || fread(m, 1, size, f) != size) return 2;
    unsigned long t0 = host_ms(); int r = llm_open(m, size, room); if (r) { fprintf(stderr, "llm_open %d\n", r); return 1; }
    fprintf(stderr, "%s, opened in %lu ms\n", llm_name(), host_ms() - t0);
    pthread_t th; for (int i = 1; i < CORES; i++) pthread_create(&th, 0, core, 0);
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
