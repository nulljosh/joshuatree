/* desk.c: cut out of main.c (the god-file split). The tree menu, the menu bar and its clock, the boot splash and the desktop's first paint. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "login.h"   /* LOGIN_SETUP_ON (15.3.0) */
#include "lang.h"
#include "theme.h"   /* 18.12.0: Settings' Theme; the menu bar's glass, ink and rule */
#define BAR_INK  (jt_themes[theme_clamp(ui_theme)].ink)
#define BAR_RULE (jt_themes[theme_clamp(ui_theme)].rule)
int ask_busy(void);   /* ask.c: a `sam` request is queued or waiting on the service */
#include "power.h"
#ifdef POWER_FILE_TEST   /* the power check's output catcher: what a Terminal command printed, searched for a word */
char seen[256];
void grab(const char *t) { unsigned k = 0; while (seen[k]) k++; for (; *t && k + 1 < sizeof seen; t++) seen[k++] = *t; seen[k] = 0; }
int has(const char *w) { for (unsigned i = 0; seen[i]; i++) { unsigned j = 0; while (w[j] && seen[i + j] == w[j]) j++; if (!w[j]) return 1; } return 0; }
#endif
/* The reboot and shutdown commands are refused only while a `sam` request is live. They must not use ask_pending(): that is
   also true while the typed line that holds this very command runs, so every typed reboot would be refused (found on the Pi). */
static int power_refused(void) {
    if (!ask_busy()) return 0;
    uart_puts("Wait for Samantha to finish, then try again.\n");
    return 1;
}
#ifdef PI_BUILD
void power_run(int off) {   /* the same action the confirmed chord runs */
    if (!power_refused()) power_apply(off);
}
#else
void power_run(int off) { if (!power_refused()) uart_puts(off ? "power: shutdown (this build has no power control)\n" : "power: restart (this build has no power control)\n"); }   /* the virt test build: only the Pi has a watchdog to pull */
#endif
int ask_edit(unsigned code);   /* ask.c: C X V A on the Terminal's input line */
int front_close(void) {   /* the window in front, topmost first, ended the way its red dot ends it; always 1 (the chord is the desktop's) */
    if (spot_live) spot_close();
    else if (brick_live) brick_close();
    else if (clock_live) clock_close();
    else if (browser_live) browser_close();
    else if (app_front) { app_push(2, 16, -16); if (!app_close_at) app_close_at = cnt_now() + cnt_hz() / 4; }
    else if (calc_front) calc_close();
    else if (con_live) console_close();
    return 1;
}
/* ---- The tree menu: click the mark at the left of the menu bar (or F10, Ctrl+Option+T) for About, Restart,
   Shut Down and Log Out, in Spotlight's cream card. Restart and Shut Down are the confirmed chords' own power_ask (the
   Terminal, the Wait-for-Samantha refusal, Enter confirms); About shows the version and closes on any key. ---- */
#ifndef JT_VERSION
#define JT_VERSION "dev"
#endif
static int tree_sel, tree_about;
int tree_cw = TREE_W, tree_ch = TREE_H;   /* 7.6.0: the card's size, the menu's or About's; keys.c's spot_close puts back this much */
#define ABOUT_W 280
#define ABOUT_H 236
void menu_mark_paint(int cx, int cy, int T, unsigned ink);   /* crash.c */
static void tree_under(int save) {   /* the screen under the card: kept before it is drawn, put back when it goes */
    int s = (int)window_scale(), w = tree_cw * s, h = tree_ch * s, x = spot_lx * s, y = spot_ly * s;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        unsigned *p = &fb[(unsigned)(y + j) * fb_pitch + (unsigned)(x + i)];
        if (save) spot_under[j * w + i] = *p; else *p = spot_under[j * w + i];
    }
    if (!save) fb_flush(x, y, w, h);
}
static void about_center(const char *t, int y, unsigned c) { gui_text(t, spot_lx + (ABOUT_W - gui_text_width(t)) / 2, y, c); }
/* 7.7.0: Restart and Shut Down ask in a dialog in the middle of the screen, as a Mac does, not in the Terminal. The tree
   card's machinery holds it (spot_under, spot_tree), so a key or a click reaches power.h's power_key first. */
#define DLG_W 300
#define DLG_H 180
static int tree_dlg;   /* 0, or 1 shut down, 2 restart: the card is the power dialog; 3 Software Update (9.3.0) */
#define UPD_H 236
static char upd_ver[16], upd_news[96];
#define UPD_CW 96    /* Cancel, a gap of 10, Update and Restart UPD_BW: 286 of the card's SPOT_W */
#define UPD_BW 180
_Static_assert(UPD_CW + 10 + UPD_BW <= SPOT_W - 12, "the update card's buttons fit inside it");
static int upd_cancel_x(void) { return spot_lx + (SPOT_W - UPD_CW - 10 - UPD_BW) / 2; }
static int upd_btn_x(void) { return upd_cancel_x() + UPD_CW + 10; }
static int upd_btn_y(void) { return spot_ly + 150; }
static int dlg_btn_y(void) { return spot_ly + DLG_H - 44; }
static int dlg_btn_w(void) { return (DLG_W - 48) / 2; }
int power_dialog_up(void) { return spot_live && spot_tree && (tree_dlg == 1 || tree_dlg == 2); }
static const char *const tree_rows[5] = { "About Joshua Tree", "Sleep", "Restart", "Shut Down", "Log Out" };   /* 11.0.0: Sleep, as a Mac's */
static int tree_ry(int r) { return spot_ly + (r ? 37 + (r - 1) * SPOT_ROW : 6); }
int tree_bar_hit(void) {   /* the pointer is on the mark, physical px like the bar's own drawing */
    if (!text_ok || (int)mouse_y >= sg(MENUBAR_H) - 1) return 0;
    return (int)mouse_x < sg(44);   /* 26.21.0: the mark alone, its name is gone from the bar */
}
static void tree_paint(void) {
    int s = (int)window_scale(), w = tree_cw * s, h = tree_ch * s, x = spot_lx * s, y = spot_ly * s;
    cur_hide();
    tree_under(0);
    if (tree_dlg == 3) {   /* 9.3.0, Software Update (docs/brand/v10/update.webp): the mark, the version, what is new, one button */
        gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, SPOT_W, UPD_H, 0x00faf8f4, 12);
        menu_mark_paint((spot_lx + SPOT_W / 2) * s, (spot_ly + 40) * s, 48 * s, 0x001C1C1E);
        char t[40] = "Joshua Tree "; { unsigned k = 12; for (const char *p = upd_ver; *p && k < 39; p++) t[k++] = *p; t[k] = 0; }
        gui_icon_text(t, spot_lx + (SPOT_W - gui_icon_text_w(t, 1, s)) / 2, spot_ly + 74, 1, s, 0x001C1C1E);
        char l1[96], l2[96]; unsigned cut = 0, n = 0;   /* what is new, in two lines at a space */
        while (upd_news[n]) n++;
        for (unsigned i = 0; i < n; i++) if (upd_news[i] == ' ') { char b[96]; for (unsigned j = 0; j < i; j++) b[j] = upd_news[j]; b[i] = 0; if (gui_text_width(b) <= SPOT_W - 24) cut = i; }
        if (gui_text_width(upd_news) <= SPOT_W - 24 || !cut) cut = n;
        for (unsigned j = 0; j < cut; j++) l1[j] = upd_news[j]; l1[cut] = 0;
        { unsigned k = 0; for (unsigned j = cut < n ? cut + 1 : n; j < n; j++) l2[k++] = upd_news[j]; l2[k] = 0;
          while (k && gui_text_width(l2) > SPOT_W - 24) { do k--; while (k && ((unsigned char)l2[k] & 0xC0) == 0x80); l2[k] = 0; } }   /* whole UTF-8 characters */   /* 10.0.0 audit: the second line never runs off the card */
        about_center(l1, spot_ly + 104, 0x0075726E); about_center(l2, spot_ly + 122, 0x0075726E);
        gui_rounded_rect_on_wallpaper(upd_cancel_x(), upd_btn_y(), UPD_CW, 32, 0x00E6E1D9, 16);
        gui_text("Cancel", upd_cancel_x() + (UPD_CW - gui_text_width("Cancel")) / 2, upd_btn_y() + 8, 0x001C1C1E);
        gui_rounded_rect_on_wallpaper(upd_btn_x(), upd_btn_y(), UPD_BW, 32, ui_accent, 16);
        gui_text("Update and Restart", upd_btn_x() + (UPD_BW - gui_text_width("Update and Restart")) / 2, upd_btn_y() + 8, 0x00FFFFFF);
        about_center("If it does not start, the Pi goes back", spot_ly + 196, 0x0075726E);
        about_center("to the version that worked.", spot_ly + 214, 0x0075726E);
    } else if (tree_dlg) {
        const char *t = tree_dlg == 1 ? "Shut down now?" : "Restart now?", *go = tree_dlg == 1 ? "Shut Down" : "Restart";
        gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, DLG_W, DLG_H, 0x00faf8f4, 12);
        menu_mark_paint((spot_lx + DLG_W / 2) * s, (spot_ly + 36) * s, 44 * s, 0x001C1C1E);
        gui_icon_text(t, spot_lx + (DLG_W - gui_icon_text_w(t, 0, s)) / 2, spot_ly + 66, 0, s, 0x001C1C1E);
        const char *w = "Unsaved conversations will be lost.";
        gui_text(w, spot_lx + (DLG_W - gui_text_width(w)) / 2, spot_ly + 94, 0x0075726E);
        int by = dlg_btn_y(), bw = dlg_btn_w(), cx = spot_lx + 16, gx = cx + bw + 16;
        gui_rounded_rect_on_wallpaper(cx, by, bw, 28, 0x00E6E1D9, 14);
        gui_text("Cancel", cx + (bw - gui_text_width("Cancel")) / 2, by + 6, 0x001C1C1E);
        gui_rounded_rect_on_wallpaper(gx, by, bw, 28, ui_accent, 14);
        gui_text(go, gx + (bw - gui_text_width(go)) / 2, by + 6, 0x00FFFFFF);
    } else if (tree_about) {   /* 7.6.0: a small window in the middle of the screen, as a Mac's About This Mac: the mark, the name, the version */
        gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, ABOUT_W, ABOUT_H, 0x00faf8f4, 12);
        gui_fill_circle(spot_lx + 18, spot_ly + 16, 6, 0x00FF5F57, 0x00faf8f4);   /* the red dot: a click anywhere closes it */
        menu_mark_paint((spot_lx + ABOUT_W / 2) * s, (spot_ly + 64) * s, 72 * s, 0x001C1C1E);
        const char *name = "Joshua Tree";
        gui_icon_text(name, spot_lx + (ABOUT_W - gui_icon_text_w(name, 1, s)) / 2, spot_ly + 108, 1, s, 0x001C1C1E);
        about_center("Version " JT_VERSION, spot_ly + 140, 0x0075726E);
#ifdef PI_BUILD
        about_center("Raspberry Pi 4", spot_ly + 168, 0x001C1C1E);
#else
        about_center("QEMU virt (arm64)", spot_ly + 168, 0x001C1C1E);
