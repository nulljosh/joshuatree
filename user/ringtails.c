/* ringtails: Ringtails as a ring-3 program (30.60.0, the Pi): five quick games against seven animals.
 *
 * Joshua's Ringtails (nulljosh/ringtails). The rules are ringtails_sim.h; this draws the room from above, takes the keys and runs the
 * party. One player, the rest are bots: arrows or WASD walk, Space jumps, F shoves. Knocked out, the same keys aim a pie and F throws
 * it. P or Esc pauses, Q leaves. 2 to 8 on the title sets how many animals. Nothing is kept. Drawn the same in every theme.
 * tools/checks/arm64-ringtails-check.py plays whole matches on the Mac and drives the program in QEMU. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "ringtails_sim.h"

#define STEP (1.0f / 30)
#define INK   0x00F6F2EAu
#define HINT  0x00C2BCB0u
#define GOLD  0x00FFD84Du
#define PANEL 0x001A1C22u
#define RED   0x00FF5A4Du

enum { TITLE, CARD, PLAY, PAUSED, RESULT, FINAL };

static struct jt_window_info win JT_DATA;
static struct rt g JT_DATA;
static int stage JT_DATA, animals JT_DATA, said JT_DATA, splats JT_DATA, booms JT_DATA;
static float u JT_DATA, owed JT_DATA, wait JT_DATA, msg_t JT_DATA, shake JT_DATA, tap_x JT_DATA, tap_z JT_DATA, tap_t JT_DATA;

static const unsigned coat[RT_SEATS] = {RED, 0x003D9BFFu, 0x00FFC52Eu, 0x004FD16Bu, 0x00B07A4Au, 0x00FF8F2Eu, 0x00E8E8EEu, 0x00FF86C0u};

static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, int a, int b) { char l[120]; int n = put(l, 0, s); n = num(l, n, a); n = put(l, n, " "); n = num(l, n, b); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }

/* ---- drawing ---- */
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static int ox(void) { return (int)win.width / 2 + (shake > 0 ? (int)(shake * 30) % 2 * 6 - 3 : 0); }
static int sx(float x) { return ox() + (int)(x * u); }
static int sy(float z) { return (int)win.height / 2 + 8 + (int)(z * u); }
static void disc(int x, int y, int r, unsigned c) {   /* spans of device pixels: cheap enough for a whole room of them */
    int k = jt_scale(&win), R = (r < 1 ? 1 : r) * k + k / 2, half = 0;
    for (int dy = -R; dy <= R; dy++) {
        int room = R * R - dy * dy + R;
        while ((half + 1) * (half + 1) <= room) half++;
        while (half > 0 && half * half > room) half--;
        jt_fill_dev(&win, x * k + k / 2 - half, y * k + k / 2 + dy, 2 * half + 1, 1, c);
    }
}
static void dot(float x, float z, float y, float r, unsigned c) { disc(sx(x), sy(z) - (int)(y * u * 0.8f), (int)(r * u), c); }
static void slab(float x0, float z0, float x1, float z1, unsigned c) { rect(sx(x0), sy(z0), sx(x1) - sx(x0), sy(z1) - sy(z0), c); }
static int text(int face, int x, int y, unsigned c, const char *s) { return jt_text_draw(&win, face, x, y, c, s); }
static void over(int face, int x, int y, unsigned c, const char *s) { text(face, x - jt_text_width(face, s) / 2, y, c, s); }
static void middle(int face, int y, unsigned c, const char *s) { over(face, (int)win.width / 2, y, c, s); }

/* The game's eight animals (critter.gd KINDS, one to a seat), each told by its head: ears, spines, a bill or a stripe.
   x, y and r are the head on screen; dx is where it looks. */
