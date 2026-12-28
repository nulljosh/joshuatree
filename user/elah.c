/* elah: the Bible as a ring-3 program (30.45.0, the Pi).
 *
 * Joshua's Elah (elah.jaybulb.com): one box, type a passage and read it, or type words and find them. The real app's nine
 * public domain Bibles. Each is fetched once, when it is asked for, through JT_SYS_HTTP_GET from /api/elah (worker.js), which
 * hands out the real app's own file in pieces, and kept as JT/ELAH/<NAME>.TXT: after that it needs no network.
 * The file is untrusted, off the network and off the card alike: load() takes it only when it holds 66 books and 1189 chapters,
 * every count is capped, and one that does not is deleted and offered again.
 * tools/checks/arm64-elah-check.py fetches one, reads, finds, goes offline, and feeds it bad files. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"

int jpeg_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);
#include "elah_plates.h"   /* Dore's engravings: tools/gen/gen_elah_plates.py */

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x006CB0FFu : 0x000058B8u)
#define PICK  (dark ? 0x00263B57u : 0x00DCE9FBu)

#define BOOKS 66
#define CHAPS 1189
#define STEP 60000            /* what one piece carries, worker.js's ELAH_STEP */
#define MAXB (5u << 20)       /* the biggest of the nine is 4.3 MB */
#define VERS 9
#define HITS 200
#define LINES 1600            /* Psalm 119 in the narrowest window is about 900 */
#define TYPED 48
#define PAD 20
#define TOP 52
#define LINE 21
#define GUT 34                /* the verse numbers' column */

static const char *const code[VERS] = {"kjv", "bsb", "asv", "nheb", "ylt", "darby", "webster", "bbe", "geneva"};
static const char *const file[VERS] = {"ELAH/KJV.TXT", "ELAH/BSB.TXT", "ELAH/ASV.TXT", "ELAH/NHEB.TXT", "ELAH/YLT.TXT", "ELAH/DARBY.TXT", "ELAH/WEBSTER.TXT", "ELAH/BBE.TXT", "ELAH/GENEVA.TXT"};
static const char *const full[VERS] = {"King James Version", "Berean Standard Bible", "American Standard Version", "New Heart English Bible", "Young's Literal Translation", "Darby Bible", "Webster Bible", "Bible in Basic English", "Geneva Bible (1599)"};

struct line { const char *s; short n, verse, first; };   /* n bytes of a verse; first: its number goes beside it */
struct hit { short chap, verse; };
static struct jt_window_info win JT_DATA;
static char *buf JT_DATA;                    /* the open Bible: its verses, each ending in a 0 */
static char piece[STEP + 64] JT_DATA;
static const char *bname[BOOKS] JT_DATA;
static short bfirst[BOOKS + 1] JT_DATA;      /* a book's first chapter, counted through the whole Bible */
static unsigned cat[CHAPS] JT_DATA;          /* where a chapter's first verse is in buf */
static short cn[CHAPS] JT_DATA;
static struct line ln[LINES] JT_DATA;
static struct hit hit[HITS] JT_DATA;
static int ver JT_DATA = -1, chap JT_DATA = 252, from JT_DATA, to JT_DATA;      /* 1 Samuel 17, the valley of Elah; from..to: verses asked for */
static int nl JT_DATA, top JT_DATA, laid JT_DATA = -1, laidw JT_DATA, nh JT_DATA, found JT_DATA, sel JT_DATA;
static int want JT_DATA = -1, size JT_DATA, at JT_DATA, tries JT_DATA;          /* the Bible on its way */
static enum { READ, FIND, SHELF } view JT_DATA = SHELF;
static char typed[TYPED + 1] JT_DATA;
static int tlen JT_DATA, adv[128] JT_DATA;
static const char *note JT_DATA;
static unsigned char have[VERS] JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[96]; int n = put(l, 0, a); if (v < 0) { l[n++] = '-'; v = -v; } n = num(l, n, v); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    jt_text_draw(&win, face, x, y, c, t);
}
static int book_of(int c) { int b = 0; while (b < BOOKS - 1 && bfirst[b + 1] <= c) b++; return b; }
static const char *verse_at(int c, int v) { const char *s = buf + cat[c]; while (v-- > 0) { while (*s) s++; s++; } return s; }

