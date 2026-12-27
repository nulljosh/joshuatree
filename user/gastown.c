/* gastown: Gastown as a ring-3 program (30.59.0, the Pi): raise the Steam Clock.
 *
 * Joshua's Gastown (nulljosh/gastown). The town's rules are gastown_sim.h; this draws it, takes orders and keeps it. Click one of the
 * crew, then a patch to gather it or the ground to walk there; drag over empty ground to box several, or E for everyone. 1 to 4 build,
 * X pulls down, arrows or WASD look around, the wheel zooms, Space pauses, Esc steps back out to the title. The town saves itself to
 * JT/GASTOWN.TXT every sixty ticks and on the way out; one that cannot be read is kept as GASTOWN.OLD. Drawn the same in every theme.
 * tools/checks/arm64-gastown-check.py plays the rules on the Mac and drives the program in QEMU. */
#include "jtsys.h"
#include "libjt/text.h"
#include "libjt/hires.h"
#include "gastown_sim.h"

#define INK   0x00F2F2F4u
#define HINT  0x00A9ADB4u
#define GOLD  0x00FFD60Au
#define PANEL 0x00161719u
#define PICK  0x002E4A66u
#define TOP_H 28
#define BAR_H 30
#define SAVE_CAP 8192

static struct jt_window_info win JT_DATA;
static struct gt g JT_DATA;
static char file[SAVE_CAP] JT_DATA;
static char toast[96] JT_DATA;
static int town JT_DATA, saved JT_DATA, ts JT_DATA, cam_x JT_DATA, cam_y JT_DATA, paused JT_DATA, pick JT_DATA, demolish JT_DATA;
static int boxing JT_DATA, bx0 JT_DATA, by0 JT_DATA, bx1 JT_DATA, by1 JT_DATA, toast_left JT_DATA, acc JT_DATA;
static unsigned sel JT_DATA;   /* who is picked, a bit each */

static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static int put(char *d, int n, const char *s) { while (*s) d[n++] = *s++; d[n] = 0; return n; }
static int num(char *d, int n, int v) { char t[12]; int k = 0; if (v < 0) { d[n++] = '-'; v = -v; } do t[k++] = (char)('0' + v % 10); while ((v /= 10)); while (k) d[n++] = t[--k]; d[n] = 0; return n; }
static void say(const char *s, int a, int b) { char l[120]; int n = put(l, 0, s); n = num(l, n, a); n = put(l, n, " "); n = num(l, n, b); l[n++] = '\n'; jt_write(1, l, (unsigned)n); }
static void tell(const char *s) { put(toast, 0, s); toast_left = 450; }

/* ---- what is kept ---- */
static void store(void) {
    int n = gt_save(&g, file);
    if (jt_writefile("GASTOWN.TXT", file, (unsigned)n) != n) { tell("The card would not keep the town."); return; }
    saved = 1;
}
static void load(void) {
    int n = jt_readfile("GASTOWN.TXT", file, SAVE_CAP - 1);
    saved = 0;
    if (n <= 0) return;
    file[n < SAVE_CAP - 1 ? n : 0] = 0;
    if (n < SAVE_CAP - 1 && gt_load(&g, file)) { saved = 1; return; }
    n = jt_readfile("GASTOWN.TXT", file, SAVE_CAP);
    if (n > 0) jt_writefile("GASTOWN.OLD", file, (unsigned)n);
    tell("The saved town could not be read. It is kept as GASTOWN.OLD.");
    say("gastown: could not read ", n, 0);
}

