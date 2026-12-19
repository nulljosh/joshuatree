/* vice_story: the missions, the guards, the GPS and the hand that can play them (user/vice.c includes it). */
static struct foe { int x, y, a, hp, t, tone, step; } foes[8] JT_DATA = {{0, 0, 0, 0, 0, 0, 0}}; static int nfoe JT_DATA = 0;   /* Q4 places, Q8 heading; step grows as they walk */
static int mis JT_DATA = -1, stp JT_DATA = 0, done_ JT_DATA = 0, bot JT_DATA = 0;   /* the mission (-1 none), its step, 1 when the story is over, 1 when the game plays itself */
static int pick_on JT_DATA = 0, pick_x JT_DATA = 0, pick_y JT_DATA = 0;            /* something to grab, world units */
static int card_t JT_DATA = 0, say_t JT_DATA = 0, step_left JT_DATA = 0;            /* ticks left: the big card, the subtitle, the step's own clock (0 none) */
static const char *card_a JT_DATA = "", *card_b JT_DATA = "", *say_who JT_DATA = "", *say_what JT_DATA = ""; static int card_kind JT_DATA = 0;   /* 0 a mission starts, 1 passed, 2 failed */
static const char *objective(void) { return ""; }
static int route(short *xs, short *ys, int max) { (void)xs; (void)ys; (void)max; return 0; }   /* the GPS line from the hero to the marker, world units */
static void foe_down(int i) { fall(foes[i].x, foes[i].y, foes[i].a, foes[i].tone); foes[i] = foes[--nfoe]; }
static void foes_tick(void) { }
static void story_tick(void) { }
static void story_start(void) { tx = 9 * BLOCK + 170; ty = 3 * BLOCK + 55; }
static void story_fail(const char *why) { set_msg(why); }
