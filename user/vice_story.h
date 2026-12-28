/* vice_story: the missions, the guards, the GPS and the hand that can play them (user/vice.c includes it).
 *
 * Eight missions from the Godot game, as rows of steps. start() leaves the story off, so the checks get a plain city; the first
 * key on the title calls story_begin(). The GPS is a distance field over the junctions, spread from both ends of the road the
 * marker is beside; plan() walks it into corner points for the minimap (the road's middle), for the hand at the wheel (the
 * right-hand lane) and on foot (the sidewalk). The hand, `bot`, only ever sets hold[] and presses key(), like a player. */
static struct foe { int x, y, a, hp, t, tone, step; } foes[8] JT_DATA = {{0, 0, 0, 0, 0, 0, 0}}; static int nfoe JT_DATA = 0;   /* Q4 places, Q8 heading; step grows as they walk */
static int mis JT_DATA = -1, stp JT_DATA = 0, done_ JT_DATA = 0, bot JT_DATA = 0;   /* the mission (-1 none), its step, 1 when the story is over, 1 when the game plays itself */
static int pick_on JT_DATA = 0, pick_x JT_DATA = 0, pick_y JT_DATA = 0;            /* something to grab, world units */
static int card_t JT_DATA = 0, say_t JT_DATA = 0, step_left JT_DATA = 0;            /* ticks left: the big card, the subtitle, the step's own clock (0 none) */
static const char *card_a JT_DATA = "", *card_b JT_DATA = "", *say_who JT_DATA = "", *say_what JT_DATA = ""; static int card_kind JT_DATA = 0;   /* 0 a mission starts, 1 passed, 2 failed */

static int story_on JT_DATA = 0, between JT_DATA = 0, held_ JT_DATA = 0;   /* the story runs; ticks left between missions (a card is up), 0 in play; ticks held in the ring */
static int lost_x JT_DATA = 0, lost_y JT_DATA = 0;                     /* where the last guard fell or the chased car blew up, world units */
static struct line { const char *who, *what; } lines[6] JT_DATA = {{0, 0}}; static int nline JT_DATA = 0;   /* the lines still to come; each is up for two seconds at least */
static int parcels JT_DATA = 0;

enum { STEAL, DRIVE, KILL, CHASE, PICK, ONFOOT, HOLDS, STARS, LOSE };
enum { NONE, STORE, CLOCK, BRIDGE, GARAGE, CLUB, HALL, STADIUM, MAIN_ST, HOME_, SHOW, GATE, WATERF, MARINA, REMOTE, LEDGER, YACHT, PARCEL, DROP };
static int parcel_x JT_DATA = 0, parcel_y JT_DATA = 0;
#define AT(c, r, x, y) {(c) * BLOCK + (x), (r) * BLOCK + (y)}
static const short PLACE[PARCEL][2] = {{0, 0}, AT(8, 4, 180, 254), AT(12, 3, 170, 92), AT(5, 9, 43, 130), AT(2, 11, 170, 92), AT(8, 7, 92, 170), AT(9, 2, 170, 254), AT(11, 7, 170, 92),
    AT(15, 8, 92, 170), AT(9, 7, 132, 92), AT(13, 5, 150, 92), AT(12, 6, 92, 170), AT(10, 3, 150, 92), AT(6, 3, 150, 92), AT(13, 5, 206, 92), AT(12, 6, 92, 222), AT(6, 3, 170, 10)};
struct step { unsigned char type, at, n; short secs; const char *text, *who, *line, *who2, *line2; };   /* n: guards, stars or seconds to hold; secs: the step's limit, 0 none; then two lines, one after the other */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-field-initializers"   /* a step leaves out the lines it has not got */
static const struct step M1[] = {
    {STEAL, NONE, 0, 0, "Steal a car (E)", "ORCHARD STORE", "A guy in a vest picked your laptop up an hour ago. He knew your name."},
    {DRIVE, CLOCK, 0, 0, "Drive to FastFollow by the Steam Clock"},
    {KILL, CLOCK, 2, 0, "Take out Pierce's vests", "FASTFOLLOW", "Pierce's app studio. Two vests are reading your code."},
    {CHASE, CLOCK, 0, 0, "Pierce has your laptop. Wreck his car", "HE'S RUNNING", "Pierce, in the car, with your laptop. Ram him."},
    {KILL, DROP, 1, 0, "Pierce is out and shooting. Drop him", "PIERCE", "\"It's a fork, not a copy!\""},
    {PICK, DROP, 0, 0, "Grab your laptop", "GOT HIM", "Grab the laptop."},
    {STEAL, NONE, 0, 0, "Get back in the car (E)", "GOT IT", "Pierce ships his copy Friday. Ship yours first."},
    {DRIVE, STORE, 0, 0, "Back to the Orchard Store", "MOM", "Did you eat today? Your father says you're stealing cars now."},
    {ONFOOT, STORE, 0, 0, "Walk in for the free Wi-Fi"},
    {HOLDS, STORE, 8, 0, "Uploading to Orchard Review. Stay in the store", "ORCHARD STORE", "Free Wi-Fi. Build 1.0 (1), uploading."}};
static const struct step M2[] = {
    {STEAL, NONE, 0, 0, "Get in a car (E)", "DAD", "\"Pierce reported your car stolen. Come to the garage.\""},
    {STARS, NONE, 2, 0, "Lose the cops", "PIERCE CALLED IT IN", "He reported your car stolen. It is."},
    {LOSE, NONE, 0, 0, "Lose the cops"},
    {DRIVE, BRIDGE, 1, 0, "Get over the Burrard Bridge", "DAD", "\"Come to the garage. Bring the laptop.\"", "MOM", "Don't take the bridge at rush hour. You're on the bridge. Joshua."},
    {DRIVE, GARAGE, 0, 0, "Get to Dad's garage on Yew Street", "THE BRIDGE", "Backed up. It's always backed up."},
    {ONFOOT, GARAGE, 0, 0, "Knock on the garage door"}};
static const struct step M3[] = {
    {STEAL, NONE, 0, 0, "Get in a car (E)", "BEN", "\"Pierce is demoing your app with a new icon. Granville. Now.\""},
    {DRIVE, CLUB, 0, 0, "Crash the launch party on Granville", "ON STAGE", "\"FASTFOLLOW. Ship first. Ask never.\""},
    {KILL, CLUB, 2, 0, "Get past the bouncers", "LAUNCH PARTY", "Same app. New icon. Same bugs."},
    {CHASE, CLUB, 0, 0, "Pierce's driver has the laptop. Wreck his car", "HE'S RUNNING", "The driver took Pierce's laptop. After him."},
    {KILL, DROP, 1, 0, "The driver's out. Drop him", "THE DRIVER", "\"I just drive the car, man!\""},
    {PICK, DROP, 0, 0, "Grab Pierce's laptop", "MOM", "Your cousin says your app was at a party. Were you? Did you eat?"},
    {STARS, NONE, 2, 0, "Lose the cops", "THE LAPTOP", "Harlan Vance's name is on every invoice."},
    {LOSE, NONE, 0, 0, "Lose the cops"}};
