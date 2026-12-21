/* Samantha's mouth and eyelids, moved on her own portrait (30.18.0). Joshua: "her lip animation sucks": until now one picture of
   an open mouth was faded in over the closed one, so she had two pairs of lips at once. Here the lips themselves part: the upper
   one lifts a little, the lower one drops and takes the jaw and chin with it, the corners go out for an "ee" and in for an "oo",
   and her teeth, which stay where they are, show between them. Her lids close over her eyes the same way.

   Whole numbers only, no libc: the kernel includes it (console.c) and so does its check (tools/fuzz-host/face_host.c). Places are
   the portrait's own pixels (FACE_PX a side), in 1/256 where a name ends in 8. */
#ifndef FACE_WARP_H
#define FACE_WARP_H
#define FW_N 736
#define FW_MX 262      /* the part the mouth and jaw move in */
#define FW_MY 388
#define FW_MW 240
#define FW_MH 172
#define FW_EX 268      /* the part the lids move in */
#define FW_EY 244
#define FW_EW 244
#define FW_EH 52
#define FW_CX 382      /* the middle of her mouth, and half its width */
#define FW_HW 64
#define FW_NOSE 398    /* the upper lip's lift ends here, */
#define FW_CHIN 500    /* and the jaw's drop fades out from here down to the neck */

/* How far each letter opens her mouth and how wide it is: vowels open, b m p shut, "oo" and w round, "ee" and s wide. */
static int fw_letter(int ch, int *wide) {
    static const signed char open[26] = {90, 0, 24, 18, 62, 7, 24, 40, 50, 26, 26, 18, 0, 20, 78, 0, 26, 24, 14, 18, 44, 7, 26, 24, 46, 14};
    static const signed char side[26] = {15, 0, 20, 20, 70, 0, 10, 0, 85, -40, 10, 20, 0, 20, -70, 0, -80, -45, 55, 25, -100, 0, -100, 20, 80, 55};
    int i = (ch | 32) - 'a';
    *wide = 0;
    if (ch >= '0' && ch <= '9') { *wide = ch & 1 ? 50 : -30; return 30 + (ch - '0') * 5; }
    if (i < 0 || i > 25) return 0;
    *wide = side[i]; return open[i];
}
static int fw_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int fw_ease(int v, int lo, int hi) {   /* 0 to 256, smooth at both ends, as v goes from lo to hi */
    int t = fw_clamp((v - lo) * 256 / (hi - lo), 0, 256); return t * t / 256 * (768 - 2 * t) / 256;
}
static int fw_curve8(const short (*p)[2], int n, int x) {   /* the height, in 1/256, of a line through p at column x */
    if (x <= p[0][0]) return p[0][1] * 16;
    for (int i = 1; i < n; i++) if (x <= p[i][0]) return (p[i - 1][1] + (p[i][1] - p[i - 1][1]) * (x - p[i - 1][0]) / (p[i][0] - p[i - 1][0])) * 16;
    return p[n - 1][1] * 16;
}
/* where her lips meet, and the edges of her lids, read off the portrait: a column, and a height in 1/16 of a pixel */
static const short fw_lips[][2] = {{318, 6704}, {326, 6736}, {336, 6792}, {348, 6846}, {360, 6884}, {374, 6904}, {386, 6912}, {400, 6908}, {414, 6896}, {426, 6864}, {436, 6832}, {447, 6796}};
static const short fw_lid_l[][2] = {{280, 4304}, {288, 4256}, {298, 4192}, {310, 4152}, {320, 4168}, {330, 4240}, {340, 4376}, {350, 4552}};
static const short fw_low_l[][2] = {{280, 4320}, {290, 4400}, {300, 4488}, {312, 4552}, {326, 4560}, {338, 4560}, {350, 4568}};
static const short fw_lid_r[][2] = {{430, 4552}, {438, 4464}, {448, 4352}, {458, 4272}, {468, 4256}, {480, 4296}, {490, 4368}, {502, 4456}};
static const short fw_low_r[][2] = {{430, 4568}, {440, 4600}, {452, 4632}, {466, 4656}, {480, 4600}, {490, 4544}, {502, 4472}};

static void fw_pick(const unsigned char *src, int x8, int y8, int c[3]) {   /* the portrait's colour between its pixels */
    int x = fw_clamp(x8 >> 8, 0, FW_N - 2), y = fw_clamp(y8 >> 8, 0, FW_N - 2), fx = x8 & 255, fy = y8 & 255;
    const unsigned char *p = src + (y * FW_N + x) * 3, *q = p + FW_N * 3;
    for (int k = 0; k < 3; k++) c[k] = ((p[k] * (256 - fx) + p[k + 3] * fx) * (256 - fy) + (q[k] * (256 - fx) + q[k + 3] * fx) * fy) >> 16;
}
static int fw_at(const short *t, int u8) { int i = fw_clamp((u8 >> 8) - FW_MX, 0, FW_MW - 2); return (t[i] * (256 - (u8 & 255)) + t[i + 1] * (u8 & 255)) >> 8; }

