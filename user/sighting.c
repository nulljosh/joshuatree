/* sighting: Sighting's lost and found pets as a ring-3 program (30.49.0, the Pi).
 *
 * Joshua's pet board (sighting.jaybulb.com): every pet posted, newest first, by lost, found and reunited, words that find one by its
 * name, kind, colour or place, and one pet's page with its photo, where it was last seen and who to call. JT_SYS_HTTP_GET from
 * /api/sighting (worker.js) brings the board at once, and JT/SIGHTING.TXT keeps the last answer for no network;
 * /api/sighting/photo?id= brings one photo, made small enough for a reply, when its pet is opened. Posting needs the real app.
 * The posts are strangers' words and pictures: bytes are forced printable, every count is capped, a row that is not whole is dropped, a
 * photo goes through the same decoder as Photos, and a reply with no pet in it leaves what was there.
 * tools/checks/arm64-sighting-check.py reads, finds, shows and breaks it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "libjt/stdlib.h"
int jpeg_decode(const unsigned char *data, unsigned int len, unsigned char **out, unsigned int *w, unsigned int *h, unsigned int *channels);

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x006A6763u)
#define FIELD (dark ? 0x002C2C2Eu : 0x00F5F3F0u)
#define RULE  (dark ? 0x0038383Au : 0x00E0D8CEu)
#define LINK  (dark ? 0x00FFB066u : 0x00A34700u)
#define PICK  (dark ? 0x004A3218u : 0x00FDEBD9u)
#define LOST  (dark ? 0x00FF9F94u : 0x00B3261Eu)
#define FOUND (dark ? 0x0077D9A0u : 0x00146C43u)

#define PETS 60
#define ID 8
#define TYPED 40
#define PAD 20
#define TOP 84
#define ROW 44
#define LINE 21
#define SIDE 220              /* the photo's column */
#define AGAIN 600             /* seconds: a board this old is read again by itself */
#define BIG 65536