/* ---- where things are ---- */
static int left(void) { return (int)win.width / 2 - cam_x * ts / 32; }
static int up(void) { return (int)win.height / 2 - cam_y * ts / 32; }
static int mid_x(int col) { return left() + col * ts + ts / 2; }
static int mid_y(int row) { return up() + row * ts + ts / 2; }
static int tile_of(int v, int origin) { int d = v - origin; return d < 0 ? -1 : d / ts; }
static void keep_in(void) { if (cam_x < 0) cam_x = 0; if (cam_y < 0) cam_y = 0; if (cam_x > GT_SIZE * 32) cam_x = GT_SIZE * 32; if (cam_y > GT_SIZE * 32) cam_y = GT_SIZE * 32; }
static void zoom(int by) {
    static const int sizes[4] = {12, 16, 24, 32};
    int i = 0;
    while (i < 3 && sizes[i] < ts) i++;
    i += by; ts = sizes[i < 0 ? 0 : i > 3 ? 3 : i];
}

/* ---- drawing ---- */
static void rect(int x, int y, int w, int h, unsigned c) { jt_fill(&win, x, y, w, h, c); }
static void disc(int x, int y, int r, unsigned c) {   /* spans of device pixels: cheap enough for a whole town of them */
    int k = jt_scale(&win), R = (r < 1 ? 1 : r) * k + k / 2;
    for (int dy = -R; dy <= R; dy++) {
        int half = 0, room = R * R - dy * dy + R;
        while ((half + 1) * (half + 1) <= room) half++;
        jt_fill_dev(&win, x * k + k / 2 - half, y * k + k / 2 + dy, 2 * half + 1, 1, c);
    }
}
static int text(int face, int x, int y, unsigned c, const char *s) { return jt_text_draw(&win, face, x, y, c, s); }
static void middle(int face, int y, unsigned c, const char *s) { text(face, ((int)win.width - jt_text_width(face, s)) / 2, y, c, s); }
static int night(void) { int h = gt_hour(&g); return h >= 20 || h < 6; }
static unsigned shade(unsigned c) { return night() ? ((c >> 1 & 0x7F7F7F) + (c >> 2 & 0x3F3F3F)) : c; }

