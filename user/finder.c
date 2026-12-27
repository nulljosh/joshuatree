/* finder: the Finder window as a ring-3 program, built today only for the ARM64 (Pi) desktop (3.14.0).
 *
 * A sidebar (Home, and Documents, Music and Trash when the card's JT/ folder has them), a file list with a small flat icon,
 * the name, its kind and the size per row, and a status line. 26.25.0: the bar is the path in parts to click, with a Back button. Rows are 24 px, text is the house body face, nothing is chunky.
 * Everything reads through SYS_READDIR and SYS_READFILE, paths relative to the card's JT/ folder like Notes' paths.
 *
 * Keys: Up and Down choose, Enter opens a folder or shows the file, whatever it is (30.14.0): text of any name, a .JPG or .PNG,
 * a film's first picture, a sound's shape or its title, and the bytes of anything else. Up and Down scroll it; Enter again plays a sound in Music or a film in Movies. Backspace goes
 * up a folder (or closes the preview), Left goes to the sidebar, Right and Tab back to the list, Esc closes (the preview
 * first). A click chooses a row, a second click on it opens it. 30.35.0: 2 shows the folder as a grid of icons and 1 as the
 * list, as do the two buttons at the right of the bar; in the grid the arrows go every way ("finder: layout=icons").
 * 30.60.2: the choice is kept in FINDER.CFG on the card ("finder: saved layout").
 * With no card or no JT/ folder the list is what the build carries itself, the apps, and the status line says so.
 * Serial markers (tools/checks/arm64-finder-check.py): finder: dir=PATH n=N, finder: select=NAME, finder: open=NAME,
 * finder: up, finder: preview=NAME bytes=N, finder: builtin, finder: closed.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"
#include "libjt/string.h"
#include "libjt/avi.h"
#include "libjt/wav.h"
#include "libjt/id3.h"

int jpeg_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);
int png_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);

/* 19.6.0: each colour is a pair, Dark's first; draw() asks the theme (jt_dark, JT_SYS_THEME) and so does the idle loop.
   26.25.0: Light is white and cool grey with a blue row, as Files on the PC. In Dark the focused selection (SEL) is lighter than the unfocused one (SELOFF),
   as in Light, and both differ from the page and the sidebar. A document icon keeps its Light page and corner in both
   (EAR), as on macOS. On i386, which has no JT_SYS_THEME, dark is the constant 0 and Files stays Light. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BG     (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK    (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define DIM    (dark ? 0x00AEAEB2u : 0x00636368u)
#define FADE   (dark ? 0x00ACACB1u : 0x0074747Au)
#define SEL    (dark ? 0x0024405Fu : 0x00DCEBFDu)
#define SELOFF (dark ? 0x002A2A2Cu : 0x00E9E9EEu)
#define SIDE   (dark ? 0x00242426u : 0x00F5F5F8u)
#define RULE   (dark ? 0x0038383Au : 0x00DCDCE1u)
#define EAR    0x00DCDCE1u   /* a document icon's folded corner, in both themes */
#define FOLD_B 0x003D94EEu   /* 26.25.0: a folder's back and tab, and its front: blue whatever the accent, as on the PC */
#define FOLD_F 0x006BB2F8u
#define ACCENT jt_accent()   /* 13.21.0: the accent Settings picked */
#define ACCENT_DK jt_accent_dark()
#define WHITE  0x00FFFFFF

#define SB_W   132
#define TOP_H  32
#define ROW_H  24
#define FOOT_H 22
#define CELL_W 88      /* 30.33.0: an icon's cell, at the least; the cells share the width */
#define CELL_H 72
#define VIEWS_W 60     /* the two view buttons at the bar's right end, 24 px each, and the margin */
#define MAX_E  64
#define PV_MAX 65536   /* what the text and byte views hold: the start of a longer file */
#define FILE_MAX (3u * 1024u * 1024u)   /* the most of a picture, a sound or a film that is read to show it */
#define WAVE 256
#define PATH_MAX_LEN 62
#define VIEW_FILE "FINDER.CFG"   /* 30.60.2: "view=0" the list, "view=1" the icons, at the card's JT/ root */

struct arena { struct jt_dirent de[MAX_E]; char pv[PV_MAX + 1]; unsigned char wave[WAVE]; };   /* on the heap */
static struct arena *ar;

static struct jt_window_info win;
static char cwd[PATH_MAX_LEN + 1];   /* relative to JT/, "" is the root */
static int nent, sel, top, builtin, focus_side, place, previewing, pv_len;
static int grid;   /* 30.35.0: 0 the list, 1 the icons */
static char pv_name[32], pv_info[48], pv_song[64], pv_by[64], pv_path[PATH_MAX_LEN + 1];
/* 30.14.0, Joshua: "files should be able to open any file, not just text", "natively view and render files too not just route to
   the app". What `previewing` holds: how the open file is drawn, here, by what is in it and not by its name. */