#endif
        about_center("Made by Joshua, from scratch.", spot_ly + 196, 0x0075726E);
    } else {
        gui_rounded_rect_on_wallpaper(spot_lx, spot_ly, TREE_W, TREE_H - 3, 0x00faf8f4, 10);
        gui_hairline_h(spot_lx + 10, spot_ly + 31, TREE_W - 20, 0x00DDD8CE);
        for (int r = 0; r < 5; r++) {
            int ry = tree_ry(r), on = r == tree_sel;
            if (on) window_rect(spot_lx + 8, ry, TREE_W - 16, SPOT_ROW - 2, ui_accent);
            gui_text(tree_rows[r], spot_lx + 22, ry + 2, on ? 0x00FFFFFF : 0x001C1C1E);
        }
    }
    fb_flush(x, y, w, h);
    cur_show();
    con_quiet = 1;
    if (tree_dlg == 3) { uart_puts("software update: "); uart_puts(upd_ver); uart_putc('\n'); }
    else if (tree_dlg) uart_puts(tree_dlg == 1 ? "power dialog: shut down\n" : "power dialog: restart\n");
    else { uart_puts(tree_about ? "treemenu: about\n" : "treemenu: row "); if (!tree_about) { uart_dec((unsigned)tree_sel); uart_putc('\n'); } }
}
void tree_open(void) {
    if (spot_live || !fb) return;
    int s = (int)window_scale(), w = SPOT_W * s, h = spot_hmax() * s;   /* the buffer Spotlight sizes; the tree's card is smaller */
    spot_lx = 8; spot_ly = sg(MENUBAR_H) / s + 2;
    if (!spot_under) spot_under = kmalloc((unsigned)(w * h) * 4);
    if (!spot_under) { uart_puts("oom treemenu\n"); return; }
    tree_cw = TREE_W; tree_ch = TREE_H;
    cur_hide();
    tree_under(1);
    spot_live = spot_tree = 1; tree_sel = 0; tree_about = 0; tree_dlg = 0;
    con_quiet = 1; uart_puts("treemenu open\n");
    tree_paint();
}
void power_dialog(int off) {   /* power.h's power_ask: the card in the middle of the screen */
    if (!fb) return;
    int s = (int)window_scale(), w = SPOT_W * s, h = spot_hmax() * s;   /* the buffer Spotlight sizes; DLG_W by DLG_H fits it */
    if (spot_live) spot_close();
    if (!spot_under) spot_under = kmalloc((unsigned)(w * h) * 4);
    if (!spot_under) { uart_puts("oom power dialog\n"); return; }
    tree_cw = DLG_W; tree_ch = DLG_H;
    spot_lx = ((int)fb_w / s - DLG_W) / 2; spot_ly = ((int)fb_h / s - DLG_H) / 2 - 20;
    cur_hide();
    tree_under(1);
    spot_live = spot_tree = 1; tree_about = 0; tree_dlg = off ? 1 : 2;
    tree_paint();
}
void update_dialog(const char *ver, const char *news) {   /* update.c's update_check: a newer version is out */
    if (!fb || !text_ok) return;
    int s = (int)window_scale(), w = SPOT_W * s, h = spot_hmax() * s;   /* the buffer Spotlight sizes; SPOT_W by UPD_H fits it */
    unsigned i = 0; for (; ver[i] && i + 1 < sizeof upd_ver; i++) upd_ver[i] = ver[i]; upd_ver[i] = 0;
    for (i = 0; news[i] && i + 1 < sizeof upd_news; i++) upd_news[i] = news[i]; upd_news[i] = 0;
    if (spot_live) spot_close();
    if (!spot_under) spot_under = kmalloc((unsigned)(w * h) * 4);
    if (!spot_under) { uart_puts("oom software update\n"); return; }
    tree_cw = SPOT_W; tree_ch = UPD_H;
    spot_lx = ((int)fb_w / s - SPOT_W) / 2; spot_ly = ((int)fb_h / s - UPD_H) / 2 - 20;
    cur_hide();
    tree_under(1);
    spot_live = spot_tree = 1; tree_about = 0; tree_dlg = 3;
    tree_paint();
}
int sudo_may_write(void);   /* sudo.c */
static void update_go(void) {   /* the button is a signed-in admin's, as `sudo update install` is in the Terminal */
    spot_close(); tree_dlg = 0;
    update_ask(1);
    if (update_phase() != UP_OUT || sudo_may_write()) settings_open(0);   /* SET_ABOUT. 26.18.0: its page shows the download */
}
void power_dialog_close(void) { if (power_dialog_up()) spot_close(); tree_dlg = 0; }
/* Log Out closes every window; with no accounts it says so on the menu bar, with accounts the login screen (login_ui.h) comes back. */
void tree_close_all(void) {
    power_pending = 0; if (dock_sel >= 0) dock_select(-1);
    calc_close(); brick_close(); clock_close(); browser_close(); app_kill("logged out"); console_close();
}
void logout_request(void);   /* login_ui.h */
static void tree_logout(void) {
    con_quiet = 1; uart_puts("treemenu: logout\n");
    if (accounts_count()) { logout_request(); return; }   /* 4.9.0: with accounts the main loop closes everything and shows the login screen */
    tree_close_all();
    menubar_notify("Logged out");
}
static void tree_pick(int r) {
    if (r == 0) {   /* the menu goes, About comes up in the middle of the screen (spot_under holds SPOT_W by spot_hmax: it fits) */
        int s = (int)window_scale();
        cur_hide(); tree_under(0);
        tree_cw = ABOUT_W; tree_ch = ABOUT_H;
        spot_lx = ((int)fb_w / s - ABOUT_W) / 2; spot_ly = ((int)fb_h / s - ABOUT_H) / 2 - 20;
        tree_under(1);
        tree_about = 1; tree_paint(); return;
    }
    spot_close();
    con_quiet = 1; uart_puts(r == 1 ? "treemenu: sleep\n" : r == 2 ? "treemenu: restart\n" : r == 3 ? "treemenu: shutdown\n" : "");
#ifdef PI_BUILD
    if (r == 1) screen_sleep_soon();
#else
    if (r == 1) uart_puts("sleep: this build has no display power\n");
#endif
    else if (r == 2) power_ask(0); else if (r == 3) power_ask(1); else tree_logout();
}
void tree_key(unsigned code) {
    if (tree_dlg == 3) { if (code == 28 || code == 96) update_go(); else if (code == 1) { spot_close(); tree_dlg = 0; } return; }   /* Software Update: Return updates, Esc closes */
    if (tree_about || code == 1) { spot_close(); return; }   /* About closes on any key; Esc closes the menu */
    if (code == 103) { tree_sel = (tree_sel + 4) % 5; tree_paint(); }
    else if (code == 108) { tree_sel = (tree_sel + 1) % 5; tree_paint(); }
    else if (code == 28 || code == 96) tree_pick(tree_sel);
}
void tree_click(int lx, int ly) {
    if (tree_dlg == 3) {   /* Update and Restart; Cancel or a tap off the card closes it (a touch screen has no Esc) */
        if (in_box(lx, ly, upd_btn_x(), upd_btn_y(), UPD_BW, 32)) update_go();
        else if (in_box(lx, ly, upd_cancel_x(), upd_btn_y(), UPD_CW, 32) || !in_box(lx, ly, spot_lx, spot_ly, SPOT_W, UPD_H)) { spot_close(); tree_dlg = 0; uart_puts("software update: closed\n"); }
        return;
    }
    if (tree_dlg) {   /* the power dialog: Cancel or the action; anywhere else it stays, as a Mac's does */
        int by = dlg_btn_y(), bw = dlg_btn_w(), cx = spot_lx + 16, gx = cx + bw + 16;
        if (in_box(lx, ly, cx, by, bw, 28)) power_key(1);
        else if (in_box(lx, ly, gx, by, bw, 28)) power_key(28);
        return;
    }
    if (tree_about || !in_box(lx, ly, spot_lx, spot_ly, TREE_W, TREE_H - 3)) { spot_close(); return; }   /* outside the card, or any click on About, dismisses */
    for (int r = 0; r < 5; r++) if (in_box(lx, ly, spot_lx + 8, tree_ry(r), TREE_W - 16, SPOT_ROW)) { tree_sel = r; tree_pick(r); return; }
}
void tree_hover(int lx, int ly) {
    if (tree_about || tree_dlg) return;
    for (int r = 0; r < 5; r++) if (in_box(lx, ly, spot_lx + 8, tree_ry(r), TREE_W - 16, SPOT_ROW) && r != tree_sel) { tree_sel = r; tree_paint(); return; }
}
void tui_log(const char *s) { con_quiet = 1; uart_puts(s); }   /* ask.c: the chat view's "tui| ..." lines, UART only (one line, newline included) */
int volume_key(unsigned code);   /* cmd.c: F11 and F12, Volume Down, Up and Mute */
unsigned browser_tabs(unsigned *front);   /* browser.c */
int ui_key(unsigned code) {   /* a key down, before any pane sees it: 1 if the desktop took it */
    int chord = ctrl_held || gui_held || alt_held;
    if (power_key(code)) return 1;
    if (gui_held && ctrl_held && code == 33) { full_toggle(); return 1; }   /* 30.22.0: Ctrl+Cmd+F, as on a Mac: the front app takes the whole screen, or gives it back */
    if (volume_key(code)) return 1;   /* before Spotlight and every pane, like the Spotlight shortcut */
    if (browser_live && ((gui_held && code == 17) || (ctrl_held && !gui_held && code == 15))) { unsigned f; if (browser_tabs(&f) > 1) return browser_key(code); }   /* 6.16.0: Cmd+W and Ctrl+Tab are Blackcomb's while it has more than one tab */
    if (gui_held && (code == 17 || code == 16)) return front_close();   /* Cmd+W closes the front window, Cmd+Q quits the front app: every window here is one app's, so both end it */
    if ((gui_held || ctrl_held) && code == 15) return app_cycle();
    if (ctrl_held && !gui_held && code == 103 && !(spot_live && mc_mode)) { spot_close(); mc_open(); return 1; }   /* 11.2.0: Mission Control, Ctrl+Up */
    if (ctrl_held && !gui_held && (code == 105 || code == 106) && !spot_live) return space_step(code == 106 ? 1 : -1);   /* 11.1.0: Spaces, Ctrl+Left and Ctrl+Right */   /* Cmd+Tab, or Ctrl+Tab on a keyboard with no Cmd */
    if (gui_held && code == 63) { reader_set(!reader_on); return 1; }
    if (gui_held && code == 64 && reader_on) { void reader_read(void); reader_read(); return 1; }   /* 40.1.0: Cmd+F6, the window read out */   /* 10.0.0: Cmd+F5, the screen reader, as on a Mac */
    if (code == 59 || (gui_held && code == 57)) { if (spot_live) spot_close(); else spot_open(); return 1; }   /* F1 or Cmd+Space toggle, like a Mac; Ctrl/Alt+Space and a bare Space do nothing (Joshua, 2026-10-11, on the board) */
    if (code == 68 || (ctrl_held && alt_held && code == 20)) { int was = spot_live && spot_tree; spot_close(); if (!was) tree_open(); return 1; }   /* F10 or Ctrl+Option+T: the tree menu, for a board with no mouse; again closes it */
    if (code == 60 || (ctrl_held && code == 20)) { spot_close(); settings_close(); brick_close(); clock_close(); browser_close(); pane_open(&term_p); return 1; }   /* F2, Ctrl+T: the Terminal in front, an open Calculator behind it */
    if (spot_live) return spot_key(code);
    if (brick_live) return brick_key(code, 1);
    if (clock_live) return clock_key(code);
    if (settings_live) return settings_key(code);
    if (browser_live) return browser_key(code);
    if (calc_front || app_front) return 0;
    if (code == 61 && term_front()) {   /* F3: the other Terminal session; never move a running request. */
        unsigned next = term_index ^ 1;
        if (ask_select(next)) {
            term_index = next;
            pane_open(&term_p);
            uart_puts(next ? "terminal session 2\n" : "terminal session 1\n");
        }
        return 1;
    }
    if (term_front() && (ctrl_held || gui_held) && ask_edit(code)) return 1;   /* Cmd or Ctrl with C X V A on the input line */
    if (term_front()) { if (code == 1 && !ask_pending()) { console_open(); return 1; } return 0; }   /* Esc: the keys back to the desktop */
    if (!fb) return 0;
    if (code == 105 || code == 106) { dock_select(dock_sel < 0 ? (code == 106 ? 0 : dock_count - 1) : (dock_sel + (code == 106 ? 1 : dock_count - 1)) % dock_count); return 1; }
    if ((code == 28 || code == 96) && dock_sel >= 0) { int slot = dock_tiles[dock_sel]; dock_select(-1); dock_activate(slot); return 1; }
    if (code == 1) { if (dock_sel >= 0) dock_select(-1); return 1; }   /* Esc with nothing open does nothing */
    /* The bare desktop: no pane has the keys (the Console is logs only). A letter or digit opens Spotlight with it
       typed, so a keyboard whose F-keys or Cmd never arrive still gets in. Space, Enter and Tab alone do nothing. */
    if (chord) return 0;
    int ch = ask_char(code);
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) { spot_open(); if (spot_live) spot_key(code); return 1; }
    return 0;
}