static const struct step M4[] = {
    {STEAL, NONE, 0, 0, "Get in a car (E)", "BEN", "\"FastFollow is pitching investors. Go swap the deck.\""},
    {DRIVE, HALL, 0, 45, "Get to the convention centre before the pitch", "MOM", "Are you wearing the nice shirt? Wear the nice shirt."},
    {ONFOOT, HALL, 0, 0, "Walk in like you're on the guest list"},
    {HOLDS, HALL, 8, 0, "Swap their pitch deck for your changelog", "DEMO DAY", "Slide 3: \"We're Uber for apps that already exist.\""},
    {STARS, NONE, 1, 0, "Lose the cops", "SECURITY", "Pierce's head of security is also his roommate. He called it in."},
    {LOSE, NONE, 0, 0, "Lose the cops"}};
static const struct step M5[] = {
    {STEAL, NONE, 0, 0, "Get in a car (E)", "DAD", "\"Pierce's runner has your drive. He's at Stadium station.\""},
    {DRIVE, STADIUM, 0, 0, "Get to Stadium-Chinatown station"},
    {ONFOOT, STADIUM, 0, 0, "Up to the platform"},
    {STEAL, NONE, 0, 0, "Get back in the car (E)", "STADIUM-CHINATOWN", "The doors close in your face. He waves."},
    {DRIVE, MAIN_ST, 0, 16, "The train has no driver. You do. Beat it to Main Street", "MOM", "Are you on the SkyTrain? Hold the pole. People lick those poles."},
    {KILL, MAIN_ST, 1, 0, "He bolts. Drop him", "MAIN STREET", "He wasn't expecting you at the bottom of the stairs."},
    {PICK, DROP, 0, 0, "Grab the drive", "THE RUNNER", "\"Pierce pays me forty bucks a day, man.\""}};
static const struct step M6[] = {
    {STEAL, NONE, 0, 0, "Get in Dad's van (E)", "DAD", "\"Harlan Vance's door is off its track. No discounts.\""},
    {DRIVE, SHOW, 0, 40, "Get to Harlan's showhome before it opens", "MOM", "Harlan's wife is in my book club. Be nice. Not too nice."},
    {ONFOOT, SHOW, 0, 0, "Walk to the garage door"},
    {HOLDS, SHOW, 6, 0, "Put the door back on its track", "SHOWHOME", "Off its track. Two cables and a bent roller."},
    {PICK, REMOTE, 0, 0, "No pay, no door. Take his remote", "HARLAN", "\"Bill my assistant. Net 90.\""},
    {STEAL, NONE, 0, 0, "Back in the van (E)"},
    {STARS, NONE, 1, 0, "Get the van home", "HARLAN CALLED THE COPS", "On his own garage door guy."},
    {DRIVE, HOME_, 0, 0, "Get the van home to Yaletown"}};
static const struct step M7[] = {
    {STEAL, NONE, 0, 0, "Get in the van (E)", "JOSHUA", "\"Vance's deposits paid for FastFollow. The ledger's in his office.\""},
    {DRIVE, GATE, 0, 0, "Drive to Vance's presale centre"},
    {ONFOOT, GATE, 0, 0, "Walk up to the parkade gate"},
    {HOLDS, GATE, 8, 0, "Clone the gate remote. Look like you belong", "BEN", "\"Every gate in this city opens on the same four chips.\"", "MOM", "Ben, you sound like you're standing in a parkade. Call me back."},
    {KILL, GATE, 2, 0, "Take out Vance's guards", "GATE'S OPEN", "Two guards. Neither one is a garage door guy."},
    {PICK, LEDGER, 0, 0, "Grab the ledger"},
    {STEAL, NONE, 0, 0, "Get a car (E)", "THE LEDGER", "Presale deposits, wired to FastFollow. Every one."},
    {STARS, NONE, 2, 0, "Lose the cops", "VANCE CALLED IT IN", "He has the police chief's cell."},
    {LOSE, NONE, 0, 0, "Lose the cops"},
    {DRIVE, HOME_, 0, 0, "Get the ledger home to Yaletown"}};
static const struct step M8[] = {
    {STEAL, NONE, 0, 0, "Get in a car (E)", "JOSHUA", "\"Pierce and Vance are sailing out with the deposits and my drive.\""},
    {DRIVE, WATERF, 0, 0, "Meet Dad at Waterfront station", "MOM", "Bring a jacket. It's going to rain. It's always going to rain."},
    {DRIVE, MARINA, 0, 0, "Get to the Coal Harbour marina", "DAD", "\"Go get the drive. I'll keep the engine running.\""},
    {KILL, MARINA, 3, 0, "Pierce's vests on the dock", "COAL HARBOUR", "Pierce's yacht. Vance's money. Your drive."},
    {PICK, YACHT, 0, 0, "Grab the drive off the yacht", "THE DRIVE", "Every backup since you were fifteen."},
    {STARS, NONE, 3, 0, "Lose the cops", "THE YACHT", "Vance called everyone he knows. He knows everyone."},
    {LOSE, NONE, 0, 0, "Lose the cops"},
    {DRIVE, WATERF, 0, 0, "Back to Dad at Waterfront", "DAD", "\"Next time, back up to the cloud like a normal person.\""}};
#define STEPS(m) m, sizeof m / sizeof m[0]
static const struct mission { const char *title, *sub; const struct step *s; int n, hero, pay; const char *passed; } MIS[] = {
    {"BRAINIAC BAR", "Your laptop's ready. Somebody else picked it up.", STEPS(M1), 0, 1200, "Approved overnight. First week of sales: half the rent."},
    {"BURRARD BRIDGE, RUSH HOUR", "Lose the cops and come to the garage. Take the bridge.", STEPS(M2), 0, 800, "Dad: \"Your whole app is on my drive? Since you were fifteen?\""},
    {"LAUNCH PARTY", "Pierce is demoing your app with a new icon.", STEPS(M3), 0, 2000, "Pierce's laptop: Harlan Vance's money is all over FastFollow."},
    {"DEMO DAY", "\"We're Uber for apps that already exist.\"", STEPS(M4), 0, 1500, "The investors fund your app instead. Pierce says it's \"a pivot\"."},
    {"EXPO LINE", "Pierce's runner has your drive. He's taking the SkyTrain.", STEPS(M5), 0, 3000, "\"That drive has been stolen more times than Dad's bike.\""},
    {"NO PAY, NO DOOR", "Harlan Vance's showhome door is off its track. No discounts.", STEPS(M6), 1, 350, "Dad: \"Net 90. He gets his remote back in 90 days.\""},
    {"SLIDING DOORS", "The ledger is in Vance's parkade office. Clone the gate.", STEPS(M7), 1, 5000, "\"Deposits from four hundred condos. For an app that copies apps.\""},
    {"RAINY DAY", "Pierce and Vance are sailing out of Coal Harbour.", STEPS(M8), 0, 10000, "BOOKED. The deposits go back to the buyers."}};
#define NMIS ((int)(sizeof MIS / sizeof MIS[0]))
static const struct step FREE = {DRIVE, PARCEL, 0, 0, "Deliver the parcel ($100)"};

#pragma clang diagnostic pop

static const struct step *cur(void) { return mis >= 0 ? &MIS[mis].s[stp] : &FREE; }
static int playing(void) { return story_on && !between && (mis >= 0 || done_); }
static int in_mission(void) { return story_on && mis >= 0; }
static const char *objective(void) { return playing() ? cur()->text : ""; }
static void place_of(int at_, int *x, int *y) {
    if (at_ == DROP) { *x = lost_x; *y = lost_y; } else if (at_ == PARCEL) { *x = parcel_x; *y = parcel_y; } else { *x = PLACE[at_][0]; *y = PLACE[at_][1]; }
}
static int far2(int x, int y, int r) { return d2(px, py, x * Q, y * Q) > (long)r * r; }   /* the hero is further than r from a place */

