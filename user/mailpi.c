/* mailpi: Mail for the ARM (Pi) build, three panes at the Mac Mail scale: mailboxes, the message list, the reading pane.
 *
 * 13.25.0: with no mail, the reading pane has a Sign in button (Enter or a click) that asks the kernel for its sign-in
 * sheet (JT_SYS_MAIL, arch/arm64/mail_sheet.h); signed in, Blackcomb opens the inbox, which ends this window as it ends every app.
 * Built only by arch/arm64/Makefile, as the app called "mail" (the Mail dock tile, Spotlight and Samantha's [[open mail]]
 * start it until mail is signed in; 6.32.0 then opens the real inbox in Blackcomb instead). i386 keeps user/mail.c. No network mail, no passwords, no address book.
 * 30.4.0: Drafts holds what Samantha wrote and nobody has sent: it is sent from the real inbox, so its button signs in, and
 * Delete (or d) takes it off the card, the one thing this window writes.
 * The mail is MAIL.TXT in the card's JT/ folder when there is one, the very format user/mail.c keeps ("r|from|subject|body"
 * lines, a first character of u unread, r read, s sent, x unsent); with none, the reading pane says how to sign in
 * (7.5.4: it used to show made-up sample messages). Up and Down move in the list, Left and Right change mailbox,
 * Enter opens the message in the reading pane (and marks it read in memory), Esc closes the message, then the window.
 * Serial markers: mail: ring-3 window, mail: n=COUNT, mail: reloaded n=COUNT, mail: deleted n=COUNT, mail: box=I, mail: sel=I, mail: read=I (the message's
 * place in the file), mail: closed.
 */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"

/* 19.0.0: each colour is a pair, Dark's first; draw() asks the theme (jt_dark, JT_SYS_THEME) and so does the idle loop.
   Light is the old palette to the bit. WHITE stays white: it is the Sign in button's text, on the accent. */
static int dark JT_DATA;
#define BG     (dark ? 0x001C1C1Eu : 0x00FAF8F6u)
#define INK    (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define DIM    (dark ? 0x00AEAEB2u : 0x00807468u)
#define FADE   (dark ? 0x009A9A9Fu : 0x00A39C92u)
#define SEL    (dark ? 0x002C2C2Eu : 0x00EDE6DCu)
#define RULE   (dark ? 0x0038383Au : 0x00E0D8CEu)
#define SIDE   (dark ? 0x00242426u : 0x00F1EDE6u)
#define ACCENT jt_accent()   /* 13.21.0: the accent Settings picked */
#define WHITE  0x00FFFFFF

#define MAX 24
#define SIDE_W 112
#define LIST_W 196
#define ROW_H 46
#define LIST_Y0 34
#define BOX_Y0 16
#define BOX_H 26
#define LINE 18

struct msg { const char *from, *subject, *body, *date; int read, sent; };   /* sent: 0 plain, 1 sent, 2 not sent */
#define BOXES 4
#define DRAFTS 3
static const char *const box_name[BOXES] = {"Inbox", "Unread", "Sent", "Drafts"};

static struct jt_window_info win JT_DATA = {0, 0, 0, 0};
static int btn_x JT_DATA = -1, btn_y JT_DATA = 0, btn_w JT_DATA = 0, btn_h JT_DATA = 0;   /* 13.25.0: the Sign in button */
static int del_x JT_DATA = -1;   /* 30.4.0: Delete, beside it under a draft */
extern char _user_end[];
struct arena { struct msg msgs[MAX]; char filebuf[4096]; };   /* past _user_end: a flat image has no .bss */
static struct arena *ar JT_DATA = 0;
#define msgs (ar->msgs)
static int count JT_DATA = 0;
static int box JT_DATA = 0;        /* 0 Inbox, 1 Unread, 2 Sent, 3 Drafts */
static int vis[MAX] JT_DATA;       /* message indexes in the chosen mailbox */
static int nvis JT_DATA = 0;
static int sel JT_DATA = 0;        /* row in vis */
static int opened JT_DATA = -1;    /* message index shown in the reading pane, -1 for none */

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }   /* hires.h: logical pixels, sharp at scale 2 */
static void text(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BODY, x, y, fg, s); }
static void btext(const char *s, int x, int y, unsigned fg) { jt_text_draw(&win, JT_FACE_BOLD, x, y, fg, s); }
static void say(const char *s, int n) {
    char b[48]; int l = 0;
    while (*s) b[l++] = *s++;
    if (n >= 0) {
        char d[8]; int nd = 0, v = n;
        if (!v) d[nd++] = '0';
        while (v) { d[nd++] = (char)('0' + v % 10); v /= 10; }
        while (nd) b[l++] = d[--nd];
    }
    b[l++] = '\n';
    jt_write(1, b, (unsigned)l);
}
static void fit(char *out, const char *s, int maxw, int face) {   /* cut to a pixel width */
    int n = 0;
    while (s[n] && n < 100) { out[n] = s[n]; n++; }
    out[n] = 0;
    while (n > 1 && jt_text_width(face, out) > maxw) out[--n] = 0;
}

