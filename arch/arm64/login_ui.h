/* The login screen (4.9.0), drawn by main.c over the whole screen when JT/USERS.TXT holds at least one account: the wallpaper
   colour, a cream card with the mark, the name "Joshua Tree" and the list of accounts (first boot: a name field). Up, Down or a
   name's first letters pick a row, Return goes on to its password, Esc or Tab goes back to the list, Backspace deletes. A wrong password shows one plain line, clears the password and costs a second
   (login.c). While it is up main.c's input_event hands every key to login_key and drops the mouse, and the bar and tile
   painters stand back (login_live). A right password repaints the desktop (wall_repaint) with the name in the menu bar.
   The UART says `login: screen up`, `login: wrong password`, `login: signed in NAME` and `login: desktop up`; it never
   says a typed character. `logout` (cmd.c) and the tree menu's Log Out close every window and bring this screen back. */
#include "login.h"
#define LG_W 300
#define LG_H 244
#define LG_INK PANEL_INK     /* 19.12.0: the login and lock card follow the theme (theme.h); Light is the old card */
#define LG_HINT PANEL_HINT
#define LG_EDGE PANEL_RULE
#define LG_ACCENT ui_accent
#ifndef SUDO_TTL_MS
#define SUDO_TTL_MS 300000   /* sudo.c: how long a right sudo password is remembered; the sudo check's build shortens it */
#endif
unsigned long sudo_now_ms(void) {   /* sudo.c: the generic counter in milliseconds, which keeps counting where `ticks` does not */
    unsigned long f, c; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    return c / ((f ? f : 54000000) / 1000);
}
unsigned sudo_ttl_ms(void) { return SUDO_TTL_MS; }
void ask_forget(void);   /* ask.c */
static void terminals_forget(void) {   /* a sign-out empties both Terminals' scrollback, so the next person starts on a clean page */
    for (unsigned t = 0; t < 2; t++) {
        accounts_wipe(terminals[t].log, sizeof terminals[t].log);
        terminals[t].len = terminals[t].col = terminals[t].row = terminals[t].anchor = 0; terminals[t].scrolled = 0; terminals[t].vtop = terminals[t].vlast = 0;
    }
}
void settings_user_wall(void);                            /* settings.c: ~/WALL.TXT, else the card's */
static int logout_flag;
void logout_request(void) { logout_flag = 1; }   /* cmd.c: the next pass of the main loop does it, outside the command */
void login_wait_ms(unsigned ms) {
    unsigned long f, c, end; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    end = c + (f ? f : 54000000) / 1000 * ms;
    do __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c)); while (c < end);
}
static void lg_field(int x, int y, int w, int h, int focus) {   /* a flat white field, a hairline edge, the accent when it has the keys */
    int s = (int)window_scale();
    unsigned edge = focus ? LG_ACCENT : LG_EDGE;
    fb_rect(x * s, y * s, w * s, h * s, edge);
    fb_rect((x + 1) * s, (y + 1) * s, (w - 2) * s, (h - 2) * s, FIELD_BOX);
}
static void lg_centred(const char *t, int y, int bold, unsigned ink) {
    int s = (int)window_scale(), cx = ((int)fb_w / s - LG_W) / 2;
    if (bold) gui_icon_text(t, cx + (LG_W - gui_icon_text_w(t, 2, 1)) / 2, y, 2, 1, ink);
    else gui_text(t, cx + (LG_W - gui_text_width(t)) / 2, y, ink);
}
/* 15.3.0: first boot asks for the admin account when the build wants it, the card has no account, and the card can keep
   one. NOSETUP.TXT at the card's root skips it, as macOS's .AppleSetupDone does: the checks' cards carry it. */
int sd_ready(void); int fat_read_file(const char *name, void *buf, unsigned bufsize); void fat_cwd_set(unsigned int cluster);
int login_setup_wanted(void) {
    char b[1];
    if (!LOGIN_SETUP_ON || accounts_count() || !sd_ready()) return 0;
    fat_cwd_set(0);
    return fat_read_file("NOSETUP.TXT", b, sizeof b) < 0;
}
/* 15.3.0, the welcome before setup, after macOS's Setup Assistant: a hello, a short tour, then the admin account.
   Return moves on; every other key waits. */