/* the GPS */
static short dist[ROWS][COLS] JT_DATA = {{0}};   /* units from a junction to the target, by road */
static int fgx JT_DATA = -1, fgy JT_DATA = -1; static struct road { int ax, c, r, u; } goal_ JT_DATA = {0, 0, 0, 0};   /* a road: east (0) or south (1) out of junction c, r, and how far along */
static int has_road(int ax, int c, int r) { return paved(c, r) && (ax || MAP[r][c] != 'R'); }
static struct road road_at(int x, int y, int like) {   /* the road a place is on or beside; like: the axis to take where two cross */
    int c = fdiv(x, BLOCK), r = fdiv(y, BLOCK), best = 1 << 30; struct road o = {-1, 0, 0, 0};
    for (int k = 0; k < 4; k++) {
        int ax = k & 1, cc = c + (k == 3), rr = r + (k == 2); if (!has_road(ax, cc, rr)) continue;
        int off = iabs(ax ? x - cc * BLOCK - 43 : y - rr * BLOCK - 43) - (ax == like ? 30 : 0); if (off < best) { best = off; o.ax = ax; o.c = cc; o.r = rr; }
    }
    if (o.ax < 0) for (int rr = 0; rr < ROWS; rr++) for (int cc = 0; cc < COLS; cc++) if (paved(cc, rr)) { int off = iabs(cc - c) + iabs(rr - r); if (off < best) { best = off; o.ax = has_road(0, cc, rr) ? 0 : 1; o.c = cc; o.r = rr; } }   /* out in the park: the nearest block's road */
    o.u = o.ax ? y - o.r * BLOCK - 43 : x - o.c * BLOCK - 43; if (o.u > BLOCK) o.u = BLOCK; if (o.u < -43) o.u = -43; return o;
}
static void field(int gx, int gy) {
    if (gx == fgx && gy == fgy) return;
    fgx = gx; fgy = gy; goal_ = road_at(gx, gy, -1); for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) dist[r][c] = 30000;
    dist[goal_.r][goal_.c] = (short)iabs(goal_.u); if (road_ok(goal_.c, goal_.r, goal_.ax)) dist[goal_.r + goal_.ax][goal_.c + !goal_.ax] = (short)iabs(BLOCK - goal_.u);
    for (int again = 1; again;) {
        again = 0; for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (dist[r][c] < 30000) for (int d = 0; d < 4; d++) if (road_ok(c, r, d) && dist[r + DY[d]][c + DX[d]] > dist[r][c] + BLOCK) { dist[r + DY[d]][c + DX[d]] = (short)(dist[r][c] + BLOCK); again = 1; }
    }
}
static int across(int d, int how) { return how == 0 ? 43 : how == 1 ? lane(d) : d == 0 || d == 3 ? 92 : 6; }   /* where on the road to be: its middle, the lane, the walk */
struct path { short x[48], y[48]; int n; };
static void dot(struct path *p, int x, int y) { if (p->n < 48) { p->x[p->n] = (short)x; p->y[p->n++] = (short)y; } }
static void corner(struct path *p, int c, int r, int d, int e, int how) {   /* from heading d to heading e at a junction */
    int X = c * BLOCK, Y = r * BLOCK; if (d == e) return;
    if ((d ^ e) == 2) { int a = across(d, how), b = across(e, how); if (d & 1) { dot(p, X + a, Y + 43); dot(p, X + b, Y + 43); } else { dot(p, X + 43, Y + a); dot(p, X + 43, Y + b); } return; }
    dot(p, X + (d & 1 ? across(d, how) : across(e, how)), Y + (d & 1 ? across(e, how) : across(d, how)));
}
static void on_road(struct path *p, struct road s, int d, int how) { int a = across(d, how), u = s.u + 43; dot(p, s.c * BLOCK + (s.ax ? a : u), s.r * BLOCK + (s.ax ? u : a)); }
static void plan(struct path *p, int x, int y, int dir, int gx, int gy, int how) {   /* corner points from a place to another; dir is the way it points now, or -1 */
    field(gx, gy); struct road s = road_at(x, y, dir < 0 ? -1 : dir & 1), g = goal_; p->n = 0; int d, c = s.c, r = s.r;
    if (s.u < 45 && s.ax != g.ax && s.c == g.c && s.r == g.r) { s.ax = g.ax; s.u = g.ax ? y - s.r * BLOCK - 43 : x - s.c * BLOCK - 43; }   /* in the junction the goal's road leaves from */
    if (s.ax == g.ax && s.c == g.c && s.r == g.r) { d = g.u >= s.u ? s.ax : s.ax + 2; on_road(p, s, d, how); on_road(p, g, d, how); return; }
    if (s.u < 45) { d = dir; dot(p, x, y); }
    else {
        int a = s.u + dist[r][c] + (dir == s.ax ? 150 : 0), b = road_ok(c, r, s.ax) ? BLOCK - s.u + dist[r + s.ax][c + !s.ax] + (dir == s.ax + 2 ? 150 : 0) : 1 << 30;
        d = a <= b ? s.ax + 2 : s.ax; if (b < a) { c += !s.ax; r += s.ax; } on_road(p, s, d, how);
    }
    for (int n = 0; n < 60; n++) {
        int e = -1, last = 0, best = 1 << 30; if (c == g.c && r == g.r) { e = g.u >= 0 ? g.ax : g.ax + 2; last = 1; } else if (c == g.c + !g.ax && r == g.r + g.ax && road_ok(g.c, g.r, g.ax)) { e = g.ax + 2; last = 1; }
        else for (int k = 0; k < 4; k++) { if (!road_ok(c, r, k)) continue; int v = dist[r + DY[k]][c + DX[k]]; if (v >= dist[r][c]) continue; v += k == d ? 0 : d >= 0 && (k ^ d) == 2 ? 150 : 30; if (v < best) { best = v; e = k; } }
        if (e < 0) return;
        if (d >= 0) corner(p, c, r, d, e, how); d = e; if (last) { on_road(p, g, e, how); return; }
        c += DX[e]; r += DY[e];
    }
}
static struct path gps JT_DATA = {{0}, {0}, 0};
static int route(short *xs, short *ys, int max) {   /* the GPS line from the hero to the marker, world units */
    if (!tx || max < 2) return 0;
    plan(&gps, px / Q, py / Q, driving >= 0 ? ((pa >> 8) + 8) / 16 & 3 : -1, tx, ty, 0); int n = gps.n < max ? gps.n : max; for (int i = 0; i < n; i++) { xs[i] = gps.x[i]; ys[i] = gps.y[i]; }
    return n;
}