/* The dev card's key debug line (KEY_DEBUG, set by JT_KEY_DEBUG=1 builds only): for 3 seconds after a key, the menu bar
   shows the last raw HID report in hex ("m" in front for a media interface) and the decoded key, so a real-board test
   shows exactly what the keyboard sends. The UART gets the same line ("keydbg: ..."). Release builds compile it out. */
#ifdef KEY_DEBUG
#define KD_X 180                      /* on the 960x540 grid: the menu bar's middle, clear of Spotlight and the status half */
#define KD_W 296
static char kd_hex[48], kd_name[32]; static int kd_dirty, kd_shown; static unsigned long kd_until; static unsigned *kd_under;
static unsigned long kd_ms(void) {
    unsigned long f, c; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    return c / ((f ? f : 54000000) / 1000);
}
void key_raw(const unsigned char *r, unsigned len, unsigned kind) {   /* xhci.c: every keyboard or media report */
    static unsigned prev; unsigned n = 0, set = 0;
    for (unsigned i = 0; i < len; i++) set += r[i] != 0;
    int release = set < prev || !set; prev = set;
    if (release) return;              /* fewer bytes set: a key let go; keep showing the press */
    if (kind == 3) { kd_hex[n++] = 'm'; kd_hex[n++] = ' '; }
    for (unsigned i = 0; i < len && n + 4 < sizeof kd_hex; i++) {
        kd_hex[n++] = "0123456789abcdef"[r[i] >> 4]; kd_hex[n++] = "0123456789abcdef"[r[i] & 15]; kd_hex[n++] = ' ';
    }
    kd_hex[n] = 0; kd_name[0] = 0; kd_dirty = 1;
}
static void kd_cat(const char *t) { unsigned n = 0; while (kd_name[n]) n++; while (*t && n + 1 < sizeof kd_name) kd_name[n++] = *t++; kd_name[n] = 0; }
void kd_key(unsigned code) {   /* a key down: its name, with the modifiers held */
    static const char *const fk[] = { "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10" };
    kd_name[0] = 0;
    if (ctrl_held && code != 29 && code != 97) kd_cat("Ctrl+");
    if (gui_held && code != 125 && code != 126) kd_cat("Cmd+");
    if (alt_held && code != 56 && code != 100) kd_cat("Alt+");
    int ch = ask_char(code); char one[2] = { (char)ch, 0 };
    kd_cat(code >= 59 && code <= 68 ? fk[code - 59] : code == 87 ? "F11" : code == 88 ? "F12" : code == 57 ? "Space" :
           code == 28 || code == 96 ? "Enter" : code == 1 ? "Esc" : code == 15 ? "Tab" : code == 14 ? "Backspace" :
           code == 29 || code == 97 ? "Ctrl" : code == 125 || code == 126 ? "Cmd" : code == 56 || code == 100 ? "Alt" :
           code == 42 || code == 54 ? "Shift" : code == 58 ? "Caps" : code == 103 ? "Up" : code == 108 ? "Down" : code == 105 ? "Left" :
           code == 106 ? "Right" : ch > ' ' && ch < 127 ? one : "?");
    if (kd_name[0] == '?') { kd_name[0] = 0; kd_cat("code "); char d[4] = { (char)('0' + code / 100 % 10), (char)('0' + code / 10 % 10), (char)('0' + code % 10), 0 }; kd_cat(d); }
    kd_dirty = 1;
}
void keydbg_tick(void) {   /* the poll loop: draw a new line, or take an old one down after 3 seconds */
    if (!fb) return;
    int x = sg(KD_X), w = sg(KD_W), h = sg(MENUBAR_H) - 1;
    if (kd_shown && !kd_dirty && kd_ms() > kd_until) {
        cur_hide();
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) fb[(unsigned)j * fb_pitch + (unsigned)(x + i)] = kd_under[j * w + i];
        fb_flush(x, 0, w, h);
        kd_shown = 0;
    }
    if (!kd_dirty) return;
    kd_dirty = 0;
    if (!kd_under) kd_under = kmalloc((unsigned)(w * h) * 4);
    if (!kd_under) return;
    cur_hide();
    if (!kd_shown) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) kd_under[j * w + i] = fb[(unsigned)j * fb_pitch + (unsigned)(x + i)];
    fb_rect(x, 0, w, h, 0x00141311);
    char line[96]; unsigned n = 0;
    for (const char *t = "key "; *t; ) line[n++] = *t++;
    for (const char *t = kd_hex; *t && n < 80; ) line[n++] = *t++;
    for (const char *t = kd_name; *t && n < 95; ) line[n++] = *t++;
    line[n] = 0;
    int s = (int)window_scale();
    gui_text(line, x / s + 6, (h / s - 13) / 2, 0x00faf8f4);
    fb_flush(x, 0, w, h);
    con_quiet = 1; uart_puts("keydbg: "); uart_puts(line); uart_putc('\n');
    kd_shown = 1; kd_until = kd_ms() + 3000;
}
#else
void key_raw(const unsigned char *r, unsigned len, unsigned kind) { (void)r; (void)len; (void)kind; }
void kd_key(unsigned code) { (void)code; }
void keydbg_tick(void) {}
#endif
#ifdef KEY_SELFTEST
/* keydbg-kernel8.elf only (arm64-keydbg-check.py): made-up HID reports through xhci.c's parser, since QEMU's usb-kbd
   never sends a report ID. Each step prints a marker, then the UART shows what the keys did. */
void hid_kbd(const unsigned char *r, unsigned len, unsigned char *p);
void hid_media(const unsigned char *r, unsigned len);
void key_selftest(void) {
    static unsigned char last[8];
    static const unsigned char id_ctrl_t[9] = { 2, 0x01, 0, 0x17 }, id_none[9] = { 2 }, id_esc[9] = { 2, 0, 0, 0x29 };   /* ID 2 reads as Shift if not skipped */
    static const unsigned char cmd_space[8] = { 0x08, 0, 0x2C }, ctrl_space[8] = { 0x01, 0, 0x2C }, space[8] = { 0, 0, 0x2C }, none[8] = { 0 }, esc[8] = { 0, 0, 0x29 };
    uart_puts("keytest: id9 ctrl+t\n"); hid_kbd(id_ctrl_t, 9, last); hid_kbd(id_none, 9, last);
    uart_puts("keytest: id9 esc\n"); hid_kbd(id_esc, 9, last); hid_kbd(id_none, 9, last);
    uart_puts("keytest: boot8 space\n"); hid_kbd(space, 8, last); hid_kbd(none, 8, last);                 /* a bare Space and Ctrl+Space must not open Spotlight */
    uart_puts("keytest: boot8 ctrl+space\n"); hid_kbd(ctrl_space, 8, last); hid_kbd(none, 8, last);
    uart_puts("keytest: boot8 cmd+space\n"); hid_kbd(cmd_space, 8, last); hid_kbd(none, 8, last);
    uart_puts("keytest: boot8 esc\n"); hid_kbd(esc, 8, last); hid_kbd(none, 8, last);
    static const unsigned char br_down[3] = { 3, 0x70, 0 }, br_up[3] = { 3, 0x6F, 0 };   /* a Mac-mode F1 and F2 */
    uart_puts("keytest: media f1\n"); hid_media(br_down, 3);
    uart_puts("keytest: media esc\n"); hid_kbd(esc, 8, last); hid_kbd(none, 8, last);
    uart_puts("keytest: media f2\n"); hid_media(br_up, 3);
    uart_puts("keytest: media esc2\n"); hid_kbd(esc, 8, last); hid_kbd(none, 8, last);
    static const unsigned char vol_dn[3] = { 3, 0xEA, 0 }, vol_up[3] = { 3, 0xE9, 0 }, vol_mute[3] = { 3, 0xE2, 0 };
    uart_puts("keytest: media vol down\n"); hid_media(vol_dn, 3);
    uart_puts("keytest: media vol up\n"); hid_media(vol_up, 3);
    uart_puts("keytest: media mute\n"); hid_media(vol_mute, 3);
    uart_puts("keytest: media unmute\n"); hid_media(vol_mute, 3);
    uart_puts("keytest: done\n");
}
#endif

unsigned long net_clock_utc(void);   /* ip.c: UTC seconds once the network has told us, 0 before */
#include "notice.h"
unsigned notice_now(void) {
    unsigned long f, c;
    __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    return (unsigned)(c / ((f ? f : 54000000) / 100));
}
struct menu_notice notice;
int notice_up(void) { return notice.text[0] != 0; }   /* boot.c: a notice is showing, so the loop keeps polling */
static unsigned *mb_save; static int mb_h, mb_x0;
int focus_on; static unsigned focus_held; static int focus_hit[2]; void focus_set(int on);   /* 13.7.0, below */
static int mb_hit[4][2];   /* the status icons' columns in physical pixels: power, sound, Wi-Fi, clock (menubar_wifi sets them) */
static int mb_wifi = -1;   /* the Wi-Fi state last shown (0 off, 1 working, 2 connected), so the clock can redraw alone each minute */
static int clock_minute = -1;
/* Vancouver stays UTC-7 from March 8, 2026. Earlier dates retain the seasonal rule. */
unsigned long civil_days(long y, unsigned m, unsigned d) {
    y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (unsigned long)(era * 146097 + (long)doe - 719468);
}
static void civil_from_days(unsigned long z, long *y, unsigned *m, unsigned *d) {
    z += 719468; unsigned long era = z / 146097; unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; long yy = (long)yoe + (long)era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1; *m = mp < 10 ? mp + 3 : mp - 9; *y = yy + (*m <= 2);
}
static unsigned long nth_sunday_utc(long y, unsigned mon, unsigned nth, unsigned hour) {   /* the nth Sunday of a month, at hour UTC */
    unsigned long d1 = civil_days(y, mon, 1); unsigned dow = (unsigned)((d1 + 4) % 7);   /* 1970-01-01 was a Thursday; 0 = Sunday */
    unsigned first = dow == 0 ? 1 : 1 + (7 - dow);
    return (civil_days(y, mon, first + (nth - 1) * 7)) * 86400UL + hour * 3600UL;
}
long clock_offset(unsigned long utc) {   /* Vancouver: 7 h behind UTC in daylight time, 8 h otherwise */
    long y; unsigned m, d; civil_from_days(utc / 86400, &y, &m, &d);
    int dst = utc >= civil_days(2026, 3, 8) * 86400UL + 10 * 3600UL
           || (utc >= nth_sunday_utc(y, 3, 2, 10) && utc < nth_sunday_utc(y, 11, 1, 9));
    return (dst ? 7 : 8) * 3600L;
}
void clock_local(unsigned long utc, unsigned *hh, unsigned *mm, unsigned *mon, unsigned *day) {
    long y;
    unsigned long loc = utc - (unsigned long)clock_offset(utc);
    civil_from_days(loc / 86400, &y, mon, day);
    clock_year = y;
    *hh = (unsigned)(loc % 86400) / 3600; *mm = (unsigned)(loc % 3600) / 60;
}
#include "clock_ui.h"
#include "brick_ui.h"
#include "browser_ui.h"
#include "glyphs.h"
#include "settings_ui.h"
/* The right end of the menu bar: the clock in 12-hour form, and left of it the Wi-Fi fan, no name. The fan, the speaker and the power
   symbol are all flat ink, the same 0x001C1C1E as the clock, in every state.
   Each arc is anti-aliased (4x4 samples a pixel, blended onto the bar), so it stays crisp at scale 1 and 2. Each call puts the
   saved bare bar back first, so old pixels never show through. */