static const char *const intro_title[] = {"hello", "Talk to Samantha", "Your apps", "Yours alone"};
static const char *const intro_line[][2] = {
    {"Welcome to Joshua Tree.", "A computer, built from scratch."},
    {"Type sam and a question in the Terminal.", "She can take a note or blink the light."},
    {"Notes, Files, Music and more are in the dock.", "Settings changes the wallpaper and colour."},
    {"Next, make the admin account.", "Its password guards this Pi's settings."},
};
#define INTRO_N 4
static int intro;   /* 1 to INTRO_N: that welcome card is up; 0: the form */
static void intro_paint(void) {
    int s = (int)window_scale(), W = (int)fb_w, H = (int)fb_h, lh = LG_H + 40;
    int cx = (W / s - LG_W) / 2, cy = (H / s - lh) / 2 - 8, i = intro - 1;
    cur_hide();
    wall_fill((cx - 6) * s, (cy - 6) * s, (LG_W + 12) * s, (lh + 12) * s);
    gui_rounded_rect_on_wallpaper(cx, cy, LG_W, lh, PANEL, 14);
    menu_mark_paint(W / 2, (cy + 52) * s, sg(56), LG_INK);
    lg_centred(intro_title[i], cy + 96, 1, i ? LG_INK : LG_ACCENT);
    lg_centred(intro_line[i][0], cy + 140, 0, LG_INK);
    lg_centred(intro_line[i][1], cy + 162, 0, LG_INK);
    for (int k = 0; k < INTRO_N; k++)   /* where you are: one dot a card */
        fb_rect((W / s / 2 - INTRO_N * 7 + k * 14 + 3) * s, (cy + 204) * s, 6 * s, 6 * s, k == i ? LG_ACCENT : LG_EDGE);
    lg_centred(intro < INTRO_N ? "Return to go on." : "Return to make the account.", cy + lh - 44, 0, LG_HINT);
    fb_flush((cx - 6) * s, (cy - 6) * s, (LG_W + 12) * s, (lh + 12) * s);
}
static void lg_stars(char *o, unsigned n) { unsigned k = 0; for (; k < n && k < ACC_PASS_MAX; k++) o[k] = '*'; o[k] = 0; }
/* The list: one row an account. The row picked is the one whose name starts with what is typed, the first before anything
   is; -1 when no account does, and then the name goes to the password as typed and is refused there like any other. */