/* the guards */
static int open_at(int x, int y) { return !sq(x - 6 * Q, y - 6 * Q) && !sq(x + 6 * Q, y + 6 * Q) && !sq(x - 6 * Q, y + 6 * Q) && !sq(x + 6 * Q, y - 6 * Q); }
static void add_foe(int x, int y) {   /* a guard on open ground near a place, off the hero's toes, in sight of it */
    if (nfoe >= 8) return;
    struct foe *f = &foes[nfoe]; f->x = x * Q; f->y = y * Q;
    for (int t = 0; t < 80; t++) {
        int a = (int)(rnd() % TURN), r = 30 + (int)(rnd() % 100), X = x * Q + cs(a) * r / 256, Y = y * Q + sn(a) * r / 256, near_ = 0; if (!open_at(X, Y) || !los(X, Y, x * Q, y * Q)) continue;
        if (t < 60) { if (d2(X, Y, px, py) < 90L * 90L || near_any(X / Q, Y / Q, 30)) continue; for (int i = 0; i < nfoe; i++) near_ |= d2(foes[i].x, foes[i].y, X, Y) < 30L * 30L; if (near_) continue; }
        f->x = X; f->y = Y; break;
    }
    f->a = angle_to(px - f->x, py - f->y); f->hp = 3; f->t = 70 + nfoe * 27; f->tone = nfoe % 5; f->step = 0; nfoe++;
}
static void foe_down(int i) { lost_x = foes[i].x / Q; lost_y = foes[i].y / Q; ammo = ammo + 6 > 999 ? 999 : ammo + 6; fall(foes[i].x, foes[i].y, foes[i].a, foes[i].tone); foes[i] = foes[--nfoe]; say("vice: guard down\n"); }
static void foes_tick(void) {
    for (int i = nfoe - 1; i >= 0; i--) {
        struct foe *f = &foes[i]; long D = d2(f->x, f->y, px, py); if (D > 900L * 900L) continue;
        if (driving >= 0 && iabs(cars[driving].v) > 60) { int vx = (f->x - px) / Q, vy = (f->y - py) / Q; if (iabs(vx) < 30 && iabs(vy) < 30 && iabs((vx * cs(pa) + vy * sn(pa)) >> 12) < 25 && iabs((vy * cs(pa) - vx * sn(pa)) >> 12) < 13) { foe_down(i); continue; } }
        int see = los(f->x, f->y, px, py), want = angle_to(px - f->x, py - f->y), t = turn_to(f->a, want); f->a = wrap(f->a + (t > 160 ? 160 : t < -160 ? -160 : t));
        if (D > 130L * 130L || !see) {   /* closer, along a wall when there is one */
            int nx = f->x + cs(f->a) * 44 / 25600, ny = f->y + sn(f->a) * 44 / 25600, ox = f->x, oy = f->y;
            if (!sq(nx, ny)) { f->x = nx; f->y = ny; } else if (!sq(nx, oy)) f->x = nx; else if (!sq(ox, ny)) f->y = ny;
            if (f->x != ox || f->y != oy) f->step += 44;
        }
        if (f->t > 0) f->t--; else if (see && D < 340L * 340L && iabs(t) < 8 << 8) {
            f->t = 70 + (int)(rnd() % 24); hp -= driving >= 0 ? 2 : 4; hurt_t = 20; puff(2, (float)f->x / Q + fcs((float)f->a) * 7, 12, (float)f->y / Q + fsn((float)f->a) * 7, .3f, 1, 12); puff(2, (float)px / Q, 10, (float)py / Q, .3f, .8f, 16);
        }
    }
}