#define WIFI_INK BAR_INK   /* 18.12.0: the theme's bar ink (theme.h); Light's is 0x001C1C1E */
static int mb_mic;
int bt_seeking(void);   /* bt.c */
static int mb_seek; static const char SEEK[] = "Looking for your mouse, move it";   /* 30.22.1 */
int reader_on;   /* 10.0.0: the screen reader, below menubar_notify */
static void menubar_again(void) {   /* 30.44.0: the bar as it is now. The arrow comes off only when it is over the bar, in one copy: it used to blink wherever it was */
    int over = cur_on && cursor_saved_y < MENUBAR_H;
    if (over) { fb_hold(); cur_hide(); }
    menubar_wifi(mb_wifi); cur_show();
    if (over) fb_release();
}
void menubar_mic(int on) {   /* ask.c: voice mode started or ended; the bar is redrawn with or without the mark */
    if (mb_mic == (on != 0)) return;
    mb_mic = on != 0;
    uart_puts(mb_mic ? "mic mark on\n" : "mic mark off\n");
    if (!fb || !text_ok) return;
    menubar_again();
}
#include "battery.h"
void menubar_wifi(int state) {
    mb_wifi = state;   /* kept even before the desktop exists (the boot splash), so its first paint shows the right fan */
    if (!fb || !text_ok || login_live || desk_full) return;   /* 30.22.0: or an app has the whole screen; the login screen is over the bar: wall_repaint draws it again when it goes */
    int W = (int)fb_w, H = (int)fb_h, mb = sg(MENUBAR_H);
    if (mb_save) for (int y = 0; y < mb_h; y++) for (int x = mb_x0; x < W; x++) fb[(unsigned)y * fb_pitch + (unsigned)x] = mb_save[y * (W - mb_x0) + (x - mb_x0)];
    char clkbuf[12] = "--:--"; const char *clk = clkbuf;   /* the clock slot: dashes until the network has told us the time */
    unsigned long u = net_clock_utc();
    if (u) {
        unsigned h, m, mo, dd; clock_local(u, &h, &m, &mo, &dd); unsigned h12 = h % 12 ? h % 12 : 12; unsigned n = 0;
        if (h12 >= 10) clkbuf[n++] = '1';
        clkbuf[n++] = (char)('0' + h12 % 10); clkbuf[n++] = ':'; clkbuf[n++] = (char)('0' + m / 10); clkbuf[n++] = (char)('0' + m % 10);
        clkbuf[n++] = ' '; clkbuf[n++] = h >= 12 ? 'P' : 'A'; clkbuf[n++] = 'M'; clkbuf[n] = 0;
        clock_minute = (int)(h * 60 + m);
    }
    int cx = W - sg(16) - text_width(2, clk, sg(120));
    text_draw(2, clk, cx, (mb + sg(8)) / 2, sg(120), fb_color(BAR_INK), fb, fb_pitch, W, H);
    int R = sg(11), th = sg(3) / 2 < 2 ? 2 : sg(3) / 2, dr = sg(3) / 2, ox = cx - sg(16) - R, oy = mb / 2 + sg(5);   /* the classic fan: a dot, then three arcs above it */
    unsigned ink = fb_color(WIFI_INK);   /* the clock's ink in every state, joined or not (3.19.1: no grey icons) */
    for (int y = -R - 1; y <= dr + 1; y++) for (int x = -R - 1; x <= R + 1; x++) {
        int hit = 0;
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {   /* a sample's offset from the dot's centre, in eighths of a pixel */
            int X = 8 * x + 2 * i - 3, Y = 8 * y + 2 * j - 3, d2 = X * X + Y * Y, in = d2 <= 64 * dr * dr;
            if (!in && Y < 0 && X <= -Y && -X <= -Y) for (int k = 1; k <= 3; k++) { int ro = 8 * sg(3 * k + 2) - 4, ri = ro - 8 * th; if (d2 <= ro * ro && d2 >= ri * ri) in = 1; }   /* 45 degrees either side of straight up */
            if (!state) { int s = X - Y - 4 * R, w = 4 * th; s *= s; if (s <= 2 * w * w) in = Y >= -8 * R && Y <= 8 * dr; else if (s <= 2 * (w + 8 * th) * (w + 8 * th)) in = 0; }   /* 30.0.2: off is struck through, with a gap each side */
            hit += in;
        }
        if (!hit) continue;
        unsigned *d = fb + (unsigned)(oy + y) * fb_pitch + (unsigned)(ox + x), o = 0;
        for (int b = 0; b <= 16; b += 8) o |= (((ink >> b & 0xFF) * (unsigned)hit + (*d >> b & 0xFF) * (16u - (unsigned)hit)) / 16) << b;
        *d = o;
    }
#ifdef WIFI_ICON_TEST   /* the wifiicon check's builds: where the fan is, for arm64-quietboot-check.py to look at its pixels */
    uart_puts("wifi icon "); uart_dec((unsigned)ox); uart_putc(','); uart_dec((unsigned)oy); uart_putc(','); uart_dec((unsigned)R); uart_putc('\n');
#endif
    /* 3.13.0: status icons left of the fan, a speaker (dim and without waves at volume 0) and, with a gauge, the battery. A click
       on any of them, the fan and the clock too, opens Settings at its section (menubar_click). 13.28.1 (#1215): no power
       symbol, as on a Mac: Sleep, Restart and Shut Down live in the tree menu at the left. */
    int isz = sg(16), sx = ox - R - sg(14) - isz, wx = sx - sg(12) - isz, iy = (mb - 1 - isz) / 2, vol = audio_volume();
    glyph_paint(GL_SOUND, vol == 0 ? 0 : vol <= 50 ? 1 : 2, sx, iy, isz, WIFI_INK);   /* ink at every volume: the waves say the level, not a grey */
    int lx = sx;   /* the left edge of the status icons: the mic and the reader's mark go left of it */
    if (bat_pct >= 0) {   /* 10.3.0: a battery left of the speaker, filled to the charge (terracotta at 20 and under), its percent to the left */
        int k = sg(1) > 1 ? sg(1) : 1, bw = isz - sg(3), bh = isz / 2, by = iy + (isz - bh) / 2;
        unsigned ink = fb_color(WIFI_INK);
        fb_rect(wx, by, bw, k, ink); fb_rect(wx, by + bh - k, bw, k, ink); fb_rect(wx, by, k, bh, ink); fb_rect(wx + bw - k, by, k, bh, ink);
        fb_rect(wx + bw, by + bh / 3, sg(2), bh - 2 * (bh / 3), ink);   /* the nub */
        int fw = (bw - 4 * k) * bat_pct / 100;
        if (fw > 0) fb_rect(wx + 2 * k, by + 2 * k, fw, bh - 4 * k, bat_pct <= 20 ? fb_color(0x00B5502C) : ink);
        char pc[6]; unsigned n = 0; if (bat_pct >= 100) pc[n++] = '1'; if (bat_pct >= 10) pc[n++] = (char)('0' + bat_pct / 10 % 10); pc[n++] = (char)('0' + bat_pct % 10); pc[n++] = '%'; pc[n] = 0;
        int tw = text_width(2, pc, sg(120));
        lx = wx - sg(6) - tw;
        text_draw(2, pc, lx, (mb + sg(8)) / 2, sg(120), fb_color(BAR_INK), fb, fb_pitch, W, H);
    }
    if (current_user[0]) {   /* 30.17.1, Joshua's board test: who is signed in sits at the right, left of the status icons as on a Mac, in the theme's ink (at the left in a fixed dark grey it was dark on dark) */
        unsigned ink = BAR_INK; int tw = text_width(2, current_user, sg(120));
        lx -= sg(16) + tw;
        text_draw(2, current_user, lx, (mb + sg(8)) / 2, sg(120), fb_color(ink), fb, fb_pitch, lx + tw, H);
        static int said_at; if (said_at != lx) { said_at = lx; con_quiet = 1; uart_puts("menubar name "); uart_dec((unsigned)lx); uart_putc('-'); uart_dec((unsigned)(lx + tw)); uart_puts(" ink "); uart_hex(ink); uart_putc('\n'); }
    }
    if (mb_mic) {   /* voice mode is listening (ask.c): an accent microphone left of the status icons, a capsule on a stem */
        int mx = lx - sg(12) - isz, cw = isz * 2 / 5, ch = isz * 3 / 5, cx0 = mx + (isz - cw) / 2;
        unsigned t = fb_color(ui_accent);
        fb_rect(cx0, iy, cw, ch, t);
        fb_rect(mx + isz / 2 - sg(1), iy + ch, sg(2), isz - ch - sg(2), t);
        fb_rect(cx0 - sg(1), iy + isz - sg(2), cw + sg(2), sg(2), t);
    }
    const char *say = notice.text[0] ? notice.text : mb_seek ? SEEK : "";   /* a notice first, then the mouse */
    if (reader_on && !say[0]) {   /* 10.0.0: the screen reader's mark, in words, left of the status icons */
        int rx = (mb_mic ? lx - sg(12) - isz : lx) - sg(16), tw = text_width(2, tr(S_READER_ON), sg(120));
        text_draw(2, tr(S_READER_ON), rx - tw, (mb + sg(8)) / 2, sg(120), fb_color(BAR_INK), fb, fb_pitch, rx, H);
    }
    focus_hit[0] = focus_hit[1] = 0;
    if (focus_on && !say[0]) {   /* 13.7.0: left of the reader's mark when both are up */
        int fx = (mb_mic ? lx - sg(12) - isz : lx) - sg(16) - (reader_on ? text_width(2, tr(S_READER_ON), sg(120)) + sg(12) : 0), tw = text_width(2, "Focus", sg(120));
        text_draw(2, "Focus", fx - tw, (mb + sg(8)) / 2, sg(120), fb_color(BAR_INK), fb, fb_pitch, fx, H);
        focus_hit[0] = fx - tw - sg(5); focus_hit[1] = fx + sg(5);
    }
    mb_hit[0][0] = bat_pct >= 0 ? wx - sg(5) : 0; mb_hit[0][1] = bat_pct >= 0 ? wx + isz + sg(5) : 0;   /* the battery, when there is one */
    mb_hit[1][0] = sx - sg(5); mb_hit[1][1] = sx + isz + sg(5);         /* sound */
    mb_hit[2][0] = ox - R - sg(5); mb_hit[2][1] = ox + R + sg(5);       /* Wi-Fi */
    mb_hit[3][0] = cx - sg(5); mb_hit[3][1] = W;                        /* the clock */
    {   static int said[4][2];   /* where the icons are, said when they move (the check clicks them; the clock's width changes with the minute) */
        int moved = 0;
        for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++) if (said[i][j] != mb_hit[i][j]) { said[i][j] = mb_hit[i][j]; moved = 1; }
        if (moved) {
            static const char *const nm[4] = { "battery", "sound", "wifi", "clock" };
            con_quiet = 1; uart_puts("menubar icons");
            for (int i = 0; i < 4; i++) { if (mb_hit[i][1] <= mb_hit[i][0]) continue; uart_putc(' '); uart_puts(nm[i]); uart_putc(' '); uart_dec((unsigned)mb_hit[i][0]); uart_putc('-'); uart_dec((unsigned)mb_hit[i][1]); }
            uart_putc('\n');
        }
    }
    int nx = mb_x0 + sg(12), nw = lx - sg(16) - nx;
    if (say[0] && nw > 0)
        text_draw(2, say, nx, (mb + sg(8)) / 2, sg(120), fb_color(BAR_INK), fb, fb_pitch, nx + nw, H);
    fb_flush(mb_x0, 0, W - mb_x0, mb);
}
int menubar_click(int x, int y) {
    static const int section[4] = { SET_DISPLAY, SET_SOUND, SET_ABOUT, SET_TIME };   /* the battery: Display, where dimming and the saver are */
    static const char *const name[4] = { "battery", "sound", "wifi", "clock" };
    if (!fb || y >= mb_h) return 0;
    if (focus_hit[1] > focus_hit[0] && x >= focus_hit[0] && x < focus_hit[1]) { focus_set(0); return 1; }
    for (int i = 0; i < 4; i++) if (mb_hit[i][1] > mb_hit[i][0] && x >= mb_hit[i][0] && x < mb_hit[i][1]) {
        con_quiet = 1; uart_puts("menubar click "); uart_puts(name[i]); uart_putc('\n');
        /* 13.9.3, Joshua's board test: the pointer sits on the menu bar, which the menu or Settings repaints under it, so the
           arrow went missing until it moved. Lift it first, put it back after. */
        void cur_hide(void); void cur_show(void);
        cur_hide();
        settings_open(section[i]);
        cur_show();
        return 1;
    }
    return 0;
}
int limits_hour(void) {   /* 12.0, limits.c: the local hour, -1 while the network has not told us the time */
#ifdef LIMITS_FAKE_HOUR
    return LIMITS_FAKE_HOUR;   /* the parental controls check's build: a fixed hour, so the hours rule can be seen without a network */
#else
    unsigned long u = net_clock_utc(); if (!u) return -1;
    unsigned h, m, mo, dd; clock_local(u, &h, &m, &mo, &dd); return (int)h;
#endif
}
/* 13.7.0: Focus. While it is on, a notice from an app is counted and not shown; the word Focus sits in the menu bar, and clicking it
   turns Focus off. Turning it off says how many were held. ponytail: forgotten at restart, a line in SETTINGS.TXT if that matters. */