/* The real app's file, [{"name":"Genesis","chapters":[["verse",...],...]},...], packed over itself into verses that end in a 0
   (never longer than it was). A letter the face has no picture of becomes its nearest, or goes. 1: a whole Bible. */
static int load(int n) {
    int depth = 0, nb = 0, nc = 0, key = 0, q = 0;   /* key: 1 after "name", 2 after "chapters" */
    for (int p = 0; p < n; ) {
        unsigned char c = (unsigned char)buf[p++];
        if (c == '[') { if (++depth == 3) { if (nc == CHAPS || !nb) return 0; cat[nc] = (unsigned)q; cn[nc++] = 0; } }
        else if (c == ']') depth--;
        else if (c == '"') {
            int s = q, shut = 0;
            while (p < n) {
                c = (unsigned char)buf[p++];
                if (c == '"') { shut = 1; break; }
                const char *r = 0; unsigned u = 0;
                if (c == '\\' && p < n) {
                    c = (unsigned char)buf[p++];
                    if (c == 'u') { for (int i = 0; i < 4 && p < n; i++) { int h = low(buf[p++]); u = u * 16 + (unsigned)(h <= '9' ? h - '0' : h - 'a' + 10); } }
                    else { buf[q++] = c == '"' || c == '\\' || c == '/' ? (char)c : ' '; continue; }
                } else if (c < 0x80) { buf[q++] = c < 32 || c == 127 ? ' ' : (char)c; continue; }
                else { u = c >= 0xF0 ? c & 7 : c >= 0xE0 ? c & 15 : c & 31; while (p < n && ((unsigned char)buf[p] & 0xC0) == 0x80) u = u << 6 | ((unsigned char)buf[p++] & 0x3F); }
                if (u >= 32 && u < 127) { buf[q++] = (char)u; continue; }
                r = u == 0x2018 || u == 0x2019 ? "'" : u == 0x201C || u == 0x201D ? "\"" : u == 0x2013 ? "-" : u == 0x2014 ? "--" : u == 0x2026 ? "..." : u == 0xC6 ? "Ae" : u == 0xE6 ? "ae"
                  : u == 0xEF ? "i" : u == 0xFC ? "u" : u == 0xA0 ? " " : "";
                while (*r) buf[q++] = *r++;
            }
            if (!shut) return 0;
            if (depth == 1 && p < n && buf[p] == ':') { key = q - s == 4 ? 1 : 2; q = s; continue; }
            buf[q++] = 0;
            if (depth == 1 && key == 1) { if (nb == BOOKS || q - s < 2 || q - s > 40) return 0; bname[nb] = buf + s; bfirst[nb++] = (short)nc; key = 0; }
            else if (depth == 3) { if (++cn[nc - 1] > 200) return 0; }
            else return 0;
        }
        if (depth < 0 || depth > 3) return 0;
    }
    bfirst[BOOKS] = CHAPS;
    if (depth || nb != BOOKS || nc != CHAPS) return 0;
    for (int b = 0; b < BOOKS; b++) if (bfirst[b + 1] <= bfirst[b]) return 0;
    for (int i = 0; i < CHAPS; i++) if (!cn[i]) return 0;
    return 1;
}
static void keep(void) {   /* where he is, for next time */
    char t[40]; int n = put(t, 0, code[ver]); t[n++] = ' '; n = num(t, n, chap); t[n++] = '\n';
    jt_writefile("ELAH/PLACE.TXT", t, (unsigned)n);
}
static void go(int c, int a, int b) {
    chap = c < 0 ? 0 : c >= CHAPS ? CHAPS - 1 : c; from = a; to = b; laid = -1; top = 0; view = READ; note = 0; keep();
    char l[80]; int k = book_of(chap), n = put(l, 0, "elah: at "); n = put(l, n, bname[k]); l[n++] = ' '; n = num(l, n, chap - bfirst[k] + 1);
    if (a) { l[n++] = ':'; n = num(l, n, a); if (b > a) { l[n++] = '-'; n = num(l, n, b); } }
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
/* A Bible off the card; 0 when it is not there or not whole. */
static int open_bible(int v) {
    int n = jt_readfile(file[v], buf, MAXB);
    if (n <= 0) return 0;
    ver = -1; laid = -1; nh = 0;   /* buf is not the old one any more, whatever comes of this */
    if (n >= (int)MAXB || !load(n)) { jt_unlink(file[v]); have[v] = 0; say("elah: not whole ", n); return 0; }
    ver = v; have[v] = 1; say("elah: open ", v); go(chap, from, to);
    return 1;
}
static void stop(const char *why) { want = -1; view = SHELF; note = why; jt_write(1, "elah: stopped\n", 14); }
static void ask(int v) { if (have[v] && open_bible(v)) return; want = v; size = at = tries = 0; ver = -1; view = SHELF; note = 0; }
static void fetch(void) {   /* one piece of the Bible on its way */
    char p[48]; int n = put(p, 0, "/api/elah?v="); n = put(p, n, code[want]); n = put(p, n, "&o="); num(p, n, at);
    int r = jt_http_get(p, piece, sizeof piece), k = 5, s = 0;
    if (r == -19) { stop("No network. A Bible is fetched once, then kept on the card."); return; }
    if (r > 6 && piece[0] == 's' && piece[4] == ' ') { while (k < r && k < 13 && piece[k] >= '0' && piece[k] <= '9') s = s * 10 + piece[k++] - '0'; if (k >= r || piece[k++] != '\n') s = 0; }
    int left = s - at < STEP ? s - at : STEP;
    if (s < 1000 || s >= (int)MAXB || (size && s != size) || r - k != left) {   /* cut short, or not ours */
        say("elah: piece failed ", r);
        if (++tries == 3) stop("It did not come through. Press Enter to try again.");
        return;
    }
    size = s; tries = 0;
    for (int i = 0; i < left; i++) buf[at + i] = piece[k + i];
    at += left;
    if (at < size) return;
    int v = want; want = -1;
    jt_mkdir("ELAH");
    int w = jt_writefile(file[v], buf, (unsigned)size); say("elah: kept ", w);
    if (w < 0) {   /* no card, or a full one: read it from memory this time */
        if (load(size)) { ver = v; go(chap, from, to); note = "Not saved: no card, or no room on it."; } else stop("What came was not a whole Bible.");
    } else if (!open_bible(v)) stop("What came was not a whole Bible.");
}

/* "john 3:16-18", "ps 23", "1 sam 17": a book by the start of its name, then numbers. 1 when it is one and we went there. */
static int passage(void) {
    int i = 0, v[3] = {0, 0, 0}, k = 0;
    if (tlen > 1 && typed[0] >= '1' && typed[0] <= '3') i = 1;
    while (i < tlen && !(typed[i] >= '0' && typed[i] <= '9')) i++;
    int e = i, letters = 0;
    for (int j = 0; j < e; j++) if (low(typed[j]) >= 'a' && low(typed[j]) <= 'z') letters++;
    if (letters < 2) return 0;
    while (i < tlen && k < 3) {
        if (typed[i] < '0' || typed[i] > '9') return 0;
        while (i < tlen && typed[i] >= '0' && typed[i] <= '9') { if (v[k] < 1000) v[k] = v[k] * 10 + typed[i] - '0'; i++; }
        k++;
        if (i < tlen) { while (i < tlen && typed[i] == ' ') i++; if (i < tlen && typed[i] == (k == 1 ? ':' : '-')) i++; else if (i < tlen) return 0; while (i < tlen && typed[i] == ' ') i++; }
    }
    if (i < tlen) return 0;
    for (int b = 0; b < BOOKS; b++) {
        const char *s = bname[b]; int j = 0;
        for (;;) {
            while (j < e && typed[j] == ' ') j++;
            while (*s == ' ') s++;
            if (j >= e || low(typed[j]) != low(*s)) break;
            j++; s++;
        }
        if (j < e) continue;
        int nc = bfirst[b + 1] - bfirst[b], c = v[0] ? v[0] : 1;
        if (nc == 1 && v[0] && k == 1) { v[1] = v[0]; c = 1; }   /* Jude 5 is a verse */
        if (c > nc) { note = "That book has no such chapter."; return 1; }
        c += bfirst[b] - 1;
        if (v[1] > cn[c]) { note = "That chapter has no such verse."; return 1; }
        go(c, v[1], v[2] > v[1] ? (v[2] > cn[c] ? cn[c] : v[2]) : v[1]);
        return 1;
    }
    return 0;
}
static void find(void) {
    found = nh = sel = top = 0;
    const char *s = buf;
    for (int c = 0; c < CHAPS; c++) {
        s = buf + cat[c];
        for (int v = 0; v < cn[c]; v++) {
            int got = 0;
            for (; *s; s++) if (!got && low(*s) == typed[0]) { int j = 1; while (j < tlen && low(s[j]) == typed[j]) j++; got = j == tlen; }
            s++;
            if (got) { if (nh < HITS) { hit[nh].chap = (short)c; hit[nh++].verse = (short)(v + 1); } found++; }
        }
    }
    view = FIND; note = 0; say("elah: found ", found);
}

static int rows(void) { return ((int)win.height - TOP - 40) / LINE; }
static void lay(void) {   /* the chapter in lines, once a chapter and a width */
    int W = (int)win.width, room = W - 2 * PAD - GUT - 8;
    if (laid == chap && laidw == W) return;
    if (!adv['a']) for (int c = 32; c < 127; c++) { char t[21]; for (int i = 0; i < 20; i++) t[i] = (char)c; t[20] = 0; adv[c] = jt_text_width(JT_FACE_BODY, t); }   /* in twentieths */
    const char *s = verse_at(chap, 0); nl = 0;
    for (int v = 1; v <= cn[chap]; v++) {
        int first = 1;
        while (*s && nl < LINES) {
            int n = 0, w = 0, cut = 0;
            while (s[n] && (w += adv[s[n] & 127]) <= room * 20) { n++; if (s[n] == ' ' || !s[n]) cut = n; }
            if (!s[n]) cut = n;
            if (!cut) cut = n ? n : 1;
            ln[nl].s = s; ln[nl].n = (short)cut; ln[nl].verse = (short)v; ln[nl++].first = (short)first; first = 0;
            s += cut; while (*s == ' ') s++;
        }
        while (*s) s++;
        s++;
    }
    if (laid != chap && from) { while (top < nl && ln[top].verse < from) top++; if (top) top--; }   /* a line of what comes before */
    laid = chap; laidw = W;
}
static void tail(int n, int *t) { int m = n - rows(); if (*t > m) *t = m; if (*t < 0) *t = 0; }

/* The engravings: Enter on a chapter that has one shows it, Enter again the next, and after the last the words come back. */
static int plate JT_DATA = -1, pw JT_DATA, ph JT_DATA, pc JT_DATA;
static unsigned char *px JT_DATA;
static const char *pnote JT_DATA;
static int plate_from(int i) {   /* the first engraving of this chapter after i, or -1 */
    int b = book_of(chap), c = chap - bfirst[b] + 1;
    for (i++; i < (int)(sizeof PLATES / sizeof PLATES[0]); i++) if (PLATES[i].book == b && PLATES[i].chapter == c) return i;
    return -1;
}
static void unplate(void) { if (px) free(px); px = 0; pnote = 0; plate = -1; }
static void fetch_plate(void) {
    char path[48]; int n = put(path, 0, "/api/elah/plate?id="); put(path, n, PLATES[plate].id);
    int r = jt_http_get(path, piece, sizeof piece); unsigned w = 0, h = 0, c = 0; unsigned char *o = 0;
    pnote = r == -19 ? "No network, so no engraving." : "The engraving did not come.";
    if (r > 0 && jpeg_decode((const unsigned char *)piece, (unsigned)r, &o, &w, &h, &c) == 0 && o && w && h && w <= 1024 && h <= 1024 && (c == 1 || c == 3)) { px = o; pw = (int)w; ph = (int)h; pc = (int)c; pnote = 0; }
    else if (o) free(o);
    say(px ? "elah: engraving " : "elah: no engraving ", px ? plate : r);
}
static void draw_plate(void) {
    int W = (int)win.width, H = (int)win.height, k = jt_scale(&win), bh = (H - 56) * k, bw = W * k;
    rect(0, 0, W, H, 0x00000000u);
    if (px) {   /* fitted and centred; each pixel the mean of the ones it stands for */
        int dh = bh, dw = pw * bh / ph; if (dw > bw) { dw = bw; dh = ph * bw / pw; }
        for (int y = 0; y < dh; y++) for (int x = 0; x < dw; x++) {
            int sx = x * pw / dw, ex = (x + 1) * pw / dw, sy = y * ph / dh, ey = (y + 1) * ph / dh; unsigned s = 0, n = 0;
            if (ex <= sx) ex = sx + 1;
            if (ey <= sy) ey = sy + 1;
            for (int j = sy; j < ey; j++) for (int i = sx; i < ex; i++, n++) s += px[(j * pw + i) * pc];
            unsigned v = s / n; win.pixels[(8 * k + y) * W * k + (bw - dw) / 2 + x] = v << 16 | v << 8 | v;
        }
    } else jt_text_draw(&win, JT_FACE_BODY, (W - jt_text_width(JT_FACE_BODY, pnote ? pnote : "Getting the engraving...")) / 2, H / 2, 0x00AEAEB2u, pnote ? pnote : "Getting the engraving...");
    char t[128]; int b = PLATES[plate].book, n = put(t, 0, PLATES[plate].title); n = put(t, n, "   "); n = put(t, n, bname[b]); t[n++] = ' '; n = num(t, n, PLATES[plate].chapter); t[n++] = ':'; num(t, n, PLATES[plate].verse);
    jt_text_draw(&win, JT_FACE_BODY, (W - jt_text_width(JT_FACE_BODY, t)) / 2, H - 42, 0x00F5F5F7u, t);
    const char *keys = "enter: next   any other key: back to the words";
    jt_text_draw(&win, JT_FACE_BODY, (W - jt_text_width(JT_FACE_BODY, keys)) / 2, H - 22, 0x008E8E93u, keys);
}

static void draw(void) {
    dark = jt_dark();
    if (plate >= 0) { draw_plate(); return; }
    int W = (int)win.width, H = (int)win.height, R = rows(), tag = 92;
    rect(0, 0, W, H, BG);
    rect(PAD, 12, W - 2 * PAD - tag - 10, 30, RULE); rect(PAD + 1, 13, W - 2 * PAD - tag - 12, 28, FIELD);
    rect(W - PAD - tag, 12, tag, 30, RULE); rect(W - PAD - tag + 1, 13, tag - 2, 28, FIELD);
    { char t[12]; int n = 0; const char *s = ver >= 0 ? code[ver] : "choose"; int caps = ver >= 0 && ver != 5 && ver != 6 && ver != 8;
      for (; s[n] && n < 11; n++) t[n] = (char)(ver >= 0 && (caps || !n) && s[n] >= 'a' ? s[n] - 32 : s[n]);
      t[n] = 0; jt_text_draw(&win, JT_FACE_BODY, W - PAD - tag + (tag - jt_text_width(JT_FACE_BODY, t)) / 2, 18, LINK, t); }
    char t[96]; int n;
    if (tlen || view == SHELF) { int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed); if (tlen) rect(x + 1, 18, 2, 18, LINK); }
    else if (view == READ) {
        int b = book_of(chap); n = put(t, 0, bname[b]); t[n++] = ' '; n = num(t, n, chap - bfirst[b] + 1);
        if (from) { t[n++] = ':'; n = num(t, n, from); if (to > from) { t[n++] = '-'; num(t, n, to); } }
        jt_text_draw(&win, JT_FACE_BOLD, PAD + 10, 18, INK, t);
    } else { n = num(t, 0, found); put(t, n, found == 1 ? " verse" : found > nh ? " verses, the first 200 here" : " verses"); jt_text_draw(&win, JT_FACE_BOLD, PAD + 10, 18, INK, t); }
    const char *foot;
    if (view == READ) {
        lay(); tail(nl, &top);
        for (int i = 0; i < R && top + i < nl; i++) {
            struct line *l = &ln[top + i]; int y = TOP + i * LINE; char s[256]; int k = 0;
            if (from && l->verse >= from && l->verse <= to) rect(PAD - 6, y, W - 2 * PAD + 12, LINE, PICK);
            if (l->first) { num(s, 0, l->verse); jt_text_draw(&win, JT_FACE_BODY, PAD, y + 1, LINK, s); }
            for (; k < l->n && k < 255; k++) s[k] = l->s[k];
            s[k] = 0; jt_text_draw(&win, JT_FACE_BODY, PAD + GUT, y + 1, INK, s);
        }
        foot = plate_from(-1) >= 0 ? "enter: engraving   type a passage or words   left/right chapter   tab Bibles" : "type a passage or words   left/right chapter   tab Bibles";
    } else if (view == FIND) {
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        tail(nh, &top);
        if (!nh) fit("Nothing in this Bible has those words.", JT_FACE_BODY, PAD, TOP, W - 2 * PAD, HINT);
        for (int i = 0; i < R && top + i < nh; i++) {
            struct hit *h = &hit[top + i]; int y = TOP + i * LINE, b = book_of(h->chap);
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, LINE, PICK);
            n = put(t, 0, bname[b]); t[n++] = ' '; n = num(t, n, h->chap - bfirst[b] + 1); t[n++] = ':'; num(t, n, h->verse);
            fit(t, JT_FACE_BODY, PAD, y + 1, 150, LINK); fit(verse_at(h->chap, h->verse - 1), JT_FACE_BODY, PAD + 160, y + 1, W - 2 * PAD - 160, INK);
        }
        foot = "up/down   enter reads it there   tab Bibles   esc back";
    } else {
        fit(want >= 0 ? "Getting it, once. Then it stays on the card." : "Nine Bibles, all in the public domain", JT_FACE_BOLD, PAD, TOP, W - 2 * PAD, INK);
        for (int i = 0; i < VERS; i++) {
            int y = TOP + 30 + i * LINE;
            if (i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, LINE, PICK);
            fit(full[i], JT_FACE_BODY, PAD, y + 1, W - 2 * PAD - 130, INK);
            if (i == want) { n = num(t, 0, size ? (int)((long)at * 100 / size) : 0); put(t, n, "%"); } else put(t, 0, have[i] ? "on the card" : "4 MB to get");
            jt_text_draw(&win, JT_FACE_BODY, W - PAD - 110, y + 1, i == want ? LINK : HINT, t);
        }
        foot = want >= 0 ? "esc stops it" : "up/down   enter opens it   esc closes";
    }
    fit(note ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, note ? INK : HINT);
}
static void shelf(void) { view = SHELF; note = 0; tlen = 0; typed[0] = 0; sel = ver >= 0 ? ver : 0; }
static void next_plate(void) { int i = plate_from(plate); unplate(); plate = i; }
static void enter(void) {
    if (view == SHELF) { ask(sel); return; }
    if (view == READ && !tlen) { int i = plate_from(-1); if (i >= 0) { unplate(); plate = i; } return; }
    while (tlen && typed[tlen - 1] == ' ') typed[--tlen] = 0;
    if (tlen) { note = 0; if (!passage()) find(); tlen = 0; typed[0] = 0; }
    else if (view == FIND && nh) go(hit[sel].chap, hit[sel].verse, hit[sel].verse);
}
static int click(int x, int y) {   /* 1 when something changed */
    int W = (int)win.width, i = (y - TOP) / LINE;
    if (want >= 0) return 0;
    if (plate >= 0) { next_plate(); return 1; }
    if (y < TOP - 6) { if (x < W - PAD - 92) return 0; if (view == SHELF) return 0; shelf(); return 1; }
    if (view == SHELF) { i = (y - TOP - 30) / LINE; if (y < TOP + 30 || i >= VERS) return 0; sel = i; ask(i); return 1; }
    if (view == FIND && y >= TOP && i < rows() && top + i < nh) { sel = top + i; tlen = 0; typed[0] = 0; enter(); return 1; }
    return 0;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels || !(buf = malloc(MAXB))) { jt_write(2, "elah: no window\n", 16); jt_exit(1); }
    char p[40]; int n = jt_readfile("ELAH/PLACE.TXT", p, sizeof p - 1), first = 0, c = 0;
    for (int i = 0; i < VERS; i++) have[i] = jt_readfile(file[i], buf, 1) != -2;
    if (n > 0) {
        p[n] = 0;
        for (int i = 0; i < VERS; i++) { int k = 0; while (code[i][k] && code[i][k] == p[k]) k++; if (!code[i][k] && p[k] == ' ') { first = i; for (k++; p[k] >= '0' && p[k] <= '9' && c < CHAPS; k++) c = c * 10 + p[k] - '0'; if (c < CHAPS) chap = c; } }
    }
    if (!have[first] || !open_bible(first)) { sel = first; jt_write(1, "elah: none here yet\n", 20); }
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want >= 0) { fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (plate >= 0 && !px && !pnote) { fetch_plate(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a, step = k == JT_KEY_UP ? -1 : k == JT_KEY_DOWN ? 1 : 0;
        if (plate >= 0) { if (k == '\n' || k == JT_KEY_ENTER) next_plate(); else unplate(); draw(); flags = JT_POLL_PRESENT; continue; }
        if (k == JT_KEY_ESC) {
            if (want >= 0) stop("Stopped.");
            else if (tlen) typed[tlen = 0] = 0;
            else if (view != READ && ver >= 0) { view = READ; note = 0; laid = -1; top = 0; }
            else break;
        }
        else if (want >= 0) continue;
        else if (k == '\n' || k == JT_KEY_ENTER) enter();
        else if (k == '\t') { if (view == SHELF) continue; shelf(); }
        else if (step && view == READ) top += step;
        else if (step) { int m = view == FIND ? nh : VERS; sel += step; if (sel >= m) sel = m - 1; if (sel < 0) sel = 0; }
        else if (view == SHELF) continue;
        else if ((k == JT_KEY_LEFT || k == JT_KEY_RIGHT) && view == READ) { int d = k == JT_KEY_LEFT ? -1 : 1; if (chap + d < 0 || chap + d >= CHAPS) continue; go(chap + d, 0, 0); }
        else if (k == '\b' || k == 127) { if (tlen) typed[--tlen] = 0; }
        else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; note = 0; }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "elah: closed\n", 13);
    jt_exit(0);
}
