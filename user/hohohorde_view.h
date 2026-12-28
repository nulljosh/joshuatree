/* Ho Ho Horde, the drawing: nulljosh/hohohorde at 1d3edfa. Made by its tools/jt.sh: change the game there, never here. */
/* draw.h: the picture. It reads the game and never changes it.
 *
 * Every pixel is one byte: 0-31 a palette colour as it is, 32-63 the same at night, 64-95 the ground (four levels of
 * lamp light, eight steps each), 96-127 colours in lamp light. Add 128 for the same thing dimmed, behind a menu.
 */

static u8 PIX[HH_MAXW * HH_MAXH] HH_DATA;
static u8 LIT[HH_MAXW * HH_MAXH] HH_DATA;
static u32 OUT[HH_MAXW * HH_MAXH] HH_DATA;
static u8 SNOW[128][128] HH_DATA, STONE[128][128] HH_DATA;
static struct prop PROP[MAXPROP] HH_DATA;
static int nprop HH_DATA, town_made HH_DATA;
static short row_at[HH_MAXH + 100] HH_DATA;
struct item_y { short next, x, y, what, i; };
static struct item_y ROWS[MAXE + MAXPROP + 64] HH_DATA;
static int nrows HH_DATA;
static const u8 BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
enum { D_RAW = 0, D_NIGHT = 32, D_WARM = 96 };
enum { O_ENEMY, O_HOUSE, O_PROP, O_PAL, O_HERO, O_CLOCK, O_TASK };

/* --- Colours --- */

static u32 mix(u32 a, u32 b, int t) {
    int r = (int)(a >> 16 & 255), g = (int)(a >> 8 & 255), bl = (int)(a & 255);
    r += ((int)(b >> 16 & 255) - r) * t / 256; g += ((int)(b >> 8 & 255) - g) * t / 256; bl += ((int)(b & 255) - bl) * t / 256;
    return (u32)r << 16 | (u32)g << 8 | (u32)bl;
}
/* The snow through the night: blue hour, evening, late, midnight, and the morning after. */
static const u32 NIGHT[5][5] = {
    {0x26356f, 0x31478a, 0x3f5ba6, 0x5b7bc4, 0x9db4e8},
    {0x182656, 0x203470, 0x2b4789, 0x3f62a8, 0x6a8fd0},
    {0x101c44, 0x162a5c, 0x1f3c74, 0x305592, 0x5480b8},
    {0x0a1632, 0x0f2347, 0x17355c, 0x26567c, 0x4588a6},
    {0x5a74b8, 0x86a0d8, 0xb0c6ee, 0xd3e2fb, 0xffe9d6},
};
static const u32 WARM[5] = {0x6a4350, 0x97604e, 0xcc8f5a, 0xf0c078, 0xffe6b0};
static const short LEVEL[4] = {0, 96, 176, 236};
static u32 LUT[256] HH_DATA;

static void palette(void) {
    int at, k, dawn = G.scene == HH_DAWN || (G.scene == HH_PLAY && G.boss_state == B_DEAD && G.end_t), title = G.scene == HH_TITLE || G.scene == HH_PICK;
    u32 ramp[8], shade;
    at = title ? 200 : imin(767, G.t / (MIDNIGHT / 768)); k = at & 255;
    for (int i = 0; i < 5; i++) {
        ramp[i] = mix(NIGHT[at >> 8][i], NIGHT[(at >> 8) + 1][i], k);
        if (dawn) ramp[i] = mix(NIGHT[3][i], NIGHT[4][i], G.scene == HH_DAWN ? 256 : imin(256, G.end_t * 3));
    }
    shade = ramp[0];
    ramp[5] = mix(0x7a5040, shade, 110); ramp[6] = mix(0xb04050, shade, 110); ramp[7] = mix(0x0c1024, shade, 30);
    for (int l = 0; l < 4; l++) for (int i = 0; i < 8; i++)
        LUT[64 + l * 8 + i] = mix(ramp[i], i < 5 ? WARM[i] : HH_PAL[C_y], i < 5 ? LEVEL[l] : LEVEL[l] / 5);
    for (int i = 0; i < 32; i++) {
        u32 c = i <= HH_COLOURS ? HH_PAL[i] : 0;
        LUT[i] = c; LUT[32 + i] = mix(c, shade, dawn ? 24 : 62 + at / 24); LUT[96 + i] = mix(c, 0xffc060, 26);
    }
    if (G.scene == HH_PLAY) for (int i = 0; i < 128; i++) {
        if (G.flash) LUT[i] = mix(LUT[i], 0xffe9b0, imin(90, G.flash * 7));
        if (G.dark && i >= 32) LUT[i] = mix(LUT[i], 0x050814, imin(150, G.dark * 4));
        if (G.hurt > 14 && i >= 64 && i < 96) LUT[i] = mix(LUT[i], 0xa02040, (G.hurt - 14) * 5);
        if (G.end_t && G.boss_state != B_DEAD && i >= 32) LUT[i] = mix(LUT[i], 0x050814, imin(200, G.end_t * 3));
    }
    for (int i = 0; i < 128; i++) LUT[128 + i] = mix(LUT[i], 0x0a1028, 150);
    for (int i = 0; i < 256; i++) { u32 c = LUT[i]; LUT[i] = 0xff000000u | (c & 255) << 16 | (c & 0xff00) | c >> 16; }
}

/* --- Marks --- */

static void dot(int x, int y, int c) { if (x >= 0 && y >= 0 && x < G.vw && y < G.vh) PIX[y * G.vw + x] = (u8)c; }
static void box(int x, int y, int w, int h, int c) {
    int x1 = imin(G.vw, x + w), y1 = imin(G.vh, y + h);
    for (int b = imax(0, y); b < y1; b++) for (int a = imax(0, x); a < x1; a++) PIX[b * G.vw + a] = (u8)c;
}
static void circle(int cx, int cy, int r, int c, int thick, int gaps) {
    if (cx + r < 0 || cy + r < 0 || cx - r > G.vw || cy - r > G.vh || r < 1) return;
    for (int t = 0; t < thick && r - t > 0; t++) {
        int x = r - t, y = 0, e = 1 - x;
        while (x >= y) {
            if (!gaps || (y + t) % gaps) {
                dot(cx + x, cy + y, c); dot(cx - x, cy + y, c); dot(cx + x, cy - y, c); dot(cx - x, cy - y, c);
                dot(cx + y, cy + x, c); dot(cx - y, cy + x, c); dot(cx + y, cy - x, c); dot(cx - y, cy - x, c);
            }
            y++;
            if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
        }
    }
}
/* Draws one frame with its left foot corner at x, y. slots recolours the five letters that are not colours. */
static void blit(int f, int x, int y, int flip, int how, const u8 *slots) {
    int w = HH_FRAME[f].w, h = HH_FRAME[f].h;
    const u8 *p = HH_PIX + HH_FRAME[f].off;
    if (x >= G.vw || y >= G.vh || x + w <= 0 || y + h <= 0) return;
    for (int b = imax(0, -y); b < h && y + b < G.vh; b++) {
        u8 *o = PIX + (y + b) * G.vw + x;
        for (int a = imax(0, -x), a1 = imin(w, G.vw - x); a < a1; a++) {
            int c = p[b * w + (flip ? w - 1 - a : a)];
            if (!c) continue;
            if (c > HH_COLOURS) {
                if (!slots) c = C_y; else if ((c = slots[c - C_WALL]) & 128) { o[a] = (u8)(c & 31); continue; }   /* a lit window ignores the night */
            }
            o[a] = (u8)(how == -1 ? C_i : how == -2 ? C_k : c + how);
        }
    }
}
static int frame_of(int s, int n) { return HH_FIRST[s] + n % HH_COUNT[s]; }
static void feet(int s, int n, int x, int y, int flip, int how, const u8 *slots) { int f = frame_of(s, n); blit(f, x - HH_FRAME[f].w / 2, y - HH_FRAME[f].h, flip, how, slots); }
static void mid(int s, int n, int x, int y, int how, const u8 *slots) { int f = frame_of(s, n); blit(f, x - HH_FRAME[f].w / 2, y - HH_FRAME[f].h / 2, 0, how, slots); }
static void ground_art(int s, int x, int y) {
    int f = HH_FIRST[s], w = HH_FRAME[f].w, h = HH_FRAME[f].h;
    const u8 *p = HH_PIX + HH_FRAME[f].off;
    x -= w / 2; y -= h;
    for (int b = 0; b < h; b++) for (int a = 0; a < w; a++) {
        int px = x + a, py = y + b;
        if (!p[b * w + a] || px < 0 || py < 0 || px >= G.vw || py >= G.vh) continue;
        u8 *o = &PIX[py * G.vw + px];
        int l = LIT[py * G.vw + px] >> 6;
        *o = (u8)(64 + l * 8 + p[b * w + a] - 1);
    }
}
static void shadow(int s, int x, int y) {
    int f = HH_FIRST[s], w = HH_FRAME[f].w, h = HH_FRAME[f].h;
    const u8 *p = HH_PIX + HH_FRAME[f].off;
    x -= w / 2; y -= h / 2 + 1;
    for (int b = 0; b < h; b++) for (int a = 0; a < w; a++) {
        int px = x + a, py = y + b;
        if (!p[b * w + a] || px < 0 || py < 0 || px >= G.vw || py >= G.vh) continue;
        u8 *o = &PIX[py * G.vw + px];
        if (*o >= 64 && *o < 96) *o = (u8)((*o & ~7) | imax(0, imin(4, *o & 7) - 2));
    }
}