#define LG_ROW 34
static int lg_picked(void) {
    const char *n = login_name(); int at = -1;
    for (unsigned i = 0; i < accounts_count(); i++) {
        const char *a = accounts_name(i); unsigned k = 0;
        while (n[k] && n[k] == a[k]) k++;
        if (!n[k] && !a[k]) return (int)i;   /* the whole name, before one that only begins with it */
        if (!n[k] && at < 0) at = (int)i;
    }
    return at;
}
static int lg_height(void) {   /* one height for the list and the password, so the card does not jump */
    int h = 114 + (int)accounts_count() * LG_ROW + 54;
    return login_is_setup() ? LG_H + 40 : h > LG_H ? h : LG_H;
}
static void login_paint(void) {
    int s = (int)window_scale(), W = (int)fb_w, H = (int)fb_h, su = login_is_setup(), lh = lg_height();
    int cx = (W / s - LG_W) / 2, cy = (H / s - lh) / 2 - 8;
    cur_hide();
    wall_fill((cx - 6) * s, (cy - 6) * s, (LG_W + 12) * s, (lh + 12) * s);   /* wipe the last card, the corners included (the park picture or a flat colour) */
    gui_rounded_rect_on_wallpaper(cx, cy, LG_W, lh, PANEL, 14);
    menu_mark_paint(W / 2, (cy + 44) * s, sg(48), LG_INK);
    lg_centred("Joshua Tree", cy + 72, 1, LG_INK);
    int f = login_field(), fx = cx + 30, fw = LG_W - 60;
    const char *n = login_name();
    if (!su && f == 0) {
        int at = lg_picked();
        for (int i = 0; i < (int)accounts_count(); i++) {
            int y = cy + 114 + i * LG_ROW;
            lg_field(fx, y, fw, 30, i == at);
            gui_text(accounts_name((unsigned)i), fx + 9, y + 7, i == at ? LG_ACCENT : LG_INK);
        }
        lg_centred("Up and Down pick, Return goes on.", cy + lh - 44, 0, LG_HINT);
        fb_flush((cx - 6) * s, (cy - 6) * s, (LG_W + 12) * s, (lh + 12) * s);
        return;
    }
    if (su) lg_field(fx, cy + 114, fw, 30, f == 0);
    lg_field(fx, cy + 154, fw, 30, f == 1);
    if (!su) lg_centred(n, cy + 121, 0, LG_INK);
    else if (n[0]) gui_text(n, fx + 9, cy + 114 + 7, LG_INK); else gui_text(su ? "Name, in lowercase" : "Name", fx + 9, cy + 114 + 7, LG_HINT);   /* 15.11.2: capitals are typed as lowercase, so setup says so */
    unsigned pl = login_pass_len(), cl = login_conf_len();
    char stars[ACC_PASS_MAX + 1];
    if (pl) { lg_stars(stars, pl); gui_text(stars, fx + 9, cy + 154 + 8, LG_INK); }
    else gui_text("Password", fx + 9, cy + 154 + 7, LG_HINT);
    if (su) {   /* 15.3.0, first boot: the password again */
        lg_field(fx, cy + 194, fw, 30, f == 2);
        if (cl) { lg_stars(stars, cl); gui_text(stars, fx + 9, cy + 194 + 8, LG_INK); }
        else gui_text("Password again", fx + 9, cy + 194 + 7, LG_HINT);
    }
    {   /* the caret, after the text of the field that has the keys */
        const char *t = n;
        if (f) { lg_stars(stars, f == 1 ? pl : cl); t = stars; }
        int tw = t[0] ? gui_text_width(t) : 0, cy0 = cy + 114 + 40 * f;
        if (tw < fw - 24) fb_rect((fx + 9 + tw + 1) * s, (cy0 + 7) * s, s, 16 * s, LG_ACCENT);
    }
    int m = login_message(), my = cy + lh - 44;
    if (m == 1) lg_centred("Wrong name or password.", my, 0, LG_ACCENT);
    else if (m == 2) lg_centred("The passwords do not match.", my, 0, LG_ACCENT);
    else if (m >= LOGIN_MSG_ACC) lg_centred(accounts_reason(m - LOGIN_MSG_ACC), my, 0, LG_ACCENT);
    else lg_centred(su ? "Make the admin account. Return goes on." : "Return to sign in. Esc goes back.", my, 0, LG_HINT);
    fb_flush((cx - 6) * s, (cy - 6) * s, (LG_W + 12) * s, (lh + 12) * s);
}
static void login_show(void) {
    if (!fb || !text_ok) return;                          /* no screen: the desktop as before */
    login_setup(login_setup_wanted());                    /* 15.3.0: a Pi with no account asks for the admin account first */
    if (!accounts_count() && !login_is_setup()) return;   /* nobody to ask (the web demo, plain QEMU): the desktop as before */
    login_reset();
    intro = login_is_setup() ? 1 : 0;                     /* 15.3.0: first boot opens on the welcome */
    sudo_drop(); ask_forget();                            /* a sign-out forgets sudo, any half-typed password and the chat */
    terminals_forget();                                   /* and clears the Terminals' scrollback */
    lp_forget();                                          /* and the Launchpad's apps used last */
    if (LOGIN_SETUP_ON && accounts_count() == 1) { login_pick(accounts_name(0)); login_key('\t'); }   /* nobody to choose between: straight to the password */
    login_live = 1;
    cur_hide();
    settings_user_wall();                                 /* nobody is signed in: the card's wallpaper, not the last person's */
    wall_paint(fb, fb_pitch, (int)fb_w, (int)fb_h, fb_swap);
    fb_flush(0, 0, (int)fb_w, (int)fb_h);
    if (intro) intro_paint(); else login_paint();
    con_quiet = 1; uart_puts(login_is_setup() ? "login: setup screen up\n" : "login: screen up\n");
}
static void login_done(void) {
    login_live = 0;
    con_quiet = 1; uart_puts("login: signed in "); uart_puts(current_user); uart_putc('\n');
    settings_user_wall();                                 /* 6.0: their own wallpaper, painted just below */
    if (desktop_deferred) { desktop_deferred = 0; fb_desktop(); fb_diag(); }   /* the Pi's first desktop paint waited for this */
    else wall_repaint();                                  /* the desktop again, the name in its bar */
    if (con_live) { con_live = 0; pane_open(cp); }        /* the boot log's window, drawn whole again as a wallpaper change does */
    con_quiet = 1; uart_puts("login: desktop up\n");
}
/* 26.24.0, at power-on only: the person Settings, Users named for automatic login is signed in with nothing typed. Log Out
   asks for the password as always; since 30.17.1 a wake from sleep does not (lock_start). 0: nobody is named, so the login screen. */
