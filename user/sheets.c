/* sheets: 42, a spreadsheet on the Pi. Cells of numbers, words and formulas (sheets_calc.h), saved as they are typed to
   JT/SHEET.CSV, which anything that reads CSV opens. Arrows move, typing replaces the cell, Enter keeps it and goes down,
   Delete empties it, a click picks a cell.
   A file with more in it than the grid holds is shown and never written over. tools/checks/arm64-sheets-check.py drives it. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "sheets_calc.h"

static int dark JT_DATA;
#define BG    (dark ? 0x001C1C1Eu : 0x00FFFFFFu)
#define HEAD  (dark ? 0x00262628u : 0x00F4F4F2u)
#define LINE  (dark ? 0x003A3A3Cu : 0x00DDDDDAu)
#define INK   (dark ? 0x00F5F5F7u : 0x001C1C1Eu)
#define HINT  (dark ? 0x00AEAEB2u : 0x005F6368u)
#define PICK  (dark ? 0x00263A52u : 0x00DDEBF8u)
#define BAR 32
#define ROW 24
#define GUTTER 36
#define COL 92
#define FILE_NAME "SHEET.CSV"
#define CSV_MAX (SH_ROWS * SH_COLS * (2 * SH_LEN + 3))

static struct jt_window_info win JT_DATA;
static struct sheet sheet;   /* in the zeroed pool, which the linker holds to its size */
static char csv[CSV_MAX];
static char typed[SH_LEN];
static int locked JT_DATA;   /* the file holds more than the grid: look, never write */
static int row JT_DATA, col JT_DATA, top JT_DATA, left JT_DATA, typing JT_DATA, len JT_DATA, unsaved JT_DATA;

