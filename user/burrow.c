/* burrow: the Files app as a real ring-3 program.
 *
 * Same look and behavior as kernel/files.h: a List / Icons toolbar, the
 * current folder as an icon grid or a plain list, folders first, arrows
 * move the selection, Enter opens a folder, Backspace goes up, a click
 * selects (a second click on the selected folder opens it), Esc closes.
 * It keeps its own cwd string and hands it to SYS_READDIR, the way
 * user/search.c does, so nothing outside the app moves. Type is the
 * antialiased libjt face. The backquote key is the deliberate crash.
 *
 * The List / Icons choice persists in BURROW.TXT ("view=0" or "view=1"),
 * read at start and rewritten on every change through the ordinary file
 * syscalls, so SETTINGS.TXT's other keys are never touched. Serial markers
 * (burrow: view=N, burrow: saved view=N, burrow: cwd=PATH n=COUNT) let the
 * ring-3 check follow it. Not reproduced: opening a file in another app,
 * drag to Trash.
 *
 * 26.25.0, the mobbin pass (Finder, Transmit, Commander One, Documents): white and cool grey, blue folders, pages with a
 * colour for their kind, names centred under them, the list with Kind and Size, a path whose parts and Back are to click,
 * and a panel on the right that says what the chosen thing is and reads the start of a text file. Drawn at 2x.
 *
 * 30.32.0, Preview (issue 1278): Enter, or a second click, on a file shows it in this window, by its bytes and not its name:
 * text (its first 64 KB; Up, Down, Space and the wheel scroll), a JPEG or a PNG. Backspace, Enter, Left, Esc or Back shuts
 * it. Marker: burrow: open=NAME text, picture or none. 30.40.0: a BMP too, which is what a screenshot is saved as.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"

int jpeg_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);
int jpeg_decode_scaled32(const unsigned char *data, unsigned int len, unsigned int *dst, unsigned int dw, unsigned int dh, unsigned int *w, unsigned int *h);
int png_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);

#define BG     0x00FFFFFF
#define INK    0x001C1C1E
#define DIM    0x00636368
#define SEL    0x00DCEBFD
#define BTN    0x00F2F2F7
#define BTN_ON 0x000062CC
#define RULE   0x00DCDCE1
#define BLUE   0x000062CC
#define FOLD_B 0x003D94EE   /* a folder's back and tab */
#define FOLD_F 0x006BB2F8   /* its front */
#define PAGE   0x00FFFFFF
#define EDGE   0x00B4B4BC
#define LINES  0x00C8C8D0

#define TB_Y 9
#define TB_W 64
#define TB_H 23
#define TOP_H 41
#define LIST_Y0 72
#define LIST_H 24
#define TILE 96
#define ICON 44
#define ICON_TOP 58
#define SIDE_W (win.width >= 700 ? 220 : 0)   /* the panel about the chosen one */
#define LOOK 360
#define SHOW_MAX (6u << 20)   /* the most of a file that is read to show it, SYS_READFILE's own limit: a 1920x1080 screenshot is just under, and a task's heap is 8 MB */
#define TEXT_MAX 65536

extern char _user_end[];

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct jt_dirent *raw JT_DATA = 0;
static int order[JT_READDIR_MAX] JT_DATA = {0};
static int count JT_DATA = 0;
static char cwd[JT_PATH_MAX + 1] JT_DATA = {0};
static int sel JT_DATA = 0;
static int view JT_DATA = 1; /* 0 list, 1 icons */
static int top JT_DATA = 0;   /* the first row shown */
static int looked JT_DATA = -1;   /* whose start `look` holds */
static char *look JT_DATA = 0;
enum { PV_NONE, PV_TEXT, PV_PICTURE, PV_OTHER };
static int pv JT_DATA = PV_NONE;   /* how the open file is shown; PV_NONE is the folder */
static unsigned char *file JT_DATA = 0;   /* the open file's bytes */
static unsigned *pic JT_DATA = 0;   /* the open picture, already at its size on screen */
static int pic_w JT_DATA = 0, pic_h JT_DATA = 0;
static int skip JT_DATA = 0, more JT_DATA = 0;   /* text lines above the window, and whether any are below it */

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void pill(int x, int y, int w, unsigned c) { rect(x + 11, y, w - 22, TB_H, c); jt_disc(&win, x + 11, y + 11, 11, c); jt_disc(&win, x + w - 12, y + 11, 11, c); }
static void mid(int face, const char *s, int x, int w, int y, unsigned fg) { jt_text_draw(&win, face, x + (w - jt_text_width(face, s)) / 2, y, fg, s); }
static void text(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }

