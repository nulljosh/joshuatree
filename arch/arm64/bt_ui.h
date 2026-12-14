/* The Bluetooth section of Settings (7.8.0), the eighth, after Wi-Fi (Joshua, board test: pairing lived only in the
   Terminal). The radio's state, then a card of what the last look heard. Look for devices (or S) scans for five seconds
   for Bluetooth LE mice and keyboards (`bt scan`), then (26.18.0) eight more for classic headphones, speakers and
   keyboards (`bt find`), which only the Terminal could pair; with a mouse already connected, only the second. A click on
   a row (or its number) pairs it: the LE rows first, as `bt pair N`, then the classic ones, as `bt connect N`. Forget
   (or F) drops both saved pairings. Reconnect (or R, 26.20.0) is there while a device is saved and not connected: it
   dials it now (`bt reconnect`), which only the Terminal could. It acts through bt.c's own bt_command, the very lines the Terminal types, so there is
   one pairing path, not two. The page draws itself again whenever either radio's state or list changes (bp_tick, from
   menubar_tick). The UART says `settings bt scan`, `settings bt find`, `settings bt pair N NAME`, `settings bt connect N
   NAME`, `settings bt reconnect` and `settings bt forget` (arm64-bt-check.py and arm64-btclassic-check.py drive them). */
