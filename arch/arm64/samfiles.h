/* samfiles.h, 30.4.0: what Samantha keeps on the card for Weather, Mail and Music, in those apps' own files. Included by ufile.c,
 * beside note_add, event_add and watch_set. All of it is in the signed-in person's folder, as the apps themselves are.
 *
 * TOWN.TXT is the one town Weather shows, one line; with no file it is wherever the Pi is. MAIL.TXT is user/mail.c's, a line a
 * message, and a draft is a line marked x, "not sent": writing one never sends it. A song is found by its name in MUSIC/ and the
 * Files root, read from the MP3's own tag as Music reads it. */
#include "../../user/libjt/id3.h"
#define TOWN_LEN 40
unsigned town_get(char *out) {   /* TOWN_LEN + 1 bytes: the town's length, 0 for none */
    char walk[16] = "TOWN.TXT", *leaf, hb[HOME_DIR_MAX + 1], in[TOWN_LEN + 1]; unsigned k = 0;
    out[0] = 0;
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return 0;
    int n = fat_read_file(leaf, in, TOWN_LEN);
    path_leave();
    for (; (int)k < n; k++) {   /* it goes into a URL: letters, spaces, - and ' only, whoever wrote the file */
        char c = in[k];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '-' || c == '\'')) break;
        out[k] = c;
    }
    out[k] = 0; return k;
}
int town_set(const char *t, unsigned n) {   /* n 0 forgets it */
    char walk[16] = "TOWN.TXT", *leaf, c, hb[HOME_DIR_MAX + 1]; int ok;
    if (n) proof_of("TOWN.TXT", t, n, 0);
    if (n > TOWN_LEN || path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    ok = n ? fat_replace_file(leaf, t, n) : fat_read_at(leaf, 0, &c, 1) < 0 || fat_delete(leaf);
    path_leave();
    return ok;
}

#define MAIL_N 24          /* user/mail.c MAX, and what its 4 KB of text holds */
#define MAIL_CAP 4000
static char mail_txt[4096 + 1];
static int mail_read(const char *leaf) { int n = read_whole(leaf, mail_txt, sizeof mail_txt - 1); return n >= (int)sizeof mail_txt - 1 ? -2 : n; }
static unsigned mail_field(char *o, unsigned k, const char *t, unsigned n, unsigned max) {   /* one field: no bar and no line break of its own */
    for (unsigned i = 0; i < n && i < max; i++) o[k++] = t[i] == '|' ? '/' : t[i] < 32 || t[i] > 126 ? ' ' : t[i];
    return k;
}
int mail_draft(const char *to, unsigned tn, const char *sj, unsigned sn, const char *body, unsigned bn) {   /* 1 kept, 2 Mail is full, 0 the card refused */
    char walk[16] = "MAIL.TXT", *leaf, hb[HOME_DIR_MAX + 1]; int r = 0, lines = 0;
    proof_of("MAIL.TXT", body, bn < 60 ? bn : 60, 0);
    if (!tn || path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    int got = mail_read(leaf);
    if (got != -2) {
        unsigned o = got < 0 ? 0 : (unsigned)got;
        for (unsigned i = 0; i < o; i++) lines += mail_txt[i] == '\n';
        if (o && mail_txt[o - 1] != '\n') { mail_txt[o++] = '\n'; lines++; }
        if (lines >= MAIL_N || o + tn + sn + bn + 12 > MAIL_CAP) r = 2;
        else {
            for (const char *p = "x|To: "; *p; p++) mail_txt[o++] = *p;
            o = mail_field(mail_txt, o, to, tn, 63); mail_txt[o++] = '|';      /* TO_MAX, SUBJ_MAX and BODY_MAX - 1 in user/mail.c */
            o = mail_field(mail_txt, o, sj, sn, 47); mail_txt[o++] = '|';
            o = mail_field(mail_txt, o, body, bn, 239); mail_txt[o++] = '\n';
            r = fat_replace_file(leaf, mail_txt, o) ? 1 : 0;
        }
    }
    path_leave();
    if (r == 1) app_reload("mail");
    return r;
}
/* The newest message not sent yet, for the real inbox's page (mail.c): 1 with its three fields, 0 when there is none. */
static int draft_at(int got) { int at = -1; for (int i = 0; i + 1 < got; i++) if ((!i || mail_txt[i - 1] == '\n') && mail_txt[i] == 'x' && mail_txt[i + 1] == '|') at = i; return at; }
int draft_last(char *to, char *sj, char *body) {   /* 64, 48 and 240 bytes */
    char walk[16] = "MAIL.TXT", *leaf, hb[HOME_DIR_MAX + 1]; char *const f[3] = {to, sj, body}; static const unsigned cap[3] = {64, 48, 240};
    to[0] = sj[0] = body[0] = 0;
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return 0;
    int got = mail_read(leaf), i = draft_at(got);
    path_leave();
    if (i < 0) return 0;
    i += 2; if (i + 4 <= got && mail_txt[i] == 'T' && mail_txt[i + 1] == 'o' && mail_txt[i + 2] == ':' && mail_txt[i + 3] == ' ') i += 4;
    for (int k = 0; k < 3; k++) {
        unsigned n = 0;
        for (; i < got && mail_txt[i] != '\n' && !(k < 2 && mail_txt[i] == '|'); i++) if (n < cap[k] - 1) f[k][n++] = mail_txt[i];
        f[k][n] = 0; if (i < got && mail_txt[i] == '|') i++;
    }
    return 1;
}
int draft_done(int sent) {   /* that message: marked sent, or taken out */
    char walk[16] = "MAIL.TXT", *leaf, hb[HOME_DIR_MAX + 1]; int ok = 0;
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return 0;
    int got = mail_read(leaf), at = draft_at(got);
    if (at >= 0) {
        if (sent) mail_txt[at] = 's';
        else { int e = at; while (e < got && mail_txt[e] != '\n') e++; if (e < got) e++; while (e < got) mail_txt[at++] = mail_txt[e++]; got = at; }
        ok = fat_replace_file(leaf, mail_txt, (unsigned)got);
    }
    path_leave();
    if (ok) app_reload("mail");
    return ok;
}

/* Words as they are compared: small letters and digits, one space between, "Don't" as "dont". */
static unsigned song_plain(const char *s, unsigned n, char *o, unsigned cap) {
    unsigned k = 0;
    for (unsigned i = 0; i < n && k < cap - 1; i++) {
        char c = s[i]; if (c >= 'A' && c <= 'Z') c += 32;
        if (c == '\'') continue;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o[k++] = c; else if (k && o[k - 1] != ' ') o[k++] = ' ';
    }
    while (k && o[k - 1] == ' ') k--;
    o[k] = 0; return k;
}
static int song_same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return !*a && !*b; }
static int song_has(const char *in, const char *w) {   /* w inside in as whole words: 2 at its start, 1 later */
    for (unsigned i = 0; in[i]; i++) if (!i || in[i - 1] == ' ') { unsigned k = 0; while (w[k] && in[i + k] == w[k]) k++; if (!w[k] && (!in[i + k] || in[i + k] == ' ')) return i ? 1 : 2; }
    return 0;
}
int song_find(const char *words, unsigned n, char *path, char *title) {   /* path PATH_MAX + 1 bytes, title 40: 1 for the best match, 0 for none */
    static unsigned char head[2048]; char want[64], whose[32], t[40], a[28], x[40], y[40]; int best = 0;
    unsigned wn = song_plain(words, n, want, sizeof want);
    if (!wn) return 0;
    whose[0] = 0;
    for (unsigned i = 1; i + 4 < wn; i++) if (want[i] == ' ' && want[i + 1] == 'b' && want[i + 2] == 'y' && want[i + 3] == ' ') {   /* "hello by adele"; a song may have a "by" of its own, so the whole is tried too */
        unsigned k = 0; for (unsigned j = i + 4; j < wn && k < sizeof whose - 1; j++) whose[k++] = want[j]; whose[k] = 0;
    }
    for (int dir = 1; dir >= 0; dir--) {
        char walk[8] = "", *leaf, hb[HOME_DIR_MAX + 1]; if (dir) for (int i = 0; i < 6; i++) walk[i] = "MUSIC"[i];
        if (path_enter(walk, 0, &leaf, 0, cur_home(hb))) continue;
        dir_total = 0; fat_list(collect);
        for (unsigned i = 0; i < dir_total && i < READDIR_MAX; i++) {
            const char *f = (const char *)stage[i]; unsigned l = 0, stem, off = 0; while (l < DIRENT_NAME && f[l]) l++;
            if (stage[i][DIRENT_NAME + 4] || l < 5 || l + 6 > PATH_MAX || f[l - 4] != '.') continue;
            stem = l - 4; int mp3 = up(f[l - 3]) == 'M' && up(f[l - 2]) == 'P' && f[l - 1] == '3', wav = up(f[l - 3]) == 'W' && up(f[l - 2]) == 'A' && up(f[l - 1]) == 'V', s = 0;
            if (!mp3 && !wav) continue;
            t[0] = a[0] = 0;
            if (mp3) { int got = fat_read_at(f, 0, head, sizeof head); if (got > 0) id3_tags(head, (unsigned)got, t, sizeof t, a, sizeof a); }
            if (!t[0]) { for (; off < stem && off < sizeof t - 1; off++) t[off] = off && f[off] >= 'A' && f[off] <= 'Z' ? (char)(f[off] + 32) : f[off]; t[off] = 0; }
            unsigned tn = 0, an = 0; while (t[tn]) tn++; while (a[an]) an++;
            song_plain(t, tn, x, sizeof x); song_plain(a, an, y, sizeof y);
            if (song_same(x, want)) s = 6;
            else if (whose[0] && x[0] && song_has(want, x) == 2 && y[0] && song_has(y, whose)) s = 5;
            else if (song_same(y, want)) s = 4;
            else if (wn > 2 && song_has(x, want)) s = 1 + song_has(x, want);
            else { song_plain(f, stem, y, sizeof y); if (song_same(y, want)) s = 3; }
            if (s <= best) continue;
            best = s; unsigned k = 0; if (dir) for (; k < 6; k++) path[k] = "MUSIC/"[k];
            for (unsigned j = 0; j < l; j++) path[k++] = f[j];
            path[k] = 0; for (k = 0; (title[k] = t[k]); k++) ;
        }
        path_leave();
    }
    return best > 0;
}
void ufile_args_now(unsigned slot, const char *s, unsigned n) {   /* words for an app that is open already (appwin.c, app_tell) */
    if (n > ARGS_MAX) n = ARGS_MAX;
    for (unsigned i = 0; i < n; i++) args_of[slot + 1][i] = s[i];
    args_n[slot + 1] = n;
}