/* --- Words --- */

static int wide(const char *s) { int w = 0; for (; *s; s++) w += HH_FONT[(*s - 32) & 63][0] + 1; return w ? w - 1 : 0; }
static void words(int x, int y, const char *s, int c) {
    for (; *s; s++) {
        const u8 *g = HH_FONT[(*s - 32) & 63];
        for (int b = 0; b < 7; b++) for (int a = 0; a < g[0]; a++) if (g[1 + b] >> a & 1) dot(x + a, y + b, c);
        x += g[0] + 1;
    }
}
static void inked(int x, int y, const char *s, int c) {
    for (int b = -1; b < 2; b++) for (int a = -1; a < 2; a++) if (a || b) words(x + a, y + b, s, C_k);
    words(x, y, s, c);
}
static void centre(int x, int y, const char *s, int c) { inked(x - wide(s) / 2, y, s, c); }
/* Words broken over lines at spaces. Returns the lines used. */
static int wrapped(int x, int y, int w, const char *s, int c, int ink) {   /* ink: 1 outlined, 0 plain, 2 plain and from the left */
    char line[64]; int n = 0;
    while (*s) {
        int k = 0, cut = 0;
        while (s[k] && k < 62) { line[k] = s[k]; line[k + 1] = 0; if (wide(line) > w) break; k++; if (s[k] == ' ' || !s[k]) cut = k; }
        if (!cut) cut = imax(1, k);
        for (k = 0; k < cut; k++) line[k] = s[k];
        line[cut] = 0;
        if (ink == 1) centre(x, y + n * 10, line, c); else words(ink ? x : x - wide(line) / 2, y + n * 10, line, c);
        n++; s += cut;
        while (*s == ' ') s++;
    }
    return n;
}
static const u16 TINY[10] = {0x7b6f, 0x749a, 0x73e7, 0x79e7, 0x49ed, 0x79cf, 0x7bcf, 0x4927, 0x7bef, 0x79ef};   /* three by five, for how hard you hit */
static void tiny(int x, int y, int n, int c) {
    char t[12]; int k = put_num(t, 0, 12, n);
    x -= k * 2;
    for (int i = 0; i < k; i++, x += 4) for (int b = 0; b < 5; b++) for (int a = 0; a < 3; a++) if (TINY[t[i] - '0'] >> (b * 3 + a) & 1) { dot(x + a + 1, y + b + 1, C_k); dot(x + a, y + b, c); }
}
/* A card: ink, a candy stripe, ink, then a dark face. */
static void panel(int x, int y, int w, int h, int hot) {
    box(x - 1, y - 1, w + 2, h + 2, C_k);
    for (int b = 0; b < h; b++) for (int a = 0; a < w; a++) {
        int in = a >= 3 && b >= 3 && a < w - 3 && b < h - 3, stripe = ((a + b + (hot ? G.tick / 4 : 0)) & 7) < 4;
        if (in) { dot(x + a, y + b, a == 3 || b == 3 || a == w - 4 || b == h - 4 ? C_k : hot ? C_d : C_n); continue; }
        dot(x + a, y + b, hot ? (stripe ? C_y : C_r) : stripe ? C_SS : C_s);
    }
}
static void dim(void) { for (int i = 0, n = G.vw * G.vh; i < n; i++) PIX[i] |= 128; }

/* --- The town, laid out once from where things are, not from the run's numbers --- */

static int sx(int x) { return wdx(x, G.camx) / FX + G.vw / 2; }
static int sy(int y) { return wdy(y, G.camy) / FX + G.vh / 2; }

static void lay_town(void) {
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        u32 h = hash2(x, y);
        int v = 3;
        if (h % 53 == 0) v = 4; else if (h % 97 == 1) v = 2;
        int wave = isin(x * 2 + isin(y * 4) / 90) + isin(y * 6 + isin(x * 4 + 60) / 70) + isin((x + y) * 4) / 3;     /* wind ripples */
        if (v == 3 && wave > 5200) v = (h & 3) ? 3 : 4; else if (v == 3 && wave > 4500 && wave < 5000 && (h & 3) == 1) v = 2;
        SNOW[y][x] = (u8)v;
        int row = y / 6, off = (row & 1) * 5, cx = (x + off) % 10, cy = y % 6;
        u32 s = hash2((x + off) / 10 % 13, row);
        STONE[y][x] = (u8)(cx == 0 || cy == 0 ? 0 : cy == 1 && s % 3 ? 2 : s % 7 == 0 ? 3 : 1);
    }
    nprop = 0;
    for (int row = 0; row < 3; row++) for (int s = 0; s < 32 && nprop < MAXPROP; s++) {        /* lamps by the kerb */
        int x = s * 64 + 32, d = iabs(((x + 256) & 511) - 256);
        if (s & 1 || d < 40) continue;
        PROP[nprop].x = (short)x; PROP[nprop].y = (short)(ROADY[row] + (s & 2 ? 30 : -27)); PROP[nprop++].kind = S_lamp;
    }
    for (int n = 0; n < 1400 && nprop < MAXPROP; n++) {
        static const u8 LITTER[8] = {G_drift, G_drift2, G_stone, G_tuft, G_barrel, G_crate, G_logs, G_bench};
        u32 h = hash2(n, 7);
        int x = (int)(h % WW), y = (int)((h >> 11) % WH), ok = 1, tree = hash2(n, 9) % 10 < 7;
        if (iabs(((x + 256) & 511) - 256) < 44) continue;
        for (int r = 0; r < 3 && ok; r++) { int d = wdy(y * FX, ROADY[r] * FX) / FX; if (d > -(tree ? 40 : 30) && d < (tree ? 62 : 34)) ok = 0; }
        for (int i = 0; i < NHOUSE && ok; i++) { int a = wdx(x * FX, G.h[i].x) / FX, b = wdy(y * FX, G.h[i].y) / FX; if (iabs(a) < 46 && b > -66 && b < 20) ok = 0; }
        for (int i = 0; i < nprop && ok; i++) { int a = wdx(x * FX, PROP[i].x * FX) / FX, b = wdy(y * FX, PROP[i].y * FX) / FX; if (iabs(a) < 15 && iabs(b) < 11) ok = 0; }
        if (!ok) continue;
        PROP[nprop].x = (short)x; PROP[nprop].y = (short)y;
        PROP[nprop++].kind = (u8)(tree ? (h >> 5) % 3 ? S_pine : S_pine_s : LITTER[hash2(n, 3) & 7]);
    }
    town_made = 1;
}
static void town_again(void) { town_made = 0; }
static int bright(int i) { return G.h[i].lit || G.scene == HH_TITLE || G.scene == HH_PICK; }
static int lamp_on(int x, int y) {
    for (int i = 0; i < NHOUSE; i++) if (bright(i) && far(x * FX, y * FX, G.h[i].x, G.h[i].y) < 215) return 1;
    return 0;
}

/* --- Light --- */

