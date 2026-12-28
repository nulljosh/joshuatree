/* vice_city: the Vancouver that user/vice.c plays in, built in 3D once at the start: the textures (brick, glass, shops, road),
 * every block's buildings from its letter on the map and its neighbourhood, the landmarks, and where the sun's shadows and the
 * street lamps fall. Colours are the Godot game's own (nulljosh/vancouvervice, city.gd). Included after vice.c's map. */
#ifndef VICE_CITY_H
#define VICE_CITY_H
struct face { float p[4][3], uv[4][2], s[4], n[3]; const struct tex *t, *tn; u8 nv, mode, ao[4]; };
struct bx { float x0, z0, x1, z1, h; };
struct thing { float x, z, h; u8 kind, a; };   /* kind 0 leafy tree, 1 cherry, 2 conifer, 3 lamp post, 4 hydrant, 5 bench */
#define VC (COLS + 3)   /* three more columns to the east, to look at only */
#define MAXFACE 30000
#define MAXBX 2600
#define MAXTH 5200
static struct face *faces JT_DATA = 0; static struct bx *bxs JT_DATA = 0; static struct thing *things JT_DATA = 0;
static int nface JT_DATA = 0, nbx JT_DATA = 0, nth JT_DATA = 0, facing JT_DATA = 1;
static struct { int f0, f1, b0, b1, t0, t1; float top; } blk[ROWS][VC] JT_DATA = {{{0, 0, 0, 0, 0, 0, 0}}};
enum { F_BRICK, F_BROWN, F_GREY, F_TEAL, F_BLUE, F_WHITE, F_DARK, F_STONE, NFAC };
static struct tex *fac[NFAC][2] JT_DATA = {{0}}, *shop[3][2] JT_DATA = {{0}}, *tasph JT_DATA = 0, *twalk JT_DATA = 0, *tgrass JT_DATA = 0, *tsand JT_DATA = 0, *twater JT_DATA = 0, *troof JT_DATA = 0, *tzeb JT_DATA = 0,
    *tleaf[3] JT_DATA = {0}, *tshin[4] JT_DATA = {0}, *tgeo JT_DATA = 0, *thouse[4][2] JT_DATA = {{0}}, *tbus JT_DATA = 0, *tshed[3] JT_DATA = {0}, *tsign[12] JT_DATA = {0};