/* A file name as the line(s) it needs. A short name stays on one line. A longer one breaks onto a second
   line, and if that still does not fit it keeps "..." and the tail, so the extension survives. With
   lines = 1 (the list view) nothing wraps: the end is cut and "..." added. Buffers are LABEL_BUF wide. */
#define LABEL_BUF (JT_DIRENT_NAME + 6)
static int fits_n(const char *s, int n, int maxw) {
    char t[LABEL_BUF]; for (int i = 0; i < n; i++) t[i] = s[i];
    t[n] = 0; return jt_text_width(JT_FACE_BODY, t) <= maxw;
}
static void label(char *l1, char *l2, const struct jt_dirent *e, int maxw, int lines) {
    char full[LABEL_BUF]; int n = 0;
    while (e->name[n] && n < JT_DIRENT_NAME - 1) { full[n] = e->name[n]; n++; }
    full[n] = 0; l1[0] = 0; l2[0] = 0;
    if (fits_n(full, n, maxw)) { for (int i = 0; i <= n; i++) l1[i] = full[i]; return; }
    if (lines == 1) {
        for (int a = n - 1; a >= 1; a--) {
            for (int i = 0; i < a; i++) l1[i] = full[i];
            l1[a] = '.'; l1[a + 1] = '.'; l1[a + 2] = '.'; l1[a + 3] = 0;
            if (jt_text_width(JT_FACE_BODY, l1) <= maxw) return;
        }
        return;
    }
    int a = 1; while (a < n && fits_n(full, a + 1, maxw)) a++;
    for (int d = a; d > 1; d--)                       /* prefer to break before the dot: "WEATHER" then ".TXT" */
        if (full[d] == '.') { a = d; break; }
    for (int i = 0; i < a; i++) l1[i] = full[i];
    l1[a] = 0;
    const char *rest = full + a; int rl = n - a;
    if (fits_n(rest, rl, maxw)) { for (int i = 0; i <= rl; i++) l2[i] = rest[i]; return; }
    for (int t = rl - 1; t >= 1; t--) {
        l2[0] = l2[1] = l2[2] = '.';
        for (int k = 0; k < t; k++) l2[3 + k] = rest[rl - t + k];
        l2[3 + t] = 0;
        if (jt_text_width(JT_FACE_BODY, l2) <= maxw) return;
    }
}

static int tb_x(int i) { return (int)win.width - 20 - (2 - i) * (TB_W + 8) + 8; }
static int tb_at(int cx, int cy) {
    if (cy < TB_Y || cy >= TB_Y + TB_H) return -1;
    for (int i = 0; i < 2; i++) if (cx >= tb_x(i) && cx < tb_x(i) + TB_W) return i;
    return -1;
}
static int cols(void) { int w = ((int)win.width - SIDE_W - 32) / TILE; return w < 1 ? 1 : w; }

static void view_load(void) {
    char b[16];
    int fd = jt_open("BURROW.TXT", JT_O_RDONLY);
    if (fd < 0) return;
    int n = jt_read(fd, b, sizeof b - 1);
    jt_close(fd);
    if (n >= 6 && b[0] == 'v' && b[1] == 'i' && b[2] == 'e' && b[3] == 'w' && b[4] == '=' && (b[5] == '0' || b[5] == '1'))
        view = b[5] - '0';
}
static void set_view(int v) {
    if (v == view) return;
    view = v;
    char b[8] = {'v', 'i', 'e', 'w', '=', (char)('0' + v), '\n', 0};
    int fd = jt_open("BURROW.TXT", JT_O_WRONLY | JT_O_CREAT | JT_O_TRUNC);
    if (fd < 0) return;
    jt_write(fd, b, 7);
    jt_close(fd);
    jt_write(1, v ? "burrow: saved view=1\n" : "burrow: saved view=0\n", 21); /* one write: the kernel logs each write as its own serial line */
}
static void say_cwd(void) {
    char b[JT_PATH_MAX + 32];
    int l = 0;
    const char *h = "burrow: cwd=";
    while (*h) b[l++] = *h++;
    for (int i = 0; cwd[i] && l < JT_PATH_MAX + 12; i++) b[l++] = cwd[i];
    b[l++] = ' '; b[l++] = 'n'; b[l++] = '=';
    char d[8]; int nd = 0, v = count;
    if (!v) d[nd++] = '0';
    while (v) { d[nd++] = (char)('0' + v % 10); v /= 10; }
    while (nd) b[l++] = d[--nd];
    b[l++] = '\n';
    jt_write(1, b, (unsigned)l);
}

