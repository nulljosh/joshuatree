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
    ("open my calendar please", "open calendar"), ("Hey Sam, could you please launch chess?", "open chess"), ("play some music", "open music"),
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
    ("remind me to call Sam in an hour", "timer 3600 call Sam"), ("remind me to put it in the oven", "remind put it in the oven"), ("cancel the timer", "timer off"),
    # 26.21.0: weather by town, asked of the Worker by that name
    ("how is weather in langley", "weather langley"), ("What's the weather in Salt Spring Island tomorrow?", "weather salt spring island"),
    ("whats the forecast for paris", "weather paris"), ("what is the weather in the morning", ""), ("what is the best weather for skiing in banff", ""),
    ("weather in vancouver this weekend", ""), ("whats the weather in paris on friday", ""), ("temperature in langley in celsius", ""), ("weather in north bay", "weather north bay"),
    # hers: nothing is done here
    ("make me a timer app", ""), ("set a timer for soon", ""), ("set a timer for 99999 hours", ""), ("how much longer", ""), ("stop", ""), ("make a game", ""),
    ("open a bank account", ""), ("run a marathon", ""), ("play", ""), ("open", ""), ("can you", ""), ("notes", ""), ("make a note app", ""),
    ("make a note taking app called jot", ""), ("remind me what a prime is", ""), ("volume of a sphere", ""), ("volume 300", ""), ("add 5 and 6", ""),
    ("show me how to cook rice", ""), ("why is the sky blue", ""), ("turn off", ""), ("start", ""), ("what is mute", ""),
]
# 26.21.0: what local_math hands the calculator; "" is a question for the service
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
void kputs(const char *s) { (void)s; }
static void say_wrapped(const char *p, const char *s, unsigned n) { (void)p; (void)s; (void)n; }
static char sum[300]; int calc_eval_str(const char *s, int d, char *o) { (void)d; snprintf(sum, sizeof sum, "%s", s); o[0] = 0; return 0; }
int sd_ready(void) { return 1; }
int app_open_name(const char *n) {
    static const char *const have[] = {"notes", "calculator", "calendar", "chess", "music", "paddle", "photos", "browser", "dice", "weather"};
    for (unsigned i = 0; i < sizeof have / sizeof *have; i++) if (!strcasecmp(n, have[i])) { snprintf(did, sizeof did, "open %s", n); return 1; }
    return 0;
}
""" 
TAIL = r"""
int feeds_read(const char *l, char *b, unsigned c) { (void)l; (void)b; (void)c; return 0; } void feeds_weather(void) {} int feeds_weather_stale(void) { return 0; }
int feeds_weather_of(const char *t, char *o, unsigned c) { (void)o; (void)c; snprintf(did, sizeof did, "weather %s", t); return 0; }
void clock_local(unsigned long u, unsigned *h, unsigned *m, unsigned *mo, unsigned *d) { (void)u; *h = *m = *mo = *d = 1; }
unsigned long cal_utc(void) { return 0; } unsigned long cal_local(void) { return 0; }
int audio_volume(void) { return vol; } void audio_set_volume(int v) { vol = v; snprintf(did, sizeof did, "vol %d", v); }
int audio_mute(void) { strcpy(did, "mute"); return 0; }
int note_add(const char *t, unsigned n) { snprintf(did, sizeof did, "note %.*s", (int)n, t); return 1; }
int remind_add(const char *t, unsigned n) { snprintf(did, sizeof did, "remind %.*s", (int)n, t); return 1; }
int timer_set(unsigned s, const char *l, unsigned n) { snprintf(did, sizeof did, "timer %u %.*s", s, (int)n, l); return 1; }
unsigned timer_left(void) { return 0; } int timer_stop(void) { strcpy(did, "timer off"); return 1; }
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        did[0] = sum[0] = 0; vol = 50; wx_want = 0;
        if (argv[i][0] == '=') { int m = local_math(argv[i] + 1, (unsigned)strlen(argv[i] + 1)); printf("%d|%s\n", m, sum); continue; }
        int r = local_answer(argv[i], (unsigned)strlen(argv[i]));
        if (wx_want) { wx_fetch(); (void)l_weather_say(); }
        printf("%d|%s\n", r, did);
    }
    return 0;
}
"""
CASES += [("=" + q, want) for q, want in SUMS]
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "t.c"), os.path.join(d, "t")
    open(c, "w").write(HOST + src + TAIL)
    cc = subprocess.run(["clang", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", c, "-o", exe], capture_output=True, text=True)
    if cc.returncode: print("FAIL: samlocal.h does not compile on the host\n" + cc.stderr[-2500:]); sys.exit(1)
    r = subprocess.run([exe] + [q for q, _ in CASES], capture_output=True, text=True)
bad = r.stderr[-1500:] if r.returncode else ""
for (q, want), got in zip(CASES, r.stdout.split("\n")):
    if got != "%d|%s" % (bool(want), want): bad += "\n  %r -> %r, want %r" % (q, got, want)
if "--mutate" in sys.argv:
    print("PASS: --mutate: without the polite words, 'could you open notes' fails as it should" if bad else "FAIL: --mutate changed nothing"); sys.exit(0 if bad else 1)
if bad: print("FAIL: " + bad); sys.exit(1)
print("PASS: %d things people say: apps open, the volume moves, timers run, notes and reminders keep the words as typed, and the rest goes to the service" % len(CASES))