void menubar_notify(const char *message);
void menubar_app_notice(const char *m) {
    con_quiet = 1; uart_puts(focus_on ? "notice held: " : "notice app: "); uart_puts(m); uart_putc('\n');
    if (focus_on) { focus_held++; return; }
    menubar_notify(m);
}
void focus_set(int on) {
    if (on == focus_on) return;
    focus_on = on;
    con_quiet = 1; uart_puts(on ? "focus: on\n" : "focus: off\n");
    if (!on && focus_held) {
        char t[32]; unsigned n = 0, v = focus_held; focus_held = 0;
        char d[10]; unsigned k = 0; do d[k++] = (char)('0' + v % 10); while (v /= 10); while (k) t[n++] = d[--k];
        for (const char *s = " held during Focus"; *s; s++) t[n++] = *s;
        t[n] = 0;
        menubar_notify(t);
    } else if (fb) { menubar_again(); }
}
void menubar_notify(const char *message) {
    notice_set(&notice, message, notice_now());
    if (login_live) { uart_puts("notice: "); uart_puts(notice.text); uart_putc('\n'); return; }
    menubar_again();
    if (settings_live && !spot_live) set_paint();   /* the volume keys come through here: the Sound page shows the new level */
    uart_puts("notice: "); uart_puts(notice.text); uart_putc('\n');
}
/* 10.0.0, the screen reader (Cmd+F5, or `reader on` in the Terminal). Each arrow along the dock puts "Notes, app, 5 of 12.
   Press Return to open." in the caption above it (dock_hover) and on the UART; once the focus has rested READER_REST, her
   voice reads it through the speech service (ask.c reader_say), so a run of arrows speaks only the last. No service: the
   caption is all there is. */
int sd_ready(void); int sd_write(const char *name, const void *data, unsigned len); int sd_enter_jt(int make);
int fat_read_file(const char *name, void *buf, unsigned bufsize); void fat_cwd_set(unsigned cluster);
#define READER_REST 60   /* ticks at 100 Hz: 600 ms */
static int reader_slot = -1;
static unsigned reader_at;
unsigned ticks(void);   /* clock.c, 100 Hz */
static unsigned rd_put(char *b, unsigned n, const char *s) { while (*s && n < 190) b[n++] = *s++; b[n] = 0; return n; }
static unsigned rd_num(char *b, unsigned n, int v) { if (v >= 10) b[n++] = (char)('0' + v / 10); b[n++] = (char)('0' + v % 10); b[n] = 0; return n; }
_Static_assert(S_SEC0 == GUI_ICON_COUNT, "lang.h: one dock name per dock slot, then the Settings sections");
static const char *rd_line(int tile, const char *(*w)(int)) {   /* w: tr to draw, tr_say to speak (Hindi's source row) */
    static char b[192];   /* 9.2.0: in the picked language (lang.c), UTF-8 */
    int slot = dock_tiles[tile], id = dock_tile_str(tile);   /* 15.11.1: Photos, Music and Movies in the picked language too; Blackcomb is a name */
    unsigned n = rd_put(b, 0, id >= 0 ? w(id) : spot_name(slot));
    if (slot != GUI_ICON_COUNT - 1) { n = rd_put(b, n, ", "); n = rd_put(b, n, w(S_APP)); }
    n = rd_put(b, n, ", "); n = rd_num(b, n, tile + 1); n = rd_put(b, n, " "); n = rd_put(b, n, w(S_OF)); n = rd_put(b, n, " "); n = rd_num(b, n, dock_count);
    n = rd_put(b, n, ". "); rd_put(b, n, w(S_RETURN));
    return b;
}
const char *reader_line(int slot) { return rd_line(slot, tr); }
const char *reader_tile_say(int tile) { return rd_line(tile, tr_say); }   /* ask.c, ahead_poll: the words as spoken */
void reader_set(int on) {
    reader_on = on != 0; reader_slot = -1;
    uart_puts(reader_on ? "reader on\n" : "reader off\n");
    reader_say(tr_say(reader_on ? S_READER_ON : S_READER_OFF));   /* 10.0.0 audit: the change is heard, not only drawn */
    if (sd_ready() && sd_write("READER.TXT", reader_on ? "1" : "0", 1) != 1) uart_puts("reader: not saved\n");   /* and kept */
    if (!fb || !text_ok || login_live) return;
    if ((dock_band || dock_under) && hover_slot >= 0) dock_hover(hover_slot);   /* the label under the focus, in its other form */
    menubar_again();
}
void reader_focus(int slot) {   /* keys.c dock_select: the arrows moved the dock's focus */
    if (!reader_on || slot < 0) return;
    con_quiet = 1; uart_puts("reader: "); uart_puts(reader_line(slot)); uart_putc('\n');
    reader_slot = slot; reader_at = ticks();
}
const char *app_front_title(void);   /* samsee.h */
/* 30.67.0: and the window that comes to the front is named, however it got there. With only the dock read, a person who
   cannot see had no way to tell that anything opened, or that it was the thing they asked for. */
static void reader_window(void) {
    static char last[16];
    char t[16] = "";
    const char *k = settings_live ? "Settings" : brick_live ? "Brick" : clock_live ? "Clock" : browser_live ? "Blackcomb" : calc_front ? "Calculator" : 0;
    const char *a = app_front_title();
    if (a) k = a;
    if (k) rd_put(t, 0, k);
    unsigned i = 0;
    while (t[i] && t[i] == last[i]) i++;
    if (t[i] == last[i]) return;
    for (i = 0; i < sizeof t; i++) last[i] = t[i];
    if (!reader_on || !t[0]) return;
    con_quiet = 1; uart_puts("reader window "); uart_puts(t); uart_putc('\n');
    reader_say(t);
}
void reader_tick(void) {   /* the poll loop: speak the focus once it has rested */
    reader_window();
    if (reader_slot < 0 || ticks() - reader_at < READER_REST) return;
    int s = reader_slot; reader_slot = -1;
    if (s != dock_sel) return;   /* Return opened it, or Esc let go: nothing to say */
    con_quiet = 1; uart_puts("reader speak "); uart_puts(dock_tile_name(s)); uart_putc('\n');
    reader_say(rd_line(s, tr_say));
}
void reader_load(void) {   /* boot.c, after sd_mount: JT/READER.TXT, 1 when it was left on */
    char c = 0;
    if (!sd_ready() || !sd_enter_jt(0)) return;
    if (fat_read_file("READER.TXT", &c, 1) == 1 && c == '1') { reader_on = 1; uart_puts("reader loaded on\n"); }
    fat_cwd_set(0);
}
static void cal_tick(void) {   /* the day has changed (or the clock just arrived): the Calendar tile again, the hover band's copy with it */
    if (!fb || login_live || dock_mag_on() || cal_today() == cal_shown) return;
    if (dock_under) { cal_shown = cal_today(); dock_band_touch(); uart_puts("calendar tile redrawn\n"); return; }
    int s = (int)window_scale(), h = hover_slot, top = dock_band_y(), rows = (int)fb_h - top;
    if (dock_band) dock_hover(-1);   /* the plain band back first, so the copy below holds no label */
    cur_hide();
    dock_tile(5, 0);   /* tile 5, Calendar (15.11.0, macOS's order) */
    fb_flush(gui_slot_x(5) * s, gui_dock_y0() * s, DOCK_ICON * s + s, (DOCK_PAD + DOCK_ICON) * s + s);
    if (dock_band) for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) dock_band[i] = fb[(unsigned)top * fb_pitch + i];
    cur_show();
    if (h >= 0) dock_hover(h);
    uart_puts("calendar tile redrawn\n");
}
void battery_tick(void) {   /* 10.3.0: the gauge, now and then once a minute; the bar is redrawn when the percent moves */
#ifdef PI_BUILD
    static unsigned next; static int said;
    unsigned now = notice_now();
    if (said && (int)(now - next) < 0) return;
    next = now + 6000;
    int mv = 0, p = bat_read(&mv);
    if (said && p == bat_pct) return;
    bat_pct = p; bat_mv = mv; said = 1;
    con_quiet = 1;
    if (p < 0) uart_puts("battery: none\n");
    else { uart_puts("battery: "); uart_dec((unsigned)p); uart_puts(" percent, "); uart_dec((unsigned)mv); uart_puts(" mV\n"); }
    if (fb && text_ok && !splash_on) { menubar_again(); }   /* at boot the splash is up: fb_desktop paints it later */
#endif
}
/* 16.2.0: timers, set by asking Samantha (samlocal.h). They count ticks, not the wall clock, so they need no network; a restart
   forgets them. One that is up says so in the menu bar and chimes three times, two seconds apart. */