/* Folders first, each group in the kernel's own listing order. */
static void reload(void) {
    int r = jt_readdir(cwd, raw, JT_READDIR_MAX);
    int n = r < 0 ? 0 : (r > JT_READDIR_MAX ? JT_READDIR_MAX : r);
    count = 0; looked = -1; top = 0;
    for (int i = 0; i < n; i++) if (raw[i].is_dir) order[count++] = i;
    for (int i = 0; i < n; i++) if (!raw[i].is_dir) order[count++] = i;
    if (sel >= count) sel = count > 0 ? count - 1 : 0;
}

/* What a file is, from the end of its name: the word for it, and its colour. */
static const struct { const char *ext, *kind; unsigned c; } KIND[] = {
    {"TXT", "Text", 0x0063748A}, {"MD", "Text", 0x0063748A}, {"BIN", "Program", 0x002E9E6B}, {"APP", "App", 0x002E9E6B},
    {"WAV", "Sound", 0x00D6417F}, {"MP3", "Sound", 0x00D6417F}, {"BMP", "Picture", 0x00E09A00}, {"JPG", "Picture", 0x00E09A00},
    {"PNG", "Picture", 0x00E09A00}, {"HTM", "Web page", 0x007A5AE0}, {0, "File", 0x008E8E93} };
static int kind_of(const struct jt_dirent *e) {
    int n = 0, dot = -1, k = 0;
    for (; n < JT_DIRENT_NAME && e->name[n]; n++) if (e->name[n] == '.') dot = n;
    for (; KIND[k].ext; k++) {
        int i = 0;
        while (dot >= 0 && KIND[k].ext[i] && (e->name[dot + 1 + i] & ~32) == KIND[k].ext[i]) i++;
        if (dot >= 0 && i && !KIND[k].ext[i] && !e->name[dot + 1 + i]) break;
    }
    return k;
}
/* "262 bytes", "33 KB", "1.4 MB" */
static void size_of(char *b, unsigned v) {
    const char *u = " bytes"; int tenth = -1, l = 0, nd = 0; char d[12];
    if (v >= 1048576u) { tenth = (int)(v % 1048576u * 10u / 1048576u); v /= 1048576u; u = " MB"; }
    else if (v >= 10000u) { v = (v + 512u) / 1024u; u = " KB"; }
    do d[nd++] = (char)('0' + v % 10u); while (v /= 10u);
    while (nd) b[l++] = d[--nd];
    if (tenth >= 0) { b[l++] = '.'; b[l++] = (char)('0' + tenth); }
    while (*u) b[l++] = *u++;
    b[l] = 0;
}

/* A rectangle with round corners of radius r. */
static void slab(int x, int y, int w, int h, int r, unsigned c) {
    rect(x + r, y, w - 2 * r, h, c); rect(x, y + r, w, h - 2 * r, c);
    for (int i = 0; i < 4; i++) jt_disc(&win, i & 1 ? x + w - 1 - r : x + r, i & 2 ? y + h - 1 - r : y + r, r, c);
}
static void glyph(int x, int y, int size, const struct jt_dirent *e) {
    if (e->is_dir) {
        int r = size / 16 + 1;
        slab(x, y + size / 8, size * 2 / 5, size / 2, r, FOLD_B);
        slab(x, y + size / 4, size, size / 2, r, FOLD_B);
        slab(x, y + size * 3 / 8, size, size / 2, r, FOLD_F);
        return;
    }
    int w = size * 3 / 4, fold = size / 4, k = kind_of(e); x += (size - w) / 2;
    rect(x, y, w - fold, size, EDGE); rect(x, y + fold, w, size - fold, EDGE);
    rect(x + 1, y + 1, w - fold - 1, size - 2, PAGE); rect(x + 1, y + fold, w - 2, size - fold - 1, PAGE);
    for (int i = 0; i < fold; i++) rect(x + w - fold, y + i, i + 1, 1, LINES);
    if (size < 30) { rect(x + 1, y + size - 5, w - 2, 4, KIND[k].c); return; }
    for (int i = 0; i < 3; i++) rect(x + 6, y + size / 4 + i * 5, w - 12 - (i == 2 ? 6 : 0) - (i ? 0 : fold - 4), 2, LINES);
    rect(x + 1, y + size * 5 / 8, w - 2, size * 3 / 8 - 1, KIND[k].c);
}

