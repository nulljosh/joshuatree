/* One read-only Clock window, using the desktop's Vancouver time conversion. 19.12.0: its well and text are the theme's
   panel colours (theme.h, the PANEL macros in kmain.h), Light the cream page it always had. */
static unsigned long clock_shown = ~0UL;

/* 30.27.0, caught up with the real Clock (nulljosh/tocks): a stopwatch with laps, and quick timers. Space starts and stops
   the stopwatch, L takes a lap while it runs, R clears it. 1 to 9 start a timer of that many minutes (desk.c's timers, the
   ones Samantha sets, so the menu bar and the chime say when it is up) and Backspace stops it. All in ticks (100 Hz): no
   network time is needed. The lines sit under the date and move with it when the window is resized. */
unsigned ticks(void);
unsigned timer_left(void);
int timer_set(unsigned secs, const char *label, unsigned n);
int timer_stop(void);
static unsigned sw_t0, sw_acc, sw_lap[3], sw_laps, sw_mark;   /* sw_mark: where the last lap was taken */
static int sw_on;
static unsigned clock_tenth = ~0u, clock_left = ~0u;
static unsigned sw_now(void) { return sw_acc + (sw_on ? ticks() - sw_t0 : 0); }
static unsigned clock_span(char *b, unsigned cs, int tenths) {   /* M:SS or M:SS.t, from hundredths of a second */
    unsigned n = 0, m = cs / 6000, sec = cs / 100 % 60; char d[8]; unsigned k = 0;
    do { d[k++] = (char)('0' + m % 10); m /= 10; } while (m && k < sizeof d);
    while (k) b[n++] = d[--k];
    b[n++] = ':'; b[n++] = (char)('0' + sec / 10); b[n++] = (char)('0' + sec % 10);
    if (tenths) { b[n++] = '.'; b[n++] = (char)('0' + cs / 10 % 10); }
    b[n] = 0; return n;
}
static unsigned clock_put(char *b, unsigned n, const char *s) { while (*s) b[n++] = *s++; b[n] = 0; return n; }
static void clock_lines(int flush) {   /* the timer, the stopwatch and its laps: three lines under the place name */
    int ex = (win_lh - win_def[WT_MAIN][1]) / 2, y = win_ly + 208 + ex, s = (int)window_scale();
    char l[96]; unsigned n, left = timer_left(), now = sw_now();   /* three laps at their longest are 60 characters */
    if (y + 66 > win_ly + win_lh - 10) return;   /* a window too short for them keeps its three lines */
    window_rect(win_lx + 8, y - 2, win_lw - 16, 68, PANEL);
    if (left) { n = clock_put(l, 0, "Timer "); n += clock_span(l + n, left * 100, 0); gui_text(l, win_lx + (win_lw - gui_text_width(l)) / 2, y, PANEL_INK); }
    else gui_text("1 to 9: a timer of that many minutes", win_lx + (win_lw - gui_text_width("1 to 9: a timer of that many minutes")) / 2, y, PANEL_HINT);
    if (now || sw_on) { n = clock_put(l, 0, "Stopwatch "); n += clock_span(l + n, now, 1); gui_text(l, win_lx + (win_lw - gui_text_width(l)) / 2, y + 22, PANEL_INK); }
    else gui_text("Space: stopwatch", win_lx + (win_lw - gui_text_width("Space: stopwatch")) / 2, y + 22, PANEL_HINT);
    if (sw_laps) {
        n = 0;
        for (unsigned i = 0; i < 3 && i < sw_laps; i++) {   /* newest first */
            unsigned k = sw_laps - 1 - i, v = sw_lap[k % 3];
            if (i) n = clock_put(l, n, "   ");
            n = clock_put(l, n, "Lap "); if (k + 1 >= 10) l[n++] = (char)('0' + (k + 1) / 10 % 10); l[n++] = (char)('0' + (k + 1) % 10); l[n++] = ' ';
            n += clock_span(l + n, v, 1);
        }
        gui_text(l, win_lx + (win_lw - gui_text_width(l)) / 2, y + 44, PANEL_HINT);
    } else if (sw_on) gui_text("L: lap", win_lx + (win_lw - gui_text_width("L: lap")) / 2, y + 44, PANEL_HINT);
    clock_tenth = now / 10; clock_left = left;
    if (flush) fb_flush((win_lx + 8) * s, (y - 2) * s, (win_lw - 16) * s, 68 * s);
}
static void clock_say(const char *what, unsigned cs) {
    char b[16]; clock_span(b, cs, 1);
    con_quiet = 1; uart_puts("clock: "); uart_puts(what); uart_putc(' '); uart_puts(b); uart_putc('\n');
}
int clock_key(unsigned code) {
    if (code == 1) { clock_close(); return 1; }
    if (code == 57) {   /* Space */
        if (sw_on) { sw_acc = sw_now(); sw_on = 0; clock_say("stopwatch stopped", sw_acc); }
        else { sw_t0 = ticks(); sw_on = 1; clock_say("stopwatch started", sw_acc); }
    } else if (code == 38 && sw_on) {   /* L: the split since the last lap */
        unsigned t = sw_now(), last = t - sw_mark;
        sw_mark = t; sw_lap[sw_laps % 3] = last; sw_laps++;
        clock_say("lap", last);
    } else if (code == 19) { sw_on = 0; sw_acc = 0; sw_laps = 0; sw_mark = 0; con_quiet = 1; uart_puts("clock: stopwatch reset\n"); }   /* R */
    else if (code >= 2 && code <= 10) {   /* 1 to 9 */
        timer_stop(); timer_set((code - 1) * 60, "", 0);
        con_quiet = 1; uart_puts("clock: timer "); uart_putc((char)('0' + code - 1)); uart_puts(" min\n");
    } else if (code == 14) { if (timer_stop()) { con_quiet = 1; uart_puts("clock: timer stopped\n"); } }   /* Backspace */
    else return 1;
    cur_hide(); clock_lines(1); cur_show();
    return 1;
}