static void glow(int cx, int cy, int r, int power) {
    int y0 = imax(0, cy - r), y1 = imin(G.vh - 1, cy + r), rr = r * r;
    if (cx + r < 0 || cx - r >= G.vw) return;
    for (int y = y0; y <= y1; y++) {
        int dy = y - cy, x0 = imax(0, cx - r), x1 = imin(G.vw - 1, cx + r), span = rr - dy * dy;
        u8 *o = LIT + y * G.vw;
        for (int x = x0; x <= x1; x++) {
            int left = span - (x - cx) * (x - cx);
            if (left > 0) { int v = o[x] + left * power / rr; o[x] = (u8)(v > 255 ? 255 : v < 0 ? 0 : v); }
        }
    }
}
static void lights(void) {
    int flick = (int)(hash2(G.tick / 5, 1) % 3);
    for (int i = 0, n = G.vw * G.vh; i < n; i++) LIT[i] = 0;
    for (int i = 0; i < nprop && PROP[i].kind == S_lamp; i++) {
        int x = sx(PROP[i].x * FX), y = sy(PROP[i].y * FX);
        if (x > -60 && y > -60 && x < G.vw + 60 && y < G.vh + 60 && lamp_on(PROP[i].x, PROP[i].y)) glow(x, y - 2, 50, 190);
    }
    for (int i = 0; i < NHOUSE; i++) if (bright(i)) {
        int x = sx(G.h[i].x), y = sy(G.h[i].y);
        glow(x, y + 2, 74 + 8 * G.perk[E_WARM], 210);
    }
    if (G.scene != HH_TITLE && G.scene != HH_PICK) {
        glow(sx(G.hx), sy(G.hy) - 2, 58 + flick + (G.lv[I_HEARTH] ? 6 * G.lv[I_HEARTH] : 0), G.end_t && G.boss_state != B_DEAD ? imax(0, 230 - G.end_t * 4) : 230);
        for (int i = 0; i < MAXS; i++) if (G.s[i].on && (G.s[i].kind == SH_FIRE || G.s[i].kind == SH_GLOW || G.s[i].kind == SH_NOTE)) glow(sx(G.s[i].x), sy(G.s[i].y) + 5, 13, 120);
        for (int i = 0; i < MAXR; i++) if (G.r[i].on && G.r[i].kind == 2) glow(sx(G.r[i].x), sy(G.r[i].y), G.r[i].r + 24, 150 - 100 * G.r[i].r / imax(1, G.r[i].max));
        if (G.boss) glow(sx(G.e[G.boss - 1].x), sy(G.e[G.boss - 1].y), 78, -330);       /* he takes light away */
    }
}
static void ground(void) {
    int x0 = G.camx / FX - G.vw / 2, y0 = G.camy / FX - G.vh / 2;
    for (int y = 0; y < G.vh; y++) {
        int wy = (y0 + y) & (WH - 1), rd = 999;
        u8 *o = PIX + y * G.vw; const u8 *l = LIT + y * G.vw;
        for (int r = 0; r < 3; r++) { int d = iabs(wdy(wy * FX, ROADY[r] * FX)) / FX; if (d < rd) rd = d; }
        const u8 *fr = G.frost[(wy / FROST) & (FH - 1)];
        for (int x = 0; x < G.vw; x++) {
            int wx = (x0 + x) & (WW - 1), d = iabs(((wx + 256) & 511) - 256), v, k;
            if (rd < d) d = rd;
            v = SNOW[wy & 127][wx & 127];
            if (d < 32) {                               /* the road: swept in the middle, snow at the kerb */
                int edge = 25 + (int)(hash2(wx >> 2, wy >> 2) % 5);
                if (d < edge) { v = STONE[wy & 127][wx & 127]; if (hash2(wx >> 3, wy >> 2) % 11 == 0) v = imin(3, v + 1); }
                else if (d < edge + 2) v = 2;
                else v = 4;
            }
            if (G.frost_n && fr[(wx / FROST) & (FW - 1)] & 1) {
                int a = wx & 7, b = wy & 7;
                o[x] = (u8)(a == 0 || b == 0 ? C_b : a == 1 || b == 1 ? C_i : (a + b) % 5 == 0 ? C_q : C_BB);
                continue;
            }
            k = (l[x] + BAYER[(wy & 3) * 4 + (wx & 3)] * 4) >> 6;
            o[x] = (u8)(64 + (k > 3 ? 3 : k) * 8 + v);
        }
    }
}
static int in_light(int x, int y) { return x >= 0 && y >= 0 && x < G.vw && y < G.vh && LIT[y * G.vw + x] > 100 ? D_WARM : D_NIGHT; }

/* --- The things in it --- */

static void queue(int y, int x, int what, int i) {
    int r = y + 20;
    if (r < 0 || r >= G.vh + 100 || nrows >= (int)(sizeof ROWS / sizeof *ROWS)) return;
    ROWS[nrows].x = (short)x; ROWS[nrows].y = (short)y; ROWS[nrows].what = (short)what; ROWS[nrows].i = (short)i;
    ROWS[nrows].next = row_at[r]; row_at[r] = (short)nrows++;
}
static const u8 COATS[NHOUSE][3] = {
    {C_t, C_HH, C_w}, {C_SS, C_s, C_d}, {C_r, C_w, C_i}, {C_e, C_EE, C_i}, {C_b, C_d, C_i}, {C_HH, C_h, C_g},
    {C_r, C_w, C_y}, {C_HH, C_h, C_i}, {C_SS, C_s, C_r}, {C_s, C_n, C_o}, {C_a, C_HH, C_g}, {C_e, C_EE, C_r},
};
static const u8 PAPER[4][3] = {{C_r, C_w, C_y}, {C_g, C_m, C_r}, {C_b, C_d, C_i}, {C_l, C_VV, C_y}};
static void wrap_slots(int n, u8 *s) { for (int i = 0; i < 3; i++) s[i] = PAPER[n & 3][i]; s[3] = C_y; s[4] = C_i; }