static void face(int i, int x, int y, int r, int dx, int stun) {
    unsigned c = coat[i], dark = 0x00141414u;
    int e = r * 2 / 5, ex = x + dx, gap = r * 2 / 5;
    switch (i) {
    case 2: case 7: {   /* fox: sharp ears. rabbit: long ones */
        int n = i == 7 ? 6 : 4;
        for (int k = 0; k < n; k++) { int rr = i == 7 ? e * 3 / 4 : e - k * e / n, yy = y - r / 2 - k * e * 3 / 5, xx = r * (i == 7 ? 2 : 3) / 5 + (i == 7 ? k * e / 12 : k * e / 6);
            disc(x - xx, yy, rr, c); disc(x + xx, yy, rr, c); if (i == 7 && k > 1) { disc(x - xx, yy, rr / 2, 0x00FFD0DCu); disc(x + xx, yy, rr / 2, 0x00FFD0DCu); } }
        break; }
    case 5: {   /* hedgehog: seven spikes fanned over the top, each thinning to a point */
        static const signed char sp[7][2] = {{-20, 0}, {-17, 10}, {-10, 17}, {0, 20}, {10, 17}, {17, 10}, {20, 0}};
        for (int k = 0; k < 7; k++) for (int t = 0; t <= 6; t++) { int d = r * (18 + t * 2) / 20; disc(x + sp[k][0] * d / 20, y - sp[k][1] * d / 20, r * (6 - t) / 24, 0x00C89060u); }
        break; }
    case 3: break;   /* duck: no ears */
    case 6: disc(x - gap, y - r * 4 / 5, e, c); disc(x + gap, y - r * 4 / 5, e, c); break;   /* frog: eyes on top */
    case 4: disc(x - r, y - r / 2, e * 5 / 4, c); disc(x + r, y - r / 2, e * 5 / 4, c); disc(x - r, y - r / 2, e * 2 / 3, 0x00FFB0C0u); disc(x + r, y - r / 2, e * 2 / 3, 0x00FFB0C0u); break;   /* possum: big pink ears */
    default: disc(x - r * 7 / 10, y - r * 7 / 10, e, c); disc(x + r * 7 / 10, y - r * 7 / 10, e, c); break;   /* raccoon, skunk */
    }
    disc(x, y, r, c);
    if (i == 1) for (int k = -r; k <= 0; k += 2) disc(x, y + k, r / 6, 0x00FFFFFFu);   /* skunk: the stripe */
    int eyy = i == 6 ? y - r * 4 / 5 : y - r / 10;
    if (i == 0) for (int k = -r * 3 / 5; k <= r * 3 / 5; k++) disc(ex + k, eyy + (k < 0 ? -k : k) / 8, e * 4 / 5, 0x00303038u);   /* raccoon: the mask, one band across */
    disc(ex - gap, eyy, r / 4, stun ? INK : i == 0 ? 0x00FFFFFFu : dark); disc(ex + gap, eyy, r / 4, stun ? INK : i == 0 ? 0x00FFFFFFu : dark);
    if (i == 3) { for (int k = -r / 2; k <= r / 2; k++) disc(ex + k, y + r * 9 / 20, r / 4 - (k < 0 ? -k : k) / 8, 0x00FFD070u); for (int k = -r / 3; k <= r / 3; k++) disc(ex + k, y + r * 9 / 20, 0, 0x00A87820u); }   /* duck: a wide flat bill */
    else if (i == 6) for (int k = -r / 2; k <= r / 2; k += 2) disc(ex + k, y + r * 2 / 5, 1, dark);
    else disc(ex, y + r * 2 / 5, r / 6, dark);
}
static void room(void) {
    static const unsigned wall[RT_GAMES] = {0x003A3F66u, 0x002D4D63u, 0x006B3F4Du, 0x003C5A4Cu, 0x007A5A2Eu, 0x005A4A48u, 0x0035507Au, 0x002C5F5Au};
    rect(0, 0, (int)win.width, (int)win.height, wall[g.game]);
    switch (g.game) {
    case RUMBLE: { float r = rt_radius(&g); dot(0, 0.25f, 0, r, 0x006A4020u); dot(0, 0, 0, r, 0x00B9805Au); dot(0, 0, 0, r * 0.82f, 0x00C99468u); break; }
    case CRUMBLE:
        for (int i = 0; i < CR_X * CR_Z; i++) {
            static const unsigned shade[3] = {0x00E8524Fu, 0x00FFB13Du, 0x005FB0D5u};
            float x, z; rt_tile(i, &x, &z);
            if (g.life[i] <= 0) continue;
            float s = CR_SIZE * (g.life[i] > 2 ? 0.47f : g.life[i] > 1 ? 0.4f : 0.3f);
            slab(x - s, z - s, x + s, z + s, shade[i % 3]);
        }
        break;
    case SNACKS: {
        static const float wx[3] = {0, 7.2f, -7.2f}, wz[3] = {-4.6f, 0.5f, 0.5f};
        slab(-9, -6, 9, 6, 0x00F0B45Au);
        dot(wx[g.spot], wz[g.spot], 0, 1.7f, 0x008EFFA0u); dot(wx[g.spot], wz[g.spot], 0, 1.35f, 0x00F0B45Au);
        for (int i = 0; i < g.nloose; i++) { const struct rt_loose *l = &g.loose[i]; dot(l->x, l->z, 0, 0.16f, 0x00B08040u); dot(l->x, l->z, l->y, 0.26f, 0x00E0555Au); }
        break; }
    case LIGHTS:
        slab(-11, -5.5f, 11.2f, 5.5f, g.state == 2 ? 0x00C8D890u : 0x00355C6Au);
        slab(8.4f, -5.5f, 9.9f, 5.5f, 0x00E8E8EEu); slab(8.6f, -1.6f, 8.8f, 1.6f, 0x00707780u);   /* the fridge */
        dot(10.5f, 1.6f, 0, 0.8f, g.state == 0 ? 0x00555A66u : 0x00E8C4A0u);                          /* the homeowner */
        if (g.state == 2) { dot(10.25f, 1.45f, 0, 0.14f, 0x00141414u); dot(10.75f, 1.45f, 0, 0.14f, 0x00141414u); }
        break;
    case ALARM: slab(-8, -5.5f, 8, 5.5f, 0x006FBF73u); break;
    case SPIN:
        dot(0, 0, 0, 6.6f, 0x002F7D8Cu);
        for (int m = 0; m < g.nmops; m++) {
            float a = g.mop[m], c = rt_cos(a), s = rt_sin(a);
            for (float d = 1.2f; d < 6.6f; d += 0.3f) dot(c * d, s * d, 0.35f, 0.2f, m ? 0x00FF86C0u : 0x00E8D8A0u);
            dot(c * 6.4f, s * 6.4f, 0.35f, 0.5f, INK);
        }
        dot(0, 0, 0.3f, 0.9f, 0x00707780u);
        break;
    case PAINT:
        slab(-PA_X * PA_SIZE / 2 - 0.25f, -PA_Z * PA_SIZE / 2 - 0.25f, PA_X * PA_SIZE / 2 + 0.25f, PA_Z * PA_SIZE / 2 + 0.25f, 0x00A89CB4u);
        for (int i = 0; i < PA_X * PA_Z; i++) { float x, z; rt_cell(i, &x, &z); float s = PA_SIZE * 0.47f; slab(x - s, z - s, x + s, z + s, g.own[i] < 0 ? 0x00DCD6E2u : coat[g.own[i]]); }
        if (g.live) { dot(g.cx, g.cz, 0, 0.6f, 0x00303440u); dot(g.cx, g.cz, 0.5f, 0.45f, GOLD); }
        break;
    default:
        slab(-8.5f, -5.75f, 8.5f, 5.75f, 0x00C9A0E8u - 0x00002040u);
        for (int i = 0; i < 4; i++) dot(i & 1 ? 4.6f : -4.6f, i & 2 ? 2.6f : -2.6f, 0.5f, 1.0f, 0x008A5A3Au);
        break;
    }
}
static void animal(int i) {
    const struct rt_animal *a = &g.p[i];
    if (a->y < -8) return;
    int heads = g.twist == TW_HEADS;
    float r = RADIUS * (a->y < -1 ? 1 + a->y / 10 : 1);
    if (rt_floor(&g, a->x, a->z) > -50) dot(a->x, a->z, 0, r * 0.9f, 0x00303030u);
    if (i == 0) dot(a->x, a->z, a->y + 0.35f, r * 1.3f, INK);   /* you wear a ring */
    dot(a->x - a->fx * 0.5f, a->z - a->fz * 0.5f, a->y + 0.25f, r * 0.45f, coat[i]);   /* the tail */
    dot(a->x, a->z, a->y + 0.35f, r, coat[i]);
    float hx = a->x + a->fx * 0.25f, hz = a->z + a->fz * 0.25f, hr = r * (heads ? 1.15f : 0.68f), hy = a->y + 0.75f;
    face(i, sx(hx), sy(hz) - (int)(hy * u * 0.8f), (int)(hr * u), (int)(a->fx * hr * u * 0.3f), a->stun > 0);
    if (a->jam > 0) dot(a->x, a->z, a->y + 0.5f, r * 0.45f, 0x00C0306Au);
    if (g.game == SNACKS) for (int k = 0; k < a->load; k++) dot(a->x, a->z, a->y + 1.5f + k * 0.35f, 0.24f, 0x00E0555Au);
}
static const char *score_of(int i, char *l) {
    const struct rt_animal *a = &g.p[i];
    l[0] = 0;
    if (a->out) return "out";
    if (g.game == SNACKS) num(l, 0, (int)a->score);
    else if (g.game == PAINT) put(l, num(l, 0, (int)(a->score * 100 / (PA_X * PA_Z))), "%");
    else if (g.game == DOUGHNUT) put(l, num(l, 0, (int)a->score), "/10");
    else if (g.game == LIGHTS) { if (a->home) return "made it"; put(l, num(l, 0, (int)rt_clamp((a->x + 9.6f) * 100 / 18, 0, 99)), "%"); }
    else if (g.game == ALARM && rt_has_clock(&g, i)) return "CLOCK";
    return l;
}
static void everybody(void) {
    int order[RT_SEATS];
    for (int i = 0; i < g.n; i++) { int j = i; while (j && g.p[order[j - 1]].z > g.p[i].z) { order[j] = order[j - 1]; j--; } order[j] = i; }   /* nearest drawn last */
    for (int i = 0; i < g.n; i++) animal(order[i]);
    for (int c = 0; c < g.ncans; c++) { const struct rt_can *k = &g.cans[c]; dot(k->x, k->z, k->y + 0.3f, 0.32f, k->fuse >= 0 && (int)(k->fuse * 10) % 2 ? GOLD : RED); dot(k->x, k->z, k->y + 0.62f, 0.14f, INK); }
    for (int k = 0; k < g.npies; k++) { const struct rt_pie *p = &g.pies[k]; dot(p->tx, p->tz, 0, 1.3f * p->t, 0x00806040u); dot(p->tx, p->tz, (1 - p->t) * 8, 0.5f, 0x00FFF2D0u); }
    for (int i = 0; i < g.nclocks; i++) { const struct rt_clock *c = &g.clocks[i]; const struct rt_animal *h = &g.p[c->who]; int hot = (int)(c->fuse * (c->fuse < 2 ? 10 : 4)) % 2; dot(h->x, h->z, h->y + 2.0f, 0.45f, hot ? RED : GOLD); dot(h->x, h->z, h->y + 2.0f, 0.25f, INK); }
    if (g.game == DOUGHNUT) { dot(g.dx, g.dz, g.dy, 0.45f, GOLD); dot(g.dx, g.dz, g.dy, 0.16f, 0x008A5A3Au); }
    if (g.p[0].out && rt_alive(&g) > 1) { const struct rt_animal *a = &g.p[0]; slab(a->aimx - 0.7f, a->aimz - 0.05f, a->aimx + 0.7f, a->aimz + 0.05f, INK); slab(a->aimx - 0.05f, a->aimz - 0.7f, a->aimx + 0.05f, a->aimz + 0.7f, INK); }
    for (int i = 0; i < g.n; i++) {   /* names last, over everything */
        const struct rt_animal *a = &g.p[i];
        if (a->y < -2 || a->out) continue;
        char l[24], line[48];
        const char *s = score_of(i, l);
        int n = put(line, 0, rt_name[i]);
        if (s[0]) { n = put(line, n, " "); put(line, n, s); }
        float up = 1.6f + a->load * 0.35f + (g.game == ALARM && rt_has_clock(&g, i) ? 1.0f : 0);   /* clear of what is carried */
        int y = sy(a->z) - (int)((a->y + up) * u * 0.8f) - 16;
        over(i ? JT_FACE_BODY : JT_FACE_BOLD, sx(a->x), y < 30 ? 30 : y, i ? coat[i] : INK, line);   /* one line: rows of animals stay readable */
    }
}
static void hud(void) {
    int W = (int)win.width, H = (int)win.height; char l[96];
    rect(0, 0, W, 28, PANEL);
    int n = put(l, 0, "Round "); n = num(l, n, g.round); n = put(l, n, " of "); num(l, n, g.rounds); text(JT_FACE_BODY, 10, 6, HINT, l);
    n = put(l, 0, rt_game_name[g.game]); if (g.twist) { n = put(l, n, ", "); put(l, n, rt_twist_name[g.twist]); }
    middle(JT_FACE_BOLD, 6, INK, l);
    num(l, 0, g.limit > g.t ? (int)(g.limit - g.t + 0.99f) : 0); text(JT_FACE_BOLD, W - 10 - jt_text_width(JT_FACE_BOLD, l), 6, g.limit - g.t < 8 ? GOLD : INK, l);
    if (msg_t > 0 && g.msg[0]) { int w = jt_text_width(JT_FACE_BOLD, g.msg) + 24; rect((W - w) / 2, 34, w, 26, PANEL); middle(JT_FACE_BOLD, 39, GOLD, g.msg); }
    if (g.p[0].out && !g.over) middle(JT_FACE_BODY, H - 22, GOLD, "You're out. Move the cross and press F to throw a pie.");
}
static void panel(int h) { rect(40, ((int)win.height - h) / 2, (int)win.width - 80, h, PANEL); }
static void title(void) {
    int H = (int)win.height, y = H / 2 - 120; char l[64];
    rect(0, 0, (int)win.width, H, 0x00232A44u);
    middle(JT_FACE_BOLD, y, GOLD, "Ringtails");
    middle(JT_FACE_BODY, y + 30, INK, "Five quick games. Small animals. A house at night.");
    for (int i = 0; i < animals; i++) { int x = (int)win.width / 2 + (2 * i - animals + 1) * 24; face(i, x, y + 76, 15, 0, 0); if (!i) over(JT_FACE_BODY, x, y + 96, INK, "You are Biscuit"); }
    int n = put(l, 0, "2 to 8: "); n = num(l, n, animals); put(l, n, " animals");
    middle(JT_FACE_BODY, y + 126, HINT, l);
    middle(JT_FACE_BOLD, y + 158, INK, "Enter starts the party");
    middle(JT_FACE_BODY, y + 190, HINT, "Arrows or WASD walk   Space jumps   F shoves   P pauses");
}
static void table(int y, int gains) {   /* who has what, best first */
    int order[RT_SEATS]; char l[24];
    for (int i = 0; i < g.n; i++) { int j = i; while (j && g.p[order[j - 1]].points < g.p[i].points) { order[j] = order[j - 1]; j--; } order[j] = i; }
    for (int k = 0; k < g.n; k++, y += 22) {
        int i = order[k], x = (int)win.width / 2 - 110;
        face(i, x, y + 9, 8, 0, 0);
        text(i ? JT_FACE_BODY : JT_FACE_BOLD, x + 16, y, INK, i ? rt_name[i] : "You (Biscuit)");
        if (gains) { l[0] = '+'; num(l, 1, g.p[i].gain); text(JT_FACE_BODY, x + 150, y, g.p[i].gain ? GOLD : HINT, l); }
        num(l, 0, g.p[i].points); text(JT_FACE_BOLD, x + 204, y, INK, l);
    }
}
static int best(void) { int b = 0; for (int i = 1; i < g.n; i++) if (g.p[i].points > g.p[b].points) b = i; return b; }
static void draw(void) {
    if (stage == TITLE) { title(); return; }
    room(); everybody(); hud();
    int H = (int)win.height; char l[96];
    if (stage == CARD) {
        panel(130);
        int y = H / 2 - 52;
        middle(JT_FACE_BOLD, y, GOLD, rt_game_name[g.game]);
        middle(JT_FACE_BODY, y + 28, INK, rt_game_how[g.game]);
        if (g.twist) middle(JT_FACE_BOLD, y + 54, 0x00FF86C0u, rt_twist_name[g.twist]);
        middle(JT_FACE_BODY, y + 82, HINT, "Enter to play");
    } else if (stage == PAUSED) {
        panel(70); middle(JT_FACE_BOLD, H / 2 - 24, INK, "Paused"); middle(JT_FACE_BODY, H / 2 + 6, HINT, "P goes on   Q leaves the party");
    } else if (stage == RESULT || stage == FINAL) {
        int h = 92 + g.n * 22, y = (H - h) / 2 + 12;
        panel(h);
        if (stage == FINAL) { int b = best(), n = put(l, 0, b ? rt_name[b] : "You"); put(l, n, b ? " wins the party" : " win the party"); middle(JT_FACE_BOLD, y, GOLD, l); }
        else middle(JT_FACE_BOLD, y, GOLD, rt_game_name[g.game]);
        table(y + 30, stage == RESULT);
        middle(JT_FACE_BODY, y + 40 + g.n * 22, HINT, stage == FINAL ? "Enter for another party   Esc goes back" : "Enter goes on");
    }
}

