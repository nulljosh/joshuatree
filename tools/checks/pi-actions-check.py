#!/usr/bin/env python3
"""Samantha's Pi actions: [[note TEXT]], [[say TEXT]], [[led blink]], [[open APP]], [[browse URL]], [[calc EXPR]] and
[[status]] at the end of an answer (docs/GUIDE.md).

Host-only, no hardware. Compiles the real take_actions block out of arch/arm64/ask.c with clang and feeds it replies:
known markers are stripped and recorded, an unknown marker line is recorded as kind 0 (the kernel logs and ignores
it), a fifth action, a long one or one inside a sentence stays in the printed text, and [[browse]] takes http and
https only. Also checks Samantha's system text (ask.c SAM_SYSTEM, which direct_post sends) names every action and the ask-before-changing-files rule.
"""
import os, re, subprocess, sys, tempfile

src = open("arch/arm64/ask.c").read()
m = re.search(r"/\* pi-actions begin.*?/\* pi-actions end \*/", src, re.S)
if not m:
    print("FAIL: no pi-actions block in arch/arm64/ask.c"); sys.exit(1)
ACTIONS = ["[[note TEXT]]", "[[say TEXT]]", "[[led blink]]", "[[open APP]]", "[[browse URL]]", "[[calc EXPR]]", "[[status]]", "[[save NAME]]", "[[list]]", "[[read NAME]]", "[[app NAME]]"]
# 16.2.0: Turing looks for these words to know what this Pi can do (worker.js PI_KEEPS, PI_GAMES_TOO, "[[remind TEXT]]")
TOLD = ["[[note TEXT]] keeps", "an app or a game"]
pi_sys = re.search(r"static const char SAM_SYSTEM\[\] =[^\n]*\n(.*?);\n", src, re.S)
pi_text = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', pi_sys.group(1))).replace('\\"', '"').replace("\\\\", "\\") if pi_sys else ""
missing = [a for a in ACTIONS + TOLD if a not in pi_text] + ([] if '{ "remind", "TEXT",' in src else ["the remind plugin"])
if missing or "ask first" not in pi_text or "direct_post" not in src or "SAM_SYSTEM" not in src[src.find("static int direct_post"):]:
    print("FAIL: ask.c's SAM_SYSTEM lacks %s or the ask-first rule, or direct_post does not send it" % (missing or "nothing")); sys.exit(1)

rows = re.findall(r'^    \{ "(\w+)", "([^"]*)", "([^"]*)", \w+ \},', src, re.M)   # 30.4.0: the line each plugin adds to what she is told
told, room = sum(len(" [[%s %s]] %s." % r) for r in rows), int(re.search(r"#define SYS_MORE (\d+)", src).group(1)) - int(re.search(r"#define KNOWN_MAX (\d+)", src).group(1))
if len(rows) < 8 or told + 400 > room:   # 400: the live status, a language and the line on length
    print("FAIL: %d plugins take %d bytes of the %d after SAM_SYSTEM and her memory: what does not fit is dropped" % (len(rows), told, room)); sys.exit(1)