/* user/mail.c's format, parsed in place: the separators become NULs. */
static void load(void) {
    char *b = ar->filebuf;
    count = 0;
    int n = jt_readfile("MAIL.TXT", b, 4096 - 1);
    if (n <= 0) return;   /* 7.5.4: no sample messages (Joshua: "no sample data"), the window asks for a sign-in instead */
    b[n] = 0;
    int i = 0;
    while (i < n && count < MAX) {
        struct msg *m = &msgs[count];
        m->read = (b[i] != 'u');
        m->sent = b[i] == 's' ? 1 : b[i] == 'x' ? 2 : 0;
        m->date = "";
        i += 2;
        m->from = b + i;
        while (i < n && b[i] != '|' && b[i] != '\n') i++;
        if (i < n && b[i] == '|') b[i++] = 0;
        m->subject = b + i;
        while (i < n && b[i] != '|' && b[i] != '\n') i++;
        if (i < n && b[i] == '|') b[i++] = 0;
        m->body = b + i;
        while (i < n && b[i] != '\n') i++;
        b[i] = 0;
        count++;
        i++;
    }
}

static int in_box(int i, int bx) { return bx == 2 ? msgs[i].sent == 1 : bx == DRAFTS ? msgs[i].sent == 2 : msgs[i].sent == 0 && (bx == 0 || !msgs[i].read); }
static int box_count(int bx) { int c = 0; for (int i = 0; i < count; i++) if (in_box(i, bx)) c++; return c; }
static void rebuild(void) { nvis = 0; for (int i = 0; i < count; i++) if (in_box(i, box)) vis[nvis++] = i; if (sel >= nvis) sel = nvis ? nvis - 1 : 0; }
static void num(char *out, int v) { int n = 0; char d[8]; if (!v) d[n++] = '0'; while (v) { d[n++] = (char)('0' + v % 10); v /= 10; } for (int i = 0; i < n; i++) out[i] = d[n - 1 - i]; out[n] = 0; }

/* Flat glyphs, a few filled rectangles each, in the accent: a tray, a dot, an arrow. */
static void glyph(int bx, int x, int y, unsigned c) {
    if (bx == 0) { rect(x, y + 2, 2, 9, c); rect(x + 12, y + 2, 2, 9, c); rect(x, y + 9, 14, 2, c); rect(x + 4, y + 5, 6, 2, c); rect(x + 6, y + 2, 2, 3, c); }
    else if (bx == 1) { rect(x + 3, y + 1, 8, 12, c); rect(x + 1, y + 3, 12, 8, c); }
    else if (bx == DRAFTS) { rect(x + 2, y + 1, 10, 12, c); for (int k = 0; k < 3; k++) rect(x + 4, y + 4 + k * 3, k == 2 ? 3 : 6, 1, SIDE); }   /* a page with lines on it */
    else { rect(x, y + 6, 11, 3, c); rect(x + 8, y + 2, 3, 11, c); rect(x + 11, y + 4, 3, 7, c); }
}

static int wrapped(const char *s, int x, int y, int w, int ymax, unsigned fg) {   /* word wrap; returns the y below the last line */
    char line[120], trial[120];
    int ll = 0;
    while (*s && y + LINE <= ymax) {
        int we = 0;
        while (s[we] && s[we] != ' ') we++;
        int tl = 0;
        for (int i = 0; i < ll; i++) trial[tl++] = line[i];
        if (ll) trial[tl++] = ' ';
        for (int i = 0; i < we && tl < 118; i++) trial[tl++] = s[i];
        trial[tl] = 0;
        if (ll && jt_text_width(JT_FACE_BODY, trial) > w) { line[ll] = 0; text(line, x, y, fg); y += LINE; ll = 0; continue; }
        for (int i = 0; i <= tl; i++) line[i] = trial[i];
        ll = tl;
        s += we;
        while (*s == ' ') s++;
    }
    if (ll && y + LINE <= ymax) { line[ll] = 0; text(line, x, y, fg); y += LINE; }
    return y;
}