/* The path as parts to click, "Files > DOCS": part 0 is the root. Returns where part i starts, draws when asked. */
static int crumb(int draw_it, int px) {
    int x = 20 + (cwd[0] || pv ? 72 : 0), part = 0, i = 0; char b[JT_DIRENT_NAME + 1] = "Files";
    for (;;) {
        int last = !cwd[i], w = jt_text_width(last ? JT_FACE_BOLD : JT_FACE_BODY, b);
        if (draw_it && x + w < tb_x(0) - 12) jt_text_draw(&win, last ? JT_FACE_BOLD : JT_FACE_BODY, x, TB_Y + 3, last ? INK : BLUE, b);
        if (!draw_it && px >= x && px < x + w) return last ? -1 : part;
        x += w; if (last) return -1;
        if (draw_it && x + 20 < tb_x(0) - 12) text(">", x + 7, TB_Y + 3, DIM);
        x += 22; part++;
        if (cwd[i] == '/') i++;
        int n = 0; while (cwd[i] && cwd[i] != '/') { if (n < JT_DIRENT_NAME) b[n++] = cwd[i]; i++; }
        b[n] = 0;
    }
}

/* e's path from the root, into JT_PATH_MAX + 1 bytes. */
static void path_of(char *p, const struct jt_dirent *e) {
    int l = 0;
    while (cwd[l]) { p[l] = cwd[l]; l++; }
    if (l && l < JT_PATH_MAX) p[l++] = '/';
    for (int i = 0; e->name[i] && l < JT_PATH_MAX; i++) p[l++] = e->name[i];
    p[l] = 0;
}
/* Text wrapped at spaces between tx and right, down to bottom, its first `above` lines left out. 1 when some did not fit. */
static int flow(const char *s, int tx, int y, int right, int bottom, int above) {
    int cx = tx;
    while (*s && y + 18 < bottom) {
        if (*s == '\n') { cx = tx; if (above) above--; else y += 18; s++; continue; }
        char word[24]; int n = 0; const char *from = s;
        while (*s && *s != '\n' && n < 23) {
            unsigned char ch = (unsigned char)*s++;
            if (ch == '\r' || (ch & 0xC0) == 0x80) continue;   /* a letter past ASCII is one '?', not one for each byte */
            word[n++] = ch >= 0xC0 ? '?' : ch >= 32 && ch < 127 ? (char)ch : ' ';
            if (ch == ' ') break;
        }
        word[n] = 0;
        int w = jt_text_width(JT_FACE_BODY, word);
        if (cx > tx && cx + w > right) { cx = tx; if (above) above--; else y += 18; s = from; continue; }
        if (!above) jt_text_draw(&win, JT_FACE_BODY, cx, y, INK, word);
        cx += w;
    }
    return *s != 0;
}