static int login_auto(void) {
    accounts_auto_only = LOGIN_SETUP_ON;   /* the builds that ask for an account at first boot */
    const char *n = accounts_auto();
    if (!n[0] || !fb || !text_ok) return 0;
    login_reset();
    for (unsigned i = 0; i <= ACC_NAME_MAX; i++) if (!(current_user[i] = n[i])) break;
    con_quiet = 1; uart_puts("login: automatic\n");
    login_done();
    return 1;
}
static int lg_char(struct input_event e) {               /* a key press as a form's character ('\b', '\n', '\t' or typed); 0 for the rest */
    if (e.type != 1 || e.code >= 272) return 0;           /* the mouse, the pointer and the sync marks do nothing here */
    if (e.code == 42 || e.code == 54 || e.code == 58) { ask_key(e.code, e.value); return 0; }   /* Shift and Caps keep ask.c's state, which ask_char reads */
    if (!e.value) return 0;
    return e.code == 14 ? '\b' : e.code == 28 || e.code == 96 ? '\n' : e.code == 15 ? '\t' : ask_char(e.code);
}
static void login_event(struct input_event e) {          /* input_event, while the screen is up: keys only, nothing else gets in */
    if (!intro && !login_is_setup() && e.type == 1 && e.value) {   /* the list's own keys */
        int at = lg_picked(), n = (int)accounts_count();
        if (login_field() == 0 && (e.code == 103 || e.code == 108)) {
            at += e.code == 108 ? 1 : -1;
            login_pick(accounts_name((unsigned)(at < 0 ? 0 : at >= n ? n - 1 : at))); login_paint(); return;
        }
        if (login_field() == 1 && (e.code == 1 || e.code == 15)) { login_pick(login_name()); e.code = 15; }   /* back to the list; what was typed of the password goes */
        else if (login_field() == 0 && (e.code == 28 || e.code == 96 || e.code == 15) && at >= 0) login_pick(accounts_name((unsigned)at));   /* a name begun is that account's */
    }
    int ch = lg_char(e);
    if (!ch) return;
    if (intro) {   /* the welcome: Return moves on, the rest waits */
        if (ch != '\n') return;
        con_quiet = 1; uart_puts("login: welcome "); uart_putc((char)('0' + intro)); uart_putc('\n');
        if (++intro > INTRO_N) { intro = 0; login_paint(); } else intro_paint();
        return;
    }
    int was_setup = login_is_setup(), r = login_key(ch);
    if (r == LOGIN_DONE && was_setup) { con_quiet = 1; uart_puts("login: admin account made\n"); }
    if (r == LOGIN_DONE) { login_done(); return; }
    if (r == LOGIN_REDRAW) {
        if (login_message()) { con_quiet = 1; uart_puts("login: wrong password\n"); }
        login_paint();
    }
}
static void login_tick(void) {                           /* the main loop: a logout asked for by the Terminal or the tree menu */
    if (!logout_flag) return;
    logout_flag = 0;
    if (!accounts_count()) return;
    if (spot_live) spot_close();
    tree_close_all();
    login_show();
}
#ifdef PI_BUILD
/* 13.24.0, the lock card: screen_idle.h decides when to lock; this draws the card and takes its keys. Not the login
   screen: nobody signs out, the windows stay open in fb, and the name is fixed to whoever is signed in. The password is
   checked for that name only (accounts_check, as sudo does), so another account's password never opens someone else's
   desktop; a wrong one costs LOGIN_DELAY_MS, and every typed password is wiped once checked. The card is drawn on the
   scanout, with fb pointed at it for the paint, so fb itself is never touched; saver_hold keeps every flush off it. */
