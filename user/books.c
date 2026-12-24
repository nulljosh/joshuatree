/* books: a plain-text reader as a ring-3 program (user/books.c), same skeleton as user/notes.c.

   Library: every .TXT in BOOKS/ (on the card that is JT/BOOKS/). When BOOKS/ is missing the
   library is the Files root instead. Up and down pick a book, Enter opens it, Esc closes the app.

   Reader: one page of word-wrapped text in the body face, at a time. Right or Space goes to the
   next page, Left back one, Esc returns to the library. Every page turn saves the page number to
   BOOKS/<NAME>.POS as one decimal number, and opening the book reads it back. The kernel does not
   send PageUp or PageDown to a ring-3 app yet, so paging is Right, Space and Left.

   Find (30.33.0, issue 1278): F in the reader, some words, Enter. The page with the next place they
   are opens with its line tinted, and Enter again goes on to the one after, round to the start.
   Capitals do not matter, and a line break in the file counts as a space.

   Contents (30.36.0, issue 1278): C in the reader of a book whose verses are numbered 1:1, 1:2, as a
   plain text Bible's are. Up and Down pick a book, Left and Right or a typed number its chapter, and
   Enter opens the page the chapter starts on, its line tinted.

   A book is read whole into the heap with SYS_READFILE (SYS_OPEN stops at 8 KB and SYS_READ moves
   255 bytes a call), on the Pi with SYS_READAT, in pieces. Over MAX_MB it is refused with a message:
   3 MB on the PC, 6 MB on the Pi, which holds the whole King James Bible (4.4 MB as plain text).
   Line breaks become spaces and any byte the body face cannot draw becomes '?'.

   Serial markers: books: books=N, books: open FILE page N, books: page N, books: back,
   books: found page N, books: not found, books: contents N, books: chapter N of TITLE page N,
   books: too big FILE, books: closed. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"
#ifdef __aarch64__
#endif

/* 19.4.0: each colour is a pair, Dark's first, Notes' own pairs; draw() asks the theme (jt_dark, JT_SYS_THEME) and so
   does the idle loop. Light is the old page to the bit. On i386, which has no JT_SYS_THEME, dark is the constant 0 and
   Books stays Light, as Notes does. */
#if defined(__i386__)
#define dark 0
#else
static int dark JT_DATA;
#endif
#define BG    (dark ? 0x001C1C1Eu : 0x00FAF8F6u)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define DIM   (dark ? 0x00AEAEB2u : 0x0075726Eu)
#define FADE  (dark ? 0x009A9A9Fu : 0x00A29A90u)
#define SEL   (dark ? 0x002C2C2Eu : 0x00EDE6DCu)
#define MARK  (dark ? 0x00303032u : 0x00DFE7F2u)   /* 30.33.0: behind the line Find stopped at */

#define MAX_BOOKS 32
#define MAX_PAGES 16384
#ifdef __aarch64__
#define MAX_MB 6
#define TOO_BIG " is over 6 MB, Books cannot open it"
#define READ_STEP (256u << 10)
#else
#define MAX_MB 3
#define TOO_BIG " is over 3 MB, Books cannot open it"
#endif
#define MAX_BYTES ((unsigned)MAX_MB << 20)   /* a bigger book is refused, not truncated */
#define FIND_MAX 40            /* the words Find looks for, with the 0 at the end */
#define MAX_PARTS 100          /* the Bible has 66 books, 80 with the Apocrypha */
#define MAX_CHAPS 1500         /* and 1189 chapters in them */
#define MARGIN 56
#define HEAD_Y 22
#define BODY_Y 60
#define LINE_GAP 6
#define LIST_Y 64
#define ROW_H 26
#define FOOT_H 44
#define WORD_MAX 80            /* one word, at most this many bytes (a longer one is split) */
#define LINE_MAX 200           /* one wrapped line, at most this many bytes */