/* ---- the open file ---- */
static void shut(void) {   /* the last one taken is freed first, so the heap is one block again */
    if (pic) free(pic);
    if (file) free(file);
    pic = 0; file = 0; pv = PV_NONE;
}
static int is_text(int n) {   /* no zero byte, and next to no control codes */
    int odd = 0;
    for (int i = 0; i < n; i++) { if (!file[i]) return 0; if (file[i] < 32 && file[i] != '\n' && file[i] != '\r' && file[i] != '\t') odd++; }
    return odd * 50 <= n;
}
static unsigned le32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
/* "BM" and the header's four zero bytes, so a text that starts "BM" stays a text. */
static int is_bmp(int n) { return n >= 54 && file[0] == 'B' && file[1] == 'M' && !le32(file + 6); }
/* An uncompressed 24 or 32 bit BMP (a screenshot), sampled straight into pic: a whole decoded copy would not fit the heap. */
static int bmp(unsigned n, unsigned w, unsigned h) {
    unsigned off = le32(file + 10), bpp = file[28] / 8u, stride = (w * bpp + 3u) & ~3u;
    int flipped = (int)le32(file + 22) > 0;   /* bottom row first, the usual way */
    if ((file[28] != 24 && file[28] != 32) || file[29] || le32(file + 30) || off > n || stride * h > n - off) return 0;
    for (int y = 0; y < pic_h; y++) {
        unsigned row = (unsigned)y * h / (unsigned)pic_h;
        const unsigned char *line = file + off + (flipped ? h - 1 - row : row) * stride;
        for (int x = 0; x < pic_w; x++) {
            const unsigned char *p = line + (unsigned)x * w / (unsigned)pic_w * bpp;
            pic[y * pic_w + x] = (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0];
        }
    }
    return 1;
}
/* The size a JPEG, a PNG or a BMP says it is, read before any buffer is asked for. */
static int picture_size(unsigned n, unsigned *w, unsigned *h) {
    const unsigned char *d = file; *w = *h = 0;
    if (d[0] == 'B') { int tall = (int)le32(d + 22); *w = le32(d + 18); *h = tall < 0 ? 0u - (unsigned)tall : (unsigned)tall; }
    else if (d[0] == 0x89) { if (n >= 24) { *w = (unsigned)d[16] << 24 | d[17] << 16 | d[18] << 8 | d[19]; *h = (unsigned)d[20] << 24 | d[21] << 16 | d[22] << 8 | d[23]; } }
    else for (unsigned p = 2; p + 9 <= n && d[p] == 0xFF;) {
        if (d[p + 1] == 0xFF) { p++; continue; }
        if (d[p + 1] == 0xC0 || d[p + 1] == 0xC2) { *h = (unsigned)(d[p + 5] << 8 | d[p + 6]); *w = (unsigned)(d[p + 7] << 8 | d[p + 8]); break; }
        p += 2u + (unsigned)(d[p + 2] << 8 | d[p + 3]);
    }
    return *w && *h && *w <= 16384 && *h <= 16384;
}
static int picture(unsigned n) {   /* fitted to the window, never blown up */
    unsigned w, h, ch = 0; unsigned char *px = 0; int jpg = file[0] == 0xFF, mw = (int)win.width - 40, mh = (int)win.height - TOP_H - 62;
    if (mw < 1 || mh < 1 || !picture_size(n, &w, &h)) return 0;
    pic_w = (int)w; pic_h = (int)h;
    if (pic_w > mw) { pic_h = (int)h * mw / (int)w; pic_w = mw; }
    if (pic_h > mh) { pic_w = (int)w * mh / (int)h; pic_h = mh; }
    if (pic_w < 1) pic_w = 1;
    if (pic_h < 1) pic_h = 1;
    pic = (unsigned *)malloc((unsigned)(pic_w * pic_h) * 4u);
    if (!pic) return 0;
    if (file[0] == 'B') return bmp(n, w, h);
    if (jpg && jpeg_decode_scaled32(file, n, pic, (unsigned)pic_w, (unsigned)pic_h, &w, &h) == 0) return 1;   /* a row at a time, so a photo fits */
    if ((jpg ? jpeg_decode(file, n, &px, &w, &h, &ch) : png_decode(file, n, &px, &w, &h, &ch)) != 0 || !px) return 0;   /* a grey JPEG, or a PNG */
    for (int y = 0; y < pic_h; y++) for (int x = 0; x < pic_w; x++) {
        const unsigned char *p = px + ((unsigned)y * h / (unsigned)pic_h * w + (unsigned)x * w / (unsigned)pic_w) * ch;
        unsigned a = ch == 4 ? p[3] : 255, out = 0;
        for (int k = 0; k < 3; k++) out = out << 8 | (p[ch >= 3 ? k : 0] * a + 255 * (255 - a)) / 255;   /* over the white page */
        pic[y * pic_w + x] = out;
    }
    free(px);
    return 1;
}
static void show(void) {
    static const char *const what[] = { "", " text\n", " picture\n", " none\n" };
    const struct jt_dirent *e = &raw[order[sel]]; char p[JT_PATH_MAX + 1], b[JT_DIRENT_NAME + 32];
    unsigned cap = e->size < SHOW_MAX ? e->size : SHOW_MAX; int n = 0, l = 0;
    shut(); skip = 0; pv = PV_OTHER; path_of(p, e);
    if (cap) file = (unsigned char *)malloc(cap + 1);
    if (file) n = jt_readfile(p, file, cap);
    if (n > 3 && ((file[0] == 0xFF && file[1] == 0xD8) || (file[0] == 0x89 && file[1] == 'P' && file[2] == 'N') || is_bmp(n))) { if (picture((unsigned)n)) pv = PV_PICTURE; }
    else if (n > 0) {
        if (n > TEXT_MAX) n = TEXT_MAX;
        file[n] = 0;
        if (is_text(n)) pv = PV_TEXT;
    }
    for (const char *s = "burrow: open="; *s; s++) b[l++] = *s;
    for (int i = 0; i < JT_DIRENT_NAME && e->name[i]; i++) b[l++] = e->name[i];
    for (const char *s = what[pv]; *s; s++) b[l++] = *s;
    jt_write(1, b, (unsigned)l);
}
static void scroll(int d) {
    if (pv != PV_TEXT || (d > 0 && !more)) return;
    skip += d; if (skip < 0) skip = 0;
}
static void page(void) {
    const struct jt_dirent *e = &raw[order[sel]]; char lb[LABEL_BUF], lb2[LABEL_BUF];
    int W = (int)win.width, y = TOP_H + 12, bottom = (int)win.height - 16;
    label(lb, lb2, e, W - 180, 1); jt_text_draw(&win, JT_FACE_BOLD, 20, y, INK, lb);
    size_of(lb, e->size); text(lb, W - 20 - jt_text_width(JT_FACE_BODY, lb), y, DIM);
    y += 28;
    if (pv == PV_TEXT) more = flow((const char *)file, 20, y, W - 20, bottom, skip);
    else if (pv == PV_PICTURE) {
        int x0 = (W - pic_w) / 2, y0 = y + (bottom - y - pic_h) / 2;
        for (int r = 0; r < pic_h; r++) for (int c = 0; c < pic_w; c++) win.pixels[(y0 + r) * W + x0 + c] = pic[r * pic_w + c];
    } else text(e->size ? "Files shows text, JPEG, PNG and BMP. This is something else, or too big." : "This file is empty", 20, y, DIM);
}

