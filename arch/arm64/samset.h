/* samset.h, 30.8.0, for 35: the Pi set up by talking. Included by samlocal.h.
 *
 * "Switch to dark mode", "make the dock bigger", "stop the alerts". Every word has to be one that is known here: what is to change, what
 * it is to be, or a small word. One strange word and the sentence is left for the service, so "tell me about dark mode" changes nothing.
 * The same setters as the Settings window, saved at once, and proved by reading the card (settings.c settings_kept). "Undo that" puts
 * the last one back. [[set NAME VALUE]] from her comes through here too, so she can ask for nothing the window does not offer. */
#include "setting_keys.h"
static int t_was_k = -1, t_was_v;                                /* what the last change replaced */
static int t_sure_k, t_sure_v;
static int sure_set(void) { return settings_get(t_sure_k) == t_sure_v && settings_kept(t_sure_k); }
static const char *const t_name[SP_COUNT] = {"wallpaper", "theme", "accent", "glass", "dock", "dock's magnifier", "screen saver", "pointer", "scrolling", "second screen", "Focus", "volume", "language"};
#define T_FILL " a an the my our to it its is at be so for on in of me want like would id lets let set use put make switch change turn pick choose give go have this that as with mode colour color colours colors look please now again into "
enum { T_OFF = 1, T_MORE = 2, T_LESS = 4, T_ASK = 8, T_HOW = 16, T_PCT = 32, T_MAKE = 64, T_NOT = 128 };
/* What a word says it is about, and how strongly: "the desktop theme" is the theme, "the dock's zoom" the magnifier. */
static const struct { const char *w; signed char k, rank; } t_about[] = {
    {"wallpaper", SP_WALL, 2}, {"background", SP_WALL, 2}, {"desktop", SP_WALL, 1}, {"theme", SP_THEME, 2}, {"accent", SP_ACCENT, 2}, {"highlight", SP_ACCENT, 2}, {"buttons", SP_ACCENT, 2},
    {"glass", SP_GLASS, 2}, {"dock", SP_DOCK, 1}, {"icons", SP_DOCK, 1}, {"magnify", SP_MAG, 2}, {"magnifier", SP_MAG, 2}, {"magnification", SP_MAG, 2}, {"zoom", SP_MAG, 2},
    {"screensaver", SP_SLEEP, 3}, {"saver", SP_SLEEP, 3}, {"pointer", SP_SPEED, 2}, {"cursor", SP_SPEED, 2}, {"mouse", SP_SPEED, 1}, {"trackpad", SP_SPEED, 1},
    {"scrolling", SP_NATURAL, 2}, {"scroll", SP_NATURAL, 2}, {"second", SP_SECOND, 2}, {"monitor", SP_SECOND, 1},
    {"focus", SP_FOCUS, 2}, {"disturb", SP_FOCUS, 2}, {"alerts", SP_FOCUS, 3}, {"alert", SP_FOCUS, 3}, {"notifications", SP_FOCUS, 3}, {"notices", SP_FOCUS, 3}, {"language", SP_LANG, 2},
};
static const struct { const char *w; int f; } t_how[] = {
    {"off", T_OFF}, {"stop", T_OFF}, {"silence", T_OFF}, {"hide", T_OFF}, {"pause", T_OFF}, {"disable", T_OFF}, {"bigger", T_MORE}, {"larger", T_MORE}, {"faster", T_MORE}, {"quicker", T_MORE}, {"next", T_MORE}, {"another", T_MORE}, {"different", T_MORE},
    {"smaller", T_LESS}, {"slower", T_LESS}, {"what", T_ASK}, {"whats", T_ASK}, {"which", T_ASK}, {"percent", T_PCT}, {"minute", T_PCT}, {"minutes", T_PCT}, {"after", T_PCT},
    {"do", T_NOT}, {"not", T_NOT}, {"dont", T_NOT}, {"natural", T_HOW}, {"size", T_HOW}, {"speed", T_HOW}, {"screen", T_HOW}, {"apps", T_HOW}, {"app", T_HOW}, {"start", T_HOW}, {"enable", T_HOW},
};
static const struct { const char *w; int v; } t_num[] = {{"one", 1}, {"two", 2}, {"five", 5}, {"ten", 10}, {"fifteen", 15}, {"twenty", 20}, {"thirty", 30}, {"half", 30}};
static int t_same(const char *a, const char *b) { for (; *a && *b; a++, b++) if ((*a | 32) != (*b | 32)) return 0; return !*a && !*b; }
static int t_value(int k, const char *w) {                       /* the value of k called w, or -1 */
    static const struct { signed char k, v; const char *w; } also[] = {{SP_WALL, 3, "black"}, {SP_WALL, 0, "plain"}, {SP_ACCENT, 5, "grey"}, {SP_ACCENT, 5, "gray"}, {SP_THEME, 2, "automatic"}, {SP_GLASS, 0, "clearer"}, {SP_GLASS, 3, "frostier"},
        {SP_GLASS, 2, "normal"}, {SP_SPEED, 3, "standard"}, {SP_SECOND, 0, "mirrored"}, {SP_LANG, 7, "nihongo"}};
    for (unsigned i = 0; i < sizeof also / sizeof *also; i++) if (also[i].k == k && t_same(also[i].w, w)) return also[i].v;
    if (k == SP_DOCK || k == SP_VOLUME || k == SP_SLEEP || k == SP_NATURAL || k == SP_FOCUS) return -1;
    for (int v = 0; v < settings_many(k); v++) if (t_same(settings_value(k, v), w)) return v;
    return -1;
}
/* 0 not about a setting, 1 k is to become v, 2 what is k, 3 k is to change and it did not say to what. Changes nothing. */
static int t_parse(const char *q, unsigned n, int *k, int *v) {
    char w[24], odd[3][24]; unsigned odds = 0; int how = 0, num = -1, rank = 0, words = 0, on = 0, saver = 0; *k = -1; *v = -1;
    if (l_starts(q, n, "undo") == n || l_starts(q, n, "undo that") == n || l_starts(q, n, "change it back") == n || l_starts(q, n, "put it back") == n) {
        if (t_was_k < 0) return 0;
        *k = t_was_k; *v = t_was_v; return 1;
    }
    for (unsigned i = 0; k_word(q, n, &i, w); words++) {
        int known = 0; unsigned d = 0, x = 0;
        for (unsigned a = 0; a < sizeof t_about / sizeof *t_about; a++) if (t_same(t_about[a].w, w)) {
            if (t_about[a].rank > rank) { rank = t_about[a].rank; *k = t_about[a].k; } else if (t_about[a].rank == rank && *k != t_about[a].k) return 0;
            known = 1; saver |= t_about[a].k == SP_SLEEP;
        }
        for (unsigned a = 0; a < sizeof t_how / sizeof *t_how; a++) if (t_same(t_how[a].w, w)) { how |= t_how[a].f; known = 1; }
        for (unsigned a = 0; a < sizeof t_num / sizeof *t_num; a++) if (t_same(t_num[a].w, w)) { if (num >= 0) return 0; num = t_num[a].v; known = 1; }
        while (w[d] >= '0' && w[d] <= '9' && d < 4) x = x * 10 + (unsigned)(w[d++] - '0');
        if (d && !w[d]) { if (num >= 0) return 0; num = (int)x; known = 1; }
        on |= t_same(w, "on") || t_same(w, "enable"); if (t_same(w, "make") || t_same(w, "go")) how |= T_MAKE;
        if (!known && k_in(w, T_FILL)) known = 1;
        if (!known) { if (odds == 3) return 0; for (unsigned j = 0; j < sizeof w; j++) odd[odds][j] = w[j]; odds++; }
    }
    int mode = 0, u = -1; for (unsigned i = 0; k_word(q, n, &i, w); ) mode |= t_same(w, "mode") || t_same(w, "theme");
    if (*k < 0) {                                                /* "dark mode", "make it dark": the theme needs no name; "turn on the light" is not it */
        if (odds != 1 || (how & ~T_MAKE) & ~(T_OFF | T_HOW) || num >= 0 || !(mode || ((how & T_MAKE) && words > 1) || (t_same(odd[0], "dark") && words > 2))) return 0;
        if ((u = t_value(SP_THEME, odd[0])) < 0) return 0;
        *k = SP_THEME; *v = how & T_OFF ? (u == 1 ? 0 : 1) : u; return how & T_OFF && u > 1 ? 0 : 1;
    }
    if ((how & T_NOT) && *k != SP_FOCUS) return 0;               /* "do not change my wallpaper" */
    for (unsigned i = 0; i < odds; i++) { int t = t_value(*k, odd[i]); if (t < 0 && !(saver && t_same(odd[i], "never"))) return 0; if (u >= 0 && t != u) return 0; u = t < 0 ? 6 : t; }
    if (how & T_ASK) { if (how & (T_MORE | T_LESS | T_OFF) || u >= 0 || num >= 0) return 0; return 2; }
    int now = settings_get(*k), many = settings_many(*k);
    switch (*k) {
    case SP_DOCK: *v = num >= 0 ? num : how & T_MORE ? now + 2 : how & T_LESS ? now - 2 : -1; if (num >= 0 && (num < 5 || num > 25)) *v = -1; else if (*v > 25) *v = 25; else if (*v >= 0 && *v < 5) *v = 5; break;
    case SP_MAG: *v = u >= 0 ? u : how & T_OFF ? 0 : how & T_MORE ? 2 : how & T_LESS ? 1 : on || !odds ? 2 : -1; break;
    case SP_SLEEP: { static const int mins[] = {1, 2, 5, 10, 15, 30}; if (u >= 0 || how & T_OFF) *v = 6; else for (int i = 0; i < 6; i++) if (mins[i] == num) *v = i; break; }
    case SP_SPEED: *v = u >= 0 && !(how & (T_MORE | T_LESS)) ? u : how & T_MORE ? now + 1 : how & T_LESS ? now - 1 : u; if (*v >= many) *v = many - 1; if (u < 0 && *v < 0 && how & T_LESS) *v = 0; break;
    case SP_NATURAL: if (!(how & T_HOW)) return 0; *v = !(how & T_OFF); break;
    case SP_SECOND: *v = u >= 0 ? u : how & T_OFF ? 1 : on ? 0 : -1; if (*v < 0) return 0; break;
    case SP_FOCUS: { int alerts = rank == 3; if (!(how & T_NOT) && !on && !(how & T_OFF)) return 0; *v = alerts ? !!(how & T_OFF) : !(how & T_OFF); break; }
    default: *v = u >= 0 ? u : (how & T_MORE) && *k != SP_LANG ? (now + 1) % many : -1;
    }
    if (num >= 0 && *k != SP_DOCK && *k != SP_SLEEP) return 0;
    return *v >= 0 ? 1 : 3;
}
static void t_say_value(int k, int v) {
    const char *s = settings_value(k, v); if (!*s) { l_num(v); l_put("%"); return; }
    if (k == SP_SLEEP && v < 6) l_put("after ");
    l_put(s);
}
static int t_do(const char *q, unsigned n) {                     /* does it and leaves what to say in l_out; 0 when it is not a setting */
    int k, v, r = t_parse(q, n, &k, &v), was;
    if (!r) return 0;
    if (r == 2) { l_put(k == SP_FOCUS ? "" : "The "); l_put(t_name[k]); l_put(" is "); t_say_value(k, settings_get(k)); l_put("."); return 1; }
    if (r == 3) {
        if (k == SP_DOCK) { l_put("Say how big, 5 to 25 percent, or bigger or smaller."); return 1; }
        l_put("Which one? "); for (int i = 0; i < settings_many(k); i++) { if (i) l_put(i + 1 == settings_many(k) ? " or " : ", "); l_put(settings_value(k, i)); } l_put("."); return 1;
    }
    was = settings_get(k); int kept = settings_say(k, v); t_was_k = k; t_was_v = was; t_sure_k = k; t_sure_v = v; l_sure = sure_set;
    if (k == SP_FOCUS) l_put(v ? "Focus is on: no alerts until you turn it off" : "Alerts show again");
    else { l_put("The "); l_put(t_name[k]); l_put(was == v ? " is already " : " is "); t_say_value(k, v); if (was != v) l_put(k == SP_DOCK ? " from the next restart" : " now"); }
    if (kept < 1 && !settings_kept(k)) l_put(kept == -2 ? ", until a restart: only an admin's choice is saved" : ", but the card did not save it");
    l_put("."); return 1;
}
static int l_set(const char *q, unsigned n) { return t_do(q, n) && l_say(); }
