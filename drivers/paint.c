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
    paint_rect(t, x, y, w, h, 0xFF767676u);   /* the theme's 1 px frame (Z at a zoom), whatever width the border has */
    paint_rect(t, x + U(1), y + U(1), w - U(2), h - U(2), it->color ? it->color : 0xFFFFFFFFu);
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
        case LAY_RECT: box(t, it, &x, &y, &w, &h); paint_rect(t, x, y, w, h, it->color); break;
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
        case LAY_IMAGE: box(t, it, &x, &y, &w, &h); if (cb->image) cb->image(cb->u, it->node, x, y, w, h, t); break;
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