LONG = "[[note " + "x" * 320 + "]]"   # ACT_LEN, 320 since 30.4.0: an email's words fit
CASES = [   # reply -> printed text, actions as "kind:text"
    ("Done.\n[[note hello there]]", "Done.", ["1:hello there"]),
    ("Blinking.\n[[led blink]]\n", "Blinking.", ["2:"]),
    ("Hi.\n[[reboot]]", "Hi.", ["0:reboot"]),
    ("Hi.\n" + LONG, "Hi.\n" + LONG, []),
    ("Say [[led blink]] to blink.", "Say [[led blink]] to blink.", []),
    ("Ok.\n[[note a]]\r\n[[led blink]]  ", "Ok.", ["1:a", "2:"]),
    ("Plain answer\nover two lines", "Plain answer\nover two lines", []),
    ("[[note ]]", "", ["0:note "]),
    ("Look.\n[[say hi there]]\n[[open Calculator]]\n[[calc 2+2]]\n[[status]]", "Look.", ["3:hi there", "4:Calculator", "6:2+2", "7:"]),
    ("Page.\n[[browse https://example.com/a]]\n[[browse http://10.0.2.2:80/x]]", "Page.", ["5:https://example.com/a", "5:http://10.0.2.2:80/x"]),
    ("No.\n[[browse ftp://x]]\n[[browse example.com]]", "No.", ["0:browse ftp://x", "0:browse example.com"]),
    ("Back.\n[[restore]]\n[[restorex]]", "Back.", ["32:", "0:restorex"]),   # 35: a minimized window back from the Dock; a longer name is unknown
    ("Five.\n[[note 1]]\n[[note 2]]\n[[note 3]]\n[[note 4]]\n[[note 5]]", "Five.\n[[note 5]]", ["1:1", "1:2", "1:3", "1:4"]),
    ("[[statusx]]\n[[open]]", "", ["0:statusx", "0:open"]),
    ("Looking.\n[[list]]\n[[read HELLO.C]]", "Looking.", ["9:", "10:HELLO.C"]),
    ("No.\n[[listx]]\n[[read]]", "No.", ["0:listx", "0:read"]),
    ("Here.\n```c\nint main(void){}\n```\n[[save HELLO.C]]", "Here.\n```c\nint main(void){}\n```", ["8:HELLO.C"]),
    ("Built.\n```plank\nfn main() {}\n```\n[[app sun]]", "Built.\n```plank\nfn main() {}\n```", ["11:sun"]),   # 6.59.0
    ("Kept.\n[[remind call mom]]", "Kept.", ["18:call mom"]),   # 16.2.0: the third plugin row
    ("Set.\n[[town Squamish]]\n[[play Hello]]\n[[mail sam@example.com | Lunch | " + "y" * 200 + "]]", "Set.", ["21:Squamish", "23:Hello", "22:sam@example.com | Lunch | " + "y" * 200]),   # 30.4.0
    ("Done.\n[[minimize]]\n[[minimizex]]", "Done.", ["30:", "0:minimizex"]),   # 34: the window in front to the Dock; a longer name is unknown
    ("Next.\n[[switch]]\n[[switchx]]", "Next.", ["31:", "0:switchx"]),   # 30.33.0: the next app window to the front; a longer name is unknown
    ("Done.\n[[close]]\n[[closex]]", "Done.", ["33:", "0:closex"]),   # 36: the app window in front closes, as its red dot does; a longer name is unknown
    ("Done.\n[[fill]]\n[[fillx]]", "Done.", ["34:", "0:fillx"]),   # 30.37.0: the app window in front fills the desktop, as its green dot does; a longer name is unknown
    ("Done.\n[[scroll down]]\n[[scroll up]]\n[[scroll]]\n[[scrollx]]", "Done.", ["35:down", "35:up", "0:scroll", "0:scrollx"]),   # 30.39.0: the app in front scrolls; with no direction it is unknown
    ("Done.\n[[back]]\n[[backx]]", "Done.", ["36:", "0:backx"]),   # 30.66.0: one step back inside the app in front; a longer name is unknown
]
harness = m.group(0) + r"""
#include <stdio.h>
#include <string.h>
void nimble_say(const char *q, unsigned n) { (void)q; (void)n; }   /* the plugins' own code is the kernel's; only the table is under test */
void shortcut_act(const char *q, unsigned n) { (void)q; (void)n; }
void remind_act(const char *q, unsigned n) { (void)q; (void)n; } void event_act(const char *q, unsigned n) { (void)q; (void)n; } void watch_act(const char *q, unsigned n) { (void)q; (void)n; }
void town_act(const char *q, unsigned n) { (void)q; (void)n; } void know_act(const char *q, unsigned n) { (void)q; (void)n; } void see_act(const char *q, unsigned n) { (void)q; (void)n; } void show_act(const char *q, unsigned n) { (void)q; (void)n; } void plan_act(const char *q, unsigned n) { (void)q; (void)n; } void set_act(const char *q, unsigned n) { (void)q; (void)n; } void forget_act(const char *q, unsigned n) { (void)q; (void)n; } void mail_act(const char *q, unsigned n) { (void)q; (void)n; } void play_act(const char *q, unsigned n) { (void)q; (void)n; }
void minimize_act(const char *q, unsigned n) { (void)q; (void)n; }
void switch_act(const char *q, unsigned n) { (void)q; (void)n; }
void restore_act(const char *q, unsigned n) { (void)q; (void)n; }
void close_act(const char *q, unsigned n) { (void)q; (void)n; }
void fill_act(const char *q, unsigned n) { (void)q; (void)n; }
void scroll_act(const char *q, unsigned n) { (void)q; (void)n; }
void back_act(const char *q, unsigned n) { (void)q; (void)n; }
int main(int argc, char **argv) {
    {   /* [[save]]'s helpers: the first fenced block, and a name the person typed */
        const char *r = "Here.\n```c\nint x;\n```\nmore"; unsigned at = 0, l = code_block(r, (unsigned)strlen(r), &at);
        const char *open_only = "```c\nint x;\n"; unsigned at2 = 0;
        if (l != 7 || strncmp(r + at, "int x;\n", 7) || code_block(open_only, (unsigned)strlen(open_only), &at2)
            || code_block("no code", 7, &at2) || !named_in("save it as hello.c", 18, "HELLO.C") || named_in("save it", 7, "HELLO.C")) {
            puts("HELPERS_FAIL"); return 1;
        }
    }
    for (int c = 1; c < argc; c++) {
        static char buf[8192]; unsigned n = (unsigned)strlen(argv[c]);
        memcpy(buf, argv[c], n);
        unsigned k = take_actions(buf, n);
        fwrite(buf, 1, k, stdout); putchar('\x01');
        for (unsigned a = 0; a < act_n; a++) printf("%d:%s\x02", act_kind[a], act_text[a]);
        putchar('\x03');
    }
    return 0;
}
"""
# 30.33.0: [[switch]] says it worked only when another window came to the front. The real app_cycle and app_switch_front, over a small window list.
sw = re.search(r"^int app_cycle\(void\) \{.*?^\}\nint app_switch_front\(void\) \{.*?^\}\n", open("arch/arm64/appwin.c").read(), re.S | re.M)
if not sw:
    print("FAIL: no app_cycle and app_switch_front in arch/arm64/appwin.c"); sys.exit(1)