#if defined(__i386__)
#define TEXT_HINT "Read only. Backspace to close"
#else
#define TEXT_HINT "e edits it in Plain. Backspace to close"   /* 30.44.0 */
#endif
enum { PV_NONE, PV_TEXT, PV_PICTURE, PV_FILM, PV_SOUND, PV_BYTES };
static int pv_top, pv_lines, pv_page, pv_wave, pv_more;
static unsigned char *pv_rgb; static unsigned pv_w, pv_h, pv_ch;
static int place_n;
static const char *place_name[6], *place_dir[6];
static int total_cut;

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int ieq(const char *a, const char *b) {
    for (;; a++, b++) { char x = *a, y = *b; if (x >= 'a' && x <= 'z') x -= 32; if (y >= 'a' && y <= 'z') y -= 32; if (x != y) return 0; if (!x) return 1; }
}
static void say(const char *s) { jt_write(1, s, (unsigned)slen(s)); }
static void say_num(int v) {
    char b[12]; int n = 0; if (v < 0) { jt_write(1, "-", 1); v = -v; }
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) jt_write(1, &b[--n], 1);
}
static int is_docs(const char *n) {   /* Documents is 9 letters, so an 8.3 card holds it as DOCUME~1 (or a short DOCS) */
    return ieq(n, "DOCUMENTS") || ieq(n, "DOCS") || (ieq(n, "DOCUME~1") || ieq(n, "DOCUME~2"));
}
/* The name as shown, not as stored: an 8.3 entry is all capitals, which macOS never shows. A name with any lower case letter
   (a long name the card kept) is left alone; otherwise a folder is Capitalised (BOOKS is Books) and a file is lower case
   (HELLO.C is hello.c). Display only: the path the app opens is still the entry's own name. */
static const char *pretty(const char *n, int is_dir, char *buf) {
    if (is_docs(n)) return "Documents";
    int k = 0, lower = 0;
    for (; n[k] && k < 47; k++) { buf[k] = n[k]; if (n[k] >= 'a' && n[k] <= 'z') lower = 1; }
    buf[k] = 0;
    if (lower) return buf;
    for (int i = 0; i < k; i++) if (buf[i] >= 'A' && buf[i] <= 'Z' && !(is_dir && i == 0)) buf[i] += 32;
    return buf;
}
static int has_ext(const char *name, const char *ext) {
    int n = slen(name), e = slen(ext);
    return n > e + 1 && name[n - e - 1] == '.' && ieq(name + n - e, ext);
}

