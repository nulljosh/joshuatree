/* jaybulb_ui.h, 30.53.0: the jaybulb.com account button on Settings' Users page (and A there) and the form it opens (jaybulb.h does the work).
   While it is open set_secret keeps the keys, the email's too, off the UART. The UART says only `settings account open 0|1`,
   `settings account signed in 0|1` and `settings account signed out`. */
#include "jaybulb.h"
static int jb_view, jb_field;                 /* the form is up; 0 email, 1 password */
static char jb_mail[JAY_MAIL], jb_pass[JAY_PASS];
static const char *jb_msg = "";
static int jb_secret(void) { return jb_view; }
static unsigned jb_len(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void jb_reset(void) { jay_wipe(jb_mail, sizeof jb_mail); jay_wipe(jb_pass, sizeof jb_pass); jb_view = jb_field = 0; jb_msg = ""; }
static void jb_open(void) { jb_reset(); jb_view = 1; jay_load(); set_log("account open", jay_token[0] != 0, 0); set_paint(); }
#define JB_BTN_W 200
static int jb_btn_y(void) { return win_ly + win_lh - 72; }   /* under the accounts list, above its message line */
static void jb_button(int x, int y, int w, const char *t) {
    gui_rounded_rect_on_wallpaper(x, y, w, 28, FIELD_BOX, 8);
    gui_text(t, x + (w - gui_text_width(t)) / 2, y + 6, SET_INK);
}
static void jb_box(int x, int y, const char *label, const char *text, int secret, int on) {
    char t[JAY_MAIL]; unsigned n = jb_len(text), i = 0;
    for (; i < n && i + 1 < sizeof t; i++) t[i] = secret ? '*' : text[i];
    t[i] = 0;
    const char *s = t; while (*s && gui_text_width(s) > SET_CARD_W - 24) s++;   /* the end, where the typing is */
    gui_text(label, x, y, on ? SET_ACCENT : SET_HINT);
    gui_rounded_rect_on_wallpaper(x, y + 20, SET_CARD_W, 28, FIELD_BOX, 7);
    gui_text(s, x + 10, y + 26, SET_INK);
    if (on) window_rect(x + 11 + gui_text_width(s), y + 27, 1, 16, SET_ACCENT);
}
static void jb_paint(int cx, int cy, int wy, int wh) {
    if (jay_token[0]) {
        gui_text("Signed in to jaybulb.com as", cx, cy, SET_INK);
        gui_text(jay_mail, cx, cy + 24, SET_HINT);
        jb_button(cx, cy + 60, 120, "Sign out");
    } else {
        gui_text("Sign in to jaybulb.com", cx, cy - 2, SET_INK);
        jb_box(cx, cy + 24, "Email", jb_mail, 0, jb_field == 0);
        jb_box(cx, cy + 82, "Password", jb_pass, 1, jb_field == 1);
        jb_button(cx, cy + 146, 120, "Sign in");
    }
    gui_text(jb_msg, cx, wy + wh - 52, SET_HINT);
    gui_text(jay_token[0] ? "Enter signs out, Esc goes back" : "Enter moves on and signs in, Esc goes back", cx, wy + wh - 32, SET_HINT);
}
static void jb_go(void) {
    if (jay_token[0]) {
        jb_msg = "Signing out..."; set_paint();
        jb_msg = jay_sign_out(); jb_field = 0; set_log("account signed out", -1, 0); set_paint(); return;
    }
    jb_msg = "Signing in..."; set_paint();
    const char *why = jay_sign_in(jb_mail, jb_pass);
    jay_wipe(jb_pass, sizeof jb_pass);
    jb_msg = why ? why : "The Pi keeps you signed in, not your password.";
    if (jay_token[0]) jay_wipe(jb_mail, sizeof jb_mail);
    set_log("account signed in", jay_token[0] != 0, 0); set_paint();
}
static int jb_key(unsigned code) {
    if (code == 1) { jb_reset(); set_paint(); return 1; }
    if (jay_token[0]) { if (code == 28 || code == 96) jb_go(); return 1; }
    char *t = jb_field ? jb_pass : jb_mail; unsigned cap = jb_field ? JAY_PASS : JAY_MAIL, n = jb_len(t);
    if (code == 15 || code == 103 || code == 108) jb_field = !jb_field;
    else if (code == 28 || code == 96) { if (jb_field) jb_go(); else jb_field = 1; }
    else if (code == 14) { if (n) t[n - 1] = 0; }
    else { int c = ask_char(code); if (c > 32 && c < 127 && n + 1 < cap) { t[n] = (char)c; t[n + 1] = 0; } else if (c == ' ' && jb_field && n + 1 < cap) { t[n] = ' '; t[n + 1] = 0; } }
    set_paint(); return 1;
}
static void jb_click(int lx, int ly, int cx, int cy) {
    if (jay_token[0]) { if (in_box(lx, ly, cx, cy + 60, 120, 28)) jb_go(); return; }
    if (in_box(lx, ly, cx, cy + 44, SET_CARD_W, 28)) jb_field = 0;
    else if (in_box(lx, ly, cx, cy + 102, SET_CARD_W, 28)) jb_field = 1;
    else if (in_box(lx, ly, cx, cy + 146, 120, 28)) { jb_go(); return; }
    else return;
    set_paint();
}