static void draw(void) {
    char t[104], c[8];
    int W = (int)win.width, H = (int)win.height, lx = SIDE_W + 1, rx = SIDE_W + LIST_W + 2;
    dark = jt_dark();
    rect(0, 0, W, H, BG);
    /* mailboxes */
    rect(0, 0, SIDE_W, H, SIDE);
    rect(SIDE_W, 0, 1, H, RULE);
    for (int b = 0; b < BOXES; b++) {
        int y = BOX_Y0 + b * BOX_H;
        if (b == box) rect(6, y - 4, SIDE_W - 12, BOX_H - 2, SEL);
        glyph(b, 14, y, ACCENT);
        (b == box ? btext : text)(box_name[b], 36, y - 1, INK);
        num(c, box_count(b));
        text(c, SIDE_W - 14 - jt_text_width(JT_FACE_BODY, c), y - 1, DIM);
    }
    /* message list */
    btext(box_name[box], lx + 12, 8, INK);
    num(c, nvis);
    text(c, lx + LIST_W - 12 - jt_text_width(JT_FACE_BODY, c), 8, DIM);
    rect(lx, LIST_Y0 - 2, LIST_W, 1, RULE);
    rect(lx + LIST_W, 0, 1, H, RULE);
    if (!nvis) text("No messages", lx + 12, LIST_Y0 + 16, DIM);
    for (int r = 0; r < nvis; r++) {
        int y = LIST_Y0 + r * ROW_H;
        if (y + ROW_H > H) break;
        struct msg *m = &msgs[vis[r]];
        if (r == sel) rect(lx + 4, y + 1, LIST_W - 8, ROW_H - 2, SEL);
        else rect(lx + 12, y + ROW_H - 1, LIST_W - 24, 1, RULE);
        if (!m->read) rect(lx + 9, y + 9, 7, 7, ACCENT);
        int dw = jt_text_width(JT_FACE_BODY, m->date);
        text(m->date, lx + LIST_W - 12 - dw, y + 4, DIM);
        const char *who = m->from; if (m->sent && who[0] == 'T' && who[1] == 'o' && who[2] == ':' && who[3] == ' ') who += 4;   /* every row here is to somebody: the address alone fits */
        fit(t, who, LIST_W - 40 - dw - 8, JT_FACE_BOLD);
        (m->read ? text : btext)(t, lx + 22, y + 4, m->read ? FADE : INK);
        fit(t, m->subject, LIST_W - 40, JT_FACE_BODY);
        text(t, lx + 22, y + 24, m->read ? FADE : DIM);
    }
    /* reading pane */
    btn_x = del_x = -1;
    if (opened < 0) {
        if (!count) {   /* no mail on the card and not signed in: say how, never show made-up messages */
            int pw = W - rx - 48;   /* 13.25.0: a Sign in button, not Terminal steps (they ran off the pane's edge) */
            fit(t, "Sign in to read your mail", pw, JT_FACE_BOLD); btext(t, rx + 24, H / 2 - 52, INK);
            fit(t, "It takes an app password.", pw, JT_FACE_BODY); text(t, rx + 24, H / 2 - 26, DIM);
            btn_x = rx + 24; btn_y = H / 2 + 2; btn_w = jt_text_width(JT_FACE_BODY, "Sign in") + 36; btn_h = 32;
            rect(btn_x, btn_y, btn_w, btn_h, ACCENT);
            text("Sign in", btn_x + 18, btn_y + 7, WHITE);
            return;
        }
        text(nvis ? "Press Enter to read" : "Nothing to read", rx + 24, H / 2 - 20, FADE);
        return;
    }
    struct msg *m = &msgs[opened];
    int pw = W - rx - 24;
    fit(t, m->subject, pw, JT_FACE_BOLD);
    btext(t, rx + 12, 14, INK);
    fit(t, m->from, pw - 70, JT_FACE_BODY);
    text(t, rx + 12, 38, DIM);
    text(m->date, W - 12 - jt_text_width(JT_FACE_BODY, m->date), 38, DIM);
    rect(rx + 12, 62, W - rx - 24, 1, RULE);
    wrapped(m->body, rx + 12, 74, pw, H - (m->sent == 2 ? 52 : 8), INK);
    if (m->sent == 2) {
        btn_x = rx + 12; btn_y = H - 42; btn_w = jt_text_width(JT_FACE_BODY, "Sign in to send") + 24; btn_h = 30; del_x = btn_x + btn_w + 8;
        rect(btn_x, btn_y, btn_w, btn_h, ACCENT); text("Sign in to send", btn_x + 12, btn_y + 6, WHITE);
        rect(del_x, btn_y, jt_text_width(JT_FACE_BODY, "Delete") + 24, btn_h, SEL); text("Delete", del_x + 12, btn_y + 6, INK);
    }
}