static void panel(void) {
    int x = (int)win.width - SIDE_W, w = SIDE_W, y = TOP_H + 18; char b[40];
    rect(x, TOP_H, w, (int)win.height - TOP_H, BTN); rect(x, TOP_H, 1, (int)win.height - TOP_H, RULE);
    if (!count) return;
    const struct jt_dirent *e = &raw[order[sel]]; char lb[LABEL_BUF], lb2[LABEL_BUF];
    glyph(x + (w - 64) / 2, y, 64, e); y += 76;
    label(lb, lb2, e, w - 24, 1); mid(JT_FACE_BOLD, lb, x, w, y, INK); y += 20;
    size_of(b, e->size);
    mid(JT_FACE_BODY, e->is_dir ? "Folder" : KIND[kind_of(e)].kind, x, w, y, DIM); y += 18;
    if (!e->is_dir) { mid(JT_FACE_BODY, b, x, w, y, DIM); y += 18; }
    if (looked != order[sel]) {   /* the start of a text file, read once for each one chosen */
        char p[JT_PATH_MAX + 1]; int n = 0; looked = order[sel];
        path_of(p, e);
        if (!e->is_dir && KIND[kind_of(e)].c == KIND[0].c) n = jt_readfile(p, look, LOOK - 1);   /* 30.32.0: not jt_readat, which this kernel does not have */
        look[n > 0 ? n : 0] = 0;
    }
    if (!look[0]) return;
    y += 10; rect(x + 16, y, w - 32, (int)win.height - y - 16, BG);
    flow(look, x + 26, y + 8, x + w - 26, (int)win.height - 16, 0);
}

