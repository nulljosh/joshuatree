/* The reference workbook: what a known spreadsheet computes for the same cells, to four decimals. */
#include <stdio.h>
#include <string.h>
#include "sheets_calc.h"
static struct sheet s;
int main(void) {
    static const char book[] =
        "Item,Qty,Price,Total\n"
        "\"Tent, two person\",1,189.99,=B2*C2\n"
        "Stove,2,45.5,=B3*C3\n"
        "Fuel,6,7.25,=B4*C4\n"
        "Sum,,,=SUM(D2:D4)\n"
        "Tax,,0.12,=D5*C6\n"
        "Due,,,=D5+D6\n"
        "Share,3,,=D7/B8\n"
        "Stats,=COUNT(D2:D4),=MIN(D2:D4),=MAX(D2:D4),=average(D2:D4)\n"
        "Order,=2+3*4,=(2+3)*4,=-B4+1,\"=sum(B2:B4, 10)\"\n"
        "Bad,=1/0,=A11+,=D11,=E11,=SUM(Z1)\n"
        "Big,=99999999*99999999\n"
        "Round,=1/3*3,=2/3,=0.1+0.2,=-1/8,=1000000*1000000,=100/1234.5\n";
    static const char *want[][3] = {{"D2", "189.99"}, {"D3", "91"}, {"D4", "43.5"}, {"D5", "324.49"}, {"D6", "38.9388"}, {"D7", "363.4288"},
        {"D8", "121.1429"}, {"B9", "3"}, {"C9", "43.5"}, {"D9", "189.99"}, {"E9", "108.1633"}, {"B10", "14"}, {"C10", "20"}, {"D10", "-5"}, {"E10", "19"},
        {"B11", "#DIV/0"}, {"C11", "#ERR"}, {"D11", "#LOOP"}, {"F11", "#ERR"}, {"B12", "#BIG"}, {"A2", "Tent, two person"},
        {"B13", "1"}, {"C13", "0.6667"}, {"D13", "0.3"}, {"E13", "-0.125"}, {"F13", "1000000000000"}, {"G13", "0.081"}};
    int fails = 0; char got[SH_LEN], out[2048];
    sh_load(&s, book, (int)strlen(book));
    for (unsigned i = 0; i < sizeof want / sizeof *want; i++) {
        const char *p = want[i][0]; int r, c; sh_ref(&p, &r, &c); sh_show(&s, r, c, got);
        /* 363.4288 / 3 = 121.14293..., shown to four places */
        if (strcmp(got, want[i][1])) { printf("  FAIL: %s is %s, not %s\n", want[i][0], got, want[i][1]); fails++; }
    }
    int n = sh_save(&s, out, sizeof out); out[n] = 0;
    if (strcmp(out, book)) { printf("  FAIL: saved CSV differs:\n%s", out); fails++; }
    /* A column that leans on the one above, down all 40 rows: a running total, Fibonacci, and a chain that runs upwards. */
    for (int r = 0; r < SH_ROWS; r++) {
        char f[SH_LEN];
        if (r) snprintf(f, sizeof f, "=A%d+1", r); else strcpy(f, "1");
        sh_set(&s, r, 0, f);
        if (r > 1) snprintf(f, sizeof f, "=B%d+B%d", r - 1, r); else strcpy(f, "1");
        sh_set(&s, r, 1, f);
        if (r < SH_ROWS - 1) snprintf(f, sizeof f, "=C%d", r + 2); else strcpy(f, "5");
        sh_set(&s, r, 2, f);
    }
    sh_show(&s, SH_ROWS - 1, 0, got); if (strcmp(got, "40")) { printf("  FAIL: a running total of 40 rows is %s\n", got); fails++; }
    sh_show(&s, SH_ROWS - 1, 1, got); if (strcmp(got, "102334155")) { printf("  FAIL: Fibonacci's 40th is %s\n", got); fails++; }
    sh_show(&s, 0, 2, got); if (strcmp(got, "5")) { printf("  FAIL: a chain read from the top is %s\n", got); fails++; }
    sh_set(&s, 0, 0, "=A40"); sh_show(&s, SH_ROWS - 1, 0, got); if (strcmp(got, "#LOOP")) { printf("  FAIL: a ring of 40 cells is %s\n", got); fails++; }
    /* Brackets and minus signs: eight deep is a sum, nine is refused. */
    sh_set(&s, 0, 0, "=((((((((1))))))))"); sh_show(&s, 0, 0, got); if (strcmp(got, "1")) { printf("  FAIL: eight brackets is %s\n", got); fails++; }
    sh_set(&s, 0, 0, "=(((((((((1)))))))))"); sh_show(&s, 0, 0, got); if (strcmp(got, "#ERR")) { printf("  FAIL: nine brackets is %s\n", got); fails++; }
    sh_set(&s, 0, 0, "=--------1"); sh_show(&s, 0, 0, got); if (strcmp(got, "1")) { printf("  FAIL: eight minus signs is %s\n", got); fails++; }
    if (sh_load(&s, "a\0b\n", 4) != 0) { printf("  FAIL: a file with a zero byte would be cut\n"); fails++; }
    /* One cell that names another: a word is refused, an empty cell is 0, and a sum still passes over words. */
    sh_load(&s, "Tent,,=A1,=B1,=SUM(A1:B1),=A1*2\n", 31);
    static const char *const named[] = {"#ERR", "0", "0", "#ERR"};
    for (int i = 0; i < 4; i++) { sh_show(&s, 0, 2 + i, got); if (strcmp(got, named[i])) { printf("  FAIL: naming case %d is %s\n", i, got); fails++; } }
    /* A file the grid cannot hold is said to be so, or saving would cut it. */
    static const struct { const char *t; int whole; } files[] = {{"a,b,c,d,e,f,g,h\n", 1}, {"a,,,,,,,,,,,,\n\n\n", 1}, {"a,b,c,d,e,f,g,h,i\n", 0},
        {"123456789012345678901234567890123456789\n", 1}, {"1234567890123456789012345678901234567890\n", 0}};
    for (unsigned i = 0; i < sizeof files / sizeof *files; i++)
        if (sh_load(&s, files[i].t, (int)strlen(files[i].t)) != files[i].whole) { printf("  FAIL: file %u: whole should be %d\n", i, files[i].whole); fails++; }
    static char rows[200]; for (int i = 0; i < 82; i += 2) { rows[i] = '1'; rows[i + 1] = '\n'; }
    if (sh_load(&s, rows, 80) != 1 || sh_load(&s, rows, 82) != 0) { printf("  FAIL: the 41st row is not noticed\n"); fails++; }
    printf(fails ? "FAIL: %d of the Sheets sums\n" : "PASS: Sheets computes the reference workbook and saves the same CSV\n", fails);
    return fails != 0;
}
