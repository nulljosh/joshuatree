/* findidx.h, 30.9.0, for 36: what Spotlight can find besides apps, gathered off the card each time it opens. Included by ufile.c,
 * whose folder walk it uses (path_enter, fat_list into stage). keys.c ranks and draws it.
 *
 * Notes by their first line, songs by their tag's title, the files in your folder and one level of folders under it, and the people
 * in CONTACTS.TXT. The Pi's own files (SETTINGS.TXT, MEMORY.TXT and the rest) are not yours to find, and are left out. */
#include "findidx_types.h"
static int fi_n, fi_max; static struct find_item *fi_out;
static int fi_up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int fi_same(const char *a, const char *b) { while (*a && fi_up(*a) == fi_up(*b)) { a++; b++; } return !*a && !*b; }
static void fi_cpy(char *o, const char *s, unsigned n, unsigned cap) { unsigned k = 0; for (; k < n && s[k] && k < cap - 1; k++) o[k] = s[k] == '\t' ? ' ' : s[k]; o[k] = 0; }
static struct find_item *fi_add(int kind, const char *label, unsigned ln, const char *arg, const char *detail) {
    if (fi_n >= fi_max || !ln) return 0;
    struct find_item *f = &fi_out[fi_n++]; f->kind = (unsigned char)kind;
    fi_cpy(f->label, label, ln, sizeof f->label); fi_cpy(f->arg, arg, 999, sizeof f->arg); fi_cpy(f->detail, detail ? detail : "", 999, sizeof f->detail);
    return f;
}
static unsigned fi_list(const char *dir) {                       /* dir's entries into stage; how many */
    char walk[PATH_MAX + 1], *leaf, hb[HOME_DIR_MAX + 1]; unsigned k = 0;
    for (; dir[k] && k < PATH_MAX; k++) walk[k] = dir[k];
    walk[k] = 0;
    if (path_enter(walk, 0, &leaf, 0, cur_home(hb))) return 0;
    dir_total = 0; fat_list(collect); path_leave();
    return dir_total < READDIR_MAX ? dir_total : READDIR_MAX;
}
static int fi_read(const char *path, unsigned char *b, unsigned cap) {   /* the head of a file */
    char walk[PATH_MAX + 1], *leaf, hb[HOME_DIR_MAX + 1]; unsigned k = 0; int got;
    for (; path[k] && k < PATH_MAX; k++) walk[k] = path[k];
    walk[k] = 0;
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return -1;
    got = fat_read_at(leaf, 0, b, cap); path_leave();
    return got;
}
static void fi_join(char *o, const char *a, const char *b) { unsigned k = 0; for (; *a && k < PATH_MAX - 1; a++) o[k++] = *a; if (k) o[k++] = '/'; for (; *b && k < PATH_MAX; b++) o[k++] = *b; o[k] = 0; }
static int fi_ours(const char *name) {                           /* the Pi's own files, never shown as yours */
    static const char *const sys[] = {"SETTINGS.TXT", "LANG.TXT", "MEMORY.TXT", "TOWN.TXT", "WATCH.TXT", "MAIL.TXT", "EVENTS.TXT", "REMINDER.TXT", "CONTACTS.TXT",
        "WALL.TXT", "SAMANTHA.TXT", "MUSIC.TXT", "WEATHER.TXT", "TIMERS.TXT", "PASSWD.TXT", "KEYS.TXT", "WIFI.TXT", "STOCKS.TXT", "SHORTCUT.TXT", "HISTORY.TXT"};
    for (unsigned i = 0; i < sizeof sys / sizeof *sys; i++) if (fi_same(sys[i], name)) return 1;
    return name[0] == '.' || name[0] == '_';
}
static void fi_files(const char *dir, int depth) {
    static char names[2][READDIR_MAX][DIRENT_NAME]; static unsigned char isdir[2][READDIR_MAX];
    unsigned n = fi_list(dir); char path[PATH_MAX + 1];
    for (unsigned i = 0; i < n; i++) { for (unsigned k = 0; k < DIRENT_NAME; k++) names[depth][i][k] = (char)stage[i][k]; isdir[depth][i] = stage[i][DIRENT_NAME + 4]; }
    for (unsigned i = 0; i < n && fi_n < fi_max; i++) {
        const char *nm = names[depth][i];
        if (isdir[depth][i]) {
            if (depth || fi_same(nm, "NOTES") || fi_same(nm, "MUSIC") || fi_same(nm, "APPS") || fi_same(nm, "HOME") || fi_same(nm, "TRASH") || nm[0] == '.') continue;
            fi_join(path, dir, nm); fi_files(path, 1); continue;
        }
        if (fi_ours(nm) && !depth) continue;
        unsigned l = 0; while (nm[l]) l++;
        fi_join(path, dir, nm); fi_add(FK_FILE, nm, l, path, dir[0] ? dir : "Home");
    }
}
static void fi_notes(void) {
    static char folders[8][DIRENT_NAME]; static unsigned char head[120]; char dir[PATH_MAX + 1], path[PATH_MAX + 1]; unsigned nf = 0, n = fi_list("NOTES");
    for (unsigned i = 0; i < n && nf < 8; i++) if (stage[i][DIRENT_NAME + 4] && stage[i][0] != '.') { for (unsigned k = 0; k < DIRENT_NAME; k++) folders[nf][k] = (char)stage[i][k]; nf++; }
    for (unsigned f = 0; f < nf; f++) {
        static char files[READDIR_MAX][DIRENT_NAME]; unsigned nn;
        fi_join(dir, "NOTES", folders[f]); nn = fi_list(dir);
        for (unsigned i = 0; i < nn; i++) for (unsigned k = 0; k < DIRENT_NAME; k++) files[i][k] = stage[i][DIRENT_NAME + 4] ? 0 : (char)stage[i][k];
        for (unsigned i = 0; i < nn && fi_n < fi_max; i++) {
            if (!files[i][0] || files[i][0] == '.') continue;
            fi_join(path, dir, files[i]); int got = fi_read(path, head, sizeof head); unsigned l = 0;
            if (got <= 0) continue;
            while (l < (unsigned)got && head[l] != '\n' && head[l] != '\r') l++;
            char arg[PATH_MAX + 1]; fi_join(arg, folders[f], files[i]);
            fi_add(FK_NOTE, (const char *)head, l, arg, folders[f]);
        }
    }
}
static void fi_songs(void) {
    static unsigned char head[2048]; static char files[READDIR_MAX][DIRENT_NAME]; char path[PATH_MAX + 1], t[40], a[28]; unsigned n = fi_list("MUSIC");
    for (unsigned i = 0; i < n; i++) for (unsigned k = 0; k < DIRENT_NAME; k++) files[i][k] = stage[i][DIRENT_NAME + 4] ? 0 : (char)stage[i][k];
    for (unsigned i = 0; i < n && fi_n < fi_max; i++) {
        const char *f = files[i]; unsigned l = 0; while (f[l]) l++;
        if (l < 5 || f[l - 4] != '.' || !(fi_same(f + l - 3, "MP3") || fi_same(f + l - 3, "WAV"))) continue;
        fi_join(path, "MUSIC", f); t[0] = a[0] = 0;
        if (fi_same(f + l - 3, "MP3")) { int got = fi_read(path, head, sizeof head); if (got > 0) id3_tags(head, (unsigned)got, t, sizeof t, a, sizeof a); }
        unsigned tl = 0; while (t[tl]) tl++;
        if (!tl) { for (; tl < l - 4 && tl < sizeof t - 1; tl++) t[tl] = tl && f[tl] >= 'A' && f[tl] <= 'Z' ? (char)(f[tl] + 32) : f[tl]; t[tl] = 0; }
        fi_add(FK_SONG, t, tl, path, a[0] ? a : "Music");
    }
}
static void fi_people(void) {
    static unsigned char b[2048]; int got = fi_read("CONTACTS.TXT", b, sizeof b - 1);
    for (int i = 0; i < got && fi_n < fi_max; ) {
        int e = i; while (e < got && b[e] != '\n') e++;
        int p1 = i; while (p1 < e && b[p1] != '|') p1++;
        int p2 = p1 < e ? p1 + 1 : e; while (p2 < e && b[p2] != '|') p2++;
        char phone[24], mail[48]; fi_cpy(phone, (const char *)b + p1 + 1, p1 < e ? (unsigned)(p2 - p1 - 1) : 0, sizeof phone);
        fi_cpy(mail, (const char *)b + p2 + 1, p2 < e ? (unsigned)(e - p2 - 1 - (b[e - 1] == '\r')) : 0, sizeof mail);
        char detail[72]; unsigned d = 0; for (const char *s = phone; *s && d < 40; ) detail[d++] = *s++;
        if (phone[0] && mail[0]) { detail[d++] = ','; detail[d++] = ' '; }
        for (const char *s = mail; *s && d < 70; ) detail[d++] = *s++;
        detail[d] = 0;
        fi_add(FK_PERSON, (const char *)b + i, (unsigned)(p1 - i), mail, detail);
        i = e + 1;
    }
}
int find_index(struct find_item *out, int max) {                 /* keys.c, as Spotlight opens */
    fi_out = out; fi_max = max; fi_n = 0;
    if (!sd_ready()) return 0;
    fi_people(); fi_notes(); fi_songs(); fi_files("", 0);
    return fi_n;
}