/* ---- playing ---- */
static void card(void) { stage = CARD; wait = 5; said = g.said; msg_t = 0; say("ringtails: round ", g.round, g.game); }
static void party(void) { rt_party(&g, now() * 2654435761u + 1, animals, 1); card(); }
static void begin(void) { stage = PLAY; owed = 0; tap_t = 0; wait = 0; g.p[0].want_jump = 0; g.p[0].want_shove = 0; say("ringtails: play ", g.game, g.n); }
static void result(void) { rt_award(&g); stage = RESULT; say("ringtails: result ", g.round, g.p[0].points); }
static void onward(void) {
    if (stage == CARD) begin();
    else if (stage == RESULT) {
        if (g.round >= g.rounds) { stage = FINAL; say("ringtails: final ", best(), g.p[best()].points); }
        else { rt_next(&g); card(); }
    } else party();
}
static void home(void) { stage = TITLE; say("ringtails: title ", animals, 0); }
static void steer(void) {
    int h = jt_held(); float x = 0, z = 0;
    if (h > 0) { x = (h & JT_HELD_RIGHT ? 1.0f : 0) - (h & JT_HELD_LEFT ? 1.0f : 0); z = (h & JT_HELD_DOWN ? 1.0f : 0) - (h & JT_HELD_UP ? 1.0f : 0); }
    if (x != 0 || z != 0) tap_t = 0;
    else if (tap_t > 0) { x = tap_x; z = tap_z; tap_t -= STEP; }
    g.p[0].mx = x; g.p[0].mz = z;
}
static int run(unsigned ticks) {   /* 1 when there is something new to draw */
    float s = ticks * 0.01f;
    if (stage == CARD) { wait -= s; if (wait <= 0) { begin(); return 1; } return 0; }
    if (stage != PLAY) return 0;
    owed += s; if (owed > 4 * STEP) owed = 4 * STEP;   /* a long stall does not fast-forward the game */
    int dirty = 0;
    while (owed >= STEP) {
        owed -= STEP; dirty = 1;
        msg_t -= STEP; shake -= STEP;
        if (g.over) { wait -= STEP; if (wait <= 0) { result(); break; } continue; }
        steer(); rt_step(&g, STEP);
        if (g.said != said) { said = g.said; msg_t = 2; }
        if (g.booms != booms || g.splats != splats) { if (g.booms != booms) shake = 0.3f; booms = g.booms; splats = g.splats; }
        if (g.over) { wait = 1.2f; say("ringtails: over ", g.game, (int)g.t); }
    }
    return dirty;
}
static int key(int k) {   /* 0 when it did nothing */
    int enter = k == '\n' || k == JT_KEY_ENTER, up = k == JT_KEY_UP || k == 'w', down = k == JT_KEY_DOWN || k == 's', left = k == JT_KEY_LEFT || k == 'a', right = k == JT_KEY_RIGHT || k == 'd';
    if (stage == TITLE) {
        if (k >= '2' && k <= '8') animals = k - '0';
        else if (left && animals > 2) animals--;
        else if (right && animals < 8) animals++;
        else if (enter || k == ' ') party();
        else return 0;
    } else if (stage == PLAY) {
        if (k == 'p' || k == JT_KEY_ESC) { stage = PAUSED; say("ringtails: paused x ", (int)(g.p[0].x * 10), (int)(g.p[0].z * 10)); }
        else if (k == ' ') { g.p[0].want_jump = 0.1f; say("ringtails: jump ", g.game, 0); }
        else if (k == 'f' || k == 'j' || enter) { g.p[0].want_shove = 1; say("ringtails: shove ", g.game, 0); }
        else if (up || down || left || right) { tap_x = right - left; tap_z = down - up; tap_t = 0.15f; }
        else return 0;
    } else if (stage == PAUSED) {
        if (k == 'p' || k == ' ' || k == JT_KEY_ESC) { stage = PLAY; owed = 0; }
        else if (k == 'q') home();
        else return 0;
    } else {
        if (k == JT_KEY_ESC) home();
        else if (enter || k == ' ') onward();
        else return 0;
    }
    return 1;
}
static void fit(void) { float a = win.width / 23.0f, b = win.height / 16.0f; u = a < b ? a : b; }

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "ringtails: no window\n", 21); jt_exit(1); }
    jt_write(1, "ringtails: kinds raccoon skunk fox duck possum hedgehog frog rabbit\n", 68);
    animals = 6; fit(); home(); draw();
    unsigned flags = JT_POLL_PRESENT, last = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags), dirty = 0;
        flags = 0;
        if (r == 1) {
            if (jt_window_resized(&ev, &win)) { fit(); dirty = 1; }
            else if (ev.kind == JT_EV_CLICK) {
                if (jt_click_out(&ev, &win)) break;
                if (stage == PLAY) g.p[0].want_shove = 1; else dirty = key(stage == PAUSED ? 'p' : '\n');
            } else if (ev.kind == JT_EV_KEY) {
                if (ev.a == JT_KEY_ESC && stage == TITLE) break;
                dirty = key(ev.a);
            }
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t - last >= 3) { if (run(t - last)) dirty = 1; last = t; }
        if (dirty) { draw(); flags = JT_POLL_PRESENT; } else if (r != 1) jt_sched_yield();
    }
    jt_write(1, "ringtails: closed\n", 18);
    jt_exit(0);
}