/* the missions */
static void speak(const char *who, const char *what) { if (!what) return; if (nline == 6) { for (int i = 1; i < 6; i++) lines[i - 1] = lines[i]; nline--; } lines[nline].who = who; lines[nline++].what = what; }
static void say_tick(void) {
    if (say_t > 0) say_t--;
    if (nline && say_t < 180) { say_who = lines[0].who; say_what = lines[0].what; say_t = 400; for (int i = 1; i < nline; i++) lines[i - 1] = lines[i]; nline--; }
}
static void card(int kind, const char *a, const char *b, int t) { card_kind = kind; card_a = a; card_b = b; card_t = t; }
static void let_car(void) {   /* a plain car at the kerb close by, when the hero is on foot and has none */
    for (int i = 0; i < ncar; i++) if (!cars[i].cop && i != tcar && !cars[i].ai && cars[i].dent < 120 && d2(cars[i].x, cars[i].y, px, py) < 260L * 260L && los(cars[i].x, cars[i].y, px, py)) return;
    int j = -1; long bd = 700L * 700L; for (int i = 0; i < ncar; i++) if (!cars[i].cop && i != tcar && i != hdrv[hero ^ 1] && i != driving) { long d = d2(cars[i].x, cars[i].y, px, py); if (d > bd) { bd = d; j = i; } }
    if (j < 0) { if (ncar >= MAXC) return; j = ncar++; cars[j].color = PAINT[rnd() % 6]; }
    struct road s = road_at(px / Q, py / Q, -1);
    for (int t = 0; t < 80; t++) {   /* behind the hero's back first */
        int d = (int)(rnd() & 1) * 2 + s.ax, u = s.u + 43 + (int)(rnd() % 320) - 160, o = d == 0 || d == 3 ? 74 : 12, x = s.c * BLOCK + (s.ax ? o : u), y = s.r * BLOCK + (s.ax ? u : o), U = u % BLOCK;
        if (u < 0 || u >= BLOCK || U < 110 || U > 236 || near_any(x, y, 46) || sq(x * Q, y * Q)) continue;
        if (!far2(x, y, t < 50 ? 60 : 30) || (t < 50 && iabs(turn_to(pa, angle_to(x * Q - px, y * Q - py))) < 12 << 8)) continue;
        struct car *c = &cars[j]; c->cop = c->ai = 0; c->kind = rnd() % 4 == 0 ? 3 : 0; c->hp = 3; c->dent = 0; c->hit = 0; c->x = x * Q; c->y = y * Q; c->dir = c->nx = (unsigned char)d; c->a = d * 16 << 8; c->v = 0; c->jam = 0; c->in = 0; return;
    }
}
static void let_runner(int x, int y) {   /* the car to chase: on the lane by a place, off down the road that goes on */
    struct road s = road_at(x, y, -1); int j = ncar; if (ncar >= MAXC) { long bd = 0; for (int i = 0; i < ncar; i++) if (i != driving && !cars[i].cop && i != hdrv[0] && i != hdrv[1]) { long d = d2(cars[i].x, cars[i].y, px, py); if (d > bd) { bd = d; j = i; } } } else ncar++;
    struct car *c = &cars[j]; c->x = -99999; int d = s.ax + 2, u = 170, X = 0, Y = 0, ok = 0;
    for (int t = 0; t < 90 && !ok; t++) {   /* a head start down the road, on open lane; nearer when there is none */
        d = s.ax + (rnd() & 1 ? 2 : 0); u = (s.ax ? py : px) / Q + (d < 2 ? 1 : -1) * ((t < 60 ? 150 : 60) + (int)(rnd() % 130)); if (u < 0) continue;
        X = s.ax ? s.c * BLOCK + lane(d) : u; Y = s.ax ? u : s.r * BLOCK + lane(d); int U = u % BLOCK, bc = X / BLOCK, br = Y / BLOCK; ok = U > 100 && U < 240 && bc < COLS && br < ROWS && has_road(s.ax, bc, br) && road_ok(bc + (d == 0), br + (d == 1), d ^ 2) && (d < 2 || paved(bc, br)) && !near_any(X, Y, 44) && los(X * Q, Y * Q, px, py) && (d >= 2 || road_ok(bc, br, d));
    }
    if (!ok) { d = s.ax + 2; X = s.c * BLOCK + (s.ax ? lane(d) : 170); Y = s.r * BLOCK + (s.ax ? 170 : lane(d)); }
    c->x = X * Q; c->y = Y * Q; c->dir = c->nx = (unsigned char)d; c->a = d * 16 << 8; c->v = 120; c->color = 0x00202226; c->cop = 0; c->ai = 1; c->kind = 3; c->hp = 6; c->dent = 0; c->jam = 0; c->hit = 0; c->in = 0; tcar = j;
}
static void calm(void) { for (int i = ncar - 1; i >= 0; i--) if (cars[i].cop) remove_car(i); set_wanted(0); }   /* the stars and their cruisers go */
static void parcel(void) { for (int t = 0; t < 200; t++) { int c = (int)(rnd() % COLS), r = (int)(rnd() % 12), k = (int)(rnd() & 1), x = c * BLOCK + (k ? 92 : 170), y = r * BLOCK + (k ? 170 : 92); if (!paved(c, r) || MAP[r][c] == 'R' || !far2(x, y, 500) || dist[r][c] >= 30000) continue; parcel_x = x; parcel_y = y; return; } }
static void enter(void) {   /* the step starts */
    const struct step *s = cur(); int x, y; place_of(s->at, &x, &y); say_n("vice: step ", stp + 1);
    tx = x; ty = y; step_left = s->secs * 100; held_ = 0; pick_on = 0; speak(s->who, s->line); speak(s->who2, s->line2);
    if (s->type == KILL) for (int i = 0; i < s->n; i++) add_foe(x, y);
    if (s->type == CHASE) let_runner(x, y);
    if (s->type == PICK) { pick_on = 1; pick_x = x; pick_y = y; }
    if (s->type == STARS && wanted < s->n) set_wanted(s->n);
    if (s->type == STARS || s->type == LOSE) tx = ty = 0;
    if (s->type == STEAL && driving < 0) let_car();
}
static void begin(int m) {
    mis = m; stp = 0; between = 0; nfoe = 0; tcar = -1; hp = 100; if (ammo < 60) ammo = 60;
    if (hero != MIS[m].hero) swap_hero();
    raining = 0; if (m == NMIS - 1) { daytick = DAY * 18 / 24; raining = 1; }
    say_n("vice: mission ", m + 1); card(0, MIS[m].title, MIS[m].sub, 350); enter();
}
static void story_begin(void) { title = 0; story_on = 1; done_ = 0; daytick = DAY * 9 / 24; begin(0); }   /* the first key on the title */
static void clean_up(int wait) { between = wait; nfoe = 0; pick_on = 0; step_left = 0; tx = ty = 0; tcar = -1; nline = 0; }
static void story_start(void) { story_on = 0; mis = -1; stp = 0; done_ = 0; title = 0; card_t = say_t = 0; clean_up(0); tx = 9 * BLOCK + 170; ty = 3 * BLOCK + 55; }   /* start(): the city with no story in it */
static void story_fail(const char *why) {
    set_msg(why); if (!playing() || mis < 0) return;
    say("vice: mission failed\n"); say_t = 0; clean_up(300); card(2, "MISSION FAILED", why, 300);
}
static void pass(void) {
    static char paid[80] JT_DATA = {0}; int l = cat(paid, 0, MIS[mis].title); l = cat(paid, l, "   +$"); utoa10((unsigned)MIS[mis].pay, paid + l);   /* under the card's own MISSION PASSED */
    score += MIS[mis].pay; say_n("vice: mission passed ", mis + 1); calm(); hp = 100; say_t = 0; clean_up(400); card(1, paid, MIS[mis].passed, 400);
}
static int need_car(int type) { return type == STEAL || type == DRIVE || type == CHASE || type == LOSE; }
static void hand(void); static int along(int x, int y, int dx, int dy);
static void story_tick(void) {
    if (card_t > 0) card_t--;
    say_tick();
    if (!story_on) return;
    if (mis == NMIS - 1) raining = 1;
    if (between) {
        if (card_kind == 1 && mis == NMIS - 1 && between == 1) { say("vice: story complete\n"); between = 0; mis = -1; stp = 0; done_ = 1; field(px / Q, py / Q); parcel(); tx = parcel_x; ty = parcel_y; card(1, "VANCOUVER VICE", "Thanks for playing. The city's still yours.", 500); speak("MOM", "Dinner's at six. All of you. Wipe your feet."); }
        else if (--between == 0) begin(card_kind == 1 ? mis + 1 : mis);
    } else if (hp > 0) {
        const struct step *s = cur(); int ok = 0, x, y; place_of(s->at, &x, &y); static int tlx JT_DATA = 0, tly JT_DATA = 0;
        if (need_car(s->type) && driving < 0 && vt % 200 == 0) let_car();
        switch (s->type) {
        case STEAL: ok = driving >= 0; break;
        case DRIVE: ok = driving >= 0 && !far2(x, y, 145) && (s->n || iabs(cars[driving].v) < 100); break;
        case KILL: ok = nfoe == 0; if (!ok) { int b = 0; for (int i = 1; i < nfoe; i++) if (d2(foes[i].x, foes[i].y, px, py) < d2(foes[b].x, foes[b].y, px, py)) b = i; tx = foes[b].x / Q; ty = foes[b].y / Q; } break;
        case CHASE:
            if (tcar >= 0 && tcar == driving) { tlx = px / Q; tly = py / Q; tcar = -1; }   /* pulled him out of it: that will do */
            if (tcar >= 0) { tlx = cars[tcar].x / Q; tly = cars[tcar].y / Q; tx = tlx; ty = tly; } else { ok = 1; lost_x = tlx; lost_y = tly; } break;
        case PICK: ok = driving < 0 && !far2(x, y, 24); break;
        case ONFOOT: ok = driving < 0 && !far2(x, y, 27); break;
        case HOLDS: held_ = far2(x, y, 55) ? 0 : held_ + 1; ok = held_ >= s->n * 100; break;
        case STARS: ok = 1; break;
        case LOSE: ok = wanted == 0; break;
        }
        if (ok) {
            if (mis < 0) { score += 100; parcels++; say_n("vice: parcels ", parcels); set_msg("Delivered. +$100"); field(px / Q, py / Q); parcel(); tx = parcel_x; ty = parcel_y; }
            else if (stp + 1 < MIS[mis].n) { stp++; enter(); } else pass();
        } else if (step_left > 0 && --step_left == 0) story_fail("OUT OF TIME");
    }
    if (bot) hand();
}