static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void text(int face, int x, int y, int room, unsigned c, const char *s, int right) {   /* cut to the room; numbers sit right */
    char l[SH_LEN + 24]; int n = 0; while (s[n] && n < (int)sizeof l - 1) { l[n] = s[n]; n++; } l[n] = 0;
    while (n && jt_text_width(face, l) > room) l[--n] = 0;
    jt_text_draw(&win, face, right ? x + room - jt_text_width(face, l) : x, y, c, l);
}
static int rows(void) { int n = ((int)win.height - BAR - ROW) / ROW; return n < 1 ? 1 : n; }
static int cols(void) { int n = ((int)win.width - GUTTER) / COL; return n < 1 ? 1 : n > SH_COLS ? SH_COLS : n; }
static int wide(void) { return ((int)win.width - GUTTER) / cols(); }   /* a column: the ones that fit share the whole width */
static void draw(void) {
    int W = (int)win.width, H = (int)win.height, w = wide(); dark = jt_dark();
    if (row < top) top = row;
    if (row >= top + rows()) top = row - rows() + 1;
    if (col < left) left = col;
    if (col >= left + cols()) left = col - cols() + 1;
    rect(0, 0, W, H, BG); rect(0, BAR, W, ROW, HEAD); rect(0, BAR, GUTTER, H - BAR, HEAD);
    char at[4] = {(char)('A' + col), 0, 0, 0}; int r = row + 1;
    if (r > 9) { at[1] = (char)('0' + r / 10); at[2] = (char)('0' + r % 10); } else at[1] = (char)('0' + r);
    text(JT_FACE_BOLD, 10, 8, 40, INK, at, 0);
    text(JT_FACE_BODY, 56, 8, W - (locked ? 300 : 76), INK, typing ? typed : sheet.cell[row][col], 0);
    if (locked) text(JT_FACE_BODY, W - 236, 8, 220, HINT, "Read only: too big to save", 1);
    if (typing) rect(57 + jt_text_width(JT_FACE_BODY, typed), 6, 2, 20, jt_accent());
    for (int j = 0; j < cols() && left + j < SH_COLS; j++) {
        char h[2] = {(char)('A' + left + j), 0};
        text(JT_FACE_BOLD, GUTTER + j * w + w / 2 - 5, BAR + 4, w / 2, HINT, h, 0);
        rect(GUTTER + j * w, BAR, 1, H - BAR, LINE);
    }
    for (int i = 0; i < rows() && top + i < SH_ROWS; i++) {
        int y = BAR + ROW + i * ROW, n = top + i + 1; char num[3] = {(char)('0' + n / 10), (char)('0' + n % 10), 0};
        rect(0, y, W, 1, LINE);
        text(JT_FACE_BODY, 6, y + 4, GUTTER - 12, HINT, n > 9 ? num : num + 1, 1);
        for (int j = 0; j < cols() && left + j < SH_COLS; j++) {
            int x = GUTTER + j * w, c = left + j; char shown[SH_LEN];
            if (top + i == row && c == col) { rect(x + 1, y + 1, w - 1, ROW - 1, PICK); }
            int number = sh_show(&sheet, top + i, c, shown);
            if (number && jt_text_width(JT_FACE_BODY, shown) > w - 12) { shown[0] = shown[1] = shown[2] = shown[3] = '#'; shown[4] = 0; }   /* cut short it would be another number */
            int edit = typing && top + i == row && c == col;   /* what is being typed shows in its cell too */
            text(JT_FACE_BODY, x + 6, y + 4, w - 12, !edit && shown[0] == '#' ? 0x00C0392Bu : INK, edit ? typed : shown, !edit && number);
        }
    }
}
static void say_cell(void) {   /* the check reads these */
    char shown[SH_LEN], l[64] = "sheets: "; int n = 8; sh_show(&sheet, row, col, shown);
    l[n++] = (char)('A' + col); if (row + 1 > 9) l[n++] = (char)('0' + (row + 1) / 10); l[n++] = (char)('0' + (row + 1) % 10); l[n++] = '=';
    for (int i = 0; shown[i]; i++) l[n++] = shown[i];
    l[n++] = '\n'; jt_write(1, l, (unsigned)n);
}
static void save(void) {
    if (!unsaved || locked) return;
    int n = sh_save(&sheet, csv, CSV_MAX), fd = jt_open(FILE_NAME, JT_O_WRONLY | JT_O_CREAT | JT_O_TRUNC);
    if (fd < 0) { jt_write(1, "sheets: not saved\n", 18); return; }
    int done = 0, k;
    while (done < n && (k = jt_write(fd, csv + done, (unsigned)(n - done))) > 0) done += k;
    int ok = done == n; jt_close(fd);
    if (ok) unsaved = 0;
    jt_write(1, ok ? "sheets: saved\n" : "sheets: not saved\n", ok ? 14 : 18);
}
static void keep(void) {   /* what was typed goes into the cell, and onto the card at once */
    if (!typing) return;
    typed[len] = 0; sh_set(&sheet, row, col, typed);
    typing = 0; unsaved = 1; say_cell(); save();
}
static void move(int dr, int dc) {
    keep();
    if (row + dr >= 0 && row + dr < SH_ROWS) row += dr;
    if (col + dc >= 0 && col + dc < SH_COLS) col += dc;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "sheets: no window\n", 18); jt_exit(1); }
    int fd = jt_open(FILE_NAME, JT_O_RDONLY), n = 0, k = 0;
    if (fd >= 0) { while (n < CSV_MAX && (k = jt_read(fd, csv + n, (unsigned)(CSV_MAX - n))) > 0) n += k; jt_close(fd); }
    locked = (fd < 0 && fd != -2) || !sh_load(&sheet, csv, n) || k < 0 || n == CSV_MAX;   /* -2, ENOENT: only a missing file is a blank sheet */
    if (locked) jt_write(1, "sheets: read only\n", 18);
    jt_write(1, "sheets: open\n", 13); draw();
    unsigned flags = JT_POLL_PRESENT;
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags);
        if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }
        flags = 0;
        if (r == -11) { if (jt_dark() != dark) { draw(); flags = JT_POLL_PRESENT; continue; } jt_sched_yield(); continue; }
        if (r != 1) break;
        int k = ev.kind == JT_EV_KEY ? ev.a : 0;
        if (ev.kind == JT_EV_CLICK) {
            if (jt_click_out(&ev, &win)) break;
            int c = left + (ev.a - GUTTER) / wide(), i = top + (ev.b - BAR - ROW) / ROW;
            if (ev.a < GUTTER || ev.b < BAR + ROW || c >= SH_COLS || i >= SH_ROWS) continue;
            keep(); row = i; col = c; say_cell();
        } else if (ev.kind == JT_EV_WHEEL) { keep(); row += ev.a > 0 ? -3 : 3; row = row < 0 ? 0 : row >= SH_ROWS ? SH_ROWS - 1 : row; }
        else if (k == JT_KEY_ESC) { if (!typing) break; typing = 0; }
        else if (locked && (k == JT_KEY_DELETE || k == 8 || (k >= 32 && k <= 126))) continue;
        else if (k == JT_KEY_ENTER) move(1, 0);
        else if (k == '\t') move(0, 1);
        else if (k == JT_KEY_UP) move(-1, 0);
        else if (k == JT_KEY_DOWN) move(1, 0);
        else if (k == JT_KEY_LEFT) move(0, -1);
        else if (k == JT_KEY_RIGHT) move(0, 1);
        else if (k == JT_KEY_DELETE || (k == 8 && !typing)) { typing = 0; if (sheet.cell[row][col][0]) { sh_set(&sheet, row, col, ""); unsaved = 1; save(); } }
        else if (k == 8) { if (len) typed[--len] = 0; }
        else if (k == JT_KEY_SAVE) { keep(); save(); }
        else if (k >= 32 && k <= 126) { if (!typing) { typing = 1; len = 0; } if (len < SH_LEN - 1) typed[len++] = (char)k; typed[len] = 0; }
        else continue;
        draw(); flags = JT_POLL_PRESENT;
    }
    keep(); save();
    jt_write(1, "sheets: closed\n", 15);
    jt_exit(0);
}