struct book { char file[13]; char title[40]; unsigned size; };

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static struct jt_dirent ents[JT_READDIR_MAX] JT_DATA;
static struct book bk[MAX_BOOKS] JT_DATA;
static int nbk JT_DATA = 0, sel JT_DATA = 0, top JT_DATA = 0;   /* top: the first row on screen */
static int in_books JT_DATA = 0;     /* 1 when the library is BOOKS/, 0 for the Files root */
static int reading JT_DATA = 0;
static char *text JT_DATA = 0;       /* the open book, whole, on the heap */
static unsigned tlen JT_DATA = 0;
static char cur_file[13] JT_DATA = {0};
static char cur_title[40] JT_DATA = {0};
static unsigned *pages JT_DATA = 0;  /* byte offset where each page starts, on the heap */
static int np JT_DATA = 0;           /* page starts known so far */
static int cur JT_DATA = 0;          /* the page on screen, 0 based */
static int lines_pp JT_DATA = 1, body_w JT_DATA = 120, pitch JT_DATA = 20, space_w JT_DATA = 4;
static char msg[80] JT_DATA = {0};
static int finding JT_DATA = 0;      /* 1 while the words to find are being typed */
static char want_s[FIND_MAX] JT_DATA = {0};
static int want_l JT_DATA = 0;
static unsigned hit JT_DATA = 0, hit_end JT_DATA = 0;   /* the place found, in bytes; hit_end 0 when there is none */
struct part { unsigned at, len; int first, n; };   /* a book of the Bible: its title in text, its first chapter in chaps, how many */
static struct part *parts JT_DATA = 0;   /* both on the heap */
static unsigned *chaps JT_DATA = 0;      /* byte offset where each chapter starts */
static int nparts JT_DATA = 0;           /* 0 when the open book has no numbered verses */
static int listing JT_DATA = 0;          /* 1 while the contents are on screen */
static int psel JT_DATA = 0, ptop JT_DATA = 0, csel JT_DATA = 0, typed JT_DATA = 0;   /* csel: 0 based; typed: the number so far */

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void scopy(char *d, const char *s, int max) {
    int i = 0;
    while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

/* Decimal digits of v into b (no terminator); returns how many. */
static int udec(unsigned v, char *b) {
    char d[12]; int nd = 0;
    if (!v) d[nd++] = '0';
    while (v) { d[nd++] = (char)('0' + v % 10); v /= 10; }
    int n = nd;
    while (nd) *b++ = d[--nd];
    return n;
}

/* A serial line built in one write, so the kernel's log keeps it on one line. */
struct sb { char b[120]; int l; };
static void sb_s(struct sb *o, const char *s) { while (*s && o->l < 110) o->b[o->l++] = *s++; }
static void sb_n(struct sb *o, unsigned v) { o->l += udec(v, o->b + o->l); }
static void sb_out(struct sb *o) { o->b[o->l++] = '\n'; jt_write(1, o->b, (unsigned)o->l); }

/* Paths. A book is BOOKS/NAME.TXT (or NAME.TXT in the root); its place is BOOKS/NAME.POS. */
static void book_path(char *out, const char *file) {
    int l = 0;
    if (in_books) { const char *d = "BOOKS/"; while (*d) out[l++] = *d++; }
    for (int i = 0; file[i] && l < 36; i++) out[l++] = file[i];
    out[l] = 0;
}
static void pos_path(char *out, const char *file) {
    int l = 0;
    if (in_books) { const char *d = "BOOKS/"; while (*d) out[l++] = *d++; }
    for (int i = 0; file[i] && file[i] != '.' && l < 36; i++) out[l++] = file[i];
    const char *x = ".POS";
    while (*x) out[l++] = *x++;
    out[l] = 0;
}

static int is_txt(const char *n) {
    int l = slen(n);
    if (l < 5) return 0;
    return n[l - 4] == '.' && (n[l - 3] | 32) == 't' && (n[l - 2] | 32) == 'x' && (n[l - 1] | 32) == 't';
}

/* The library: BOOKS/ when it exists (even empty), else the Files root. */
static void scan(void) {
    int n = jt_readdir("BOOKS", ents, JT_READDIR_MAX);
    in_books = n >= 0;
    if (n < 0) n = jt_readdir(".", ents, JT_READDIR_MAX);
    if (n < 0) n = 0;
    if (n > JT_READDIR_MAX) n = JT_READDIR_MAX;
    nbk = 0;
    for (int i = 0; i < n && nbk < MAX_BOOKS; i++) {
        if (ents[i].is_dir || !is_txt(ents[i].name)) continue;
        struct book *b = &bk[nbk++];
        scopy(b->file, ents[i].name, sizeof b->file);
        int k = 0;
        while (b->file[k] && b->file[k] != '.' && k < 39) { b->title[k] = b->file[k]; k++; }
        b->title[k] = 0;
        b->size = ents[i].size;
    }
    sel = 0; top = 0;
}

/* The page metrics for the window as it is now. */
static void layout(void) {
    pitch = jt_text_height(JT_FACE_BODY) + LINE_GAP;
    space_w = jt_text_width(JT_FACE_BODY, " ");
    body_w = (int)win.width - 2 * MARGIN;
    if (body_w < 120) body_w = 120;
    lines_pp = ((int)win.height - BODY_Y - FOOT_H) / pitch;
    if (lines_pp < 1) lines_pp = 1;
}

/* One wrapped line from s (left bytes of text). Breaks at spaces, like jt_wrap, never wider
   than body_w. Copies the line into out (single spaces between words) and returns how many
   bytes of s it used, spaces included, so the next line starts there. */
static unsigned line_at(const char *s, unsigned left, char *out, unsigned *n) {
    unsigned p = 0, ol = 0;
    int width = 0;
    while (p < left && s[p] == ' ') p++;
    while (p < left) {
        unsigned w = p;
        while (w < left && s[w] != ' ' && w - p < WORD_MAX) w++;
        char word[WORD_MAX + 1];
        unsigned wl = w - p;
        for (unsigned k = 0; k < wl; k++) word[k] = s[p + k];
        word[wl] = 0;
        int ww = jt_text_width(JT_FACE_BODY, word);
        int add = ol ? space_w + ww : ww;
        if (ol && (width + add > body_w || ol + 1 + wl > LINE_MAX)) break;
        if (ol) out[ol++] = ' ';
        for (unsigned k = 0; k < wl; k++) out[ol++] = word[k];
        width += add;
        p = w;
        while (p < left && s[p] == ' ') p++;
    }
    out[ol] = 0;
    *n = ol;
    return p;
}

/* Lays one page from byte off. Draws it when draw is set. Returns where the next page starts. */
static unsigned page_from(unsigned off, int draw) {
    char line[LINE_MAX + 1];
    int y = BODY_Y;
    for (int k = 0; k < lines_pp && off < tlen; k++) {
        unsigned n = 0, was = off;
        off += line_at(text + off, tlen - off, line, &n);
        if (draw && hit < off && hit_end > was) rect(MARGIN - 8, y - LINE_GAP / 2, body_w + 16, pitch, MARK);
        if (draw && n) jt_text_draw(&win, JT_FACE_BODY, MARGIN, y, INK, line);
        y += pitch;
    }
    return off;
}

/* Is there a page after cur? The start of the next page is worked out the first time it is asked. */
static int have_next(void) {
    if (cur + 1 < np) return 1;
    if (np >= MAX_PAGES) return 0;
    unsigned nx = page_from(pages[np - 1], 0);
    while (nx < tlen && text[nx] == ' ') nx++;
    if (nx >= tlen) return 0;
    pages[np++] = nx;
    if (np % 64 == 0) jt_sched_yield();   /* thousands of pages in one go: the Pi stops an app that makes no call for 3 s */
    return 1;
}

/* Walks from page 0 to target, or to the last page when the book is shorter. */
static void go_to(int target) {
    np = 1; pages[0] = 0; cur = 0;
    while (cur < target && have_next()) cur++;
}

static void save_pos(void) {
    char p[40], b[12];
    pos_path(p, cur_file);
    int l = udec((unsigned)cur + 1, b);
    int fd = jt_open(p, JT_O_WRONLY | JT_O_CREAT | JT_O_TRUNC);
    if (fd < 0) return;
    jt_write(fd, b, (unsigned)l);
    jt_close(fd);
}

/* The page number saved for file, 1 based; 0 when there is none. */
static int read_pos(const char *file) {
    char p[40], b[16];
    pos_path(p, file);
    int n = jt_readfile(p, b, sizeof b - 1);
    if (n <= 0) return 0;
    int v = 0;
    for (int i = 0; i < n && b[i] >= '0' && b[i] <= '9' && v < 100000; i++) v = v * 10 + (b[i] - '0');
    return v;
}

/* Every byte the body face cannot draw is made plain: breaks and tabs become spaces, the rest
   of the non-ASCII bytes become '?'. */
static void clean(void) {
    for (unsigned i = 0; i < tlen; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20) text[i] = ' ';
        else if (c >= 0x7F) text[i] = '?';
    }
}