/* ---- textures ---- */
static void pane(struct tex *t, int x0, int y0, int x1, int y1, u32 frame, int night, int s) {   /* a window: sky in the glass by day, some rooms lit by night */
    float r = h01(s, 1, 9), on = h01(s, 2, 9); int blind = y0 + (int)((float)(y1 - y0) * (h01(s, 3, 9) > .5f ? h01(s, 4, 9) * .7f : 0));
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        float v = (float)(y - y0) / (float)(y1 - y0), g = (float)((x - x0) + (y - y0)) / (float)(x1 - x0 + y1 - y0); u32 c;
        if (night) c = on > .58f ? mul_c(r > .4f ? 0xFFD690 : 0xFFEFCC, (y < blind ? .8f : 1) * (.82f + .18f * v)) | 0xE0000000u : 0x141C28;
        else { c = mix_c(0x9DB9CC, 0x42566A, v); if (g > .38f && g < .55f) c = mix_c(c, 0xDDE8F0, .35f); c = mul_c(c, .8f + .3f * r); if (y < blind) c = mix_c(c, 0xD9D4C6, .75f); if (y < y0 + 3) c = mul_c(c, .6f); }
        if (x < x0 + 2 || x >= x1 - 2 || y < y0 + 2 || y >= y1 - 2) c = night ? mul_c(frame, .9f) : frame;
        tpx(t, x, y, c);
    }
}
static struct tex *facade(int style, u32 wall, u32 frame, int night, int seed_) {   /* four bays by four storeys, 64 pixels each */
    struct tex *t = tex_new(8, 8); if (!t) return 0;
    for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {
        float n = vnoise((float)x / 16, (float)y / 16, seed_, 16); u32 c = mul_c(wall, .93f + .12f * n);
        if (style == 0) { int row = y / 5, bx = (x + (row & 1) * 6) / 12; c = mul_c(wall, .86f + .26f * h01(bx % 22, row, seed_)); if (y % 5 == 0 || (x + (row & 1) * 6) % 12 == 0) c = mix_c(c, 0xB9AEA2, .4f); }
        if (style == 4 && (y % 32 == 0 || (x + (y / 32 & 1) * 32) % 64 == 0)) c = mul_c(c, .86f);
        tpx(t, x, y, c);
    }
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {
        int X = i * 64, Y = j * 64, s = seed_ * 64 + j * 8 + i * 2;
        if (style == 0) { pane(t, X + 15, Y + 14, X + 49, Y + 51, frame, night, s); trect(t, X + 31, Y + 14, X + 33, Y + 51, frame); trect(t, X + 15, Y + 31, X + 49, Y + 33, frame); trect(t, X + 11, Y + 51, X + 53, Y + 55, mul_c(frame, .9f)); trect(t, X + 13, Y + 8, X + 51, Y + 13, mul_c(wall, .72f)); }
        if (style == 1) for (int k = 0; k < 2; k++) { pane(t, X + 6 + k * 29, Y + 16, X + 29 + k * 29, Y + 48, frame, night, s + k); trect(t, X + 5 + k * 29, Y + 48, X + 30 + k * 29, Y + 51, mul_c(wall, 1.12f)); }
        if (style == 4) { pane(t, X + 18, Y + 10, X + 46, Y + 54, frame, night, s); trect(t, X + 31, Y + 10, X + 33, Y + 54, frame); trect(t, X + 14, Y + 54, X + 50, Y + 58, mul_c(wall, 1.1f)); trect(t, X + 14, Y + 5, X + 50, Y + 9, mul_c(wall, 1.1f)); }
        if (style == 3) {   /* a flat with its balcony: a white slab, a glass rail, doors behind */
            pane(t, X + 4, Y + 10, X + 44, Y + 50, frame, night, s); trect(t, X + 23, Y + 10, X + 25, Y + 50, frame);
            for (int y = Y + 32; y < Y + 56; y++) for (int x = X; x < X + 48; x++) { u32 o = tget(t, x, y); tpx(t, x, y, night ? (o & 0xff000000u) >> 1 | (mix_c(o, 0x24323C, .5f) & 0xffffff) : mix_c(o, 0xA9C6D2, .55f)); }
            trect(t, X, Y + 30, X + 48, Y + 32, 0xD8DDE0); trect(t, X, Y + 56, X + 64, Y + 63, mul_c(wall, 1.08f)); trect(t, X, Y + 63, X + 64, Y + 64, mul_c(wall, .6f));
        }
        if (style == 2) for (int k = 0; k < 2; k++) for (int y = 0; y < 64; y++) for (int x = 0; x < 32; x++) {   /* a curtain wall, the clouds in it */
            int px_ = X + k * 32 + x, py_ = Y + y; float cl = clampf((fbm((float)px_ / 64, (float)py_ / 64, seed_ + 7, 4, 4) - .40f) * 3.2f, 0, 1), r = h01(s + k, 5, 9); u32 c;
            if (x < 2 || y < 2) c = mul_c(frame, night ? .5f : 1);
            else if (y > 47) c = mul_c(wall, night ? .35f : .72f + .1f * r);
            else if (night) c = h01(s + k, 2, 9) > .62f ? mul_c(r > .5f ? 0xFFE6B4 : 0xDCE9FF, .75f + .25f * (float)y / 64) | 0xC8000000u : mul_c(wall, .22f);
            else c = mul_c(mix_c(mix_c(wall, 0xA8C8DC, .30f), 0xEEF4F8, cl * .62f), .86f + .2f * r);
            tpx(t, px_, py_, c);
        }
    }
    tex_mips(t); return t;
}
static const char *const SHOPN[12] = {"Brainiac Bar", "Pawn Shop", "Rain City Coffee", "Vinyl", "Donuts", "Bikes", "Bubble Tea", "Sushi", "Poutine", "Barber", "Noodles", "Books"};
static const u32 SHOPC[12] = {0x15171C, 0xB8402E, 0x2F4A3C, 0x6D4038, 0xE07A9A, 0x2F6FD0, 0x8C6BB0, 0x1D2833, 0xC0392B, 0x3D4A45, 0xD9A52E, 0x27506E};
static struct tex *shops(int set, u32 wall, int night) {   /* four shopfronts, 128 pixels each */
    struct tex *t = tex_new(9, 7); if (!t) return 0;
    for (int y = 0; y < 128; y++) for (int x = 0; x < 512; x++) { int row = y / 5; u32 c = set == 1 ? mul_c(wall, .95f + .08f * h01(x / 3, y / 3, 4)) : mul_c(wall, .88f + .24f * h01((x + (row & 1) * 6) / 12, row, set)); tpx(t, x, y, night ? mul_c(c, .9f) : c); }
    for (int i = 0; i < 4; i++) {
        int X = i * 128, k = set * 4 + i; u32 room = mix_c(0xC9C2B4, SHOPC[k], .25f);
        for (int y = 38; y < 120; y++) for (int x = X + 9; x < X + 119; x++) {   /* the room behind the glass: walls closing in to the back */
            float u = (float)(x - X - 9) / 110, v = (float)(y - 38) / 82, du = fab(u - .5f) * 2, dv = fab(v - .45f) * 2; u32 c = du > .72f && du > dv * .9f ? mul_c(room, .62f) : v > .74f ? mul_c(0x7A6552, .9f - .3f * du) : v < .14f ? 0xE9E6DE : mul_c(room, .84f);
            if (v > .40f && v < .74f && du < .70f && h01((int)(u * 9), (int)(v * 12), k) > .45f) c = mix_c(SHOPC[(k * 5 + (int)(u * 9)) % 12], 0xD8CFC0, .35f);
            if (v < .10f && (int)(u * 8) % 2) c = 0xFFF6DC;
            c = night ? mul_c(c, 1.08f) | 0xF0000000u : mix_c(mul_c(c, .62f), 0xBFD2DE, u + v > .7f && u + v < .95f ? .42f : .16f); tpx(t, x, y, c);
        }
        u32 fr = k == 0 ? 0xC4532F : 0x23262B; trect(t, X + 8, 38, X + 11, 122, fr); trect(t, X + 117, 38, X + 120, 122, fr); trect(t, X + 78, 38, X + 81, 122, fr); trect(t, X + 8, 119, X + 120, 128, 0x33363B);
        trect(t, X + 81, 52, X + 117, 54, fr); trect(t, X + 84, 84, X + 86, 94, 0xD8DDE0);
        trect(t, X + 6, 10, X + 122, 38, SHOPC[k]); trect(t, X + 6, 36, X + 122, 38, mul_c(SHOPC[k], .6f));
        int h = 22, w = big_width(SHOPN[k], h); while (w > 106) { h--; w = big_width(SHOPN[k], h); } tex_text(t, SHOPN[k], X + 64 - w / 2, 24 - h / 2, h, night ? 0xF0FFF4DC : 0xF6F2E8);
    }
    tex_mips(t); return t;
}
static struct tex *sign(const char *s, u32 bg, u32 ink) {   /* a lit sign, 8 to 1 */
    struct tex *t = tex_new(9, 6); if (!t) return 0; trect(t, 0, 0, 512, 64, bg | 0x60000000u); trect(t, 4, 4, 508, 6, ink); trect(t, 4, 58, 508, 60, ink);
    int h = 46, w = big_width(s, h); while (w > 480) { h--; w = big_width(s, h); } tex_text(t, s, 256 - w / 2, 32 - h / 2, h, ink | 0xFF000000u); tex_mips(t); return t;
}
static struct tex *speck(int lg, u32 c, float lo, float hi, int s, float world) {
    struct tex *t = tex_new(lg, lg); if (!t) return 0; int n = 1 << lg; t->world = world;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) tpx(t, x, y, mul_c(c, mixf(lo, hi, .5f * h01(x, y, s) + .5f * fbm((float)x * 8 / (float)n, (float)y * 8 / (float)n, s, 4, 8))));
    return t;
}
static void textures(void) {
    static const u32 WALL[NFAC] = {0x9A5645, 0x7A4A3E, 0xC3C9CE, 0x4D7480, 0x5D7489, 0xE4E7EA, 0x33424E, 0xC8B9A0}; static const u8 ST[NFAC] = {0, 0, 1, 2, 2, 3, 2, 4};
    for (int i = 0; i < NFAC; i++) for (int n = 0; n < 2; n++) fac[i][n] = facade(ST[i], WALL[i], ST[i] == 2 ? 0xB9C4CC : i == 6 ? 0x6F7C86 : 0xE9E7E0, n, 20 + i);
    for (int n = 0; n < 2; n++) { shop[0][n] = shops(0, 0x9A5645, n); shop[1][n] = shops(1, 0xAEB5BC, n); shop[2][n] = shops(2, 0x7A4A3E, n); }
    tasph = speck(8, 0x484D52, .80f, 1.14f, 1, 64); for (int i = 0; i < 5; i++) { int x = (int)(h01(i, 1, 2) * 256), y = (int)(h01(i, 2, 2) * 256); for (int k = 0; k < 70; k++) { tpx(tasph, x, y, 0x2E3236); x += h01(i, k, 4) > .45f; y += h01(i, k, 5) > .5f ? 1 : -(h01(i, k, 6) > .6f); } } tex_mips(tasph);
    twalk = speck(8, 0xA3A7A9, .88f, 1.08f, 2, 64); for (int k = 0; k < 4; k++) for (int i = 0; i < 256; i++) { tpx(twalk, k * 64, i, 0x75797C); tpx(twalk, k * 64 + 1, i, 0xB9BDBF); tpx(twalk, i, k * 64, 0x75797C); tpx(twalk, i, k * 64 + 1, 0xB9BDBF); } tex_mips(twalk);
    tgrass = speck(8, 0x6A9A4E, .62f, 1.24f, 3, 96); tex_mips(tgrass); tsand = speck(7, 0xDCCBA2, .86f, 1.08f, 4, 64); tex_mips(tsand);
    twater = tex_new(8, 8); for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) { float n = fbm((float)x / 32, (float)y / 16, 9, 4, 16), r = 1 - fab(n - .47f) * 9; tpx(twater, x, y, mix_c(mix_c(0x24506E, 0x3E7796, n * 1.3f), 0xB8D4E2, r > 0 ? r * r * .55f : 0)); } tex_mips(twater);
    troof = speck(7, 0x6A6E73, .82f, 1.1f, 5, 64); tex_mips(troof);
    tzeb = tex_new(6, 6); for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) tpx(tzeb, x, y, y < 32 ? mul_c(0xE4E6E8, .86f + .14f * h01(x, y, 7)) : mul_c(0x484D52, .84f + .26f * h01(x, y, 8))); tex_mips(tzeb);
    { static const u32 L[3] = {0x4F8A3C, 0xE79CBE, 0x2E5A3A}; for (int i = 0; i < 3; i++) { tleaf[i] = speck(6, L[i], .50f, 1.34f, 10 + i, 16); tex_mips(tleaf[i]); } }
    { static const u32 R[4] = {0x4A4D52, 0x5A463C, 0x3F484C, 0x6A5048}; for (int i = 0; i < 4; i++) { tshin[i] = speck(6, R[i], .8f, 1.15f, 14 + i, 32); for (int y = 0; y < 64; y += 8) for (int x = 0; x < 64; x++) tpx(tshin[i], x, y, mul_c(R[i], .62f)); tex_mips(tshin[i]); } }
    { static const u32 H[4] = {0x6E8EA3, 0x8A9E74, 0xC9B26A, 0xA3593F};   /* a house wall: clapboard, two windows and a door */
      for (int i = 0; i < 4; i++) for (int n = 0; n < 2; n++) { struct tex *t = thouse[i][n] = tex_new(7, 6); for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) tpx(t, x, y, mul_c(H[i], y % 4 ? 1 : .8f)); pane(t, 12, 16, 40, 42, 0xF1EDE4, n, i * 3 + 400); pane(t, 88, 16, 116, 42, 0xF1EDE4, n, i * 3 + 401); trect(t, 54, 18, 74, 64, 0xF1EDE4); trect(t, 56, 20, 72, 64, SHOPC[i + 2]); tex_mips(t); } }
    tgeo = tex_new(6, 6); for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { int a = (x + y / 2) % 32, b = (x + 64 - y / 2) % 32, e = y % 32; u32 c = a < 2 || b < 2 || e < 2 ? 0xF4F7FA : mul_c(0xAEBCC8, .78f + .4f * h01((x + y / 2) / 32, (x + 64 - y / 2) / 32 * 8 + y / 32, 3)); tpx(tgeo, x, y, c); } tex_mips(tgeo);
    tbus = tex_new(8, 6); trect(tbus, 0, 0, 256, 64, 0xF2F4F6); trect(tbus, 0, 40, 256, 64, 0x1F5FA8); trect(tbus, 0, 37, 256, 40, 0xF2C230); for (int i = 0; i < 7; i++) pane(tbus, 8 + i * 35, 10, 40 + i * 35, 34, 0x22262B, 0, i + 700); trect(tbus, 150, 10, 172, 60, 0x2B3138); trect(tbus, 153, 13, 169, 57, 0x7F97A8); tex_text(tbus, "99 B-Line", 14, 44, 14, 0xFFFFFF);
    for (int k = 0; k < 2; k++) for (int y = -11; y < 11; y++) for (int x = -11; x < 11; x++) if (x * x + y * y < 110) tpx(tbus, (k ? 206 : 42) + x, 53 + y, x * x + y * y < 22 ? 0xB8BEC4 : 0x15171A); tex_mips(tbus);
    { static const u32 S[3] = {0xE8B93C, 0xC9483A, 0x3F78A8}; for (int i = 0; i < 3; i++) { tshed[i] = tex_new(5, 5); for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) tpx(tshed[i], x, y, mul_c(S[i], x % 8 < 3 ? .8f : 1)); tex_mips(tshed[i]); } }
    static const char *const N[10] = {"Gastown Guns", "24/7", "Respray", "Canada Place", "BC Place", "Science World", "Granville Island Market", "Harbour Centre", "Hockey Arena", "Road Closed"}; static const u32 B[10] = {0x7A2A1E, 0x1E7A44, 0x2F6FD0, 0x27506E, 0x3A4650, 0x2B4C74, 0xB8402E, 0x3A4650, 0x23303C, 0xC96A1E};
    for (int i = 0; i < 10; i++) tsign[i] = sign(N[i], B[i], 0xFFF4DC);
}

