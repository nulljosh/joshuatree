/* The Clock dock/Apps tile as a live analog face. A header kernel.c included until 4.20.11; now its own unit, so
   kernel/icons.c and kernel/appsfolder.c call it directly. */
#include "libc.h"
#include "window.h"
#include "gui_shapes.h"
#include "gui_paint.h"
#include "clockicon.h"

typedef unsigned char u8;
void cmos_read_time_stable(u8 *h, u8 *m, u8 *wd, u8 *dom, u8 *mon);   /* kernel.c: the RTC, read twice until it agrees */

/* Clock icon: the tile itself is plain (cached, no glyph). The whole face,
   ticks and hands are laid on live in physical pixels by
   gui_clock_draw_hands at every site that draws the icon, so every edge is
   exact coverage AA (the supersampled glyph path blurred small dots) and the
   hands follow the time. No text anywhere. */
static const short GUI_SIN6[17] = {0,105,208,309,407,500,588,669,743,809,866,914,951,978,995,1000,1000};
/* sin * 1000 for an angle in half degrees (0..719 is one turn) */
static int gui_sin_hd(int u){
    u %= 720; if (u < 0) u += 720;
    int q = u / 180, r = u % 180;
    if (q & 1) r = 180 - r;
    int i = r / 12, f = r % 12;
    int v = GUI_SIN6[i] + (GUI_SIN6[i + 1] - GUI_SIN6[i]) * f / 12;
    return q >= 2 ? -v : v;
}
void gui_icon_clock(int cx, int cy, int s, unsigned int bg){ (void)cx; (void)cy; (void)s; (void)bg; }
void gui_clock_draw_hands(int cx_center, int cy_bottom, int size){
    u8 h, m, wd, dom, mon;
    cmos_read_time_stable(&h, &m, &wd, &dom, &mon);
    int hv = ((h & 0x0F) + ((h >> 4) * 10)) % 12, mv = ((m & 0x0F) + ((m >> 4) * 10)) % 60;
    int sc = (int)window_scale(); if (sc < 1) sc = 1;
    int pw = size * sc;
    double cxp = (cx_center - size / 2) * sc + pw / 2.0, cyp = (cy_bottom - size) * sc + pw / 2.0;
    double R = pw * 38 / 100.0;
    int uh = hv * 60 + mv / 2; /* half degrees: 60 per hour, plus 1 per two minutes */
    int um = mv * 12;
    unsigned int ink = 0x001F1F22, tick = 0x006A6E86;
    gui_aa_line_phys(cxp, cyp, cxp, cyp, 0x00B8BBCB, R * 2.0);   /* rim */
    gui_aa_line_phys(cxp, cyp, cxp, cyp, 0x00FFFFFF, R * 2.0 - pw * 0.035);
    for (int t = 0; t < 12; t++) {
        int u = t * 60, big = (t % 3) == 0;
        double r0 = R * (big ? 0.72 : 0.80), r1 = R * 0.90;
        double sx = gui_sin_hd(u) / 1000.0, sy = -gui_sin_hd(u + 180) / 1000.0;
        gui_aa_line_phys(cxp + sx * r0, cyp + sy * r0, cxp + sx * r1, cyp + sy * r1, big ? ink : tick, pw * (big ? 0.03 : 0.02));
    }
    double hl = R * 0.50, ml = R * 0.72;
    gui_aa_line_phys(cxp, cyp, cxp + gui_sin_hd(uh) * hl / 1000.0, cyp - gui_sin_hd(uh + 180) * hl / 1000.0, ink, pw * 0.055);
    gui_aa_line_phys(cxp, cyp, cxp + gui_sin_hd(um) * ml / 1000.0, cyp - gui_sin_hd(um + 180) * ml / 1000.0, ink, pw * 0.04);
    gui_aa_line_phys(cxp, cyp, cxp, cyp, 0x00FF3B30, pw * 0.07);
}

/* 1 when the minute changed since *seen (the first call only seeds it). */
int gui_clock_tick(int *seen){
    u8 h, m, wd, dom, mon;
    cmos_read_time_stable(&h, &m, &wd, &dom, &mon);
    int cm = (m & 0x0F) + ((m >> 4) * 10), changed = *seen >= 0 && cm != *seen;
    *seen = cm;
    return changed;
}
/* Live overlays drawn over a cached tile: Clock's hands. Calendar is a plain picture, no live date. */
void gui_icon_text(const char *s, int lx, int ly, int face, int mul, unsigned int fg);   /* uitext.c */
int gui_icon_text_w(const char *s, int face, int mul);
/* 7.8.0: the Calendar tile shows today, month on its terracotta band and the day on the page, as the Pi's does
   (arch/arm64/crash.c cal_overlay). The PC has a battery clock, so the date is always there (Joshua: "needs to show the
   date"). The page under the number is cleared first: the art's day squares sit there.
   ponytail: drawn at every tile paint, not on the stroke of midnight; the next dock repaint brings the new day. */
static void gui_calendar_date(int cx_center, int cy_bottom, int size){
    static const char *const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    u8 h, m, wd, dom, mon;
    cmos_read_time_stable(&h, &m, &wd, &dom, &mon);
    int d = (dom & 0x0F) + (dom >> 4) * 10, mo = (mon & 0x0F) + (mon >> 4) * 10;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return;   /* no sane clock: the plain page, never a made-up date */
    char day[3]; int n = 0;
    if (d >= 10) day[n++] = (char)('0' + d / 10);
    day[n++] = (char)('0' + d % 10); day[n] = 0;
    int sc = (int)window_scale(), pw = size * sc, x = (cx_center - size / 2) * sc, y = (cy_bottom - size) * sc;
    /* 26.20.0, Joshua: "the december is a bit squished". The art's band ends at 35 of 128; it is carried down to 43, each
       column in its own colour, so the month has air above and below it. */
    for (int c = x; c < x + pw; c++) {
        unsigned int band = window_get_pixel_phys(c, y + pw * 32 / 128);
        for (int row = y + pw * 33 / 128; row < y + pw * 43 / 128; row++) window_pixel_phys(c, row, band);
    }
    int x0 = x + pw * 16 / 128, x1 = x + pw * 112 / 128;
    for (int row = y + pw * 44 / 128; row < y + pw * 113 / 128; row++) {   /* 15.13.0: each row filled from the page on either side, so no box shows */
        unsigned int l = window_get_pixel_phys(x0, row), r = window_get_pixel_phys(x1, row);
        for (int c = x0 + 1; c < x1; c++) window_pixel_phys(c, row, gui_lerp(l, r, c - x0, x1 - x0));
    }
    gui_type_centred(months[mo - 1], x + pw / 2, y + (pw * 31 + 64) / 128, (float)pw * 0.165f, pw / 74, 1, 0x00FFFFFF);
    gui_type_centred(day, x + pw / 2, y + (pw * 105 + 64) / 128, (float)pw * 0.48f, 0, 1, 0x001C1C1E);
}
void gui_icon_overlay(int icon, int cx_center, int cy_bottom, int size){
    if (icon == 23) gui_clock_draw_hands(cx_center, cy_bottom, size);
    if (icon == GUI_CALENDAR && size >= 24) gui_calendar_date(cx_center, cy_bottom, size);
}