static void draw_house(int i, int x, int y) {
    struct house *h = &G.h[i];
    int lit = bright(i), f = HH_FIRST[h->art], how = lit ? D_WARM : D_NIGHT, w = HH_FRAME[f].w;
    u8 s[5];
    for (int k = 0; k < 3; k++) s[k] = COATS[h->on][k];
    s[3] = (u8)(lit ? 128 | C_y : C_n); s[4] = (u8)(lit ? 128 | C_c : C_d);
    shadow(S_shadow_xl, x + 4, y - 7);
    blit(f, x - w / 2, y - 6 - HH_FRAME[f].h, 0, how, s);
    if (lit) for (int k = 0; k < 5; k++) {                       /* smoke */
        int t = (G.tick + k * 26 + i * 11) % 130;
        circle(x + w / 4 + t / 9 + (isin(t * 3 + k * 40) >> 11), y - 6 - HH_FRAME[f].h - t / 4, 1 + t / 40, D_NIGHT + (t < 70 ? C_SS : C_s), t > 90 ? 1 : 2, t > 100 ? 2 : 0);
    }
}
#ifndef HH_BARE
#define HH_BARE 0                       /* 1: the town with nothing marked on it, for the page's footer */
#endif
static void draw_task(int i, int x, int y) {                    /* the ring on the step */
    struct house *h = &G.h[i];
    int need = h->snuffed || G.boss ? 110 : 36, n = 40;
    for (int k = 0; k < n; k++) {
        int a = k * 256 / n - 64, on = h->prog * n > k * need, r = 17 + ((G.tick / 8) & 1);
        int px = x + icos(a) * r / 4096, py = y + isin(a) * r / 8192;
        if (on) { dot(px, py, C_y); dot(px, py - 1, C_c); dot(px + 1, py, C_a); } else if (k & 1) dot(px, py, C_a);
    }
    if (h->prog) { box(x - 13, y - 34, 26, 5, C_k); box(x - 12, y - 33, 24 * h->prog / need, 3, C_y); }
}
static void draw_enemy(int i, int x, int y) {
    struct enemy *e = &G.e[i];
    const struct kind *k = &KIND[e->kind];
    int n = (e->t >> (e->kind == K_FLURRY ? 3 : 4)) & 1, white = e->flash > (e->kind < K_DRIFT ? 2 : 11), how = white ? -1 : in_light(x, y), hop = 0;
    if (e->kind == K_FLURRY) hop = 6 + (isin(e->t * 4) >> 11);
    if (e->kind == K_COAL) hop = (e->t & 31) < 18 ? isin((e->t & 31) * 7) >> 9 : 0;
    if (e->kind == K_SNUFFER) { how = white ? -1 : D_RAW; if (G.boss_state == B_IN) hop = imax(0, 110 - G.boss_t); if (G.boss_state == B_WARN) x += (G.tick & 2) - 1; }
    shadow(k->shadow, x, y);
    feet(k->art, n, x, y + 2 - hop, e->face, how, 0);
    if (e->daze) for (int s = 0; s < 3; s++) { int a = G.tick * 5 + s * 85; dot(x + icos(a) * 7 / 4096, y - k->r * 2 - 6 + isin(a) * 3 / 4096, C_y); }
    if (e->kind >= K_DRIFT && e->kind < K_SNUFFER) { int full = hp_now(k->hp); box(x - 16, y + 4, 32, 4, C_k); box(x - 15, y + 5, imin(30, 30 * e->hp / imax(1, full)), 2, C_r); }
}
static void draw_hero(int x, int y) {
    int n = G.walk ? 1 + (G.walk / 8 & 1) : 0, how = D_RAW;
    if (G.end_t && G.boss_state != B_DEAD) { if (G.end_t > 24) { mid(S_puff, imin(3, (G.end_t - 24) / 8), x, y - 8, D_NIGHT, 0); return; } how = G.end_t & 4 ? -1 : 0; }
    if (G.hurt > 20) how = -1; else if ((G.hurt || G.safe) && G.tick & 4) how = D_WARM;
    if (G.sled) { shadow(S_shadow_l, x, y); int f = HH_FIRST[S_sled]; blit(f, x - 10, y - 6 + (G.tick >> 2 & 1), G.flip, D_RAW, 0); y -= 4; n = 0; }
    else shadow(S_shadow_m, x, y);
    feet(HERO[G.hero].art, n, x, y + 2, G.flip, how, 0);
}
static void world(void) {
    int hero = G.scene != HH_TITLE && G.scene != HH_PICK;
    for (int i = 0; i < G.vh + 100; i++) row_at[i] = -1;
    nrows = 0;
    if (hero) for (int k = 8; k < TRAIL; k += 5) {                 /* footprints */
        int j = (G.trail_at - k) & (TRAIL - 1), x = sx(G.trail[j][0]) + (k % 2 ? 2 : -2), y = sy(G.trail[j][1]);
        if (x > 0 && y > 0 && x < G.vw && y < G.vh) { u8 *o = &PIX[y * G.vw + x]; if (*o >= 64 && *o < 96 && (*o & 7) > 1 && (*o & 7) < 5) *o = (u8)((*o & ~7) | 1); }
    }
    for (int i = 0; i < nprop; i++) {
        int x = sx(PROP[i].x * FX), y = sy(PROP[i].y * FX);
        if (x < -20 || x > G.vw + 20) continue;
        if (PROP[i].kind >= G_barrel) { if (y > -2 && y < G.vh + 16) ground_art(PROP[i].kind, x, y); } else queue(y, x, O_PROP, i);
    }
    for (int i = 0; i < NHOUSE; i++) { int x = sx(G.h[i].x); if (x > -50 && x < G.vw + 50) queue(sy(G.h[i].y) - 7, x, O_HOUSE, i); }
    { int x = sx(1024 * FX); if (x > -40 && x < G.vw + 40) queue(sy(512 * FX), x, O_CLOCK, 0); }
    if (hero) {
        for (int i = 0; i < NHOUSE; i++) if (!G.h[i].lit) {
            struct house *h = &G.h[i];
            int x = sx(h->x), y = sy(h->y);
            if (x > -30 && x < G.vw + 30 && y > -30 && y < G.vh + 30 && !HH_BARE) draw_task(i, x, y);
        }
        for (int i = 0; i < MAXG; i++) if (G.g[i].on) {
            static const short ART_OF[11] = {S_spark, S_star, S_comet, S_cocoa, S_mistletoe, S_cracker, S_gift, S_sled, S_bauble, S_gift, S_bell};
            int x = sx(G.g[i].x), y = sy(G.g[i].y), k = G.g[i].kind; u8 s[5];
            if (x < -12 || y < -12 || x > G.vw + 12 || y > G.vh + 12) continue;
            wrap_slots(k == P_BAUBLE ? G.g[i].worth : i, s);
            if (k > P_COMET) { shadow(S_shadow_s, x, y + 5); circle(x, y, 12 + (G.g[i].t / 8 & 3), C_y, 1, 2); y -= G.g[i].t / 16 & 1; }
            mid(k <= P_COMET && G.g[i].worth > 24 ? S_comet : k <= P_COMET && G.g[i].worth > 3 ? S_star : ART_OF[k], (G.g[i].t + i * 5) >> 4, x, y, D_RAW, s);
        }
        if (G.lv[I_HEARTH]) {                                     /* a ring of embers on the snow */
            int r = hearth_r(), x = sx(G.hx), y = sy(G.hy) - 2;
            for (int k = 0; k < 48; k++) {
                int a = k * 256 / 48 + G.tick / 3, up = (int)(hash2(k, G.tick / 6) % 5);
                int px = x + icos(a) * r / 4096, py = y + isin(a) * r / 4096;
                dot(px, py, C_o); dot(px, py - 1, C_a); if (up > 2) { dot(px, py - 2, C_y); dot(px, py - up, C_c); }
            }
        }
        for (int i = 0; i < MAXE; i++) if (G.e[i].on) { int x = sx(G.e[i].x); if (x > -40 && x < G.vw + 40) queue(sy(G.e[i].y), x, O_ENEMY, i); }
        for (int i = 0; i < G.found; i++) queue(sy(G.pals[i].y), sx(G.pals[i].x), O_PAL, i);
        queue(sy(G.hy), sx(G.hx), O_HERO, 0);
    }
    for (int r = 0; r < G.vh + 100; r++) for (int k = row_at[r]; k >= 0; k = ROWS[k].next) {
        int x = ROWS[k].x, y = ROWS[k].y, i = ROWS[k].i;
        switch (ROWS[k].what) {
        case O_ENEMY: draw_enemy(i, x, y); break;
        case O_HOUSE: draw_house(i, x, y + 7); break;
        case O_HERO: draw_hero(x, y); break;
        case O_PAL: shadow(S_shadow_s, x, y); feet(PALS[G.pals[i].kind], G.walk ? (G.tick / 7 + i) & 1 : (G.tick / 24 + i) & 1, x, y + 2, G.pals[i].face, D_WARM, 0); break;
        case O_PROP: {
            int kd = PROP[i].kind, on = kd == S_lamp && lamp_on(PROP[i].x, PROP[i].y);
            u8 s[5] = {C_s, C_n, C_n, (u8)(on ? 128 | C_y : C_n), (u8)(on ? 128 | C_c : C_d)};
            shadow(kd == S_pine ? S_shadow_m : S_shadow_s, x, y); feet(kd, 0, x, y + 1, i & 1, on ? D_WARM : in_light(x, y), s); break; }
        case O_CLOCK: {
            u8 s[5] = {C_HH, C_h, C_h, 128 | C_y, 128 | C_c};
            int f = HH_FIRST[S_clock], cx = x, cy = y + 2 - HH_FRAME[f].h + 12, m = G.t * 720 / MIDNIGHT * 128 / 360, a = G.t * 6 % (HZ * 90) * 256 / (HZ * 90);
            shadow(S_shadow_l, x, y); feet(S_clock, 0, x, y + 2, 0, D_WARM, s);
            for (int q = 0; q < 4; q++) dot(cx + icos(128 + 64 + 64 + m / 2) * q / 4096, cy + isin(64 + m / 2) * q / 4096, C_k);
            for (int q = 0; q < 5; q++) dot(cx + icos(a - 64) * q / 4096, cy + isin(a - 64) * q / 4096, C_w);
            for (int q = 0; q < 4; q++) { int t = (G.tick + q * 20) % 80; circle(cx - 6 + q * 4, cy - 14 - t / 4, 1 + t / 26, D_NIGHT + C_TT, 1, t > 50 ? 2 : 0); }
            break; }
        }
    }
}
static void in_the_air(void) {
    int hx = sx(G.hx), hy = sy(G.hy);
    if (G.lv[I_HOLLY]) for (int b = 0, k = blades(), r = blade_r(); b < k; b++) { int a = G.spin + b * 256 / k; mid(S_holly, (G.spin + b * 40) >> 5, hx + icos(a) * r / 4096, hy + isin(a) * r / 4096, D_RAW, 0); }
    if (G.sweep) {
        int r = area(32 + 3 * G.lv[I_STAFF]), all = G.lv[I_STAFF] > 5, t = 14 - G.sweep;
        for (int k = -44; k <= 44; k += 2) {
            int a = all ? G.sweep_a + (k + 44) * 3 : G.sweep_a + k, lag = (k + 44) / 7;
            if (lag > t || lag < t - 8) continue;
            for (int q = r * 5 / 8; q < r; q += 2) { int px = hx + icos(a) * q / 4096, py = hy - 4 + isin(a) * q / 4096; dot(px, py, q > r - 6 ? C_c : C_y); if (q > r - 6) dot(px + 1, py, C_c); }
        }
        for (int q = 4; q < r; q++) { int a = all ? G.sweep_a + t * 18 : G.sweep_a - 44 + t * 7; dot(hx + icos(a) * q / 4096, hy - 5 + isin(a) * q / 4096, C_HH); dot(hx + icos(a) * q / 4096, hy - 4 + isin(a) * q / 4096, C_h); }
    }
    for (int i = 0; i < G.nfam; i++) {
        int a = G.fam_a + i * 256 / G.nfam, x = hx + icos(a) * 46 / 4096, y = hy + isin(a) * 34 / 4096; u8 s[5];
        wrap_slots(G.fam[i], s); shadow(S_shadow_s, x, y + 6); mid(S_bauble, 0, x, y - 3, D_RAW, s);
    }
    for (int i = 0; i < MAXS; i++) if (G.s[i].on) {
        static const short ART_OF[4] = {S_snowball, S_firespark, S_glow, S_note};
        int x = sx(G.s[i].x), y = sy(G.s[i].y), k = G.s[i].kind;
        if (k == SH_ZAP) { circle(x, y, 4, C_k, 1, 0); circle(x, y, 3, C_q, 2, 0); dot(x, y, C_i); continue; }
        if (k != SH_NOTE) for (int q = 1; q < 4; q++) dot(x - G.s[i].vx * q / FX * 2 / 2, y - G.s[i].vy * q / FX, k == SH_SNOW ? C_q : C_a);
        mid(ART_OF[k], G.s[i].spin >> 2, x, y, D_RAW, 0);
    }
    for (int i = 0; i < MAXB; i++) if (G.c[i].on) mid(S_cane, G.c[i].t >> 2, sx(G.c[i].x), sy(G.c[i].y), D_RAW, 0);
    for (int i = 0; i < MAXF; i++) if (G.f[i].on) {
        int t = G.f[i].t, x = sx(G.f[i].sx + wdx(G.f[i].x, G.f[i].sx) / 34 * t), y = sy(G.f[i].sy + wdy(G.f[i].y, G.f[i].sy) / 34 * t);
        circle(sx(G.f[i].x), sy(G.f[i].y), G.f[i].r * t / 34, C_o, 1, 3); shadow(S_shadow_s, x, y); mid(S_chestnut, 0, x, y - 4 - (isin(t * 128 / 34) * 34 >> 12), D_RAW, 0);
    }
    for (int i = 0; i < MAXR; i++) if (G.r[i].on) circle(sx(G.r[i].x), sy(G.r[i].y), G.r[i].r, G.r[i].col, G.r[i].thick, G.r[i].r * 3 > G.r[i].max * 2 ? 2 : 0);
    for (int i = 0; i < MAXP; i++) if (G.p[i].life) {
        int x = sx(G.p[i].x), y = sy(G.p[i].y), big = G.p[i].life * 2 > G.p[i].max;
        dot(x, y, G.p[i].col); if (big) { dot(x + 1, y, G.p[i].col); dot(x, y + 1, G.p[i].col); dot(x + 1, y + 1, G.p[i].col); }
    }
    for (int i = 0; i < MAXPOP; i++) if (G.pops[i].on) tiny(sx(G.pops[i].x), sy(G.pops[i].y), G.pops[i].n, G.pops[i].t < 8 ? C_SS : G.pops[i].col);
}
static void weather(void) {
    int n = G.vw * G.vh / 1500, wild = G.boss ? 3 : 1;
    for (int i = 0; i < n; i++) {
        u32 h = hash2(i, 77);
        int near = (int)(h & 3), fall = G.tick * (near + 2) / 5 * (G.boss ? 2 : 1), drift = (isin(G.tick / 2 + (int)(h >> 9)) * 7 >> 12) - G.tick * wild / 6;
        int x = ((int)(h >> 4) + drift - G.camx / FX * (near + 3) / 4) & 0xffff, y = ((int)(h >> 14) + fall - G.camy / FX * (near + 3) / 4) & 0xffff;
        x %= G.vw; y %= G.vh;
        dot(x, y, near > 1 ? C_i : D_NIGHT + C_TT); if (near == 3) { dot(x + 1, y, C_i); dot(x, y + 1, C_TT); dot(x + 1, y + 1, C_TT); }
    }
}
/* ui.h: what is drawn on top. */