void clock_paint(void) {
    unsigned long utc = cal_utc();
    unsigned h = 0, m = 0, mo = 0, d = 0;
    char time[9] = "--:--", date[32] = "Waiting for network time";
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (utc) {
        clock_local(utc, &h, &m, &mo, &d);
        unsigned hour = h % 12 ? h % 12 : 12, n = 0;
        if (hour >= 10) time[n++] = '1';
        time[n++] = '0' + hour % 10; time[n++] = ':';
        time[n++] = '0' + m / 10; time[n++] = '0' + m % 10;
        time[n++] = ' '; time[n++] = h >= 12 ? 'P' : 'A'; time[n++] = 'M'; time[n] = 0;
        n = 0; for (unsigned i = 0; i < 3; i++) date[n++] = months[mo - 1][i];
        date[n++] = ' '; if (d >= 10) date[n++] = '0' + d / 10;
        date[n++] = '0' + d % 10; date[n++] = ','; date[n++] = ' ';
        for (unsigned div = 1000; div; div /= 10) date[n++] = '0' + (unsigned)clock_year / div % 10;
        date[n] = 0;
    }
    int s = (int)window_scale(), center = (win_lx + win_lw / 2) * s, ex = (win_lh - win_def[WT_MAIN][1]) / 2;   /* a taller window (resized) centres the three lines in it */
    cur_hide();
    gui_draw_window_frame(win_lx, win_ly, win_lw, win_lh, "Clock");
    window_rect(win_lx + 8, win_ly + 30, win_lw - 16, win_lh - 38, PANEL);
    text_draw(1, time, center - text_width(1, time, 400 * s) / 2, (win_ly + 120 + ex) * s,
              400 * s, fb_color(PANEL_INK), fb, fb_pitch, fb_w, fb_h);
    gui_text(date, win_lx + (win_lw - gui_text_width(date)) / 2, win_ly + 150 + ex, PANEL_INK);
    gui_text("Vancouver", win_lx + (win_lw - gui_text_width("Vancouver")) / 2, win_ly + 180 + ex, PANEL_HINT);
    clock_lines(0);
    fb_flush(win_lx * s, win_ly * s, win_lw * s, win_lh * s);
    cur_show(); clock_shown = utc / 60;
    if (win_sizing) return;   /* a resize redraws the same minute: no second log line */
    con_quiet = 1; uart_puts("clock: "); uart_puts(time); uart_putc(' '); uart_puts(date); uart_putc('\n');
}
void clock_open(void) {
    if (clock_live || !fb) return;
    settings_close(); brick_close(); calc_close(); browser_close(); app_kill("closed for the Clock"); con_back = con_live; console_close(); clock_live = 1;
    clock_paint(); uart_puts("clock open\n");
}
void clock_close(void) {
    if (!clock_live) return;
    clock_live = 0; con_live = 1; console_close(); if (con_back) pane_open(cp);
    uart_puts("clock closed\n");
}
static void clock_tick(void) {
    if (!clock_live || spot_live) return;
    if (cal_utc() / 60 != clock_shown) clock_paint();
    else if ((sw_on && sw_now() / 10 != clock_tenth) || timer_left() != clock_left) { cur_hide(); clock_lines(1); cur_show(); }   /* the stopwatch's tenths and the timer's seconds: only their strip */
}