switch_harness = r"""
#include <stdio.h>
struct user_app { const char *name; };
struct app { unsigned slot; const struct user_app *cur; };
static const struct user_app one = { "app" };
static struct app apps[2] = { { 0, &one }, { 1, &one } }, *ap = apps;
static unsigned char app_z[2]; static unsigned app_zn; static int app_front, app_top, con_quiet;
static void spot_close(void) {} static void settings_close(void) {} static void brick_close(void) {} static void clock_close(void) {} static void browser_close(void) {}
static void uart_puts(const char *s) { (void)s; } static void uart_putc(char c) { (void)c; }
static void app_raise(void) { if (app_z[0] != ap->slot) { app_z[1] = app_z[0]; app_z[0] = (unsigned char)ap->slot; } app_top = (int)ap->slot; app_front = 1; }
""" + sw.group(0) + r"""
static int try_switch(unsigned open, int front) { app_z[0] = 0; app_z[1] = 1; app_zn = open; app_front = front; app_top = open ? 0 : -1; return app_switch_front(); }
int main(void) {
    if (try_switch(0, 0)) puts("no window open, and it said it switched");
    if (try_switch(1, 1)) puts("the only window was in front already, and it said it switched");
    if (!try_switch(1, 0) || app_top != 0 || !app_front) puts("the only window, behind the Terminal, did not come to the front");
    if (!try_switch(2, 1) || app_top != 1) puts("the second window did not come to the front");
    return con_quiet > 1;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "s.c"), os.path.join(d, "s")
    open(c, "w").write(switch_harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: app_switch_front does not compile on the host\n" + cc.stderr); sys.exit(1)
    said = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.strip()
    if said:
        print("FAIL: [[switch]]: " + said.replace("\n", "; ")); sys.exit(1)
# 36: [[close]] sends the close click to the window in front, as its red dot does, and sets the quarter second after which an app that ignores it is ended. The real app_close_front, over a small window list.
cl = re.search(r"^int app_close_front\(void\) \{.*?^\}\n", open("arch/arm64/appwin.c").read(), re.S | re.M)
if not cl:
    print("FAIL: no app_close_front in arch/arm64/appwin.c"); sys.exit(1)
close_harness = r"""
#include <stdio.h>
struct user_app { const char *name; };
struct app { unsigned slot; const struct user_app *cur; unsigned long close_at; };
static const struct user_app one = { "app" };
static struct app apps[2] = { { 0, &one, 0 }, { 1, &one, 0 } }, *ap = apps;
static int app_front, app_top, pushed = -1;
static unsigned long now_t = 100;
#define app_close_at (ap->close_at)
static void app_push(unsigned kind, int a, int b) { (void)a; (void)b; pushed = (int)kind; }
static unsigned long cnt_now(void) { return now_t; }
static unsigned long cnt_hz(void) { return 4; }
""" + cl.group(0) + r"""
int main(void) {
    if (app_close_front()) puts("no window open, and it said it closed one");
    if (pushed != -1 || apps[0].close_at || apps[1].close_at) puts("no window open, and a close was sent");
    app_front = 1; app_top = 1;
    if (!app_close_front()) puts("the window in front did not close");
    if (pushed != 2 || apps[1].close_at != 101 || apps[0].close_at || ap != apps) puts("the close click did not go to the window in front, or its time is wrong");
    now_t = 200;
    if (!app_close_front() || apps[1].close_at != 101) puts("a second close moved the close time");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "c.c"), os.path.join(d, "c")
    open(c, "w").write(close_harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: app_close_front does not compile on the host\n" + cc.stderr); sys.exit(1)
    said = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.strip()
    if said:
        print("FAIL: [[close]]: " + said.replace("\n", "; ")); sys.exit(1)
# 30.37.0: [[fill]] fills the desktop with the window in front, puts it back the next time, and gives a game the whole screen, as the green dot does. The real win_zoom and app_fill_front, over a small window list.
win_src = open("arch/arm64/windows.c").read()
zo = re.search(r"^static int win_zoom\(int t\) \{.*?^\}\n", win_src, re.S | re.M)
fi = re.search(r"^int app_fill_front\(void\) \{.*?^\}\n", win_src, re.S | re.M)
if not zo or not fi:
    print("FAIL: no win_zoom and app_fill_front in arch/arm64/windows.c"); sys.exit(1)
fill_harness = r"""
#include <stdio.h>
#define WT_APP 2
#define APP_SLOTS 2
#define MENUBAR_H 24
#define UWIN_MAX 0x1000000UL
struct user_app { const char *name; };
struct app { unsigned slot; const struct user_app *cur; unsigned long wbytes; int rc[4]; };
static const struct user_app game = { "vice" }, notes = { "notes" };
static struct app apps[APP_SLOTS] = { { 0, &game, 1, { 10, 40, 500, 400 } }, { 1, &notes, 1, { 100, 60, 420, 320 } } }, *ap = apps;
#define app_cur (ap->cur)
static int zoom_was[2 + APP_SLOTS][4], desk_full, app_front, app_top = -1, spot_live, con_quiet;
static unsigned fb_w = 960;
static unsigned window_scale(void) { return 1; }
static int sg(int v) { return v; }
static int gui_dock_band_top(void) { return 500; }
static int *win_rc(int t, int i) { (void)t; return &ap->rc[i]; }
static void win_set(int t, int x, int y, int w, int h) { (void)t; ap->rc[0] = x; ap->rc[1] = y; ap->rc[2] = w; ap->rc[3] = h; }
static int win_target(void) { return spot_live ? -1 : app_front ? WT_APP : 0; }
static void uart_puts(const char *s) { (void)s; } static void uart_putc(char c) { (void)c; } static void uart_dec(unsigned v) { (void)v; }
static int full_game(const char *n) { return n[0] == 'v'; }
static int full_toggle(void) { desk_full = (int)ap->slot + 1; return 1; }
static void full_leave(void) { desk_full = 0; }
""" + zo.group(0) + fi.group(0) + r"""
static int at(const struct app *a, int x, int y, int w, int h) { return a->rc[0] == x && a->rc[1] == y && a->rc[2] == w && a->rc[3] == h; }
int main(void) {
    if (app_fill_front()) puts("no window in front, and it said it filled one");
    app_front = 1; app_top = 1; spot_live = 1;
    if (app_fill_front() || !at(&apps[1], 100, 60, 420, 320)) puts("Spotlight was over the window, and it changed");
    spot_live = 0; ap = apps;
    if (app_fill_front() != 1 || !at(&apps[1], 0, 32, 960, 446)) puts("the window in front did not fill the desktop");
    if (app_fill_front() != 2 || !at(&apps[1], 100, 60, 420, 320)) puts("the second time did not put the window back");
    if (!at(&apps[0], 10, 40, 500, 400) || desk_full) puts("the window behind changed");
    app_top = 0;
    if (app_fill_front() != 1 || desk_full != 1) puts("a game did not take the whole screen");
    if (app_fill_front() != 2 || desk_full) puts("a game did not give the screen back");
    return con_quiet > 1;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "f.c"), os.path.join(d, "f")
    open(c, "w").write(fill_harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: app_fill_front does not compile on the host\n" + cc.stderr); sys.exit(1)
    said = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.strip()
    if said:
        print("FAIL: [[fill]]: " + said.replace("\n", "; ")); sys.exit(1)
# 30.39.0: [[scroll down]] and [[scroll up]] send the front app the arrow keys the wheel does, never past its queue, and any other word sends nothing. The real scroll_act, see_app, see_front and see_scroll, over a small window list.
see_src = open("arch/arm64/samsee.h").read()
sc = [re.search(r"^void scroll_act\(const char \*q, unsigned n\) \{.*?^\}\n", src, re.S | re.M), re.search(r"^static int see_app\(void\) \{.*?^\}\n", see_src, re.S | re.M),
      re.search(r"^static const char \*see_front\(int \*slot\) \{[^\n]*\n", see_src, re.M), re.search(r"^const char \*see_scroll\(int down\) \{.*?^\}\n", see_src, re.S | re.M)]
if not all(sc):
    print("FAIL: no scroll_act in arch/arm64/ask.c, or no see_app, see_front and see_scroll in samsee.h"); sys.exit(1)
scroll_harness = r"""
#include <stdio.h>
#include <string.h>
#define APP_EVQ 16
struct user_app { const char *name; };
struct app { const struct user_app *cur; unsigned qh, qt; int key; };
static const struct user_app one = { "notes" };
static struct app apps[2] = { { &one, 0, 0, 0 }, { &one, 0, 0, 0 } }, *ap = apps;
#define app_qh (ap->qh)
#define app_qt (ap->qt)
static unsigned char app_z[2] = { 1, 0 }; static unsigned app_zn; static int con_quiet; static const char *told = "";
static void app_push(unsigned kind, int a, int b) { (void)b; ap->key = kind == 1 ? a : -1; ap->qt++; }
static void app_title(const struct user_app *a, char *t) { strcpy(t, a->name); }
static void uart_puts(const char *s) { (void)s; }
static int starts(const char *s, unsigned n, const char *w) { return n >= strlen(w) && !strncmp(s, w, strlen(w)); }
static void act_said(const char *what, const char *why) { (void)what; told = why; }
""" + sc[1].group(0) + sc[2].group(0) + sc[3].group(0) + sc[0].group(0) + r"""
static void go(const char *w) { scroll_act(w, (unsigned)strlen(w)); }
int main(void) {
    go("down");
    if (apps[0].qt || apps[1].qt || strcmp(told, "There is no app open.")) puts("no app open, and it said it scrolled");
    app_zn = 2; go("down");
    if (apps[1].qt != 5 || apps[1].key != 257 || strcmp(told, "It is scrolling down.")) puts("down did not send the front app five down arrows");
    go("up");
    if (apps[1].qt != 10 || apps[1].key != 256 || strcmp(told, "It is scrolling up.")) puts("up did not send the front app five up arrows");
    go("sideways"); go("downx"); go("u");
    if (apps[1].qt != 10 || strcmp(told, "it goes down or up")) puts("a word that is not down or up scrolled");
    go("down"); go("down");
    if (apps[1].qt != 16) puts("it went past the app's queue");
    if (apps[0].qt || ap != apps) puts("the window behind was touched");
    return con_quiet > 1;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "r.c"), os.path.join(d, "r")
    open(c, "w").write(scroll_harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: scroll_act does not compile on the host\n" + cc.stderr); sys.exit(1)
    said = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.strip()
    if said:
        print("FAIL: [[scroll]]: " + said.replace("\n", "; ")); sys.exit(1)
# 30.66.0: [[back]] sends the front app one back event when it has a step to go back to, turns Blackcomb to its last page, and says so when there is nowhere to go. The real back_act, see_app, see_front and see_back, over a small window list.
ba = [re.search(r"^void back_act\(const char \*q, unsigned n\) \{.*?^\}\n", src, re.S | re.M), re.search(r"^const char \*see_back\(int \*can\) \{.*?^\}\n", see_src, re.S | re.M)]
if not all(ba):
    print("FAIL: no back_act in arch/arm64/ask.c, or no see_back in samsee.h"); sys.exit(1)
back_harness = r"""
#include <stdio.h>
#include <string.h>
struct user_app { const char *name; };
struct app { const struct user_app *cur; int backs; };
static const struct user_app notes = { "notes" }, calc = { "calc" };
static struct app apps[2] = { { &calc, 0 }, { &notes, 0 } }, *ap = apps;
static unsigned char app_z[2] = { 1, 0 }; static unsigned app_zn; static int browser_live, settings_live, pages, con_quiet; static const char *told = "";
static void browser_back(void) { pages++; }
static void app_push(unsigned kind, int a, int b) { (void)a; (void)b; if (kind == 7) ap->backs++; }
static void app_title(const struct user_app *a, char *t) { strcpy(t, a->name); }
static void uart_puts(const char *s) { (void)s; } static void uart_putc(char c) { (void)c; }
static void act_said(const char *what, const char *why) { (void)what; told = why; }
""" + sc[1].group(0) + sc[2].group(0) + ba[1].group(0) + ba[0].group(0) + r"""
int main(void) {
    back_act("", 0);
    if (apps[0].backs || apps[1].backs || strcmp(told, "There is no app open.")) puts("no app open, and it said it went back");
    app_zn = 2; back_act("", 0);
    if (apps[1].backs != 1 || apps[0].backs || ap != apps || strcmp(told, "It is going back a step.")) puts("the app in front did not get one step back");
    app_z[0] = 0; app_z[1] = 1; back_act("", 0);
    if (apps[0].backs || apps[1].backs != 1 || strcmp(told, "That app has nowhere to go back to.")) puts("an app with one screen was sent back");
    browser_live = 1; back_act("", 0);
    if (pages != 1 || apps[0].backs || apps[1].backs != 1 || strcmp(told, "It is going back a step.")) puts("Blackcomb did not go back a page");
    return con_quiet > 1;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "b.c"), os.path.join(d, "b")
    open(c, "w").write(back_harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: back_act does not compile on the host\n" + cc.stderr); sys.exit(1)
    said = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.strip()
    if said:
        print("FAIL: [[back]]: " + said.replace("\n", "; ")); sys.exit(1)
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "t.c"), os.path.join(d, "t")
    open(c, "w").write(harness)
    cc = subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode:
        print("FAIL: the parser does not compile on the host\n" + cc.stderr); sys.exit(1)
    out = subprocess.run([exe] + [r for r, _, _ in CASES], capture_output=True, text=True).stdout

ok = True
for (reply, want_text, want_acts), got in zip(CASES, out.split("\x03")):
    text, acts = got.split("\x01")
    acts = [a for a in acts.split("\x02") if a]
    if text != want_text or acts != want_acts:
        print("FAIL: %r -> %r %r, want %r %r" % (reply, text, acts, want_text, want_acts)); ok = False
if ok:
    print("PASS: %d replies: the eleven actions are stripped and recorded, four per turn, unknown ones recorded to ignore, the rest stays as text" % len(CASES))
sys.exit(0 if ok else 1)
