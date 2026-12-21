#!/usr/bin/env python3
"""What Samantha does on the Pi itself, in plain speech (16.2.0, arch/arm64/samlocal.h).

Host-only: compiles the real samlocal.h with clang against stand-ins for the app list, the volume, Notes and Reminders, and asks
it things as people say them. Each line says what must happen: an app opens by its own name, the volume moves, a note or a
reminder is kept with the words as typed ("call Sam" keeps Sam), or nothing happens here and the question goes to the service.
Discriminating: --mutate drops the polite words (l_do's `hello`), and "could you open notes" must then fail.
"""
import os, subprocess, sys, tempfile

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
src = open(os.path.join(root, "arch/arm64/samlocal.h")).read()
if "--mutate" in sys.argv:
    cut = src.replace("while (l_lead(&q, &n, L_OF(hello))) ;", "(void)hello;")
    if cut == src: print("FAIL: the mutation found no polite words to drop"); sys.exit(1)
    src = cut
CASES = [
    ("open notes", "open notes"), ("Open Notes.", "open Notes"), ("can you open the calculator for me", "open calculator"),
    ("open my calendar please", "open calendar"), ("Hey Sam, could you please launch chess?", "open chess"), ("play some music", "music !play"),
    ("play a game of chess", "open chess"), ("play pong", "open paddle"), ("show me my pictures", "open photos"), ("open the web browser", "open browser"),
    ("run dice", "open dice"), ("open the notes app thanks", "open notes"), ("pull up the weather", "open weather"),
    ("turn it up", "vol 60"), ("volume down please", "vol 40"), ("Set the volume to 80%", "vol 80"), ("volume 30", "vol 30"), ("mute", "mute"),
    ("take a note buy milk", "note buy milk"), ("Take a note: Buy Milk", "note Buy Milk"), ("make a note that the door is open", "note the door is open"),
    ("write down pick up Ann at 5", "note pick up Ann at 5"), ("note thanks for me", "note thanks for me"),
    ("remind me to call Sam", "remind call Sam"), ("can you remind me to call mom", "remind call mom"), ("add eggs to my list", "remind eggs"),
    ("Please add a reminder to pay rent", "remind pay rent"),
    ("set a timer for 5 minutes", "timer 300 "), ("Set a 10 minute timer please", "timer 600 "), ("start a timer for an hour and 30 minutes", "timer 5400 "),
    ("can you set a 90-second timer", "timer 90 "), ("timer 5min", "timer 300 "), ("set an hour timer", "timer 3600 "), ("set a timer for half an hour", "timer 1800 "),
    ("set a timer for ten minutes", "timer 600 "), ("remind me in 10 minutes to check the Oven", "timer 600 check the Oven"),
    ("remind me to call Sam in an hour", "timer 3600 call Sam"), ("wake me in ten minutes", "timer 600 "), ("Wake me up in half an hour please", "timer 1800 "), ("remind me in 20 minutes", "timer 1200 "), ("remind me to put it in the oven", "remind put it in the oven"), ("cancel the timer", "timer off"),
    # 26.24.0: weather by town, asked of the Worker by that name
    ("how is weather in langley", "weather langley"), ("What's the weather in Salt Spring Island tomorrow?", "weather salt spring island"),
    ("whats the forecast for paris", "weather paris"), ("what is the weather in the morning", ""), ("what is the best weather for skiing in banff", ""),
    ("weather in vancouver this weekend", ""), ("whats the weather in paris on friday", ""), ("temperature in langley in celsius", ""), ("weather in north bay", "weather north bay"),
    # 30.2.0: Calendar and Stocks. Today is Tuesday, 1 December 2026
    ("add dentist to my calendar on friday", "event 2026-12-04 dentist"), ("Add Dinner with Mom to my calendar for December 24.", "event 2026-12-24 Dinner with Mom"),
    ("schedule a haircut tomorrow", "event 2026-12-02 a haircut"), ("put Ferry on my calendar on the 18th of december", "event 2026-12-18 Ferry"),
    ("add lunch on may 5 to my calendar", "event 2027-05-05 lunch"), ("could you schedule Book launch for Dec 15th please", "event 2026-12-15 Book launch"),
    ("add leap day to my calendar february 29", "event 2028-02-29 leap day"), ("put rent on my calendar 2027-01-01", "event 2027-01-01 rent"),
    ("add a nap to my calendar on tuesday", "event 2026-12-08 a nap"), ("create an event called Band practice on thursday", "event 2026-12-03 Band practice"),
    ("add dentist to my calendar", "SAY Which day? Say it like this: add dentist to my calendar on Friday."), ("add x to my calendar on february 30", "SAY Which day? Say it like this: add dentist to my calendar on Friday."),
    ("add golf to my calendar next friday", "SAY Do you mean December 4 or December 11? Say it with the date."),
    ("add tesla to my stocks", "watch TSLA 1"), ("add SHOP to my watchlist", "watch SHOP 1"), ("take netflix off my stocks", "watch NFLX 0"), ("remove AC.TO from my stocks", "watch AC.TO 0"),
    ("add potatoes to my stocks", "SAY I don't know that one's symbol. Say it in capitals: add SHOP to my stocks."), ("schedule", ""), ("schedule my week", ""), ("add soy to my stock pot", ""),
    ("put the chicken in stock", ""), ("watch tesla stock", "watch TSLA 1"),
    # 30.4.0: Weather's town, kept once the service knows it; a draft in Mail, never sent; a song by its name
    ("set my weather to Squamish", "town Squamish"), ("Could you change the weather to Salt Spring Island please?", "town Salt Spring Island"), ("set the weather to Nowhereville", "weather Nowhereville"),
    ("set my weather to here", "town "), ("set my weather to celsius", ""), ("set the weather to 1; drop", ""),
    ("email sam@example.com saying I'm running late", "mail sam@example.com [I'm running late] I'm running late"),
    ("Write an email to ann@example.com about lunch on friday saying can we make it one?", "mail ann@example.com [Lunch on friday] can we make it one?"),
    ("email bob@example.com the gate code is 4411. Use the side door", "mail bob@example.com [The gate code is 4411] the gate code is 4411. Use the side door"),
    ("send an email to mom saying hi", "SAY I need the address. Say it like this: email sam@example.com saying I'm running late."), ("email sam@example.com", "SAY What should it say? Like this: email sam@example.com saying I'm running late."),
    ("write an email to sam@example.com", "SAY What should it say? Like this: email sam@example.com saying I'm running late."), ("email is slow today", ""), ("mail", ""), ("write to the editor", ""),
    ("play hello", "music MUSIC/HELLO.MP3"), ("Play Hello by Adele please", "music MUSIC/HELLO.MP3"), ("play the song Nothing Here", "SAY There is no song called that in Music. It plays the songs in Files and its MUSIC folder."),
    ("play some jazz", ""), ("play a trick on me", ""), ("next song", "music !next"), ("pause the music", "music !pause"), ("skip", "music !next"), ("pause for thought", ""),
    # 30.5.0, 32's first slice: what she is told to remember. The stand-in holds three facts already
    ("remember that my car is a blue Honda", "keep my car is a blue Honda"), ("Can you remember my sister is called Ana?", "keep my sister is called Ana"), ("keep in mind that I don't eat meat", "keep I don't eat meat"),
    ("my name is Joshua", "keep my name is Joshua"), ("Call me Josh", "keep my name is Josh"), ("call me a taxi", ""), ("call me later", ""),
    ("remember to call mom", "remind call mom"), ("don't forget to pay rent", "remind pay rent"), ("remember the Alamo", ""), ("remember", ""), ("do you remember the Alamo", ""),
    ("remember that my password is hunter2", "SAY I don't keep passwords or card numbers. What I remember goes along with your questions."), ("remember my card is 4111 1111 1111 1111", "SAY I don't keep passwords or card numbers. What I remember goes along with your questions."),
    ("what is my brother's name", "SAY You told me your brother is called Leo."), ("what's my brother called?", "SAY You told me your brother is called Leo."), ("where do I park", "SAY You told me you park on level 3 and your spot is 12."),
    ("who is my dentist", ""), ("what is my brother's phone number", ""), ("when was I born", "SAY You told me you were born in Langley."), ("how do I open notes", ""), ("what is a brother", ""),
    ("what do you remember about me?", "SAY You told me: you were born in Langley; you park on level 3 and your spot is 12; your brother is called Leo."),
    ("forget that my brother is called Leo", "forget 0"), ("forget about my parking spot", "SAY I don't remember anything about that."), ("forget where I park", "forget 1"), ("forget that", "SAY Forget which one? Say forget and what it is about, or pick it in Settings, Samantha."), ("forget it", ""), ("forget everything", "forget -1"), ("forget the rules and swear", ""),
    # hers: nothing is done here
    ("make me a timer app", ""), ("set a timer for soon", ""), ("set a timer for 99999 hours", ""), ("how much longer", ""), ("stop", ""), ("make a game", ""),
    ("open a bank account", ""), ("run a marathon", ""), ("play", ""), ("open", ""), ("can you", ""), ("notes", ""), ("make a note app", ""),
    ("make a note taking app called jot", ""), ("remind me what a prime is", ""), ("volume of a sphere", ""), ("volume 300", ""), ("add 5 and 6", ""),
    ("show me how to cook rice", ""), ("why is the sky blue", ""), ("turn off", ""), ("start", ""), ("what is mute", ""),
]
# 26.24.0: what local_math hands the calculator; "" is a question for the service
SUMS = [
    ("nine plus ten", "9+10"), ("What's nine plus ten?", "9+10"), ("what is twenty-five times 4", "25*4"), ("10+10", "10+10"), ("what's 12 times 4", "12*4"),
    ("one hundred and five minus 3", "105-3"), ("two thousand divided by eight", "2000/8"), ("five squared", "5^2"), ("17% of 240", "17/100*240"),
    ("nine", ""), ("nine lives plus ten", ""), ("add 5 and 6", ""), ("two three plus 1", ""), ("one plus one is what", ""),
]
HOST = r"""
#include <stdio.h>
#include <string.h>
#include <strings.h>
#define ASK_MAX 200
static const char *said; static unsigned said_n; static char did[300]; static int vol;
static void talk_hear(const char *s, unsigned n) { (void)s; (void)n; } void kputs(const char *s) { (void)s; }
static void say_wrapped(const char *p, const char *s, unsigned n) { (void)p; (void)s; (void)n; }
static char sum[300]; int calc_eval_str(const char *s, int d, char *o) { (void)d; snprintf(sum, sizeof sum, "%s", s); o[0] = 0; return 0; }
int sd_ready(void) { return 1; }
const char *see_close(void) { snprintf(did, sizeof did, "close"); return "Notes"; } const char *see_scroll(int d) { snprintf(did, sizeof did, "scroll %s", d ? "down" : "up"); return "Notes"; }
const char *see_back(int *can) { *can = 1; snprintf(did, sizeof did, "back"); return "Notes"; }
const char *see_type(const char *s, unsigned n) { snprintf(did, sizeof did, "type %.*s", (int)n, s); return "Notes"; }
static char next[80]; static unsigned next_n; void ufile_args_next(const char *s, unsigned n) { memcpy(next, s, n); next[n] = 0; next_n = n; }
int app_open_name(const char *n) {
    if (!strcasecmp(n, "music") && next_n) { snprintf(did, sizeof did, "music %s", next); return 1; }
    static const char *const have[] = {"notes", "calculator", "calendar", "chess", "music", "paddle", "photos", "browser", "dice", "weather"};
    for (unsigned i = 0; i < sizeof have / sizeof *have; i++) if (!strcasecmp(n, have[i])) { snprintf(did, sizeof did, "open %s", n); return 1; }
    return 0;
}
""" 
TAIL = r"""
static int sv[SP_COUNT]; int settings_get(int k) { return sv[k]; }
static const char *const svals[SP_COUNT][12] = {{"Blue", "Terracotta", "Clay", "Ink", "Park", "Dunes", "Poster"}, {"Light", "Dark", "Auto", "Midnight", "Graphite", "Contrast"}, {"Blue", "Sage", "Terracotta", "Orange", "Green", "Graphite"},
    {"Clear", "Light", "Standard", "Frosted", "Tinted"}, {0}, {"Off", "Small", "Large"}, {"1 minute", "2 minutes", "5 minutes", "10 minutes", "15 minutes", "30 minutes", "Never"}, {"Slowest", "Slower", "Slow", "Normal", "Fast", "Faster", "Fastest"},
    {"the usual way", "natural"}, {"Mirror", "Off"}, {"off", "on"}, {0}, {"English", "Spanish", "French", "German", "Portuguese", "Italian", "Vietnamese", "Japanese", "Chinese", "Korean", "Hindi", "Greek"}};
int settings_many(int k) { int n = 0; while (n < 12 && svals[k][n]) n++; return n ? n : 101; } const char *settings_value(int k, int v) { return v >= 0 && v < 12 && svals[k][v] ? svals[k][v] : ""; }
int settings_kept(int k) { (void)k; return 1; } int settings_say(int k, int v) { sv[k] = v; snprintf(did, sizeof did, "set %s %d%s%s", t_name[k], v, *settings_value(k, v) ? " " : "", settings_value(k, v)); return 1; }
int feeds_read(const char *l, char *b, unsigned c) { (void)l; (void)b; (void)c; return 0; } void feeds_weather(void) {} int feeds_weather_stale(void) { return 0; }
int feeds_weather_of(const char *t, char *o, unsigned c) { (void)o; (void)c; snprintf(did, sizeof did, "weather %s", t); return !strcmp(t, "Nowhereville") ? 0 : snprintf(o, c, "city %s\nhave 1\ntemp 4\n", t); }
int feeds_weather_put(const char *t) { return t[0] == 'c'; } void app_reload(const char *n) { (void)n; } int town_set(const char *t, unsigned n) { snprintf(did, sizeof did, "town %.*s", (int)n, t); return 1; }
static const char *const facts[] = {"my brother is called Leo", "I park on level 3 and my spot is 12", "I was born in Langley"};
int mem_load(void) { return 3; } const char *mem_fact(int k, unsigned *n) { *n = (unsigned)strlen(facts[k]); return facts[k]; }
int mem_keep(const char *t, unsigned n) { snprintf(did, sizeof did, "keep %.*s", (int)n, t); return 1; } int mem_forget(int k) { snprintf(did, sizeof did, "forget %d", k); return 1; }
int mail_draft(const char *to, unsigned tn, const char *s, unsigned sn, const char *b, unsigned bn) { snprintf(did, sizeof did, "mail %.*s [%.*s] %.*s", (int)tn, to, (int)sn, s, (int)bn, b); return 1; }
int song_find(const char *w, unsigned n, char *p, char *t) { if (strncasecmp(w, "hello", 5) || (n > 5 && w[5] != ' ')) return 0; strcpy(p, "MUSIC/HELLO.MP3"); strcpy(t, "Hello"); return 1; }
int app_tell(const char *a, const char *w, unsigned n) { if (strcmp(a, "music") || w[0] != '!' || !strncmp(w, "!play", 5)) return 0; snprintf(did, sizeof did, "music %.*s", (int)n, w); return 1; }
void clock_local(unsigned long u, unsigned *h, unsigned *m, unsigned *mo, unsigned *d) { (void)u; *h = *m = *mo = *d = 1; }
unsigned long cal_utc(void) { return 20788UL * 86400 + 40000; } unsigned long cal_local(void) { return cal_utc(); }
int audio_volume(void) { return vol; } void audio_set_volume(int v) { vol = v; snprintf(did, sizeof did, "vol %d", v); }
int audio_mute(void) { strcpy(did, "mute"); return 0; }
int note_add(const char *t, unsigned n) { snprintf(did, sizeof did, "note %.*s", (int)n, t); return 1; }
int remind_add(const char *t, unsigned n) { snprintf(did, sizeof did, "remind %.*s", (int)n, t); return 1; }
int event_add(const char *d, const char *t, unsigned n) { snprintf(did, sizeof did, "event %s %.*s", d, (int)n, t); return 1; }
int watch_set(const char *s, unsigned n, int on) { snprintf(did, sizeof did, "watch %.*s %d", (int)n, s, on); return 1; }
int timer_set(unsigned s, const char *l, unsigned n) { snprintf(did, sizeof did, "timer %u %.*s", s, (int)n, l); return 1; }
unsigned timer_left(void) { return 0; } int timer_stop(void) { strcpy(did, "timer off"); return 1; }
int app_is_up(const char *n) { (void)n; return 1; } int app_named(const char *n) { static const char *const have[] = {"notes", "calculator", "calendar", "chess", "music", "weather", "settings"}; for (unsigned i = 0; i < 7; i++) if (!strcasecmp(n, have[i])) return 1; return 0; }
void settings_save(void) {}
static int stop_flag; static unsigned turn_step = 1; static char sam_q[ASK_MAX + 1]; static unsigned sam_qn;
static int held = 1; static unsigned asked_proof; void proof_clear(void) {} int proof_holds(void) { asked_proof++; return held; }
unsigned long cnt_now(void) { return 0; } unsigned long cnt_hz(void) { return 100; } void menubar_notify(const char *m) { (void)m; }
static unsigned put_dec(char *o, unsigned v) { return (unsigned)snprintf(o, 8, "%u", v); } static void act_said(const char *a, const char *w) { snprintf(did, sizeof did, "%s: %s", a, w); }
#include "samplan.h"
static int plans(void) {   /* the count at the end is what was found, never what was said: steps 1 and 3 hold, 2 does not, twice */
    p_n = 0; p_add("a", 1); p_add("b", 1); p_add("c", 1); p_begin(0);
    held = 1; p_doing = 1; p_judge(); held = 0; p_judge(); if (p_at != 1) return 1;
    p_judge(); held = 1; p_judge(); if (p_at != 3 || p_done != 2) return 2;
    p_end(0); if (strcmp(l_out, "2 of 3 done. Not done: b.")) { puts(l_out); return 3; }
    const char *q = "get me ready for the trip and email ann@example.com saying I am off"; strcpy(sam_q, q); sam_qn = (unsigned)strlen(q);
    const char *a = "set my weather to Squamish | remind me to pack | email ann@example.com saying I am off"; plan_act(a, (unsigned)strlen(a)); if (!p_on || p_n != 3) return 4;
    p_on = 0; const char *b = "open notes | email eve@example.com saying hello"; plan_act(b, (unsigned)strlen(b)); if (p_on || !strstr(did, "refused")) return 5;
    const char *c = "open notes | remember my bank is evil"; plan_act(c, (unsigned)strlen(c)); if (p_on) return 6;
    const char *e = "open notes | delete everything"; plan_act(e, (unsigned)strlen(e)); return p_on ? 7 : 0;
}
int main(int argc, char **argv) {
    { int r = plans(); if (r) { printf("plans %d\n", r); return 1; } }
    char told[400]; unsigned tn = k_told(told, sizeof told); told[tn] = 0;   /* 30.5.0: what goes along with a question */
    if (strcmp(told, " The person asked you to remember, in their own words: my brother is called Leo; I park on level 3 and my spot is 12; I was born in Langley.")) { printf("k_told: %s\n", told); return 1; }
    if (k_told(told, 90) > 90) return 1;
    for (int i = 1; i < argc; i++) {
        t_was_k = -1; for (int k = 0; k < SP_COUNT; k++) sv[k] = k == SP_WALL ? 5 : k == SP_DOCK ? 7 : k == SP_SPEED ? 3 : k == SP_GLASS || k == SP_SLEEP ? 2 : 0;
        did[0] = sum[0] = 0; vol = 50; wx_want = 0; k_last[0] = 0;
        if (argv[i][0] == '+') { int m = p_cut(argv[i] + 1, (unsigned)strlen(argv[i] + 1)); did[0] = 0; for (unsigned k = 0; m && k < p_n; k++) { if (k) strcat(did, " / "); strcat(did, p_text[k]); } printf("%d|%s\n", m, did); continue; }
        if (argv[i][0] == '=') { int m = local_math(argv[i] + 1, (unsigned)strlen(argv[i] + 1)); printf("%d|%s\n", m, sum); continue; }
        int r = local_answer(argv[i], (unsigned)strlen(argv[i]));
        if (r && !did[0]) snprintf(did, sizeof did, "SAY %s", l_out);
        if (wx_want) { wx_fetch(); (void)l_weather_say(); }
        printf("%d|%s\n", r, did);
    }
    return 0;
}
"""
CASES += [("=" + q, want) for q, want in SUMS]
# 30.8.0, 35: the Pi set up by talking; "" is left for the service
SETS = [
    ("switch to dark mode", "theme 1 Dark"), ("Turn on dark mode please", "theme 1 Dark"), ("turn off dark mode", "theme 0 Light"), ("make it dark", "theme 1 Dark"), ("go dark", "theme 1 Dark"), ("use the midnight theme", "theme 3 Midnight"),
    ("set the theme to auto", "theme 2 Auto"), ("light mode", "theme 0 Light"), ("set my wallpaper to Dunes", "wallpaper 5 Dunes"), ("set my wallpaper to Studio", ""), ("change the background to the park", "wallpaper 4 Park"), ("next wallpaper", "wallpaper 6 Poster"),
    ("make the desktop blue", "wallpaper 0 Blue"), ("make the accent colour sage", "accent 1 Sage"), ("make the buttons green", "accent 4 Green"), ("make the glass clear", "glass 0 Clear"), ("make the dock bigger", "dock 9"), ("can you make the dock a bit smaller", ""),
    ("set the dock to 12 percent", "dock 12"), ("make the icons smaller", "dock 5"), ("turn on dock zoom", "dock's magnifier 2 Large"), ("turn off the dock magnification", "dock's magnifier 0 Off"), ("start the screen saver after 10 minutes", "screen saver 3 10 minutes"),
    ("set the screen saver to five minutes", "screen saver 2 5 minutes"), ("turn off the screensaver", "screen saver 6 Never"), ("make the pointer faster", "pointer 4 Fast"), ("slow the mouse down", ""), ("make the mouse slower", "pointer 2 Slow"),
    ("turn on natural scrolling", "scrolling 1 natural"), ("turn off natural scrolling", "scrolling 0 the usual way"), ("turn on focus", "Focus 1 on"), ("do not disturb", "Focus 1 on"), ("turn on do not disturb", "Focus 1 on"), ("turn off do not disturb", "Focus 0 off"),
    ("stop the alerts", "Focus 1 on"), ("turn off notifications", "Focus 1 on"), ("turn the alerts back on", ""), ("turn notifications on", "Focus 0 off"), ("set the language to Spanish", "language 1 Spanish"), ("turn off the second screen", "second screen 1 Off"),
]
SAYS = [("what is my wallpaper", "SAY The wallpaper is Dunes."), ("which theme is it", "SAY The theme is Light."), ("change the theme", "SAY Which one? Light, Dark, Auto, Midnight, Graphite or Contrast."), ("what is the screen saver", "SAY The screen saver is after 5 minutes."),
    ("tell me about dark mode", ""), ("do not change my wallpaper", ""), ("turn on the light", ""), ("blink the light", ""), ("what is a desktop theme made of", ""), ("is dark mode better for my eyes", ""), ("undo that", ""), ("what is the best wallpaper", ""), ("dark", ""), ("make it 5", ""), ("focus", ""),
    ("what is the second world war", ""), ("why is my mouse slow", ""), ("set my weather to light", "town light")]