/* ---- flat shapes ---- */
static void fill(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static void disc(int cx, int cy, int r, unsigned c) { jt_disc(&win, cx, cy, r, c); }
enum { K_DIR, K_TXT, K_MUSIC, K_IMG, K_FILE };
static int kind_of(const struct jt_dirent *d) {
    if (d->is_dir) return K_DIR;
    if (has_ext(d->name, "TXT") || has_ext(d->name, "MD")) return K_TXT;
    if (has_ext(d->name, "WAV") || has_ext(d->name, "MP3")) return K_MUSIC;
    if (has_ext(d->name, "PNG") || has_ext(d->name, "JPG") || has_ext(d->name, "JPEG")) return K_IMG;
    return K_FILE;
}
static const char *const KIND[] = { "Folder", "Text", "Sound", "Picture", "File" };
static const unsigned TINT[] = { FOLD_F, 0x0063748Au, 0x00D6417Fu, 0x00E09A00u, 0x008E8E93u };   /* the band across a page's foot, as on the PC */
/* 16 x 16 glyphs, bold and flat, no text in them; m times as big. */
static void icon(int x, int y, int kind, int m) {
#define PART(a, b, w, h, c) fill(x + (a) * m, y + (b) * m, (w) * m, (h) * m, c)
    if (kind == K_DIR) {
        PART(0, 2, 7, 4, FOLD_B); PART(0, 4, 16, 3, FOLD_B);
        PART(0, 6, 16, 8, FOLD_F);
        return;
    }
    PART(2, 0, 12, 16, FADE); PART(3, 1, 10, 14, WHITE);
    PART(10, 0, 4, 4, EAR); PART(10, 0, 1, 4, FADE); PART(10, 3, 4, 1, FADE);
    for (int i = 0; i < 3; i++) PART(5, 3 + i * 2, i ? 6 : 4, 1, EAR);
    PART(3, 10, 10, 5, TINT[kind]);
#undef PART
}
static void slab(int x, int y, int w, int h, int r, unsigned c) {   /* round corners */
    fill(x + r, y, w - 2 * r, h, c); fill(x, y + r, w, h - 2 * r, c);
    for (int i = 0; i < 4; i++) disc(i & 1 ? x + w - 1 - r : x + r, i & 2 ? y + h - 1 - r : y + r, r, c);
}
static void place_glyph(int x, int y, int p) {   /* a sidebar glyph, 14 px: Home, Desktop, Documents, Music, Movies, Trash */
    const char *d = place_dir[p];
    if (!d[0]) {   /* Home: a house */
        fill(x + 2, y + 6, 10, 7, ACCENT);
        for (int i = 0; i < 6; i++) fill(x + 6 - i, y + i, 2 * i + 2, 1, ACCENT_DK);
        fill(x + 6, y + 9, 3, 4, SIDE);
    } else if (ieq(d, "DESKTOP")) {   /* a screen on its foot */
        slab(x, y + 1, 14, 10, 2, ACCENT); fill(x + 2, y + 3, 10, 6, SIDE); fill(x + 4, y + 12, 6, 1, ACCENT_DK);
    } else if (ieq(d, "MOVIES")) {   /* a frame of film: holes down both sides, and Play */
        slab(x, y + 1, 14, 12, 2, ACCENT);
        for (int i = 0; i < 3; i++) { fill(x + 1, y + 3 + i * 3, 1, 2, SIDE); fill(x + 12, y + 3 + i * 3, 1, 2, SIDE); }
        for (int i = 0; i < 4; i++) fill(x + 5 + i, y + 4 + i, 1, 7 - 2 * i, SIDE);
    } else if (ieq(d, "MUSIC")) {   /* a note */
        fill(x + 5, y, 2, 11, 0x00D6417Fu); fill(x + 5, y, 7, 3, 0x00D6417Fu); disc(x + 4, y + 11, 2, 0x00D6417Fu);
    }
    else if (ieq(d, "TRASH")) {
        fill(x + 2, y + 2, 10, 2, ACCENT_DK); fill(x + 5, y, 4, 2, ACCENT_DK);
        fill(x + 3, y + 4, 8, 10, ACCENT);
        fill(x + 5, y + 6, 1, 6, SIDE); fill(x + 8, y + 6, 1, 6, SIDE);
    } else icon(x - 1, y - 1, K_DIR, 1);
}

/* ---- text ---- */
static int fit(char *out, int cap, const char *s, int maxw) {   /* s cut with ... to fit maxw px */
    int n = 0;
    for (; s[n] && n < cap - 1; n++) out[n] = s[n];
    out[n] = 0;
    if (jt_text_width(JT_FACE_BODY, out) <= maxw) return n;
    while (n > 0) {
        n--;
        out[n] = '.'; out[n + 1] = '.'; out[n + 2] = '.'; out[n + 3] = 0;
        if (jt_text_width(JT_FACE_BODY, out) <= maxw) return n + 3;
    }
    out[0] = 0; return 0;
}
static void text_at(int face, int x, int cy, unsigned c, const char *s) {   /* vertically centred on cy */
    jt_text_draw(&win, face, x, cy - jt_text_height(face) / 2, c, s);
}
static void size_str(unsigned v, char *o) {
    char t[12]; int n = 0, k = 0; unsigned whole = v, frac = 0; const char *u = " B";
    if (v >= 1048576u) { whole = v >> 20; frac = ((v & 1048575u) * 10) >> 20; u = " MB"; }
    else if (v >= 1024u) { whole = v >> 10; frac = ((v & 1023u) * 10) >> 10; u = " KB"; }
    do { t[n++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    while (n) o[k++] = t[--n];
    if (frac && u[1] != 'B') { o[k++] = '.'; o[k++] = (char)('0' + frac); }
    for (int i = 0; u[i]; i++) o[k++] = u[i];
    o[k] = 0;
}

/* ---- listing ---- */
static const char *const BUILTIN[] = { "Calendar", "Notes", "Music", "Books" };
static void load(void) {
    nent = 0; sel = 0; top = 0; total_cut = 0;
    int n = jt_readdir(cwd, ar->de, MAX_E);
    if (n < 0) {
        builtin = 1;
        for (int i = 0; i < 4; i++) {
            struct jt_dirent *d = &ar->de[i];
            int k = 0; for (; BUILTIN[i][k]; k++) d->name[k] = BUILTIN[i][k];
            d->name[k] = 0; d->size = 0; d->is_dir = 0;
        }
        nent = 4;
        say("finder: builtin\n");
        return;
    }
    builtin = 0;
    if (n > MAX_E) { total_cut = n - MAX_E; n = MAX_E; }
    int m = 0;
    for (int i = 0; i < n; i++) {   /* drop . and .. */
        const char *s = ar->de[i].name;
        if (s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2]))) continue;
        if (!cwd[0] && ieq(s, VIEW_FILE)) continue;   /* Files' own saved choice */
        if (m != i) { unsigned char *a = (unsigned char *)&ar->de[m], *b = (unsigned char *)&ar->de[i]; for (unsigned k = 0; k < sizeof ar->de[0]; k++) a[k] = b[k]; }
        m++;
    }
    for (int i = 1; i < m; i++) {   /* folders first, then by name; insertion sort, byte swaps */
        for (int j = i; j > 0; j--) {
            struct jt_dirent *a = &ar->de[j - 1], *b = &ar->de[j];
            int swap = (b->is_dir && !a->is_dir);
            if (!swap && (!b->is_dir == !a->is_dir)) { const char *p = a->name, *q = b->name; while (*p && *p == *q) { p++; q++; } swap = (unsigned char)*q < (unsigned char)*p; }
            if (!swap) break;
            unsigned char *pa = (unsigned char *)a, *pb = (unsigned char *)b;
            for (unsigned k = 0; k < sizeof *a; k++) { unsigned char t = pa[k]; pa[k] = pb[k]; pb[k] = t; }
        }
    }
    nent = m;
    say("finder: dir="); say(cwd[0] ? cwd : "."); say(" n="); say_num(nent); say("\n");
}
/* 26.28.0, Joshua: "desktop and documents as default places. And music and movies. Like macOS": made by make_places when the card
   lacks them, so they are always there. Documents is DOCS on the card, which 8.3 can hold; an older card's own stays. */
