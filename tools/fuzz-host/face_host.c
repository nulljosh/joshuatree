/* Samantha's lips and lids on the host (30.18.0): arch/arm64/face_warp.h on her real portrait (face_art.h, opened by the real
   drivers/jpeg.c), under ASan and UBSan. Run by tools/checks/face-host-check.sh. FACE_OUT=file also writes the poses as raw RGB. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../drivers/jpeg.h"
#include "../../arch/arm64/face_art.h"
#include "../../arch/arm64/face_warp.h"
#define N FW_N
static unsigned char *her, now[N * N * 3];
static int bad;
static void check(const char *what, int ok, int got) { printf("  %s: %s (%d)\n", ok ? "ok" : "FAIL", what, got); if (!ok) bad = 1; }
static int lum(const unsigned char *p, int x, int y) { p += (y * N + x) * 3; return (p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8; }
static int differ(int x0, int y0, int x1, int y1, int inside) {   /* pixels not as in her portrait, inside this box or outside it */
    int n = 0;
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) if ((x >= x0 && x < x1 && y >= y0 && y < y1) == inside) n += memcmp(her + (y * N + x) * 3, now + (y * N + x) * 3, 3) != 0;
    return n;
}
static void pose(int open, int wide, int shut) { memcpy(now, her, sizeof now); face_mouth_to(her, now, open, wide); face_lids_to(her, now, shut); }
/* how far the lower lip came down: where a strip of it, by its texture, now matches best; *off is what is left over there */
static int fell(int x, int *off) {
    int best = 0, least = 1 << 30;
    for (int d = 0; d <= 34; d++) { int e = 0; for (int y = 438; y < 452; y++) for (int i = x - 6; i <= x + 6; i++) e += abs(lum(her, i, y) - lum(now, i, y + d)); if (e < least) { least = e; best = d; } }
    *off = least / (14 * 13); return best;
}
static int corner(int left) {   /* the dark corner of her mouth: its column */
    int best = 0, least = 1 << 30;
    for (int x = left ? 300 : 418; x < (left ? 350 : 466); x++) { int v = 0; for (int y = 414; y < 432; y++) if (y >= 414) { int l = lum(now, x, y); if (!v || l < v) v = l; } if (v < least) { least = v; best = x; } }
    return best;
}
int main(void) {
    unsigned w, h, ch;
    if (jpeg_decode(face_idle_jpg, FACE_IDLE_LEN, &her, &w, &h, &ch) || w != N || h != N || ch != 3) { puts("FAIL: her portrait does not open"); return 1; }
    pose(0, 0, 0); check("at rest she is her portrait, to the pixel", !differ(0, 0, N, N, 1), differ(0, 0, N, N, 1));
    int last = -1, off, ok = 1, d = 0, most = 0;
    for (int open = 0; open <= 100; open += 20) { pose(open, 0, 0); d = fell(382, &off); if (d <= last && open) ok = 0; if (off > most) most = off; last = d; }
    check("the lower lip comes down further the wider she opens", ok && d >= 16, d);
    check("and it is the same lip, not a second one faded in", most <= 6, most);
    pose(100, 0, 0); int teeth = lum(now, 384, 433), dark = lum(now, 384, 446);
    check("her teeth show under the upper lip", teeth > 100, teeth); check("with the dark under them", dark < 60, dark);
    for (int i = 0; i < 4; i++) {
        static const int at[4][3] = {{100, 0, 0}, {60, 100, 0}, {40, -100, 0}, {0, 0, 100}};
        pose(at[i][0], at[i][1], at[i][2]); int out = i < 3 ? differ(FW_MX, FW_MY, FW_MX + FW_MW, FW_MY + FW_MH, 0) : differ(FW_EX, FW_EY, FW_EX + FW_EW, FW_EY + FW_EH, 0);
        check(i < 3 ? "nothing outside the part that is repainted moves" : "nor does a blink reach past her eyes", !out, out);
        /* the rim of that part is as it was, so there is no seam round it */
        int x0 = i < 3 ? FW_MX : FW_EX, y0 = i < 3 ? FW_MY : FW_EY, x1 = x0 + (i < 3 ? FW_MW : FW_EW) - 1, y1 = y0 + (i < 3 ? FW_MH : FW_EH) - 1, seam = 0;
        for (int x = x0; x <= x1; x++) { seam += abs(lum(her, x, y0) - lum(now, x, y0)) > 2; seam += abs(lum(her, x, y1) - lum(now, x, y1)) > 2; }
        for (int y = y0; y <= y1; y++) { seam += abs(lum(her, x0, y) - lum(now, x0, y)) > 2; seam += abs(lum(her, x1, y) - lum(now, x1, y)) > 2; }
        check("and there is no seam", !seam, seam);
    }
    pose(0, 0, 0); int rest = corner(0) - corner(1); pose(0, 100, 0); int ee = corner(0) - corner(1); pose(0, -100, 0); int oo = corner(0) - corner(1);
    check("an ee is wider than she is at rest", ee >= rest + 6, ee - rest); check("an oo is narrower", oo <= rest - 10, oo - rest);
    pose(0, 0, 100); int white = 0; for (int y = 262; y < 286; y++) for (int x = 300; x < 340; x++) white += lum(now, x, y) > 175; int pupil = lum(now, 313, 270), was = lum(her, 313, 270);
    check("shut, her lid is over the pupil", pupil > was + 40, pupil - was); check("and over the white of her eye", white < 12, white);
    int wide, a = fw_letter('a', &wide); check("an a opens her mouth", a >= 80, a); check("an m shuts it", !fw_letter('M', &wide), wide);
    fw_letter('o', &wide); check("an o is round", wide < -40, wide); fw_letter('E', &wide); check("an e is wide", wide > 40, wide); check("a space is quiet", !fw_letter(' ', &wide) && !wide, wide);
    srand(3); for (int i = 0; i < 150; i++) pose(rand() % 140 - 20, rand() % 260 - 130, rand() % 140 - 20);   /* past the ends too */
    puts("  ok: 150 random poses, none out of bounds");
    const char *out = getenv("FACE_OUT");
    if (out) { FILE *f = fopen(out, "wb"); static const int p[9][3] = {{0, 0, 0}, {20, 15, 0}, {50, 85, 0}, {90, 15, 0}, {62, 70, 45}, {0, 0, 100}, {78, -70, 0}, {44, -100, 0}, {7, 0, 40}}; for (int i = 0; f && i < 9; i++) { pose(p[i][0], p[i][1], p[i][2]); fwrite(now, 1, sizeof now, f); } if (f) fclose(f); }
    puts(bad ? "FAIL: her face" : "PASS: her lips part, her jaw drops, she blinks, and the rest of her is untouched"); return bad;
}