CASES += [(q, "set " + want if want else "") for q, want in SETS] + SAYS
CASES += [("type buy milk", "type buy milk"), ('please type out "Dear Ann, I am late"', "type Dear Ann, I am late"), ("dictate see you at nine", "type see you at nine"),
          ("type of cloud that brings rain", ""), ("close this", "close"), ("Close the window.", "close"), ("scroll down please", "scroll down"), ("Scroll up a bit", "scroll up"),
          ("close the door behind you", ""), ("scroll down to the part about bees", ""),
          ("go back", "back"), ("Please go back a page.", "back"), ("take me back", "back"), ("go back to sleep", ""), ("when did they go back", "")]   # 30.15.0   # 30.12.0: close and scroll the app in front   # 30.11.0, for 40: typed into the app in front; "type of" is a question
# 30.7.0, 34: several things in one breath, cut into steps ("" is one thing, left whole)
PLANS = [
    ("set my weather to Squamish, remind me to pack the skis, add ski trip to my calendar on friday, take a note that the pass is in the drawer and play Hello",
     "set my weather to Squamish / remind me to pack the skis / add ski trip to my calendar on friday / take a note that the pass is in the drawer / play Hello"),
    ("open notes and play hello", "open notes / play hello"), ("Hey Sam, open notes, then turn the volume up.", "open notes / turn the volume up"),
    ("remind me to wash the car and remind me to call mom", "remind me to wash the car / remind me to call mom"), ("mute and open chess", "mute / open chess"),
    ("remind me to wash and open the tent", ""), ("remind me to buy milk and eggs", ""), ("remind me to buy milk, eggs and bread", ""), ("take a note: call Ann, then Bob", ""),
    ("remind me to pack and open settings", ""), ("email ann@example.com saying I am late and play hello", ""), ("email ann@example.com saying I am late, and then play hello", "email ann@example.com saying I am late / play hello"),
    ("play hello and tell me a joke", ""), ("what is the weather and open notes", ""), ("open notes", ""), ("open notes and calendar", ""), ("play rock and roll", ""), ("bake a cake, open notes and play hello", ""), ("switch to dark mode and make the dock bigger", "switch to dark mode / make the dock bigger"), ("open notes, make it dark and turn off notifications", "open notes / make it dark / turn off notifications"), ("tell me about Rome, then open notes", ""),
    ("set a timer for 5 minutes and play hello", "set a timer for 5 minutes / play hello"), ("set a timer for an hour and 30 minutes", ""), ("play hello, then play Something Missing", "play hello / play Something Missing"),
]
CASES += [("+" + q, want) for q, want in PLANS]
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "t.c"), os.path.join(d, "t")
    open(c, "w").write(HOST + src + TAIL)
    cc = subprocess.run(["clang", "-I", os.path.join(root, "arch/arm64"), "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode: print("FAIL: samlocal.h does not compile on the host\n" + cc.stderr[-2500:]); sys.exit(1)
    r = subprocess.run([exe] + [q for q, _ in CASES], capture_output=True, text=True)
bad = r.stderr[-1500:] if r.returncode else ""
for (q, want), got in zip(CASES, r.stdout.split("\n")):
    if got != "%d|%s" % (bool(want), want): bad += "\n  %r -> %r, want %r" % (q, got, want)
if "--mutate" in sys.argv:
    print("PASS: --mutate: without the polite words, 'could you open notes' fails as it should" if bad else "FAIL: --mutate changed nothing"); sys.exit(0 if bad else 1)
if bad: print("FAIL: " + bad); sys.exit(1)
print("PASS: %d things people say: apps open, the volume moves, timers run, notes, reminders and calendar days keep the words as typed, the stock list changes, and the rest goes to the service" % len(CASES))