/* The title of the part that starts at byte j: the last line above it with words on it. Four books of the Bible have two
   titles with "Otherwise Called:" or "Commonly Called:" between them, and the first is the one people know. */
static void part_title(struct part *t, unsigned j) {
    unsigned s, e = j;
    for (;;) {
        while (e && (unsigned char)text[e - 1] <= ' ') e--;
        s = e;
        while (s && text[s - 1] != '\n') s--;
        unsigned p = s;
        while (p && (unsigned char)text[p - 1] <= ' ') p--;
        if (p < 7 || text[p - 1] != ':' || text[p - 2] != 'd' || text[p - 7] != 'C') break;   /* "Called:" */
        while (p && text[p - 1] != '\n') p--;
        e = p;
    }
    t->at = s; t->len = e - s;
}

/* Finds the chapters, before clean() takes the line breaks. One starts at its first verse, N:1; a 1:1 at the start of a
   line starts a new part, and any other N:1 counts only when it follows the chapter before. */
static void find_chapters(void) {
    int nchaps = 0;
    nparts = 0;
    if (!parts) parts = (struct part *)malloc(MAX_PARTS * sizeof(struct part));
    if (!chaps) chaps = (unsigned *)malloc(MAX_CHAPS * sizeof(unsigned));
    if (!parts || !chaps) return;
    for (unsigned i = 0; i + 2 < tlen && nchaps < MAX_CHAPS; i++) {
        if (i % (256u << 10) == 0) jt_sched_yield();   /* as in have_next */
        if (text[i] != ':' || text[i + 1] != '1' || (unsigned char)text[i + 2] > ' ') continue;
        unsigned j = i;
        while (j && i - j < 3 && text[j - 1] >= '0' && text[j - 1] <= '9') j--;
        if (j == i || (j && (unsigned char)text[j - 1] > ' ')) continue;
        int v = 0;
        for (unsigned k = j; k < i; k++) v = v * 10 + (text[k] - '0');
        if (v == 1 && (!j || text[j - 1] == '\n')) {
            if (nparts == MAX_PARTS) return;
            struct part *t = &parts[nparts++];
            part_title(t, j);
            t->first = nchaps; t->n = 0;
        } else if (!nparts || v != parts[nparts - 1].n + 1) continue;
        parts[nparts - 1].n++;
        chaps[nchaps++] = j;
    }
}