static void find_places(void) {   /* the sidebar: Home always, the others when the root has the folder */
    place_n = 0;
    place_name[place_n] = "Home"; place_dir[place_n++] = "";
    static const char *const want[] = { "Desktop", "Documents", "Music", "Movies", "Trash" };
    struct jt_dirent *d = ar->de;
    int n = jt_readdir("", d, MAX_E);
    if (n < 0) return;
    if (n > MAX_E) n = MAX_E;
    for (int w = 0; w < 5; w++)
        for (int i = 0; i < n; i++)
            if (d[i].is_dir && (w == 1 ? is_docs(d[i].name) : ieq(d[i].name, want[w]))) {
                static char dirs[5][12]; int k = 0;
                for (; d[i].name[k] && k < 11; k++) dirs[w][k] = d[i].name[k];
                dirs[w][k] = 0;
                place_name[place_n] = want[w]; place_dir[place_n++] = dirs[w];
                break;
            }
}
static void go_place(int p);
static void make_places(void) {   /* once, after the first frame: a write to the card before it left the window blank for seconds */
    static const char *const make[] = { "DESKTOP", "DOCS", "MUSIC", "MOVIES" };
    static const char *const shown[] = { "Desktop", "Documents", "Music", "Movies" };
    int made = 0;
    if (builtin) return;
    for (int w = 0; w < 4; w++) {
        int have = 0;
        for (int p = 0; p < place_n; p++) if (ieq(place_name[p], shown[w])) have = 1;
        if (!have && jt_mkdir(make[w]) == 0) made++;
    }
    if (!made) return;
    say("finder: made "); say_num(made); say(" places\n");
    const char *at = place_name[place];
    find_places();
    for (int p = 0; p < place_n; p++) if (place_name[p] == at) place = p;
    if (!place && !cwd[0] && !previewing) go_place(0);
}
static void go_place(int p) {
    place = p; cwd[0] = 0;
    const char *s = place_dir[p]; int k = 0;
    for (; s[k] && k < PATH_MAX_LEN; k++) cwd[k] = s[k];
    cwd[k] = 0;
    previewing = 0;
    load();
}
static void join(char *out, const char *dir, const char *name) {
    int k = 0;
    for (; dir[k] && k < PATH_MAX_LEN; k++) out[k] = dir[k];
    if (k && k < PATH_MAX_LEN) out[k++] = '/';
    for (int i = 0; name[i] && k < PATH_MAX_LEN; i++) out[k++] = name[i];
    out[k] = 0;
}
static void go_up(void) {
    int k = slen(cwd);
    if (!k) return;
    while (k > 0 && cwd[k - 1] != '/') k--;
    if (k > 0) k--;
    cwd[k] = 0;
    say("finder: up\n");
    load();
}
/* ---- any file ---- */
static int put_s(char *b, int k, int cap, const char *s) { while (*s && k < cap - 1) b[k++] = *s++; b[k] = 0; return k; }
static int put_n(char *b, int k, int cap, unsigned v) { char t[12]; int n = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n && k < cap - 1) b[k++] = t[--n]; b[k] = 0; return k; }
static int is_text(const unsigned char *b, int n) {   /* no zero byte, and next to no control codes */
    int odd = 0;
    for (int i = 0; i < n; i++) { if (!b[i]) return 0; if (b[i] < 32 && b[i] != '\n' && b[i] != '\r' && b[i] != '\t' && b[i] != 12 && b[i] != 27) odd++; }
    return odd * 50 <= n;
}
static int plain(char *b, int n) {   /* the text as the body face can draw it: UTF-8's quotes and dashes to ASCII, a tab to spaces, no \r */
    int o = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)b[i];
        if (c == '\r') continue;
        if (c == 0xE2 && i + 2 < n && (unsigned char)b[i + 1] == 0x80) { unsigned char d = (unsigned char)b[i + 2]; c = d == 0x98 || d == 0x99 ? '\'' : d == 0x9C || d == 0x9D ? '"' : d == 0x93 || d == 0x94 ? '-' : d == 0xA2 ? '*' : '.'; i += 2; }
        else if (c >= 0xC0) { while (i + 1 < n && ((unsigned char)b[i + 1] & 0xC0) == 0x80) i++; c = '?'; }
        else if (c < 32 && c != '\n') c = ' ';
        b[o++] = (char)c;
    }
    b[o] = 0; return o;
}
static int first_frame(const unsigned char *b, unsigned n) {   /* a film's first picture */
    struct avi a; struct avi_chunk c;
    if (avi_open(&a, b, n) != AVI_OK) return -1;
    while (avi_next(&a, &c) == 1) if (c.kind == AVI_VIDEO && c.len) return jpeg_decode(c.data, c.len, &pv_rgb, &pv_w, &pv_h, &pv_ch);
    return -1;
}
static void sound(const unsigned char *b, unsigned n) {   /* a WAV's shape, or an MP3's own title and artist */
    struct wav w; static int16_t s[512];
    pv_wave = 0; pv_song[0] = pv_by[0] = 0;
    if (wav_open(&w, b, n) == 0 && w.frames) {
        for (int i = 0; i < WAVE; i++) {
            int top = 0; unsigned got = wav_read16(&w, (unsigned)((unsigned long)w.frames * (unsigned)i / WAVE), s, 256);
            for (unsigned k = 0; k < got; k++) { int v = s[k] < 0 ? -s[k] : s[k]; if (v > top) top = v; }
            ar->wave[i] = (unsigned char)(top >> 8);
        }
        pv_wave = 1;
    } else id3_tags(b, n, pv_song, sizeof pv_song, pv_by, sizeof pv_by);
}
static void show(const struct jt_dirent *d, const char *path) {
    static const char *const what[] = { "", "text", "picture", "film", "sound", "bytes" };
    const unsigned char *h = (const unsigned char *)ar->pv; int kind = kind_of(d), k = 0;
    if (pv_rgb) { free(pv_rgb); pv_rgb = 0; }
    pv_len = d->size ? jt_readat(path, 0, ar->pv, PV_MAX) : 0; pv_top = 0;
    if (pv_len < 0) { say("finder: preview failed\n"); return; }
    int riff = pv_len > 12 && !memcmp(h, "RIFF", 4), pic = pv_len > 3 && ((h[0] == 0xFF && h[1] == 0xD8) || !memcmp(h + 1, "PNG", 3));
    int film = riff && !memcmp(h + 8, "AVI ", 4), song = kind == K_MUSIC || (riff && !memcmp(h + 8, "WAVE", 4));
    previewing = PV_NONE;
    if (pic || film || song) {
        unsigned want = d->size < FILE_MAX ? d->size : FILE_MAX; unsigned char *b = malloc(want);
        int n = b ? jt_readat(path, 0, b, want) : -1;
        if (n > 0 && song) { sound(b, (unsigned)n); previewing = PV_SOUND; }
        else if (n > 0 && (film ? first_frame(b, (unsigned)n) : h[0] == 0xFF ? jpeg_decode(b, (unsigned)n, &pv_rgb, &pv_w, &pv_h, &pv_ch) : png_decode(b, (unsigned)n, &pv_rgb, &pv_w, &pv_h, &pv_ch)) == 0 && pv_rgb && pv_w && pv_h)
            previewing = film ? PV_FILM : PV_PICTURE;
        if (b) free(b);
    }
    if (!previewing) previewing = is_text(h, pv_len) ? PV_TEXT : PV_BYTES;
    pv_more = (previewing == PV_TEXT || previewing == PV_BYTES) && d->size > PV_MAX;
    pv_info[0] = 0;
    if (pv_rgb) { k = put_n(pv_info, k, 40, pv_w); k = put_s(pv_info, k, 40, " x "); k = put_n(pv_info, k, 40, pv_h); k = put_s(pv_info, k, 40, ", "); }
    char sz[16]; size_str(d->size, sz); put_s(pv_info, k, 47, sz);
    put_s(pv_name, 0, sizeof pv_name, d->name); put_s(pv_path, 0, sizeof pv_path, path);
    say("finder: preview="); say(pv_name); say(" bytes="); say_num(pv_len); say("\n");
    if (previewing == PV_TEXT) pv_len = plain(ar->pv, pv_len);
    say("finder: view="); say(what[previewing]); if (pv_rgb) { say(" "); say_num((int)pv_w); say("x"); say_num((int)pv_h); } say("\n");
}
static void play(void) {   /* Enter on an open sound or film: its app plays it */
    const char *app = previewing == PV_SOUND ? "music" : "movies";
    say("finder: "); say(app); say("="); say(pv_path); say("\n");
    if (jt_launch_with(app, pv_path) < 0) say("finder: launch refused\n");
}
static void open_sel(void) {
    if (builtin || sel < 0 || sel >= nent) return;
    struct jt_dirent *d = &ar->de[sel];
    say("finder: open="); say(d->name); say("\n");
    char path[PATH_MAX_LEN + 1];
    join(path, cwd, d->name);
    if (d->is_dir) { int k = 0; for (; path[k]; k++) cwd[k] = path[k]; cwd[k] = 0; load(); return; }
    show(d, path);
}