/* the hand that plays: it sees the rules' numbers, and touches only the keys */
static struct path way JT_DATA = {{0}, {0}, 0};
static int wi JT_DATA = 0, wgx JT_DATA = 0, wgy JT_DATA = 0, whow JT_DATA = 0, side_ JT_DATA = 0, stuck JT_DATA = 0, back_ JT_DATA = 0, backs JT_DATA = 0, wait_ JT_DATA = 0, shot_ JT_DATA = 0, ride JT_DATA = -1, lx_ JT_DATA = 0, ly_ JT_DATA = 0, veer JT_DATA = 0, way_t JT_DATA = 0;
static void lean(int want, int slack) { int t = turn_to(pa, want); if (t > slack) hold[3] = 2; else if (t < -slack) hold[2] = 2; }   /* turn to a heading */
static int heading4(void) { return ((pa >> 8) + 8) / 16 & 3; }
static void pedals(int v) { int now_ = cars[driving].v; if (now_ < v - 6) hold[0] = 2; else if (now_ > v + 12 && now_ > 8) hold[1] = 2; }   /* the pedals, for a speed */
static int root(int v) { int r = 0; for (int b = 1 << 12; b; b >>= 1) if ((r + b) * (r + b) <= v) r += b; return r; }
static int clear_lane(int d, int line, int rx, int ry, int v, int *slow) {   /* how far ahead a line down the road is free, up to 400; slow: how fast what blocks it goes our way */
    int best = 400; *slow = 0;
    for (int j = 0; j < ncar + nped; j++) {
        int p = j >= ncar, X, Y, vx = 0, vy = 0, half; if (j == driving) continue;
        if (p) { struct ped *q = &peds[j - ncar]; X = q->x; Y = q->y; half = 15; if (q->wait <= 0) { int w = panic > 0 && d2(X, Y, scare_x, scare_y) < 420L * 420L ? 75 : 12 + (q->tone & 1) * 6; vx = DX[q->dir & 3] * w; vy = DY[q->dir & 3] * w; } } else { struct car *o = &cars[j]; X = o->x; Y = o->y; half = o->kind == 2 ? 22 : 18; vx = cs(o->a) * o->v / 4096; vy = sn(o->a) * o->v / 4096; if (j == tcar) continue; }
        int ax = (X - rx) / Q, ay = (Y - ry) / Q; if (iabs(ax) > 420 || iabs(ay) > 420) continue;
        int t = ax * DX[d] + ay * DY[d], l = (d & 1 ? X / Q : Y / Q) - line, vt_ = vx * DX[d] + vy * DY[d], vl = d & 1 ? vx : vy; if (t < -30) continue; if (t < 30 && !p && iabs(((Y - ry) / Q * DX[d] - (X - rx) / Q * DY[d])) >= 13) { if (iabs(l) < 12) ; else continue; }   /* door to door is not in the way */
        if (iabs(vl) > 10 && v > 30) { int when = t * 100 / (v + 1); if (when > 150) continue; l += vl * when / 100; half += p ? 2 : 8; }   /* crossing: where it will be when we get there */
        if (iabs(l) >= half) continue;
        int f = t - (p ? 16 : j < ncar && cars[j].kind == 2 ? 62 : 40); if (vt_ < -20) f = f * (v + 40) / (v + 40 - vt_); if (f < best) { best = f; *slow = vt_; }
    }
    return best;
}
static int walker_ahead(int a, int v) {   /* a speed that spares whoever is on foot that way: under 60 a bump is only a bump */
    int go = 400, dx = cs(a), dy = sn(a), room = 48 + (v > 0 ? v * v / 1300 : 0);
    for (int i = 0; i < nped; i++) {
        struct ped *q = &peds[i]; int vx = (q->x - px) / Q, vy = (q->y - py) / Q; if (iabs(vx) > room || iabs(vy) > room) continue; int t = (vx * dx + vy * dy) >> 12; if (t < -10 || t > room) continue;
        int w = panic > 0 ? 75 : 18, when = v > 20 ? t * 100 / v : 0, l = (vx * dy - vy * dx) >> 12, m = q->wait > 0 ? 0 : (DX[q->dir & 3] * w * dy - DY[q->dir & 3] * w * dx) / 4096 * when / 100, n = iabs(l + m) < iabs(l) ? iabs(l + m) : iabs(l); if (l * (l + m) < 0) n = 0;
        if (n < 17) { int s = t < 34 ? 48 : 48 + root((t - 34) * 800); if (s < go) go = s; }
    }
    return go;
}
static int cop_close(int r) { long R = (long)r * r; for (int i = 0; i < ncar; i++) if (cars[i].cop && d2(cars[i].x, cars[i].y, px, py) < R) return 1; return 0; }
static int follow(int most, int through) {   /* drive the planned way at up to `most`; 1 at the end of it. through: do not stop there */
    struct car *c = &cars[driving]; int X = px / Q, Y = py / Q, v = c->v;
    if (back_ > 0) { back_--; if (back_ > 25) { hold[1] = 2; lean(wrap(angle_to(way.x[wi + 1 < way.n ? wi + 1 : wi] - X, way.y[wi + 1 < way.n ? wi + 1 : wi] - Y)), 300); } else if (v < -8) hold[0] = 2; if (!back_) way.n = 0; return 0; }
    for (;;) {
        if (wi + 1 >= way.n) return 1;
        int ax = way.x[wi + 1] - way.x[wi], ay = way.y[wi + 1] - way.y[wi], d = iabs(ax) >= iabs(ay) ? (ax >= 0 ? 0 : 2) : ay >= 0 ? 1 : 3, left = d == 0 ? way.x[wi + 1] - X : d == 2 ? X - way.x[wi + 1] : d == 1 ? way.y[wi + 1] - Y : Y - way.y[wi + 1], last = wi + 2 >= way.n;
        if (!last && left < 24 + v / 20) { wi++; side_ = 0; continue; }
        if (last && left < (through ? 60 : 12)) { if (!through) pedals(0); return through || v < 30; }
        int line = d & 1 ? way.x[wi + 1] : way.y[wi + 1], off = iabs((d & 1 ? X : Y) - line), sharp = last && through ? 400 : last ? 0 : 105, go = root(sharp * sharp + 850 * (left > 22 ? left - 22 : 0)), slow;
        if (off > 95) { way.n = 0; return 0; }
        int range = 46 + v * (v > 0 ? v : 0) / 1100 + v / 4, f = clear_lane(d, line, px, py, v, &slow), take = line, in_ = line % BLOCK == 55 ? -1 : 1;   /* in_: which way the middle of the road is */
        if (f < range + 60 || side_) {   /* the best line past what is slower: a little to a side, or the other lane when it is free */
            int bv = -10000, bk = 0, bf = f, bs = slow, near_ = left < 70 && v > 30;
            for (int k = near_ ? -1 : -2; k <= (near_ ? 1 : 5); k++) { int sl, g = k ? clear_lane(d, line + in_ * k * 8, px, py, v, &sl) : f; if (!k) sl = slow; int q = (g > range + 60 ? range + 60 : g) + (sl > 0 ? sl / 3 : 0) - 5 * iabs(k) - 6 * iabs(k - side_); if (q > bv) { bv = q; bk = k; bf = g; bs = sl; } }
            side_ = bk; take = line + in_ * bk * 8; f = bf; slow = bs;
        }
        if (f < range) { int s = slow < 0 ? 0 : slow; s += f > 0 ? root(f * 700) : 0; if (s < go) go = s; }
        if (go > most) go = most; if (iabs(v) < 14 && left > 22) wait_++; else if (wait_ > 0 && v > 50) wait_ = 0; if (wait_ > 60 && go < 58) go = 58;   /* waited long enough: nudge on through */
        int ahead = 26 + (v > 0 ? v : 0) / 6, cx, cy; if (ahead <= left || last) { cx = d & 1 ? take : X + DX[d] * ahead; cy = d & 1 ? Y + DY[d] * ahead : take; }
        else { int ex = way.x[wi + 2] - way.x[wi + 1], ey = way.y[wi + 2] - way.y[wi + 1], more = ahead - left; cx = way.x[wi + 1] + (ex > 0 ? more : ex < 0 ? -more : 0) * (iabs(ex) >= iabs(ey)); cy = way.y[wi + 1] + (ey > 0 ? more : ey < 0 ? -more : 0) * (iabs(ey) > iabs(ex)); }
        int want = angle_to(cx * Q - px, cy * Q - py), bend = iabs(turn_to(pa, want)); if (bend > 2200 && go > 120) go = 120; if (bend > 5000 && go > 80) go = 80;
        {   int w1 = walker_ahead(pa, v), w2 = walker_ahead(want, v); if (w1 < go) go = w1; if (w2 < go) go = w2; }
        pedals(go); lean(want, 90);
        if (iabs(v) < 12 && go > 20) { if (++stuck > (cop_close(70) ? 20 : 70)) { stuck = 0; back_ = 80; backs++; } } else { if (stuck) stuck--; if (v > 100) backs = 0; }
        return 0;
    }
}
static int drive_to(int gx, int gy, int most) {
    if (!way.n || whow != 1 || iabs(gx - wgx) + iabs(gy - wgy) > 40) { if (back_ && way.n) return follow(most, 0); plan(&way, px / Q, py / Q, heading4(), gx, gy, 1); wi = 0; wgx = gx; wgy = gy; whow = 1; side_ = 0; }
    return follow(most, 0);
}
static void flee(void) {   /* three corners at a time, each away from the nearest cruiser, and round a bend when there is one */
    if (way.n && whow == 3 && wi < 2 && !follow(310, 1) && way.n) return;
    struct road s = road_at(px / Q, py / Q, heading4() & 1); int d = heading4(), c = s.c, r = s.r; if ((d & 1) != s.ax) d = s.ax;
    int front = 0, rear = 0; for (int i = 0; i < ncar; i++) if (cars[i].cop) { int vx = (cars[i].x - px) / Q, vy = (cars[i].y - py) / Q, t = vx * DX[d] + vy * DY[d], l = vx * DY[d] - vy * DX[d]; if (iabs(l) > 70) continue; if (t > 0 && t < 420) front++; if (t <= 0 && t > -420) rear++; }
    if (front && !rear && cars[driving].v < 160) d ^= 2;   /* one coming at us: round and away */
    if (d == s.ax && road_ok(c, r, d)) { c += DX[d]; r += DY[d]; } else if (d == s.ax) d ^= 2;
    way.n = 0; wi = 0; whow = 3; side_ = 0; on_road(&way, s, d, 1);
    for (int k = 0; k < 4; k++) {
        int best = -1; long bv = -(1L << 60);
        for (int e = 0; e < 4; e++) {
            if (!road_ok(c, r, e) || (e ^ d) == 2) continue; int nc = c + DX[e], nr = r + DY[e], outs = 0; for (int q = 0; q < 4; q++) outs += q != (e ^ 2) && road_ok(nc, nr, q); if (!outs) continue;
            long near_ = 3000L * 3000L; for (int i = 0; i < ncar; i++) if (cars[i].cop) { long q = d2(cars[i].x, cars[i].y, (nc * BLOCK + 43) * Q, (nr * BLOCK + 43) * Q); if (q < near_) near_ = q; }
            long v = root((int)near_) + (e != d ? 160 : 0) + (int)(rnd() % 60) - (MAP[nr][nc] == 'R' ? 200 : 0); if (v > bv) { bv = v; best = e; }
        }
        if (best < 0) best = d ^ 2; corner(&way, c, r, d, best, 1); d = best; c += DX[d]; r += DY[d];
    }
    dot(&way, c * BLOCK + (d & 1 ? lane(d) : 43), r * BLOCK + (d & 1 ? 43 : lane(d)));
}
static int in_car(int x, int y) { for (int i = 0; i < ncar; i++) if (iabs(cars[i].v) < 60 && iabs(cars[i].x - x) < 60 * Q && iabs(cars[i].y - y) < 60 * Q) { int co = cs(cars[i].a), si = sn(cars[i].a), vx = (x - cars[i].x) / Q, vy = (y - cars[i].y) / Q; if (iabs((vx * co + vy * si) >> 12) < KL[cars[i].kind] / 2 + 5 && iabs((vy * co - vx * si) >> 12) < 15) return 1; } return 0; }
static int clear_walk(int x, int y) {   /* no car on the first ninety units of the straight line there */
    int dx = x * Q - px, dy = y * Q - py, n = (iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy)) / (8 * Q) + 1; for (int i = 1; i <= n && i < 12; i++) { int X = px + dx / n * i, Y = py + dy / n * i; if (in_car(X, Y) || sq(X, Y)) return 0; } return 1;
}
#define GR 25   /* a square of ten-unit cells round the walker, for threading between stopped cars */
static void round_cars(int *ax, int *ay) {
    static unsigned char from[GR * GR] JT_DATA = {0}; static short line_[GR * GR] JT_DATA = {0}; static int hx_ JT_DATA = 0, hy_ JT_DATA = 0, left JT_DATA = 0, gx JT_DATA = 0, gy JT_DATA = 0;
    if (clear_walk(*ax, *ay)) { left = 0; return; }
    if (left > 0 && gx == *ax && gy == *ay) { left--; if (far2(hx_, hy_, 5)) { *ax = hx_; *ay = hy_; return; } }
    gx = *ax; gy = *ay; left = 12; for (int i = 0; i < GR * GR; i++) from[i] = 0;
    int n = 1, best = GR * GR / 2, bd = 1 << 30; line_[0] = (short)best; from[best] = 5;
    for (int k = 0; k < n; k++) {
        int at_ = line_[k], cx = at_ % GR, cy = at_ / GR, X = px / Q + (cx - GR / 2) * 10, Y = py / Q + (cy - GR / 2) * 10, d = root((X - gx) * (X - gx) + (Y - gy) * (Y - gy) > 16000000 ? 16000000 : (X - gx) * (X - gx) + (Y - gy) * (Y - gy)); if (d < bd) { bd = d; best = at_; }
        for (int e = 0; e < 4; e++) { int nx = cx + DX[e], ny = cy + DY[e], m = ny * GR + nx; if (nx < 0 || ny < 0 || nx >= GR || ny >= GR || from[m]) continue; int wx = (X + DX[e] * 10) * Q, wy = (Y + DY[e] * 10) * Q; if (sq(wx, wy) || in_car(wx, wy)) { from[m] = 9; continue; } from[m] = (unsigned char)(e + 1); line_[n++] = (short)m; }
    }
    for (int k = 0; k < GR * GR && from[best] != 5; k++) {   /* back along the way there, to the first cell in a clear line */
        int X = px / Q + (best % GR - GR / 2) * 10, Y = py / Q + (best / GR - GR / 2) * 10, e = from[best] - 1; hx_ = X; hy_ = Y; if (clear_walk(X, Y)) break; best -= DY[e] * GR + DX[e];
    }
    *ax = hx_; *ay = hy_;
}
static void walk_to(int gx, int gy) {   /* on foot: straight there when it is in sight, or by the sidewalks */
    int X = px / Q, Y = py / Q, ax = gx, ay = gy;
    if (!los(px, py, gx * Q, gy * Q)) {
        if (!way.n || whow != 2 || iabs(gx - wgx) + iabs(gy - wgy) > 60 || ++way_t > 400) { plan(&way, X, Y, -1, gx, gy, 2); wi = 0; whow = 2; wgx = gx; wgy = gy; way_t = 0; }
        while (wi + 1 < way.n && (!far2(way.x[wi], way.y[wi], 20) || los(px, py, way.x[wi + 1] * Q, way.y[wi + 1] * Q))) wi++;
        ax = way.x[wi]; ay = way.y[wi];
    }
    round_cars(&ax, &ay); int want = angle_to(ax * Q - px, ay * Q - py); if (veer > 0) { veer--; want = wrap(want + (veer & 256 ? 3600 : -3600)); }
    if (iabs(turn_to(pa, want)) < 3000) hold[0] = 2; lean(want, 100); if (!running && far2(gx, gy, 45)) key('r');
    if (vt % 50 == 0) { if (hold[0] && !veer && !far2(lx_, ly_, 8)) veer = 45 + (vt / 50 & 1) * 256; if (veer >= 256 && veer < 258) veer = 0; lx_ = X; ly_ = Y; }
    if (veer == 256) veer = 0;
}
static void park(void) { if (cars[driving].v > 40) hold[1] = 2; else if (iabs(cars[driving].v) < 80) { ride = driving; key('e'); way.n = 0; back_ = 0; } else hold[0] = 2; }   /* stop and get out */
static int best_car(void) {   /* the car to take: near, whole, empty and in sight */
    int best = -1, bv = 1 << 30; for (int i = 0; i < ncar; i++) { if (cars[i].cop || i == tcar) continue; int dx = iabs(cars[i].x - px) / Q, dy = iabs(cars[i].y - py) / Q, v = dx + dy; if (v > 1500) continue; v += (cars[i].ai ? 350 : 0) + (iabs(cars[i].v) > 50 ? 400 : 0) + (cars[i].dent > 120 ? 300 : 0) + (los(px, py, cars[i].x, cars[i].y) ? 0 : 300); if (v < bv) { bv = v; best = i; } }
    return best;
}
static void get_car(void) {
    if (ride < 0 || ride >= ncar || cars[ride].cop || vt % 60 == 0) ride = best_car(); if (ride < 0) return;
    int n = near_car(); if (n >= 0 && (n == ride || !cars[n].ai) && iabs(cars[n].v) < 60 && store_at() < 0 && cars[n].dent < 150) { key('e'); way.n = 0; stuck = backs = 0; return; }
    walk_to(cars[ride].x / Q, cars[ride].y / Q);
}
static void fight(void) {   /* face the nearest guard in sight, and fire when nobody else is on the line */
    static int blocked[8] JT_DATA = {0}, sulk JT_DATA = 0;
    int b = -1; long bd = 1L << 60; for (int i = 0; i < nfoe; i++) { long d = d2(foes[i].x, foes[i].y, px, py); if (!los(px, py, foes[i].x, foes[i].y)) d += 400L * 400L; if (blocked[i] > vt) d += 200L * 200L; if (d < bd) { bd = d; b = i; } } if (b < 0) return;
    int x = foes[b].x / Q, y = foes[b].y / Q, see = los(px, py, foes[b].x, foes[b].y);
    if (driving >= 0) { if (see && !far2(x, y, 230)) park(); else if (drive_to(x, y, 230)) park(); return; }
    int want = angle_to(foes[b].x - px, foes[b].y - py), free_ = 1, dx = cs(want), dy = sn(want), ft = along(foes[b].x, foes[b].y, dx, dy);
    for (int i = 0; i < nped; i++) { int t = along(peds[i].x, peds[i].y, dx, dy); if (t >= 0 && t < ft + 30) free_ = 0; } for (int i = 0; i < ncar; i++) { int t = along(cars[i].x, cars[i].y, dx, dy); if (t >= 0 && t < ft - 12) free_ = 0; }
    if (see && !free_) { if (++sulk > 90) { sulk = 0; blocked[b] = vt + 200; } } else sulk = 0;
    if (see && !free_ && !far2(x, y, 45)) { walk_to(x - dy / 64, y + dx / 64); return; }   /* somebody or something in between: step round */
    if (!see || far2(x, y, 250) || (!free_ && far2(x, y, 45))) { walk_to(x, y); if (!see || far2(x, y, 250)) return; } else lean(want, 90);
    if (free_ && iabs(turn_to(pa, want)) < 900 && shot_ <= 0) { key(' '); shot_ = 24 + (int)(fxs >> 9 & 7); }
}
static void hand(void) {
    for (int i = 0; i < 4; i++) hold[i] = 0;
    if (shot_ > 0) shot_--; if (driving < 0) back_ = 0;
    if (between || !playing()) { if (driving >= 0 && cars[driving].v > 10) hold[1] = 2; way.n = 0; return; }
    const struct step *s = cur(); int x, y; place_of(s->at, &x, &y);
    if (driving >= 0 && (backs > 5 || cars[driving].dent > 165) && s->type != DRIVE && !cop_close(300)) { backs = 0; park(); ride = -1; return; }
    int last = mis >= 0 && stp + 1 == MIS[mis].n, foot = s->type == PICK || s->type == ONFOOT || s->type == HOLDS;
    if (wanted && driving >= 0 && s->type != LOSE && s->type != CHASE && !step_left && !(s->type == DRIVE && (last || s->n)) && (foot || s->type == KILL || cop_close(700))) { flee(); return; }   /* shake them before the next job */
    if (wanted && driving < 0 && s->type != HOLDS && cop_close(500) && (s->type == KILL ? wanted > 1 && cop_close(250) : far2(x, y, 60))) { int i = best_car(); if (i >= 0 && d2(cars[i].x, cars[i].y, px, py) < 200L * 200L) { get_car(); return; } }
    switch (s->type) {
    case STEAL: if (card_t < 260 || stp) get_car(); return;
    case DRIVE: if (driving < 0) get_car(); else drive_to(x, y, step_left ? 300 : 245); return;
    case KILL: fight(); return;
    case CHASE: {
        if (driving < 0) { get_car(); return; } if (tcar < 0) return;
        struct car *t = &cars[tcar]; int gx = t->x / Q, gy = t->y / Q;
        if (!far2(gx, gy, 300) && back_ == 0 && los(px, py, t->x, t->y)) {   /* in sight: at where it is going, flat out */
            int lead = root((int)d2(t->x, t->y, px, py)) * 2 / 3, ax = t->x + cs(t->a) * t->v / 4096 * lead / 300 * Q, ay = t->y + sn(t->a) * t->v / 4096 * lead / 300 * Q, want = angle_to(ax - px, ay - py), bend = iabs(turn_to(pa, want));
            pedals(bend > 5000 ? 90 : bend > 2200 ? 150 : 320); lean(want, 90); way.n = 0; if (iabs(cars[driving].v) < 12) { if (++stuck > 60) { stuck = 0; back_ = 70; plan(&way, px / Q, py / Q, heading4(), gx, gy, 1); wi = 0; whow = 1; wgx = gx; wgy = gy; } } else stuck = 0; return;
        }
        if (vt % 80 == 0 && !back_) way.n = 0; if (way.n && whow == 1) { wgx = gx; wgy = gy; } drive_to(gx, gy, 320); return; }
    case PICK: case ONFOOT: case HOLDS:
        if (driving >= 0) { if (!far2(x, y, 40) || drive_to(x, y, 200) || (!far2(x, y, 110) && cars[driving].v < 60 && los(px, py, x * Q, y * Q))) park(); } else if (s->type != HOLDS || far2(x, y, 30)) walk_to(x, y); return;
    case LOSE: if (driving < 0) get_car(); else flee(); return;
    }
}