/* ---- shapes ---- */
static void face_(const float p[][3], const float uv[][2], int n, const struct tex *t, const struct tex *tn, int mode) {
    if (nface >= MAXFACE) return;
    struct face *f = &faces[nface++]; float a[3], b[3], len; f->nv = (u8)n; f->t = t; f->tn = tn ? tn : t; f->mode = (u8)mode;
    for (int i = 0; i < n; i++) { for (int k = 0; k < 3; k++) f->p[i][k] = p[i][k]; f->uv[i][0] = uv[i][0]; f->uv[i][1] = uv[i][1]; f->ao[i] = (u8)(p[i][1] < 3 && mode == M_TEX ? 205 : 255); }
    for (int k = 0; k < 3; k++) { a[k] = p[1][k] - p[0][k]; b[k] = p[n - 1][k] - p[0][k]; }
    f->n[0] = a[1] * b[2] - a[2] * b[1]; f->n[1] = a[2] * b[0] - a[0] * b[2]; f->n[2] = a[0] * b[1] - a[1] * b[0]; len = fsq(f->n[0] * f->n[0] + f->n[1] * f->n[1] + f->n[2] * f->n[2]); if (len < 1e-6f) { nface--; return; }
    for (int k = 0; k < 3; k++) f->n[k] /= len;
    float d = f->n[0] * SUNX + f->n[1] * SUNY + f->n[2] * SUNZ; for (int i = 0; i < 4; i++) f->s[i] = d > 0 ? d * 1.15f : 0;
}
static void wall(float ax, float az, float bx_, float bz_, float y0, float y1, float u0, float u1, float v0, float v1, const struct tex *t, const struct tex *tn) {   /* a to b, left to right seen from outside; v0 at the foot */
    float p[4][3] = {{ax, y0, az}, {bx_, y0, bz_}, {bx_, y1, bz_}, {ax, y1, az}}, uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}; face_(p, uv, 4, t, tn, M_TEX);
}
static void flatq(float x0, float z0, float x1, float z1, float y, const struct tex *t, int mode) {   /* lying down, its texture laid over the world */
    float k = 1 / t->world, p[4][3] = {{x0, y, z1}, {x1, y, z1}, {x1, y, z0}, {x0, y, z0}}, uv[4][2] = {{x0 * k, z1 * k}, {x1 * k, z1 * k}, {x1 * k, z0 * k}, {x0 * k, z0 * k}}; face_(p, uv, 4, t, 0, mode);
}
static void shade_box(float x0, float z0, float x1, float z1, float h) { if (nbx < MAXBX) { struct bx b = {x0, z0, x1, z1, h}; bxs[nbx++] = b; } }
static void box(float x0, float z0, float x1, float z1, float y0, float y1, const struct tex *t, const struct tex *top, float su, float sv) {
    float a = -y0 / sv, b = -y1 / sv, u = (x1 - x0) / su, w = (z1 - z0) / su;
    wall(x0, z1, x1, z1, y0, y1, 0, u, a, b, t, 0); wall(x1, z0, x0, z0, y0, y1, 0, u, a, b, t, 0); wall(x1, z1, x1, z0, y0, y1, 0, w, a, b, t, 0); wall(x0, z0, x0, z1, y0, y1, 0, w, a, b, t, 0);
    if (top) flatq(x0, z0, x1, z1, y1, top, M_TEX);
}
static void cyl(float cx, float cz, float r0, float r1, float y0, float y1, int n, const struct tex *t, const struct tex *tn, float uturn, float v0, float v1, const struct tex *cap) {
    for (int i = 0; i < n; i++) {   /* seen from outside, left to right is against the heading's turn */
        float a = (float)(i + 1) * 16384.f / (float)n, b = (float)i * 16384.f / (float)n, p[4][3] = {{cx + r0 * fcs(a), y0, cz + r0 * fsn(a)}, {cx + r0 * fcs(b), y0, cz + r0 * fsn(b)}, {cx + r1 * fcs(b), y1, cz + r1 * fsn(b)}, {cx + r1 * fcs(a), y1, cz + r1 * fsn(a)}};
        float u0 = -(float)(i + 1) * uturn / (float)n, u1 = -(float)i * uturn / (float)n, uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        if (r1 < .5f) { p[2][0] = cx; p[2][1] = y1; p[2][2] = cz; face_(p, uv, 3, t, tn, M_TEX); } else face_(p, uv, 4, t, tn, M_TEX);
        if (cap) { float q[3][3] = {{cx, y1, cz}, {p[3][0], y1, p[3][2]}, {p[2][0], y1, p[2][2]}}, w[3][2] = {{0, 0}, {(p[3][0] - cx) / 64, (p[3][2] - cz) / 64}, {(p[2][0] - cx) / 64, (p[2][2] - cz) / 64}}; face_(q, w, 3, cap, 0, M_TEX); }
    }
}
static void dome(float cx, float cz, float r, float y, float up_, float from, int n, int m, const struct tex *t) {   /* from: where it starts, -1 the bottom of a ball, 0 its middle */
    for (int j = 0; j < m; j++) { float a = mixf(from, 1, (float)j / (float)m) * 4096, b = mixf(from, 1, (float)(j + 1) / (float)m) * 4096; cyl(cx, cz, r * fcs(a), r * fcs(b), y + up_ * fsn(a), y + up_ * fsn(b), n, t, 0, (float)n / 4, (float)j, (float)(j + 1), 0); }
}
static void gable(float x0, float z0, float x1, float z1, float y, float h, const struct tex *roof, const struct tex *end) {   /* a pitched roof, its ridge along x */
    float o = 4, zm = (z0 + z1) * .5f, L = (x1 - x0) / 32, p[4][3] = {{x0 - o, y - 2, z1 + o}, {x1 + o, y - 2, z1 + o}, {x1 + o, y + h, zm}, {x0 - o, y + h, zm}}, q[4][3] = {{x1 + o, y - 2, z0 - o}, {x0 - o, y - 2, z0 - o}, {x0 - o, y + h, zm}, {x1 + o, y + h, zm}}, uv[4][2] = {{0, 1}, {L, 1}, {L, 0}, {0, 0}};
    face_(p, uv, 4, roof, 0, M_TEX); face_(q, uv, 4, roof, 0, M_TEX);
    float a[3][3] = {{x1, y, z1}, {x1, y, z0}, {x1, y + h, zm}}, b[3][3] = {{x0, y, z0}, {x0, y, z1}, {x0, y + h, zm}}, w[3][2] = {{0, .1f}, {.3f, .1f}, {.15f, 0}}; face_(a, w, 3, end, 0, M_TEX); face_(b, w, 3, end, 0, M_TEX);
}
static void thing(float x, float z, float h, int kind, int a) { if (nth < MAXTH) { struct thing t = {x, z, h, (u8)kind, (u8)a}; things[nth++] = t; } }
static float building(float x0, float z0, float x1, float z1, int floors, int style, int sh, int s) {   /* shops (sh 0 to 2, -1 for none) under so many floors; its height */
    float g = sh >= 0 ? 38 : 0, h = g + 32.f * (float)floors; const struct tex *d = fac[style][0], *n = fac[style][1]; float ou = (float)(h32((u32)s) & 3) * .25f, ov = (float)(h32((u32)s) >> 4 & 3) * .25f;
    float c[4][4] = {{x0, z1, x1, z1}, {x1, z0, x0, z0}, {x1, z1, x1, z0}, {x0, z0, x0, z1}};
    for (int k = 0; k < 4; k++) {
        float *e = c[k], len = fab(e[2] - e[0]) + fab(e[3] - e[1]), bays = (float)(int)(len / 26 + .5f) * .25f, at = (float)(h32((u32)(s * 5 + k)) & 3) * .25f; if (bays < .25f) bays = .25f;
        if (sh >= 0) wall(e[0], e[1], e[2], e[3], 0, 38, at, at + (float)(int)(len / 52 + .6f) * .25f, 1, 0, shop[sh][0], shop[sh][1]);
        for (float y = g, st = 96; y < h; st *= 1.5f) { float y2 = y + (float)(int)(st / 32) * 32; if (h - y2 < 64) y2 = h; wall(e[0], e[1], e[2], e[3], y, y2, ou, ou + bays, ov - (y - g) / 128, ov - (y2 - g) / 128, d, n); y = y2; }
    }
    const struct tex *rim = flat(style == F_BRICK ? 0xC9BDAE : style == F_BROWN ? 0xB7A894 : style == F_STONE ? 0xDCCFB8 : style == F_WHITE ? 0xF2F4F6 : style == F_GREY ? 0xD9DEE2 : 0x8C98A2);
    float o = style <= F_BROWN || style == F_STONE ? 3 : 1; box(x0 - o, z0 - o, x1 + o, z1 + o, h - 2, h + 5, rim, 0, 64, 64); flatq(x0 - o, z0 - o, x1 + o, z1 + o, h + 5, troof, M_TEX);
    if (o > 1) { float p[4][3] = {{x0 - o, h - 2, z0 - o}, {x1 + o, h - 2, z0 - o}, {x1 + o, h - 2, z1 + o}, {x0 - o, h - 2, z1 + o}}, uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}; face_(p, uv, 4, rim, 0, M_TEX); }
    float w = x1 - x0, l = z1 - z0; if (w > 40 && l > 40) box(x0 + w * .3f, z0 + l * .3f, x0 + w * .6f, z0 + l * .55f, h + 5, h + 19, flat(0x9AA0A6), troof, 64, 64);
    shade_box(x0, z0, x1, z1, h + 5); return h;
}
static void signboard(float ax, float az, float bx_, float bz_, float y, float h, int i) { float nx = bz_ - az, nz = ax - bx_, l = fsq(nx * nx + nz * nz); nx = nx / l * -1.2f; nz = nz / l * -1.2f; wall(ax + nx, az + nz, bx_ + nx, bz_ + nz, y, y + h, 0, 1, 1, 0, tsign[i], 0); }