static struct { unsigned at; int on, rings; char label[48]; } timers[4];
int timer_set(unsigned secs, const char *label, unsigned n) {
    for (unsigned i = 0; i < 4; i++) if (!timers[i].on) {
        unsigned k = 0;
        for (; k < n && k < sizeof timers[i].label - 1; k++) timers[i].label[k] = label[k];
        timers[i].label[k] = 0; timers[i].on = 1; timers[i].rings = 0; timers[i].at = notice_now() + secs * 100;
        return 1;
    }
    return 0;
}
unsigned timer_left(void) {   /* seconds, of the next one with no label ("remind me in" has one); 0: none */
    unsigned best = 0;
    for (unsigned i = 0; i < 4; i++) if (timers[i].on && !timers[i].rings && !timers[i].label[0]) {
        int d = (int)(timers[i].at - notice_now()); unsigned s = d > 0 ? ((unsigned)d + 99) / 100 : 1;
        if (!best || s < best) best = s;
    }
    return best;
}
int timer_stop(void) {   /* every timer, and a reminder only while it is ringing */
    int n = 0;
    for (unsigned i = 0; i < 4; i++) if (timers[i].on && (!timers[i].label[0] || timers[i].rings)) { timers[i].on = 0; n++; }
    return n;
}
static void timer_tick(void) {
    for (unsigned i = 0; i < 4; i++) {
        if (!timers[i].on || (int)(notice_now() - timers[i].at) < 0) continue;
        menubar_notify(timers[i].label[0] ? timers[i].label : "Time is up");   /* again with each chime, so it stays up eight seconds */
        unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f));
        if (f == 54000000UL && !audio_busy()) audio_chime();   /* the board only, as power.h */
        if (++timers[i].rings == 3) timers[i].on = 0; else timers[i].at = notice_now() + 200;
    }
}
void menubar_tick(void) {   /* the poll loop calls this; it redraws only when the minute has changed */
    battery_tick();
    if (notice_expire(&notice, notice_now())) {
        menubar_again();
        uart_puts("notice cleared\n");
    }
    if (mb_seek != bt_seeking()) {
        mb_seek = !mb_seek; menubar_again();
        uart_puts(mb_seek ? "menubar: looking for the mouse\n" : "menubar: the mouse line is gone\n");
    }
    timer_tick();
    cal_tick();
    clock_tick();
    bp_tick();   /* 7.8.0: Settings' Bluetooth page follows the radio */
    if (settings_live && !spot_live && set_sec == SET_TIME && cal_utc() / 60 != (unsigned long)set_minute) set_paint();   /* the Date and Time page follows the minute */
    unsigned long u = net_clock_utc();
    if (!u || mb_wifi < 0) return;
    unsigned h, m, mo, dd; clock_local(u, &h, &m, &mo, &dd);
    if ((int)(h * 60 + m) != clock_minute) {
        menubar_wifi(mb_wifi);
        int wall_poster_tick(void);
        if (wall_poster_tick()) { desktop_wall_changed(); uart_puts("wall: poster turns\n"); }   /* 18.2.0: day to night and back */
        int settings_theme_tick(void);
        if (settings_theme_tick()) { desktop_wall_changed(); uart_puts("theme: auto turns\n"); }   /* 18.13.0: Auto, Dark at night */
    }
}
/* The Pi's boot splash (QUIET_BOOT): from the first frame a solid light grey screen with the crisp tree mark centred and a thin
   grey line under it, one sixth longer as each stage of boot finishes (fb, sd, wifi, clock, bt, desktop). Nothing else is drawn,
   not the desktop, not the Console, until splash_finish: Wi-Fi joined or given up, the clock synced or given up, Bluetooth
   up or given up. Then fb_desktop paints the desktop once. The UART says `splash step N name` and `boot done`. */