static void ground(void) {
    static const unsigned tile[6] = {0x0045474Cu, 0x008C8E94u, 0x00262A32u, 0x00B0455Eu, 0x006E6238u, 0x00245A8Au};
    int W = (int)win.width, H = (int)win.height, x0 = left(), y0 = up();
    rect(0, 0, W, H, 0x000C0D10u);
    for (int r = tile_of(0, y0) < 0 ? 0 : tile_of(0, y0); r < GT_SIZE && y0 + r * ts < H; r++) {
        int c = tile_of(0, x0) < 0 ? 0 : tile_of(0, x0);
        while (c < GT_SIZE && x0 + c * ts < W) {   /* a run of one kind is one fill */
            int t = g.grid[r][c], e = c + 1;
            while (e < GT_SIZE && g.grid[r][e] == t && x0 + e * ts < W) e++;
            rect(x0 + c * ts, y0 + r * ts, (e - c) * ts, ts, shade(tile[t]));
            if (t == T_BUILDING) for (; c < e; c++) rect(x0 + c * ts + 2, y0 + r * ts + 2, ts - 4, ts - 4, night() && (c * 7 + r * 3) % 9 == 0 ? 0x00C9A65Au : shade(0x00323844u));
            c = e;
        }
    }
}
static void things(void) {
    int W = (int)win.width, H = (int)win.height;
    static const unsigned stuff[R_KINDS] = {0x0058C46Au, 0x00C79A62u, 0x00FFE14Du};
    for (int i = 0; i < g.n_nodes; i++) {
        const struct gt_node *n = &g.nodes[i];
        int x = mid_x(n->col), y = mid_y(n->row), r = ts * 2 / 5;
        if (x < -ts || y < -ts || x > W + ts || y > H + ts) continue;
        if (n->left <= 0) { disc(x, y, ts / 8, 0x00505258u); continue; }
        disc(x, y, r + 1, 0x00141518u);
        if (n->kind == R_MATERIALS) rect(x - r * 3 / 4, y - r * 3 / 4, r * 3 / 2, r * 3 / 2, shade(stuff[n->kind]));
        else disc(x, y, r * 3 / 4, stuff[n->kind]);
    }
    for (int i = 0; i < g.n_builds; i++) {
        const struct gt_build *b = &g.builds[i];
        int x = left() + b->col * ts, y = up() + b->row * ts, s = gt_wide[b->kind] * ts;
        if (x + s < 0 || y + s < 0 || x > W || y > H) continue;
        if (b->kind == B_SHELTER) { rect(x + 1, y + s / 3, s - 2, s - s / 3 - 1, shade(0x00B9805Au)); for (int k = 0; k < s / 3; k++) rect(x + s / 2 - k * 3 / 2 - 1, y + k, k * 3 + 2, 1, shade(0x007A3E2Cu)); rect(x + s / 2 - s / 8, y + s - s / 3, s / 4, s / 3 - 1, 0x003A2418u); }
        else if (b->kind == B_GENERATOR) { rect(x + 1, y + 1, s - 2, s - 2, shade(0x00707780u)); disc(x + s / 2, y + s / 2, s / 4, GOLD); disc(x + s / 2, y + s / 2, s / 9, PANEL); }
        else if (b->kind == B_DRILL) { rect(x + 1, y + 1, s - 2, s - 2, shade(0x00D9822Eu)); disc(x + s / 2, y + s / 2, s / 3, PANEL); disc(x + s / 2, y + s / 2, g.tick % 2 ? s / 6 : s / 10, INK); }
        else { rect(x + s / 4, y - s / 3, s / 2, s + s / 3 - 1, 0x007A5A3Au); rect(x + s / 5, y - s / 3, s * 3 / 5, 3, GOLD); disc(x + s / 2, y, s / 5, INK); rect(x + s / 2, y - s / 7, 2, s / 7, PANEL); rect(x + s / 2, y, s / 8, 2, PANEL); }
    }
}
static void crew(void) {
    static const unsigned coat[6] = {0x00E0574Cu, 0x004DA3FFu, 0x0058C46Au, 0x00E8A23Au, 0x00E5E5EAu, 0x0046B0A0u};
    for (int k = 0; k < g.n_men; k++) {
        const struct gt_man *m = &g.men[k];
        int x = mid_x(m->col) + (k % 3 - 1) * ts / 6, y = mid_y(m->row), r = ts / 3;
        if (sel >> k & 1) for (int i = m->at; i < m->len; i += 2) disc(mid_x(m->path[i] % GT_SIZE), mid_y(m->path[i] / GT_SIZE), ts / 10, GOLD);
        if (sel >> k & 1) disc(x, y, r + 3, GOLD);
        disc(x, y, r, coat[m->name % 6]);
        disc(x, y - r * 2 / 3, r / 2, 0x00E8C4A0u);
        if (sel >> k & 1) text(JT_FACE_BOLD, x - jt_text_width(JT_FACE_BOLD, gt_names[m->name]) / 2, y - ts - 6, INK, gt_names[m->name]);
    }
}
static const char *const bar_word[6] = {"1 Shelter", "2 Generator", "3 Drill", "4 Steam Clock", "X Demolish", "Esc Menu"};
static void hud(void) {
    int W = (int)win.width, H = (int)win.height; char l[128];
    rect(0, 0, W, TOP_H, PANEL);
    int n = put(l, 0, "Food "); n = num(l, n, g.res[R_FOOD]); n = put(l, n, "   Materials "); n = num(l, n, g.res[R_MATERIALS]); n = put(l, n, "   Power "); n = num(l, n, g.res[R_POWER]);
    n = put(l, n, "   Crew "); n = num(l, n, g.n_men); n = put(l, n, "/"); num(l, n, gt_beds(&g));
    text(JT_FACE_BOLD, 10, 6, INK, l);
    n = put(l, 0, paused ? "Paused  " : ""); n = put(l, n, "Day "); n = num(l, n, g.tick / GT_DAY + 1); n = put(l, n, ", "); n = num(l, n, gt_hour(&g)); put(l, n, ":00");
    text(JT_FACE_BODY, W - 10 - jt_text_width(JT_FACE_BODY, l), 6, paused ? GOLD : HINT, l);
    rect(0, H - BAR_H, W, BAR_H, PANEL);
    for (int i = 0; i < 6; i++) {
        int x = W * i / 6, w = W * (i + 1) / 6 - x;
        if ((i < 4 && pick == i + 1) || (i == 4 && demolish)) rect(x + 1, H - BAR_H + 2, w - 2, BAR_H - 4, PICK);
        text(JT_FACE_BODY, x + (w - jt_text_width(JT_FACE_BODY, bar_word[i])) / 2, H - BAR_H + 7, i < 4 && !gt_afford(&g, i) ? HINT : INK, bar_word[i]);
    }
    if (toast_left > 0) {
        int w = jt_text_width(JT_FACE_BODY, toast) + 20;
        rect((W - w) / 2, H - BAR_H - 28, w, 24, PANEL);
        middle(JT_FACE_BODY, H - BAR_H - 24, GOLD, toast);
    }
}
static void title(void) {
    int W = (int)win.width, H = (int)win.height; char l[96];
    rect(0, 0, W, H, 0x00101318u);
    for (int i = 0; i < 60; i++) rect((i * 97 + 13) % W, (i * 53 + 29) % H, 1, 9, 0x00304A68u);   /* rain */
    int y = H / 2 - 110;
    middle(JT_FACE_BOLD, y, GOLD, "Gastown");
    middle(JT_FACE_BODY, y + 30, INK, "Raise the Steam Clock: 8,000 materials and 1,000 power.");
    if (saved) {
        int n = put(l, 0, "Enter goes on: day "); n = num(l, n, g.tick / GT_DAY + 1); n = put(l, n, ", "); n = num(l, n, g.n_men); put(l, n, " in the crew");
        middle(JT_FACE_BOLD, y + 76, INK, l);
    }
    middle(JT_FACE_BOLD, y + 108, INK, "1 Easy     2 Medium     3 Hard");
    middle(JT_FACE_BODY, y + 132, HINT, saved ? "starts a new town over this one" : "starts a town");
    middle(JT_FACE_BODY, y + 180, HINT, "Click someone, then a patch to gather it or the ground to walk.");
    middle(JT_FACE_BODY, y + 200, HINT, "Drag to box several, E for everyone. Arrows look around.");
    if (toast_left > 0) middle(JT_FACE_BODY, H - 24, GOLD, toast);
}
static void draw(void) {
    if (!town) { title(); return; }
    ground(); things(); crew();
    if (boxing && (bx1 != bx0 || by1 != by0)) {
        int x = bx0 < bx1 ? bx0 : bx1, y = by0 < by1 ? by0 : by1, w = gt_abs(bx1 - bx0), h = gt_abs(by1 - by0);
        rect(x, y, w, 2, GOLD); rect(x, y + h, w + 2, 2, GOLD); rect(x, y, 2, h, GOLD); rect(x + w, y, 2, h, GOLD);
    }
    hud();
}

