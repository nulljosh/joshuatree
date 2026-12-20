/* 28.1.0: the eleventh section of Settings, Samantha: whether she can answer without the internet, and the button that
   fetches the model for it (llm_get.c), with a bar while it comes. Enter or the button. The UART says `settings sam get`
   and `settings sam stop` (arm64-llm-check.py). */
#include "llm.h"
#include "stt.h"
#define SM_BTN_W 180
static const char *sm_ends[] = { "She listens and answers over the internet. With her", "models on the card she also does it when there is none.", "Up to 580 MB, over your Wi-Fi. You can go on working." };
static int sm_btn_y(int cy) { return cy + 2 * SET_ROW_H + 96; }
static int sm_can(void) { return llm_getting() || llm_get_left(); }
static void sm_paint(int cx, int cy, int wy, int wh) {
    unsigned all = 0, kb = 0; int p = llm_get_where(&kb, &all), have = llm_have(), y = cy + 2 * SET_ROW_H + 14; char b[64];
    gui_rounded_rect_on_wallpaper(cx, cy, SET_CARD_W, 2 * SET_ROW_H, FIELD_BOX, 10);
    gui_hairline_h(cx + 12, cy + SET_ROW_H, SET_CARD_W - 24, CARD_RULE);
    gui_text("Without the internet", cx + 14, cy + 7, SET_INK); gui_text("Model", cx + 14, cy + SET_ROW_H + 7, SET_INK);
    const char *v = have && stt_have() ? "She hears and answers" : have ? "She can answer" : stt_have() ? "She can hear" : "Not yet", *m = llm_loaded() ? llm_name() : have ? "On the card" : "None";
    gui_text(v, cx + SET_CARD_W - 14 - gui_text_width(v), cy + 7, SET_HINT); gui_text(m, cx + SET_CARD_W - 14 - gui_text_width(m), cy + SET_ROW_H + 7, SET_HINT);
    if (p) {
        gui_text(p == 1 ? "Downloading" : p == 2 ? "Checking it" : "Saving it on the card", cx, y, SET_INK);
        b[0] = 0; s_num(b, kb / 1000); if (all) { s_cat(b, " of "); s_num(b, all / 1000); } s_cat(b, " MB"); gui_text(b, cx + SET_CARD_W - gui_text_width(b), y, SET_HINT);
        gui_rounded_rect_on_wallpaper(cx, y + 26, SET_CARD_W, 6, SIDE_SEL, 3);
        unsigned w = all ? (unsigned)((unsigned long)(kb < all ? kb : all) * SET_CARD_W / all) : 0; if (w >= 6) gui_rounded_rect_on_wallpaper(cx, y + 26, (int)w, 6, SET_ACCENT, 3);
    } else for (int i = 0; i < (sm_can() ? 3 : 2); i++) gui_text(sm_ends[i], cx, y + 20 * i, SET_HINT);
    if (sm_can()) {
        const char *t = p ? "Stop" : "Download"; int by = sm_btn_y(cy);
        gui_rounded_rect_on_wallpaper(cx, by, SM_BTN_W, 28, p ? SIDE_SEL : SET_ACCENT, 14);
        gui_text(t, cx + (SM_BTN_W - gui_text_width(t)) / 2, by + 6, p ? SET_INK : 0x00FFFFFF);
    }
    up_fit(llm_get_said(), cx, sm_btn_y(cy) + 40, SET_CARD_W, SET_HINT);   /* why it ended, or could not start */
    gui_text(sm_can() ? "Enter presses the button, Esc closes" : "Esc closes", cx, wy + wh - 32, SET_HINT);
}
static void sm_go(void) {   /* the button, or Enter */
    if (!sm_can()) return;
    int on = llm_getting(); set_log(on ? "sam stop" : "sam get", -1, 0);
    if (on) llm_get_stop(); else llm_get();
    set_paint();
}
void llm_get_changed(void) { if (settings_live && !spot_live && set_sec == SET_SAM) set_paint(); }   /* llm_get.c: more of it is here, or it ended */