#ifdef QUIET_BOOT
static int splash_pm;   /* the bar's fill, in thousandths of the track */
static void splash_wait_ms(unsigned ms) {
    unsigned long f, c, end; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    end = c + (f ? f : 54000000) / 1000 * ms;
    do __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c)); while (c < end);
}
static void splash_draw(int pm) {   /* 3.9.8: the fill is any width, not one of six */
    int W = (int)fb_w, H = (int)fb_h, bw = sg(140), bh = sg(4) > 2 ? sg(4) : 2, bx = (W - bw) / 2, by = H / 2 + sg(62);
    splash_pm = pm;
    fb_rect(bx, by, bw, bh, 0x00C8C8CC);              /* the track, a calm darker grey */
    fb_rect(bx, by, bw * pm / 1000, bh, 0x00636366);  /* the part of boot done, mid grey */
    fb_flush(bx, by, bw, bh);
}
static void splash_ease(int to) {   /* glide to a new fill in small frames, so the bar never jumps a third */
    int from = splash_pm;
    for (int i = 1; i <= 12; i++) {
        splash_draw(from + (to - from) * i / 12);   /* linear on purpose: progress glides evenly; lib/ease.h is for motion */
        uart_puts("splash bar "); uart_dec((unsigned)splash_pm); uart_putc('\n');
        splash_wait_ms(10);
    }
}
void splash_creep(void) {   /* inside a long wait (the radio loading): move toward the next stage as time passes, never past it */
    static unsigned long t0;
    unsigned long f, c; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    if (!splash_on) return;
    if (!t0) t0 = c;
    unsigned long ms = (c - t0) / ((f ? f : 54000000) / 1000);
    int pm = 667 + (int)(166 * ms / (ms + 6000));
    if (pm >= splash_pm + 4) splash_draw(pm);
}
void splash_step(int n, const char *name) {
    if (!splash_on) return;
    splash_ease(1000 * n / 6);
    uart_puts("splash step "); uart_dec((unsigned)n); uart_putc(' '); uart_puts(name); uart_putc('\n');
#ifdef SPLASH_STEP_MS   /* the splash checks: hold each step so a screendump can catch it */
    splash_wait_ms(SPLASH_STEP_MS);
#endif
}
static void splash_begin(void) {
    int W = (int)fb_w, H = (int)fb_h;
    fb_rect(0, 0, W, H, 0x00E5E5E7);
    fb_flush(0, 0, W, H);
    splash_mark(W / 2, H / 2 - sg(24), sg(100), 0x00E5E5E7);   /* 8.0: the flat glyph, Apple-sized, over the bar */
    splash_on = 1;
    uart_puts("splash up\n");
    splash_step(1, "fb");
}
#endif
int desktop_up;   /* fb_desktop has painted the desktop once: a wallpaper change may repaint it */
static int text_early;         /* the deferred boot started the text engine for the login card */
int desktop_deferred;   /* 4.10.0, the Pi's quiet boot: an account is on the card, so the login card goes up first and login_done paints the desktop */
static void menubar_base(void) {   /* the bar over bare wallpaper: glass, the wallpaper with white mixed in, per pixel, closed by a one pixel rule */
    int W = (int)fb_w, mb = sg(MENUBAR_H);
    int a = settings_glass_alpha();   /* 11.3.0, Settings' Glass: a/256 glass; Standard's 128 is the old half and half */
    for (int y = 0; y < mb - 1; y++) for (int x = 0; x < W; x++) {   /* 18.12.0: the theme's glass, theme.h; Light's is white, as before */
        unsigned *p = &fb[(unsigned)y * fb_pitch + (unsigned)x];
        *p = theme_bar_px(ui_theme, *p, a);
    }
    fb_rect(0, mb - 1, W, 1, BAR_RULE);
}
static void menubar_keep(void) {   /* the bare right half of the bar, kept for menubar_wifi's redraws */
    int W = (int)fb_w;
    if (mb_save) for (int y = 0; y < mb_h; y++) for (int x = mb_x0; x < W; x++) mb_save[y * (W - mb_x0) + (x - mb_x0)] = fb[(unsigned)y * fb_pitch + (unsigned)x];
}
static void desktop_chrome(void) {   /* the mark, the status icons and the quiet line above the dock */
    int W = (int)fb_w, H = (int)fb_h, mb = sg(MENUBAR_H);
    if (text_ok) {
        menu_mark_paint(sg(24), mb / 2, sg(20), BAR_INK);   /* the mark in the corner, the i386 menu bar's */
        menubar_wifi(mb_wifi < 0 ? 1 : mb_wifi);   /* replaces the ARM64 badge: wifi.c moves it along as the chip comes up */
    } else uart_puts(heap_oom ? "oom text\n" : "M1d text FAIL\n");
}
void dock_mag_reserve(void);   /* crash.c */
void fb_desktop(void) {
    int W = (int)fb_w, H = (int)fb_h;
    dock_pct_boot = dock_scale_pct;
    dock_mag_reserve();   /* 7.6.0: the dock's kept buffers, before anything can magnify it and outside any heap mark */
    int win_w = sc(500), win_h = sc(350), win_x = (W - win_w) / 2, win_y = sc(100);
    int mb = sg(MENUBAR_H);                               /* the menu bar's height on this screen: 26 on the 960x540 grid */
#ifndef QUIET_BOOT
    {   /* the boot screen while the photo decodes (the slow part): the tree on off-white and a thin bar a third full,
           one of three steps done (screen up; the photo and the desktop follow). The wallpaper paints straight over it. */
        fb_rect(0, 0, W, H, 0x00faf8f4);
        menu_mark_paint(W / 2, H / 2 - sg(30), sg(110), 0x001C1C1E);
        int bw = sg(140), bh = sg(4) > 2 ? sg(4) : 2, bx = (W - bw) / 2, by = H / 2 + sg(50);
        fb_rect(bx, by, bw, bh, 0x00DDD8CE);
        fb_rect(bx, by, bw / 3, bh, 0x001C1C1E);
        fb_flush(0, 0, W, H);
    }
#endif
    int wall_ok = wall_paint(fb, fb_pitch, W, H, fb_swap);
    if (!wall_ok) fb_rect(0, 0, W, H, 0x00203040);   /* Navy (clrs.cc), see wall.c; this fallback is now unreachable */
    menubar_base();                                       /* the bar, half wallpaper and half white, closed by a one pixel rule */
    mb_h = mb - 1; mb_x0 = W / 2;                          /* keep the bare right half of the bar, for menubar_status() */
    mb_save = kmalloc((unsigned)(mb_h * (W - mb_x0)) * 4);
    menubar_keep();
    if (!text_early) text_ok = text_init();               /* before the window (its title); the deferred boot did it already for the login card */
    text_early = 0;
    dock_paint();                                         /* the i386 dock, while only the wallpaper is under it */
    /* Slice 3: the Console wears the i386 window frame (gui_paint.c): rounded cream body on the wallpaper, traffic
       lights, centred name, a hairline under the title band. Its content well is white for the log. */
    int s = (int)window_scale(), lx = win_x / s, ly = win_y / s, lw = win_w / s, lh = win_h / s;
    win_lx = lx; win_ly = ly; win_lw = lw; win_lh = lh;
    { int bw = BR_PAGE_W, bh = gui_dock_band_top() - 22 - 34;   /* 26.20.0: the Terminal's window or Blackcomb's (browser_open), whichever is more; too small, and every paint of a page is in view */
      if (W / s >= 900 && H / s >= 500 && bw * bh > lw * lh) off_reserve(bw * s, bh * s); else off_reserve(lw * s, lh * s); }
#ifdef BR_TRACE
    uart_puts(off_buf ? "browser: offscreen buffer reserved at boot\n" : "browser: offscreen buffer NOT reserved\n");
#endif
    dock_mem = kmalloc((unsigned)(((int)fb_h - dock_band_y()) * (int)fb_pitch) * 4);
    /* Slice 5: the Calculator's own frame, over the right of the Console's so both show, clear of the line above the dock */
    calc_lw = 280; calc_lx = lx + lw - 150; if (calc_lx + calc_lw > W / s - 8) calc_lx = W / s - 8 - calc_lw;
    calc_ly = ly + 40; calc_lh = gui_dock_band_top() - 22 - calc_ly; if (calc_lh > 300) calc_lh = 300;
    /* M3c part 2: an EL0 app's window, placed like the Calculator's, then moved up and cut to fit above the dock's band */
    /* Scale 1 keeps 576x400. At scale 2 (1080p) an app is the Console's size plus a little: its 1x buffer is smoothed up to 2x,
       so a window as big as the 576x400 one would be soft and look huge beside the Terminal. */
    app_lw = s >= 2 ? 520 : 576; if (app_lw > W / s - 16) app_lw = W / s - 16;
    app_lx = lx + lw - 150; if (app_lx + app_lw > W / s - 8) app_lx = W / s - 8 - app_lw;
    {   int top = mb / s + 8, bottom = gui_dock_band_top() - 22;
        app_lh = s >= 2 ? 368 : 400; app_ly = ly + 40;
        if (app_ly + app_lh > bottom) app_ly = bottom - app_lh;
        if (app_ly < top) { app_ly = top; app_lh = bottom - top; }
    }
    app_cw = (unsigned)(app_lw - 16); app_ch = (unsigned)(app_lh - 40);
    for (unsigned i = 1; i < APP_SLOTS; i++) {   /* 4.0: the other slots open cascaded down and to the left, a title band apart, so a second window leaves the first's title showing */
        struct app *o = &apps[i];
        o->lw = app_lw; o->lh = app_lh; o->cw = app_cw; o->ch = app_ch;
        o->lx = app_lx - (int)i * 36; if (o->lx < 8) o->lx = 8;
        o->ly = app_ly + (int)i * 28; if (o->ly + o->lh > gui_dock_band_top() - 22) o->ly = gui_dock_band_top() - 22 - o->lh;
    }
    win_def[WT_MAIN][0] = lw; win_def[WT_MAIN][1] = lh; win_def[WT_CALC][0] = calc_lw; win_def[WT_CALC][1] = calc_lh; win_def[WT_APP][0] = app_lw; win_def[WT_APP][1] = app_lh;
#ifndef QUIET_BOOT
    console_frame();
#endif
    desktop_chrome();
    con_layout(win_x, win_y, win_w, win_h);
    {   /* keep the log inside the frame's white well: under the title band's hairline, clear of the cream margins */
        int wx = (lx + 8) * s, wy = (ly + 30) * s + 2 * s, wr = (lx + lw - 8) * s, wb = (ly + lh - 8) * s;
        if (con_x < wx) con_x = wx;
        if (con_y < wy) con_y = wy;
        if (con_x + con_cols * con_cw > wr) con_cols = (wr - con_x) / con_cw;
        if (con_y + (con_rows + 1) * con_ch > wb) con_rows = (wb - con_y) / con_ch - 1;
    }
    con_start();
#ifdef DOCK_HOVER_TEST   /* the dockhover test build: the label over one slot, then (arm64-m1c-check.py) its pixels */
    dock_hover(DOCK_HOVER_TEST);
#endif
#ifdef CURSOR_TEST   /* the cursortest build: the pointer over dock tile 5, Calendar, at boot, the 1080p (scale 2) arrow for arm64-mouse-check.py */
    mouse_x = (unsigned)((gui_slot_x(5) + DOCK_ICON / 2) * s); mouse_y = (unsigned)((gui_dock_y0() + DOCK_PAD + DOCK_ICON / 2) * s);
    pointer_moved();
#endif
    fb_flush(0, 0, W, H);   /* the whole still picture to the screen; con_glyph flushes as it goes from here */
    /* Blank spots, clear of any text: the bottom of the window's white well, the menu bar's rule, and the wallpaper (the
       design system's dark fill at three corners, not the old 0x203040 fallback). Grey and white read the same either
       byte order; the rule and the fill are checked in fb_color order. */
#ifdef QUIET_BOOT
    unsigned well = fb_color(wall_px((int)fb_w / 2, (ly + lh - 8) * s - 2, W, H));   /* no window was drawn: the spot where its well would end is bare wallpaper */
#else
    unsigned well = 0x00ffffff;
#endif
    int ok = fb[(unsigned)((ly + lh - 8) * s - 2) * fb_pitch + fb_w / 2] == well && fb[(unsigned)(mb - 1) * fb_pitch + fb_w / 2] == fb_color(BAR_RULE);
    unsigned w0 = fb[(unsigned)sc(300) * fb_pitch + 50], w1 = fb[(unsigned)(H - sc(8)) * fb_pitch + fb_w - 2], w2 = fb[(unsigned)(mb + sc(40)) * fb_pitch + fb_w - 50];   /* 8.13.0: w1 in the very corner, clear of a dock that spans a 720 wide panel */
    ok = ok && wall_ok && w0 == fb_color(wall_px(50, sc(300), W, H)) && w1 == fb_color(wall_px(fb_w - 2, H - sc(8), W, H)) && w2 == fb_color(wall_px(fb_w - 50, mb + sc(40), W, H));
    uart_puts(ok ? "M1c fb ok\n" : "M1c fb FAIL\n");
    desktop_up = 1;
#ifdef QUIET_BOOT
    uart_puts("console quiet\n");
#endif
#ifdef DRAG_TEST   /* the dragtest build: a drag of 100 right and 60 down at boot, clamped like a real one, for arm64-drag-check.py at 1080p (scale 2) */
    pane_open(&con_p);   /* the Console is not up at boot: bring it up to be dragged */
    drag_on = 1; win_move_to(win_lx + 100, win_ly + 60); drag_end();
#endif
#ifdef APP_BOOT   /* the apptest build: that app opened at boot, for arm64-appsize-check.py at 1080p (the Pi model has no USB to click with). 4.0: "a,b,c" opens each in turn, for arm64-windows-check.py */
    int boot_multi = 0;
    {   const char *list = APP_BOOT;
        for (const char *c = list; *c; c++) if (*c == ',') boot_multi = 1;
        if (boot_multi) {
            char one[24]; unsigned n = 0;
            for (const char *c = list;; c++) {
                if (*c == ',' || !*c) { one[n] = 0; app_dock(one); n = 0; if (!*c) break; }
                else if (n < sizeof one - 1) one[n++] = *c;
            }
        }
    }
    if (!boot_multi && !app_dock(APP_BOOT)) {   /* 3.9.0: the kernel-drawn windows too (arm64-sharp2x-check.py), then their frame on the UART: WINBOX name x y w h, logical */
        const char *nm = APP_BOOT; int bx, by, bw, bh;
        #define NM_IS(w) ({ const char *a_ = nm, *b_ = w; while (*a_ && *a_ == *b_) { a_++; b_++; } !*a_ && !*b_; })
        if (NM_IS("calculator")) { calc_open(); bx = calc_lx; by = calc_ly; bw = calc_lw; bh = calc_lh; }
        else {
            if (NM_IS("settings")) settings_open(0);
            else if (NM_IS("clock")) clock_open();
            else if (NM_IS("brick")) brick_open();
            else if (NM_IS("browser")) browser_open();
            else if (NM_IS("terminal")) pane_open(&term_p);
            else console_open();
            bx = win_lx; by = win_ly; bw = win_lw; bh = win_lh;
        }
        uart_puts("WINBOX "); uart_puts(nm); uart_putc(' '); uart_dec((unsigned)bx); uart_putc(' '); uart_dec((unsigned)by); uart_putc(' '); uart_dec((unsigned)bw); uart_putc(' '); uart_dec((unsigned)bh); uart_putc('\n');
    }
#endif
#ifdef AUDIO_TEST   /* the audiotest build: `beep` run at boot on virt, which has no PWM (arm64-audio-check.py) */
    void cmd_run(const char *q, unsigned n, void (*out)(const char *));
    cmd_run("beep", 4, 0);
#endif
#ifdef CALC_TEST   /* the calctest build: the Calculator open at boot, four sums typed into it (arm64-calc-check.py) */
    calc_open();
    static const char *const sums[] = {"sin(30deg)", "5!", "2^10", "1/0"};
    for (unsigned i = 0; i < 4; i++) { calc_press("C"); for (const char *p = sums[i]; *p; p++) calc_type(*p); calc_did(calc_type('\n')); }
    calc_press("Sci"); calc_press("M+"); calc_did(0);   /* end on the scientific pad, memory held, for the screendump */
#endif
}
/* A new wallpaper colour (Settings, or a saved choice read once the card is up): the whole desktop again in the same order
   fb_desktop painted it, over the buffers it already holds (the heap never frees, so nothing is allocated here). The wallpaper,
   the bar and the dock go first; the pixels saved under the Calculator's and an app's windows are plain wallpaper, so they are
   refilled with the new colour (a window closed later must not paint the old one back); the hover band is forgotten so its next
   copy is taken from the new dock. Whatever window was open is drawn again on top. */