/* ---- orders ---- */
static void enter_town(void) {
    town = 1; paused = 0; pick = 0; demolish = 0; sel = 0; boxing = 0; acc = 0; ts = 24;
    cam_x = (g.n_men ? g.men[0].col : 64) * 32 + 16; cam_y = (g.n_men ? g.men[0].row : 64) * 32 + 16;
    say("gastown: view ", (int)win.width, (int)win.height);
}
static void found(int level) {
    gt_new(&g, now() * 2654435761u % 0x7ffffffeu + 1, level);
    enter_town(); store();
    tell("Click someone, then a patch to gather it.");
    say("gastown: new ", (int)g.seed, level);
}
static void leave(void) { store(); town = 0; toast_left = 0; say("gastown: left at ", g.tick, saved); }
static void choose(int kind) {
    char l[96];
    pick = pick == kind + 1 ? 0 : kind + 1; demolish = 0;
    if (!pick) { toast_left = 0; return; }
    int n = put(l, 0, gt_build_name[kind]); n = put(l, n, ":");
    for (int i = 0; i < R_KINDS; i++) if (gt_cost[kind][i]) { n = put(l, n, " "); n = num(l, n, gt_cost[kind][i]); n = put(l, n, i == R_FOOD ? " food" : i == R_MATERIALS ? " materials" : " power"); }
    n = put(l, n, ". "); put(l, n, gt_build_says[kind]);
    tell(l);
}
static void press_bar(int i) {
    if (i < 4) choose(i);
    else if (i == 4) { demolish = !demolish; pick = 0; if (demolish) tell("Click a building to pull it down."); }
    else leave();
}
static void click(int x, int y) {
    boxing = 0;
    if (y >= (int)win.height - BAR_H) { press_bar(x * 6 / (int)win.width); return; }
    if (y < TOP_H) return;
    int col = tile_of(x, left()), row = tile_of(y, up());
    if (pick) {
        int kind = pick - 1;
        if (gt_place(&g, kind, col, row)) {
            say("gastown: built ", kind, g.n_builds);
            if (g.won) { paused = 1; pick = 0; tell("The Steam Clock stands. You win."); store(); say("gastown: won ", g.tick, 0); }
        } else tell(!gt_afford(&g, kind) ? "Not enough for that yet." : kind == B_DRILL ? "A drill goes beside a patch that has none." : "It cannot go there.");
        return;
    }
    if (demolish) { if (gt_demolish(&g, col, row)) say("gastown: pulled ", g.n_builds, 0); return; }
    for (int k = 0; k < g.n_men; k++) {
        int dx = x - (mid_x(g.men[k].col) + (k % 3 - 1) * ts / 6), dy = y - mid_y(g.men[k].row), r = ts / 2 > 9 ? ts / 2 : 9;
        if (gt_abs(dx) <= r && gt_abs(dy) <= r) { sel = 1u << k; tell(gt_names[g.men[k].name]); say("gastown: picked ", k, 1); return; }
    }
    if (!sel) { boxing = 1; bx0 = bx1 = x; by0 = by1 = y; return; }
    int sent = 0;
    if (col >= 0 && row >= 0 && col < GT_SIZE && row < GT_SIZE)
        for (int k = 0; k < g.n_men; k++) if (sel >> k & 1) sent += gt_order(&g, k, col, row);
    say("gastown: sent ", sent, gt_node_at(&g, col, row) >= 0);
    if (!sent) tell("No way there.");
}
static void drag(int x, int y) {
    if (!boxing) return;
    bx1 = x; by1 = y; sel = 0;
    int x0 = bx0 < bx1 ? bx0 : bx1, x1 = bx0 < bx1 ? bx1 : bx0, y0 = by0 < by1 ? by0 : by1, y1 = by0 < by1 ? by1 : by0;
    for (int k = 0; k < g.n_men; k++) { int mx = mid_x(g.men[k].col), my = mid_y(g.men[k].row); if (mx >= x0 && mx <= x1 && my >= y0 && my <= y1) sel |= 1u << k; }
}
static int step_back(void) {   /* Esc, one thing at a time */
    if (sel) sel = 0;
    else if (pick || demolish) { pick = 0; demolish = 0; toast_left = 0; }
    else leave();
    return 1;
}
static int key(int k) {   /* 0 when it did nothing */
    if (!town) {
        if (k >= '1' && k <= '3') found(k - '1');
        else if ((k == '\n' || k == JT_KEY_ENTER) && saved) enter_town();
        else if (k == '\n' || k == JT_KEY_ENTER) found(1);
        else return 0;
        return 1;
    }
    boxing = 0;
    if (k == JT_KEY_ESC) return step_back();
    if (k == ' ') paused = !paused;
    else if (k >= '1' && k <= '4') choose(k - '1');
    else if (k == 'x') press_bar(4);
    else if (k == 'e') { sel = (1u << g.n_men) - 1; tell("Everyone."); }
    else if (k == JT_KEY_UP || k == 'w') cam_y -= 48;
    else if (k == JT_KEY_DOWN || k == 's') cam_y += 48;
    else if (k == JT_KEY_LEFT || k == 'a') cam_x -= 48;
    else if (k == JT_KEY_RIGHT || k == 'd') cam_x += 48;
    else if (k == '+' || k == '=') zoom(1);
    else if (k == '-') zoom(-1);
    else if (k == JT_KEY_SAVE) { store(); tell("Saved."); }
    else return 0;
    keep_in();
    return 1;
}
static int run(int ticks) {   /* the town's clock: a tick every 35, 25 or 15 hundredths; 1 when there is something new to draw */
    int every = g.level == 0 ? 35 : g.level == 1 ? 25 : 15, dirty = 0;
    if (toast_left > 0 && (toast_left -= ticks) <= 0) dirty = 1;
    if (!town || paused) return dirty;
    acc += ticks; if (acc > 4 * every) acc = 4 * every;
    while (acc >= every) {
        acc -= every; dirty = 1;
        int came = gt_tick(&g);
        if (came) { char l[96]; int n = put(l, 0, gt_names[came - 1]); put(l, n, " arrives, looking for work."); tell(l); say("gastown: came ", g.n_men, 0); }
        if (g.tick % 60 == 0) { store(); say("gastown: day tick ", g.tick, g.res[R_MATERIALS] + g.res[R_FOOD]); }
    }
    return dirty;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    (void)argc; (void)argv;
    if (jt_window_open_hires(&win) != 0 || !win.pixels) { jt_write(2, "gastown: no window\n", 19); jt_exit(1); }
    ts = 24; load(); say("gastown: title saved ", saved, 0); draw();
    unsigned flags = JT_POLL_PRESENT, last = now();
    for (;;) {
        struct jt_event ev;
        int r = jt_window_poll(&ev, flags), dirty = 0;
        flags = 0;
        if (r == 1) {
            if (jt_window_resized(&ev, &win)) dirty = 1;
            else if (ev.kind == JT_EV_CLICK) {
                if (jt_click_out(&ev, &win)) break;
                if (town) { say("gastown: click ", ev.a, ev.b); click(ev.a, ev.b); } else if (ev.b > (int)win.height / 2 - 40 && saved) enter_town();
                dirty = 1;
            } else if (ev.kind == JT_EV_DRAG && town) { drag(ev.a, ev.b); dirty = 1; }
            else if (ev.kind == JT_EV_WHEEL && town) { zoom(ev.a > 0 ? 1 : -1); dirty = 1; }
            else if (ev.kind == JT_EV_KEY) {
                if (ev.a == JT_KEY_ESC && !town) break;
                dirty = key(ev.a);
            }
        } else if (r != -11 /* -EAGAIN */) break;
        unsigned t = now();
        if (t - last >= 3) {
            int h = town ? jt_held() : 0;
            if (h) { cam_x += (h & JT_HELD_RIGHT ? 14 : 0) - (h & JT_HELD_LEFT ? 14 : 0); cam_y += (h & JT_HELD_DOWN ? 14 : 0) - (h & JT_HELD_UP ? 14 : 0); keep_in(); dirty = 1; }
            if (run((int)(t - last))) dirty = 1;
            last = t;
        }
        if (dirty) { draw(); flags = JT_POLL_PRESENT; } else if (r != 1) jt_sched_yield();
    }
    if (town) store();
    jt_write(1, "gastown: closed\n", 16);
    jt_exit(0);
}