/* ---- blocks ---- */
static int land(int r, int c) { if (r < 0 || r >= ROWS || c < 0) return 0; return (c >= COLS ? (MAP[r][COLS - 1] == 'W' ? 'W' : 'B') : MAP[r][c]) != 'W'; }
static void street(float X, float Z, int s) {   /* the road on the north and west of the block, its paint, the kerb and the sidewalk round the lot */
    flatq(X, Z, X + 262, Z + A1, 0, tasph, M_GROUND); flatq(X, Z + A1, X + A1, Z + 262, 0, tasph, M_GROUND);
    const struct tex *y = flat(0xD9B23C), *w = flat(0xE4E6E8);
    for (int k = -1; k <= 1; k += 2) { float o = 43 + 1.6f * (float)k; flatq(X + 104, Z + o - .8f, X + 242, Z + o + .8f, .14f, y, M_GROUND); flatq(X + o - .8f, Z + 104, X + o + .8f, Z + 242, .14f, y, M_GROUND); }
    for (int k = 0; k < 2; k++) { float o = k ? 64.5f : 21.5f; flatq(X + 104, Z + o - .5f, X + 242, Z + o + .5f, .14f, w, M_GROUND); flatq(X + o - .5f, Z + 104, X + o + .5f, Z + 242, .14f, w, M_GROUND); }
    flatq(X + 242, Z + 44, X + 245, Z + 64, .14f, w, M_GROUND); flatq(X + 101, Z + 22, X + 104, Z + 42, .14f, w, M_GROUND); flatq(X + 44, Z + 101, X + 64, Z + 104, .14f, w, M_GROUND); flatq(X + 22, Z + 242, X + 42, Z + 245, .14f, w, M_GROUND);
    for (int k = 0; k < 4; k++) {   /* zebra crossings on the four sides of the junctions this block touches */
        float x0 = k == 0 ? X + 87 : k == 1 ? X + 248 : X + 3, z0 = k < 2 ? Z + 3 : k == 2 ? Z + 87 : Z + 248, L = 80, p[4][3], uv[4][2] = {{0, 0}, {1, 0}, {1, 7}, {0, 7}};
        for (int i = 0; i < 4; i++) { float a = i == 1 || i == 2 ? 11 : 0, b = i > 1 ? L : 0; p[i][0] = x0 + (k < 2 ? a : b); p[i][1] = .12f; p[i][2] = z0 + (k < 2 ? b : a); }
        float t0 = tzeb->world; (void)t0; face_(p, uv, 4, tzeb, 0, M_TEX); faces[nface - 1].n[0] = 0; faces[nface - 1].n[1] = 1; faces[nface - 1].n[2] = 0; for (int i = 0; i < 4; i++) { faces[nface - 1].s[i] = 2; faces[nface - 1].ao[i] = 255; }
    }
    flatq(X + A1, Z + A1, X + 262, Z + LOT0, 1.5f, twalk, M_GROUND); flatq(X + A1, Z + LOT1, X + 262, Z + 262, 1.5f, twalk, M_GROUND); flatq(X + A1, Z + LOT0, X + LOT0, Z + LOT1, 1.5f, twalk, M_GROUND); flatq(X + LOT1, Z + LOT0, X + 262, Z + LOT1, 1.5f, twalk, M_GROUND);
    const struct tex *k = flat(0xC4C7C9); wall(X + A1, Z + 262, X + 262, Z + 262, 0, 1.5f, 0, 4, 0, 1, k, 0); wall(X + 262, Z + A1, X + A1, Z + A1, 0, 1.5f, 0, 4, 0, 1, k, 0); wall(X + 262, Z + 262, X + 262, Z + A1, 0, 1.5f, 0, 4, 0, 1, k, 0); wall(X + A1, Z + A1, X + A1, Z + 262, 0, 1.5f, 0, 4, 0, 1, k, 0);
    (void)s;
}
static void furniture(float X, float Z, int s, float leafy, int cherry) {
    static const short T[12][2] = {{112, 87}, {170, 87}, {228, 87}, {87, 112}, {87, 160}, {87, 236}, {112, 259}, {160, 259}, {232, 259}, {259, 112}, {259, 180}, {259, 236}};
    for (int i = 0; i < 12; i++) if (h01(s, i, 21) < leafy) thing(X + (float)T[i][0], Z + (float)T[i][1], 42 + 14 * h01(s, i, 22), h01(s, i / 3, 23) < (float)cherry * .01f, i);
    thing(X + 140, Z + 86, 54, 3, 3); thing(X + 86, Z + 200, 54, 3, 2); thing(X + 200, Z + 260, 54, 3, 1); thing(X + 260, Z + 140, 54, 3, 0);
    if (h01(s, 3, 24) < .6f) thing(X + 108, Z + 90, 7, 4, 0); if (h01(s, 4, 24) < .4f) thing(X + 196, Z + 96, 5, 5, 0);
}
static void edges(float X, float Z, int r, int c, float y) {   /* a seawall where land meets water */
    const struct tex *k = flat(0x8C9094);
    if (!land(r + 1, c)) wall(X, Z + 262, X + 262, Z + 262, -9, y, 0, 4, 1, 0, k, 0); if (!land(r - 1, c)) wall(X + 260, Z, X, Z, -9, y, 0, 4, 1, 0, k, 0);
    if (!land(r, c + 1)) wall(X + 262, Z + 262, X + 262, Z, -9, y, 0, 4, 1, 0, k, 0); if (!land(r, c - 1)) wall(X, Z, X, Z + 262, -9, y, 0, 4, 1, 0, k, 0);
}
static void bridge(float X, float Z, int r, int c) {   /* the road over the water, rails, piers; Lions Gate and Burrard get their towers */
    const struct tex *con = flat(0x9A9C9A), *g = flat(0x5E8A6E), *rail = flat(r < 2 ? 0x5E8A6E : 0xB4B8BA);
    flatq(X - 2, Z, X + 88, Z + 262, 0, tasph, M_GROUND); for (int k = -1; k <= 1; k += 2) { float o = 43 + 1.6f * (float)k; flatq(X + o - .8f, Z, X + o + .8f, Z + 262, .14f, flat(0xD9B23C), M_GROUND); }
    wall(X + 88, Z + 262, X + 88, Z, -6, 1, 0, 4, 1, 0, con, 0); wall(X - 2, Z, X - 2, Z + 262, -6, 1, 0, 4, 1, 0, con, 0);
    for (int k = 0; k < 2; k++) { float x = k ? X + 86 : X - 2; box(x, Z, x + 2, Z + 262, 5, 7, rail, rail, 64, 64); for (int i = 0; i < 9; i++) box(x, Z + 4 + (float)i * 29, x + 2, Z + 6 + (float)i * 29, 0, 5, rail, 0, 64, 64); }
    if (r > 1) { thing(X + 1, Z + 70, 54, 3, 0); thing(X + 85, Z + 190, 54, 3, 2); }
    if (r == 0 || r == 1) for (int k = 0; k < 2; k++) {
        float x = k ? X + 88 : X - 10, z = r ? Z + 60 : Z + 120, zo = r ? Z + 262 : Z; if (r || 1) { box(x, z - 5, x + 8, z + 5, -9, 170, g, g, 64, 64); shade_box(x, z - 5, x + 8, z + 5, 170); }
        for (int i = 0; i < 10; i++) { float a = (float)i / 10, b = (float)(i + 1) / 10, ya = 20 + 150 * (1 - a) * (1 - a), yb = 20 + 150 * (1 - b) * (1 - b), za = mixf(z, zo, a), zb_ = mixf(z, zo, b), p[4][3] = {{x + 4, ya - 1.5f, za}, {x + 4, yb - 1.5f, zb_}, {x + 4, yb + 1.5f, zb_}, {x + 4, ya + 1.5f, za}}, uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}; face_(p, uv, 4, g, 0, M_TEX); faces[nface - 1].mode = M_SEA; box(x + 3.6f, zb_ - .4f, x + 4.4f, zb_ + .4f, 6, yb, g, 0, 64, 64); }
    }
    if (r == 0 || r == 1) { float z = r ? Z + 60 : Z + 120; box(X - 2, z - 3, X + 88, z + 3, 150, 160, g, g, 64, 64); box(X - 2, z - 3, X + 88, z + 3, 70, 78, g, g, 64, 64); }
    if (r == 9 && c == 5) for (int k = 0; k < 2; k++) { float x = k ? X + 88 : X - 18; const struct tex *a = flat(0xC2BBA8), *d = flat(0x8E8675), *e = flat(0xD9D2BE); box(x, Z + 110, x + 16, Z + 150, -9, 60, a, a, 64, 64); box(x + 2, Z + 116, x + 14, Z + 144, 60, 78, a, a, 64, 64);   /* the Deco towers: ledges, pilasters, dark slits */
        for (int i = 0; i < 3; i++) { static const float LY[3] = {14, 56, 76}; float y = LY[i], o = i == 2 ? 1.f : -1.2f; box(x + o, Z + (i == 2 ? 115 : 108.8f), x + 16 - o, Z + (i == 2 ? 145 : 151.2f), y, y + 3, e, e, 64, 64); }
        for (int i = 0; i < 3; i++) { float z = Z + 117 + (float)i * 11; box(x - .5f, z, x + 16.5f, z + 4, 22, 50, d, d, 64, 64); } box(x + 5, Z + 109.5f, x + 11, Z + 150.5f, 22, 50, d, d, 64, 64); shade_box(x, Z + 110, x + 16, Z + 150, 78); }
    if (r > 1) for (int k = 0; k < 2; k++) box(X + (k ? 70.f : 6.f), Z + 120, X + (k ? 80.f : 16.f), Z + 140, -9, -1, con, 0, 64, 64);
}
static void house(float x0, float z0, int s) {
    int k = (int)(h01(s, 1, 31) * 4) & 3; float w = 50, l = 40, h = 26; const struct tex *d = thouse[k][0], *n = thouse[k][1];
    wall(x0, z0 + l, x0 + w, z0 + l, 1, h, 0, 1, 1, 0, d, n); wall(x0 + w, z0, x0, z0, 1, h, 0, 1, 1, 0, d, n); wall(x0 + w, z0 + l, x0 + w, z0, 1, h, 0, .4f, 1, 0, d, n); wall(x0, z0, x0, z0 + l, 1, h, 0, .4f, 1, 0, d, n);
    gable(x0, z0, x0 + w, z0 + l, h, 18, tshin[(k + s) & 3], d); box(x0 + 8, z0 + 8, x0 + 14, z0 + 14, h + 4, h + 22, flat(0x8E5446), flat(0x4A4D52), 64, 64); shade_box(x0, z0, x0 + w, z0 + l, h + 10);
}
static void block(int r, int c) {
    float X = (float)(c * BLOCK), Z = (float)(r * BLOCK), a = X + LOT0, b = Z + LOT0, e = X + LOT1, f = Z + LOT1, mx = X + 173, mz = Z + 173; int s = r * 37 + c * 101 + 7; char k = c < COLS ? MAP[r][c] : land(r, c) ? 'B' : 'W';
    if (k == 'W') return;
    if (k == 'R') { bridge(X, Z, r, c); return; }
    if (k == 'P' || k == 'Y') {
        flatq(X, Z, X + 260, Z + 260, 1, k == 'P' ? tgrass : tsand, M_GROUND); edges(X, Z, r, c, 1);
        if (k == 'P') { for (int i = 0; i < 20; i++) thing(X + 14 + 232 * h01(s, i, 1), Z + 14 + 232 * h01(s, i, 2), 60 + 50 * h01(s, i, 3), i % 5 == 4 ? 0 : 2, i); flatq(X, Z + 118, X + 260, Z + 138, 1.1f, twalk, M_GROUND); }
        else for (int i = 0; i < 6; i++) { float x = X + 30 + 190 * h01(s, i, 4), z = Z + 30 + 190 * h01(s, i, 5); box(x, z, x + 34, z + 5, 1, 6, flat(0xB59B78), flat(0xC4AC8A), 64, 64); }
        return;
    }
    street(X, Z, s); edges(X, Z, r, c, 1.5f);
    int lawn = 0;
    if (k == 'C') { flatq(a, b, e, f, 1.5f, twalk, M_GROUND); box(a, b, e, f, 0, 26, fac[F_WHITE][0], flat(0xE9ECEE), 104, 128); shade_box(a, b, e, f, 40); signboard(a + 20, f, e - 20, f, 8, 14, 3); signboard(e - 20, b, a + 20, b, 8, 14, 3);
        const struct tex *w = flat(0xFAFBFC); for (int i = 0; i < 5; i++) { float x = a + 4 + (float)i * 28, x2 = x + 26, m = x + 13, z0 = b + 8, z1 = f - 8, zc = (z0 + z1) / 2, uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            for (int j = 0; j < 2; j++) { float za = j ? zc : z0, zb_ = j ? z1 : zc, ya = j ? 58 : 84, yb = j ? 84 : 58, p[4][3] = {{x2, 26, zb_}, {x2, 26, za}, {m, j ? ya : ya, za}, {m, yb, zb_}}, q[4][3] = {{x, 26, za}, {x, 26, zb_}, {m, yb, zb_}, {m, ya, za}}; face_(p, uv, 4, w, 0, M_TEX); face_(q, uv, 4, w, 0, M_TEX); }
            float t0[3][3] = {{x, 26, z1}, {x2, 26, z1}, {m, 84, z1}}, t1[3][3] = {{x2, 26, z0}, {x, 26, z0}, {m, 84, z0}}; face_(t0, uv, 3, w, 0, M_TEX); face_(t1, uv, 3, w, 0, M_TEX); } }
    else if (k == 'S' || k == 'O') { const struct tex *w = flat(k == 'S' ? 0xF4F6F8 : 0xB9C0C6); flatq(a, b, e, f, 1.5f, twalk, M_GROUND); cyl(mx, mz, 70, 72, 0, 46, 20, fac[k == 'S' ? F_GREY : F_BLUE][0], fac[k == 'S' ? F_GREY : F_BLUE][1], 4, 0, -.36f, 0); cyl(mx, mz, 74, 74, 46, 54, 20, w, 0, 8, 1, 0, 0); dome(mx, mz, 74, 54, k == 'S' ? 22 : 12, 0, 20, 3, w); shade_box(mx - 60, mz - 60, mx + 60, mz + 60, 60);
        if (k == 'S') for (int i = 0; i < 18; i++) { float t = (float)i * 910, x = mx + 74 * fcs(t), z = mz + 74 * fsn(t); box(x - 1, z - 1, x + 1, z + 1, 50, 92, w, w, 64, 64); } signboard(mx - 40, f + .5f, mx + 40, f + .5f, 22, 12, k == 'S' ? 4 : 8); signboard(mx + 40, b - .5f, mx - 40, b - .5f, 22, 12, k == 'S' ? 4 : 8); }
    else if (k == 'E') { flatq(a, b, e, f, 1.5f, twalk, M_GROUND); cyl(mx, mz, 64, 64, 0, 20, 16, fac[F_WHITE][0], fac[F_WHITE][1], 4, 0, -.3f, flat(0xE9ECEE)); dome(mx, mz, 50, 62, 50, -.8f, 16, 8, tgeo); shade_box(mx - 42, mz - 42, mx + 42, mz + 42, 100); signboard(mx - 40, f, mx + 40, f, 6, 11, 5); signboard(mx + 40, b, mx - 40, b, 6, 11, 5); }
    else if (k == 'H') { building(a, b, e, f, 2, F_GREY, 1, s); building(mx - 34, mz - 34, mx + 34, mz + 34, 14, F_GREY, -1, s + 1); const struct tex *w = flat(0xC9CED3); cyl(mx, mz, 40, 66, 448, 466, 20, w, 0, 4, 1, 0, 0); cyl(mx, mz, 66, 66, 466, 490, 20, fac[F_DARK][0], fac[F_DARK][1], 4, 0, -.2f, 0); cyl(mx, mz, 70, 60, 490, 500, 20, w, 0, 4, 1, 0, troof); box(mx - 3, mz - 3, mx + 3, mz + 3, 500, 640, flat(0xB8402E), 0, 64, 64); shade_box(mx - 55, mz - 55, mx + 55, mz + 55, 500); }
    else if (k == 'L' || k == 'A') { const struct tex *cu = flat(0x7FB39A), *st = flat(0xDCCFB8); flatq(a, b, e, f, 1.5f, tgrass, M_GROUND); building(a + 4, b + 30, e - 4, b + 84, 2, F_STONE, -1, s); building(mx - 24, b + 24, mx + 24, b + 92, 3, F_STONE, -1, s + 2); cyl(mx, b + 58, 18, 18, 100, 124, 14, st, 0, 4, 1, 0, 0); dome(mx, b + 58, 19, 124, 24, 0, 14, 5, cu); box(mx - 1, b + 57, mx + 1, b + 59, 148, 164, flat(0xD9B23C), 0, 64, 64);
        if (k == 'L') for (int i = 0; i < 2; i++) { float x = i ? e - 18 : a + 18; cyl(x, b + 57, 9, 9, 69, 80, 10, st, 0, 4, 1, 0, 0); dome(x, b + 57, 10, 80, 12, 0, 10, 3, cu); } for (int i = 0; i < 6; i++) { float x = mx - 22 + (float)i * 8.4f; cyl(x, b + 98, 2, 2, 1, 66, 8, st, 0, 1, 1, 0, 0); } box(mx - 26, b + 92, mx + 26, b + 102, 66, 74, st, st, 64, 64); flatq(mx - 10, b + 102, mx + 10, f, 1.6f, twalk, M_GROUND); for (int i = 0; i < 4; i++) thing(a + 16 + (float)(i & 1) * 112, b + 106 + (float)(i / 2) * 24, 40, i & 1, i); lawn = 1; }
    else if (k == 'I') { flatq(a, b, e, f, 1.5f, twalk, M_GROUND); for (int i = 0; i < 3; i++) { float z = b + 2 + (float)i * 48; box(a + 4, z, e - 4, z + 42, 0, 34, tshed[i], 0, 32, 32); gable(a + 4, z, e - 4, z + 42, 34, 16, flat(0x8A9299), tshed[i]); shade_box(a + 4, z, e - 4, z + 42, 42); } signboard(a + 14, f - 1.5f, e - 14, f - 1.5f, 14, 16, 6); signboard(e - 14, b + 1.5f, a + 14, b + 1.5f, 14, 16, 6); }
    else if ((r == 10 && c < 9) || (r == 11 && c < 12) || (r >= 14 && k == 'B' && (c == 3 || r == 16))) { flatq(a, b, e, f, 1.5f, tgrass, M_GROUND); house(a + 10, b + 12, s); house(a + 84, b + 12, s + 1); house(a + 10, f - 52, s + 2); house(a + 84, f - 52, s + 3); thing(a + 72, b + 30, 44, s & 1, 0); thing(a + 72, f - 30, 48, 0, 1); lawn = 1; }
    else {
        float h = h01(r, c, 40), g = h01(r, c, 41); flatq(a, b, e, f, 1.5f, twalk, M_GROUND);
        if (k == 'G' || (r <= 5 && c >= 10) || r >= 10) {   /* Gastown and Main Street: brick, shoulder to shoulder */
            float m = a + 48 + 50 * h, n = b + 48 + 50 * g; int f0 = 2 + (int)(h01(s, 1, 42) * 4), f1 = 2 + (int)(h01(s, 2, 42) * 4), f2 = 2 + (int)(h01(s, 3, 42) * 4), f3 = 2 + (int)(h01(s, 4, 42) * 3);
            building(a, b, m, n, f0, F_BRICK, 0, s); building(m, b, e, n, f1, h > .5f ? F_STONE : F_BROWN, 2, s + 1); building(a, n, m, f, f2, g > .5f ? F_GREY : F_BROWN, 1, s + 2); building(m, n, e, f, f3, F_BRICK, 0, s + 3);
        } else if (c >= 5 && c <= 9 && r >= 3 && r <= 7) {   /* the middle of town: a tower on its podium, or two */
            static const u8 G[6] = {F_TEAL, F_BLUE, F_GREY, F_DARK, F_WHITE, F_TEAL}; int st = G[(int)(h * 6) % 6], fl = 9 + (int)(g * 13); building(a, b, e, f, 1 + (s & 1), h > .6f ? F_BRICK : F_GREY, h > .6f ? 0 : 1, s);
            if (g > .55f) building(a + 22, b + 22, e - 22, f - 22, fl, st, -1, s + 1); else { building(a + 6, b + 8, mx - 6, f - 30, fl, st, -1, s + 1); building(mx + 6, b + 34, e - 6, f - 8, fl * 2 / 3, G[(int)(g * 12) % 6], -1, s + 2); }
        } else if (h > .30f) {   /* the West End, Yaletown: flats with balconies over a low row */
            building(a, b, e, b + 46, 1 + (s & 1), g > .5f ? F_BRICK : F_GREY, g > .5f ? 2 : 1, s); building(a + 16, b + 60, mx - 8, f - 8, 5 + (int)(g * 8), F_WHITE, -1, s + 1); building(mx + 10, b + 58, e - 4, f - 12, 4 + (int)(h * 7), g > .4f ? F_WHITE : F_TEAL, -1, s + 2);
        } else { building(a, b, e, mz - 4, 3, F_BROWN, 2, s); building(a, mz + 4, mx, f, 4, F_GREY, 1, s + 1); building(mx + 4, mz + 4, e, f, 2, F_BRICK, 0, s + 2); }
    }
    furniture(X, Z, s, lawn ? .85f : r <= 7 && c >= 5 && c <= 9 ? .42f : .6f, c < 5 ? 60 : 24);
    for (int i = 0; i < NSTORE; i++) if (STX[i] / BLOCK == c && STY[i] / BLOCK == r) { if (STY[i] % BLOCK < LOT0) signboard((float)STX[i] + 26, b, (float)STX[i] - 26, b, 27, 9, 1); else signboard(a, (float)STY[i] - 26, a, (float)STY[i] + 26, 27, 9, 1); }
    if (GUN_X / BLOCK == c && GUN_Y / BLOCK == r) signboard((float)GUN_X + 34, b, (float)GUN_X - 34, b, 27, 9, 0);
    if (BAY_X / BLOCK == c && BAY_Y / BLOCK == r) { signboard(a, (float)BAY_Y - 34, a, (float)BAY_Y + 34, 27, 9, 2); wall(a - .8f, (float)BAY_Y - 24, a - .8f, (float)BAY_Y + 24, 0, 25, 0, 1, 1, 0, flat(0x23262B), 0); }
    if (c == COLS) for (int i = 0; i < 2; i++) { float z = Z + 8 + (float)i * 38; box(X - 6, z, X - 2, z + 32, 0, 9, flat(0xB9BDBF), flat(0xB9BDBF), 64, 64); signboard(X - 6, z, X - 6, z + 32, 10, 5, 9); }
}