#include "bt.h"
#include "btc.h"
int bt_radio_ready(void), bt_has_pairing(void);   /* bt.c */
#define BP_ROWS 6
#define BP_CLASSIC 3   /* the classic rows the card keeps room for */
#define BP_BTN_W 150
#define BP_BTN3_W 98   /* three across, when Reconnect is there */
static unsigned bp_last = ~0u;
static int bp_saved;   /* bp_paint drew Reconnect: the card is read when the page is drawn, not at each click */
static int bp_find;    /* the classic look still to come, once the LE one is done */
static unsigned bp_sig(void) { return bt_sig() * 1024u + btc_sig() * 2u + (unsigned)bp_find; }
static unsigned bp_list(const char **name, const char **what, unsigned *le) {   /* the card's rows; the first *le are `bt pair`'s */
    const char *cn[BP_CLASSIC], *cw[BP_CLASSIC]; unsigned c = btc_list(cn, cw, BP_CLASSIC);
    *le = bt_list(name, what, BP_ROWS - c);
    for (unsigned k = 0; k < c; k++) { name[*le + k] = cn[k]; what[*le + k] = cw[k]; }
    return *le + c;
}
static int bp_top(int cy) { return cy + 24 + (btc_word()[0] ? 18 : 0); }   /* a second line when the classic side is doing something */
static void bp_paint(int cx, int cy, int wy, int wh) {
    bp_last = bp_sig();
    const char *name[BP_ROWS], *near[BP_ROWS]; unsigned le, n = bp_list(name, near, &le);
    const char *who = bt_peer_name();
    char b[80]; b[0] = 0; s_cat(b, bt_state_word()); if (who[0]) { s_cat(b, ": "); s_cat(b, who); }
    gui_text(b, cx, cy - 2, SET_INK);
    if (btc_word()[0]) { b[0] = 0; s_cat(b, btc_word()); if (btc_name()[0]) { s_cat(b, ": "); s_cat(b, btc_name()); } gui_text(b, cx, cy + 16, SET_INK); }
    int top = bp_top(cy);
    if (!n) {
        gui_text("Nothing heard yet. Put your device in", cx, top + 4, SET_HINT);
        gui_text("pairing mode, then Look for devices.", cx, top + 24, SET_HINT);
    } else {
        gui_rounded_rect_on_wallpaper(cx, top, SET_CARD_W, (int)n * SET_ROW_H, FIELD_BOX, 10);
        for (unsigned r = 0; r < n; r++) {
            int ry = top + (int)r * SET_ROW_H;
            if (r) gui_hairline_h(cx + 12, ry, SET_CARD_W - 24, CARD_RULE);
            char num[2] = { (char)('1' + r), 0 };   /* 8.9.0: the number the key takes, so the list works without a mouse */
            gui_text(num, cx + 14, ry + 7, SET_HINT);
            gui_text(name[r], cx + 34, ry + 7, SET_INK);
            gui_text(near[r], cx + SET_CARD_W - 14 - gui_text_width(near[r]), ry + 7, SET_HINT);
        }
    }
    int by = top + (int)(n ? n : 2) * SET_ROW_H + 12;
    static const char *const btn[2][3] = { { "Look for devices", "Forget saved", 0 }, { "Look", "Forget", "Reconnect" } };
    bp_saved = !who[0] && bt_radio_ready() && bt_has_pairing();
    for (int i = 0, w = bp_saved ? BP_BTN3_W : BP_BTN_W; i < 2 + bp_saved; i++) {
        int bx = cx + i * (w + (bp_saved ? 9 : 12)); const char *t = btn[bp_saved][i];
        gui_rounded_rect_on_wallpaper(bx, by, w, 28, i == (bp_saved ? 2 : 0) ? SET_ACCENT : BUTTON, 14);
        gui_text(t, bx + (w - gui_text_width(t)) / 2, by + 6, i == (bp_saved ? 2 : 0) ? 0x00FFFFFF : SET_INK);
    }
    gui_text("Click a device, or press its number, to pair it.", cx, wy + wh - 50, SET_HINT);
    gui_text(bp_saved ? "S looks, F forgets, R reconnects, Esc closes." : "S looks for devices, F forgets, Esc closes.", cx, wy + wh - 32, SET_HINT);
}
static void bp_run(const char *line) { unsigned n = 0; while (line[n]) n++; bt_command(line, n); set_paint(); }
static void bp_scan(void) {
    bp_find = 1;
    if (bt_peer_name()[0]) { set_paint(); return; }   /* the LE radio has its device: only the classic look, from bp_tick */
    set_log("bt scan", -1, 0); bp_run("bt scan");
}
static void bp_forget(void) { set_log("bt forget", -1, 0); btc_forget(); bp_run("bt forget"); }
static void bp_again(void) { set_log("bt reconnect", -1, 0); bp_run("bt reconnect"); }
static void bp_pair(int r) {   /* row r of the card, 0 based: `bt pair r+1`, or past the LE rows `bt connect` */
    const char *name[BP_ROWS], *near[BP_ROWS]; unsigned le, n = bp_list(name, near, &le);
    if (r < 0 || (unsigned)r >= n) return;
    if ((unsigned)r >= le) {
        set_log("bt connect", r - (int)le + 1, name[r]);
        char c[] = "bt connect 0"; c[11] = (char)('1' + r - (int)le); bp_run(c); return;
    }
    set_log("bt pair", r + 1, name[r]);
    char l[] = "bt pair 0"; l[8] = (char)('1' + r); bp_run(l);
}
static int bp_key(unsigned code) {   /* 1 when the key was the page's */
    if (code == 31) { bp_scan(); return 1; }                    /* S */
    if (code == 33) { bp_forget(); return 1; }                  /* F */
    if (code == 19 && bp_saved) { bp_again(); return 1; }       /* R */
    if (code >= 2 && code <= 1 + BP_ROWS) { bp_pair((int)code - 2); return 1; }   /* 1 to 6 */
    return 0;
}
static void bp_click(int lx, int ly, int cx, int cy) {
    const char *name[BP_ROWS], *near[BP_ROWS]; unsigned le, n = bp_list(name, near, &le);
    int top = bp_top(cy);
    for (unsigned r = 0; r < n; r++)
        if (lx >= cx && lx < cx + SET_CARD_W && ly >= top + (int)r * SET_ROW_H && ly < top + (int)(r + 1) * SET_ROW_H) { bp_pair((int)r); return; }
    int by = top + (int)(n ? n : 2) * SET_ROW_H + 12;
    if (ly < by || ly >= by + 28) return;
    int w = bp_saved ? BP_BTN3_W : BP_BTN_W, g = w + (bp_saved ? 9 : 12), i = lx < cx ? -1 : (lx - cx) / g;
    if (i < 0 || i > 1 + bp_saved || lx - cx - i * g >= w) return;   /* left or right of them, or between two */
    if (i == 0) bp_scan(); else if (i == 1) bp_forget(); else bp_again();
}
static void bp_tick(void) {
    if (bp_find && bt_radio_ready() && !bt_settling()) {   /* 26.18.0: the LE look is over (or was not needed): now the classic one */
        bp_find = 0; set_log("bt find", -1, 0); bt_command("bt find", 7);
    }
    if (settings_live && !spot_live && set_sec == SET_BT && bp_sig() != bp_last) set_paint();
}