static void bar(int x, int y, int w, int h, int v, int max, int c, int hi) {
    box(x - 1, y - 1, w + 2, h + 2, C_k); box(x, y, w, h, C_n);
    int f = iclamp(max ? v * w / max : 0, 0, w);
    box(x, y, f, h, c); box(x, y, f, 1, hi);
}
static void time_words(char *t) {
    int m = imin(360, G.t / (MIDNIGHT / 360)), h = 6 + m / 60, n;
    n = put_num(t, 0, 12, h); n = put_str(t, n, 12, m % 60 < 10 ? ":0" : ":"); n = put_num(t, n, 12, m % 60);
    put_str(t, n, 12, h == 12 ? " AM" : " PM");
}
static void arrow(int wx, int wy, int c, int f) {       /* points at something off the screen, from its edge */
    int x = sx(wx), y = sy(wy), cx = G.vw / 2, cy = G.vh / 2, dx = x - cx, dy = y - cy, mx = cx - 16 - imax(G.il, G.ir), my = cy - 34 - imax(G.it, G.ib);
    if (iabs(dx) < cx - 4 && iabs(dy) < cy - 4) return;
    if (iabs(dx) * my > iabs(dy) * mx) { dy = dy * mx / imax(1, iabs(dx)); dx = dx < 0 ? -mx : mx; } else { dx = dx * my / imax(1, iabs(dy)); dy = dy < 0 ? -my : my; }
    x = cx + dx; y = cy + dy + 6;
    int a = iatan2(dy, dx), p = G.tick / 10 & 1;
    for (int k = 2; k <= 9; k++) for (int s = -(9 - k) * 2 / 3 - 1; s <= (9 - k) * 2 / 3 + 1; s++) {
        int edge = s == -(9 - k) * 2 / 3 - 1 || s == (9 - k) * 2 / 3 + 1 || k == 9 || k == 2;
        dot(x + (icos(a) * (k + p) - isin(a) * s) / 4096, y + (isin(a) * (k + p) + icos(a) * s) / 4096, edge ? C_k : c);
    }
    (void)f;
}
static void hud(void) {
    char t[44]; int n, x, y;
    int w = G.vw, bx = w / 2 - 41, L = G.il, R = w - G.ir, T = G.it, B = G.vh - G.ib;
    box(0, 0, w, 5, C_k); box(0, 0, imin(w, G.xp / 10 * w / (xp_need() * 10)), 4, C_GG); box(0, 0, imin(w, G.xp / 10 * w / (xp_need() * 10)), 1, C_MM);
    bar(L + 6, T + 10, 78, 7, G.hp, G.maxhp, G.hp * 4 < G.maxhp && G.tick & 8 ? C_o : C_r, C_PP);
    n = put_num(t, 0, 20, G.hp); inked(L + 9, T + 10, t, C_i);
    n = put_str(t, 0, 20, "LV "); put_num(t, n, 20, G.level); inked(L + 89, T + 10, t, C_MM);
    x = L + 5; y = T + 21;
    for (int i = 0; i < I_N; i++) if (G.lv[i]) {
        if (i >= I_WEAPONS && y == T + 21) { y = T + 37; x = L + 5; }
        mid(ITEM[i].art, 0, x + 6, y + 6, D_RAW, 0);
        for (int k = 0; k < imin(5, G.lv[i]); k++) dot(x + 2 + k * 2, y + 13, G.lv[i] > 5 ? C_y : C_i);
        x += 15;
    }
    time_words(t);
    if (tall()) bx = R - 88;
    inked(bx + 41 - wide(t) / 2, T + (tall() ? 22 : 9), t, C_c);
    for (int i = 0; i < NHOUSE; i++) {                     /* twelve windows */
        int a = bx + i * 7, b = T + (tall() ? 33 : 20);
        box(a, b, 6, 7, C_k); box(a + 1, b + 1, 4, 5, i < G.lit ? C_y : C_n);
        if (i < G.lit) { dot(a + 1, b + 1, C_c); box(a + 1, b + 5, 4, 1, C_a); }
    }
    box(R - 17, T + 9, 11, 11, C_k); box(R - 14, T + 11, 2, 7, C_i); box(R - 10, T + 11, 2, 7, C_i);
    if (!tall()) { n = put_num(t, 0, 20, G.kills); inked(R - 24 - wide(t), T + 11, t, C_TT); }
    if (G.boss) {
        int bw = imin(220, w - 40), by = T + (tall() ? 62 : 44);
        centre(w / 2, by - 10, "THE SNUFFER", C_q); bar(w / 2 - bw / 2, by, bw, 5, G.e[G.boss - 1].hp, G.boss_max, C_BB, C_q);
        arrow(G.e[G.boss - 1].x, G.e[G.boss - 1].y, C_q, 0);
        if (G.boss_state == B_SNUFF) arrow(G.h[G.boss_goal].x, G.h[G.boss_goal].y, C_r, 0);
    }
    int best = -1, bd = 1 << 20;
    for (int i = 0; i < NHOUSE; i++) if (!G.h[i].lit) { int d = far(G.hx, G.hy, G.h[i].x, G.h[i].y); if (d < bd) { bd = d; best = i; } }
    if (best >= 0 && !(G.boss && G.boss_state == B_SNUFF)) arrow(G.h[best].x, G.h[best].y, C_y, 0);
    for (int i = 0; i < MAXE; i++) if (G.e[i].on && G.e[i].kind >= K_DRIFT && G.e[i].kind < K_SNUFFER) arrow(G.e[i].x, G.e[i].y, C_r, 0);
    if (G.task[0] && !G.toast_t) {
        struct house *h = &G.h[G.doing];
        centre(w / 2, B - 26, DOOR[h->on].name, C_y);
        put_str(t, 0, 44, G.task);
        centre(w / 2, B - 15, t, C_i);
    } else if (G.toast_t) wrapped(w / 2, B - 24, R - L - 16, G.toast, G.toast_t > 200 && G.tick & 2 ? C_i : C_y, 1);
    if (G.street_t && !G.boss) inked(L + 6, B - 13, G.street, G.street_t < 20 ? C_s : C_TT);
    if (G.touch_on) { int k = 22; circle(G.touch_ox, G.touch_oy, k, C_TT, 1, 2); int dx = G.touch_x - G.touch_ox, dy = G.touch_y - G.touch_oy, l = (int)isqrt((u32)(dx * dx + dy * dy)); if (l > k) { dx = dx * k / l; dy = dy * k / l; } circle(G.touch_ox + dx, G.touch_oy + dy, 8, C_y, 3, 0); }
    if (G.t < 6 * HZ && G.nights < 4 && !G.bot) centre(w / 2, G.vh / 2 + 34, "WALK. YOUR WEAPONS DO THE REST", C_i);
}
/* doorview.h: the twelve little screens. It reads G.m and never changes it. */