/* ---- drawing ---- */
/* 26.25.0: the bar: Back, then the path in parts, "Home > Documents > Sub", each but the last to click. px < 0 draws; else
   the length cwd is cut to for the part under px, or -1. */
static int crumbs(int px) {
    int x = SB_W + (cwd[0] && !builtin ? 42 : 15), end = (int)win.width - VIEWS_W - 4, i = 0; const char *b = builtin ? "Applications" : "Home"; char comp[48], pb[48];
    for (int cut = 0;;) {
        int last = builtin || !cwd[i], face = last ? JT_FACE_BOLD : JT_FACE_BODY, w = jt_text_width(face, b);
        if (px < 0 && x + w <= end) text_at(face, x, TOP_H / 2, last ? INK : ACCENT, b);
        if (px >= x && px < x + w) return last ? -1 : cut;
        if (last) return -1;
        x += w; if (px < 0 && x + 16 <= end) text_at(JT_FACE_BODY, x + 6, TOP_H / 2, FADE, ">");
        x += 18; if (cwd[i] == '/') i++;
        int n = 0; while (cwd[i] && cwd[i] != '/') { if (n < 47) comp[n++] = cwd[i]; i++; }
        comp[n] = 0; cut = i; b = pretty(comp, 1, pb);
    }
}
static int visible(void) { int v = ((int)win.height - TOP_H - FOOT_H) / (grid ? CELL_H : ROW_H); return v > 0 ? v : 1; }   /* rows */
static int columns(void) { int c = ((int)win.width - SB_W - 13) / CELL_W; return grid && c > 1 ? c : 1; }
static int cell_w(void) { return ((int)win.width - SB_W - 13) / columns(); }
static void draw_views(void) {   /* the list and the icons, the one in use shaded */
    for (int v = 0; v < 2; v++) {
        int x = (int)win.width - VIEWS_W + v * 24; unsigned c = v == grid ? INK : DIM;
        if (v == grid) slab(x, 6, 24, 20, 5, SELOFF);
        if (!v) for (int i = 0; i < 3; i++) fill(x + 7, 11 + i * 4, 10, 2, c);
        else for (int i = 0; i < 4; i++) fill(x + 7 + (i & 1) * 6, 11 + (i >> 1) * 6, 4, 4, c);
    }
}
static void draw_icons(int x0) {
    int cols = columns(), cw = cell_w();
    for (int i = top; i < nent && i < top + visible() * cols; i++) {
        int x = x0 + 6 + (i - top) % cols * cw, y = TOP_H + (i - top) / cols * CELL_H; char nm[48], pb[48];
        struct jt_dirent *d = &ar->de[i];
        if (i == sel) slab(x + 2, y + 2, cw - 4, CELL_H - 4, 5, focus_side ? SELOFF : SEL);
        icon(x + cw / 2 - 16, y + 9, kind_of(d), 2);
        fit(nm, sizeof nm, builtin ? d->name : pretty(d->name, d->is_dir, pb), cw - 12);
        text_at(JT_FACE_BODY, x + (cw - jt_text_width(JT_FACE_BODY, nm)) / 2, y + 56, INK, nm);
    }
}
static void draw_text(int x, int y0, int w, int bottom) {   /* wrapped at the last space; pv_top lines are above the window */
    int lh = jt_text_height(JT_FACE_BODY) + 3, y = y0 - pv_top * lh, ln = 0, lines = 0; char line[96];
    for (int i = 0; i <= pv_len; i++) {
        char c = i < pv_len ? ar->pv[i] : '\n';
        int flush = c == '\n', cut = ln;
        if (!flush) {
            line[ln] = c; line[ln + 1] = 0;
            if (ln < 94 && jt_text_width(JT_FACE_BODY, line) <= w) { ln++; continue; }
            while (cut > 0 && line[cut] != ' ') cut--;
            if (cut == 0) cut = ln;
        }
        char keep[96]; int kn = 0;
        if (!flush) for (int k = cut + (line[cut] == ' '); k <= ln; k++) keep[kn++] = line[k];
        line[cut] = 0;
        if (cut && y >= y0 && y + lh <= bottom) text_at(JT_FACE_BODY, x, y + lh / 2, INK, line);
        y += lh; lines++;
        for (int k = 0; k < kn; k++) line[k] = keep[k];
        ln = kn; line[ln] = 0;
    }
    pv_lines = lines; pv_page = (bottom - y0) / lh;
}
static void draw_bytes(int x, int y0, int w, int bottom) {   /* what no one knows how to draw, as it is: the place, the bytes, the letters among them */
    static const char hex[] = "0123456789abcdef";
    int lh = jt_text_height(JT_FACE_BODY) + 3, per = w >= 66 + 16 * 32 ? 16 : 8;
    pv_lines = (pv_len + per - 1) / per; pv_page = (bottom - y0) / lh;
    for (int r = 0; r < pv_page && (pv_top + r) * per < pv_len; r++) {
        int at = (pv_top + r) * per, cy = y0 + r * lh + lh / 2; char t[7];
        for (int k = 0; k < 5; k++) t[k] = hex[at >> (16 - 4 * k) & 15];
        t[5] = 0; text_at(JT_FACE_BODY, x, cy, FADE, t);
        for (int i = 0; i < per && at + i < pv_len; i++) {
            unsigned char b = (unsigned char)ar->pv[at + i];
            t[0] = hex[b >> 4]; t[1] = hex[b & 15]; t[2] = 0; text_at(JT_FACE_BODY, x + 58 + i * 21, cy, b ? INK : FADE, t);
            t[0] = b > 32 && b < 127 ? (char)b : '.'; t[1] = 0; text_at(JT_FACE_BODY, x + 66 + per * 21 + i * 10, cy, DIM, t);
        }
    }
}
static void draw_picture(int x, int y, int w, int h) {   /* fitted and centred, in the screen's own pixels, as Photos does; never blown up past twice */
    int k = jt_scale(&win), W = (int)win.width * k;
    x *= k; y *= k; w *= k; h *= k;
    int dw = w, dh = (int)((long)pv_h * w / pv_w);
    if (dh > h) { dh = h; dw = (int)((long)pv_w * h / pv_h); }
    if (dw > (int)pv_w * 2 * k) { dw = (int)pv_w * 2 * k; dh = (int)pv_h * 2 * k; }
    x += (w - dw) / 2; y += (h - dh) / 2;
    for (int j = 0; j < dh; j++) {
        unsigned *row = win.pixels + (unsigned)(y + j) * (unsigned)W; const unsigned char *src = pv_rgb + (unsigned long)((unsigned)j * pv_h / (unsigned)dh) * pv_w * pv_ch;
        for (int i = 0; i < dw; i++) {
            const unsigned char *p = src + (unsigned)i * pv_w / (unsigned)dw * pv_ch;
            row[x + i] = pv_ch >= 3 ? (unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2] : p[0] * 0x010101u;
        }
    }
}
static void draw_preview(int x0) {
    int w = (int)win.width - x0 - 24, x = x0 + 12, y = TOP_H + 14, bottom = (int)win.height - FOOT_H - 4; char pvb[48], nm[48];
    int iw = jt_text_width(JT_FACE_BODY, pv_info);
    fit(nm, sizeof nm, pretty(pv_name, 0, pvb), w - iw - 24);
    text_at(JT_FACE_BOLD, x, y + 8, INK, nm);
    text_at(JT_FACE_BODY, x + w - iw, y + 8, DIM, pv_info);
    y += 26; fill(x, y - 5, w, 1, RULE);
    if (previewing == PV_TEXT) draw_text(x, y, w, bottom);
    else if (previewing == PV_BYTES) draw_bytes(x, y, w, bottom);
    else if (previewing == PV_SOUND) {
        int mid = (y + bottom) / 2, half = (bottom - y) * 2 / 5;
        if (!pv_wave) { text_at(JT_FACE_BOLD, x, mid - 10, INK, pv_song[0] ? pv_song : nm); text_at(JT_FACE_BODY, x, mid + 12, DIM, pv_by[0] ? pv_by : "A song"); }
        else for (int i = 0; i < w / 4; i++) { int v = ar->wave[i * WAVE / (w / 4)] * half / 128; fill(x + i * 4, mid - v, 3, v * 2 + 1, TINT[K_MUSIC]); }
    } else draw_picture(x, y + 4, w, bottom - y - 8);
}
static void draw(void) {
    int W = (int)win.width, H = (int)win.height;
#if !defined(__i386__)
    dark = jt_dark();
#endif
    fill(0, 0, W, H, BG);
    fill(0, 0, SB_W, H, SIDE);
    fill(SB_W, 0, 1, H, RULE);
    /* sidebar */
    text_at(JT_FACE_BODY, 12, 14, FADE, builtin ? "Built in" : "Places");
    for (int p = 0; p < place_n && !builtin; p++) {
        int y = TOP_H + p * 26;
        if (p == place) slab(6, y, SB_W - 12, 24, 5, focus_side ? SEL : SELOFF);
        place_glyph(14, y + 5, p);
        text_at(JT_FACE_BODY, 36, y + 12, p == place ? INK : DIM, place_name[p]);
    }
    int x0 = SB_W + 1;
    fill(x0, TOP_H - 1, W - x0, 1, RULE);
    if (cwd[0] && !builtin) {   /* Back */
        disc(x0 + 22, TOP_H / 2, 10, SELOFF);
        for (int i = 0; i < 5; i++) { fill(x0 + 19 + i, TOP_H / 2 - 1 - i, 2, 1, ACCENT); fill(x0 + 19 + i, TOP_H / 2 - 1 + i, 2, 1, ACCENT); }
    }
    crumbs(-1);
    if (previewing) draw_preview(x0);
    else {
        int vis = visible(), cols = columns(), row = sel / cols, first = top / cols;
        if (row < first) first = row;
        if (row >= first + vis) first = row - vis + 1;
        top = first * cols;
        draw_views();
        if (grid) draw_icons(x0);
        else for (int r = 0; r < vis && top + r < nent; r++) {
            int i = top + r, y = TOP_H + r * ROW_H;
            struct jt_dirent *d = &ar->de[i];
            int kx = W - x0 >= 400 ? W - 180 : 0;   /* the Kind column, in a window wide enough */
            if (i == sel) slab(x0 + 6, y + 1, W - x0 - 12, ROW_H - 2, 5, focus_side ? SELOFF : SEL);
            icon(x0 + 14, y + 4, kind_of(d), 1);
            char nm[48], pb[48]; fit(nm, sizeof nm, builtin ? d->name : pretty(d->name, d->is_dir, pb), (kx ? kx : W - 76) - x0 - 46);
            text_at(JT_FACE_BODY, x0 + 38, y + ROW_H / 2, INK, nm);
            if (kx) text_at(JT_FACE_BODY, kx, y + ROW_H / 2, DIM, builtin ? "App" : KIND[kind_of(d)]);
            char sz[16];
            if (builtin) { sz[0] = 0; const char *t = "built in"; int q = 0; for (; t[q]; q++) sz[q] = t[q]; sz[q] = 0; }
            else if (d->is_dir) { sz[0] = '-'; sz[1] = '-'; sz[2] = 0; }
            else size_str(d->size, sz);
            text_at(JT_FACE_BODY, W - 16 - jt_text_width(JT_FACE_BODY, sz), y + ROW_H / 2, DIM, sz);
        }
        if (nent == 0) text_at(JT_FACE_BODY, x0 + 38, TOP_H + 20, FADE, "This folder is empty");
    }
    /* status line */
    fill(x0, H - FOOT_H, W - x0, 1, RULE);
    char st[80]; int q = 0;
    if (builtin) { const char *t = "No card or no JT folder: showing the apps built in"; for (; t[q]; q++) st[q] = t[q]; }
    else if (previewing) { const char *t = previewing == PV_SOUND ? "Enter plays it in Music. Backspace to close" : previewing == PV_FILM ? "Enter plays it in Movies. Backspace to close" : pv_more ? "The first 64 KB. Backspace to close" : previewing == PV_TEXT ? TEXT_HINT : "Read only. Backspace to close"; for (; t[q]; q++) st[q] = t[q]; }
    else {
        int v = nent; char nb[12]; int n = 0;
        do { nb[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (n) st[q++] = nb[--n];
        const char *t = nent == 1 ? " item" : " items"; for (int i = 0; t[i]; i++) st[q++] = t[i];
    }
    st[q] = 0;
    text_at(JT_FACE_BODY, x0 + 14, H - FOOT_H / 2, DIM, st);
}

static void select_row(int i) {
    if (i < 0 || i >= nent) return;
    sel = i;
    say("finder: select="); say(ar->de[sel].name); say("\n");
}
static void set_view(int g) {   /* 30.60.2: kept on the card, so the next window opens the same way; with no card it lasts this one */
    int changed = g != grid;
    grid = g; say(g ? "finder: layout=icons\n" : "finder: layout=list\n");
    if (changed && !builtin && jt_writefile(VIEW_FILE, g ? "view=1\n" : "view=0\n", 7) == 7) say("finder: saved layout\n");
}
static void view_load(void) {
    char b[8];
    if (jt_readfile(VIEW_FILE, b, sizeof b) >= 6 && !memcmp(b, "view=1", 6)) { grid = 1; say("finder: layout=icons\n"); }
}
/* Returns 1 when the window should close. */
static int on_key(int k) {
    if (k == JT_KEY_ESC) { if (previewing) { previewing = 0; return 0; } return 1; }
    if (previewing) {
        int most = pv_lines > pv_page ? pv_lines - pv_page : 0;
        if (k == JT_KEY_ENTER && (previewing == PV_SOUND || previewing == PV_FILM)) play();
#if !defined(__i386__)
        else if (k == 'e' && previewing == PV_TEXT) { say("finder: edit="); say(pv_path); say("\n"); if (jt_launch_with("plain", pv_path) < 0) say("finder: launch refused\n"); }   /* 30.44.0 */
#endif
        else if (k == 8 || k == 127 || k == JT_KEY_LEFT || k == JT_KEY_ENTER) previewing = 0;
        else if (previewing == PV_TEXT || previewing == PV_BYTES) {
            pv_top += k == JT_KEY_DOWN ? 1 : k == JT_KEY_UP ? -1 : k == ' ' ? pv_page - 1 : 0;
            if (pv_top > most) pv_top = most;
            if (pv_top < 0) pv_top = 0;
        }
        return 0;
    }
    if (k == '`') { say("finder: crashing on purpose\n"); *(volatile int *)0 = 1; }
    if (k == '1' || k == '2') { set_view(k == '2'); return 0; }
    if (k == '\t') { focus_side = !focus_side && !builtin; return 0; }
    int cols = columns();
    if (grid && !focus_side && k == JT_KEY_LEFT && sel % cols) { select_row(sel - 1); return 0; }   /* in the first column Left is the sidebar, as in the list */
    if (grid && !focus_side && k == JT_KEY_RIGHT) { select_row(sel + 1); return 0; }
    if (k == JT_KEY_LEFT) { if (!builtin) focus_side = 1; return 0; }
    if (k == JT_KEY_RIGHT) { focus_side = 0; return 0; }
    if (focus_side) {
        if (k == JT_KEY_UP && place > 0) go_place(place - 1);
        else if (k == JT_KEY_DOWN && place + 1 < place_n) go_place(place + 1);
        else if (k == JT_KEY_ENTER) focus_side = 0;
        return 0;
    }
    if (k == JT_KEY_UP) select_row(sel >= cols ? sel - cols : sel);
    else if (k == JT_KEY_DOWN) select_row(sel + cols < nent ? sel + cols : sel / cols < (nent - 1) / cols ? nent - 1 : sel);   /* a short last row: its last icon */
    else if (k == JT_KEY_ENTER) open_sel();
    else if (k == 8 || k == 127) go_up();
    return 0;
}
static void on_click(int x, int y) {
    int vx = x - ((int)win.width - VIEWS_W);
    if (!previewing && y < TOP_H && vx >= 0 && vx < 48) { set_view(vx >= 24); return; }
    if (x > SB_W && y < TOP_H && !builtin) {   /* 26.25.0: Back, or a part of the path */
        if (cwd[0] && x < SB_W + 38) { if (previewing) previewing = 0; else go_up(); return; }
        int cut = crumbs(x); if (cut < 0) return;
        previewing = 0; focus_side = 0; cwd[cut] = 0; say("finder: crumb\n"); load(); return;
    }
    if (previewing) return;
    if (x < SB_W) {
        int p = (y - TOP_H) / 26;
        if (!builtin && y >= TOP_H && p >= 0 && p < place_n) { focus_side = 1; go_place(p); }
        return;
    }
    focus_side = 0;
    if (y < TOP_H || y >= (int)win.height - FOOT_H) return;
    int i = top + (y - TOP_H) / ROW_H;
    if (grid) {
        int gx = x - SB_W - 7, c = gx / cell_w(), r = (y - TOP_H) / CELL_H;
        if (gx < 0 || c >= columns() || r >= visible()) return;
        i = top + r * columns() + c;
    }
    if (i < 0 || i >= nent) return;
    if (i == sel) open_sel(); else select_row(i);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say("finder: no window\n"); jt_exit(1); }
    ar = malloc(sizeof *ar);
    if (!ar) { say("finder: no memory\n"); jt_exit(1); }
    say("finder: window "); say_num((int)win.width); say("x"); say_num((int)win.height); say("\n");
    view_load();
    find_places();
    go_place(0);
    static char a[64] JT_DATA; int an = jt_args(a, sizeof a - 1);
    if (an > 0) {   /* 30.9.0: Spotlight shows one file: its folder, it chosen, a text file read out */
        a[an] = 0; int cut = 0, k = 0;
        for (int i = 0; a[i]; i++) if (a[i] == '/') cut = i;
        for (; k < cut && k < PATH_MAX_LEN; k++) cwd[k] = a[k];
        cwd[k] = 0; load();
        for (int i = 0; i < nent; i++) { const char *n = ar->de[i].name, *b = a + (cut ? cut + 1 : 0); int j = 0; while (n[j] && n[j] == b[j]) j++; if (!n[j] && !b[j]) { sel = i; say("finder: shows="); say(n); say("\n"); open_sel(); break; } }
    }
    draw();
    unsigned flags = JT_POLL_PRESENT; int settled = 0;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {
#if !defined(__i386__)
            if (jt_dark() != dark) { draw(); say(dark ? "finder: theme dark\n" : "finder: theme light\n"); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
            if (!settled) { settled = 1; make_places(); draw(); flags = JT_POLL_PRESENT; continue; }
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            if (ev.a < 0 || ev.b < 0 || ev.a >= (int)win.width || ev.b >= (int)win.height) break;   /* the red dot */
            on_click(ev.a, ev.b);
        } else if (ev.kind == JT_EV_KEY || (ev.kind == JT_EV_BACK && (ev.a = 8))) {   /* "go back" is Backspace here: the open file shuts, or a folder up */
            if (on_key(ev.a)) break;
        }
        draw(); flags = JT_POLL_PRESENT;
    }
    say("finder: closed\n");
    jt_exit(0);
}