/* What is behind her lips at column u, height y (1/256): her upper teeth, fixed to her head, then the dark, then her tongue on the jaw. */
static void fw_inside(int u8, int y8, int lip8, int top8, int low8, int round, int c[3]) {
    static const unsigned char seam[5] = {0, 10, 19, 26, 32};   /* where one tooth ends, out from the middle */
    int d = (u8 >> 8) - FW_CX - 2, a = d < 0 ? -d : d, dark[3] = {70, 29, 23};
    int edge8 = lip8 + 256 * 7 - a * a * 2 - (a > 10 && a < 19 ? 160 : 0);          /* the teeth's lower edge: an arc, the ones by the middle a little shorter */
    int tooth = fw_ease(edge8 - y8, -330, 330) * (256 - fw_ease(a, 20, 58)) / 256 * (256 - round * 150 / 100) / 256;
    int tongue = fw_ease(y8 - (low8 - 256 * 9), 0, 256 * 10) * (256 - fw_ease(a, 14, 34)) / 256 * fw_clamp((low8 - top8 - 256 * 11) / 20, 0, 200) / 256;
    int lit = 176 + fw_clamp(d + 40, 0, 80) * 60 / 80, shade = 92 + 164 * fw_clamp(y8 - top8, 0, 1300) / 1300;   /* the light is from her left; her lip shades them */
    for (int i = 0; i < 5; i++) { int off = (u8 < (FW_CX + 2) << 8 ? ((FW_CX + 2) << 8) - u8 : u8 - ((FW_CX + 2) << 8)) - seam[i] * 256; if (off < 0) off = -off; if (off < 200) lit -= (200 - off) / 14; }
    static const unsigned char enamel[3] = {236, 204, 174}, flesh[3] = {158, 80, 62};
    for (int k = 0; k < 3; k++) {
        int v = dark[k] + (flesh[k] - dark[k]) * tongue / 256, e = dark[k] + (enamel[k] * lit / 238 - dark[k]) * shade / 256;
        c[k] = v + (e - v) * tooth / 256;
    }
}

/* Her mouth, open 0 to 100 and wide -100 (oo) to 100 (ee), drawn from src into dst: both are whole portraits. */
static void face_mouth_to(const unsigned char *src, unsigned char *dst, int open, int wide) {
    static short lip[FW_MW], top[FW_MW], low[FW_MW], from[FW_MW][FW_MH];   /* by column: where the lips meet, their edges now, and for each height below them the height it came from (1/32) */
    open = fw_clamp(open, 0, 100); wide = fw_clamp(wide, -100, 100);
    int round = wide < 0 ? -wide : 0, half = FW_HW * (62 + open * 26 / 100) / 100, gap8 = open * 256 * (26 - round * 5 / 100) / 100;
    for (int i = 0; i < FW_MW; i++) {
        int x = FW_MX + i, d = x - FW_CX, a = d < 0 ? -d : d, l8 = fw_curve8(fw_lips, 12, x);
        int s = a >= half ? 0 : 256 - a * a * 256 / (half * half);          /* an almond; rounder for an "oo" */
        s += (256 - (256 - s) * (256 - s) / 256 - s) * (40 + round) / 200;
        int g8 = gap8 * s / 256, jaw8 = gap8 * 74 / 100 * (256 - fw_ease(a, 34, 108)) / 256, down8 = g8 * 84 / 100, prev = l8 + down8, y = FW_MY;
        lip[i] = (short)(l8 / 8); top[i] = (short)((l8 - g8 * 16 / 100) / 8); low[i] = (short)(prev / 8);
        for (; y < FW_MY + FW_MH && y * 256 <= prev; y++) from[i][y - FW_MY] = (short)(l8 / 8);
        for (int k = 1; y < FW_MY + FW_MH && k < 400; k++) {   /* down the column half a pixel at a time: where each one goes */
            int s8 = l8 + k * 128, t = fw_ease(s8 - l8, 0, 36 * 256), drop = down8 + (jaw8 - down8) * t / 256, to;
            drop = drop * (256 - fw_ease(s8, FW_CHIN * 256, (FW_MY + FW_MH - 1) * 256)) / 256; to = s8 + drop;
            if (to <= prev) continue;
            for (; y < FW_MY + FW_MH && y * 256 <= to; y++) from[i][y - FW_MY] = (short)((s8 - 128 * (to - y * 256) / (to - prev)) / 8);
            prev = to;
        }
        for (; y < FW_MY + FW_MH; y++) from[i][y - FW_MY] = (short)(y * 32);
    }
    for (int j = 0; j < FW_MH; j++) for (int i = 0; i < FW_MW; i++) {
        int x = FW_MX + i, y = FW_MY + j, y8 = y * 256, d = x - FW_CX, a = d < 0 ? -d : d, c[3];
        int near = (256 - fw_ease(a, 40, 118)) * fw_ease(y, FW_MY, 420) / 256 * (256 - fw_ease(y, 450, 545)) / 256;
        int u8 = x * 256 - (wide > 0 ? d * wide * 9 / 100 : d * wide * 17 / 100) * near / 100;   /* the corners out, or in */
        int l8 = fw_at(lip, u8) * 8, t8 = fw_at(top, u8) * 8, b8 = fw_at(low, u8) * 8;
        if (y8 * 2 < t8 + b8) {
            int n8 = FW_NOSE * 256, s8 = y8 <= n8 ? y8 : n8 + (int)((long)(y8 - n8) * (l8 - n8) / (t8 - n8 > 256 ? t8 - n8 : 256));
            fw_pick(src, u8, s8 > l8 ? l8 : s8, c);
        } else {
            int k = fw_clamp((u8 >> 8) - FW_MX, 0, FW_MW - 2), f = u8 & 255;
            fw_pick(src, u8, ((from[k][j] * (256 - f) + from[k + 1][j] * f) >> 8) * 8, c);
        }
        int in = y8 - t8 < b8 - y8 ? y8 - t8 : b8 - y8, cover = b8 - t8 < 160 ? 0 : fw_ease(in, -150, 230);
        if (cover) { int q[3]; fw_inside(u8, y8, l8, t8, b8, round, q); for (int k = 0; k < 3; k++) c[k] += (q[k] - c[k]) * cover / 256; }
        unsigned char *o = dst + (y * FW_N + x) * 3; for (int k = 0; k < 3; k++) o[k] = (unsigned char)fw_clamp(c[k], 0, 255);
    }
}

