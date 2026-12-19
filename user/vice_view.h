/* vice_view: what the player sees of Vancouver Vice: the light of the hour, the camera behind the hero, the streets with everyone
 * in them, and the HUD, laid out like the Godot game's (user/vice.c includes it; user/vice3d.h does the drawing). */
static struct model m_hero[2] JT_DATA = {{0, 0, 0, 0, 0, 0}}, m_ped[6] JT_DATA = {{0, 0, 0, 0, 0, 0}}, m_car[8] JT_DATA = {{0, 0, 0, 0, 0, 0}}, m_taxi JT_DATA = {0, 0, 0, 0, 0, 0}, m_van JT_DATA = {0, 0, 0, 0, 0, 0}, m_hulk JT_DATA = {0, 0, 0, 0, 0, 0};
static int ready JT_DATA = 0, half JT_DATA = 1, sky_at JT_DATA = -1, fbn JT_DATA = 0, scale JT_DATA = 1; static float cyaw JT_DATA = 0, cdist JT_DATA = 38, cup_ JT_DATA = 20, look JT_DATA = 0;
static int view_init(void) {   /* once: the engine's memory, the city, the models */
    polys = grab(sizeof *polys * MAXPOLY); pv = grab(sizeof *pv * 2400); sk1 = grab(SKW * SKH); sk2 = grab(SKW * SKH); skc = grab(4 * SKW * SKH); if (!polys || !pv || !sk1 || !sk2 || !skc || !city_build()) return 0;
    sky_build(); static const char *const P[6] = {"0", "1", "2", "3", "4", "5"};
    m_hero[0] = model("mjosh", art_tex("tjosh", 0, 0)); m_hero[1] = model("mben", art_tex("tben", 0, 0));
    for (int i = 0; i < 6; i++) { char t[8] = "tped", m[8] = "mped"; t[4] = m[4] = P[i][0]; t[5] = m[5] = 0; m_ped[i] = model(m, art_tex(t, 0, 0)); }
    static const u32 C[8] = {0xB23A36, 0x2F4F7F, 0x9AA3AD, 0x2F6B4A, 0xE8EAEC, 0x23262B, 0xF2F4F6, 0x1A1A1A}; for (int i = 0; i < 8; i++) { m_car[i] = model("msedan", art_tex("tsedan", C[i], i == 6)); if (!m_car[i].t) return 0; }
    m_taxi = model("mtaxi", art_tex("ttaxi", 0, 0)); m_van = model("mvan", art_tex("tvan", 0, 0)); m_hulk = model("msedan", flat(0x1B1A19));
    for (int i = 0; i < 4; i++) { row_[i] = grab(4 * 4200); } cores_start(); return m_van.t && row_[3];
}
static u32 day3(u32 night, u32 dusk, u32 day, float d, float k) { return mix_c(mix_c(night, day, d), dusk, k); }
static void light_up(void) {   /* the sun, the sky and the fog for this minute */
    int m = daytick * 1440 / DAY; float d = (float)(light() * (raining ? 100 : 85) / 85 * (raining ? 1 : 1) - 102) / 154; if (raining) d = (float)(light() * 100 / 85 - 102) / 154; d = clampf(d, 0, 1);
    float dusk = m > 1080 && m < 1290 ? 1 - fab((float)m - 1185) / 105 : m > 285 && m < 435 ? 1 - fab((float)m - 360) / 75 : 0; dusk = clampf(dusk * 1.5f, 0, 1);
    float gl = raining ? .45f : 1; amb = mixf(.24f, .56f, d); sun = .50f * d * gl; if (raining) amb *= .92f; lamps_on = clampf((.75f - d) * 1.5f, 0, .72f); nightk = d < .62f ? 256 : 0; wet = raining ? 46 : 0;
    u32 hor = day3(0x2A3144, 0xF0AE96, 0xC4D4E3, d, dusk * .85f), top = day3(0x0A0F1E, 0x7A6C98, 0x4A80BC, d, dusk * .7f); if (raining) { hor = mix_c(hor, mix_c(0x20252E, 0x9AA4AE, d), .75f); top = mix_c(top, mix_c(0x14181F, 0x7D8994, d), .8f); }
    fogc = hor; fogk = raining ? 2.2e-7f : 5.5e-8f;
    int key_ = m / 3 * 2 + raining; if (key_ != sky_at) { sky_at = key_; float cl = mixf(.22f, 1, d); sky_paint(top, hor, mix_c(mul_c(0xFFFDF8, cl), 0xFFC8B0, dusk * .5f), mix_c(mul_c(raining ? 0x77818B : 0xA9B7C6, cl), 0x9C7F98, dusk * .5f), mix_c(mul_c(0x46637E, mixf(.3f, 1, d)), 0x6E5F86, dusk * .5f), mul_c(0xF2F6FA, mixf(.35f, 1, d)), raining ? 0 : clampf(1 - d * 1.6f, 0, 1), 130, 34, d > .35f && !raining ? 0xFFF6DC : hor); }
    for (int i = 0; i < 256; i++) {   /* a little contrast, and the hour's tint */
        float v = (float)i / 255, c = v * v * (3 - 2 * v); v = mixf(v, c, .32f) * 255; grade[0][i] = (u8)clampf(v * mixf(mixf(.88f, 1.03f, d), 1.10f, dusk), 0, 255); grade[1][i] = (u8)clampf(v * mixf(mixf(.94f, 1.01f, d), .96f, dusk), 0, 255); grade[2][i] = (u8)clampf(v * mixf(mixf(1.12f, .97f, d), .98f, dusk), 0, 255);
    }
}
static float rise(int X, int Z) {   /* how high the ground is */
    char k = at(X, Z); if (k == 'P' || k == 'Y') return 1; if (k == 'W' || k == 'R') return 0; return X % BLOCK >= 84 && Z % BLOCK >= 84 ? 1.5f : 0;
}
static int open_(float x, float y, float z) {   /* no building here */
    int r = flo(z / BLOCK), c = flo(x / BLOCK); if (r < 0 || c < 0 || r >= ROWS || c >= VC || y > blk[r][c].top) return 1;
    for (int i = blk[r][c].b0; i < blk[r][c].b1; i++) { const struct bx *b = &bxs[i]; if (x > b->x0 - 4 && x < b->x1 + 4 && z > b->z0 - 4 && z < b->z1 + 4 && y < b->h + 3) return 0; } return 1;
}
static void camera(void) {
    float hx_ = (float)px / Q, hz = (float)py / Q, want = (float)pa + look, dy, d, v = 0, kick = 0; int car = driving >= 0; if (car) { v = (float)cars[driving].v; if (v < -30) want += 0; }
    dy = want - cyaw; while (dy > 8192) dy -= 16384; while (dy < -8192) dy += 16384; cyaw += dy * (car ? .22f : .30f); while (cyaw < 0) cyaw += 16384; while (cyaw >= 16384) cyaw -= 16384;
    float full = car ? 66 + fmx(v, 0) * .05f : aim_t > 0 ? 30 : 40, up_ = car ? 27 : 20, base = rise(px / Q, py / Q); d = full; kick = fmx(v, 0) * .00035f;
    float c = fcs(cyaw), s = fsn(cyaw); for (float t = 6; t < full; t += 3) if (!open_(hx_ - c * t, base + 14 + (up_ - 10) * t / full, hz - s * t)) { d = t - 4; break; }
    if (d < 9) d = 9; cdist += (d - cdist) * (d < cdist ? .6f : .12f); float jx = shake ? frnd() * (float)shake * .03f : 0, jy = shake ? frnd() * (float)shake * .03f : 0, side = car ? 0 : 5;
    set_cam(hx_ - c * cdist - s * side + jx, base + 14 + (up_ - 10) * cdist / full + jy + (car ? 2 : 0), hz - s * cdist + c * side, cyaw, car ? -420 : -330, .64f + kick);
}
static float f_l(const struct face *f, int i) { float a = (float)f->ao[i] * (1.f / 255), side = .86f + .14f * f->n[1] + .05f * f->n[0]; return clampf(a * (amb * side + sun * f->s[i]), 0, 1); }
static void draw_faces(int a, int b) {
    for (int i = a; i < b; i++) {
        const struct face *f = &faces[i]; if (f->mode != M_SEA && f->n[0] * (camp[0] - f->p[0][0]) + f->n[1] * (camp[1] - f->p[0][1]) + f->n[2] * (camp[2] - f->p[0][2]) <= 0) continue;
        float l[4]; int gr = f->mode == M_GROUND; for (int k = 0; k < f->nv; k++) l[k] = gr ? 1 : f->s[0] > 0 && f->ao[0] == 255 && f->n[1] == 1 && f->p[0][1] < .2f ? ground_light(f->p[k][0], f->p[k][2]) : f_l(f, k);
        put3(f->p, f->uv, l, f->nv, nightk ? f->tn : f->t, gr ? M_GROUND : M_TEX, 0);
    }
}
static void bit(float x0, float z0, float x1, float z1, float y0, float y1, const struct tex *t, float k) {   /* a small box, lit simply */
    float p[4][3], uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}}, l[4]; const float L[4] = {amb * .9f + sun * .6f, amb * .85f, amb * .84f, amb * .88f + sun * .5f};
    for (int s = 0; s < 4; s++) { float a = s == 0 || s == 3 ? x0 : x1, b = s == 0 || s == 2 ? z1 : z0, c = s == 1 || s == 3 ? x0 : x1, d = s == 0 || s == 3 ? z1 : z0; if (s == 3) { c = x0; } if (s == 2) c = x1;
        float q[4][3] = {{a, y0, b}, {c, y0, d}, {c, y1, d}, {a, y1, b}}; for (int i = 0; i < 4; i++) l[i] = clampf(L[s] * k, 0, 1); put3(q, uv, l, 4, t, M_TEX, 0); }
    float y = camp[1] > y1 ? y1 : y0; p[0][0] = x0; p[0][1] = y; p[0][2] = z1; p[1][0] = x1; p[1][1] = y; p[1][2] = z1; p[2][0] = x1; p[2][1] = y; p[2][2] = z0; p[3][0] = x0; p[3][1] = y; p[3][2] = z0; for (int i = 0; i < 4; i++) l[i] = clampf((y == y1 ? amb + sun * .8f : amb * .6f) * k, 0, 1); put3(p, uv, l, 4, t, M_TEX, 0);
}
static void ball(float x, float y, float z, float r, float ry, int s, const struct tex *t, float k) {   /* a rough clump of leaves: twenty flat sides */
    static const float V[12][3] = {{0, .526f, .851f}, {0, -.526f, .851f}, {0, .526f, -.851f}, {0, -.526f, -.851f}, {.526f, .851f, 0}, {-.526f, .851f, 0}, {.526f, -.851f, 0}, {-.526f, -.851f, 0}, {.851f, 0, .526f}, {.851f, 0, -.526f}, {-.851f, 0, .526f}, {-.851f, 0, -.526f}};
    static const u8 I[60] = {0, 1, 8, 0, 10, 1, 0, 8, 4, 0, 4, 5, 0, 5, 10, 1, 6, 8, 1, 7, 6, 1, 10, 7, 2, 9, 3, 2, 3, 11, 2, 4, 9, 2, 5, 4, 2, 11, 5, 3, 9, 6, 3, 6, 7, 3, 7, 11, 4, 8, 9, 5, 11, 10, 6, 9, 8, 7, 10, 11};
    struct vtx v[12]; float w[12][3]; for (int i = 0; i < 12; i++) { float j = .86f + .28f * h01(s, i, 77), p[3]; for (int e = 0; e < 3; e++) w[i][e] = V[i][e] * j; p[0] = x + w[i][0] * r; p[1] = y + w[i][1] * ry; p[2] = z + w[i][2] * r; to_view(p, &v[i]); v[i].u = V[i][0] * .5f + V[i][1] * .3f; v[i].v = V[i][2] * .5f + V[i][1] * .6f; }
    for (int i = 0; i < 20; i++) { struct vtx q[3]; float n = 0; for (int e = 0; e < 3; e++) { int a = I[i * 3 + e]; q[e] = v[a]; } for (int e = 0; e < 3; e++) { int a = I[i * 3 + e]; float d = V[a][0] * SUNX + V[a][1] * SUNY + V[a][2] * SUNZ; q[e].l = clampf((amb * (.80f + .22f * V[a][1]) + sun * fmx(0, d) * 1.1f) * k, .03f, 1); n += d; } (void)n; put(q, 3, t, M_TEX, 0, 1); }
}
static void draw_thing(const struct thing *t, float D) {
    float b = rise((int)t->x, (int)t->z), sh = .62f + .38f * map_at(lsun, t->x - 10, t->z + 10); const struct tex *iron = flat(0x2B3036);
    if (t->kind < 2) { if (D < 24) return; const struct tex *l = tleaf[t->kind]; float h = t->h; int s = (int)t->x + (int)t->z; bit(t->x - 1.1f, t->z - 1.1f, t->x + 1.1f, t->z + 1.1f, b, h * .62f, flat(0x5A4636), sh); ball(t->x, h * .80f, t->z, 12, 10, s, l, sh); if (D < 900) { ball(t->x + 7, h * .70f, t->z + 3, 8.5f, 7, s + 1, l, sh); ball(t->x - 6, h * .72f, t->z - 5, 9, 7, s + 2, l, sh); } }
    else if (t->kind == 2) { if (D < 24) return; bit(t->x - 1.6f, t->z - 1.6f, t->x + 1.6f, t->z + 1.6f, b, t->h * .3f, flat(0x5A4636), sh); int n = 6, m = D < 700 ? 4 : 2;
        for (int j = 0; j < m; j++) { float y0 = t->h * (.16f + .84f * (float)j / (float)m * .86f), y1 = fmn(t->h, y0 + t->h * (m == 4 ? .42f : .62f)), r = (17 - 11 * (float)j / (float)m) * t->h / 85; for (int i = 0; i < n; i++) { float a = (float)i * 16384.f / (float)n, c = a + 16384.f / (float)n, p[3][3] = {{t->x + r * fcs(c), y0, t->z + r * fsn(c)}, {t->x + r * fcs(a), y0, t->z + r * fsn(a)}, {t->x, y1, t->z}}, uv[3][2] = {{0, 1}, {1, 1}, {.5f, 0}}, e = a + 8192.f / (float)n, d = fcs(e) * SUNX * .8f + .3f * SUNY + fsn(e) * SUNZ * .8f, L = clampf((amb * .8f + sun * fmx(0, d)) * sh, 0, 1), l[3] = {L * .8f, L * .8f, L}; struct vtx v[3]; for (int q = 0; q < 3; q++) { to_view(p[q], &v[q]); v[q].u = uv[q][0]; v[q].v = uv[q][1]; v[q].l = l[q]; } put(v, 3, tleaf[2], M_TEX, 0, 1); } } }
    else if (t->kind == 3) { float dx = (float)DX[t->a] * 15, dz = (float)DY[t->a] * 15; bit(t->x - .8f, t->z - .8f, t->x + .8f, t->z + .8f, b, t->h, iron, 1); bit(fmn(t->x, t->x + dx) - .4f, fmn(t->z, t->z + dz) - .4f, fmx(t->x, t->x + dx) + .4f, fmx(t->z, t->z + dz) + .4f, t->h - 1, t->h, iron, 1); bit(t->x + dx - 2, t->z + dz - 2, t->x + dx + 2, t->z + dz + 2, t->h - 2.4f, t->h - .8f, iron, 1); }
    else if (t->kind == 4 && D < 500) { bit(t->x - 1, t->z - 1, t->x + 1, t->z + 1, b, b + 6, flat(0xC0392B), 1); bit(t->x - 1.7f, t->z - .6f, t->x + 1.7f, t->z + .6f, b + 3.4f, b + 4.8f, flat(0xC0392B), 1); }
    else if (t->kind == 5 && D < 500) { const struct tex *w = flat(0x8A6A48); bit(t->x - 8, t->z - 2, t->x + 8, t->z + 2, b + 3.6f, b + 4.4f, w, 1); bit(t->x - 8, t->z + 1.6f, t->x + 8, t->z + 2.2f, b + 5, b + 9, w, 1); bit(t->x - 7, t->z - 1, t->x - 6, t->z + 1, b, b + 3.6f, iron, 1); bit(t->x + 6, t->z - 1, t->x + 7, t->z + 1, b, b + 3.6f, iron, 1); }
}
static void signals(float X, float Z) {   /* the lights at a junction: a mast on each far corner, its arm over the lanes */
    static const float P[4][4] = {{87, 86, 0, -1}, {-1, 87, 1, 0}, {-2, -1, 0, 1}, {86, -2, -1, 0}}; static const u32 C[3] = {0xFF3B30, 0xFFB020, 0x34E070}; const struct tex *k = flat(0x1B1E22);
    for (int d = 0; d < 4; d++) {
        float x = X + P[d][0], z = Z + P[d][1], ax = P[d][2] * 34, az = P[d][3] * 34, hx_ = x + ax, hz = z + az; int on = lamp(d & 1);
        bit(x - .9f, z - .9f, x + .9f, z + .9f, 0, 50, k, 1); bit(fmn(x, hx_) - .5f, fmn(z, hz) - .5f, fmx(x, hx_) + .5f, fmx(z, hz) + .5f, 48, 49.4f, k, 1); bit(hx_ - 2, hz - 2, hx_ + 2, hz + 2, 36, 48, k, 1);
        float fx_ = -(float)DX[d] * 2.2f, fz = -(float)DY[d] * 2.2f; for (int i = 0; i < 3; i++) { float y = 46 - (float)i * 4; int lit_ = i == 2 - on; bit(hx_ + fx_ - 1.3f, hz + fz - 1.3f, hx_ + fx_ + 1.3f, hz + fz + 1.3f, y - 1.4f, y + 1.4f, flat(lit_ ? (C[i] | 0xFF000000u) : 0x2A2422), lit_ ? 3 : 1); }
    }
}
static const struct model *car_model(const struct car *c) { if (c->cop) return &m_car[6]; if (c->kind == 1) return &m_taxi; if (c->kind == 0 && c->color == PAINT[4]) return &m_van; int k = 0; while (k < 5 && PAINT[k] != c->color) k++; return &m_car[k]; }
static void draw_bus(float x, float z, float a) {
    float c = fcs(a), s = fsn(a), sh = map_at(lsun, x, z), K[4][4] = {{-40, 12, 40, 12}, {40, -12, -40, -12}, {40, 12, 40, -12}, {-40, -12, -40, 12}};
    for (int i = 0; i < 5; i++) { float p[4][3], uv[4][2], l[4], nx, nz, d; for (int j = 0; j < 4; j++) { float u, w, y; if (i < 4) { u = K[i][j == 0 || j == 3 ? 0 : 2]; w = K[i][j == 0 || j == 3 ? 1 : 3]; y = j < 2 ? 2 : 29; } else { u = j == 1 || j == 2 ? 40 : -40; w = j < 2 ? 12 : -12; y = 29; } p[j][0] = x + c * u - s * w; p[j][1] = y; p[j][2] = z + s * u + c * w; uv[j][0] = i < 2 ? (j == 1 || j == 2 ? 1 : 0) : i < 4 ? (j == 1 || j == 2 ? .16f : .02f) : .02f; uv[j][1] = i < 4 ? (j < 2 ? 1 : 0) : .05f; }
        nx = i == 0 ? -s : i == 1 ? s : i == 2 ? c : i == 3 ? -c : 0; nz = i == 0 ? c : i == 1 ? -c : i == 2 ? s : i == 3 ? -s : 0; d = i == 4 ? SUNY : nx * SUNX + nz * SUNZ; for (int j = 0; j < 4; j++) l[j] = clampf(amb * .9f + sun * sh * fmx(0, d) * 1.1f, 0, 1); put3(p, uv, l, 4, tbus, M_TEX, 0); }
}
static u32 steps_ JT_DATA = 0;
static void scene(void) {
    npoly = 0; light_up(); static short ord[ROWS * VC] JT_DATA = {0}; static float od[ROWS * VC] JT_DATA = {0}; int n = 0;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < VC; c++) { if (blk[r][c].f0 == blk[r][c].f1) continue; float x = (float)c * BLOCK + 130, z = (float)r * BLOCK + 130, t = blk[r][c].top; if (!seen(x, t * .5f, z, 190 + t * .5f)) continue; float D = fsq((x - camp[0]) * (x - camp[0]) + (z - camp[2]) * (z - camp[2])); int i = n++; while (i > 0 && od[i - 1] > D) { od[i] = od[i - 1]; ord[i] = ord[i - 1]; i--; } od[i] = D; ord[i] = (short)(r * VC + c); }
    for (int i = 0; i < n; i++) {
        int r = ord[i] / VC, c = ord[i] % VC; draw_faces(blk[r][c].f0, blk[r][c].f1);
        if (od[i] < 2300) for (int k = blk[r][c].t0; k < blk[r][c].t1; k++) { const struct thing *t = &things[k]; float dx = t->x - camp[0], dz = t->z - camp[2], D = fsq(dx * dx + dz * dz); if (D < 2000 && seen(t->x, t->h * .5f, t->z, t->h * .5f + 16)) draw_thing(t, D); }
        if (od[i] < 1200 && c < COLS && junction(c * BLOCK + 5, r * BLOCK + 5)) signals((float)c * BLOCK, (float)r * BLOCK);
    }
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, y = rise(c->x / Q, c->y / Q); if (!seen(x, 8, z, 44) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1900L * 1900L) continue; if (c->kind == 2) { draw_bus(x, z, (float)c->a); continue; } draw_model(car_model(c), x, y + (c->kind == 1 ? 8.0f : c->kind == 0 && c->color == PAINT[4] && !c->cop ? 10.f : 6.6f), z, (float)c->a, c->kind == 0 && c->color == PAINT[4] && !c->cop ? 24 : 21, c->kind == 3 ? .82f : 1, .5f, 0); if (c->cop) { float k = fcs((float)c->a), s = fsn((float)c->a); (void)s; bit(x - 2 - fab(s) * 3, z - 2 - fab(k) * 3, x + 2 + fab(s) * 3, z + 2 + fab(k) * 3, 13, 15, flat(0x22262B), 1); } }
    for (int i = 0; i < 6; i++) if (hulks[i].t > 0) draw_model(&m_hulk, (float)hulks[i].x / Q, 6, (float)hulks[i].y / Q, (float)hulks[i].a, 21, .86f, 0, 0);
    for (int i = 0; i < nped; i++) { const struct ped *p = &peds[i]; float x = (float)p->x / Q, z = (float)p->y / Q; if (!seen(x, 8, z, 12) || d2(p->x, p->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1000L * 1000L) continue; char c[8] = "wped"; c[4] = (char)('0' + p->tone); c[5] = 0; pose(c, p->wait ? 3 : (float)(p->step & 1023) * .044f); draw_person(&m_ped[p->tone], x, rise(p->x / Q, p->y / Q), z, (float)(p->dir * 4096), 9.1f, 0, 0); }
    for (int i = 0; i < 8; i++) if (bodies[i].t > 0) { char c[8] = "wped"; c[4] = (char)('0' + bodies[i].tone % 6); c[5] = 0; pose(c, 0); draw_person(&m_ped[bodies[i].tone % 6], (float)bodies[i].x / Q, rise(bodies[i].x / Q, bodies[i].y / Q), (float)bodies[i].y / Q, (float)bodies[i].a + 8192, 9.1f, clampf((float)(900 - bodies[i].t) / 35, 0, 1), 0); }
    static float stride_ JT_DATA = 0; if (driving < 0) { const char *cl = aim_t > 0 ? hero ? "aben" : "ajosh" : gait ? hero ? "rben" : "rjosh" : hero ? "iben" : "ijosh"; stride_ += gait ? (float)gait * .0062f : aim_t > 0 ? 0 : .05f; pose(cl, stride_); draw_person(&m_hero[hero], (float)px / Q, rise(px / Q, py / Q), (float)py / Q, (float)pa, 9.1f, 0, 0); }
    {   float k = 1.f / 220, o = (float)(frame_n % 4096) * .002f, p[4][3] = {{-9000, -5, 14000}, {14000, -5, 14000}, {14000, -5, -9000}, {-9000, -5, -9000}}, uv[4][2] = {{-9000 * k + o, 14000 * k}, {14000 * k + o, 14000 * k}, {14000 * k + o, -9000 * k}, {-9000 * k + o, -9000 * k}}, L = clampf(amb + sun * .8f, 0, 1), l[4] = {L, L, L, L}; put3(p, uv, l, 4, twater, M_SEA, 0); }
    solid_n = npoly;
    u32 dark = (u32)(256 - (int)(110 * clampf(sun * 2, .25f, 1)));
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, y = rise(c->x / Q, c->y / Q) + .1f; if (!seen(x, 4, z, 50) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1200L * 1200L) continue; int L = KL[c->kind], W = KW[c->kind]; if (map_at(lsun, x, z) > .4f && sun > .12f) blob(x + 5, z - 6, (float)c->a, (float)L * .5f, (float)W * .5f + 1, y, dark); blob(x, z, (float)c->a, (float)L * .5f, (float)W * .5f, y, 110); }
    if (driving < 0) draw_person(&m_hero[hero], (float)px / Q, rise(px / Q, py / Q), (float)py / Q, (float)pa, 9.1f, 0, (int)dark);
    for (int i = 0; i < nped; i++) { const struct ped *p = &peds[i]; float x = (float)p->x / Q, z = (float)p->y / Q; if (!seen(x, 4, z, 12) || d2(p->x, p->y, (int)camp[0] * Q, (int)camp[2] * Q) > 420L * 420L) continue; char c[8] = "wped"; c[4] = (char)('0' + p->tone); c[5] = 0; pose(c, p->wait ? 3 : (float)(p->step & 1023) * .044f); draw_person(&m_ped[p->tone], x, rise(p->x / Q, p->y / Q), z, (float)(p->dir * 4096), 9.1f, 0, (int)dark); }
    if (nightk) {
        for (int i = 0; i < nth; i++) if (things[i].kind == 3) { const struct thing *t = &things[i]; float dx = t->x - camp[0], dz = t->z - camp[2]; if (dx * dx + dz * dz > 1500 * 1500) continue; glow(t->x + (float)DX[t->a] * 15, t->h - 2, t->z + (float)DY[t->a] * 15, 13, 0xFFD9A0, .75f, M_GLOW); }
    }
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, k = fcs((float)c->a), s = fsn((float)c->a); if (!seen(x, 8, z, 90) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1300L * 1300L) continue; float L = (float)KL[c->kind] * .5f;
        if (nightk && (c->v || c->ai || i == driving)) { for (int e = -1; e <= 1; e += 2) { glow(x + k * L - s * 6 * (float)e, 7, z + s * L + k * 6 * (float)e, 6, 0xFFF2D0, .9f, M_GLOW); glow(x - k * L - s * 6 * (float)e, 8, z - s * L + k * 6 * (float)e, 4, 0xFF3020, .8f, M_GLOW); } pool(x + k * (L + 34), z + s * (L + 34), 34, .4f, 0xFFE8B8, .42f); }
        if (c->cop) { int w = (vt / 14) & 1; glow(x - s * 4, 16, z + k * 4, 15, 0xFF2A20, w ? 1 : .15f, M_GLOW); glow(x + s * 4, 16, z - k * 4, 15, 0x2060FF, w ? .15f : 1, M_GLOW); } }
    if (flash > 0 && driving < 0) glow((float)px / Q + fcs((float)pa) * 9, 13, (float)py / Q + fsn((float)pa) * 9, 6, 0xFFD870, (float)flash / 8, M_GLOW);
    for (int i = 0; i < MAXFX; i++) if (fx[i].life > 0) { const struct fx *f = &fx[i]; float t = (float)f->life / (float)f->max; if (f->kind == 1) glow(f->x, f->y, f->z, f->r * (1.3f - t * .5f), 0xFF8A20, t, M_GLOW); else if (f->kind == 2) glow(f->x, f->y, f->z, f->r, 0xFFD060, t, M_GLOW); else glow(f->x, f->y, f->z, f->r * (1.8f - t), f->kind == 3 ? 0xE8ECEF : 0x2A2826, t * .55f, M_SMOKE); }
    if (tx) { float y = rise(tx, ty); for (int i = 0; i < 12; i++) { float a = (float)i * 16384.f / 12, b = a + 16384.f / 12, R = 17, p[4][3] = {{(float)tx + R * fcs(a), y, (float)ty + R * fsn(a)}, {(float)tx + R * fcs(b), y, (float)ty + R * fsn(b)}, {(float)tx + R * fcs(b), y + 46, (float)ty + R * fsn(b)}, {(float)tx + R * fcs(a), y + 46, (float)ty + R * fsn(a)}}, uv[4][2] = {{0, .35f}, {0, .35f}, {0, 1}, {0, 1}}; put3(p, uv, 0, 4, 0, M_BEAM, 0x6A5410); } }
    steps_++;
}
static void render(void) {   /* the scene into the window */
    int s = jt_scale(&win), W = (int)win.width * s, H = (int)win.height * s; rw = half ? W / 2 : W; rh = half ? H / 2 : H;
    if (rw * rh > fbn) { fbn = rw * rh; fb = grab(4ul * (unsigned long)fbn); zb = grab(4ul * (unsigned long)fbn); }
    camera(); scene(); all(fill_job); out_px = win.pixels; out_w = W; out_h = H; all(show_job);
}