void wall_repaint(void) {
    int W = (int)fb_w, H = (int)fb_h;
    cur_hide();
    wall_paint(fb, fb_pitch, W, H, fb_swap);
    menubar_base();
    menubar_keep();
    dock_band = 0; hover_slot = -1; dock_sel = -1; dock_mag_forget();
    dock_paint();
    desktop_chrome();
    fb_flush(0, 0, W, H);
    cur_show();
}
void desktop_wall_changed(void) {   /* settings.c: the colour is already set */
    if (!fb || !desktop_up) return;
    int af = app_front, cf = calc_front;
    wall_repaint();
    /* 19.14.0: the open apps' windows too (the wallpaper went over them), behind or in front of the Console as they were;
       behind Settings, which keeps app_front 0 */
    if (!af) app_paint_behind();
    if (con_live) { con_live = 0; pane_open(cp); }   /* it takes the front (app_front, calc_front 0): given back below */
    if (af) app_paint_behind();
    app_front = af; calc_front = cf;
    if (settings_live) set_paint();
    else if (clock_live) clock_paint();   /* 19.12.0: Auto turned under the Clock or Brick: repaint them in the theme */
    else if (brick_live) brick_paint();
    else if (browser_live) browser_paint(0);
    if (calc_live && calc_front) calc_paint();   /* the Calculator floats in front of the rest */
}
static void fb_init(void) {
    if (!fb_setup()) return;
    {   /* 18.1.0: a second monitor on the Pi's other HDMI port mirrors this one (display2.c) */
        int disp2_setup(unsigned w, unsigned h, int swap); extern unsigned disp2_n;
        if (disp2_setup(fb_w, fb_h, fb_swap)) uart_puts("screens: the second monitor mirrors the first\n");
        else if (disp2_n > 1) uart_puts("screens: the second monitor would not take a screen\n");
    }
    if ((unsigned long)fb_pitch * fb_h * 4 <= FB_RAM_MAX) {   /* 4.3.0: draw into RAM from here on; fb_flush copies to the scanout */
        fb_scan = fb; fb = (unsigned *)FB_RAM_BASE;
        for (unsigned long i = 0; i < (unsigned long)fb_pitch * fb_h; i++) fb[i] = fb_scan[i];
#ifdef PI_BUILD
        void fb_map_wc(void); fb_map_wc();                /* 30.31.1: after the read above, which would be slow uncached */
#endif
    }
    mouse_x = fb_w / 2; mouse_y = fb_h / 2;               /* the pointer starts in the middle of the screen */
#ifdef QUIET_BOOT
    splash_begin();                                       /* the desktop waits for splash_finish */
#else
    fb_desktop();
#endif
}
#ifdef QUIET_BOOT
void fb_diag(void);
void splash_abort(void) {   /* a FAIL or oom line was printed under the splash: show the desktop now, boot carries on behind it */
    splash_on = 0;
    fb_desktop();
}
void splash_finish(void) {   /* everything boot waits for is done: the one desktop paint (already made if a failure ended the splash) */
    uart_puts("boot done\n");
    if (splash_on) {
        splash_step(6, "desktop");
        splash_on = 0;
        if (accounts_count() || login_setup_wanted()) { desktop_deferred = 1; text_ok = text_init(); text_early = 1; }   /* the login card goes over the splash's colour; the desktop is first drawn after the sign-in */
        else fb_desktop();
    }
    if (!desktop_deferred) fb_diag();             /* it measures the console font, which the desktop's layout does */
}
#endif
/* One line that turns a photo of the screen into a measurement: where the firmware really put the kernel, the monitor
   size it reported, the buffer we got and its pitch in bytes, and the console font's self-test ('M': width x height,
   advance, verdict). For example "@0x80000 fb 1920x1080>1920x1080 p7680 M13x18 a14 ok". */
static void uart_hexs(unsigned long v) {   /* hex without the leading zeros */
    int i = 60; while (i > 0 && !((v >> i) & 15)) i -= 4;
    uart_puts("0x"); for (; i >= 0; i -= 4) uart_putc("0123456789abcdef"[(v >> i) & 15]);
}
void fb_diag(void) {
    unsigned long at; __asm__ volatile ("adrp %0, _start\n add %0, %0, :lo12:_start" : "=r"(at));
    uart_puts("@"); uart_hexs(at);
    uart_puts(" fb "); uart_dec(disp_w); uart_putc('x'); uart_dec(disp_h);   /* monitor > buffer: 53 characters at most, */
    uart_putc('>'); uart_dec(fb_w); uart_putc('x'); uart_dec(fb_h);          /* so it fits one console row in either font */
    uart_puts(" p"); uart_dec(fb_pitch * 4);
    uart_puts(" M"); uart_dec((unsigned)mono_w); uart_putc('x'); uart_dec((unsigned)mono_h);
    uart_puts(" a"); uart_dec((unsigned)mono_adv);
    uart_puts(mono_ok ? " ok\n" : " FAIL\n");
}

void m1_selftest(void) {
    __asm__ volatile ("msr vbar_el1, %0\n isb" :: "r"(vectors));
    /* 22.1.0: EL0 may read the virtual counter and its frequency (CNTKCTL_EL1.EL0VCTEN), as on Linux, so user/libc's
       clock() is two mrs and no call. Cores 1 to 3 set the same bit in main.c core_main. */
    { unsigned long k; __asm__ volatile ("mrs %0, cntkctl_el1" : "=r"(k)); __asm__ volatile ("msr cntkctl_el1, %0\n isb" :: "r"(k | 2UL)); }
    uart_puts("M1 vectors set\n");
    m1b_selftest();   /* with the exception table in place a bad map prints instead of hanging */
    { void smp_start(void); smp_start(); }   /* 8.2.0: cores 1 to 3, on the tables m1b_selftest just made */
    __asm__ volatile ("svc #0");                   /* proves the sync path and the return */
    unsigned long freq; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(freq));
    if (!freq) freq = 54000000;                    /* a Pi 4 whose firmware left CNTFRQ unset runs its timer at 54 MHz */
    timer_step = freq / 20;                        /* 50 ms */
    GICD(0x000) = 1;                               /* distributor on */
    GICD(0x100) = 1u << TIMER_INTID;               /* enable the timer interrupt */
    *(volatile unsigned char *)(GICD_BASE + 0x400 + TIMER_INTID) = 0x80;   /* priority: a byte register, a 32-bit write there is an alignment fault */
    GICC(0x004) = 0xFF;                            /* let every priority through */
    GICC(0x000) = 1;                               /* CPU interface on */
    __asm__ volatile ("msr cntp_tval_el0, %0" :: "r"(timer_step));
    __asm__ volatile ("msr cntp_ctl_el0, %0" :: "r"(1UL));
    __asm__ volatile ("msr daifclr, #2");          /* unmask interrupts */
#ifdef FP_TEST   /* fptest.c: hold known FP registers across the timer interrupts, whose handler wipes them */
    unsigned long bad = fp_spin(&irq_ticks, 3);
    uart_puts(bad ? "FPTEST FAIL, registers changed: " : "FPTEST ok\n");
    if (bad) { uart_hex(bad); uart_putc('\n'); }
#else
    while (irq_ticks < 3) __asm__ volatile ("wfi");
#endif
    uart_puts("M1a ok\n");
    fb_init();
#ifdef CRASH_TEST   /* arm64-crash-check.py: an unexpected EL1 fault right after the screen is up */
    uart_puts("CRASHTEST: storing to unmapped memory\n");
    *(volatile unsigned long *)0x300000000UL = 1;
#endif
#ifdef GPU_TEST   /* arm64-gpu-check.py: QEMU has no keyboard on raspi4b, so this image types `gpu` once the screen is up */
    { int gpu_bringup(void (*say)(const char *)); gpu_bringup(uart_puts); }
#endif
#ifdef HEAT_TEST   /* arm64-heat-check.py: the same for `temp` */
    { const char *heat_line(void); uart_puts(heat_line()); }
#endif
}

/* ask.c's agent loop: [[open APP]] opens a dock app by name. Calculator, Console, Clock, Brick, Browser, Settings, Weather and Stocks are available; other names return 0. */
static int app_open_name_go(const char *name);
int app_open_name(const char *name) {   /* 12.0: Samantha's [[open]] goes through parental controls too; a refusal counts as handled */
    int limits_app_ok(const char *app); extern int limits_cleared;
    if (!limits_app_ok(name)) return 1;
    limits_cleared++; int r = app_open_name_go(name); limits_cleared--; return r;
}
static int same_name(const char *a, const char *b) { unsigned i = 0; while (a[i] && b[i] && (a[i] | 32) == (b[i] | 32)) i++; return !a[i] && !b[i]; }
int app_named(const char *name) {   /* 30.7.0: would app_open_name find it; nothing is opened */
    static const char *const also[] = {"calculator", "console", "clock", "brick", "browser", "settings", "weather", "stocks", "reminders", "mail", "blackcomb", "finder", "burrow", "files"};
    for (unsigned i = 0; i < sizeof also / sizeof *also; i++) if (same_name(also[i], name)) return 1;
    for (int s = 1; s <= SPOT_LAST; s++) if (same_name(spot_name(s), name) && lp_on_arm(s)) return 1;
    return 0;
}
int app_is_up(const char *name) {   /* 30.7.0: its window is open, or it is starting */
    if (same_name(name, "settings")) return settings_live;
    if (same_name(name, "browser") || same_name(name, "blackcomb")) return browser_live;
    if (same_name(name, "calculator")) return calc_live;
    if (same_name(name, "clock")) return clock_live;
    if (same_name(name, "brick")) return brick_live;
    if (same_name(name, "terminal") || same_name(name, "console") || same_name(name, "samantha")) return con_live;
    if (same_name(name, "files") || same_name(name, "burrow")) name = "finder";
    if (same_name(name, "hamurapi")) name = "hamurabi";
    for (unsigned k = 0; k < APP_SLOTS; k++) if (apps[k].cur && same_name(apps[k].cur->name, name)) return 1;
    return same_name(name, "mail") && browser_live;   /* signed in, Mail is Blackcomb's page */
}
static int app_open_name_go(const char *name) {
    if ((name[0] | 32) == 'r' && (name[1] | 32) == 'e' && (name[2] | 32) == 'm' && (name[3] | 32) == 'i' && (name[4] | 32) == 'n' && (name[5] | 32) == 'd' && (name[6] | 32) == 'e' && (name[7] | 32) == 'r' && (name[8] | 32) == 's' && !name[9]) return app_dock("Reminders");   /* 3.17.0: [[open Reminders]] */
    if ((name[0] | 32) == 'm' && (name[1] | 32) == 'a' && (name[2] | 32) == 'i' && (name[3] | 32) == 'l' && !name[4]) { dock_activate(2); return 1; }   /* 3.15.0: the Mail tile */
    static const char *const openable[] = {"calculator", "console", "clock", "brick", "browser", "settings", "weather", "stocks"};
    for (unsigned a = 0; a < 8; a++) {
        const char *w = openable[a]; unsigned i = 0;
        for (; w[i] && name[i] && (name[i] | 32) == w[i]; i++) ;
        if (!w[i] && !name[i]) { if (a == 0) calc_open(); else if (a == 2) clock_open(); else if (a == 3) brick_open(); else if (a == 4) browser_open(); else if (a == 5) settings_open(0); else if (a == 6) dock_activate(8); else if (a == 7) dock_activate(9); return 1; }
    }
    if ((name[0] | 32) == 'b' && (name[1] | 32) == 'l' && (name[2] | 32) == 'a' && (name[3] | 32) == 'c' && (name[4] | 32) == 'k' && (name[5] | 32) == 'c' && (name[6] | 32) == 'o' && (name[7] | 32) == 'm' && (name[8] | 32) == 'b' && !name[9]) { browser_open(); return 1; }   /* 6.7.0: [[open Blackcomb]], and "browser" above */
    static const char *const finder[] = {"finder", "burrow", "files"};   /* 3.14.0: Samantha's [[open Finder]] starts user/finder.c, as the Burrow tile and Spotlight do */
    for (unsigned a = 0; a < 3; a++) {
        const char *w = finder[a]; unsigned i = 0;
        for (; w[i] && name[i] && (name[i] | 32) == w[i]; i++) ;
        if (!w[i] && !name[i]) { dock_activate(SPOT_FINDER); return 1; }
    }
    for (int s = 1; s <= SPOT_LAST; s++) {   /* 4.17.0: anything Spotlight lists and the Pi runs, by the name it shows (Notes, Music, Calendar, the games), the way Spotlight's Enter opens it */
        const char *w = spot_name(s); unsigned i = 0;
        for (; w[i] && name[i] && (name[i] | 32) == (w[i] | 32); i++) ;
        if (!w[i] && !name[i] && lp_on_arm(s)) { dock_activate(s); return 1; }
    }
    int app_dock_card(const char *card);
    return app_dock_card(name);   /* 16.2.0: "open dice", an app on the card: one Samantha built, or one from the store */
}

