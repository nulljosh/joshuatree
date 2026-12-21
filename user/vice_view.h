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
    float gl = raining ? .45f : 1; amb = mixf(.36f, .62f, d); sun = .62f * d * gl; if (raining) amb *= .92f; lamps_on = clampf((.75f - d) * 1.5f, 0, .72f); nightk = d < .62f ? 256 : 0; wet = raining ? 46 : 0;
    u32 hor = day3(0x2A3144, 0xF0AE96, 0xC4D4E3, d, dusk * .85f), top = day3(0x0A0F1E, 0x7A6C98, 0x4A80BC, d, dusk * .7f); if (raining) { hor = mix_c(hor, mix_c(0x20252E, 0x9AA4AE, d), .75f); top = mix_c(top, mix_c(0x14181F, 0x7D8994, d), .8f); }
    fogc = hor; fogk = raining ? 2.2e-7f : 5.5e-8f;
    int key_ = m / 3 * 2 + raining; if (key_ != sky_at) { sky_at = key_; float cl = mixf(.22f, 1, d); sky_paint(top, hor, mix_c(mul_c(0xFFFDF8, cl), 0xFFC8B0, dusk * .5f), mix_c(mul_c(raining ? 0x77818B : 0xA9B7C6, cl), 0x9C7F98, dusk * .5f), mix_c(mul_c(0x46637E, mixf(.3f, 1, d)), 0x6E5F86, dusk * .5f), mul_c(0xF2F6FA, mixf(.35f, 1, d)), raining ? 0 : clampf(1 - d * 1.6f, 0, 1), 130, 34, d > .35f && !raining ? 0xFFF6DC : hor); }
    for (int i = 0; i < 256; i++) {   /* a little contrast, and the hour's tint */
        float v = (float)i / 255, c = v * v * (3 - 2 * v); v = mixf(v, c, .22f); v = mixf(v, v * 1.62f / (1 + .62f * v), .7f + .3f * d) * 255; grade[0][i] = (u8)clampf(v * mixf(mixf(.88f, 1.03f, d), 1.10f, dusk), 0, 255); grade[1][i] = (u8)clampf(v * mixf(mixf(.94f, 1.01f, d), .96f, dusk), 0, 255); grade[2][i] = (u8)clampf(v * mixf(mixf(1.12f, .97f, d), .98f, dusk), 0, 255);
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
    dy = want - cyaw; while (dy > 8192) dy -= 16384; while (dy < -8192) dy += 16384; { static int was JT_DATA = 0; int n = (vt - was) / DRAW_EVERY; was = vt; float left = 1; if (n < 1) n = 1; if (n > 12) n = 12; while (n--) left *= car ? .78f : .70f; cyaw += dy * (1 - left); }   /* by the clock, not by the frame: a slow machine or a fast-forward turns as quickly */ while (cyaw < 0) cyaw += 16384; while (cyaw >= 16384) cyaw -= 16384;
    float full = car ? 66 + fmx(v, 0) * .05f : aim_t > 0 ? 30 : 40, up_ = car ? 27 : 20, base = rise(px / Q, py / Q); d = full; kick = fmx(v, 0) * .00035f;
    float c = fcs(cyaw), s = fsn(cyaw); for (float t = 6; t < full; t += 3) if (!open_(hx_ - c * t, base + 14 + (up_ - 10) * t / full, hz - s * t)) { d = t - 4; break; }
    if (title) { float a = (float)pa + fsn((float)title * 6) * 220; set_cam(hx_ + fcs(a) * 14 + fsn(a) * 62, base + 30, hz + fsn(a) * 14 - fcs(a) * 62, a, -240, .60f); cyaw = (float)pa; cdist = 34; return; }   /* the title: out over the road, looking down it, and swaying a little */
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
static void ball(float x, float y, float z, float r, float ry, int s, const struct tex *t, float k, int fine) {   /* a clump of leaves: twenty sides, or eighty ragged ones up close; dark below, light where the sun is */
    static const float V[12][3] = {{0, .526f, .851f}, {0, -.526f, .851f}, {0, .526f, -.851f}, {0, -.526f, -.851f}, {.526f, .851f, 0}, {-.526f, .851f, 0}, {.526f, -.851f, 0}, {-.526f, -.851f, 0}, {.851f, 0, .526f}, {.851f, 0, -.526f}, {-.851f, 0, .526f}, {-.851f, 0, -.526f}};
    static const u8 I[60] = {0, 1, 8, 0, 10, 1, 0, 8, 4, 0, 4, 5, 0, 5, 10, 1, 6, 8, 1, 7, 6, 1, 10, 7, 2, 9, 3, 2, 3, 11, 2, 4, 9, 2, 5, 4, 2, 11, 5, 3, 9, 6, 3, 6, 7, 3, 7, 11, 4, 8, 9, 5, 11, 10, 6, 9, 8, 7, 10, 11};
    static const u8 F[12] = {0, 3, 5, 3, 1, 4, 5, 4, 2, 3, 4, 5};
    for (int i = 0; i < 20; i++) {
        float n[6][3]; struct vtx v[6]; int m = fine ? 6 : 3; for (int e = 0; e < 3; e++) for (int q = 0; q < 3; q++) n[e][q] = V[I[i * 3 + e]][q];
        if (fine) for (int e = 0; e < 3; e++) for (int q = 0; q < 3; q++) n[3 + e][q] = (n[e][q] + n[(e + 1) % 3][q]) * .5877f;
        for (int e = 0; e < m; e++) { const float *N = n[e]; float j = (fine ? .78f : .86f) + (fine ? .42f : .28f) * h01((int)(N[0] * 90 + 400), (int)(N[1] * 90 + 400) * 7 + (int)(N[2] * 90 + 400), s), p[3] = {x + N[0] * r * j, y + N[1] * ry * j, z + N[2] * r * j}, d = N[0] * SUNX + N[1] * SUNY + N[2] * SUNZ; to_view(p, &v[e]); { const float *C = n[0], *D = n[1], *G = n[2]; float ax = fab(C[0] + D[0] + G[0]), ay = fab(C[1] + D[1] + G[1]), az = fab(C[2] + D[2] + G[2]); v[e].u = (ax > ay && ax > az ? N[2] : N[0]) * 1.1f; v[e].v = (ay > ax && ay > az ? N[2] : N[1]) * 1.1f; }   /* laid on from the side it faces most */ v[e].l = clampf((amb * (.66f + .34f * N[1]) + sun * fmx(0, d + .15f)) * k * (.80f + .34f * j), .03f, 1); }
        if (!fine) { put(v, 3, t, M_TEX, 0, 1); continue; }
        for (int f = 0; f < 4; f++) { struct vtx q[3] = {v[F[f * 3]], v[F[f * 3 + 1]], v[F[f * 3 + 2]]}; put(q, 3, t, M_TEX, 0, 1); }
    }
}
static void draw_thing(const struct thing *t, float D) {
    float b = rise((int)t->x, (int)t->z), sh = .62f + .38f * map_at(lsun, t->x - 10, t->z + 10); const struct tex *iron = flat(0x454C54);
    if (t->kind < 2) { if (D < cdist + 6) return; const struct tex *l = tleaf[t->kind]; float h = t->h; int s = (int)t->x + (int)t->z; bit(t->x - 1.1f, t->z - 1.1f, t->x + 1.1f, t->z + 1.1f, b, h * .62f, flat(0x5A4636), sh); int fine = D < 230; ball(t->x, h * .80f, t->z, 12, 10, s, l, sh, fine); if (D < 520) { ball(t->x + 7, h * .70f, t->z + 3, 8.5f, 7, s + 1, l, sh, fine); ball(t->x - 6, h * .72f, t->z - 5, 9, 7, s + 2, l, sh, fine); } if (fine) { ball(t->x - 4, h * .88f, t->z + 6, 7, 6, s + 3, l, sh, 1); ball(t->x + 4, h * .90f, t->z - 6, 7.5f, 6, s + 4, l, sh, 1); } }
    else if (t->kind == 2) { if (D < cdist + 6) return; bit(t->x - 1.6f, t->z - 1.6f, t->x + 1.6f, t->z + 1.6f, b, t->h * .3f, flat(0x5A4636), sh); int n = 6, m = D < 700 ? 4 : 2;
        for (int j = 0; j < m; j++) { float y0 = t->h * (.16f + .84f * (float)j / (float)m * .86f), y1 = fmn(t->h, y0 + t->h * (m == 4 ? .42f : .62f)), r = (17 - 11 * (float)j / (float)m) * t->h / 85; for (int i = 0; i < n; i++) { float a = (float)i * 16384.f / (float)n, c = a + 16384.f / (float)n, p[3][3] = {{t->x + r * fcs(c), y0, t->z + r * fsn(c)}, {t->x + r * fcs(a), y0, t->z + r * fsn(a)}, {t->x, y1, t->z}}, uv[3][2] = {{0, 1}, {1, 1}, {.5f, 0}}, e = a + 8192.f / (float)n, d = fcs(e) * SUNX * .8f + .3f * SUNY + fsn(e) * SUNZ * .8f, L = clampf((amb * .8f + sun * fmx(0, d)) * sh, 0, 1), l[3] = {L * .8f, L * .8f, L}; struct vtx v[3]; for (int q = 0; q < 3; q++) { to_view(p[q], &v[q]); v[q].u = uv[q][0]; v[q].v = uv[q][1]; v[q].l = l[q]; } put(v, 3, tleaf[2], M_TEX, 0, 1); } } }
    else if (t->kind == 3) { if (D < 22) return; float dx = (float)DX[t->a] * 15, dz = (float)DY[t->a] * 15; bit(t->x - .55f, t->z - .55f, t->x + .55f, t->z + .55f, b, t->h, iron, 1); bit(fmn(t->x, t->x + dx) - .4f, fmn(t->z, t->z + dz) - .4f, fmx(t->x, t->x + dx) + .4f, fmx(t->z, t->z + dz) + .4f, t->h - 1, t->h, iron, 1); bit(t->x + dx - 2, t->z + dz - 2, t->x + dx + 2, t->z + dz + 2, t->h - 2.4f, t->h - .8f, iron, 1); }
    else if (t->kind == 4 && D < 500 && D > 26) { bit(t->x - 1, t->z - 1, t->x + 1, t->z + 1, b, b + 6, flat(0xC0392B), 1); bit(t->x - 1.7f, t->z - .6f, t->x + 1.7f, t->z + .6f, b + 3.4f, b + 4.8f, flat(0xC0392B), 1); }
    else if (t->kind == 5 && D < 500) { const struct tex *w = flat(0x8A6A48); bit(t->x - 8, t->z - 2, t->x + 8, t->z + 2, b + 3.6f, b + 4.4f, w, 1); bit(t->x - 8, t->z + 1.6f, t->x + 8, t->z + 2.2f, b + 5, b + 9, w, 1); bit(t->x - 7, t->z - 1, t->x - 6, t->z + 1, b, b + 3.6f, iron, 1); bit(t->x + 6, t->z - 1, t->x + 7, t->z + 1, b, b + 3.6f, iron, 1); }
}
static void signals(float X, float Z) {   /* the lights at a junction: a mast on each far corner, its arm over the lanes */
    static const float P[4][4] = {{87, 86, 0, -1}, {-1, 87, 1, 0}, {-2, -1, 0, 1}, {86, -2, -1, 0}}; static const u32 C[3] = {0xFF3B30, 0xFFB020, 0x34E070}; const struct tex *k = flat(0x1B1E22);
    for (int d = 0; d < 4; d++) {
        float x = X + P[d][0], z = Z + P[d][1], ax = P[d][2] * 34, az = P[d][3] * 34, hx_ = x + ax, hz = z + az; int on = lamp(d & 1);
        bit(x - .7f, z - .7f, x + .7f, z + .7f, 0, 64, flat(0x3A4047), 1); bit(fmn(x, hx_) - .5f, fmn(z, hz) - .5f, fmx(x, hx_) + .5f, fmx(z, hz) + .5f, 62, 63.4f, k, 1); if ((hx_ - camp[0]) * (hx_ - camp[0]) + (hz - camp[2]) * (hz - camp[2]) < 60 * 60) continue; bit(hx_ - 2, hz - 2, hx_ + 2, hz + 2, 50, 62, k, 1);
        float fx_ = -(float)DX[d] * 2.2f, fz = -(float)DY[d] * 2.2f; for (int i = 0; i < 3; i++) { float y = 60 - (float)i * 4; int lit_ = i == 2 - on; bit(hx_ + fx_ - 1.3f, hz + fz - 1.3f, hx_ + fx_ + 1.3f, hz + fz + 1.3f, y - 1.4f, y + 1.4f, flat(lit_ ? (C[i] | 0xFF000000u) : 0x2A2422), lit_ ? 3 : 1); }
    }
}
static const struct model *car_model(const struct car *c) { if (c->cop) return &m_car[6]; if (c->kind == 1) return &m_taxi; if (c->kind == 0 && c->color == PAINT[4]) return &m_van; int k = 0; while (k < 5 && PAINT[k] != c->color) k++; return &m_car[k]; }
static void draw_bus(float x, float z, float a) {
    float c = fcs(a), s = fsn(a), sh = map_at(lsun, x, z), K[4][4] = {{-40, 12, 40, 12}, {40, -12, -40, -12}, {40, 12, 40, -12}, {-40, -12, -40, 12}};
    for (int i = 0; i < 5; i++) { float p[4][3], uv[4][2], l[4], nx, nz, d; for (int j = 0; j < 4; j++) { float u, w, y; if (i < 4) { u = K[i][j == 0 || j == 3 ? 0 : 2]; w = K[i][j == 0 || j == 3 ? 1 : 3]; y = j < 2 ? 2 : 29; } else { u = j == 1 || j == 2 ? 40 : -40; w = j < 2 ? 12 : -12; y = 29; } p[j][0] = x + c * u - s * w; p[j][1] = y; p[j][2] = z + s * u + c * w; uv[j][0] = i < 2 ? (j == 1 || j == 2 ? 1 : 0) : i < 4 ? (j == 1 || j == 2 ? .16f : .02f) : .02f; uv[j][1] = i < 4 ? (j < 2 ? 1 : 0) : .05f; }
        nx = i == 0 ? -s : i == 1 ? s : i == 2 ? c : i == 3 ? -c : 0; nz = i == 0 ? c : i == 1 ? -c : i == 2 ? s : i == 3 ? -s : 0; d = i == 4 ? SUNY : nx * SUNX + nz * SUNZ; for (int j = 0; j < 4; j++) l[j] = clampf(amb * .9f + sun * sh * fmx(0, d) * 1.1f, 0, 1); put3(p, uv, l, 4, tbus, M_TEX, 0); }
}
static u32 steps_ JT_DATA = 0;
static int lens_in(const struct car *c, float x, float z) {   /* the camera has gone into this one: a van behind the hero's car would fill the picture with its roof */
    float k = fcs((float)c->a), s = fsn((float)c->a), dx = camp[0] - x, dz = camp[2] - z; return fab(dx * k + dz * s) < (float)KL[c->kind] * .5f + 7 && fab(dz * k - dx * s) < (float)KW[c->kind] * .5f + 7;
}
static void scene(void) {
    npoly = 0; light_up(); static short ord[ROWS * VC] JT_DATA = {0}; static float od[ROWS * VC] JT_DATA = {0}; int n = 0;
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < VC; c++) { if (blk[r][c].f0 == blk[r][c].f1) continue; float x = (float)c * BLOCK + 130, z = (float)r * BLOCK + 130, t = blk[r][c].top; if (!seen(x, t * .5f, z, 190 + t * .5f)) continue; float D = fsq((x - camp[0]) * (x - camp[0]) + (z - camp[2]) * (z - camp[2])); int i = n++; while (i > 0 && od[i - 1] > D) { od[i] = od[i - 1]; ord[i] = ord[i - 1]; i--; } od[i] = D; ord[i] = (short)(r * VC + c); }
    for (int i = 0; i < n; i++) {
        int r = ord[i] / VC, c = ord[i] % VC; draw_faces(blk[r][c].f0, blk[r][c].f1);
        if (od[i] < 2300) for (int k = blk[r][c].t0; k < blk[r][c].t1; k++) { const struct thing *t = &things[k]; float dx = t->x - camp[0], dz = t->z - camp[2], D = fsq(dx * dx + dz * dz); if (D < 2000 && seen(t->x, t->h * .5f, t->z, t->h * .5f + 16)) draw_thing(t, D); }
        if (od[i] < 900 && c < COLS && junction(c * BLOCK + 5, r * BLOCK + 5)) signals((float)c * BLOCK, (float)r * BLOCK);
    }
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, y = rise(c->x / Q, c->y / Q); if (!seen(x, 8, z, 44) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1900L * 1900L || (i != driving && lens_in(c, x, z))) continue; if (c->kind == 2) { draw_bus(x, z, (float)c->a); continue; } draw_model(car_model(c), x, y + (c->kind == 1 ? 8.0f : c->kind == 0 && c->color == PAINT[4] && !c->cop ? 10.f : 6.6f), z, (float)c->a, c->kind == 0 && c->color == PAINT[4] && !c->cop ? 24 : 21, c->kind == 3 ? .82f : 1, .5f, 0); if (c->cop) { float k = fcs((float)c->a), s = fsn((float)c->a); (void)s; bit(x - 2 - fab(s) * 3, z - 2 - fab(k) * 3, x + 2 + fab(s) * 3, z + 2 + fab(k) * 3, 13, 15, flat(0x22262B), 1); } }
    for (int i = 0; i < 6; i++) if (hulks[i].t > 0) draw_model(&m_hulk, (float)hulks[i].x / Q, 6, (float)hulks[i].y / Q, (float)hulks[i].a, 21, .86f, 0, 0);
    for (int i = 0; i < nped; i++) { const struct ped *p = &peds[i]; float x = (float)p->x / Q, z = (float)p->y / Q; long far_ = d2(p->x, p->y, (int)camp[0] * Q, (int)camp[2] * Q); if (!seen(x, 8, z, 12) || far_ > 1000L * 1000L || far_ < 20 * 20) continue;   /* nor one standing in front of the lens */ char c[8] = "wped"; c[4] = (char)('0' + p->tone); c[5] = 0; pose(c, p->wait ? 3 : (float)(p->step & 1023) * .044f); draw_person(&m_ped[p->tone], x, rise(p->x / Q, p->y / Q), z, (float)(p->dir * 4096), 9.1f, 0, 0); }
    for (int i = 0; i < 8; i++) if (bodies[i].t > 0) { char c[8] = "wped"; c[4] = (char)('0' + bodies[i].tone % 6); c[5] = 0; pose(c, 0); draw_person(&m_ped[bodies[i].tone % 6], (float)bodies[i].x / Q, rise(bodies[i].x / Q, bodies[i].y / Q), (float)bodies[i].y / Q, (float)bodies[i].a + 8192, 9.1f, clampf((float)(900 - bodies[i].t) / 35, 0, 1), 0); }
    for (int i = 0; i < nfoe; i++) { float x = (float)foes[i].x / Q, z = (float)foes[i].y / Q, y = rise(foes[i].x / Q, foes[i].y / Q); if (!seen(x, 8, z, 14)) continue; char c[8] = "wped"; c[4] = (char)('0' + foes[i].tone % 6); c[5] = 0; pose(c, (float)(foes[i].step & 1023) * .044f); draw_person(&m_ped[foes[i].tone % 6], x, y, z, (float)foes[i].a, 9.1f, 0, 0); bit(x - 1.2f, z - 1.2f, x + 1.2f, z + 1.2f, y + 20, y + 22.4f, flat(0xFFFF453A), 3); }
    for (int i = 0; i < ndrop; i++) { float x = (float)drops[i].x / Q, z = (float)drops[i].y / Q, y = rise(drops[i].x / Q, drops[i].y / Q); if (seen(x, 2, z, 6)) bit(x - 2, z - 1.2f, x + 2, z + 1.2f, y + .4f, y + 1.4f, flat(0x4FA860), 1.2f); }
    if (pick_on) { float x = (float)pick_x, z = (float)pick_y, y = rise(pick_x, pick_y) + 4 + 1.5f * fsn((float)(vt * 90 & 16383)); bit(x - 2.6f, z - 1.8f, x + 2.6f, z + 1.8f, y, y + .6f, flat(0xD6DADE), 1.3f); bit(x - 2.6f, z - 2, x + 2.6f, z - 1.6f, y + .5f, y + 4, flat(0x9FC4FF), 1.5f); }
    {   float x = 6 * BLOCK + 150, z = 2 * BLOCK + 226; if (seen(x, 10, z, 70)) { const struct tex *w = flat(0xF2F4F6), *g = flat(0x1B2733); bit(x - 46, z - 10, x + 40, z + 10, -4, 4, w, 1); bit(x + 40, z - 6, x + 54, z + 6, -2, 4, w, 1); bit(x - 34, z - 8, x + 22, z + 8, 4, 11, g, 1); bit(x - 36, z - 9, x + 24, z + 9, 11, 12.4f, w, 1); bit(x - 24, z - 6, x + 8, z + 6, 12.4f, 18, g, 1); bit(x - 26, z - 7, x + 10, z + 7, 18, 19.2f, w, 1); } }   /* the yacht at the marina */
    static float stride_ JT_DATA = 0; if (driving < 0) { const char *cl = aim_t > 0 ? hero ? "aben" : "ajosh" : gait ? hero ? "rben" : "rjosh" : hero ? "iben" : "ijosh"; stride_ += gait ? (float)gait * .0062f : aim_t > 0 ? 0 : .05f; pose(cl, stride_); draw_person(&m_hero[hero], (float)px / Q, rise(px / Q, py / Q), (float)py / Q, (float)pa, 9.1f, 0, 0); }
    {   float k = 1.f / 220, o = (float)(frame_n % 4096) * .002f, p[4][3] = {{-9000, -5, 14000}, {14000, -5, 14000}, {14000, -5, -9000}, {-9000, -5, -9000}}, uv[4][2] = {{-9000 * k + o, 14000 * k}, {14000 * k + o, 14000 * k}, {14000 * k + o, -9000 * k}, {-9000 * k + o, -9000 * k}}, L = clampf(amb + sun * .8f, 0, 1), l[4] = {L, L, L, L}; put3(p, uv, l, 4, twater, M_SEA, 0); }
    solid_n = npoly;
    for (int i = 0; i < nfoe; i++) { float x = (float)foes[i].x / Q, z = (float)foes[i].y / Q; if (seen(x, 4, z, 12)) blob(x, z, 0, 5, 5, rise(foes[i].x / Q, foes[i].y / Q) + .1f, 130); }
    if (pick_on) glow((float)pick_x, 8, (float)pick_y, 13, 0xFFE9A0, .5f + .2f * fsn((float)(vt * 120 & 16383)), M_GLOW);
    u32 dark = (u32)(256 - (int)(110 * clampf(sun * 2, .25f, 1)));
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, y = rise(c->x / Q, c->y / Q) + .1f; if (!seen(x, 4, z, 50) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1200L * 1200L) continue; int L = KL[c->kind], W = KW[c->kind]; if (map_at(lsun, x, z) > .4f && sun > .12f) blob(x + 5, z - 6, (float)c->a, (float)L * .5f, (float)W * .5f + 1, y, dark); blob(x, z, (float)c->a, (float)L * .5f, (float)W * .5f, y, 110); }
    if (driving < 0) draw_person(&m_hero[hero], (float)px / Q, rise(px / Q, py / Q), (float)py / Q, (float)pa, 9.1f, 0, (int)dark);
    for (int i = 0; i < nped; i++) { const struct ped *p = &peds[i]; float x = (float)p->x / Q, z = (float)p->y / Q; if (!seen(x, 4, z, 12) || d2(p->x, p->y, (int)camp[0] * Q, (int)camp[2] * Q) > 420L * 420L) continue; char c[8] = "wped"; c[4] = (char)('0' + p->tone); c[5] = 0; pose(c, p->wait ? 3 : (float)(p->step & 1023) * .044f); draw_person(&m_ped[p->tone], x, rise(p->x / Q, p->y / Q), z, (float)(p->dir * 4096), 9.1f, 0, (int)dark); }
    if (nightk) {
        for (int i = 0; i < nth; i++) if (things[i].kind == 3) { const struct thing *t = &things[i]; float dx = t->x - camp[0], dz = t->z - camp[2]; if (dx * dx + dz * dz > 1500 * 1500) continue; glow(t->x + (float)DX[t->a] * 15, t->h - 2, t->z + (float)DY[t->a] * 15, 13, 0xFFD9A0, .75f, M_GLOW); }
    }
    for (int i = 0; i < ncar; i++) { const struct car *c = &cars[i]; float x = (float)c->x / Q, z = (float)c->y / Q, k = fcs((float)c->a), s = fsn((float)c->a); if (!seen(x, 8, z, 90) || d2(c->x, c->y, (int)camp[0] * Q, (int)camp[2] * Q) > 1300L * 1300L) continue; float L = (float)KL[c->kind] * .5f;
        if (nightk && (c->v || c->ai || i == driving)) { for (int e = -1; e <= 1; e += 2) { glow(x + k * L - s * 6 * (float)e, 7, z + s * L + k * 6 * (float)e, 4.6f, 0xFFF2D0, .8f, M_GLOW); glow(x - k * L - s * 6 * (float)e, 8, z - s * L + k * 6 * (float)e, 4, 0xFF3020, .8f, M_GLOW); } pool(x + k * (L + 34), z + s * (L + 34), 34, .4f, 0xFFE8B8, .42f); }
        if (c->cop) { int w = (vt / 14) & 1; glow(x - s * 4, 16, z + k * 4, 15, 0xFF2A20, w ? 1 : .15f, M_GLOW); glow(x + s * 4, 16, z - k * 4, 15, 0x2060FF, w ? .15f : 1, M_GLOW); } }
    if (flash > 0 && driving < 0) glow((float)px / Q + fcs((float)pa) * 9, 13, (float)py / Q + fsn((float)pa) * 9, 6, 0xFFD870, (float)flash / 8, M_GLOW);
    for (int i = 0; i < MAXFX; i++) if (fx[i].life > 0) { const struct fx *f = &fx[i]; float t = (float)f->life / (float)f->max, ex = f->x - camp[0], ey = f->y - camp[1], ez = f->z - camp[2]; t *= clampf((fsq(ex * ex + ey * ey + ez * ez) - f->r * 1.8f) / 40, 0, 1);   /* smoke about the lens thins out, so it never fills the picture */
        if (f->kind == 1) glow(f->x, f->y, f->z, f->r * (1.3f - t * .5f), 0xFF8A20, t, M_GLOW); else if (f->kind == 2) glow(f->x, f->y, f->z, f->r, 0xFFD060, t, M_GLOW); else glow(f->x, f->y, f->z, f->r * (1.8f - (float)f->life / (float)f->max), f->kind == 3 ? 0xE8ECEF : 0x2A2826, t * .55f, M_SMOKE); }
    if (tx) { float y = rise(tx, ty); for (int i = 0; i < 12; i++) { float a = (float)i * 16384.f / 12, b = a + 16384.f / 12, R = 17, p[4][3] = {{(float)tx + R * fcs(a), y, (float)ty + R * fsn(a)}, {(float)tx + R * fcs(b), y, (float)ty + R * fsn(b)}, {(float)tx + R * fcs(b), y + 46, (float)ty + R * fsn(b)}, {(float)tx + R * fcs(a), y + 46, (float)ty + R * fsn(a)}}, uv[4][2] = {{0, .35f}, {0, .35f}, {0, 1}, {0, 1}}; put3(p, uv, 0, 4, 0, M_BEAM, 0x6A5410); } }
    steps_++;
}
/* ---- over the picture: the HUD, laid out like the Godot game's. Places are in points; S device pixels make one. ---- */
static int drawn_at JT_DATA = -1;   /* the tick of the last whole frame: the film waits for it */
static int S JT_DATA = 1, bigmap JT_DATA = 0;
static void mixpx(int x, int y, u32 c, int a) { if (x >= 0 && y >= 0 && x < out_w && y < out_h) { u32 *p = &out_px[y * (out_w == (int)win.width * S ? (int)win.pitch / 4 : out_w) + x], o = *p, n = (u32)(256 - a); *p = (((o & 0xff00ff) * n + (c & 0xff00ff) * (u32)a) >> 8 & 0xff00ff) | (((o & 0xff00) * n + (c & 0xff00) * (u32)a) >> 8 & 0xff00); } }
static void panel(int x, int y, int w, int h, u32 c, int a) { for (int j = y * S; j < (y + h) * S; j++) for (int i = x * S; i < (x + w) * S; i++) mixpx(i, j, c, a); }
static int big(const char *s, int x, int y, int h, u32 c, int a) {   /* Anton at h points with a soft drop shadow; returns its width */
    int H = h * S, X = x * S, Y = y * S; float k = 48.f / (float)H;
    for (int pass = 0; pass < 2; pass++) { int X0 = X + (pass ? 0 : S + H / 40), Y0 = Y + (pass ? 0 : S + H / 40); for (const char *p = s; *p; p++) { int gx, gw; if (!glyph(up(*p), &gx, &gw)) { X0 += H / 4; continue; } int w = gw * H / 48; for (int j = 0; j < H; j++) for (int i = 0; i <= w; i++) { int v = big_cov(gx, ((float)i + .5f) * k - .5f, ((float)j + .5f) * k - .5f); if (v) mixpx(X0 + i, Y0 + j, pass ? c : 0, v * (pass ? a : a * 7 / 8) >> 8); } X0 += w; } }
    return big_width(s, H) / S;
}
static void big_mid(const char *s, int cx, int y, int h, u32 c, int a) { while (h > 12 && big_width(s, h * S) / S > (int)win.width - 24) h -= 2; big(s, cx - big_width(s, h * S) / S / 2, y, h, c, a); }
static int text(const char *s, int x, int y, unsigned c, int face) { return jt_text_draw(&win, face, x, y, c, s); }
static void text_mid(const char *s, int y, unsigned c, int face, int free_) {   /* centred on a dark strip, broken over two lines when it must be; the first free_ pixels from the left are kept clear (the round map's, 30.17.4) */
    int W = (int)win.width, room = W * 3 / 5; char b[160]; int n = 0; if (W < 700) room = W - 40; if (room > W - free_ - 32) room = W - free_ - 32;
    while (*s) { n = 0; int last = -1; while (s[n] && n < 158) { b[n] = s[n]; b[n + 1] = 0; if (s[n] == ' ') { b[n] = 0; if (jt_text_width(face, b) > room) break; b[n] = ' '; last = n; } n++; }
        b[n] = 0; if (jt_text_width(face, b) > room && last > 0) n = last; else if (s[n] && last > 0) n = last;
        b[n] = 0; int w = jt_text_width(face, b), x = (W - w) / 2; if (x < free_ + 16) x = free_ + 16; panel(x - 8, y - 2, w + 16, 20, 0x0B0E12, 130); text(b, x, y, c, face); y += 20; s += n; while (*s == ' ') s++; }
}
static void star(int cx, int cy, int r, u32 c, int a) {   /* five points, by the angle's distance to the nearest one */
    int R = r * S; for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) { float d = fsq((float)(x * x + y * y)), t = fat((float)x, (float)-y); while (t < 0) t += 16384; float m = t / 3276.8f; m = fab(m - (float)(int)m - .5f) * 2; float e = (float)R * .42f / (1 - m * .58f + .0001f); if (e > (float)R) e = (float)R; float k = clampf(e - d + .5f, 0, 1); if (k > 0) mixpx(cx * S + x, cy * S + y, c, (int)(k * (float)a)); }
}
static u32 map_col(int X, int Y) {
    if (X < 0 || Y < 0 || X >= COLS * BLOCK || Y >= ROWS * BLOCK) return 0x2E5F7E; char k = MAP[Y / BLOCK][X / BLOCK]; int ix = X % BLOCK, iy = Y % BLOCK;
    if (k == 'W') return 0x2E5F7E; if (k == 'P') return 0x3C6B43; if (k == 'Y') return 0xC9B98E; if (k == 'R') return ix <= 84 ? 0xAEB6C0 : 0x2E5F7E;
    return ix <= ROAD || iy <= ROAD ? 0xAEB6C0 : k == 'B' ? 0x4A525C : 0x5E6B7A;
}
static float mco JT_DATA = 1, msi JT_DATA = 0, mk JT_DATA = 1; static int mcx JT_DATA = 0, mcy JT_DATA = 0, mR JT_DATA = 0;
static int to_map(float x, float y, int *ox, int *oy, int clamp_) {   /* a world place on the round map; clamped to its rim when asked */
    float dx = (x - (float)px / Q) / mk, dy = (y - (float)py / Q) / mk, u = -msi * dx + mco * dy, v = -(mco * dx + msi * dy), d = fsq(u * u + v * v), m = (float)(mR - 5 * S); int in = d <= m; if (!in) { if (!clamp_) return 0; u *= m / d; v *= m / d; }
    *ox = mcx + (int)u; *oy = mcy + (int)v; return in ? 1 : 2;
}
static void spot(int cx, int cy, float r, u32 c, int a) { int R = (int)r + 1; for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) { float k = clampf(r - fsq((float)(x * x + y * y)) + .5f, 0, 1); if (k > 0) mixpx(cx + x, cy + y, c, (int)(k * (float)a)); } }
static void blip(int x, int y, float r, u32 c, int keep) { int a, b; if (to_map((float)x, (float)y, &a, &b, keep)) { spot(a, b, (r + 1) * (float)S, 0x0B0E12, 220); spot(a, b, r * (float)S, c, 256); } }
static void minimap(int cx, int cy, int r, float span) {
    mcx = cx * S; mcy = cy * S; mR = r * S; mk = span / (float)mR; mco = fcs(cyaw); msi = fsn(cyaw); float X = (float)px / Q, Y = (float)py / Q;
    for (int y = -mR; y <= mR; y++) for (int x = -mR; x <= mR; x++) { int q = x * x + y * y; if (q > mR * mR) continue; float u = (float)x * mk, v = (float)-y * mk; int wx = flo(X + mco * v - msi * u), wy = flo(Y + msi * v + mco * u), rim = q > (mR - 2 * S) * (mR - 2 * S); mixpx(mcx + x, mcy + y, rim ? 0x0B0E12 : map_col(wx, wy), rim ? 200 : 232); }
    static short rx_[40] JT_DATA = {0}, ry_[40] JT_DATA = {0}; int n = tx ? route(rx_, ry_, 40) : 0;
    for (int i = 0; i + 1 < n; i++) { float ax = rx_[i], ay = ry_[i], dx = rx_[i + 1] - ax, dy = ry_[i + 1] - ay, L = fsq(dx * dx + dy * dy); int k = (int)(L / mk / (1.2f * (float)S)) + 1; for (int j = 0; j <= k; j++) { int a, b; float t = (float)j / (float)k; if (to_map(ax + dx * t, ay + dy * t, &a, &b, 0)) spot(a, b, 1.7f * (float)S, 0xFFD23F, 256); } }
    blip(GUN_X, GUN_Y, 2, 0xFF8A3D, 0); blip(BAY_X, BAY_Y, 2, 0x7BC8FF, 0); for (int i = 0; i < NSTORE; i++) blip(STX[i], STY[i], 2, 0x5FD35A, 0);
    for (int i = 0; i < ncar; i++) if (cars[i].cop) blip(cars[i].x / Q, cars[i].y / Q, 2.6f, vt / 20 & 1 ? 0xFF4038 : 0x3A7BFF, 1);
    for (int i = 0; i < nfoe; i++) blip(foes[i].x / Q, foes[i].y / Q, 2.6f, 0xFF453A, 1);
    if (tcar >= 0 && tcar < ncar) blip(cars[tcar].x / Q, cars[tcar].y / Q, 3, 0xFF453A, 1);
    if (tx) blip(tx, ty, 3.4f, 0xFFD23F, 1);
    {   float t = (float)pa - cyaw, c = fcs(t), s = fsn(t); int R = 7 * S; for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) { float f = -(float)y * c + (float)x * s, g = (float)x * c + (float)y * s, L = 6.f * (float)S; if (f < -L * .7f || f > L) continue; float w = (L - f) * .48f; if (fab(g) < w + (float)S && f > -L * .7f) mixpx(mcx + x, mcy + y, fab(g) < w ? 0xFFFFFF : 0x0B0E12, 256); } }   /* the hero: an arrow */
}
static void bar(int x, int y, int w, int v, u32 c) { panel(x - 1, y - 1, w + 2, 7, 0x0B0E12, 170); if (v > 100) v = 100; if (v > 0) panel(x, y, w * v / 100, 5, c, 256); }
static void hud(void) {
    int W = (int)win.width, H = (int)win.height, l; char b[96];
    if (raining) for (int i = 0; i < 260; i++) { unsigned h = (unsigned)i * 2654435761u; int x = (int)(h % (unsigned)out_w), y = (int)((h >> 9) % (unsigned)(out_h + 60) + (unsigned)frame_n * (unsigned)(46 + i % 23)) % (out_h + 60) - 30, n = (16 + i % 14) * S; for (int j = 0; j < n; j++) mixpx(x - j / 9, y + j, 0xC6D2DE, 70 - j * 40 / n); }
    if (hurt_t > 0 || hp < 25) { int a = hurt_t > 0 ? hurt_t * 3 > 130 ? 130 : hurt_t * 3 : 60, e = 46 * S; for (int y = 0; y < out_h; y++) for (int x = 0; x < out_w; x++) { int d = x < out_w - 1 - x ? x : out_w - 1 - x, f = y < out_h - 1 - y ? y : out_h - 1 - y; if (f < d) d = f; if (d < e) mixpx(x, y, 0xB01810, a * (e - d) / e); else if (x == e && f >= e) x = out_w - 1 - e; } }
    if (title) {
        panel(0, 0, W, H, 0x0B0E14, 96); int h = H / 6; if (h > 84) h = 84; big_mid("VANCOUVER VICE", W / 2, H / 3 - h / 2, h, 0xFFD23F, 256);
        if (title / 60 % 3 != 2) big_mid("PRESS ANY KEY", W / 2, H * 2 / 3, 22, 0xF5F5F7, 256);
    } else {
        l = cat(b, 0, "$"); utoa10((unsigned)score, b + l); big(b, W - 16 - big_width(b, 26 * S) / S, 10, 26, 0x8FE38A, 256);
        if (wanted || evade) for (int i = 0; i < 5; i++) { int on = i < wanted, fade = evade && vt / 25 & 1; star(W - 24 - i * 20, 52, 9, on ? 0xFFD23F : 0x0B0E12, on ? fade ? 120 : 256 : 110); }
        static int had JT_DATA = -1, ammo_t JT_DATA = 0; if (had != ammo) { if (had >= 0) ammo_t = vt + 300; had = ammo; }   /* the gun's line shows while it matters: just fired or filled, or somebody is after you */
        if (driving < 0 && (vt < ammo_t || wanted || nfoe)) { l = cat(b, 0, smg ? "SMG  " : "PISTOL  "); utoa10((unsigned)ammo, b + l); big(b, W - 16 - big_width(b, 15 * S) / S, wanted || evade ? 68 : 42, 15, 0xF5F5F7, 220); }
        int r = bigmap ? (H < W ? H : W) / 2 - 40 : H < 420 ? 48 : 62, mx = bigmap ? W / 2 : 16 + r, my = bigmap ? H / 2 : H - 44 - r; minimap(mx, my, r, bigmap ? 2300 : driving >= 0 ? 620 : 420);
        if (!bigmap) { if (hp < 100) bar(16, H - 38, r * 2, hp, hp < 30 ? 0xFF453A : 0x5FD35A);
            static char was[40] JT_DATA = ""; static int street_t JT_DATA = 0; street_name(px, py, b); int same = 1; for (int i = 0; i < 39; i++) { if (was[i] != b[i]) { same = 0; was[i] = b[i]; } if (!b[i]) break; } if (!same) street_t = vt + 250;   /* a new street says its name for two and a half seconds */
            if (vt < street_t && !say_t && b[0]) { panel(16 + r * 2 + 6, H - 64, jt_text_width(JT_FACE_BODY, b) + 16, 20, 0x0B0E12, 130); text(b, 16 + r * 2 + 14, H - 62, 0xF5F5F7, JT_FACE_BODY); } }
        const char *o = objective(); if (o[0] && !card_t) text_mid(o, 12, 0xFFD23F, JT_FACE_BOLD, 0);
        if (step_left > 0) { int s = step_left / 100; l = utoa10((unsigned)(s / 60), b); b[l++] = ':'; b[l++] = (char)('0' + s % 60 / 10); b[l++] = (char)('0' + s % 10); b[l] = 0; big_mid(b, W / 2, 38, 24, s < 20 ? 0xFF6A5E : 0xF5F5F7, 256); }
        int clear = bigmap ? 0 : 16 + r * 2;
        if (say_t > 0) { char q[160]; int n = 0; const char *part[3] = {say_who, ": ", say_what}; for (int i = 0; i < 3; i++) for (const char *c = part[i]; *c && n < 158; ) q[n++] = *c++; q[n] = 0; text_mid(q, H - 60, 0xF5F5F7, JT_FACE_BODY, clear); } else if (msg[0]) text_mid(msg, H - 60, 0xF5F5F7, JT_FACE_BODY, clear);
        if (card_t > 0) { int a = card_t < 50 ? card_t * 5 : 256, y = H / 3 - 30; if (card_kind != 2) panel(0, y - 14, W, 112, 0x0B0E14, 120 * a / 256); big_mid(card_kind == 1 && !done_ ? "MISSION PASSED" : card_a, W / 2, y, 46, card_kind == 2 ? 0xE0362C : 0xFFD23F, a); if (card_kind == 1 && !done_) big_mid(card_a, W / 2, y + 50, 20, 0x8FE38A, a); if (card_b[0]) text_mid(card_b, y + (card_kind == 1 && !done_ ? 74 : 60), 0xF5F5F7, JT_FACE_BODY, 0); }
        if (paused && !stepping) { panel(0, 0, W, H, 0x0B0E14, 130); big_mid("PAUSED", W / 2, H / 2 - 30, 48, 0xFFD23F, 256); }
    }
    if (title || (paused && !stepping)) { char hb[96]; const char *k = jt_text_hints(JT_FACE_BODY, "wasd move   e car   space shoot   r run   tab swap   p pause   esc close", W - 24, hb); panel(0, H - 26, W, 26, 0x0B0E12, 130); text(k, (W - jt_text_width(JT_FACE_BODY, k)) / 2, H - 22, 0xC8CDD4, JT_FACE_BODY); }   /* 30.17.1, Joshua: "way too much text". The keys are on the title and the pause, and never over the game */
}
static void render(void) {   /* the scene into the window */
    int s = jt_scale(&win), W = (int)win.width * s, H = (int)win.height * s; rw = half ? W / 2 : W; rh = half ? H / 2 : H;
    if (rw * rh > fbn) { fbn = rw * rh > 300000 ? rw * rh : rw * rh * 3 / 2;   /* room to grow, but for a window near the whole screen (30.22.0): dragging the corner asks again and again, and nothing is given back */ fb = grab(4ul * (unsigned long)fbn); zb = grab(4ul * (unsigned long)fbn); }
    camera(); scene(); all(fill_job); out_px = win.pixels; out_w = W; out_h = H; all(show_job); S = s; hud(); drawn_at = vt;
}
