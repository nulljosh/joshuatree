/* paint.c (25.3.0): layout.c's items to pixels. See paint.h. Edges are snapped the way a browser snaps them: a box's left
   and right edges round to the nearest pixel each, so neighbours share an edge and never leave a gap. */
#include "paint.h"

#define FX CSS_FX
static int Z = 2;   /* the target's zoom while paint runs: half buffer pixels per CSS px (26.20.0: 3 is one and a half) */
static int U(int n) { return (n * Z + 1) / 2; }   /* n CSS px in buffer pixels */
static int px(int v) { v *= Z; return v >= 0 ? (v + FX) / (2 * FX) : -((-v + FX) / (2 * FX)); }   /* 1/64 CSS px to the nearest whole buffer px */

void paint_rect(const struct paint_target *t, int x, int y, int w, int h, unsigned c) {
    unsigned a = c >> 24;
    if (!a || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > t->w ? t->w : x + w, y1 = y + h > t->h ? t->h : y + h;
    for (int j = y0; j < y1; j++) {
        unsigned *row = t->px + (long)j * t->pitch;
        if (a == 255) { for (int i = x0; i < x1; i++) row[i] = c & 0xFFFFFF; continue; }
        for (int i = x0; i < x1; i++) {
            unsigned d = row[i], r = ((c >> 16 & 255) * a + (d >> 16 & 255) * (255 - a)) / 255, g = ((c >> 8 & 255) * a + (d >> 8 & 255) * (255 - a)) / 255,
                     b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
            row[i] = r << 16 | g << 8 | b;
        }
    }
}
static void box(const struct paint_target *t, const struct lay_item *it, int *x, int *y, int *w, int *h) {
    int x0 = px(it->x) - t->sx, y0 = px(it->y) - t->sy, x1 = px(it->x + it->w) - t->sx, y1 = px(it->y + it->h) - t->sy;
    *x = x0; *y = y0; *w = x1 - x0; *h = y1 - y0;
    if (it->w > 0 && *w == 0) *w = 1;   /* a hairline border still shows */
    if (it->h > 0 && *h == 0) *h = 1;
}
static void disc(const struct paint_target *t, int cx2, int cy2, int r2, int ring, unsigned c) {   /* centre and radius in half pixels */
    for (int j = (cy2 - r2) / 2 - 1; j <= (cy2 + r2) / 2 + 1; j++)
        for (int i = (cx2 - r2) / 2 - 1; i <= (cx2 + r2) / 2 + 1; i++) {
            if (i < 0 || j < 0 || i >= t->w || j >= t->h) continue;
            int dx = 2 * i + 1 - cx2, dy = 2 * j + 1 - cy2, d = dx * dx + dy * dy;
            int in = d <= r2 * r2, inner = ring && d < (r2 - 2) * (r2 - 2);
            if (in && !inner) t->px[(long)j * t->pitch + i] = c & 0xFFFFFF;
        }
}
/* 26.26.0: border-radius. The corners' radii in buffer pixels, made to fit the box as CSS does. */
static int radii(const struct css_style *s, int w, int h, int r[4]) {
    int any = 0; if (!s) return 0;
    for (int i = 0; i < 4; i++) { r[i] = s->round_pct >> i & 1 ? (int)((long)(w < h ? w : h) * s->round[i] / (100 * FX)) : px(s->round[i]); any |= r[i]; }
    for (int i = 0; i < 4; i++) { int j = (i + 1) & 3, side = i & 1 ? h : w, sum = r[i] + r[j]; if (sum > side && sum > 0) for (int q = 0; q < 4; q++) r[q] = (int)((long)r[q] * side / sum); }
    return any;
}
static int cover(int i, int j, int w, int h, const int r[4]) {   /* how much of pixel i, j of a w by h box is inside its round corners: 0 to 256 */
    int top = 2 * j < h, left = 2 * i < w, q = r[top ? left ? 0 : 1 : left ? 3 : 2], a = left ? i : w - 1 - i, b = top ? j : h - 1 - j;
    if (a < 0 || b < 0) return 0;
    if (a >= q || b >= q) return 256;
    long dx = 2 * (q - a) - 1, dy = 2 * (q - b) - 1, v = 128 + (4L * q * q - dx * dx - dy * dy) * 32 / q;
    return v < 0 ? 0 : v > 256 ? 256 : (int)v;
}
static unsigned mix(unsigned d, unsigned c, unsigned a) {   /* c over d, a of 255 */
    return (((c >> 16 & 255) * a + (d >> 16 & 255) * (255 - a)) / 255) << 16 | (((c >> 8 & 255) * a + (d >> 8 & 255) * (255 - a)) / 255) << 8 | ((c & 255) * a + (d & 255) * (255 - a)) / 255;
}
static void round_rect(const struct paint_target *t, int x, int y, int w, int h, const int r[4], int ring, unsigned c) {   /* filled, or a border ring pixels wide */
    int R = 0, in[4]; for (int i = 0; i < 4; i++) { if (r[i] > R) R = r[i]; in[i] = r[i] > ring ? r[i] - ring : 0; }
    if (ring > R) R = ring;
    if (2 * R > h) R = (h + 1) / 2;
    if (2 * R > w) R = (w + 1) / 2;
    if (ring) {
        paint_rect(t, x + R, y, w - 2 * R, ring, c); paint_rect(t, x + R, y + h - ring, w - 2 * R, ring, c);
        paint_rect(t, x, y + R, ring, h - 2 * R, c); paint_rect(t, x + w - ring, y + R, ring, h - 2 * R, c);
    } else { paint_rect(t, x + R, y, w - 2 * R, R, c); paint_rect(t, x, y + R, w, h - 2 * R, c); paint_rect(t, x + R, y + h - R, w - 2 * R, R, c); }
    for (int j = 0; j < h; j++) {
        if (j == R && h - R > j) j = h - R;
        if (y + j < 0 || y + j >= t->h) continue;
        unsigned *row = t->px + (long)(y + j) * t->pitch;
        for (int i = 0; i < w; i++) {
            if (i == R && w - R > i) i = w - R;
            if (i >= w || x + i < 0 || x + i >= t->w) continue;
            int v = cover(i, j, w, h, r); if (ring) v -= cover(i - ring, j - ring, w - 2 * ring, h - 2 * ring, in);
            if (v > 0) row[x + i] = mix(row[x + i], c, (c >> 24) * (unsigned)v / 256);
        }
    }
}
#define CORNER 64   /* the most of a picture's corner that is rounded, in buffer pixels */
static unsigned kept[4][CORNER * CORNER];
static void corners(const struct paint_target *t, int x, int y, int w, int h, const int r[4], int back) {   /* a picture's corners: what is under them is kept, and put back round them */
    for (int q = 0; q < 4; q++) { int n = r[q] < CORNER ? r[q] : CORNER;
        for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
            int a = q == 1 || q == 2 ? w - 1 - i : i, b = q >= 2 ? h - 1 - j : j, X = x + a, Y = y + b; if (X < 0 || Y < 0 || X >= t->w || Y >= t->h) continue;
            unsigned *p = &t->px[(long)Y * t->pitch + X], *was = &kept[q][j * CORNER + i];
            if (!back) *was = *p; else *p = mix(*was, *p, (unsigned)cover(a, b, w, h, r) * 255 / 256); } }
}
/* 26.26.0: pictures. ch 1 to 4: bytes of grey, grey and alpha, RGB, RGBA; 0: words of 0xTTRRGGBB, T how see-through (0 solid). */
static void texel(const void *p, int ch, long i, unsigned c[4]) {   /* red, green, blue, how solid */
    if (!ch) { unsigned v = ((const unsigned *)p)[i]; c[0] = v >> 16 & 255; c[1] = v >> 8 & 255; c[2] = v & 255; c[3] = 255 - (v >> 24); return; }
    const unsigned char *q = (const unsigned char *)p + i * ch; c[0] = q[0]; c[1] = q[ch >= 3 ? 1 : 0]; c[2] = q[ch >= 3 ? 2 : 0]; c[3] = ch == 4 ? q[3] : ch == 2 ? q[1] : 255;
}
static unsigned sample(const void *p, int ch, int sw, int sh, int i, int j, int w, int h) {   /* pixel i, j of it drawn w by h: made smaller, the mean of what it covers; made larger, between the four nearest. 0xTTRRGGBB */
    unsigned long s[4] = { 0 }, n = 0; unsigned c[4];
    if (sw == w && sh == h) { texel(p, ch, (long)j * sw + i, c); return (255 - c[3]) << 24 | c[0] << 16 | c[1] << 8 | c[2]; }
    if (sw >= w && sh >= h) {
        int x0 = (int)((long)i * sw / w), x1 = (int)((long)(i + 1) * sw / w), y0 = (int)((long)j * sh / h), y1 = (int)((long)(j + 1) * sh / h); if (x1 == x0) x1++; if (y1 == y0) y1++;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++, n++) { texel(p, ch, (long)y * sw + x, c); for (int k = 0; k < 3; k++) s[k] += c[k] * c[3]; s[3] += c[3]; }
    } else {
        long fx = (2l * i + 1) * sw * 128 / w - 128, fy = (2l * j + 1) * sh * 128 / h - 128; if (fx < 0) fx = 0; if (fy < 0) fy = 0;
        int x0 = (int)(fx >> 8), y0 = (int)(fy >> 8); fx &= 255; fy &= 255; if (x0 >= sw) x0 = sw - 1; if (y0 >= sh) y0 = sh - 1;
        for (int q = 0; q < 4; q++) { int x = x0 + (q & 1), y = y0 + (q >> 1); unsigned long g = (unsigned long)((q & 1 ? fx : 256 - fx) * (q >> 1 ? fy : 256 - fy)); if (x >= sw) x = sw - 1; if (y >= sh) y = sh - 1; texel(p, ch, (long)y * sw + x, c); for (int k = 0; k < 3; k++) s[k] += c[k] * c[3] * g; s[3] += c[3] * g; }
        n = 65536;
    }
    if (!s[3]) return 0xFF000000u;
    for (int k = 0; k < 3; k++) c[k] = (unsigned)((s[k] + s[3] / 2) / s[3]);
    return (unsigned)(255 - (s[3] + n / 2) / n) << 24 | c[0] << 16 | c[1] << 8 | c[2];
}
void paint_shrink(const void *p, int ch, int sw, int sh, unsigned *o, int w, int h) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) *o++ = sample(p, ch, sw, sh, i, j, w, h); }
void paint_image(const struct paint_target *t, const void *p, int ch, int sw, int sh, int x, int y, int w, int h) {
    for (int j = y < 0 ? -y : 0; j < h && y + j < t->h; j++) {
        unsigned *row = t->px + (long)(y + j) * t->pitch;
        for (int i = x < 0 ? -x : 0; i < w && x + i < t->w; i++) { unsigned v = sample(p, ch, sw, sh, i, j, w, h), a = 255 - (v >> 24); row[x + i] = a == 255 ? v : mix(row[x + i], v, a); }
    }
}
void paint_fit(const struct paint_target *t, const struct css_style *st, const void *p, int ch, int sw, int sh, int x, int y, int w, int h) {
    if (!st || !st->fit || sw <= 0 || sh <= 0) { paint_image(t, p, ch, sw, sh, x, y, w, h); return; }
    int W = w, H = (int)((long)w * sh / sw); if (st->fit == 1 ? H < h : H > h) { H = h; W = (int)((long)h * sw / sh); }
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w < t->w ? x + w : t->w, y1 = y + h < t->h ? y + h : t->h; if (x1 <= x0 || y1 <= y0) return;
    struct paint_target in = *t; in.px += (long)y0 * t->pitch + x0; in.w = x1 - x0; in.h = y1 - y0;   /* the box cuts off what does not fit */
    paint_image(&in, p, ch, sw, sh, x + (w - W) * (50 + st->fit_x) / 100 - x0, y + (h - H) * (50 + st->fit_y) / 100 - y0, W, H);
}
static void field(const struct paint_target *t, const struct lay_item *it, const struct paint_cb *cb) {
    int x, y, w, h; box(t, it, &x, &y, &w, &h);
    const struct css_style *s = it->st;
    int check = it->w == 13 * FX && it->h == 13 * FX && s->border_w[0] == 0;   /* a checkbox or a radio: layout gives them 13 x 13 and no border */
    if (check) {
        int on = cb->checked && cb->checked(cb->u, it->node), round = s->margin[3].v == 5 * FX;   /* a radio's left margin is 5 px */
        unsigned edge = on ? 0x0075FF : 0x767676;
        int c = U(13);   /* the centre, in half pixels from x and y */
        if (round) { disc(t, 2 * x + c, 2 * y + c, U(13), 0, edge); disc(t, 2 * x + c, 2 * y + c, U(11), 0, 0xFFFFFF); if (on) disc(t, 2 * x + c, 2 * y + c, U(7), 0, 0x0075FF); return; }
        paint_rect(t, x, y, w, h, 0xFF000000u | edge);
        paint_rect(t, x + U(1), y + U(1), w - U(2), h - U(2), on ? 0xFF0075FFu : 0xFFFFFFFFu);
        if (on) for (int i = 0; i < 4; i++) {
            paint_rect(t, x + U(3 + i), y + U(6 + i), U(1), U(2), 0xFFFFFFFFu); paint_rect(t, x + U(6 + i), y + U(8 - i), U(1), U(2), 0xFFFFFFFFu);
            paint_rect(t, x + U(9), y + U(5 - i), U(1), U(2), 0xFFFFFFFFu);
        }
        return;
    }
    int r[4] = { 0 }, own = s->border_style[0] < 7;   /* 26.26.0: the page gave it a border, or none: drawn as any box is */
    if (own) {
        int bw = s->border_w[0] ? px(s->border_w[0]) : 0; if (s->border_w[0] && !bw) bw = 1;
        radii(s, w, h, r); if (it->color >> 24) round_rect(t, x, y, w, h, r, 0, it->color);
        if (bw && s->border_c[0] >> 24) round_rect(t, x, y, w, h, r, bw, s->border_c[0]);
    } else {
    paint_rect(t, x, y, w, h, 0xFF767676u);   /* the theme's 1 px frame (Z at a zoom), whatever width the border has */
    paint_rect(t, x + U(1), y + U(1), w - U(2), h - U(2), it->color ? it->color : 0xFFFFFFFFu);
    }
    if (it->trail) for (int i = 0; i < 4; i++) {   /* a select's chevron */
        int ay = y + h / 2 + U(i - 2);
        paint_rect(t, x + w + U(i - 12), ay, U(1), U(2), 0xFF000000u); paint_rect(t, x + w - U(5 + i), ay, U(1), U(2), 0xFF000000u);
    }
    if (it->text && it->n && cb->text) {
        int lx = x + px(s->border_w[3] + s->padding[3].v);
        int button = it->color && (it->color & 0xFFFFFF) != 0xFFFFFF;   /* a button's label is centred by its padding */
        struct paint_target in = *t;   /* the text stays inside the field */
        if (x + w - U(2) < in.w) in.w = x + w - U(2);
        cb->text(cb->u, s, it->text, it->n, lx, px(it->base) - t->sy, it->lead ? 0xFF757575u : button ? s->color : 0xFF000000u, &in);
    }
}
void paint(const struct lay *o, const struct paint_target *t, const struct paint_cb *cb) {
    Z = t->zoom2 > 0 ? t->zoom2 : 2;
    int floats = 0; for (unsigned i = 0; i < o->count && !floats; i++) floats = o->it[i].lift;
    for (int pass = floats ? 0 : 3; pass < 4; pass += pass == 2 ? 2 : 1) for (unsigned i = 0; i < o->count; i++) {   /* with floats: the blocks' backgrounds, the floats, the rest */
        const struct lay_item *it = &o->it[i];
        if (pass < 3 && pass != (it->lift ? 1 : it->kind == LAY_RECT ? 0 : 2)) continue;
        int x, y, w, h;
        switch (it->kind) {
        case LAY_RECT: {
            box(t, it, &x, &y, &w, &h); int r[4], ring = it->lead ? px(it->lead) : 0; if (it->lead && !ring) ring = 1;
            if (it->trail && it->color >> 24 && w > 0 && h > 0 && radii(it->st, w, h, r)) round_rect(t, x, y, w, h, r, ring, it->color); else paint_rect(t, x, y, w, h, it->color);
            break;
        }
        case LAY_TEXT: {
            if (!it->st || !it->st->visible) break;
            int bx = px(it->x) - t->sx, base = px(it->base) - t->sy, fs = it->st->font_size;
            if (base + fs * Z / FX < 0 || base - fs * Z / FX > t->h) break;
            if (cb->text) cb->text(cb->u, it->st, it->text, it->n, bx, base, it->color, t);
            int thick = fs * Z / 32 > FX ? px(fs / 16) : 1, ww = px(it->x + it->w) - px(it->x);
            if (it->st->underline) paint_rect(t, bx, base + px(fs / 10), ww, thick, it->color);
            if (it->st->strike) paint_rect(t, bx, base - px(fs * 5 / 16), ww, thick, it->color);
            break;
        }
        case LAY_IMAGE: {
            box(t, it, &x, &y, &w, &h); int r[4], rd = cb->image && w > 0 && h > 0 && radii(it->st, w, h, r);
            if (rd) corners(t, x, y, w, h, r, 0);
            if (cb->image) cb->image(cb->u, it->node, x, y, w, h, t);
            if (rd) corners(t, x, y, w, h, r, 1);
            break;
        }
        case LAY_DISC: case LAY_CIRCLE: {
            box(t, it, &x, &y, &w, &h);
            int d2 = (it->w * Z + FX / 2) / FX;   /* the diameter in half pixels */
            disc(t, 2 * x + d2 / 2, 2 * y + d2 / 2, d2 / 2, it->kind == LAY_CIRCLE, it->color);
            break;
        }
        case LAY_SQUARE: box(t, it, &x, &y, &w, &h); paint_rect(t, x, y, w, h, it->color); break;
        case LAY_FIELD: field(t, it, cb); break;
        }
    }
}