static void draw(void) {
    char lb[LABEL_BUF], lb2[LABEL_BUF];
    int W = (int)win.width - SIDE_W, H = (int)win.height, c = cols();
    rect(0, 0, (int)win.width, H, BG);
    const char *names[2] = {"List", "Icons"};
    for (int i = 0; i < 2; i++) {
        pill(tb_x(i), TB_Y, TB_W, i == view ? BTN_ON : BTN);
        mid(JT_FACE_BODY, names[i], tb_x(i), TB_W, TB_Y + 3, i == view ? BG : BLUE);
    }
    if (cwd[0] || pv) { pill(20, TB_Y, 60, BTN); mid(JT_FACE_BODY, "Back", 20, 60, TB_Y + 3, BLUE); }
    crumb(1, 0);
    rect(0, TOP_H - 1, (int)win.width, 1, RULE);
    if (pv) { page(); return; }
    /* 26.25.0: a long folder scrolls, the chosen one always on screen */
    int line = view == 1 ? sel / c : sel, fit = (H - (view == 1 ? ICON_TOP : LIST_Y0) - 4) / (view == 1 ? TILE : LIST_H);
    if (fit < 1) fit = 1;
    if (line < top) top = line;
    if (line >= top + fit) top = line - fit + 1;
    if (!count) { text("Nothing in this folder", 20, LIST_Y0, DIM); }
    else if (view == 1) {
        for (int i = top * c; i < count && i < (top + fit) * c; i++) {
            int x = 20 + (i % c) * TILE, y = ICON_TOP + (i / c - top) * TILE;
            const struct jt_dirent *e = &raw[order[i]];
            if (i == sel) rect(x - 4, y - 6, TILE - 4, TILE - 4, SEL);
            glyph(x + (TILE - 12 - ICON) / 2, y, ICON, e);
            label(lb, lb2, e, TILE - 12, 2);
            mid(JT_FACE_BODY, lb, x, TILE - 12, y + ICON + 6, INK);
            if (lb2[0]) mid(JT_FACE_BODY, lb2, x, TILE - 12, y + ICON + 22, INK);
        }
    } else {
        int kx = W - 190, sx = W - 20;
        text("Name", 46, TOP_H + 7, DIM); text("Kind", kx, TOP_H + 7, DIM); text("Size", sx - jt_text_width(JT_FACE_BODY, "Size"), TOP_H + 7, DIM);
        rect(20, LIST_Y0 - 5, W - 40, 1, RULE);
        for (int i = top; i < count && i < top + fit; i++) {
            int y = LIST_Y0 + (i - top) * LIST_H;
            const struct jt_dirent *e = &raw[order[i]];
            if (i == sel) rect(12, y - 3, W - 24, LIST_H, SEL);
            glyph(20, y, 18, e);
            label(lb, lb2, e, kx - 60, 1); text(lb, 46, y + 1, INK);
            text(e->is_dir ? "Folder" : KIND[kind_of(e)].kind, kx, y + 1, DIM);
            if (!e->is_dir) { size_of(lb, e->size); text(lb, sx - jt_text_width(JT_FACE_BODY, lb), y + 1, DIM); }
        }
    }
    if (SIDE_W) panel();
}