static char lock_pass[ACC_PASS_MAX + 1];
static unsigned lock_len;
static int lock_wrong;
static void lock_forget(void) { accounts_wipe(lock_pass, sizeof lock_pass); lock_len = 0; lock_wrong = 0; }
static int lock_start(void) {
    if (!fb || !text_ok || login_live || !accounts_count() || !current_user[0]) return 0;
    sudo_drop();
    {   /* 30.17.1, Joshua's board test: "when we wake from sleep it asks for password even though it boots into admin account
           without it". The person signed in by itself at power-on is not asked on a wake either; Log Out still asks. */
        const char *a = accounts_auto(); unsigned i = 0;
        while (a[i] && a[i] == current_user[i]) i++;
        if (a[0] && a[i] == current_user[i]) { con_quiet = 1; uart_puts("screen: no lock, signed in by itself\n"); return 0; }
    }
    lock_forget();
    return 1;
}
static void lock_paint(void) {
    int s = (int)window_scale(), W = (int)fb_w, H = (int)fb_h;
    int cx = (W / s - LG_W) / 2, cy = (H / s - LG_H) / 2 - 8, fx = cx + 30, fw = LG_W - 60;
    cur_hide();                                           /* the arrow's saved pixels are fb's: it goes before the switch */
    unsigned *keep = fb; fb = fb_scan;
    wall_paint(fb, fb_pitch, W, H, fb_swap);
    gui_rounded_rect_on_wallpaper(cx, cy, LG_W, LG_H, PANEL, 14);
    menu_mark_paint(W / 2, (cy + 44) * s, sg(48), LG_INK);
    lg_centred(current_user, cy + 72, 1, LG_INK);
    lg_field(fx, cy + 134, fw, 30, 1);
    char stars[ACC_PASS_MAX + 1]; unsigned k = 0;
    for (; k < lock_len; k++) stars[k] = '*';
    stars[k] = 0;
    if (k) gui_text(stars, fx + 9, cy + 134 + 8, LG_INK); else gui_text("Password", fx + 9, cy + 134 + 7, LG_HINT);
    int tw = k ? gui_text_width(stars) : 0;
    if (tw < fw - 24) fb_rect((fx + 9 + tw + 1) * s, (cy + 134 + 7) * s, s, 16 * s, LG_ACCENT);
    if (lock_wrong) lg_centred("Wrong password.", cy + 196, 0, LG_ACCENT);
    else lg_centred("Locked. Your password, then Return.", cy + 196, 0, LG_HINT);
    fb = keep;
    dcache_clean(fb_scan, (unsigned long)fb_pitch * fb_h * 4);
}
static void lock_done(void) {
    lock_on = 0; saver_hold = 0;
    fb_flush(0, 0, (int)fb_w, (int)fb_h);                 /* fb as the apps left it, in one copy */
    cur_show();
    con_quiet = 1; uart_puts("screen: unlocked\n");
}
static void lock_event(struct input_event e) {           /* input_event, while locked: keys only, to the one password field */
    int ch = lg_char(e);
    if (!ch) return;
    lock_wrong = 0;
    if (ch == '\b') { if (lock_len) lock_pass[--lock_len] = 0; }
    else if (ch == '\n') {
        if (!lock_len) return;
        int r = accounts_check(current_user, lock_pass);
        if (r == ACC_OK) keychain_wake(current_user, lock_pass);
        accounts_wipe(lock_pass, sizeof lock_pass); lock_len = 0;   /* right or wrong, the typed password is gone */
        if (r == ACC_OK) { lock_done(); return; }
        login_wait_ms(LOGIN_DELAY_MS); lock_wrong = 1;
        con_quiet = 1; uart_puts("lock: wrong password\n");
    } else if (ch >= 32 && ch <= 126 && lock_len < ACC_PASS_MAX) { lock_pass[lock_len++] = (char)ch; lock_pass[lock_len] = 0; }
    else return;
    lock_paint();
}
#endif
