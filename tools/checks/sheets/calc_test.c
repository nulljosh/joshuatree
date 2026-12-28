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
        "Stats,=COUNT(D2:D4),=MIN(D2:D4),=MAX(D2:D4),=AVG(D2:D4)\n"
        "Order,=2+3*4,=(2+3)*4,=-B4+1,\"=sum(B2:B4, 10)\"\n"
        "Bad,=1/0,=A11+,=D11,=E11,=SUM(Z1)\n"
        "Big,=99999999*99999999\n";
    static const char *want[][3] = {{"D2", "189.99"}, {"D3", "91"}, {"D4", "43.5"}, {"D5", "324.49"}, {"D6", "38.9388"}, {"D7", "363.4288"},
        {"D8", "121.1429"}, {"B9", "3"}, {"C9", "43.5"}, {"D9", "189.99"}, {"E9", "108.1633"}, {"B10", "14"}, {"C10", "20"}, {"D10", "-5"}, {"E10", "19"},
        {"B11", "#DIV/0"}, {"C11", "#ERR"}, {"D11", "#LOOP"}, {"F11", "#ERR"}, {"B12", "#BIG"}, {"A2", "Tent, two person"}};
    int fails = 0; char got[SH_LEN], out[2048];
    sh_load(&s, book, (int)strlen(book));
    for (unsigned i = 0; i < sizeof want / sizeof *want; i++) {
        const char *p = want[i][0]; int r, c; sh_ref(&p, &r, &c); sh_show(&s, r, c, got);
        /* 363.4288 / 3 = 121.14293..., shown to four places */
        if (strcmp(got, want[i][1])) { printf("  FAIL: %s is %s, not %s\n", want[i][0], got, want[i][1]); fails++; }
    }
    int n = sh_save(&s, out, sizeof out); out[n] = 0;
    if (strcmp(out, book)) { printf("  FAIL: saved CSV differs:\n%s", out); fails++; }
    printf(fails ? "FAIL: %d of the Sheets sums\n" : "PASS: Sheets computes the reference workbook and saves the same CSV\n", fails);
    return fails != 0;
}