/* ---- light that stays put ---- */
static int hidden(const float q[3], int r0, int c0) {   /* a building between here and the sun */
    for (int r = r0; r <= r0 + 4 && r < ROWS; r++) for (int c = c0; c >= c0 - 4 && c >= 0; c--) {
        if (r < 0 || c >= VC || q[1] > blk[r][c].top) continue;
        for (int i = blk[r][c].b0; i < blk[r][c].b1; i++) {
            const struct bx *b = &bxs[i]; float t0 = 0, t1 = 1e9f, a = (b->x1 - q[0]) / SUNX, d = (b->x0 - q[0]) / SUNX; t0 = fmx(t0, a); t1 = fmn(t1, d); a = (b->z0 - q[2]) / SUNZ; d = (b->z1 - q[2]) / SUNZ; t0 = fmx(t0, a); t1 = fmn(t1, d);
            if (t0 < t1 && q[1] + t0 * SUNY < b->h) return 1;
        }
    }
    return 0;
}
static void light_maps(void) {
    u8 *m = lsun; for (int i = 0; i < LMW * LMH; i++) { m[i] = 255; llamp[i] = 0; }
    for (int i = 0; i < nbx; i++) {   /* a building's shadow: its foot dragged away from the sun */
        const struct bx *b = &bxs[i]; float ox = -SUNX / SUNY * b->h, oz = -SUNZ / SUNY * b->h; int x0 = (int)(b->x0 / 4), x1 = (int)((b->x1 + ox) / 4) + 1, z0 = (int)((b->z0 + oz) / 4), z1 = (int)(b->z1 / 4) + 1; if (x0 < 0) x0 = 0; if (z0 < 0) z0 = 0; if (x1 > LMW) x1 = LMW; if (z1 > LMH) z1 = LMH;
        for (int z = z0; z < z1; z++) { float Z = (float)z * 4 + 2, a = (Z - b->z1) / oz, d = (Z - b->z0) / oz, p = fmx(0, fmn(a, d)), q = fmn(1, fmx(a, d)); if (p > q) continue; int xa = (int)((b->x0 + p * ox) / 4), xb = (int)((b->x1 + q * ox) / 4) + 1; if (xa < x0) xa = x0; if (xb > x1) xb = x1; for (int x = xa; x < xb; x++) { float X = (float)x * 4 + 2, e = fmx(p, (X - b->x1) / ox), g = fmn(q, (X - b->x0) / ox); if (e <= g) m[z * LMW + x] = 0; } }
    }
    for (int i = 0; i < nth; i++) {
        const struct thing *t = &things[i]; int lamp_ = t->kind == 3; if (t->kind > 3) continue;
        float R = lamp_ ? 84 : t->kind == 2 ? 16 : 18, h = lamp_ ? 0 : t->h * .7f, ox = lamp_ ? (t->a == 0 ? 14.f : t->a == 2 ? -14.f : 0) : -SUNX / SUNY * h, oz = lamp_ ? (t->a == 1 ? 14.f : t->a == 3 ? -14.f : 0) : -SUNZ / SUNY * h, X = t->x + ox, Z = t->z + oz;
        for (int z = (int)((Z - R) / 4); z <= (int)((Z + R) / 4); z++) for (int x = (int)((X - R) / 4); x <= (int)((X + R) / 4); x++) if (x >= 0 && z >= 0 && x < LMW && z < LMH) {
            float dx = (float)x * 4 + 2 - X, dz = (float)z * 4 + 2 - Z, d = 1 - (dx * dx + dz * dz) / (R * R); if (d <= 0) continue;
            u8 *p = (lamp_ ? llamp : m) + z * LMW + x; if (lamp_) { int v = *p + (int)(d * d * 240); *p = (u8)(v > 255 ? 255 : v); } else { int v = (int)(255 * (1 - fmn(1, d * 2.2f) * (.55f + .25f * h01(x, z, 8)))); if (v < *p) *p = (u8)v; }
        }
    }
    for (int n = 0; n < 2; n++) {   /* softened */
        for (int z = 0; z < LMH; z++) { u8 *r = m + z * LMW; int p = r[0]; for (int x = 1; x < LMW - 1; x++) { int o = r[x]; r[x] = (u8)((p + 2 * o + r[x + 1]) >> 2); p = o; } }
        for (int x = 0; x < LMW; x++) { int p = m[x]; for (int z = 1; z < LMH - 1; z++) { u8 *r = m + z * LMW + x; int o = *r; *r = (u8)((p + 2 * o + r[LMW]) >> 2); p = o; } }
    }
}
static int city_build(void) {   /* 0 when there was no memory */
    faces = grab(sizeof *faces * MAXFACE); bxs = grab(sizeof *bxs * MAXBX); things = grab(sizeof *things * MAXTH); lsun = grab(LMW * LMH); llamp = grab(LMW * LMH);
    if (!faces || !bxs || !things || !lsun || !llamp) return 0;
    anton_ = art("anton"); textures(); if (!tsign[9]) return 0;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < VC; c++) {
        blk[r][c].f0 = nface; blk[r][c].b0 = nbx; blk[r][c].t0 = nth; block(r, c); blk[r][c].f1 = nface; blk[r][c].b1 = nbx; blk[r][c].t1 = nth;
        float top = 60; for (int i = blk[r][c].b0; i < nbx; i++) top = fmx(top, bxs[i].h); if (MAP[r][c < COLS ? c : 0] == 'R') top = 180; blk[r][c].top = top;
    }
    light_maps();
    for (int i = 0; i < nface; i++) {
        struct face *f = &faces[i]; if (f->mode != M_TEX || f->s[0] <= 0) continue;
        if (f->s[0] == 2) { for (int k = 0; k < 4; k++) f->s[k] = map_at(lsun, f->p[k][0], f->p[k][2]); continue; }
        for (int k = 0; k < f->nv; k++) { float q[3]; for (int e = 0; e < 3; e++) { float m = (f->p[0][e] + f->p[1][e] + f->p[2][e]) / 3; q[e] = f->p[k][e] + (m - f->p[k][e]) * .04f + f->n[e] * .6f; } if (hidden(q, flo(q[2] / BLOCK), flo(q[0] / BLOCK))) f->s[k] = 0; }
    }
    (void)facing; return 1;
}
#endif