static void sign_in(void) {   /* 13.25.0: the kernel draws the sheet and keeps the password; this window only asks */
    int r = jt_mail(0);
    jt_write(1, r == 1 ? "mail: sign-in asked\n" : r == 0 ? "mail: already signed in\n" : "mail: no sign-in here\n", r == 1 ? 20 : r == 0 ? 24 : 22);
}
static void open_row(int r) {
    if (r < 0 || r >= nvis) return;
    sel = r; opened = vis[r];
    msgs[opened].read = 1;
    say("mail: read=", opened);
}
static void set_box(int b) {
    if (b < 0 || b >= BOXES || b == box) return;
    box = b; sel = 0; opened = -1;
    rebuild();
    say("mail: box=", box);
}

static void newest_draft(void) {   /* in front when it is all there is, and when Samantha has just written one */
    if (!box_count(DRAFTS)) return;
    box = DRAFTS; rebuild(); sel = nvis - 1; opened = vis[sel];
}
static void drop_draft(void) {   /* the open draft off the card: the file as it is now, without that line */
    if (opened < 0 || msgs[opened].sent != 2) return;
    char *b = ar->filebuf; int n = jt_readfile("MAIL.TXT", b, 4096 - 1), at = 0, e, gone = 0;   /* over the parsed text: load() reads it again below */
    for (int k = 0; k < opened && at < n; at++) if (b[at] == '\n') k++;
    for (e = at; e < n && b[e] != '\n'; ) e++;
    if (at < n && b[at] == 'x') {
        if (e < n) e++;
        while (e < n) b[at++] = b[e++];
        gone = jt_writefile("MAIL.TXT", b, (unsigned)at) >= 0;
    }
    opened = -1; load(); rebuild();
    say(gone ? "mail: deleted n=" : "mail: the card did not take it n=", count);
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "mail: no window\n", 16); jt_exit(1); }
    ar = (struct arena *)(((unsigned long)_user_end + 15u) & ~15ul);
    load();
    rebuild();
    if (!nvis) newest_draft();
    draw();
    jt_write(1, "mail: ring-3 window\n", 20);
    say("mail: n=", count);
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) {   /* 19.0.0: Settings may have changed the theme while this sat idle */
            if (jt_dark() != dark) { draw(); jt_write(1, dark ? "mail: theme dark\n" : "mail: theme light\n", dark ? 17 : 18); flags = JT_POLL_PRESENT; }
            else jt_sched_yield();
            continue;
        }
        if (r != 1) break;
        if (ev.kind == JT_EV_CLICK) {
            if (ev.b < 0) break;   /* the red dot */
            if (del_x >= 0 && ev.a >= del_x && ev.a < del_x + jt_text_width(JT_FACE_BODY, "Delete") + 24 && ev.b >= btn_y && ev.b < btn_y + btn_h) { drop_draft(); draw(); flags = JT_POLL_PRESENT; continue; }
            if (btn_x >= 0 && ev.a >= btn_x && ev.a < btn_x + btn_w && ev.b >= btn_y && ev.b < btn_y + btn_h) { sign_in(); continue; }
            if (ev.a < SIDE_W) { int b = (ev.b - (BOX_Y0 - 4)) / BOX_H; if (ev.b >= BOX_Y0 - 4) set_box(b); }
            else if (ev.a < SIDE_W + LIST_W && ev.b >= LIST_Y0) {
                int hit = (ev.b - LIST_Y0) / ROW_H;
                if (hit >= 0 && hit < nvis) { if (hit == sel) open_row(hit); else { sel = hit; say("mail: sel=", sel); } }
            }
        } else if (ev.kind == JT_EV_KEY) {
            int k = ev.a;
            if (k == JT_KEY_ESC) { if (opened >= 0) opened = -1; else break; }
            else if (k == JT_KEY_UP && sel > 0) { sel--; say("mail: sel=", sel); }
            else if (k == JT_KEY_DOWN && sel < nvis - 1) { sel++; say("mail: sel=", sel); }
            else if (k == JT_KEY_LEFT) set_box(box - 1);
            else if (k == JT_KEY_RIGHT) set_box(box + 1);
            else if (k == 'd' && opened >= 0) drop_draft();
            else if (k == JT_KEY_ENTER) { if (!count || (opened >= 0 && msgs[opened].sent == 2)) { sign_in(); continue; } open_row(sel); }
        } else if (ev.kind == JT_EV_BACK) opened = -1;   /* "go back": the list again */
        else if (ev.kind == 6) {   /* JT_EV_RELOAD (user/notes.c) */
            opened = -1; load(); rebuild(); newest_draft(); say("mail: reloaded n=", count);
        } else { flags = JT_POLL_PRESENT; continue; }
        draw();
        flags = JT_POLL_PRESENT;
    }
    jt_write(1, "mail: closed\n", 13);
    jt_exit(0);
}