static void fw_lid(const unsigned char *src, unsigned char *dst, const short (*up)[2], int nu, const short (*lo)[2], int nl, int right, int shut) {   /* right: the last clean column of the cheek under this eye, before the glass shines */
    for (int x = up[0][0]; x <= up[nu - 1][0]; x++) {
        int e8 = fw_curve8(up, nu, x), b8 = fw_curve8(lo, nl, x), now8 = e8 + (b8 - e8) * shut / 100, crease8 = e8 - 11 * 256, lash8 = 5 * 256;
        if (now8 - e8 < 64) continue;
        for (int y = crease8 / 256 + 1; y * 256 <= now8 + 256; y++) {   /* the lashes ride on the edge as they are; the lid over them is skin, and hers is the cheek's under the same lens, a shade darker */
            int y8 = y * 256, c[3], q[3], under = fw_clamp(now8 + 128 - y8, 0, 256) * fw_ease(x, up[0][0], up[0][0] + 14) / 256 * (256 - fw_ease(x, up[nu - 1][0] - 10, up[nu - 1][0])) / 256, lash = fw_ease(y8 - (now8 - lash8), 0, 700), fold = fw_ease(y8 - crease8, 256, 256 * 6);
            fw_pick(src, x * 256, y8 - (now8 - e8) > e8 ? e8 : y8 - (now8 - e8) < crease8 ? crease8 : y8 - (now8 - e8), q);
            fw_pick(src, (x < right ? x : right) * 256, y8 + 44 * 256, c);
            unsigned char *o = dst + (y * FW_N + x) * 3;
            for (int k = 0; k < 3; k++) { int v = c[k] * (212 + 24 * fw_clamp(y8 - crease8, 0, 4096) / 4096 - 8 * k) / 256; v = o[k] + (v - o[k]) * fold / 256; v += (q[k] - v) * lash / 256; o[k] = (unsigned char)(o[k] + (v - o[k]) * under / 256); }
        }
    }
}
/* Her eyes, shut 0 to 100, drawn from src into dst. */
static void face_lids_to(const unsigned char *src, unsigned char *dst, int shut) {
    for (int y = FW_EY; y < FW_EY + FW_EH; y++) for (int i = (y * FW_N + FW_EX) * 3; i < (y * FW_N + FW_EX + FW_EW) * 3; i++) dst[i] = src[i];
    fw_lid(src, dst, fw_lid_l, 8, fw_low_l, 7, 344, fw_clamp(shut, 0, 100)); fw_lid(src, dst, fw_lid_r, 8, fw_low_r, 7, 480, fw_clamp(shut, 0, 100));
}
#endif