static void arrow_key(int cx, int cy, int d, int c) {       /* 0 right, 1 down, 2 left, 3 up */
    static const signed char X[4] = {1, 0, -1, 0}, Y[4] = {0, 1, 0, -1};
    for (int k = -5; k <= 5; k++) {
        int half = k > 0 ? 6 - k : 1;
        for (int q = -half; q <= half; q++) dot(cx + X[d] * k + Y[d] * q, cy + Y[d] * k + X[d] * q, c);
    }
}
static void answers(int ox, int oy) {
    struct mini *m = &G.m;
    char t[32];
    for (int i = 0; i < 3; i++) {
        int y = oy + 56 + i * 18, right = m->show && i == m->ans, wrong = m->show && i == m->sel && i != m->ans, hot = i == m->sel;
        box(ox + 8, y, MW - 16, 16, hot || right ? C_y : C_s); box(ox + 9, y + 1, MW - 18, 14, right ? C_g : wrong ? C_w : hot ? C_b : C_n);
        if (m->id == M_HAMURAPI) { int n = put_str(t, 0, 32, "HAND OUT "); put_num(t, n, 32, m->opt[i]); centre(ox + MW / 2, y + 4, t, C_i); }
        else if (m->id == M_JOSHEMON) { static const short A[3] = {S_snowball, S_firespark, S_holly}; mid(A[i], 0, ox + 24, y + 8, D_RAW, 0); centre(ox + MW / 2, y + 4, KINDS[i], C_i); }
        else centre(ox + MW / 2, y + 4, (m->id == M_CODA ? CAROL : TONGUE)[m->opt[i]][1], C_i);
    }
}
static void mini_picture(int ox, int oy) {
    struct mini *m = &G.m;
    char t[48]; int n, cx = ox + MW / 2, step = G.tick / 8;
    static const u8 BRICK[4] = {0, C_r, C_g, C_y}, EDGE[4] = {0, C_PP, C_GG, C_c};
    static const short BEAST[3] = {S_snowling, S_firespark, S_pudding};
    switch (m->id) {
    case M_BRICKS:
        for (int i = 0; i < 24; i++) if (m->board[i]) { int x = ox + i % 8 * 22 + 1, y = oy + 10 + i / 8 * 9; box(x, y, 20, 7, BRICK[m->board[i]]); box(x, y, 20, 1, EDGE[m->board[i]]); box(x + 9, y, 2, 7, C_i); }
        box(ox + m->x / FX - 18, oy + 101, 36, 5, C_w); box(ox + m->x / FX - 18, oy + 101, 36, 1, C_o); for (int k = 0; k < 4; k++) box(ox + m->x / FX - 15 + k * 9, oy + 102, 3, 3, C_i);
        mid(S_snowball, G.tick >> 2, ox + m->bx / FX, oy + m->by / FX, D_RAW, 0);
        break;
    case M_SNAKE:
        for (int y = 0; y < SR; y++) for (int x = 0; x < SC; x++) if ((x + y) & 1) box(ox + x * 11, oy + 1 + y * 11, 11, 11, C_d);
        mid(S_note, 0, ox + m->a * 11 + 5, oy + m->b * 11 + 5 + (G.tick >> 3 & 1), D_RAW, 0);
        circle(ox + m->a * 11 + 5, oy + m->b * 11 + 6, 7 + (G.tick / 8 & 1), C_y, 1, 2);
        for (int i = m->len - 1; i >= 0; i--) feet(i ? PALS[(i - 1) & 7] : HERO[G.hero].art, step + i, ox + m->list[i] % SC * 11 + 5, oy + m->list[i] / SC * 11 + 13, 0, D_RAW, 0);
        break;
    case M_TOROID:
        for (int i = 0; i < SC * SR; i++) {
            int x = ox + i % SC * 11, y = oy + 1 + i / SC * 11, next = alive_next(i);
            if (m->board[i]) { box(x + 1, y + 1, 9, 9, next ? C_BB : C_b); box(x + 1, y + 1, 9, 1, C_q); box(x + 1, y + 1, 1, 9, C_q); }
            else if (next) { box(x + 2, y + 2, 7, 7, C_SS); box(x + 3, y + 3, 5, 5, m->clock % 44 > 30 && G.tick & 4 ? C_i : C_TT); }
            else dot(x + 5, y + 5, C_s);
        }
        feet(HERO[G.hero].art, step & 1, ox + m->x * 11 + 5, oy + m->y * 11 + 13, 0, D_RAW, 0);
        break;
    case M_HAMURAPI:
        n = put_num(t, 0, 48, m->a); n = put_str(t, n, 48, " GUESTS EAT "); n = put_num(t, n, 48, m->b); put_str(t, n, 48, " EACH"); centre(cx, oy + 6, t, C_y);
        n = put_num(t, 0, 48, m->c); put_str(t, n, 48, " PUDDINGS. KEEP THE REST"); centre(cx, oy + 17, t, C_i);
        for (int i = 0; i < 8; i++) feet(PALS[i], step + i, ox + 22 + i * 19, oy + 49 - (m->show && m->sel == m->ans ? (step + i) & 1 : 0) * 3, 0, D_RAW, 0);
        answers(ox, oy);
        break;
    case M_JOSHEMON: {
        int catching = m->n >= m->need - 1 && !m->show, bx = cx, by = catching ? oy + 70 : oy + 48;
        box(ox, by - 3, MW, 6, C_d); shadow(S_shadow_l, bx, by);
        if (catching) {
            feet(S_ginger, step & 1, bx, by, 0, D_RAW, 0);
            circle(bx, by - 8, 20, C_GG, 1, 0); circle(bx, by - 8, 8, C_GG, 1, 0); circle(bx, by - 8, imax(3, m->b), m->b > 8 && m->b < 20 ? C_MM : C_o, 2, 0);
            centre(cx, oy + 6, "PRESS BETWEEN THE RINGS", C_y); mid(S_bauble, 0, cx, oy + 98, D_RAW, (const u8[]){C_r, C_w, C_y, C_i, C_i});
        } else {
            n = put_str(t, 0, 48, "A WILD "); n = put_str(t, n, 48, KINDS[m->a]); put_str(t, n, 48, " THING"); centre(cx, oy + 6, t, C_y);
            feet(BEAST[m->a], step & 1, bx + (m->show && m->yes ? (G.tick & 2) - 1 : 0), by, 0, m->show && m->yes & 4 ? -1 : D_RAW, 0);
            answers(ox, oy);
        }
        break; }
    case M_MIRAGE: {
        int off = m->clock * 80 / HZ;
        for (int k = off / 30; k < off / 30 + 8; k++) if (!roof_gap(k)) {
            int x = ox + k * 30 - off, x0 = imax(ox, x), x1 = imin(ox + MW, x + 30);
            if (x1 <= x0) continue;
            box(x0, oy + 78, x1 - x0, 4, C_i); box(x0, oy + 82, x1 - x0, 30, C_w); box(x0, oy + 82, x1 - x0, 1, C_TT);
            for (int w = 8; w < 24; w += 10) if (x + w >= ox && x + w + 4 < ox + MW) box(x + w, oy + 90, 4, 6, (k * 7 + w) % 3 ? C_y : C_n);
        }
        circle(ox + 146, oy + 22, 10, C_c, 10, 0);
        if (m->y > -34 * FX) feet(HERO[G.hero].art, m->y ? 1 : 1 + (G.tick / 5 & 1), ox + 44, oy + 80 - m->y / FX, 0, D_RAW, 0);
        break; }
    case M_RINGTAILS:
        for (int i = 0; i < 40; i++) {
            int b = m->board[i], x = ox + i % 8 * 22, y = oy + i / 8 * 22 + 1;
            if (b > 42) { if (b > 150) { box(x + 3, y + 3, 16, 1, C_w); box(x + 3, y + 18, 16, 1, C_w); } continue; }
            if (b > 28) x += (G.tick & 2) - 1;
            box(x + 1, y + 1, 20, 20, b ? C_h : C_HH); box(x + 1, y + 1, 20, 2, b ? C_HH : C_t); box(x + 1, y + 19, 20, 2, C_w);
            if (b > 6) { for (int k = 0; k < 9; k++) dot(x + 5 + k, y + 6 + k + (k & 1), C_k); }
            if (b > 20) for (int k = 0; k < 8; k++) dot(x + 15 - k, y + 5 + k, C_k);
        }
        for (int i = 0; i < 2; i++) if (m->list[i * 3 + 2] < 4) feet(PALS[i * 3], step + i, ox + m->list[i * 3], oy + m->list[i * 3 + 1] + 5, m->list[i * 3 + 2] == 1, D_RAW, 0);
        feet(HERO[G.hero].art, 1 + (step & 1), ox + m->x / FX, oy + m->y / FX + 5, m->dir, D_RAW, 0);
        break;
    case M_VICE:
        box(ox, oy, MW, MH, C_d); box(ox + 28, oy, 120, MH, C_n); box(ox + 27, oy, 1, MH, C_i); box(ox + 148, oy, 1, MH, C_i);
        for (int y = (m->clock * 2) % 22 - 12; y < MH; y += 22) for (int l = 0; l < 2; l++) { int y0 = imax(0, y), y1 = imin(MH, y + 11); if (y1 > y0) box(ox + 67 + l * 40, oy + y0, 2, y1 - y0, C_y); }
        for (int k = 0; k < 6; k++) if (m->list[k * 2 + 1] < MH + 20) {
            int x = ox + 48 + m->list[k * 2] * 40 - 9, y = m->list[k * 2 + 1] - 13, y0 = imax(0, y), y1 = imin(MH, y + 26), c = (int[]){C_g, C_b, C_v}[k % 3];
            if (y1 <= y0) continue;
            box(x, oy + y0, 18, y1 - y0, c);
            if (y > -4 && y < MH - 12) { box(x + 2, oy + y + 5, 14, 5, C_q); }
            if (y > -20 && y < MH - 26) { box(x + 2, oy + y + 23, 4, 2, C_c); box(x + 12, oy + y + 23, 4, 2, C_c); }
        }
        mid(S_sled, 0, ox + m->bx / FX, oy + 88, D_RAW, 0);
        if (!(m->oops & 4)) feet(HERO[G.hero].art, 1, ox + m->bx / FX, oy + 88, 0, D_RAW, 0);
        box(ox + 28, oy + 107, 120, 5, G.tick & 16 ? C_r : C_BB);                      /* them, right behind you */
        break;
    case M_KEYRATE:
        for (int i = 0; i < m->need; i++) {
            int x = ox + 24 + i % 5 * 32, y = oy + 34 + i / 5 * 38, done = i < m->n, now = i == m->n;
            box(x - 13, y - 13, 26, 27, C_k); box(x - 12, y - 12, 24, 22, done ? C_g : now ? (m->oops & 4 ? C_r : C_y) : C_s); box(x - 12, y + 10, 24, 3, done ? C_GG : now ? C_a : C_n);
            arrow_key(x, y - 1, m->list[i], now ? C_k : C_i);
        }
        break;
    case M_CODA: case M_PATOIS:
        wrapped(cx, oy + 14, MW - 16, (m->id == M_CODA ? CAROL : TONGUE)[m->a][0], C_y, 1);
        for (int i = 0; i < 2; i++) mid(S_note, 0, cx - 60 + i * 120, oy + 40 + (step + i) % 2, D_RAW, 0);
        answers(ox, oy);
        break;
    case M_GASTOWN: {
        int w = 14 - m->n * 2;
        feet(S_clock, 0, cx, oy + 76, 0, D_RAW, (const u8[]){C_HH, C_h, C_h, 128 | C_y, 128 | C_c});
        if (m->yes) for (int k = 0; k < 4; k++) circle(cx - 14 + k * 9, oy + 14 - (16 - m->yes) / 2, 3 + (16 - m->yes) / 3, C_i, 1, 2);
        box(ox + 7, oy + 86, 162, 14, C_k); box(ox + 8, oy + 87, 160, 12, C_n); box(ox + 8 + m->a - w, oy + 87, w * 2, 12, C_g); box(ox + 8 + m->a - w, oy + 87, w * 2, 2, C_GG);
        box(ox + 7 + m->b, oy + 82, 3, 22, C_i); box(ox + 8 + m->b, oy + 82, 1, 22, C_r);
        break; }
    }
}
static void behind_view(void) {
    struct mini *m = &G.m;
    const struct mini_of *of = &MINI[m->id];
    int ox = (G.vw - MW) / 2, oy = (G.vh - MH) / 2, n; char t[24];
    dim();
    panel(ox - 6, oy - 26, MW + 12, MH + 40, 1);
    words(ox, oy - 17, of->name, C_y);
    for (int i = 0; i < m->hp; i++) box(ox + MW - 7 - i * 8, oy - 17, 6, 6, C_r), box(ox + MW - 7 - i * 8, oy - 17, 6, 2, C_PP);
    if (of->need && m->state) { n = put_num(t, 0, 24, m->n); n = put_str(t, n, 24, "/"); put_num(t, n, 24, m->need); words(ox + MW - 34 - wide(t), oy - 17, t, C_MM); }
    box(ox - 1, oy - 1, MW + 2, MH + 2, m->oops & 4 ? C_r : m->yes & 4 ? C_GG : C_k); box(ox, oy, MW, MH, C_n);
    bar(ox, oy + MH + 4, MW, 4, m->t, m->total, m->t < 4 * HZ && G.tick & 8 ? C_o : C_y, C_c);
    if (!m->state) {
        centre(ox + MW / 2, oy + 22, of->name, C_y); wrapped(ox + MW / 2, oy + 42, MW - 20, of->how, C_i, 1);
        if (G.card_t & 16) centre(ox + MW / 2, oy + 82, "READY?", C_MM);
    } else mini_picture(ox, oy);
    if (m->state == 2) { box(ox, oy + 40, MW, 28, m->won ? C_g : C_w); centre(ox + MW / 2, oy + 50, m->won ? "THE DOOR OPENS!" : "NOT THIS TIME", C_i); }
}
static void cards(void) {
    int top = tall() ? G.vh / 2 - G.offers * 28 - 2 : G.vh / 2 - 60;
    char t[24]; int n = put_str(t, 0, 24, "LEVEL "); put_num(t, n, 24, G.level - G.pending + 1);
    dim(); centre(G.vw / 2, top, t, C_MM);
    for (int i = 0; i < G.offers; i++) {
        int x, y, w, h, k = G.offer[i], hot = i == G.sel;
        slot(i, G.offers, &x, &y, &w, &h);
        if (G.card_t < 14) y += (14 - G.card_t) * (6 + i * 3);
        panel(x, y, w, h, hot);
        if (k >= I_N) { mid(S_cocoa, 0, x + w / 2, y + 20, D_RAW, 0); wrapped(x + w / 2, y + 38, w - 12, "A CUP OF COCOA: +30 HEALTH", C_i, 0); continue; }
        int best = k < I_WEAPONS && G.lv[k] == 5, cx = tall() ? x + 18 : x + w / 2, cy = tall() ? y + 20 : y + 20;
        const char *what = best ? ITEM[k].how : ITEM[k].what;
        if (best) circle(cx, cy, 11 + (G.tick / 6 & 3), C_y, 1, 2);
        mid(ITEM[k].art, 0, cx, cy, D_RAW, 0);
        for (int q = 0; q < 5; q++) box(cx - 12 + q * 5, cy + 11, 4, 3, q < G.lv[k] ? C_y : q == G.lv[k] ? (G.tick & 16 ? C_c : C_a) : C_k);
        if (tall()) { words(x + 36, y + 9, best ? ITEM[k].best : ITEM[k].name, best ? C_y : C_i); wrapped(x + 36, y + 22, w - 44, what, C_TT, 2); }
        else {
            wrapped(cx, y + 42, w - 10, best ? ITEM[k].best : ITEM[k].name, best ? C_y : C_i, 0); n = wrapped(cx, y + 56, w - 14, what, C_TT, 0);
            if (!best && k < I_WEAPONS) {              /* which passive makes it its best */
                int own = G.lv[k + 8] > 0;
                words(x + 9, y + h - 15, own ? "PAIRED" : "WANTS", own ? C_MM : C_SS); mid(ITEM[k + 8].art, 0, x + w - 14, y + h - 12, D_RAW, 0);
            } else if (k >= I_WEAPONS && G.lv[k - 8]) { words(x + 9, y + h - 15, "FITS", C_MM); mid(ITEM[k - 8].art, 0, x + w - 14, y + h - 12, D_RAW, 0); }
        }
    }
}
static void doorstep(void) {
    const struct door *d = &DOOR[G.h[G.door].on];
    char t[40]; int n, y = G.vh / 2;
    dim();
    centre(G.vw / 2, y - 62, d->name, C_y); wrapped(G.vw / 2, y - 47, G.vw - 24, d->line, C_i, 1);
    n = put_num(t, 0, 40, d->folk); put_str(t, n, 40, d->folk == 1 ? " PERSON WARM" : " PEOPLE WARM"); centre(G.vw / 2, y - 26, t, C_o);
    if (G.found && G.found == G.lit) { n = put_str(t, 0, 40, "THE "); n = put_str(t, n, 40, PALNAME[G.pals[G.found - 1].kind]); put_str(t, n, 40, " JOINS THE CAROL"); centre(G.vw / 2, y - 13, t, C_MM); }
    for (int i = 0; i < 2; i++) {
        int x, w, h; door_slot(i, &x, &y, &w, &h); panel(x, y, w, h, i == G.sel);
        wrapped(x + w / 2, y + (wide(i ? d->b : d->a) > w - 14 ? 7 : 12), w - 14, i ? d->b : d->a, i == G.sel ? C_c : C_TT, 0);
    }
}
static void ending(void) {
    int folk = 0, y = G.vh / 2 - 62, won = G.scene == HH_DAWN, n; char t[44];
    for (int i = 0; i < NHOUSE; i++) if (G.h[i].lit) folk += DOOR[G.h[i].on].folk;
    dim();
    centre(G.vw / 2, y, won ? "MORNING" : "THE LAMP WENT OUT", won ? C_y : C_q);
    n = put_num(t, 0, 44, folk); put_str(t, n, 44, folk == 1 ? " PERSON WARM TONIGHT" : " PEOPLE WARM TONIGHT"); centre(G.vw / 2, y + 18, t, C_o);
    wrapped(G.vw / 2, y + 33, imin(260, G.vw - 20), won ? (G.lit >= 12 ? "EVERY WINDOW, EVERY STREET. THEY WILL SING ABOUT THIS ONE." : G.lit > 7 ? "MOST OF THE TOWN IS AT BREAKFAST. SOMEBODY SAVED YOU A PLATE." : "THE SNUFFER IS GONE. THERE ARE STILL DARK HOUSES FOR NEXT YEAR.")
        : G.lit > 7 ? "SO CLOSE. THEY LEFT THE LIGHTS ON FOR YOU." : G.lit ? "THE HOUSES YOU LIT ARE STILL LIT. GO AGAIN." : "THE SNOW COVERS YOUR FOOTPRINTS. GO AGAIN.", C_i, 1);
    n = put_num(t, 0, 44, G.lit); n = put_str(t, n, 44, "/12 HOUSES   "); n = put_num(t, n, 44, G.kills); n = put_str(t, n, 44, " KNOCKED DOWN"); centre(G.vw / 2, y + 66, t, C_TT);
    n = put_str(t, 0, 44, "LEVEL "); n = put_num(t, n, 44, G.level); n = put_str(t, n, 44, "   "); n = put_num(t, n, 44, secs() / 60); n = put_str(t, n, 44, secs() % 60 < 10 ? ":0" : ":"); put_num(t, n, 44, secs() % 60); centre(G.vw / 2, y + 79, t, C_TT);
    n = put_str(t, 0, 44, "BEST NIGHT "); put_num(t, n, 44, G.best); centre(G.vw / 2, y + 96, t, C_y);
    if (G.card_t > 40 && G.tick & 32) centre(G.vw / 2, y + 118, "AGAIN?", C_i);
}
static void title(void) {
    int s = G.vw < 236 ? S_wordmark2 : S_wordmark, y = G.vh / 5, base = G.vh - G.ib - 40, gap = 22, n = 9, len = n * gap;
    mid(s, 0, G.vw / 2, y + HH_FRAME[HH_FIRST[s]].h / 2 - 8 + (isin(G.tick) >> 11), D_RAW, 0);
    y += HH_FRAME[HH_FIRST[s]].h;
    centre(G.vw / 2, y, "TWELVE HOUSES. ONE LAMP.", C_c); centre(G.vw / 2, y + 11, "THE LONGEST NIGHT.", C_c);
    for (int i = 0; i < n; i++) {                          /* the carol goes by */
        int x = (G.tick / 2 - i * gap) % (G.vw + len); if (x < -20) x += G.vw + len;
        if (x > G.vw + 20) continue;
        shadow(S_shadow_m, x, base);
        if (!i) feet(S_lamplighter, 1 + (G.tick / 8 & 1), x, base + 2, 0, D_RAW, 0); else { feet(PALS[i - 1], G.tick / 7 + i, x, base + 2, 0, D_WARM, 0); if ((G.tick + i * 17) % 70 < 34) mid(S_note, 0, x + 5, base - 20 - (G.tick + i * 17) % 70 / 3, D_RAW, 0); }
    }
    if (G.tick & 32) centre(G.vw / 2, G.vh - G.ib - 22, "START", C_y);
}
static void pick_hero(void) {
    dim();
    centre(G.vw / 2, G.vh / 2 - 74, "WHO CARRIES THE LAMP?", C_y);
    for (int i = 0; i < NHERO; i++) { int x, y, w, h; hero_slot(i, &x, &y, &w, &h); panel(x, y, w, h, i == G.sel); feet(HERO[i].art, i == G.sel ? 1 + (G.tick / 8 & 1) : 0, x + w / 2 - 6, y + 46, 0, D_RAW, 0); mid(ITEM[HERO[i].weapon].art, 0, x + w - 14, y + 40, D_RAW, 0); }
    int y = G.vh / 2 + (tall() ? 82 : 42);
    centre(G.vw / 2, y, HERO[G.sel].name, C_i); centre(G.vw / 2, y + 12, HERO[G.sel].line, C_TT);
}
const unsigned char *hh_frame(void) {
    int cx = G.camx, cy = G.camy;
    if (!town_made) lay_town();
    if (G.shake && G.scene == HH_PLAY) { G.camx += (int)(hash2(G.tick, 5) % (u32)(G.shake * 40 + 1)) - G.shake * 20; G.camy += (int)(hash2(G.tick, 6) % (u32)(G.shake * 40 + 1)) - G.shake * 20; }
    if (G.scene == HH_TITLE || G.scene == HH_PICK) { G.camx = (G.tick * 40) & (WWF - 1); G.camy = (170 - G.vh / 2 + 44) * FX; }
    G.camx &= WWF - 1; G.camy &= WHF - 1;
    palette(); lights(); ground(); world();
    if (G.scene != HH_TITLE && G.scene != HH_PICK) in_the_air();
    weather();
    switch (G.scene) {
    case HH_TITLE: title(); break;
    case HH_PICK: pick_hero(); break;
    case HH_PLAY: hud(); break;
    case HH_CARDS: hud(); cards(); break;
    case HH_DOOR: doorstep(); break;
    case HH_GAME: behind_view(); break;
    case HH_PAUSE: hud(); dim(); centre(G.vw / 2, G.vh / 2 - 20, "PAUSED", C_y); centre(G.vw / 2, G.vh / 2, G.by_touch ? "TAP TO GO ON" : "ENTER TO GO ON,  M FOR SOUND", C_i); break;
    default: ending(); break;
    }
    G.camx = cx; G.camy = cy;
    for (int i = 0, n = G.vw * G.vh; i < n; i++) OUT[i] = LUT[PIX[i]];
    return (const unsigned char *)OUT;
}
unsigned hh_hash(void) { u32 h = 2166136261u; for (int i = 0, n = G.vw * G.vh; i < n; i++) h = (h ^ OUT[i]) * 16777619u; return h; }
