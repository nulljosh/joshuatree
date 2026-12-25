/* 28.1.0: the eleventh section of Settings, Samantha: whether she can answer without the internet, and the button that
   fetches the model for it (llm_get.c), with a bar while it comes. Enter or the button. The UART says `settings sam get`
   and `settings sam stop` (arm64-llm-check.py).
   30.5.0: What she remembers, a row that opens the list off the card (sammem.h): each fact with its own Forget, and Forget all.
   30.35.0: With the internet, a fourth row when the card's SAMANTHA.TXT names a service: a click or P turns between that one
   (30.38.0: or up to three) and the hosted Samantha. The UART says `settings sam asks NAME` (arm64-sam-direct-check.py). */
#include "llm.h"
#include "stt.h"
#define SM_BTN_W 180
static const char *sm_ends[] = { "She listens and answers over the internet. With her", "models on the card she also does it when there is none.", "Up to 580 MB, over your Wi-Fi. You can go on working." };
int mem_load(void); const char *mem_fact(int k, unsigned *n); int mem_forget(int gone);   /* ufile.c */
static void up_fit(const char *t, int x, int y, int w, unsigned c);
#define SM_PAGE 8
#define SM_MEM_H 28
static int sm_view, sm_pick, sm_sure;   /* 1: the list of what she remembers; the row picked; Forget all has been pressed once */
int ask_provider(void); const char *ask_provider_name(void); void ask_provider_next(void);   /* ask.c */
static int sm_rows(void) { return ask_provider() ? 4 : 3; }
static int sm_btn_y(int cy) { return cy + sm_rows() * SET_ROW_H + 96; }
static int sm_mem_btn_y(int cy) { return cy + SM_PAGE * SM_MEM_H + 12; }
static void sm_pill(int x, int y, int w, const char *t, int loud) { gui_rounded_rect_on_wallpaper(x, y, w, 28, loud ? SET_ACCENT : SIDE_SEL, 14); gui_text(t, x + (w - gui_text_width(t)) / 2, y + 6, loud ? 0x00FFFFFF : SET_INK); }
static void sm_mem_paint(int cx, int cy, int wy, int wh) {
    int k = mem_load(), n; if (k < 0) k = 0;
    if (sm_pick >= k) sm_pick = k ? k - 1 : 0;
    int top = sm_pick / SM_PAGE * SM_PAGE; n = k - top < SM_PAGE ? k - top : SM_PAGE;
    gui_rounded_rect_on_wallpaper(cx, cy, SET_CARD_W, (n ? n : 1) * SM_MEM_H, FIELD_BOX, 10);
    if (!k) gui_text("Nothing yet. Tell her: remember that ...", cx + 14, cy + 6, SET_HINT);
    for (int i = 0; i < n; i++) {
        unsigned l; const char *f = mem_fact(top + i, &l); char t[101]; int y = cy + i * SM_MEM_H, fw = gui_text_width("Forget");
        for (unsigned j = 0; j < l; j++) t[j] = f[j];
        t[l] = 0;
        if (i) gui_hairline_h(cx + 12, y, SET_CARD_W - 24, CARD_RULE);
        up_fit(t, cx + 14, y + 6, SET_CARD_W - 46 - fw, top + i == sm_pick ? SET_ACCENT : SET_INK);
        gui_text("Forget", cx + SET_CARD_W - 14 - fw, y + 6, SET_HINT);
    }
    sm_pill(cx, sm_mem_btn_y(cy), 90, "Back", 0);
    if (k) sm_pill(cx + 100, sm_mem_btn_y(cy), 150, sm_sure ? "Forget all: sure?" : "Forget all", sm_sure);
    gui_text("On this card. It goes along with your questions.", cx, wy + wh - 50, SET_HINT);
    gui_text(k > SM_PAGE ? "Up and Down pick, more below, Enter forgets" : "Up and Down pick, Enter forgets, Esc goes back", cx, wy + wh - 32, SET_HINT);
}
static void sm_show(int v) { sm_view = v; sm_pick = sm_sure = 0; set_log("sam memory", v ? mem_load() : -1, 0); set_paint(); }
static void sm_drop(int i) {   /* -1: all of them, on the second press */
    if (i < 0 && !sm_sure) { sm_sure = 1; set_paint(); return; }
    int ok = mem_forget(i); sm_sure = 0; set_log(i < 0 ? "sam forgot all" : "sam forgot", ok ? mem_load() : -1, 0); set_paint();
}
static int sm_mem_key(unsigned code) {
    int k = mem_load();
    if (code == 1 || code == 105) sm_show(0);
    else if (code == 103 || code == 108) { sm_pick += code == 108 ? 1 : -1; if (sm_pick < 0) sm_pick = 0; sm_sure = 0; set_paint(); }
    else if ((code == 28 || code == 96 || code == 14 || code == 111) && sm_pick < k) sm_drop(sm_pick);
    return 1;
}
static void sm_mem_click(int lx, int ly, int cx, int cy) {
    int k = mem_load(), top = sm_pick / SM_PAGE * SM_PAGE, r = ly >= cy ? (ly - cy) / SM_MEM_H : -1;
    if (in_box(lx, ly, cx, sm_mem_btn_y(cy), 90, 28)) { sm_show(0); return; }
    if (k > 0 && in_box(lx, ly, cx + 100, sm_mem_btn_y(cy), 150, 28)) { sm_drop(-1); return; }
    if (r < 0 || r >= SM_PAGE || top + r >= k || lx < cx || lx >= cx + SET_CARD_W) return;
    sm_pick = top + r;
    if (lx >= cx + SET_CARD_W - 28 - gui_text_width("Forget")) sm_drop(sm_pick); else { sm_sure = 0; set_paint(); }
}
void sam_memory_changed(void) { if (settings_live && !spot_live && set_sec == SET_SAM) set_paint(); }   /* sammem.h: told to her while it shows */
static int sm_can(void) { return llm_getting() || llm_get_left(); }
static void sm_paint(int cx, int cy, int wy, int wh) {
    unsigned all = 0, kb = 0; int p = llm_get_where(&kb, &all), have = llm_have(), y = cy + sm_rows() * SET_ROW_H + 14, known; char b[64];
    if (sm_view) { sm_mem_paint(cx, cy, wy, wh); return; }
    gui_rounded_rect_on_wallpaper(cx, cy, SET_CARD_W, sm_rows() * SET_ROW_H, FIELD_BOX, 10);
    if (ask_provider()) {
        const char *who = ask_provider_name(); int ry = cy + 3 * SET_ROW_H, w = gui_text_width(who); if (w > 150) w = 150;   /* a model's name can be long */
        gui_hairline_h(cx + 12, ry, SET_CARD_W - 24, CARD_RULE); gui_text("With the internet", cx + 14, ry + 7, SET_INK);
        up_fit(who, cx + SET_CARD_W - 14 - w, ry + 7, w, SET_ACCENT);
    }
    gui_hairline_h(cx + 12, cy + 2 * SET_ROW_H, SET_CARD_W - 24, CARD_RULE); gui_text("What she remembers", cx + 14, cy + 2 * SET_ROW_H + 7, SET_INK);
    known = mem_load(); b[0] = 0; if (known > 0) { s_num(b, (unsigned)known); s_cat(b, known == 1 ? " thing >" : " things >"); } else s_cat(b, "Nothing yet >");
    gui_text(b, cx + SET_CARD_W - 14 - gui_text_width(b), cy + 2 * SET_ROW_H + 7, SET_ACCENT);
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
    gui_text(ask_provider() ? "P changes who answers, M shows her memory" : sm_can() ? "Enter presses the button, M shows her memory" : "M shows what she remembers, Esc closes", cx, wy + wh - 32, SET_HINT);
}
static void sm_ask(void) {   /* the fourth row, or P: the next of the card's services, or the hosted Samantha */
    if (!ask_provider()) return;
    ask_provider_next(); set_log("sam asks", -1, ask_provider_name()); set_saved(); set_paint();
}
static void sm_go(void) {   /* the button, or Enter */
    if (!sm_can()) return;
    int on = llm_getting(); set_log(on ? "sam stop" : "sam get", -1, 0);
    if (on) llm_get_stop(); else llm_get();
    set_paint();
}
void llm_get_changed(void) { if (settings_live && !spot_live && set_sec == SET_SAM) set_paint(); }   /* llm_get.c: more of it is here, or it ended */
