/* sammem.h, 30.5.0, for 32: what the person told Samantha to remember. Included by ufile.c.
 *
 * MEMORY.TXT, in the signed-in person's own folder: a fact a line, as they said it, the newest last, twenty at most. It is read off
 * the card each time it is needed, so signing out, another person, or a file put back on a PC is never answered from an old copy. */
#define MEM_N 20
#define MEM_LEN 100
static char mem_txt[MEM_N * (MEM_LEN + 1) + 1]; static unsigned mem_at[MEM_N], mem_len[MEM_N];
static int mem_write(const char *t, unsigned n) {
    char walk[16] = "MEMORY.TXT", *leaf, c, hb[HOME_DIR_MAX + 1]; int ok;
    if (path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    ok = n ? fat_replace_file(leaf, t, n) : fat_read_at(leaf, 0, &c, 1) < 0 || fat_delete(leaf);
    path_leave();
    void sam_memory_changed(void); sam_memory_changed();   /* sam_ui.h: Settings is showing it */
    return ok;
}
int mem_load(void) {   /* how many there are, -1 when the card gave only part of the file: then nothing is written back */
    char walk[16] = "MEMORY.TXT", *leaf, hb[HOME_DIR_MAX + 1]; int k = 0;
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return 0;
    int got = read_whole(leaf, mem_txt, sizeof mem_txt - 1);
    path_leave();
    if (got == -2) return -1;
    for (int i = 0, e; i < got && k < MEM_N; i = e + 1) {
        for (e = i; e < got && mem_txt[e] != '\n'; ) e++;
        unsigned n = (unsigned)(e - i); while (n && (unsigned char)mem_txt[i + (int)n - 1] <= ' ') n--;
        if (n > MEM_LEN) n = MEM_LEN;
        if (!n) continue;
        for (unsigned j = 0; j < n; j++) if ((unsigned char)mem_txt[i + (int)j] < 32 || (unsigned char)mem_txt[i + (int)j] > 126) mem_txt[i + (int)j] = ' ';   /* it goes into what the service is told: one plain line each */
        mem_at[k] = (unsigned)i; mem_len[k++] = n;
    }
    return k;
}
const char *mem_fact(int k, unsigned *n) { *n = mem_len[k]; return mem_txt + mem_at[k]; }   /* after mem_load, until the next one */
int mem_keep(const char *t, unsigned n) {   /* 1 kept, 2 there are twenty, 3 it is there already, 0 the card refused */
    static char out[sizeof mem_txt]; unsigned o = 0;
    int k = mem_load();
    if (!n || k < 0) return 0;
    if (n > MEM_LEN) n = MEM_LEN;
    proof_of("MEMORY.TXT", t, n, 0);
    for (int i = 0; i < k; i++) {
        unsigned l, j = 0; const char *f = mem_fact(i, &l);
        while (l == n && j < n && up(f[j]) == up(t[j])) j++;
        if (l == n && j == n) return 3;
        for (j = 0; j < l; j++) out[o++] = f[j];
        out[o++] = '\n';
    }
    if (k >= MEM_N) return 2;
    for (unsigned j = 0; j < n; j++) out[o++] = (unsigned char)t[j] < 32 || (unsigned char)t[j] > 126 ? ' ' : t[j];
    out[o++] = '\n';
    return mem_write(out, o) ? 1 : 0;
}
int mem_gone;   /* a fact was dropped: the conversation so far may hold it too, so ask.c starts a new one at the next question */
int mem_forget(int gone) {   /* that one, or every one with -1 */
    mem_gone = 1;
    static char out[sizeof mem_txt]; unsigned o = 0;
    if (gone < 0) return mem_write("", 0);
    int k = mem_load();
    if (gone >= k) return 0;
    for (int i = 0; i < k; i++) { unsigned l; const char *f = mem_fact(i, &l); if (i != gone) { for (unsigned j = 0; j < l; j++) out[o++] = f[j]; out[o++] = '\n'; } }
    return mem_write(out, o);
}