static void turn(int d) {
    if (d > 0) { if (!have_next()) return; cur++; }
    else { if (cur == 0) return; cur--; }
    save_pos();
    struct sb o; o.l = 0;
    sb_s(&o, "books: page "); sb_n(&o, (unsigned)cur + 1); sb_out(&o);
}

static char fold(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

/* Where the wanted words end when they start at byte i, else 0. One space matches a run of them (clean() leaves two for a CR LF). */
static unsigned match_at(unsigned i) {
    for (int k = 0; k < want_l; k++) {
        if (i >= tlen || fold(text[i]) != fold(want_s[k])) return 0;
        i++;
        if (want_s[k] == ' ') while (i < tlen && text[i] == ' ') i++;
    }
    return i;
}

/* Opens the page that holds bytes i to e, tints that place and keeps it. */
static void go_place(unsigned i, unsigned e) {
    hit = i; hit_end = e;
    if (pages[cur] > i) cur = 0;
    while (have_next() && pages[cur + 1] <= i) cur++;
    save_pos();
}

/* The next place after the one on this page, or from the top of the page; past the end it goes on from the start. */
static void find_next(void) {
    struct sb o; o.l = 0;
    int here = hit_end && hit >= pages[cur] && (!have_next() || hit < pages[cur + 1]);
    unsigned from = here ? hit + 1 : pages[cur];
    for (unsigned n = 0; n < tlen; n++) {
        unsigned i = from + n;
        if (i >= tlen) i -= tlen;
        if (n % (256u << 10) == 0) jt_sched_yield();   /* as in have_next */
        unsigned e = match_at(i);
        if (!e) continue;
        go_place(i, e);
        sb_s(&o, "books: found page "); sb_n(&o, (unsigned)cur + 1); sb_out(&o);
        return;
    }
    hit_end = 0;
    scopy(msg, "Those words are not in this book.", sizeof msg);
    sb_s(&o, "books: not found"); sb_out(&o);
}

/* A key while the words are being typed. */
static void find_key(int k) {
    if (k == JT_KEY_ESC) finding = 0;
    else if (k == JT_KEY_ENTER) { finding = 0; if (want_l) find_next(); }
    else if (k == 8 || k == 127) { if (want_l) want_s[--want_l] = 0; }
    else if (k >= ' ' && k < 127 && want_l < FIND_MAX - 1) { want_s[want_l++] = (char)k; want_s[want_l] = 0; }
}

/* A part's title out of the text, cut to fit max bytes. */
static void title_of(const struct part *t, char *out, unsigned max) {
    unsigned l = 0;
    while (l < t->len && l < max - 1) { out[l] = text[t->at + l]; l++; }
    out[l] = 0;
}

/* C: the contents, on the chapter being read. */
static void open_contents(void) {
    if (!nparts) { scopy(msg, "This book has no chapters to list.", sizeof msg); return; }
    unsigned at = pages[cur];
    if (hit_end && hit > at && (!have_next() || hit < pages[cur + 1])) at = hit;   /* the tinted line, when it is on this page */
    psel = csel = typed = 0;
    while (psel + 1 < nparts && chaps[parts[psel + 1].first] <= at) psel++;
    while (csel + 1 < parts[psel].n && chaps[parts[psel].first + csel + 1] <= at) csel++;
    listing = 1;
    struct sb o; o.l = 0;
    sb_s(&o, "books: contents "); sb_n(&o, (unsigned)nparts); sb_out(&o);
}

/* A key while the contents are on screen. */
static void contents_key(int k) {
    const struct part *t = &parts[psel];
    if (k >= '0' && k <= '9') {
        typed = typed * 10 + (k - '0');
        if (typed > t->n) typed = k - '0';
        if (typed >= 1 && typed <= t->n) csel = typed - 1;
        return;
    }
    typed = 0;
    if (k == JT_KEY_ESC) listing = 0;
    else if (k == JT_KEY_UP && psel > 0) { psel--; csel = 0; }
    else if (k == JT_KEY_DOWN && psel < nparts - 1) { psel++; csel = 0; }
    else if (k == JT_KEY_LEFT) csel = csel ? csel - 1 : t->n - 1;
    else if (k == JT_KEY_RIGHT) csel = csel + 1 < t->n ? csel + 1 : 0;
    else if (k == JT_KEY_ENTER) {
        char name[64];
        unsigned at = chaps[t->first + csel];
        listing = 0;
        go_place(at, at + 1);
        title_of(t, name, sizeof name);
        struct sb o; o.l = 0;
        sb_s(&o, "books: chapter "); sb_n(&o, (unsigned)csel + 1); sb_s(&o, " of "); sb_s(&o, name);
        sb_s(&o, " page "); sb_n(&o, (unsigned)cur + 1); sb_out(&o);
    }
}

/* The whole file into buf. On the Pi in pieces, as Music does, so the desktop moves on between them. */
static int load(const char *p, char *buf, unsigned size) {
#ifdef __aarch64__
    unsigned at = 0;
    while (at < size) {
        int n = jt_readat(p, at, buf + at, size - at < READ_STEP ? size - at : READ_STEP);
        if (n <= 0) break;
        at += (unsigned)n;
        jt_sched_yield();
    }
    return (int)at;
#else
    return jt_readfile(p, buf, size);
#endif
}

static void open_book(int i) {
    struct book *b = &bk[i];
    struct sb o; o.l = 0;
    if (b->size > MAX_BYTES) {
        scopy(msg, b->file, 40);
        int l = slen(msg);
        const char *m = TOO_BIG;
        for (int k = 0; m[k] && l < 79; k++) msg[l++] = m[k];
        msg[l] = 0;
        sb_s(&o, "books: too big "); sb_s(&o, b->file); sb_out(&o);
        return;
    }
    if (b->size == 0) { scopy(msg, "That book is empty.", sizeof msg); return; }
    if (!pages) pages = (unsigned *)malloc(MAX_PAGES * sizeof(unsigned));
    if (text) { free(text); text = 0; }
    char *buf = pages ? (char *)malloc(b->size + 1) : 0;
    if (!buf) { scopy(msg, "Books ran out of memory.", sizeof msg); return; }
    char p[40];
    book_path(p, b->file);
    int n = load(p, buf, b->size);
    if (n <= 0) { free(buf); scopy(msg, "Books could not read that file.", sizeof msg); return; }
    text = buf;
    tlen = (unsigned)n;
    find_chapters();
    clean();
    scopy(cur_file, b->file, sizeof cur_file);
    scopy(cur_title, b->title, sizeof cur_title);
    layout();
    int want = read_pos(b->file);
    if (want < 1) want = 1;
    msg[0] = 0;
    finding = listing = 0; want_l = 0; want_s[0] = 0; hit = hit_end = 0;
    reading = 1;
    go_to(want - 1);
    sb_s(&o, "books: open "); sb_s(&o, b->file); sb_s(&o, " page "); sb_n(&o, (unsigned)cur + 1); sb_out(&o);
}

static int rows_visible(void) {
    int v = ((int)win.height - LIST_Y - FOOT_H) / ROW_H;
    return v < 1 ? 1 : v;
}
static void keep_sel_visible(void) {
    int v = rows_visible();
    if (sel < top) top = sel;
    if (sel >= top + v) top = sel - v + 1;
    if (top < 0) top = 0;
}

static void draw_library(void) {
    int W = (int)win.width, H = (int)win.height;
    rect(0, 0, W, H, BG);
    jt_text_draw(&win, JT_FACE_BOLD, MARGIN, HEAD_Y, INK, "Books");
    if (nbk == 0) {
#ifdef __aarch64__
        const char *cap = "No books yet", *hint = "Put a .TXT file in JT/BOOKS.";
        int cy = H / 2 - 24;   /* 30.0.2: the words alone, in the middle: no tree inside the apps */
        jt_text_draw(&win, JT_FACE_BODY, (W - jt_text_width(JT_FACE_BODY, cap)) / 2, cy, INK, cap);
        jt_text_draw(&win, JT_FACE_BODY, (W - jt_text_width(JT_FACE_BODY, hint)) / 2, cy + 26, DIM, hint);
#else
        jt_text_draw(&win, JT_FACE_BODY, MARGIN, LIST_Y, DIM, "No books yet. Put a .TXT file in JT/BOOKS.");
#endif
    }
    int v = rows_visible();
    for (int i = top; i < nbk && i < top + v; i++) {
        int y = LIST_Y + (i - top) * ROW_H;
        if (i == sel) rect(MARGIN - 12, y - 4, W - 2 * (MARGIN - 12), ROW_H, SEL);
        jt_text_draw(&win, JT_FACE_BODY, MARGIN, y, INK, bk[i].title);
        char sz[16];
        int l = udec((bk[i].size + 1023) / 1024, sz);
        const char *k = " KB";
        while (*k) sz[l++] = *k++;
        sz[l] = 0;
        jt_text_draw(&win, JT_FACE_BODY, W - MARGIN - 90, y, DIM, sz);
    }
    jt_text_draw(&win, JT_FACE_BODY, MARGIN, H - 30, msg[0] ? INK : DIM,
                 msg[0] ? msg : "Enter opens   Esc closes");
}

static void draw_reader(void) {
    int W = (int)win.width, H = (int)win.height;
    rect(0, 0, W, H, BG);
    jt_text_draw(&win, JT_FACE_BOLD, MARGIN, HEAD_Y, INK, cur_title);
    char pg[24];
    const char *pre = "page ";
    int l = 0;
    while (*pre) pg[l++] = *pre++;
    l += udec((unsigned)cur + 1, pg + l);
    pg[l] = 0;
    jt_text_draw(&win, JT_FACE_BODY, W - MARGIN - 120, HEAD_Y + 4, DIM, pg);
    page_from(pages[cur], 1);
    if (finding) {
        int x = jt_text_draw(&win, JT_FACE_BODY, MARGIN, H - 30, DIM, "Find: ");
        x = jt_text_draw(&win, JT_FACE_BODY, x, H - 30, INK, want_s);
        jt_text_draw(&win, JT_FACE_BODY, x, H - 30, DIM, "_");
    } else if (msg[0]) jt_text_draw(&win, JT_FACE_BODY, MARGIN, H - 30, INK, msg);
    else jt_text_draw(&win, JT_FACE_BODY, MARGIN, H - 30, FADE,
                      hit_end && want_l ? "Enter: next place    F: find    Esc: library" :
                      nparts ? "Right: next    Left: back    C: chapters    F: find    Esc: library" :
                      "Right: next    Left: back    F: find    Esc: library");
}

static void draw_contents(void) {
    int W = (int)win.width, H = (int)win.height, v = rows_visible();
    if (psel < ptop) ptop = psel;
    if (psel >= ptop + v) ptop = psel - v + 1;
    rect(0, 0, W, H, BG);
    jt_text_draw(&win, JT_FACE_BOLD, MARGIN, HEAD_Y, INK, cur_title);
    for (int i = ptop; i < nparts && i < ptop + v; i++) {
        int y = LIST_Y + (i - ptop) * ROW_H, l = 0;
        char num[40], name[64];
        if (i == psel) {
            rect(MARGIN - 12, y - 4, W - 2 * (MARGIN - 12), ROW_H, SEL);
            for (const char *s = "chapter "; *s; s++) num[l++] = *s;
            l += udec((unsigned)csel + 1, num + l);
            for (const char *s = " of "; *s; s++) num[l++] = *s;
        }
        l += udec((unsigned)parts[i].n, num + l);
        num[l] = 0;
        int nx = W - MARGIN - jt_text_width(JT_FACE_BODY, num);
        title_of(&parts[i], name, sizeof name);
        for (int n = slen(name); n && MARGIN + jt_text_width(JT_FACE_BODY, name) > nx - 12; ) name[--n] = 0;   /* a narrow window */
        jt_text_draw(&win, JT_FACE_BODY, MARGIN, y, INK, name);
        jt_text_draw(&win, JT_FACE_BODY, nx, y, DIM, num);
    }
    jt_text_draw(&win, JT_FACE_BODY, MARGIN, H - 30, DIM, "Up, Down: book    Left, Right: chapter    Enter: open");
}

static void draw(void) {
#if !defined(__i386__)
    dark = jt_dark();
#endif
    if (reading && listing) draw_contents(); else if (reading) draw_reader(); else draw_library();
}

static void say_fail(const char *s) { struct sb o; o.l = 0; sb_s(&o, s); sb_out(&o); }

/* Returns 1 when the key closes the app. */
static int handle_key(int k) {
    msg[0] = 0;
    if (reading && finding) { find_key(k); return 0; }
    if (k == '`') { say_fail("books: crashing on purpose"); *(volatile unsigned *)0 = 1; }
    if (reading && listing) { contents_key(k); return 0; }
    if (reading) {
        if (k == JT_KEY_ESC) { reading = 0; say_fail("books: back"); }
        else if (k == JT_KEY_RIGHT || k == ' ') turn(1);
        else if (k == JT_KEY_LEFT) turn(-1);
        else if (k == 'f' || k == 'F') { finding = 1; want_l = 0; want_s[0] = 0; }
        else if (k == 'c' || k == 'C') open_contents();
        else if (k == JT_KEY_ENTER && want_l) find_next();
        return 0;
    }
    if (k == JT_KEY_ESC) return 1;
    if (nbk == 0) return 0;
    if (k == JT_KEY_UP && sel > 0) sel--;
    else if (k == JT_KEY_DOWN && sel < nbk - 1) sel++;
    else if (k == JT_KEY_ENTER) open_book(sel);
    keep_sel_visible();
    return 0;
}

void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { say_fail("books: no window"); jt_exit(1); }
    layout();
    scan();
    struct sb o; o.l = 0;
    sb_s(&o, "books: books="); sb_n(&o, (unsigned)nbk); sb_out(&o);
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) {
            int keep = cur;
            layout();
            if (reading) go_to(keep);
            draw(); flags = JT_POLL_PRESENT; continue;
        }
        flags = 0;
        if (r == 1) {
            if (ev.kind == JT_EV_BACK && reading) handle_key(JT_KEY_ESC);   /* "go back": the shelf */
            if (ev.kind == JT_EV_KEY && handle_key(ev.a)) break;
            draw(); flags = JT_POLL_PRESENT;
            continue;
        }
        if (r != -11 /* -EAGAIN */) break;
#if !defined(__i386__)
        if (jt_dark() != dark) { draw(); say_fail(dark ? "books: theme dark" : "books: theme light"); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
#endif
        jt_sched_yield();
    }
    say_fail("books: closed");
    jt_exit(0);
}