enum { F_ID, F_KIND, F_NAME, F_SPECIES, F_COLOUR, F_SEX, F_PLACE, F_SEEN, F_POSTED, F_REWARD, F_TAG, F_CALL, F_PHOTO, F_NOTES, FIELDS };
struct pet { const char *f[FIELDS]; };
struct list { struct pet p[PETS]; int n; };
static struct jt_window_info win JT_DATA;
static char board_b[2][BIG] JT_DATA, in[BIG] JT_DATA;   /* the board shown and the one coming; a copy for the card, and a photo as it comes */
static struct list board JT_DATA;
static int cur JT_DATA, view JT_DATA, sel JT_DATA, top JT_DATA, open JT_DATA, scroll JT_DATA, more JT_DATA, nr JT_DATA, tlen JT_DATA, pw JT_DATA, ph JT_DATA, pc JT_DATA, wants JT_DATA;
static unsigned char *px JT_DATA;                        /* the open pet's photo, pw by ph, pc bytes a pixel */
static short row[PETS] JT_DATA;
static char typed[TYPED + 1] JT_DATA;
static unsigned tried JT_DATA;
static const char *note JT_DATA, *pnote JT_DATA;
static const char *const views[] = {"All", "Lost", "Found", "Reunited"};

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static void say(const char *a, int v) { char l[64], t[12]; int n = put(l, 0, a), k = 0; if (v < 0) { l[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) l[n++] = t[--k]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void tell(const char *a, const char *b) { char l[120]; int n = put(l, 0, a); for (int i = 0; b[i] && i < 60; i++) l[n++] = b[i]; l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static int fit(const char *s, int face, int x, int y, int w, unsigned c) {
    char t[164]; int n = 0;
    while (s[n] && n < 160) { t[n] = s[n]; n++; }
    t[n] = 0;
    while (n && jt_text_width(face, t) > w) { n--; t[n] = '.'; t[n + 1] = '.'; t[n + 2] = '.'; t[n + 3] = 0; }
    return jt_text_draw(&win, face, x, y, c, t);
}
static unsigned local(void) { int t = jt_time(0); return t > 1700000000 ? (unsigned)t : 0; }
static int is_id(const char *s) { int n = 0; for (; s[n]; n++) if (!((s[n] >= '0' && s[n] <= '9') || (s[n] >= 'a' && s[n] <= 'f'))) return 0; return n == ID; }
static int kind(const struct pet *m) { return m->f[F_KIND][0] == 'L' ? 1 : m->f[F_KIND][0] == 'F' ? 2 : 3; }

/* "have 1", then "n " and FIELDS fields for each pet, n bytes of b, into the board; 0, and the board as it was, with no whole pet in it */
static int parse(char *b, int n) {
    static struct list g JT_DATA; g.n = 0; b[n] = 0;
    for (int i = 0; i < n; i++) if (b[i] != '\n' && (b[i] < 0x20 || b[i] > 0x7e)) b[i] = '?';
    const char *h = "have 1\n"; for (int i = 0; h[i]; i++) if (b[i] != h[i]) return 0;
    for (char *p = b + 7; *p; ) {
        struct pet m; int k = 0, ours = p[0] == 'n' && p[1] == ' '; char *q = ours ? p + 2 : p, *at = q;
        m.f[0] = q;
        for (; *q && *q != '\n'; q++) if (ours && *q == '|') { *q = 0; if (q - at > 160) k = FIELDS; at = q + 1; if (++k < FIELDS) m.f[k] = at; }   /* 160: what draw() lines up in t[] has to fit there; the notes may be long */
        int whole = *q == '\n'; if (whole) *q++ = 0;
        if (ours && whole && k == FIELDS - 1 && g.n < PETS && is_id(m.f[F_ID]) && m.f[F_KIND][0] && !m.f[F_KIND][1] && (m.f[F_KIND][0] == 'L' || m.f[F_KIND][0] == 'F' || m.f[F_KIND][0] == 'R') && m.f[F_NAME][0] && m.f[F_PLACE][0]) g.p[g.n++] = m;
        p = q;
    }
    if (!g.n) return 0;
    board = g;
    return 1;
}
static const struct pet *at(int i) { return &board.p[row[i]]; }
static int has(const char *s) { for (; *s; s++) { int j = 0; while (j < tlen && low(s[j]) == typed[j]) j++; if (j == tlen) return 1; } return 0; }
static void sift(void) {   /* as the real board does: All is every pet still looked for, and Reunited is the rest */
    nr = 0;
    for (int i = 0; i < board.n; i++) {
        const struct pet *m = &board.p[i]; int k = kind(m);
        if ((view ? k == view : k != 3) && (!tlen || has(m->f[F_NAME]) || has(m->f[F_SPECIES]) || has(m->f[F_COLOUR]) || has(m->f[F_PLACE]))) row[nr++] = (short)i;
    }
    if (sel >= nr) sel = nr ? nr - 1 : 0;
}
static void drop(void) { if (px) free(px); px = 0; wants = 0; pnote = 0; }
static void fetch(void) {
    char *b = board_b[!cur]; int r = jt_http_get("/api/sighting", b, BIG - 1);
    say("sighting: fetch ", r); tried = local();
    if (r > 0) { for (int i = 0; i < r; i++) in[i] = b[i];
        if (parse(b, r)) {
            cur = !cur; int k = jt_writefile("SIGHTING.TXT", in, (unsigned)r); note = k == r ? 0 : "The card would not keep these, so they are only here until you close it.";
            sel = top = open = 0; drop(); sift(); say("sighting: pets ", board.n); return; } }
    note = r == -19 ? (board.n ? "No network. This is the last board it read." : "No network. Sighting reads the board online.") : board.n ? "The board did not come. This is the last it read." : "The board did not come. Press Enter to try again.";
}
static void photo(void) {   /* the open pet's, which the page has already made room for */
    char path[48]; int n = put(path, 0, "/api/sighting/photo?id="); put(path, n, at(sel)->f[F_ID]);
    int r = jt_http_get(path, in, BIG); unsigned w = 0, h = 0, c = 0; unsigned char *o = 0;
    wants = 0; pnote = r == -19 ? "No network, so no photo." : "The photo did not come.";
    if (r > 0 && jpeg_decode((const unsigned char *)in, (unsigned)r, &o, &w, &h, &c) == 0 && o && w && h && w <= 1024 && h <= 1024 && (c == 1 || c == 3)) { px = o; pw = (int)w; ph = (int)h; pc = (int)c; pnote = 0; }
    else if (o) free(o);
    say(px ? "sighting: photo " : "sighting: no photo ", px ? pw : r);
}
static void picture(int x0, int y0, int bw, int bh) {   /* fitted, against the right and the top; each pixel the mean of the ones it stands for */
    int k = jt_scale(&win), W = (int)win.width * k, H = (int)win.height * k; bw *= k; bh *= k; x0 *= k; y0 *= k;
    int dw = bw, dh = ph * bw / pw; if (dh > bh) { dh = bh; dw = pw * bh / ph; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    x0 += bw - dw;
    for (int y = 0; y < dh && y0 + y < H; y++) for (int x = 0; x < dw && x0 + x < W; x++) {
        int sx = x * pw / dw, ex = (x + 1) * pw / dw, sy = y * ph / dh, ey = (y + 1) * ph / dh; unsigned s[3] = {0, 0, 0}, n = 0;
        if (ex <= sx) ex = sx + 1;
        if (ey <= sy) ey = sy + 1;
        for (int j = sy; j < ey; j++) for (int i = sx; i < ex; i++, n++) { const unsigned char *p = px + (j * pw + i) * pc; for (int z = 0; z < 3; z++) s[z] += p[pc == 3 ? z : 0]; }
        win.pixels[(y0 + y) * W + x0 + x] = s[0] / n << 16 | s[1] / n << 8 | s[2] / n;
    }
}

static int page(void) { return ((int)win.height - 66 - 36) / LINE; }
/* a fact and what it says, wrapped, from screen line `on`: the line after it */
static int fact(const char *what, const char *s, int w, int on) {
    const int x = PAD + 84; int i = 0;
    if (!s[0]) return on;
    if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, PAD, 66 + (on - scroll) * LINE, HINT, what);
    while (s[i]) {
        char t[164]; int k = 0, cut = 0, j = i;
        while (s[j] && k < 160) { t[k++] = s[j++]; t[k] = 0; if (jt_text_width(JT_FACE_BODY, t) > w - 84) { k--; j--; break; } if (!s[j] || s[j] == ' ') cut = k; }
        if (!cut) cut = k ? k : 1;   /* one word wider than the line is broken where the line ends */
        t[cut] = 0; i += cut; while (s[i] == ' ') i++;
        if (on >= scroll && on < scroll + page()) jt_text_draw(&win, JT_FACE_BODY, x, 66 + (on - scroll) * LINE, INK, t);
        on++;
    }
    return on;
}
static void draw(void) {
    dark = jt_dark();
    int W = (int)win.width, H = (int)win.height, R = (H - TOP - 36) / ROW; char t[600]; const char *foot;
    rect(0, 0, W, H, BG);
    if (open) {
        const struct pet *m = at(sel); int k = kind(m), pic = px || wants || pnote, w = W - 2 * PAD - (pic ? SIDE + 16 : 0), on = 0, n;
        int x = jt_text_draw(&win, JT_FACE_BOLD, PAD, 14, k == 1 ? LOST : FOUND, views[k]) + 10;
        fit(m->f[F_NAME], JT_FACE_BOLD, x, 14, W - PAD - x, INK);
        n = put(t, 0, m->f[F_SPECIES]); if (m->f[F_COLOUR][0]) n = put(t, put(t, n, ", "), m->f[F_COLOUR]); if (m->f[F_SEX][0]) put(t, put(t, n, ", "), m->f[F_SEX]);
        fit(t, JT_FACE_BODY, PAD, 36, W - 2 * PAD, HINT);
        on = fact("Call", m->f[F_CALL][0] ? m->f[F_CALL] : "Nobody left a number. The post is on sighting.jaybulb.com.", w, on);
        on = fact("Reward", m->f[F_REWARD], w, on);
        on = fact("Last seen", m->f[F_PLACE], w, on);
        on = fact("When", m->f[F_SEEN], w, on);
        on = fact("Tag", m->f[F_TAG], w, on);
        on = fact("Posted", m->f[F_POSTED], w, on);
        on = fact("Notes", m->f[F_NOTES], w, on);
        more = on > scroll + page();
        if (px) picture(W - PAD - SIDE, 66, SIDE, H - 66 - 40);
        else if (pic) { rect(W - PAD - SIDE, 66, SIDE, 120, FIELD); fit(wants ? "Getting the photo..." : pnote, JT_FACE_BODY, W - PAD - SIDE + 12, 116, SIDE - 24, HINT); }
        foot = more || scroll ? "up/down scrolls   left/right pet   esc back" : "left/right pet   esc back";
    } else {
        rect(PAD, 12, W - 2 * PAD, 30, RULE); rect(PAD + 1, 13, W - 2 * PAD - 2, 28, FIELD);
        int x = jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, INK, typed);
        if (tlen) rect(x + 1, 18, 2, 18, LINK); else jt_text_draw(&win, JT_FACE_BODY, PAD + 10, 18, HINT, "type a name, a kind, a colour or a place");
        x = PAD;
        for (int i = 0; i < 4; i++) x = jt_text_draw(&win, i == view ? JT_FACE_BOLD : JT_FACE_BODY, x, 54, i == view ? LINK : HINT, views[i]) + 18;
        if (sel < top) top = sel;
        if (sel >= top + R) top = sel - R + 1;
        if (!nr) fit(note && !board.n ? note : tlen ? "No pet here has that." : board.n ? "No pets here." : "Reading the board...", JT_FACE_BODY, PAD, TOP, W - 2 * PAD, HINT);
        for (int i = 0; i < R && top + i < nr; i++) {
            const struct pet *m = at(top + i); int y = TOP + i * ROW, k = kind(m), n;
            if (top + i == sel) rect(PAD - 6, y, W - 2 * PAD + 12, ROW - 2, PICK);
            int w = jt_text_width(JT_FACE_BODY, m->f[F_POSTED]); jt_text_draw(&win, JT_FACE_BODY, W - PAD - w, y + 2, HINT, m->f[F_POSTED]);
            fit(m->f[F_NAME], JT_FACE_BOLD, PAD, y + 2, W - 2 * PAD - w - 12, INK);
            x = jt_text_draw(&win, JT_FACE_BODY, PAD, y + 21, k == 1 ? LOST : FOUND, views[k]) + 10;
            n = put(t, 0, m->f[F_SPECIES]); n = put(t, put(t, n, ", "), m->f[F_PLACE]); if (m->f[F_REWARD][0]) put(t, put(t, n, ", reward "), m->f[F_REWARD]);
            fit(t, JT_FACE_BODY, x, y + 21, W - PAD - x, HINT);
        }
        foot = "up/down   enter opens   tab next list";
    }
    fit(note && (open || nr) ? note : foot, JT_FACE_BODY, PAD, H - 28, W - 2 * PAD, note && (open || nr) ? INK : HINT);
}
static void show(int i) { drop(); sel = i; open = 1; scroll = 0; wants = at(i)->f[F_PHOTO][0] == '1'; tell("sighting: opens ", at(i)->f[F_NAME]); }
static void look(int v) { view = v; sel = top = 0; sift(); say("sighting: list ", nr); }
static int click(int x, int y) {
    if (open) return 0;
    if (y >= 48 && y < TOP - 8) { int p = PAD; for (int i = 0; i < 4; i++) { int w = jt_text_width(i == view ? JT_FACE_BOLD : JT_FACE_BODY, views[i]); if (x >= p - 9 && x < p + w + 9) { look(i); return 1; } p += w + 18; } return 0; }
    int i = (y - TOP) / ROW;
    if (y < TOP || i >= ((int)win.height - TOP - 36) / ROW || top + i >= nr) return 0;
    show(top + i); return 1;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "sighting: no window\n", 20); jt_exit(1); }
    int want = 1, n = jt_readfile("SIGHTING.TXT", board_b[0], BIG - 1);
    if (n > 0 && parse(board_b[0], n)) { sift(); say("sighting: kept ", board.n); }
    draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* -EAGAIN */
            if (want) { want = 0; fetch(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (wants) { photo(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (!open && !tlen && !sel && tried && local() - tried > AGAIN) { want = 1; continue; }   /* never under his hand: only at the top of the list */
            if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; }   /* Auto turned the theme */
            jt_sched_yield(); continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) { if (jt_click_out(&ev, &win)) break; if (click(ev.a, ev.b)) { draw(); flags = JT_POLL_PRESENT; } continue; }
        if (ev.kind != JT_EV_KEY) continue;
        int k = ev.a; if (nr) note = 0;
        if (open) {
            if (k == JT_KEY_ESC || k == '\b' || k == 127) { open = 0; drop(); }
            else if (k == JT_KEY_DOWN) { if (more) scroll++; }
            else if (k == JT_KEY_UP) { if (scroll) scroll--; }
            else if (k == JT_KEY_RIGHT && sel + 1 < nr) show(sel + 1);
            else if (k == JT_KEY_LEFT && sel) show(sel - 1);
            else continue;
        }
        else if (k == JT_KEY_ESC) { if (!tlen) break; typed[tlen = 0] = 0; look(view); }
        else if (k == '\n' || k == JT_KEY_ENTER) { if (nr) show(sel); else if (!board.n) { want = 1; note = 0; } }
        else if (k == JT_KEY_DOWN) { if (sel + 1 < nr) sel++; }
        else if (k == JT_KEY_UP) { if (sel) sel--; }
        else if (k == '\t') look((view + 1) % 4);
        else if (k == '\b' || k == 127) { if (!tlen) continue; typed[--tlen] = 0; look(view); }
        else if (k >= ' ' && k < 127 && (tlen || k != ' ')) { if (tlen < TYPED) typed[tlen++] = (char)low(k); typed[tlen] = 0; look(view); }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    jt_write(1, "sighting: closed\n", 17);
    jt_exit(0);
}