static void open_dir(const char *name) {
    char saved[JT_PATH_MAX + 1];
    int l = 0;
    for (int i = 0; i <= JT_PATH_MAX; i++) saved[i] = cwd[i];
    while (cwd[l]) l++;
    if (l && l < JT_PATH_MAX) cwd[l++] = '/';
    for (const char *s = name; *s && l < JT_PATH_MAX; s++) cwd[l++] = *s;
    cwd[l] = 0;
    if (jt_readdir(cwd, raw, JT_READDIR_MAX) < 0) {
        for (int i = 0; i <= JT_PATH_MAX; i++) cwd[i] = saved[i];
    } else sel = 0;
    reload();
    say_cwd();
}
static void go_up(void) {
    int l = 0;
    while (cwd[l]) l++;
    while (l > 0 && cwd[l - 1] != '/') l--;
    if (l > 0) l--; /* drop the slash too; no slash left means back to the root */
    cwd[l] = 0;
    sel = 0;
    reload();
    say_cwd();
}
static void open_sel(void) {
    if (!count) return;
    if (raw[order[sel]].is_dir) open_dir(raw[order[sel]].name); else show();
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "burrow: no window\n", 18); jt_exit(1); }
    raw = (struct jt_dirent *)(((unsigned)_user_end + 15u) & ~15u); look = (char *)(raw + JT_READDIR_MAX); look[0] = 0;
    cwd[0] = 0;
    view_load();
    reload();
    draw();
    jt_write(1, "burrow: ring-3 window\n", 22);
    jt_write(1, view ? "burrow: view=1\n" : "burrow: view=0\n", 15);
    say_cwd();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { if (pv == PV_PICTURE) show(); draw(); flags = JT_POLL_PRESENT; continue; } /* JT_EV_RESIZE: remapped, repaint at the new size */
        flags = 0;
        if (r == -11) { jt_sched_yield(); continue; }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            int tb = tb_at(ev.a, ev.b), open = pv;
            if (open && ev.b < TOP_H) shut();   /* the bar shuts the open file, then does what it does in a folder; Back only shuts it */
            if (open && (ev.b >= TOP_H || (ev.a >= 20 && ev.a < 80))) {}
            else if (tb >= 0) { set_view(tb); top = 0; }
            else if (ev.b < TOP_H) {
                int part = cwd[0] && ev.a >= 20 && ev.a < 80 ? -2 : crumb(0, ev.a);
                if (part == -2) go_up();
                else if (part >= 0) {   /* a part of the path: up until that one is the folder */
                    int deep = 1; for (int i = 0; cwd[i]; i++) deep += cwd[i] == '/';
                    if (cwd[0]) while (deep-- > part) go_up();
                }
            } else if (ev.a >= (int)win.width - SIDE_W) {}
            else {
                int hit = -1;
                if (view == 1) {
                    int c = cols();
                    int col = (ev.a - 16) / TILE, row = (ev.b - (ICON_TOP - 6)) / TILE + top;
                    if (ev.a >= 16 && ev.b >= ICON_TOP - 6 && col < c) hit = row * c + col;
                } else if (ev.b >= LIST_Y0 - 3) hit = (ev.b - (LIST_Y0 - 3)) / LIST_H + top;
                if (hit >= 0 && hit < count) {
                    if (hit == sel) open_sel(); else sel = hit;
                }
            }
        } else if (ev.kind == JT_EV_KEY) {
            int k = ev.a;
            if (pv) {
                if (k == JT_KEY_ESC || k == 8 || k == JT_KEY_ENTER || k == JT_KEY_LEFT) shut();
                else scroll(k == JT_KEY_DOWN ? 1 : k == JT_KEY_UP ? -1 : k == ' ' ? ((int)win.height - TOP_H - 56) / 18 - 1 : 0);
                draw(); flags = JT_POLL_PRESENT; continue;
            }
            if (k == JT_KEY_ESC) break;
            if (k == '`') { jt_write(1, "burrow: crashing on purpose\n", 28); *(volatile int *)0 = 1; }
            int c = view == 1 ? cols() : 1;
            if (k == '1') { set_view(0); top = 0; }
            else if (k == '2') { set_view(1); top = 0; }
            else if (k == 8) go_up();
            else if (k == JT_KEY_ENTER) open_sel();
            else if (k == JT_KEY_UP) { if (sel - c >= 0) sel -= c; }
            else if (k == JT_KEY_DOWN) { if (sel + c < count) sel += c; }
            else if (k == JT_KEY_LEFT && view == 1) { if (sel > 0) sel--; }
            else if (k == JT_KEY_RIGHT && view == 1) { if (sel < count - 1) sel++; }
        } else if (ev.kind == JT_EV_WHEEL && pv) scroll(ev.a > 0 ? -3 : 3);
        else if (ev.kind == JT_EV_WHEEL) { int c = view == 1 ? cols() : 1; sel += ev.a > 0 ? -c : c; if (sel >= count) sel = count - 1; if (sel < 0) sel = 0; }
        else { flags = JT_POLL_PRESENT; continue; }
        draw();
        flags = JT_POLL_PRESENT;
    }
    jt_write(1, "burrow: closed\n", 15);
    jt_exit(0);
}
