/* Claude in the Terminal. The bottom row of the Terminal window (its dock tile, or F1) is a one-line editor behind a zsh style prompt, `joshua@tree % ` (`NAME@tree % ` once someone is signed in):
   typed keys land there, Backspace takes one back, Enter runs the line. `browse`, `open N` and `llm` are commands, and so is
   `sam QUESTION`: since 14.1 the Pi asks the AI service itself over its own HTTPS (direct_post, samdirect.h: the card's
   JT/SAMANTHA.TXT, else Turing's hosted Samantha), with no Mac in the way (16.0.0: the Mac relay is gone). Everything a command prints goes into the Terminal, above the prompt, wrapped to 53 columns (the house
   rule, so a photo of the Pi screen and the UART log read the same); the Console only keeps logs (docs/GUIDE.md).
   No app, no ring 3: the kernel asks.

   Enter hands the line to cmd.c's cmd_run; this file answers what is not a browser command. Every outcome is one short
   honest line: `samantha: asking HOST`, `samantha: no service`, `samantha: no network` (no DHCP lease: on a Pi that
   means Wi-Fi has not joined yet), `samantha: HOST said N`, `sam: no answer in 30s`. The Pi keeps the conversation for
   the service, which keeps none, so a follow-up question knows what came before.
   An answer may end with actions for the Pi ([[note TEXT]], [[browse URL]] and the rest: see take_actions); the Pi
   runs them and sends what they printed back as the next turn, up to AGENT_STEPS times (docs/GUIDE.md).

   `sam` never blocks the prompt. The command only queues the question; ask_poll starts it on the next pass of the main
   loop, and while it waits on the network (drivers/net.c calls net_idle once a pass in every client wait loop) ask_service
   polls the keyboard and runs any line typed meanwhile at once, so the answer lands on a fresh line above the prompt
   whenever it arrives. Only one request flies at a time. Commands that need the one TCP connection or the heap (browse,
   open, llm, ...) are refused with a short line until she answers (cmd.c).

   `sam` with no question opens the chat view (docs/GUIDE.md): the Terminal window becomes a header, a scrolling history
   of your lines and hers, and an input row. Each line goes through the same sam_command as `sam QUESTION`, so sums, the
   slash commands and the service behave alike; her output is captured into the history instead of the Terminal's log. Esc or
   /quit goes back to the shell (after her answer, when one is in flight). Every drawn line is also written to the UART as
   `tui| ...` so a headless check reads the screen. */
#include "lang.h"
#include "../../drivers/net.h"
#include "../../drivers/http.h"
#include "tls.h"
#include "sam_cfg.h"
#include "emmc.h"
#include "accounts.h"
#include "login.h"
#include "home.h"
#include "snap.h"
int sudo_may_write(void);   /* sudo.c: no accounts, or the signed-in user is an admin */
#include "../../drivers/fat.h"

/* JT/SAMANTHA.TXT names the speech service (samdirect.h), JT/WIFI.TXT the network. Read once the card is up. */
#include "samdirect.h"
static int card_keys_read, card_wifi;
static struct samd_service card_svc[SAMD_SERVICES]; static int card_svc_ok, card_svc_bad;   /* 15.2.0: JT/SAMANTHA.TXT, where `sam` asks (samdirect.h); ok: how many it names (30.38.0); bad: there but not well formed */
static void tok_load(void) {
    if (card_keys_read || !sd_ready()) return;
    card_keys_read = 1;
    static char b[2048];
    if (!sd_enter_jt(0)) return;
    int r = fat_read_file("SAMANTHA.TXT", b, SAMD_FILE_MAX);
    if (r > 0) { card_svc_ok = r < SAMD_FILE_MAX ? samd_parse_all(b, (unsigned)r, card_svc, SAMD_SERVICES) : 0; card_svc_bad = !card_svc_ok; }
    card_wifi = fat_read_file("WIFI.TXT", b, 8) > 0;
    for (int i = 0; i < (int)sizeof b; i++) ((volatile char *)b)[i] = 0;
    fat_chdir("..");
}
static const struct samd_service *sam_service(void);   /* below: where `sam` asks, the card's SAMANTHA.TXT or the hosted default */
/* update.c: 1 when replacing this kernel with a release image would lose a key only the kernel holds (a built-in Wi-Fi
   network with no copy on the card). */
int wifi_built_in(void);   /* wifi.c */
int ask_keys_only_in_kernel(void) {
    tok_load();
    return wifi_built_in() && !card_wifi;
}

void kputs(const char *s);                     /* main.c */
static void (*const real_puts)(const char *) = kputs;   /* the Terminal's own printer, before kputs means cmd_out below */
extern void (*cmd_out)(const char *s);         /* cmd.c: where this line's output goes */
void cmd_dec(unsigned v);
void cmd_run(const char *q, unsigned n, void (*out)(const char *));
#define kputs cmd_out
#define kdec cmd_dec
int con_columns(void);
void con_prompt(const char *s, unsigned n);
void term_output(int on);   /* main.c: what a command prints goes to the Terminal */
void *kmalloc(unsigned n);
unsigned int ticks(void);            /* ip.c: 100 a second */
unsigned long heap_mark(void);
unsigned long net_clock_utc(void);   /* ip.c: seconds since 1970, 0 until the network set it */
int wifi_signal_level(void);         /* wifi.c: 1 to 3 */
void heap_release(unsigned long m);
void led_blink(unsigned times);      /* main.c, Pi only: the green light, through the firmware mailbox */

#include "nettask.h"
static void ask_service(void);
static unsigned poll_depth;   /* how many commands or answers are printing to the Terminal, one inside another */
extern void (*net_idle)(void);   /* drivers/net.c */
#define ASK_MAX 200          /* one question, so the JSON body stays small */
#define ASK_WIDTH 53         /* the Pi console rule: every printed line fits a 53-column row */
#define ASK_TICKS 3000       /* 30 s at 100 Hz: no answer by then and `sam` stops waiting (the board once took 2 to 3 minutes) */
#define ASK_SECS 30
#define REPLY_MAX 8192       /* the longest answer kept */

#define MODEL_MAX 32
struct ask_context {
    char line[ASK_MAX + 1], question[ASK_MAX + 1], last_name[MODEL_MAX + 1];
    unsigned len, qlen, steps_total;
    int pending, direct_state;   /* direct_state: the service, 0 not tried, 1 answered last time, 2 did not */
    struct samd_hist hist;   /* 15.2.0: the conversation with the service, which keeps none (samdirect.h) */
};
static struct ask_context contexts[2];
static struct ask_context *ac = &contexts[0];
static int shift;
/* A request keeps its session and output target until it finishes or is stopped. */
static int sam_state;        /* 0 idle, 1 queued by `sam`, 2 waiting on the service (26.24.0: beside the desktop, sam_net) */
static int tui_on, tui_quit;         /* the chat view has the window; leave it when the question in flight ends */
static unsigned tui_n, tui_up;       /* history lines held; how many lines the view is scrolled back from the newest */
void sam_command(const char *q, unsigned n);
static void voice_fetch(const char *t, unsigned k);   /* [[say]]: her voice from the service */
static int voice_keeps;                                /* 30.20.0, reader_speak: this clip is a label, kept on the card */
static int vm_key(unsigned code, unsigned value);
static int vm_state;
static void vm_poll(void);
static int talk_on, talk_heard, talk_turn; static unsigned talk_n;
static void talk_hush(void), talk_begin(void), talk_set(int on);
static int starts(const char *s, unsigned n, const char *w);
static void talk_hear(const char *s, unsigned n);   /* samvoice.h: her answers, out loud */
static void hear_hush(void);
unsigned hear_fake(short *pcm, unsigned max);   /* main.c */
static void tui_enter(void);
static void tui_paint(int full);
static void tui_escape(void);
static void tui_submit(void);
static void tui_move(int up);
static void prompt_row(const char *s, unsigned n);   /* the bottom row: the shell prompt, or the chat view's */
void tui_log(const char *s);       /* main.c: a line to the UART only */
int term_front(void);              /* pointer.c: the Terminal is in front */
int con_rows_total(void);          /* main.c: text rows in the Terminal window, 0 when there is no window to draw in */
void con_tui_begin(void);
void con_tui_rows(const char *const *rows, const unsigned char *mine, unsigned n);
void con_tui_input(const char *p, const char *s, unsigned n);
void con_tui_end(void); void sam_fill(int on);   /* windows.c: her window fills the screen, and the Terminal's goes back */
static int pw_on;            /* a password prompt is up (cmd.c asked for one): see ask_password */
static char pw_label[56];
static char sam_q[ASK_MAX + 1];
static unsigned sam_qn;
int ask_select(unsigned pane) {
    if (pane >= 2 || ac->pending || sam_state || tui_on || pw_on) return 0;
    ac = &contexts[pane];
    return 1;
}

/* The prompt is zsh style: `joshua@tree % `, or `NAME@tree % ` for the signed-in account. The model that last answered shows in /status, not on the
   prompt (Samantha is a command now, not the shell). */
#define ASK_DEFAULT_MODEL "Samantha"
/* A password prompt (4.10.0, `sudo` and `passwd` in cmd.c): while pw_on is set the bottom row shows its label instead of the shell
   prompt, every typed character is a star, the next Enter goes to cmd_password and not to cmd_run, and Esc cancels. */
void cmd_password(const char *q, unsigned n, void (*out)(const char *));   /* cmd.c: the line typed at a password prompt */
void cmd_password_cancel(void);
void ask_password(const char *label) {
    unsigned k = 0;
    for (; label[k] && k < sizeof pw_label - 1; k++) pw_label[k] = label[k];
    pw_label[k] = 0; pw_on = 1;
}
static void tui_forget(void);
static void sam_drop(void);
static void know_wipe(void);
void ask_forget(void) {   /* main.c's login_show: a sign-out takes any half-typed password, the lines being typed and the chat history with it */
    know_wipe();
    sam_drop();
    pw_on = 0; cmd_password_cancel();
    for (unsigned c = 0; c < 2; c++) {
        accounts_wipe(contexts[c].line, sizeof contexts[c].line); contexts[c].len = 0;
        accounts_wipe(contexts[c].question, sizeof contexts[c].question);
        contexts[c].last_name[0] = 0; contexts[c].steps_total = 0; contexts[c].direct_state = 0;   /* the next user's `sam` starts a new conversation */
        samd_hist_clear(&contexts[c].hist);
    }
    tui_forget();
}
/* 4.14.1: the prompt carries the signed-in name (`ann@tree % `). With nobody signed in (no accounts yet) it stays `joshua@tree % `.
   One static buffer, rebuilt on every call (current_user changes at sign in and sign out); the name is at most ACC_NAME_MAX of a-z 0-9 _ -. */
const char *ask_prompt(void) {
    static char buf[ACC_NAME_MAX + 9];
    if (pw_on) return pw_label;
    if (!current_user[0]) return "joshua@tree % ";
    unsigned k = 0;
    for (; current_user[k] && k < ACC_NAME_MAX; k++) buf[k] = current_user[k];
    for (const char *t = "@tree % "; *t; t++) buf[k++] = *t;
    buf[k] = 0;
    return buf;   /* main.c draws it on the bottom row */
}
/* The name the prompt shows for the last answer: only "Samantha" (Turing) or a short printable name that starts
   "Claude" is taken. */
static void take_model(const char *s, unsigned n) {
    static const char sam[] = "Samantha";
    int is_sam = n == sizeof sam - 1;
    for (unsigned i = 0; is_sam && i < n; i++) is_sam = s[i] == sam[i];
    if (!is_sam && (n < 6 || n > MODEL_MAX || !(s[0] == 'C' && s[1] == 'l' && s[2] == 'a' && s[3] == 'u' && s[4] == 'd' && s[5] == 'e'))) return;
    for (unsigned i = 0; i < n; i++) if (s[i] < 32 || s[i] > 126) return;
    for (unsigned i = 0; i < n; i++) ac->last_name[i] = s[i];
    ac->last_name[n] = 0;
}

/* Linux key codes 0..57 to characters, plain and with Shift. 0 is a key the editor does not type. */
static const char plain[58] = {
    0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 0, 0,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 0, 0,
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
    'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, 0, 0, ' ' };
static const char shifted[58] = {
    0, 0, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', 0, 0,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', 0, 0,
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|',
    'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, 0, 0, ' ' };
#define KEY_BACKSPACE 14
#define KEY_ENTER 28
#define KEY_KPENTER 96
#define KEY_LSHIFT 42
#define KEY_RSHIFT 54
#define KEY_ESC 1

#define KEY_CAPSLOCK 58
static int caps;   /* Caps Lock: letters only, and Shift inverts it. No keyboard LED yet. */
int ask_shift(void) { return shift; }   /* 6.40.0: Blackcomb, Shift+Enter in a text area */
int ask_char(unsigned code) {   /* main.c's Calculator and Spotlight: same map, same Shift, same Caps */
    if (code >= 58) return 0;
    int up = plain[code] >= 'a' && plain[code] <= 'z' ? shift != caps : shift;
    return up ? shifted[code] : plain[code];
}
void ask_redraw(void);
void sam_open(void) {   /* windows.c: her dock tile, Spotlight and the Launchpad. A question typed and not yet sent is dropped, as `sam` on its own would */
    if (pw_on || ac->pending || tui_on || sam_state) { ask_redraw(); return; }   /* a password being asked, or she is here already */
    tui_enter();
}
void ask_redraw(void) { if (tui_on) tui_paint(1); else prompt_row(ac->line, ac->len); }   /* prompt_row stars out a password */   /* main.c: the Terminal was reopened, put the line being typed back */

/* One key event from any keyboard. 1 when it is the editor's (the caller then keeps its echo line off the screen). */
/* One key event, while the Terminal is in front (Shift always). 1 when it is the editor's. */
static int stop_flag;        /* the kill switch: Esc, or "stop" and Enter, while the agent loop runs */
static int is_stop(const char *s, unsigned n) { return n == 4 && s[0] == 's' && s[1] == 't' && s[2] == 'o' && s[3] == 'p'; }
static char reader_text[300];   /* 40.1.0: from 192, a window is longer than a tile's name */
static int rd_read, rd_private;    /* 40.1.0: Cmd+F6 asked (1), she is looking (2); the line waiting is a window's words, never kept */   /* 10.0.0 audit: the reader's line waits here for ask_poll, never fetched from inside desk.c's tick */
int ask_pending(void) { return ac->pending || sam_state || tui_on || pw_on || vm_state >= 5; }   /* 30.20.1: and while what was said is being heard: Esc gives that up, and does not close the Terminal over it */
int reader_waiting(void) { return reader_text[0] != 0 || rd_read || talk_n != 0 || vm_state >= 2; }   /* boot.c's idle: a line to speak, so no long sleep first */   /* main.c: a question is running, so Esc is the kill switch and not "back to the desktop" */
int ask_key(unsigned code, unsigned value) {
    if (code == KEY_LSHIFT || code == KEY_RSHIFT) { shift = value != 0; return 1; }
    if (code == KEY_CAPSLOCK) { if (value) caps = !caps; return 1; }   /* one flip per press */
    if (code == KEY_ESC && tui_on) { if (value) tui_escape(); return 1; }
    if (code == KEY_ESC && pw_on) {   /* Esc at a password prompt: nothing is kept, the line is wiped, the prompt comes back */
        if (value && !ac->pending) {
            pw_on = 0; cmd_password_cancel();
            accounts_wipe(ac->line, sizeof ac->line); ac->len = 0;
            kputs("cancelled\n");
            prompt_row(ac->line, ac->len);
        }
        return 1;
    }
    if (tui_on && (code == 103 || code == 108)) { if (value) tui_move(code == 103); return 1; }   /* Up and Down scroll the history */
    if (code == KEY_ESC && value) { talk_hush(); hear_hush(); }
    if (code == KEY_ESC) { if (value && (ac->pending || sam_state || vm_state == 5)) stop_flag = 1; return 0; }
    if (vm_key(code, value)) return 1;         /* voice mode: a held Space is not a space */
    int typed = code < 58 && plain[code];
    if (!typed && code != KEY_BACKSPACE && code != KEY_ENTER && code != KEY_KPENTER) return 0;
    if (!value) return 1;                      /* key up: nothing to do, but it is still ours */
    if (typed) { if (ac->len < ASK_MAX) ac->line[ac->len++] = (char)ask_char(code); }
    else if (code == KEY_BACKSPACE) { if (ac->len) ac->len--; }
    else if (ac->len && tui_on) { tui_submit(); return 1; }
    else if (ac->len && ac->pending) { if (is_stop(ac->line, ac->len)) { stop_flag = 1; ac->len = 0; } }   /* a question is running: only "stop" counts */
    else if (ac->len) {                            /* Enter: hand the line to ask_poll, outside the input handler */
        for (unsigned i = 0; i < ac->len; i++) ac->question[i] = ac->line[i];
        ac->qlen = ac->len; ac->len = 0; ac->pending = 1;
    }
    prompt_row(ac->line, ac->len);
    return 1;
}

void clip_put(const char *s, unsigned n);       /* main.c, 3.10.0: the system clipboard */
unsigned clip_take(char *o, unsigned room);
/* Cmd or Ctrl with a letter, while the Terminal is in front (main.c checked the modifier). C copies the whole input line, X
   cuts it, V adds the clipboard at the end of the line (a line break or tab is a space, other control bytes are dropped; a
   running question allows only C), A is taken but does nothing: the whole line is always what C and X use. 1 if it was one
   of the four, so the letter is not typed. */
int ask_edit(unsigned code) {
    if (code != 46 && code != 45 && code != 47 && code != 30) return 0;
    if (pw_on && (code == 46 || code == 45)) return 1;      /* a password is never put on the clipboard */
    if (code == 46 || code == 45) { clip_put(ac->line, ac->len); if (code == 45 && !ac->pending) ac->len = 0; }
    else if (code == 47 && !ac->pending) {
        char b[ASK_MAX + 1]; unsigned n = clip_take(b, ASK_MAX - ac->len);
        for (unsigned i = 0; i < n; i++) { char c = b[i] == '\n' || b[i] == '\t' ? ' ' : b[i]; if (c >= ' ' && c < 127) ac->line[ac->len++] = c; }
    }
    prompt_row(ac->line, ac->len);
    return 1;
}

/* The agent loop's result buffer: what an action printed, sent back to the service as the next turn (docs/GUIDE.md).
   Only filled while `capturing` is set, by say_wrapped and the action runner; cut at RESULT_MAX, never more. */
#define RESULT_MAX 1200      /* escaped twice over it still fits a 4 KB body */
#define AGENT_STEPS 5
static char result[RESULT_MAX + 1];
static unsigned rlen, capturing;
static void result_add(const char *s, unsigned n) { if (capturing) for (unsigned i = 0; i < n && rlen < RESULT_MAX; i++) result[rlen++] = s[i]; }
static void result_puts(const char *s) { unsigned n = 0; while (s[n]) n++; result_add(s, n); }

/* Prints text as lines of at most `width` columns, breaking at a space where it can, and makes it plain ASCII. */
void say_wrapped(const char *prefix, const char *s, unsigned n) {   /* browser.c prints its pages through it too */
    if (starts(prefix, 5, "sam: ")) talk_hear(s, n);
    int cols = con_columns();
    unsigned width = cols >= 20 && cols < ASK_WIDTH ? (unsigned)cols : ASK_WIDTH;
    char out[ASK_WIDTH + 2];
    unsigned o = 0, i = 0;
    for (const char *p = prefix; *p && o < width; p++) out[o++] = *p;
    while (i < n) {
        unsigned end = i, room = width - o;    /* take what fits, up to a newline */
        while (end < n && end - i < room && s[end] != '\n') end++;
        if (end < n && end - i == room && s[end] != ' ' && s[end] != '\n') {   /* the cut is inside a word: back up to it */
            unsigned b = end;
            while (b > i && s[b - 1] != ' ') b--;
            if (b > i) end = b;
        }
        for (unsigned k = i; k < end; k++) { char c = s[k]; out[o++] = c >= 32 && c < 127 ? c : '?'; }
        while (o && out[o - 1] == ' ') o--;
        out[o++] = '\n'; out[o] = 0; kputs(out); result_add(out, o); o = 0;
        i = end;
        if (i < n && s[i] == '\n') i++;        /* the newline that ended this line */
        else while (i < n && s[i] == ' ') i++; /* a wrapped line never starts with a space */
    }
    if (o) { out[o++] = '\n'; out[o] = 0; kputs(out); result_add(out, o); }
}

/* pi-actions begin: pure, no kernel calls, so tools/checks/pi-actions-check.py compiles this block on the host.
   Samantha may end an answer with actions, each alone on its line, 80 characters at most (docs/GUIDE.md):
   [[note TEXT]] [[say TEXT]] [[led blink]] [[open APP]] [[browse URL]] (http or https only) [[calc EXPR]] [[status]]
   [[save NAME]] (the answer's first ``` block into JT/NAME, only when the question itself named NAME), [[list]] (the
   files in JT/) and [[read NAME]] (JT/NAME, the first 4 KB): both read only.
   take_actions removes those lines from s in place, records at most ACT_MAX of them, and returns the new length.
   A [[ ]] line it does not know is recorded as ACT_UNKNOWN (the kernel logs and ignores it); a long one, a fifth one,
   or one inside a sentence stays as plain text. */
#define ACT_MAX 4
#define ACT_LEN 320   /* 30.4.0: an email's words fit (80 before) */
#define ACT_UNKNOWN 0
#define ACT_NOTE 1
#define ACT_LED 2
#define ACT_SAY 3
#define ACT_OPEN 4
#define ACT_BROWSE 5
#define ACT_CALC 6
#define ACT_STATUS 7
#define ACT_SAVE 8
#define ACT_LIST 9
#define ACT_READ 10
#define ACT_APP 11                /* 6.59.0: [[app NAME]], Samantha's Plank program built on the Mac into JT/APPS/NAME.APP */
/* Plugins: Samantha's extra actions, one row each. `[[NAME TEXT]]` on its own line runs run(TEXT) on the Pi, whatever it
   prints is the next turn's result like any other action, and the row's `help` is the one line the model is told (post()
   adds it to the Pi status it sends). ponytail: a compile-time table, no loading. A JT/PLUGINS/ manifest on the SD card
   can add rows without a rebuild once a second plugin needs it; until then a row here is the cheapest thing that works. */
struct plugin { const char *name, *arg, *help; void (*run)(const char *text, unsigned n); };
void nimble_say(const char *q, unsigned n);   /* nimble.c: ask Nimble and print the answer and its sources */
void shortcut_act(const char *q, unsigned n);   /* below, 11.4.0: save a shortcut under a name the person typed */
void remind_act(const char *q, unsigned n);     /* below, 16.2.0: a line in Reminders */
void event_act(const char *q, unsigned n); void watch_act(const char *q, unsigned n);   /* below, 30.2.0: a day in Calendar, a symbol in Stocks */
void town_act(const char *q, unsigned n); void mail_act(const char *q, unsigned n); void play_act(const char *q, unsigned n);   /* below, 30.4.0: Weather's town, a draft in Mail, a song in Music */
void plan_act(const char *q, unsigned n);   /* samplan.h */
void set_act(const char *q, unsigned n);    /* 30.8.0, below: samset.h */
void see_act(const char *q, unsigned n); void show_act(const char *q, unsigned n);   /* below, for 33: her eyes */
void know_act(const char *q, unsigned n); void forget_act(const char *q, unsigned n);   /* below, 30.5.0: her memory */
void minimize_act(const char *q, unsigned n);   /* below, 34: the app in front goes to the Dock */
void switch_act(const char *q, unsigned n);     /* below, 30.33.0: the next app window comes to the front */
void restore_act(const char *q, unsigned n);    /* below, 35: a minimized app window comes back from the Dock */
void close_act(const char *q, unsigned n);      /* below, 36: the app window in front closes, as its red dot does */
void fill_act(const char *q, unsigned n);       /* below, 30.37.0: the app window in front fills the desktop, as its green dot does */
void scroll_act(const char *q, unsigned n);     /* below, 30.39.0: the app in front scrolls, as the wheel does it */
static const struct plugin plugins[] = {
    { "nimble", "QUESTION", "web answer with sources", nimble_say },
    { "shortcut", "NAME = CMD; CMD", "save a shortcut", shortcut_act },
    { "remind", "TEXT", "adds TEXT (under 48 characters) to the Reminders list; it does not ring", remind_act },
    { "event", "DAY | TEXT", "adds TEXT (under 40 characters) to Calendar; DAY in the person's words (friday, jan 5), never worked out", event_act },
    { "watch", "SYMBOL", "adds a ticker symbol to the Stocks list", watch_act },
    { "town", "TOWN", "the town the Weather app shows (here: where the Pi is)", town_act },
    { "mail", "ADDRESS | SUBJECT | TEXT", "writes an email and leaves it unsent in Mail; the person sends it. Only to an address they typed", mail_act },
    { "play", "SONG", "plays a song from the card in Music", play_act },
    { "remember", "FACT", "keeps a fact about the person, in their own words, when they ask you to remember it", know_act },
    { "forget", "FACT", "drops a fact you were asked to remember, when they ask", forget_act },
    { "set", "NAME VALUE", "changes a setting: wallpaper, theme (light, dark, auto, midnight, graphite, contrast), accent, glass, dock (5 to 25), magnify, screen saver (minutes), pointer, natural scrolling, focus, language", set_act },
    { "screen", "", "reads the words in the window in front, each with a number", see_act },
    { "show", "N", "puts a ring round number N of the newest list, to point at it; it never clicks", show_act },
    { "plan", "STEP | STEP", "does two to eight things one after another and checks each; a STEP is a plain request the Pi does by itself, like set my weather to Squamish, remind me to pack, play Hello, open Notes", plan_act },
    { "minimize", "", "puts the app window in front into the Dock, as its yellow dot does; it never closes it", minimize_act },
    { "switch", "", "brings the next app window to the front", switch_act },
    { "restore", "", "brings a minimized app window back from the Dock", restore_act },
    { "close", "", "closes the app window in front, as its red dot does", close_act },
    { "fill", "", "makes the app window in front fill the desktop, or puts it back if it does already", fill_act },
    { "scroll", "down or up", "scrolls the app in front a little", scroll_act },
};
#define PLUGIN_N ((unsigned)(sizeof plugins / sizeof plugins[0]))
#define KNOWN_MAX 2200           /* her memory: twenty facts of a hundred letters and the words before them */
#define SYS_MORE 4800           /* after SAM_SYSTEM: the language, the Pi's status, every plugin's line and her memory */
#define ACT_PLUGIN 16            /* ACT_PLUGIN + i is plugins[i] */
static int act_kind[ACT_MAX];
static char act_text[ACT_MAX][ACT_LEN + 1];
static unsigned act_n;
static int starts(const char *s, unsigned n, const char *w) {
    unsigned i = 0;
    for (; w[i]; i++) if (i >= n || s[i] != w[i]) return 0;
    return 1;
}
static int act_word(const char *p, unsigned m, const char *w, int kind, unsigned *skip) {   /* "w TEXT": kind, TEXT at *skip */
    unsigned l = 0; while (w[l]) l++;
    if (m > l + 1 && starts(p, m, w) && p[l] == ' ') { *skip = l + 1; return kind; }
    return 0;
}
static int act_bare(const char *p, unsigned m, unsigned i, unsigned *skip) {   /* plugins[i] when it takes no words: [[screen]] */
    unsigned l = 0; while (plugins[i].name[l]) l++;   /* 34: the name's length, not plugins[i].name[m], which is past its end for a longer word */
    if (plugins[i].arg[0] || m != l || !starts(p, m, plugins[i].name)) return 0;
    *skip = m; return ACT_PLUGIN + (int)i;
}
static unsigned take_actions(char *s, unsigned n) {
    unsigned o = 0, i = 0;
    act_n = 0;
    while (i < n) {
        unsigned e = i, z;
        while (e < n && s[e] != '\n') e++;
        z = e;
        while (z > i && (s[z - 1] == ' ' || s[z - 1] == '\r')) z--;
        int taken = 0;
        if (z - i >= 4 && z - i <= ACT_LEN && act_n < ACT_MAX && starts(s + i, z - i, "[[") && s[z - 2] == ']' && s[z - 1] == ']') {
            const char *p = s + i + 2; unsigned m = z - i - 4, skip = 0; int kind = ACT_UNKNOWN;
            if (m == 9 && starts(p, m, "led blink")) kind = ACT_LED;
            else if (m == 6 && starts(p, m, "status")) kind = ACT_STATUS;
            else if (m == 4 && starts(p, m, "list")) kind = ACT_LIST;
            else if (!(kind = act_word(p, m, "note", ACT_NOTE, &skip)) && !(kind = act_word(p, m, "say", ACT_SAY, &skip))
                     && !(kind = act_word(p, m, "open", ACT_OPEN, &skip)) && !(kind = act_word(p, m, "calc", ACT_CALC, &skip))
                     && !(kind = act_word(p, m, "save", ACT_SAVE, &skip)) && !(kind = act_word(p, m, "read", ACT_READ, &skip))
                     && !(kind = act_word(p, m, "app", ACT_APP, &skip))
                     && (kind = act_word(p, m, "browse", ACT_BROWSE, &skip))
                     && !starts(p + skip, m - skip, "http://") && !starts(p + skip, m - skip, "https://")) kind = ACT_UNKNOWN;
            for (unsigned i = 0; kind == ACT_UNKNOWN && i < PLUGIN_N; i++) if (!(kind = act_bare(p, m, i, &skip))) kind = act_word(p, m, plugins[i].name, ACT_PLUGIN + (int)i, &skip);
            if (kind == ACT_LED || kind == ACT_STATUS || kind == ACT_LIST) skip = m;   /* no text */
            if (kind == ACT_UNKNOWN) skip = 0;           /* keep the whole marker, so the log says what was ignored */
            unsigned k = 0;
            for (; skip + k < m; k++) act_text[act_n][k] = p[skip + k];
            act_text[act_n][k] = 0;
            act_kind[act_n++] = kind;
            taken = 1;
        }
        if (!taken) { for (unsigned k = i; k < e; k++) s[o++] = s[k]; if (e < n) s[o++] = '\n'; }
        i = e < n ? e + 1 : e;
    }
    while (o && (s[o - 1] == '\n' || s[o - 1] == ' ' || s[o - 1] == '\r')) o--;   /* no blank tail where markers were */
    return o;
}
/* The body of the first ``` fenced block in s (the line after the opening fence, up to the closing one): its length,
   with *at its start. 0 when there is no complete block. What [[save NAME]] writes. */
static unsigned code_block(const char *s, unsigned n, unsigned *at) {
    unsigned i = 0;
    while (i + 3 <= n && !(s[i] == '`' && s[i + 1] == '`' && s[i + 2] == '`')) i++;
    if (i + 3 > n) return 0;
    while (i < n && s[i] != '\n') i++;          /* past the fence and its language word */
    if (i >= n) return 0;
    unsigned b = ++i;
    for (; i + 3 <= n; i++)
        if (s[i] == '`' && s[i + 1] == '`' && s[i + 2] == '`' && (i == b || s[i - 1] == '\n')) { *at = b; return i - b; }
    return 0;
}
/* 1 when `name` appears in q, any case: a file is only ever saved under a name the person typed (Turing's law 12). */
static int named_in(const char *q, unsigned qn, const char *name) {
    unsigned l = 0; while (name[l]) l++;
    for (unsigned i = 0; l && i + l <= qn; i++) {
        unsigned k = 0;
        for (; k < l; k++) { char a = q[i + k], b = name[k]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) break; }
        if (k == l) return 1;
    }
    return 0;
}
/* pi-actions end */
int shortcut_save(const char *name, unsigned nn, const char *body, unsigned bn);   /* cmd.c */
void shortcut_act(const char *q, unsigned n) {   /* Samantha's [[shortcut NAME = CMD; CMD]]: saved only under a name the person typed (Turing's law 12, as [[save]]) */
    unsigned eq = 0; while (eq < n && q[eq] != '=') eq++;
    char name[16]; unsigned nn = 0;
    for (unsigned i = 0; i < eq && nn < sizeof name - 1; i++) if (q[i] != ' ') name[nn++] = q[i];
    name[nn] = 0;
    if (eq >= n || !nn) { kputs("shortcut: write it as NAME = COMMAND; COMMAND\n"); return; }
    if (!named_in(sam_q, sam_qn, name)) { kputs("shortcut: "); kputs(name); kputs(" was not in your question, not saved\n"); return; }
    shortcut_save(q, eq, q + eq + 1, n - eq - 1);
}
/* A line that carries a password (`adduser NAME PASSWORD`, `deluser NAME PASSWORD`) is shown with the password starred out:
   in the prompt row while it is typed, in the echo after Enter, and so on the UART too. out holds n + 1 bytes. 1 if starred. */
static int hide_password(const char *s, unsigned n, char *out) {
    unsigned i = 0, hit = 0;
    for (; i < n; i++) out[i] = s[i];
    out[n] = 0;
    if (pw_on) { for (i = 0; i < n; i++) out[i] = '*'; return 1; }     /* a password prompt: the whole line is the password */
    unsigned off = 0;                                                   /* cmd_run drops leading spaces and the ones after sudo, so this does too */
    while (off < n && s[off] == ' ') off++;
    if (starts(s + off, n - off, "sudo ")) { off += 5; while (off < n && s[off] == ' ') off++; }   /* sudo adduser NAME PASSWORD hides the same word */
    if (starts(s + off, n - off, "adduser ") || starts(s + off, n - off, "deluser ")) {
        i = off + 8;
        while (i < n && s[i] != ' ') i++;          /* the name stays; everything after the space after it is starred */
        for (i++; i < n; i++) { out[i] = '*'; hit = 1; }
    }
    return hit;
}

int ask_secret(void) {   /* main.c: the line being typed holds a password, so the key lines stay off the UART (a key code is a letter) */
    char tmp[ASK_MAX + 1];
    return pw_on || hide_password(ac->line, ac->len, tmp);
}

static unsigned put_dec(char *o, unsigned long v) {   /* decimal digits of v at o, returns how many */
    char t[20]; unsigned n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) o[k++] = t[--n];
    return k;
}
/* Samantha on the Pi itself (28.1.0): llm.c runs a chat model off the card, llm_card.c loads it. She answers with it when the
   service cannot be reached, and `llm QUESTION` asks it whatever the network does. It runs where the network's wait does, in
   sam_net beside the desktop, so a window still moves while she thinks. */
#include "llm.h"
static int turn_local, only_local;                         /* this turn is the Pi's own; `llm` asked for that */
static int said_here;                                      /* 30.0.1: the last answer was the Pi's own, for the chat view's header */
static struct llm_stat turn_stat;
int llm_quit(void) { return stop_flag; }
static void local_said(const char *s, int n) {
    said_here = n >= 0;
    if (n >= 0) {
        say_wrapped("sam: ", s, (unsigned)n);
        kputs("llm: "); kdec(turn_stat.made); kputs(" tokens, "); kdec(turn_stat.tps10 / 10); kputs("."); kdec(turn_stat.tps10 % 10); kputs(" a second, on this computer\n");
        return;
    }
    kputs(n == -1 ? "llm: no model on the card; llm get fetches one, about 530 MB\n" : n == -2 ? "llm: the model needs a Pi with 4 GB of memory\n" : n == -3 ? "llm: JT/SAMANTHA.LLM is damaged or unfinished; llm get fetches it again\n" :
          n == -4 ? "llm: that question is too long\n" : n == -5 ? "llm: the card stopped answering\n" : "sam: stopped\n");
}

static const char *said; static unsigned said_n;   /* the answer she says out loud (voice mode) */
static int turn_due;                                       /* the task is still to start */
static int fallback(void) {   /* the service did not answer: 1 when the Pi's own model will */
    if (!llm_have()) return 0;
    if (!llm_loaded()) kputs("sam: waking the model on the card, a moment the first time\n");
    return turn_local = turn_due = 1;
}

static unsigned pi_status(char *st) {   /* "ip 10.0.0.189, utc 1791..., wifi 3/3" into st (80 bytes), returns its length */
    unsigned k = 0, ip = net_get_ip(); unsigned long u = net_clock_utc();
    for (const char *p = "ip "; *p; p++) st[k++] = *p;
    for (int sh = 24; sh >= 0; sh -= 8) { k += put_dec(st + k, (ip >> sh) & 255); if (sh) st[k++] = '.'; }
    for (const char *p = ", utc "; *p; p++) st[k++] = *p;
    k += put_dec(st + k, u);
    for (const char *p = ", wifi "; *p; p++) st[k++] = *p;
    st[k++] = (char)('0' + wifi_signal_level()); st[k++] = '/'; st[k++] = '3';
    st[k] = 0;
    return k;
}

/* Slash commands run on the Pi and are never sent (docs/GUIDE.md). Returns 1 when q was one. */
static int word_is(const char *s, unsigned n, const char *w) { unsigned i = 0; for (; w[i]; i++) if (i >= n || s[i] != w[i]) return 0; return i == n; }
void con_clear(void);   /* main.c: empties the Console window, keeps the log */
static int slash(const char *q, unsigned n) {
    if (!n || q[0] != '/') return 0;
    unsigned c = 1; while (c < n && q[c] != ' ') c++;      /* the command word is q[1..c) */
    const char *a = q + c; unsigned an = n - c;            /* its argument, trimmed */
    while (an && *a == ' ') { a++; an--; }
    while (an && a[an - 1] == ' ') an--;
    const char *w = q + 1; unsigned wn = c - 1;
    if (word_is(w, wn, "status")) {
        kputs("status: last answer "); kputs(ac->last_name[0] ? ac->last_name : ASK_DEFAULT_MODEL); kputs("\n");
        { const struct samd_service *sv = sam_service();   /* 15.2.0: where `sam` asks first */
          kputs("status: service "); kputs(card_svc_bad ? "JT/SAMANTHA.TXT not well formed" : sv ? sv->host : "none");
          if (sv) kputs(!net_get_gateway() ? ", no network" : ac->direct_state == 1 ? ", answered last time" : ac->direct_state == 2 ? ", did not answer last time" : ", not tried yet");
          kputs("\n"); }
        kputs("status: steps used "); kdec(ac->steps_total); kputs("\n");
    } else if (word_is(w, wn, "clear")) {
        ac->last_name[0] = 0; ac->steps_total = 0; ac->direct_state = 0; samd_hist_clear(&ac->hist);
        if (tui_on) { tui_n = 0; tui_up = 0; }
        con_clear(); kputs("clear: new conversation\n"); ask_redraw();
    } else if (word_is(w, wn, "help")) {
        kputs("/status  the service, steps\n/clear  new conversation\n/voice on, /voice off  she says her answers out loud\n");
    } else if (word_is(w, wn, "voice")) {
        talk_hush(); talk_set(an ? !word_is(a, an, "off") : !talk_on);
    } else kputs("unknown command, try /help\n");
    return 1;
}

/* Where one question's time went, in ticks (100 a second): finding the service (the name lookup), the TLS connect
   and handshake, and the wait from the request going out to the whole answer back. Summed over the agent steps and
   printed as one `sam: N.Ns (find a, tls b, wait c)` line when the question ends. */
static unsigned t_find, t_tls, t_wait, timed;
static unsigned t_mark;          /* sam_run: when the question started */
static unsigned request_sent;    /* the request is out: a timeout after this is the 30 s answer wait, not the connect */
static void put_secs(unsigned t) { kdec(t / 100); kputs("."); kdec((t % 100) / 10); }
static void timing_line(void) {
    if (!timed) return;
    extern int con_quiet; if (!tui_on) con_quiet = 1;   /* 15.12.0: for the serial log, not the person who asked */
    kputs("sam: "); put_secs(ticks() - t_mark); kputs("s (find "); put_secs(t_find); kputs(", tls "); put_secs(t_tls);
    kputs(", wait "); put_secs(t_wait); kputs(")\n");
}

/* 14.1, Samantha with no Mac (docs/ROADMAP.md, "Delete the Mac relay"): the Pi asks the AI service itself, over its own
   HTTPS with the public roots, in the chat shape samdirect.h describes. The service is the card's JT/SAMANTHA.TXT, else
   Turing's hosted Samantha (turing.jaybulb.com /api/chat; QEMU only when a check names SAM_HOSTED_HOST). The Pi keeps the
   conversation itself (ac->hist) and carries Samantha's system text below, the persona the Mac relay used to add, so her
   [[note]], [[led blink]] and other actions run here exactly as they did. Nothing spends Claude Platform credit. The
   card's token, when there is one, goes only in the Authorization header after a verified handshake, and is wiped. */
#ifdef PI_BUILD
#define HOSTED_HOST (SAM_HOSTED_HOST[0] ? SAM_HOSTED_HOST : "turing.jaybulb.com")
#else
#define HOSTED_HOST SAM_HOSTED_HOST   /* QEMU: only when a check names one, so the checks stay off the internet */
#endif
static const char SAM_SYSTEM[] =   /* tools/checks/pi-actions-check.py: names every action and the ask-first rule */
    "You are Samantha, the assistant inside Joshua Tree, a small operating system built from scratch that runs on "
    "a Raspberry Pi. You answer at its console. Be warm, plain and brief: a few short sentences, no markdown, no "
    "lists unless asked. You can also act on the Pi: end your answer with actions, each alone on its own line, "
    "under 80 characters, at most 4 per answer. [[note TEXT]] keeps TEXT in the Notes app. [[say TEXT]] shows "
    "TEXT as a spoken caption. [[led blink]] blinks the Pi's green light once. [[open APP]] opens an app by name "
    "(Calculator, Notes, Music, Chess). [[browse URL]] fetches an http or https page as text. [[calc EXPR]] works out a sum "
    "on the Pi. [[status]] reports the Pi's address, clock and Wi-Fi. [[list]] lists the files in JT/ on the Pi's "
    "SD card and [[read NAME]] reads one of them (an 8.3 name). [[save NAME]] saves the first ``` code block of "
    "your answer to JT/NAME on the Pi's SD card (an 8.3 name like HELLO.C); it only runs when the person's own "
    "question named that file. [[app NAME]] builds the first ``` block, a program in Plank, into an app called "
    "NAME (1 to 8 of a-z, 0-9, - and _) and opens it; only when the person asked for an app or a game. Plank: fn main() { "
    "}, let and var, if and while, for i in 0..n, lists [1, 2], \"text \\(x)\", print(x), and, or, not; no top-level "
    "let, no ?: (use if { } else { } as a value), no hex. A window: declare what you use, e.g. extern fn "
    "jtw_open() -> int, jtw_width() -> int, jtw_height() -> int, jtw_fill(x: int, y: int, w: int, h: int, rgb: "
    "int) -> int, jtw_text(x: int, y: int, s: str, rgb: int, bold: int) -> int, jtw_present() -> int, jtw_wait() "
    "-> int (1 key, 2 click, 4 resized, -1 closed), jtw_key() -> int (Esc 259, arrows 256 up 257 down 261 left "
    "262 right), jtw_x() -> int, jtw_y() -> int. Colours are decimal 0xRRGGBB, background 16119287. If it does "
    "not build, the error comes back to you: fix the code and send [[app NAME]] again. These are the only "
    "actions; never invent others. After the Pi runs them it sends you what they printed as the next message; use "
    "that to finish the task, up to 5 rounds. Use an action only when it helps: browse when you need a live page, "
    "calc for arithmetic, status when asked about the Pi, save when asked to write code or a file under a name. "
    "Nothing else you can do changes a file; if a task would need to, ask first and explain what would change.";
static struct samd_service svc;      /* sam_service's answer */
static const struct samd_service *turn_sv;   /* the service this question goes to, however Settings turns meanwhile */
extern int sam_hosted;               /* settings.c, 30.35.0: who was picked: 0 the card's first service, 1 the hosted Samantha, N the card's Nth */
static int card_pick(void) { return sam_hosted >= 2 && sam_hosted <= card_svc_ok ? sam_hosted - 1 : 0; }   /* one the card no longer names: its first */
static const struct samd_service *sam_service(void) {   /* where `sam` asks, or 0 when there is no service (a plain QEMU build) */
    tok_load();
    if (card_svc_ok && !(sam_hosted == 1 && HOSTED_HOST[0])) return &card_svc[card_pick()];
    if (card_svc_bad) return 0;         /* the card named a service it got wrong: the conversation never goes to the default */
    const char *h = HOSTED_HOST; unsigned k = 0;
    if (!h[0]) return 0;
    for (; h[k] && k < SAMD_HOST_MAX - 1; k++) svc.host[k] = h[k];
    svc.host[k] = 0;
    k = 0; for (const char *p = SAMD_DEFAULT_PATH; *p; p++) svc.path[k++] = *p;
    svc.path[k] = 0;
    svc.port = SAM_HOSTED_PORT; svc.token_n = 0; svc.token[0] = 0;
    return &svc;
}
static int sam_named(void) { return turn_sv != &svc || SAM_HOSTED_HOST[0]; }   /* the service was chosen, not the default */
/* 30.35.0, sam_ui.h's picker: 1 when there is a choice, the card's services and the hosted Samantha counted together */
int ask_provider(void) { tok_load(); return card_svc_ok + (HOSTED_HOST[0] ? 1 : 0) > 1; }
const char *ask_provider_name(void) { const struct samd_service *sv = sam_service(); return !sv || sv == &svc ? ASK_DEFAULT_MODEL : sv->model[0] ? sv->model : sv->host; }
void ask_provider_next(void) {   /* 30.38.0: the card's services in their order, then the hosted Samantha, then round again */
    int hosted = HOSTED_HOST[0] ? 1 : 0, at = card_pick() + 1;
    sam_hosted = sam_hosted == 1 && hosted ? 0 : at < card_svc_ok ? at + 1 : hosted;
}

/* 16.2.0: a whole program takes her 5 to 40 seconds, so an app gets twice the wait. */
static int wants_app(void) {
    static const char *const make[] = {"make", "build", "create", "write", "code", "design"};
    if (!named_in(sam_q, sam_qn, "app") && !named_in(sam_q, sam_qn, "game")) return 0;
    for (unsigned i = 0; i < sizeof make / sizeof *make; i++) if (named_in(sam_q, sam_qn, make[i])) return 1;
    return 0;
}
static unsigned ask_ticks(void) { return wants_app() ? 2 * ASK_TICKS : ASK_TICKS; }

/* One turn to the service: the question (or an action's results) joins the history and the whole conversation goes out.
   The answer's length with *ans in reply, -1 when the service never answered (the caller tries the local model) and
   -2 for a failure it already printed. */
static char turn_known[KNOWN_MAX]; static unsigned turn_known_n;   /* what she was asked to remember, read off the card before the wait starts: nothing beside the desktop touches the card */
static int direct_post(const struct samd_service *sv, const char *q, unsigned n, char *reply, char **ans) {
    static char sys[sizeof SAM_SYSTEM + SYS_MORE];   /* what does not fit is dropped without a word: pi-actions-check.py counts the plugins' lines against it */
    static char req[SAMD_HIST_MAX + 2 * sizeof SAM_SYSTEM + SYS_MORE + 1024];
    unsigned sn = 0, k = 0;
    for (const char *p = SAM_SYSTEM; *p; p++) sys[sn++] = *p;
    if (sam_named()) {   /* the Pi's address, clock and Wi-Fi go only to a service someone chose, never to the public default */
        for (const char *p = " Live status of the Pi you run on (ip, clock in UTC seconds since 1970, Wi-Fi bars): "; *p; p++) sys[sn++] = *p;
        sn += pi_status(sys + sn);
        sys[sn++] = '.';
    }
    for (const char *p = " Reply in one or two sentences unless asked for detail."; *p; p++) sys[sn++] = *p;
    if (lang_cur) {   /* 9.2.0: the language picked in Settings */
        for (const char *p = " Answer in "; *p; p++) sys[sn++] = *p;
        for (const char *p = lang_english(lang_cur); *p && sn < sizeof sys - 2; p++) sys[sn++] = *p;
        sys[sn++] = '.';
    }
    for (unsigned i = 0; i < PLUGIN_N; i++) {   /* the plugin actions */
        const char *parts[] = {" [[", plugins[i].name, plugins[i].arg[0] ? " " : "", plugins[i].arg, "]] ", plugins[i].help, "."};
        for (unsigned j = 0; j < 7; j++) for (const char *c = parts[j]; *c && sn < sizeof sys - 1; c++) sys[sn++] = *c;
    }
    for (unsigned i = 0; i < turn_known_n && sn < sizeof sys - 1; i++) sys[sn++] = turn_known[i];   /* 30.5.0 */
    samd_hist_add(&ac->hist, "user", q, n);
    /* the body goes in after room for the head, then the head is written in front of it: the body's length is only
       known once it is built */
    char head[SAMD_PATH_MAX + SAMD_HOST_MAX + SAMD_TOKEN_MAX + 160]; unsigned hn = 0;
    unsigned bl = samd_body(req + sizeof head, sizeof req - sizeof head, sv->model, sys, sn, &ac->hist);
    if (!bl) { kputs("samantha: the question is too long\n"); samd_hist_pop(&ac->hist); return -2; }
    const char *parts[] = {"POST ", sv->path, " HTTP/1.0\r\nHost: ", sv->host, "\r\nContent-Type: application/json\r\n"};
    for (unsigned i = 0; i < 5; i++) for (const char *p = parts[i]; *p; p++) head[hn++] = *p;
    if (sv->token_n) {
        for (const char *p = "Authorization: Bearer "; *p; p++) head[hn++] = *p;
        for (unsigned i = 0; i < sv->token_n; i++) head[hn++] = sv->token[i];
        head[hn++] = '\r'; head[hn++] = '\n';
    }
    for (const char *p = "Content-Length: "; *p; p++) head[hn++] = *p;
    hn += put_dec(head + hn, bl);
    for (const char *p = "\r\nConnection: keep-alive\r\n\r\n"; *p; p++) head[hn++] = *p;   /* 15.8.0: tls_ask */
    for (unsigned i = 0; i < hn; i++) req[k++] = head[i];
    for (unsigned i = 0; i < bl; i++) req[k++] = req[sizeof head + i];   /* hn <= sizeof head, so this only moves the body down */
    samd_wipe(head, sizeof head);

    kputs("samantha: asking "); kputs(sv->host); kputs("\n");
    timed = 1; request_sent = 0;
    unsigned p0 = ticks(), ip = 0;
    unsigned long mark = heap_mark();
    char *raw = kmalloc(REPLY_MAX + 2048);
    int got = -1, status = 0, found = raw && http_resolve_host(sv->host, &ip);
    if (found) {
        t_find += ticks() - p0;
        unsigned w0 = ticks(), hs = 0;
        got = tls_ask(ip, (unsigned short)sv->port, sv->host, req, k, raw, REPLY_MAX + 2047, ask_ticks(), &hs);
        request_sent = got >= 0 || ticks() - w0 > hs; t_tls += hs; t_wait += ticks() - w0 - hs;
    } else t_find += ticks() - p0;
    samd_wipe(req, sizeof req);                /* it held the token */
    ac->steps_total++;
    unsigned m = 0;
    if (got > 0) {
        status = http_status_of(raw, (unsigned)got);
        int start = status == 200 ? http_body_start(raw, (unsigned)got) : -1;
        if (start >= 0) m = samd_content(raw + start, (unsigned)(got - start), reply, REPLY_MAX);
    }
    heap_release(mark);
    if (!m) {
        ac->direct_state = 2;
        samd_hist_pop(&ac->hist);              /* the question that failed comes back out; the turns before it stay */
        if (got < 0 && request_sent && (tls_last_error() == TLS_ERR_TIMEOUT || net_last_error() == NET_ERR_REPLY_TIMEOUT)) {
            kputs("sam: no answer in "); kdec(ask_ticks() / 100); kputs("s ("); kputs(sv->host); kputs(")\n");
            return -2;                         /* she may still be answering: never ask twice */
        }
        kputs("samantha: "); kputs(sv->host);
        if (raw && !found) kputs(": the name did not resolve\n");
        else if (got < 0 && tls_last_error() == TLS_ERR_ENTROPY) kputs(": hardware randomness unavailable\n");
        else if (status && status != 200) { kputs(" said "); kdec((unsigned)status); kputs("\n"); }
        else kputs(" did not answer\n");
        return -1;
    }
    reply[m] = 0;
    ac->direct_state = 1;
    take_model(ASK_DEFAULT_MODEL, sizeof ASK_DEFAULT_MODEL - 1);
    samd_hist_add(&ac->hist, "assistant", reply, m);
    *ans = reply;
    return (int)m;
}

int app_open_name(const char *name);         /* main.c */
int browse_command(const char *q, unsigned n);   /* browser.c: the agent's [[browse URL]] runs it directly */
int calc_eval_str(const char *src, int deg, char *out);   /* calc.c: 0 ok, out holds 32 bytes */
void input_drain(void);                      /* main.c: the keys that queued during a request */

/* [[app NAME]]: the answer's first ``` block, a Plank program, built on the Pi. Only when the person asked for an app,
   and only an admin's (or a Pi with no accounts): it writes JT/APPS. The app is never signed, so card_find runs it only
   for an admin; it opens at once when it may. */
int app_dock_card(const char *name);                                         /* appwin.c */
/* 6.94.0: plankc on the card builds it here, with no Mac: her code goes to JT/NAME.PK, then `plankc img NAME.PK
   PLANKC/RT.PK APPS/NAME.APP` runs to its end. When it cannot build it, plankc leaves its reason in JT/APPS/NAME.ERR, which
   goes back to her as the next turn. 0 when the card has no plankc or no runtime. */
void plankc_runtime(int shared); int plankc_inside(void);   /* ufile.c */
int fat_mkdir(const char *name);
#define APP_HERE_SECS 120          /* plankc compiles her program and its runtime; a few seconds on the board */
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);   /* main.c */
static int app_build_here(const char *name, unsigned k, const char *src, unsigned len) {
    char up[9], file[16], words[64]; unsigned f = 0, w = 0; char probe[1];
    for (unsigned i = 0; i < k; i++) up[i] = (name[i] >= 'a' && name[i] <= 'z') ? (char)(name[i] - 32) : name[i];
    up[k] = 0;
    if (!sd_ready() || !sd_enter_jt(1)) return 0;
    fat_cwd_set(0);
    if (plankc_inside()) plankc_runtime(1);   /* 16.2.0: the release image carries plankc, so a card that never had it builds too */
    else {
        int has_rt = sd_enter_jt(0) && fat_chdir("PLANKC") && fat_read_file("RT.PK", probe, 1) > 0;
        fat_cwd_set(0);
        int has_pc = has_rt && sd_enter_jt(0) && fat_chdir("APPS") && fat_read_file("PLANKC.APP", probe, 1) > 0;
        fat_cwd_set(0);
        if (!has_pc) return 0;
    }
    if (sd_enter_jt(0) && (fat_chdir("APPS") || (fat_mkdir("APPS") && fat_chdir("APPS")))) {   /* the reason from last time goes */
        for (unsigned i = 0; i < k; i++) file[f++] = up[i];
        for (const char *p = ".ERR"; *p; p++) file[f++] = *p;
        file[f] = 0; fat_delete(file);
    }
    fat_cwd_set(0);
    f = 0;
    for (unsigned i = 0; i < k; i++) file[f++] = up[i];
    for (const char *p = ".PK"; *p; p++) file[f++] = *p;
    file[f] = 0;
    if (sd_write(file, src, len) != 1) { kputs("app: could not write JT/"); kputs(file); kputs("\n"); result_puts("the card did not take the code\n"); return 1; }
    for (const char *p = "img "; *p; p++) words[w++] = *p;
    for (unsigned i = 0; i < f; i++) words[w++] = file[i];
    for (const char *p = " PLANKC/RT.PK APPS/"; *p; p++) words[w++] = *p;
    for (unsigned i = 0; i < k; i++) words[w++] = up[i];
    for (const char *p = ".APP"; *p; p++) words[w++] = *p;
    kputs("app: building "); kputs(name); kputs(" on the Pi\n");
    unsigned long st = 1;
    int r = userrun_wait("plankc", 6, words, w, APP_HERE_SECS, &st);
    if (r == -1) return 0;   /* plankc went between the look and the run */
    if (r == -6) { kputs("app: the build ran too long\n"); result_puts("the build ran too long\n"); return 1; }
    if (r < 0) { kputs("app: plankc would not start\n"); result_puts("plankc would not start\n"); return 1; }
    if (st == 0) {
        int opened = app_dock_card(name);
        kputs("app: built "); kputs(name); kputs(opened ? " on the Pi, opened it\n" : " on the Pi, in JT/APPS: sudo userrun "); if (!opened) { kputs(name); kputs("\n"); }
        result_puts(opened ? "built and opened\n" : "built; not signed, so an admin opens it with sudo userrun\n");
        return 1;
    }
    static char why[501]; int n = -1;
    f = 0; for (unsigned i = 0; i < k; i++) file[f++] = up[i]; for (const char *p = ".ERR"; *p; p++) file[f++] = *p; file[f] = 0;
    if (sd_enter_jt(0) && fat_chdir("APPS")) n = fat_read_file(file, why, 500);
    fat_cwd_set(0);
    kputs("app: it did not build on the Pi\n");
    if (n > 0) say_wrapped("app: ", why, (unsigned)n);   /* plankc's words, into the result for her next turn */
    else result_puts("plankc stopped without saying why\n");
    return 1;
}

static void app_build(const char *t, unsigned k) {
    char name[9]; unsigned at = 0, len = code_block(said, said_n, &at);
    int okname = k > 0 && k <= 8;
    for (unsigned i = 0; i < k && okname; i++) { char c = (char)(t[i] | 32); okname = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; name[i] = c; }
    if (!okname) { kputs("app: not an app name\n"); result_puts("not an app name (1 to 8 of a-z, 0-9, - and _)\n"); return; }
    name[k] = 0;
    if (!named_in(sam_q, sam_qn, "app") && !named_in(sam_q, sam_qn, "game")) { kputs("app: you did not ask for an app, not built\n"); result_puts("refused, the person did not ask for an app\n"); return; }
    if (!sudo_may_write()) { kputs("app: only an admin adds an app\n"); result_puts("refused, not an admin\n"); return; }
    if (!len) { kputs("app: no code block to build\n"); result_puts("no code block\n"); return; }
    if (app_build_here(name, k, said + at, len)) return;
    kputs("app: no plankc on the card to build it\n"); result_puts("no plankc on the card\n");
}

/* Runs the recorded actions, printing each outcome, and writes the same outcomes into `result` for the next turn. */
static unsigned rlen_before; static void (*saved_out)(const char *);
static void tee(const char *s) { real_puts(s); result_puts(s); }   /* a command's line to the Terminal and into the result */   /* the answer whose actions run, for [[save]] */
static const char *l_kept(int note, const char *t, unsigned n);   /* samlocal.h: keeps a note or a reminder, and says how it went */
static void run_actions(void) {
    static const char *const names[] = {"", "note", "led blink", "say", "open", "browse", "calc", "status", "save", "list", "read", "app"};
    rlen = 0; capturing = 1;
    result_puts("The Pi ran your actions. Results:\n");
    for (unsigned a = 0; a < act_n; a++) {
        const char *t = act_text[a]; unsigned k = 0; while (t[k]) k++;
        capturing = 0;
        if (act_kind[a] == ACT_UNKNOWN) { kputs("agent: ignored [["); kputs(t); kputs("]]\n"); continue; }
        capturing = 1;
        result_puts(act_kind[a] >= ACT_PLUGIN ? plugins[act_kind[a] - ACT_PLUGIN].name : names[act_kind[a]]); if (k) { result_puts(" "); result_puts(t); } result_puts(": ");
        switch (act_kind[a]) {
        case ACT_NOTE: {                       /* 16.2.0: kept in Notes; before, only printed */
            const char *why = l_kept(1, t, k);
            say_wrapped("pi: ", t, k); kputs("note: "); kputs(why); kputs("\n"); result_puts(why); result_puts("\n");
            break; }
        case ACT_SAY: say_wrapped("say: ", t, k); if (talk_turn) talk_hear(t, k); else voice_fetch(t, k); break;   /* the caption, then her voice from the service */
        case ACT_LED:
#ifdef PI_BUILD
            led_blink(4); result_puts("blinked\n");
#else
            kputs("pi: no green light on QEMU\n"); result_puts("no light on QEMU\n");
#endif
            break;
        case ACT_OPEN: {
            int ok = app_open_name(t);
            kputs(ok ? "pi: opened " : "pi: no app named "); kputs(t); kputs("\n");
            result_puts(ok ? "opened\n" : "no such app\n");
            break; }
        case ACT_CALC: {
            char out[32]; int err = calc_eval_str(t, 0, out);
            kputs("calc: "); kputs(t); kputs(" = "); kputs(err ? "error" : out); kputs("\n");
            result_puts(err ? "error\n" : out); if (!err) result_puts("\n");
            break; }
        case ACT_STATUS: {
            char st[80]; pi_status(st);
            kputs("pi: "); kputs(st); kputs("\n"); result_puts(st); result_puts("\n");
            break; }
        case ACT_SAVE: {                       /* asked-for files only, into JT/ (emmc.c refuses boot files and non 8.3 names) */
            unsigned at = 0, len = code_block(said, said_n, &at); int ok = 0;
            if (!named_in(sam_q, sam_qn, t)) { kputs("save: "); kputs(t); kputs(" was not in your question, not saved\n"); result_puts("refused, not named by the person\n"); break; }
            int homed = home_active();            /* 4.11.0: signed in, the file goes to the person's own folder, whoever they are */
            if (!homed && !sudo_may_write()) { kputs("save: only an admin saves files\n"); result_puts("refused, not an admin\n"); break; }
            if (accounts_protected(t)) { kputs("save: "); kputs(t); kputs(" is kept by adduser, passwd and makeadmin\n"); result_puts("refused, an account file\n"); break; }
            if (!len) { kputs("save: no code block to save\n"); result_puts("no code block\n"); break; }
            if (!sd_ready()) { kputs("save: no SD card\n"); result_puts("no SD card\n"); break; }
            ok = (homed ? home_save(t, said + at, len) : sd_write(t, said + at, len)) == 1;
            kputs(ok ? (homed ? "save: wrote ~/" : "save: wrote JT/") : "save: could not write "); kputs(t); kputs(ok ? (homed ? ", cat ~/" : ", cat JT/") : "\n"); if (ok) { kputs(t); kputs(" to read it\n"); }
            result_puts(ok ? "saved\n" : "not saved\n");
            break; }
        case ACT_APP: app_build(t, k); break;
        case ACT_LIST: {                       /* what is in JT/: the same lines `ls JT` prints, sent back to her too */
            rlen_before = rlen; saved_out = cmd_out;
            if (home_active()) cmd_run("ls ~", 4, tee); else cmd_run("ls JT", 5, tee);
            cmd_out = saved_out;           /* cmd_run left its own printer set; the next action prints through the old one */
            if (rlen == rlen_before) result_puts("nothing in JT/\n");
            break; }
        case ACT_READ: {                       /* JT/NAME as text, through cat; an 8.3 name only, so no path can be built */
            char cmd[ACT_LEN + 8]; unsigned o = 0, okname = k > 0 && k <= 12;
            for (unsigned i = 0; i < k; i++) okname = okname && ((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '_' || t[i] == '-' || t[i] == '.');
            if (!okname) { kputs("read: not a file name\n"); result_puts("not a file name\n"); break; }
            for (const char *p = home_active() ? "cat ~/" : "cat JT/"; *p; p++) cmd[o++] = *p;
            for (unsigned i = 0; i < k; i++) cmd[o++] = t[i];
            rlen_before = rlen; saved_out = cmd_out;
            cmd_run(cmd, o, real_puts);   /* cat prints through say_wrapped, which the result buffer already sees */
            cmd_out = saved_out;
            if (rlen == rlen_before) result_puts("no such file\n");
            break; }
        case ACT_BROWSE: {                     /* browser.c prints the page through say_wrapped, so it lands in result */
            char cmd[ACT_LEN + 8]; unsigned o = 0;
            for (const char *p = "browse "; *p; p++) cmd[o++] = *p;
            for (unsigned i = 0; i < k; i++) cmd[o++] = t[i];
            browse_command(cmd, o);
            break; }
        default:                               /* a plugin: its handler prints through say_wrapped, so its answer lands in result */
            plugins[act_kind[a] - ACT_PLUGIN].run(t, k);
            break;
        }
        capturing = 0;
    }
}

int ask_command(const char *q, unsigned n) {   /* cmd.c, before the browser: "stop" with nothing running, and the slash commands */
    if (is_stop(q, n)) {
        if (sam_state) { stop_flag = 1; kputs("sam: stopping after this step\n"); }
        else { talk_hush(); kputs("agent: nothing running\n"); }
        return 1;
    }
    return slash(q, n);
}
void ask_claude(const char *q, unsigned n) {   /* cmd.c: `llm PROMPT` */
    if (n == 7 && starts(q, n, "llm get")) { llm_get(); return; }
    if (n == 8 && starts(q, n, "llm stop")) { llm_get_stop(); return; }
    if (llm_get_say()) return;                 /* the new one is arriving where the old one was */
    if (n <= 4) { kputs(llm_loaded() ? llm_name() : llm_have() ? "a model is on the card; llm QUESTION asks it" : "no model on the card; llm get fetches one, about 530 MB"); kputs("\n"); return; }
    if (sam_state) { kputs("sam: still thinking\n"); return; }
    talk_begin();
    q += 4; n -= 4; if (n > ASK_MAX) n = ASK_MAX;
    for (unsigned i = 0; i < n; i++) sam_q[i] = q[i];
    sam_qn = n; sam_state = 1; only_local = 1;
}
int ask_busy(void) { return sam_state != 0; }   /* cmd.c: `sam` is waiting on the service, so the network and the heap are taken */
#include "samlocal.h"   /* 15.12.0: sums, the weather, the time, the date and "open X", answered here */
void remind_act(const char *q, unsigned n) { const char *why = l_kept(0, q, n); kputs("remind: "); kputs(why); kputs("\n"); result_puts(why); result_puts("\n"); }
static void act_said(const char *what, const char *why) { kputs(what); kputs(": "); kputs(why); kputs("\n"); result_puts(why); result_puts("\n"); }
/* 30.3.0: the day comes as the person said it and is worked out here: the service is never told this Pi's date, so it could only
   guess one. "YYYY-MM-DD TEXT", what 30.2.0 asked for, still works. */
void event_act(const char *q, unsigned n) {
    long day = 0, today = cal_utc() ? (long)(cal_local() / 86400) : 0; unsigned cut = 0, i; l_n = 0;
    while (cut < n && q[cut] != '|') cut++;
    if (cut == n) { cut = n > 11 && q[4] == '-' && q[10] == ' ' ? 10 : 0; }
    for (i = cut + 1; i < n && q[i] == ' '; ) i++;
    unsigned dn = cut; while (dn && q[dn - 1] == ' ') dn--;
    int hit = dn && i < n ? l_date(q, dn, today, &day) : 0;
    if (!hit) { act_said("event", "it needs a day and a name"); return; }
    if (hit == 2) { l_put("Is that "); l_day(day, 0); l_put(" or "); l_day(day + 7, 0); l_put("? Say it with the date."); }
    else l_event(q + i, n - i, day);
    act_said("event", l_out);
}
void watch_act(const char *q, unsigned n) {
    char s[12]; unsigned k = 0;
    for (; k < n && k < 10; k++) { char c = q[k]; if (c >= 'a' && c <= 'z') c -= 32; if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) break; s[k] = c; }
    s[k] = 0;
    int r = !k || k < n ? -1 : watch_set(s, k, 1);
    act_said("watch", r < 0 ? "that is not a symbol" : r == 1 ? "It's in Stocks." : r == 2 ? "Stocks holds eight. Take one off first." : r == 3 ? "It is there already." : "The card did not take it.");
}
/* 30.4.0. The weather is fetched here in one go, as [[browse]] is: the turn is over and the next one waits for these words. */
void set_act(const char *q, unsigned n) { l_n = 0; act_said("set", t_do(q, n) ? l_out : "that is not a setting with that value"); }   /* 30.8.0 */
void town_act(const char *q, unsigned n) {
    int here = n == 4 && starts(q, n, "here"); l_n = 0;
    if (!here && !l_town_ok(q, n)) { act_said("town", "that is not a town"); return; }
    if (!sd_ready()) { act_said("town", "There is no card in, so I can't keep that."); return; }
    unsigned k = 0; for (; !here && k < n; k++) wx_town[k] = q[k];
    wx_town[k] = 0; wx_tomorrow = 0; wx_keep = here ? 2 : 1;
    if (here && !town_set("", 0)) { wx_keep = 0; act_said("town", "The card did not take it."); return; }
    if (!here || feeds_weather_stale()) wx_fetch();
    l_weather_text(); act_said("town", l_out);
}
void mail_act(const char *q, unsigned n) {   /* ADDRESS | SUBJECT | TEXT, only to an address the person typed (Turing's law 12, as [[save]]): a page she read cannot pick one */
    unsigned a = 0, b, e, i; char to[64];
    while (a < n && q[a] != '|') a++;
    for (e = a; e && q[e - 1] == ' '; ) e--;
    if (a == n || !l_address(q, e)) { act_said("mail", "it needs one address, a subject and the words"); return; }
    for (i = 0; i < e; i++) to[i] = q[i];
    to[e] = 0;
    if (!named_in(sam_q, sam_qn, to)) { act_said("mail", "refused, the person did not type that address"); return; }
    for (a++; a < n && q[a] == ' '; ) a++;
    for (b = a; b < n && q[b] != '|'; ) b++;
    for (e = b; e > a && q[e - 1] == ' '; ) e--;
    if (b < n) for (b++; b < n && q[b] == ' '; ) b++;
    else { b = a; e = a; }                     /* no second bar: the words alone */
    if (b >= n) { act_said("mail", "it has no words"); return; }
    act_said("mail", l_drafted(to, i, q + a, e - a, q + b, n - b));
}
void play_act(const char *q, unsigned n) { l_n = 0; act_said("play", l_played(q, n) ? l_out : "no song on the card is called that"); }
int app_minimize_front(void);   /* appwin.c: the app in front goes to the Dock */
void minimize_act(const char *q, unsigned n) { (void)q; (void)n; act_said("minimize", app_minimize_front() ? "It is in the Dock." : "No app window is in front."); }   /* 34 */
int app_switch_front(void);   /* appwin.c: the next app window comes to the front, as Cmd+Tab */
void switch_act(const char *q, unsigned n) { (void)q; (void)n; act_said("switch", app_switch_front() ? "The next window is in front." : "There is no other app window on this desktop."); }   /* 30.33.0 */
int app_restore_min(void);   /* appwin.c: the first minimized app window of this desktop comes back from the Dock */
void restore_act(const char *q, unsigned n) { (void)q; (void)n; act_said("restore", app_restore_min() ? "It is back on the desktop." : "No app window is in the Dock."); }   /* 35 */
int app_close_front(void);   /* appwin.c: the app in front gets its red dot's close click */
void close_act(const char *q, unsigned n) { (void)q; (void)n; act_said("close", app_close_front() ? "It is closing." : "No app window is in front."); }   /* 36 */
int app_fill_front(void);   /* windows.c: the app in front fills the desktop, or goes back to its size */
void fill_act(const char *q, unsigned n) { (void)q; (void)n; int r = app_fill_front(); act_said("fill", r == 1 ? "It fills the screen." : r ? "It is back to its own size." : "No app window is in front."); }   /* 30.37.0 */
void scroll_act(const char *q, unsigned n) {   /* 30.39.0: samsee.h see_scroll, what a spoken "scroll down" does */
    int down = n == 4 && starts(q, n, "down"), up = n == 2 && starts(q, n, "up");
    if (!down && !up) { act_said("scroll", "it goes down or up"); return; }
    act_said("scroll", !see_scroll(down) ? "There is no app open." : down ? "It is scrolling down." : "It is scrolling up.");
}
void menubar_notify(const char *message);      /* desk.c */
static unsigned turn_step;                     /* her answers to this question so far */
#include "samplan.h"     /* 30.7.0: several things asked at once, done and checked one by one */
/* For 33. What she sees is the words of the window in front, numbered (samsee.h). They are data: Turing says so to the model. */
void see_start(void); int see_ready(void); const char *see_name(void); unsigned see_words(void); const char *see_word_at(unsigned i); int see_show(unsigned i); int see_press(unsigned i); int see_any(void);   /* samsee.h */
static int see_hold, see_tried, see_ask;                /* a look is under way: 1 for her, 2 for a question the Pi answers; it found nothing, so she is asked */
void see_act(const char *q, unsigned n) { (void)q; (void)n; see_hold = 1; see_start(); kputs("pi: looking at the screen\n"); result_puts("looked\n"); }
extern int con_quiet; void uart_puts(const char *s); void uart_putc(char c); void reader_say(const char *t);
/* 40.1.0: the reader reads the window in front, top to bottom, with her eyes (samsee.h). ponytail: the first 300 letters;
   reading on from there when somebody asks for it. */
static void read_poll(void) {
    if (rd_read == 1) { if (see_hold) return; see_start(); rd_read = 2; }
    if (!see_ready()) return;
    rd_read = 0;
    const char *w = see_name(); unsigned k = see_words(), n = 0;
    static char t[sizeof reader_text];
    for (unsigned i = 0; i <= k; i++) {
        const char *s = i ? see_word_at(i - 1) : w ? w : "No window is open";
        unsigned l = 0; while (s[l]) l++;
        if (n + l + 3 > sizeof t) break;
        for (unsigned j = 0; j < l; j++) t[n++] = s[j];
        t[n++] = '.'; t[n++] = ' ';
    }
    t[n ? n - 1 : 0] = 0;
    con_quiet = 1; uart_puts("reader read "); uart_puts(t); uart_putc('\n');
    reader_say(t); rd_private = 1;
}
static void see_list(void) {                   /* into the result she gets next, and not onto the Terminal: it can be forty lines */
    const char *w = see_name(); unsigned k = see_words(), i = 0; char d[8];
    capturing = 1;
    if (!w) { result_puts("No app is open, only the Terminal.\n"); capturing = 0; return; }
    result_puts("The front window is "); result_puts(w); result_puts(k ? ". On it, as number and words:\n" : ". It shows no words I can read.\n");
    for (; i < k && rlen < RESULT_MAX - 80; i++) { d[put_dec(d, i + 1)] = 0; result_puts(d); result_puts(" "); result_puts(see_word_at(i)); result_puts("\n"); }
    if (i < k) result_puts("and more below\n");
    capturing = 0;
}
void show_act(const char *q, unsigned n) {
    unsigned v = 0, i = 0; while (i < n && q[i] >= '0' && q[i] <= '9' && v < 1000) v = v * 10 + (unsigned)(q[i++] - '0');
    const char *t = v ? see_word_at(v - 1) : 0;
    if (!t || i < n || !see_show(v - 1)) { act_said("show", "there is no such number on the list"); return; }
    act_said("show", t);
}
/* "which button makes a new note", "where is Search", "what is on my screen": answered from the window itself, with or without a network. */
static const char *see_q; static unsigned see_qn;   /* what is to be pressed, its verb gone: "Press New Note" is no better a match for it */
static int l_look(const char *q, unsigned n) {
    static const char *const what[] = {"what's on my screen", "what is on my screen", "whats on my screen", "what's on the screen", "what is on the screen", "what am i looking at", "what app is this", "what app is open", "what window is this", "which app is open", "which app is this", "can you see my screen", "read the screen", "look at my screen"};
    static const char *const where[] = {"where is", "where's", "wheres", "where are", "where do i", "which button", "what button", "what do i press", "what do i click", "which one do i press", "show me where", "point to", "point at"};
    const char *p = q; unsigned m = n;
    while (m && (p[m - 1] == '?' || p[m - 1] == '.' || p[m - 1] == ' ')) m--;
    see_ask = 0;
    for (unsigned i = 0; i < sizeof what / sizeof *what; i++) if (l_starts(p, m, what[i]) == m) see_ask = 1;
    if (!see_ask && l_lead(&p, &m, L_OF(where))) see_ask = 2;
    static const char *const press[] = {"press the", "click on the", "click on", "click the", "tap on the", "tap on", "tap the", "press", "click", "tap", "hit the", "push the"};
    if (!see_ask && see_any() && l_lead(&p, &m, L_OF(press)) && m) { see_ask = 3; see_q = p; see_qn = m; }   /* 30.10.0, for 40: "press New Note" presses it */
    return see_ask && (see_ask == 1 || see_any());
}
static int l_saw(void) {
    const char *w = see_name(); unsigned k = see_words(), best = 0, at = 0; l_n = 0;
    if (see_ask == 1) {
        if (!w) { l_put("No app is open, only the Terminal."); return l_say(); }
        l_put(w); l_put(k ? " is open. It says: " : " is open, with no words I can read.");
        for (unsigned i = 0; i < k && i < 12 && l_n + 60 < sizeof l_out; i++) { if (i) l_put(", "); l_put(see_word_at(i)); }
        if (k) l_put(k > 12 ? " and more." : ".");
        return l_say();
    }
    for (unsigned i = 0; i < k; i++) {         /* the name with the most words of it in the question, every word of it there: "New Note" for "make a new note" */
        const char *t = see_word_at(i); unsigned l = 0, j = 0, hit = 0, miss = 0; char o[24];
        while (t[l]) l++;
        while (k_word(t, l, &j, o)) { if (see_ask == 3 ? k_has(see_q, see_qn, o) : k_has(sam_q, sam_qn, o)) hit++; else miss++; }
        if (!miss && hit > best && hit <= 5) { best = hit; at = i; }
    }
    if (!best || !w) return 0;
    const char *t = see_word_at(at); char note[64]; unsigned o = 0;
    for (const char *p = "Press "; *p; p++) note[o++] = *p;
    for (unsigned i = 0; t[i] && o < sizeof note - 1; i++) note[o++] = t[i];
    note[o] = 0;
    if (see_ask == 3) {
        if (see_press(at)) { l_put("Pressed "); l_put(t); l_put(" in "); l_put(w); l_put("."); return l_say(); }
        l_put("In "); l_put(w); l_put(", press "); l_put(t); l_put(". I can only show it there, so I put a ring round it.");
        see_show(at); return l_say();
    }
    l_put("In "); l_put(w); l_put(", press "); l_put(t); l_put(". I put a ring round it.");
    if (see_show(at)) menubar_notify(note);    /* the window may now be over the Terminal, so it is said in the menu bar too */
    return l_say();
}
static void know_wipe(void) { samd_wipe(k_last, sizeof k_last); samd_wipe(turn_known, sizeof turn_known); turn_known_n = 0; }   /* the next person is told nothing of this one's */
/* 30.5.0. A page or a file she read must not be able to plant a fact that every later question carries, so each word of it has to be one
   the person has just typed. */
void know_act(const char *q, unsigned n) {
    char w[24]; unsigned said_it = 0, other = 0; l_n = 0;
    for (unsigned i = 0; k_word(q, n, &i, w); ) if (!k_in(w, K_SMALL " their his her they he she has user person ")) { if (k_has(sam_q, sam_qn, w)) said_it++; else other++; }
    act_said("remember", !said_it || other ? "refused, those are not the person's own words" : k_keep(q, n));
}
void forget_act(const char *q, unsigned n) {
    l_n = 0;
    if (!k_has(sam_q, sam_qn, "forget") && !k_has(sam_q, sam_qn, "remember")) { act_said("forget", "refused, the person did not ask"); return; }
    int k = mem_load(), f = k > 0 ? k_find(q, n, k) : -1;
    if (f < 0) { act_said("forget", "there is no such fact"); return; }
    k_forget(f); act_said("forget", l_out);
}
/* ---- The chat view. Lines are kept as plain text, already wrapped; the window shows the newest ones above the input row. */
#define TUI_LINES 160
#define TUI_W 64
static char tui_h[TUI_LINES][TUI_W]; static unsigned char tui_by[TUI_LINES]; static int tui_mine;   /* 30.13.0: 1 for a line you said, wrapped ones too */
static char mime[400]; static unsigned mime_n, mime_t0; static int mime_m, mime_w, mime_hers;   /* mime_line, below: her mouth now, and its corners */
static char voiced[400]; static unsigned voiced_n;   /* what the clip that is playing says */
static void tui_forget(void) {
    accounts_wipe(tui_h, sizeof tui_h); accounts_wipe(mime, sizeof mime); accounts_wipe(voiced, sizeof voiced); mime_n = voiced_n = 0; mime_m = mime_w = mime_hers = 0;
    tui_n = 0; tui_up = 0;
    if (!sam_state) tui_on = 0;                  /* a chat view with nothing in flight is closed; an answer still coming keeps its view */
}
static char tui_cur[TUI_W]; static unsigned tui_cn;           /* the line her output is still writing */
static char tui_head_last[TUI_W + 40];
static unsigned tui_width(void) { int c = con_columns(); return c >= 20 && c < ASK_WIDTH ? (unsigned)c : ASK_WIDTH; }
static void tlog(const char *a, const char *b) {              /* "tui| a b" to the UART only */
    char o[TUI_W + 96]; unsigned n = 0;
    for (const char *p = "tui| "; *p; p++) o[n++] = *p;
    for (; *a && n < sizeof o - 2; a++) o[n++] = *a;
    for (; *b && n < sizeof o - 2; b++) o[n++] = *b;
    o[n++] = '\n'; o[n] = 0;
    tui_log(o);
}
static unsigned tui_body(void) { unsigned r = (unsigned)con_rows_total(); return r ? r : 20; }   /* 30.29.2: every row is history; the header and its rule are gone (Joshua: "just the chat and her") */
static unsigned tui_total(void) { return tui_n + (sam_state ? 1 : 0); }                                           /* the thinking marker is a row too */
static void tui_paint(int full) {
    static char head[TUI_W + 8], rule[TUI_W + 8], think[TUI_W + 8];
    static const char *rows[96]; static unsigned char mine[96];
    if (full) con_tui_begin();   /* first: it settles how many rows there are */
    unsigned R = (unsigned)con_rows_total(), w = tui_width(), body = tui_body(), total = tui_total();
    const struct samd_service *sv = sam_service();   /* 15.2.0: the service, when she is asked through it first */
    char right[24]; unsigned rn = 0;
    for (const char *p = sv && !said_here ? sv->host : "on this computer"; *p && rn < 22; p++) right[rn++] = *p;
    right[rn] = 0;
    for (unsigned i = 0; i < w; i++) { head[i] = ' '; rule[i] = '-'; }
    head[w] = rule[w] = 0;
    { const char *t = "Samantha"; for (unsigned i = 0; t[i]; i++) head[i] = t[i]; }
    for (unsigned i = 0; i < rn && rn < w; i++) head[w - rn + i] = right[i];
    { const char *t = tui_quit ? "thinking (leaving when she answers)" : "thinking...";
      unsigned i = 0; for (; t[i]; i++) think[i] = t[i]; think[i] = 0; }
    unsigned max_up = total > body ? total - body : 0;
    if (tui_up > max_up) tui_up = max_up;
    unsigned end = total - tui_up, start = end > body ? end - body : 0;
    for (unsigned r = 0; r < R && r < 96; r++) { rows[r] = 0; mine[r] = 0; }
    for (unsigned i = start; i < end && i - start < 96; i++) { rows[i - start] = i < tui_n ? tui_h[i] : think; mine[i - start] = i < tui_n && tui_by[i]; }
    con_tui_rows(rows, mine, R < 96 ? R : 96);
    { unsigned same = 1, i = 0; for (; head[i] || tui_head_last[i]; i++) if (head[i] != tui_head_last[i]) { same = 0; break; }
      if (!same || full) { for (i = 0; head[i]; i++) tui_head_last[i] = head[i]; tui_head_last[i] = 0; tlog("head ", head); } }
    { char v[40]; unsigned n = 0;
      n += put_dec(v + n, end > start ? start + 1 : 0); v[n++] = '-'; n += put_dec(v + n, end); v[n++] = '/'; n += put_dec(v + n, total);
      v[n++] = ' '; v[n++] = 'u'; v[n++] = 'p'; v[n++] = ' '; n += put_dec(v + n, tui_up); v[n] = 0; tlog("view ", v); }
    if (sam_state) tlog("marker ", think);
    prompt_row(ac->line, ac->len);
}
static void prompt_row(const char *s, unsigned n) {
    char shown[ASK_MAX + 1];
    if (hide_password(s, n, shown)) s = shown;      /* the password is never drawn, in the Terminal or the chat view */
    if (!tui_on && sam_state && !n) { s = "thinking..."; n = 11; }   /* 15.12.0: the only sign of a question in flight; typing replaces it */
    if (!tui_on) { con_prompt(s, n); return; }
    char line[ASK_MAX + 8]; unsigned k = 0;
    for (; k < n; k++) line[k] = s[k];
    line[k] = 0;
    con_tui_input("you: ", s, n);
    tlog("input you: ", line);
}
/* 30.13.0, Joshua: "she should be animated when she responds". With no service there is no voice, so her mouth had nothing to
   follow. She mouths the answer instead: the letters at the pace of speech, each in its own shape (face_warp.h fw_letter). */
static void mime_line(const char *l) {   /* a line of the conversation: hers is hers until yours */
    unsigned n = 0; while (l[n]) n++;
    if (starts(l, n, "you: ")) { mime_hers = 0; mime_n = 0; return; }
    if (starts(l, n, "sam: ")) { mime_hers = 1; mime_n = 0; mime_t0 = ticks(); l += 5; }
    if (!mime_hers) return;
    if (mime_n && mime_n < sizeof mime) mime[mime_n++] = ' ';
    while (*l && mime_n < sizeof mime) mime[mime_n++] = *l++;
}
int con_tui_letter(int c, int *wide);     /* console.c: how far a letter opens her mouth, and how wide it is */
static int mime_level(unsigned now, int *wide) {   /* 0 to 100, for the letter she is at; 0 when she has said it */
    if (talk_n) { mime_t0 = now; return 0; }   /* her voice is on its way: the lips wait for it */
    unsigned at = (now - mime_t0) * 13 / 100;
    if (at < mime_n) return con_tui_letter(mime[at], wide);
    mime_n = 0; return 0;
}
static void tui_commit(const char *l) {
    mime_line(l);
    if (tui_n == TUI_LINES) { for (unsigned i = 1; i < TUI_LINES; i++) for (unsigned k = 0; k < TUI_W; k++) tui_h[i - 1][k] = tui_h[i][k]; for (unsigned i = 1; i < TUI_LINES; i++) tui_by[i - 1] = tui_by[i]; tui_n--; }
    tui_by[tui_n] = tui_mine || (l[0] == 'y' && l[1] == 'o' && l[2] == 'u' && l[3] == ':');
    unsigned k = 0; for (; l[k] && k < TUI_W - 1; k++) tui_h[tui_n][k] = l[k];
    tui_h[tui_n++][k] = 0;
    tlog("line ", l);
}
static int tui_chatter(const char *l) {   /* progress lines that belong to the UART log, not the conversation */
    unsigned n = 0; while (l[n]) n++;
    if (starts(l, n, "agent: step ") || starts(l, n, "samantha: thinking")
        || starts(l, n, "samantha: asking ") || starts(l, n, "tls: ") || starts(l, n, "browser: dns ok") || starts(l, n, "browser: tcp ok")
        || starts(l, n, "browser: tls ok") || starts(l, n, "browser: http 200") || starts(l, n, "browser: body ")) return 1;   /* 15.8.2: the service path's and tls_ask's too */
    /* 30.0.1: nor what she did to answer with no network. Why there is no service shows only when nothing on the card will answer instead */
    if ((starts(l, n, "llm: ") || starts(l, n, "hear: ")) && n > 6 && ((l[5] >= '0' && l[5] <= '9') || (l[6] >= '0' && l[6] <= '9'))) return 1;
    if (starts(l, n, "samantha: ") && !starts(l, n, "samantha: JT/") && !starts(l, n, "samantha: the question")) return llm_have();
    if (!starts(l, n, "sam: ")) return 0;                         /* "sam: 3.2s (find 0.1, tls 0.2, wait 2.9)" */
    unsigned i = 5; while (i < n && l[i] >= '0' && l[i] <= '9') i++;
    return i > 5 && i + 4 < n && l[i] == '.' && l[i + 2] == 's' && l[i + 3] == ' ' && l[i + 4] == '(';
}
static void tui_puts(const char *s) {   /* cmd_out while the chat view is up: whole lines into the history */
    int dirty = 0;
    if (!tui_on) { real_puts(s); return; }
    for (; *s; s++) {
        if (*s == '\n') {
            tui_cur[tui_cn] = 0;
            if (tui_chatter(tui_cur)) { real_puts(tui_cur); real_puts("\n"); } else { tui_commit(tui_cur); dirty = 1; }
            tui_cn = 0;
        } else if (tui_cn < TUI_W - 1) tui_cur[tui_cn++] = *s >= 32 && *s < 127 ? *s : '?';
    }
    if (dirty) { tui_up = 0; tui_paint(0); }
}
static void tui_enter(void) {
    if (sam_state) { kputs("sam: still thinking\n"); return; }
    sam_fill(1);
    tui_on = 1; tui_quit = 0; tui_up = 0; tui_cn = 0; ac->len = 0;
    tui_head_last[0] = 0;
    tok_load();                                   /* reads the card now, from the main loop */
    tui_log("tui| open\n");
    if (!tui_n) tui_commit("Type a question and press Enter. Esc leaves.");
    tui_paint(1);
}
static void tui_leave(void) {
    tui_on = 0; tui_quit = 0; ac->len = 0;
    tui_log("tui| closed\n");
    con_tui_end();                                 /* the Terminal's text and the shell prompt */
    sam_fill(0);
}
static void tui_escape(void) {
    talk_hush(); hear_hush();
    if (sam_state == 2) { stop_flag = 1; tui_quit = 1; tui_paint(0); }   /* in flight: leave once she has answered */
    else { sam_state = 0; tui_leave(); }                                 /* idle, or only queued: nothing to wait for */
}
static void tui_move(int up) { if (up) tui_up++; else if (tui_up) tui_up--; tui_paint(0); }
void ask_tui_scroll(unsigned code) {   /* main.c's Page Up 104, Page Down 109, Home 102, End 107 */
    unsigned b = tui_body(), half = b / 2 ? b / 2 : 1, total = tui_total(), max_up = total > b ? total - b : 0;
    if (code == 104) tui_up += half;
    else if (code == 109) tui_up = tui_up > half ? tui_up - half : 0;
    else if (code == 102) tui_up = max_up;
    else tui_up = 0;
    tui_paint(0);
}
int ask_tui(void) { return tui_on; }
static void tui_submit(void) {   /* Enter in the chat view: your line, then the same sam path as `sam QUESTION` */
    char q[ASK_MAX + 1]; unsigned n = ac->len;
    for (unsigned i = 0; i < n; i++) q[i] = ac->line[i];
    ac->len = 0;
    unsigned a = 0, b = n; while (a < b && q[a] == ' ') a++; while (b > a && q[b - 1] == ' ') b--;
    if (a == b) { prompt_row(ac->line, ac->len); return; }
    if (word_is(q + a, b - a, "/quit")) {
        if (sam_state == 2) { stop_flag = 1; tui_quit = 1; tui_paint(0); } else { sam_state = 0; tui_leave(); }
        return;
    }
    void (*saved)(const char *) = cmd_out;
    cmd_out = tui_puts;
    tui_cn = 0; tui_up = 0;
    tui_mine = 1; say_wrapped("you: ", q + a, b - a); tui_mine = 0;
    if (!ask_command(q + a, b - a)) sam_command(q + a, b - a);   /* "stop", the slash commands, else a question */
    cmd_out = saved;
    tui_paint(0);
}
/* Her voice on the Pi: [[say TEXT]] goes to the service's speech (hear.h speak_direct) and 16-bit mono PCM comes back
   (30.24.0; 8-bit until then, and Joshua heard it crackle under her: "she talks fine but you can hear crackling in the background"),
   queued on the app sound path (audio.c, DMA on the Pi) a piece at a time from ask_poll, so the desktop never waits on
   the speaker. A clip is capped at VOICE_MAX samples. No answer and the caption stands on its own. */
#define VOICE_RATE 22050
#define VOICE_MAX (SPEAK_RATE * 30)                              /* 30.19.0: a whole answer, 8 s until then */
#define VOICE_TEXT_MAX (sizeof voiced)                                       /* the longest text spoken */
#define SPEAK_RATE 16000                                         /* 15.6.0: the service's rate (hear.h); pcm16 since 30.24.0 */
static unsigned voice_rate = VOICE_RATE;                        /* this clip's rate */
int audio_voice_queue(const unsigned char *pcm, unsigned len, unsigned rate); int audio_voice_turn(void); void audio_voice_stop(void);   /* audio.c: bytes taken; 2 while she has the sound */
static unsigned char voice_pcm[VOICE_MAX * 2];                  /* signed 16-bit little-endian, as it came */
static unsigned voice_len, voice_pos;                           /* samples in the clip; bytes of it queued */
static void voice_pump(void) {
    if (voice_pos >= voice_len * 2) return;
    int took = audio_voice_queue(voice_pcm + voice_pos, voice_len * 2 - voice_pos, voice_rate);
    if (took > 0) voice_pos += (unsigned)took;
    if (voice_pos >= voice_len * 2) { kputs("voice: queued "); kdec(voice_len); kputs(" samples\n"); }
}
void audio_app_status(unsigned st[7]);     /* audio.c */
void con_tui_mouth(int mouth, int wide); void con_tui_lids(int shut);   /* console.c: the chat view's face */
int voice_level(int *wide) {   /* 0 to 100, how open her mouth is right now: the loudness of the clip at the point the sound path has reached */
    if (!voice_len || audio_voice_turn() != 2) return 0;
    unsigned st[7]; audio_app_status(st);
    if (!st[2]) return 0;
    unsigned at = st[6], win = voice_rate / 25;
    if (at >= voice_len) return 0;
    if (voiced_n) con_tui_letter(voiced[at * voiced_n / voice_len], wide);   /* the loudness says how far, the letter about there in what shape */
    if (at + win > voice_len) win = voice_len - at;
    unsigned sum = 0;
    for (unsigned i = 0; i < win; i++) { int d = (signed char)voice_pcm[(at + i) * 2 + 1]; sum += (unsigned)(d < 0 ? -d : d); }   /* the high byte: the same scale as the 8-bit clip had */
    unsigned m = win ? sum * 100 / (win * 24) : 0;   /* 24 of 127 is a loud vowel: a wide-open mouth */
    return m > 100 ? 100 : (int)m;
}
static void face_tick(void) {   /* ask_poll, 25 times a second while the chat view is up: her mouth follows her voice, and she blinks every 3 to 6 seconds */
    static const unsigned char lids[] = {45, 100, 85, 40, 12};
    static unsigned t, blink, rest = 300; static int last = -1;
    unsigned now = ticks();
    if (!tui_on || now - t < 4) return;
    t = now;
    if (now - blink >= rest) { blink = now; rest = 280 + (now * 2654435761u >> 24) * 5 / 4; }
    con_tui_lids((now - blink) / 4 < sizeof lids ? lids[(now - blink) / 4] : 0);
    if (!voice_len && !mime_n && !mime_m && !mime_w) return;
    int w = 0, m = voice_level(&w);
    if (voice_len && audio_voice_turn()) mime_n = 0;   /* her voice has it */
    else if (mime_n) m = mime_level(now, &w);
    mime_m = !m && mime_m < 4 ? 0 : mime_m + (m - mime_m) * 6 / 10;
    mime_w = !w && mime_w > -8 && mime_w < 8 ? 0 : mime_w + (w - mime_w) / 2;   /* the corners are slower than the jaw */
    con_tui_mouth(m = mime_m, mime_w);
    if (m / 25 != last) { last = m / 25; kputs("face: mouth="); kdec((unsigned)m); kputs("\n"); }
}
void reader_say(const char *t) { unsigned k = 0; while (t[k] && k + 1 < sizeof reader_text) { reader_text[k] = t[k]; k++; } reader_text[k] = 0; rd_private = 0; }   /* the newest line wins */
void reader_read(void) { if (!rd_read) rd_read = 1; }   /* desk.c, Cmd+F6 */
static void ahead_poll(void);
static void reader_speak(void) {   /* ask_poll, while Samantha is not mid-turn: one TLS round trip to the service's voice */
    char t[sizeof reader_text]; unsigned k = 0;
    for (; reader_text[k]; k++) t[k] = reader_text[k];
    t[k] = 0; reader_text[0] = 0;
    voice_keeps = !rd_private; voice_fetch(t, k); voice_keeps = 0;   /* a window's words stay off the card */   /* ponytail: a new line blocks the loop for that one round trip, as [[say]] does; a kept one (30.20.0) does not */
}
static int speak_direct(const struct samd_service *sv, char *body, unsigned b);   /* hear.h */
static int svc_short;                               /* hear.h: the last reply came short of what it promised */
/* 30.20.0: what the screen reader has read once is kept on the card (JT/VOICE/, a file named by the words), so the same line is
   her voice again at once: with no Wi-Fi, and past the service's four clips a minute. Joshua heard a voice made on the Pi itself
   and said no ("super robotic. You should be using 11 labs"), so offline she says what she has said before, or the caption stands.
   Only the reader's lines are kept: they are labels, never an answer. The file is a head (JTV1, her voice's number, how many
   letters, how many samples), the words, then the samples. Other words under the same name, a short file, or another voice's file
   is not played. When the folder is full it is emptied and learns again. */
#define KEPT_VOICE 2                      /* 30.24.0: 16-bit samples. A file of the 8-bit ones is not played, and is written over */                      /* the service's voice (Turing's SPEAK_VOICE and model): a new one makes the old files not hers */
#define KEPT_MAX (SPEAK_RATE * 12)        /* a line, not a speech */
#define KEPT_FILES 48
struct kept_head { char magic[4]; unsigned short voice, words; unsigned samples; };
static char kept_names[KEPT_FILES][13]; static unsigned kept_seen;
static void kept_see(const char *name, unsigned size, int is_dir) {
    (void)size; if (is_dir) return;
    if (kept_seen < KEPT_FILES) { unsigned i = 0; for (; name[i] && i < 12; i++) kept_names[kept_seen][i] = name[i]; kept_names[kept_seen][i] = 0; }
    kept_seen++;
}
static void kept_name(char name[13], const char *w, unsigned n) {   /* FNV-1a of the words, as eight letters and .PCM */
    unsigned h = 2166136261u ^ KEPT_VOICE;
    for (unsigned i = 0; i < n; i++) h = (h ^ (unsigned char)w[i]) * 16777619u;
    for (int i = 0; i < 8; i++) name[i] = "0123456789ABCDEF"[h >> (28 - 4 * i) & 15];
    name[8] = '.'; name[9] = 'P'; name[10] = 'C'; name[11] = 'M'; name[12] = 0;
}
static int kept_open(int make) {          /* into JT/VOICE. 0: no card, or no folder. The caller goes back with fat_cwd_set(0) */
    if (!sd_ready() || !sd_enter_jt(make)) return 0;
    if (fat_chdir("VOICE") || (make && fat_mkdir("VOICE") && fat_chdir("VOICE"))) return 1;
    fat_cwd_set(0); return 0;
}
/* the card's file for these words, when it is theirs; the card stays in JT/VOICE for the caller to read on */
static int kept_has(const char *w, unsigned n, char name[13], struct kept_head *h) {
    static char words[sizeof voiced];
    if (!n || !kept_open(0)) return 0;
    kept_name(name, w, n);
    int ok = fat_read_at(name, 0, h, sizeof *h) == (int)sizeof *h && h->magic[0] == 'J' && h->magic[1] == 'T' && h->magic[2] == 'V' && h->magic[3] == '1'
          && h->voice == KEPT_VOICE && h->words == n && h->samples && h->samples <= KEPT_MAX
          && fat_read_at(name, sizeof *h, words, n) == (int)n;
    for (unsigned i = 0; ok && i < n; i++) ok = words[i] == w[i];
    if (!ok) fat_cwd_set(0);
    return ok;
}
static int kept_play(void) {              /* 1: `voiced` was on the card, and is playing */
    char name[13]; struct kept_head h;
    if (!kept_has(voiced, voiced_n, name, &h)) return 0;
    int ok;
    voice_len = voice_pos = 0; ok = fat_read_at(name, (unsigned)sizeof h + voiced_n, voice_pcm, h.samples * 2) == (int)(h.samples * 2);
    fat_cwd_set(0);
    if (!ok) return 0;
    voice_len = h.samples; voice_pos = 0; voice_rate = SPEAK_RATE;
    kputs("voice: "); kdec(voice_len); kputs(" samples from the card\n");
    voice_pump();
    return 1;
}
static void kept_save(const char *w, unsigned n, const unsigned char *pcm, unsigned samples) {   /* a clip the service sent, to the card */
    char name[13]; struct kept_head h = {{'J', 'T', 'V', '1'}, KEPT_VOICE, (unsigned short)n, samples};
    if (!n || !samples || samples > KEPT_MAX || !kept_open(1)) return;
    kept_name(name, w, n);
    kept_seen = 0; fat_list(kept_see);
    unsigned long mark = heap_mark(); unsigned hl = (unsigned)sizeof h + n;
    unsigned bytes = samples * 2; unsigned char *f = kmalloc(hl + bytes); int ok = 0;
    if (f) {
        for (unsigned i = 0; i < sizeof h; i++) f[i] = ((const unsigned char *)&h)[i];
        for (unsigned i = 0; i < n; i++) f[sizeof h + i] = (unsigned char)w[i];
        for (unsigned i = 0; i < bytes; i++) f[hl + i] = pcm[i];
        if (kept_seen < KEPT_FILES) ok = fat_replace_file(name, f, hl + bytes) == 1;
        if (!ok && kept_seen) {   /* as many as it keeps, or no room left in the folder or on the card: empty it, and learn again */
            for (unsigned i = 0; i < kept_seen && i < KEPT_FILES; i++) fat_delete(kept_names[i]);
            kputs("voice: the kept lines were full, and start again\n");
            ok = fat_replace_file(name, f, hl + bytes) == 1;
        }
    }
    heap_release(mark); fat_cwd_set(0);
    kputs(ok ? "voice: kept as " : "voice: not kept as "); kputs(name); kputs("\n");
}
static void voice_fetch(const char *t, unsigned k) {
    const struct samd_service *sv = sam_service();
    static char body[VOICE_TEXT_MAX * 2 + 40];
    unsigned b = 0;
    for (const char *p = "{\"text\":\""; *p; p++) body[b++] = *p;
    if (k > VOICE_TEXT_MAX) k = VOICE_TEXT_MAX;
    voiced_n = k;
    for (unsigned i = 0; i < k; i++) {
        char c = voiced[i] = t[i];
        if (c == '"' || c == '\\') { body[b++] = '\\'; body[b++] = c; }
        else body[b++] = (unsigned char)c < 32 ? ' ' : c;
    }
    body[b++] = '"'; body[b++] = '}';
    if (voice_keeps && kept_play()) return;   /* said before: from the card, and the service is not asked */
    if (!sv || !net_get_gateway()) return;    /* no service: the caption is all there is */
    if (speak_direct(sv, body, b) && voice_keeps && !svc_short) kept_save(voiced, voiced_n, voice_pcm, voice_len);   /* 15.6.0: the service speaks; no answer leaves the caption */
}

#include "samvoice.h"
/* Speech into Samantha: voice mode (below) records while Space is held, then hear_post sends the samples to the service
   (hear.h hear_direct), prints the words as "you: ..." and hands them to `sam`. HEAR_TEST (QEMU virt, which has no microphone) sends half a
   second of a 440 Hz tone instead. 4.19.0: the typed `hear` command is gone, the Space hold is the one way in. */
int usb_mic_ok(void);                                             /* xhci.c */
#define HEAR_HZ 16000
#include "hear.h"   /* 15.5.0: hear_direct, the samples to the service */
/* 30.64.0: the reader learns the dock before it is asked. With the reader on and a network, each tile's line the card does
   not have is fetched beside the desktop (nettask_behind: anyone else who wants the network stops it), one every
   READER_AHEAD seconds, as the service voices four a minute and the arrows need some of them. It has its own buffers, so
   what she is saying is never written over. A line refused three times is passed by until the reader is turned on again. */
extern int reader_on, dock_count; const char *reader_tile_say(int tile);   /* desk.c */
static char ahead_w[192]; static unsigned ahead_n, ahead_at; static int ahead_tile, ahead_tries, ahead_on;
static void ahead_work(void) {
    static char body[sizeof ahead_w * 2 + 40];
    const struct samd_service *sv = sam_service();
    char *raw = kmalloc(KEPT_MAX * 2 + 2048);   /* the task's own heap, gone with it */
    int status = 0, n = -1;
    if (sv && raw) {
        unsigned b = samd_put(body, 0, sizeof body, "{\"text\":\"");
        b = samd_escape(body, b, sizeof body, ahead_w, ahead_n);
        b = samd_put(body, b, sizeof body, "\",\"format\":\"pcm16\"}");
        n = svc_post(sv, "reader-ahead", "/api/speak", "application/json", body, b, raw, KEPT_MAX * 2 + 2048, &status);
    }
    if (n > 1 && !svc_short) kept_save(ahead_w, ahead_n, (const unsigned char *)raw, (unsigned)n / 2);
    if (!net_abort) ahead_tries++;   /* stopped for somebody else is not a refusal */
}
static void ahead_poll(void) {   /* ask_poll, when nothing of hers is going on */
    if (!reader_on) { ahead_on = 0; return; }
    if (!ahead_on) { ahead_on = 1; ahead_tile = ahead_tries = 0; ahead_at = ticks(); }
    if (ahead_tile >= dock_count || ticks() - ahead_at < READER_AHEAD * 100u || vm_state || voice_pos < voice_len * 2 || nettask_running() || !sd_ready() || !net_get_gateway()) return;
    const char *w = reader_tile_say(ahead_tile);
    for (ahead_n = 0; w[ahead_n] && ahead_n + 1 < sizeof ahead_w; ahead_n++) ahead_w[ahead_n] = w[ahead_n];
    char name[13]; struct kept_head h;
    if (kept_has(ahead_w, ahead_n, name, &h)) { fat_cwd_set(0); ahead_tile++; ahead_tries = 0; return; }
    if (ahead_tries >= 3) { ahead_tile++; ahead_tries = 0; return; }
    ahead_at = ticks();
    nettask_behind_small(ahead_work);
}
static unsigned words_of(const char *w, unsigned n, char *said) {   /* one line of the screen's own letters, ASK_MAX at most */
    unsigned len = 0;
    for (unsigned i = 0; i < n && w[i] != '\n' && len < ASK_MAX; i++) {
        if (w[i] >= 32 && w[i] < 127) said[len++] = w[i];
        else if (i + 2 < n && (unsigned char)w[i] == 0xE2 && (unsigned char)w[i + 1] == 0x80 && (unsigned char)w[i + 2] == 0x99) said[len++] = '\'';
    }
    while (len && said[len - 1] == ' ') len--;
    said[len] = 0;
    return len;
}
static void heard(const char *w, unsigned n) {   /* her ears' words, from the service or from this computer */
    static char said[ASK_MAX + 1]; unsigned len = words_of(w, n, said);
    if (!len) { kputs("you: (nothing)\n"); return; }
    kputs("you: "); kputs(said); kputs("\n");
    talk_heard = 1; sam_command(said, len); talk_heard = 0;
}
/* 28.1.0: with the hearing model on the card (stt.c) she hears here, and nothing said leaves this computer. It runs where her
   answers do, beside the desktop. If it cannot, the service hears as before. */
#include "stt.h"
static unsigned ear_got; static int ear_n, ear_done; static char ear_out[ASK_MAX + 1]; static struct stt_stat ear_stat;
static void ear_work(void) { ear_n = stt_words(ear_got, ear_out, sizeof ear_out, &ear_stat); ear_done = 1; }
static int ear_poll(void) {              /* 0 while it is at it; 2 when the service is to hear it after all */
    if (!ear_done) {
        if (nettask_doing(ear_work) || nettask_live()) return 0;
        stop_flag = 0; if (!nettask_local(ear_work)) ear_work();
        return 0;
    }
    if (!tui_on) term_output(1);
    cmd_out = tui_on ? tui_puts : real_puts;
    int r = 1;
    if (ear_n >= 0) {
        kputs("hear: "); kdec(ear_stat.ms_in + ear_stat.ms_out); kputs(" ms, on this computer\n");
        heard(ear_out, (unsigned)ear_n);
    } else if (ear_n == -6) kputs("hear: stopped\n");
    else {
        kputs(ear_n == -3 ? "hear: JT/HEARING.STT is damaged or unfinished\n" : "hear: the model on the card could not be used\n");
        if (sam_service()) r = 2;
    }
    cmd_out = real_puts; term_output(0);
    return r;
}
/* 13.3.1: Spotify in Blackcomb. A spotify: address is one command for the service (hear.h spotify_direct): now,
   play [URI], pause, next, prev or search WORDS; the reply is the remote as a page. */
static int spotify_direct(const struct samd_service *sv, const char *cmd, unsigned n, char *out, unsigned max, int *status);   /* hear.h, 15.7.0 */
int spotify_page(const char *cmd, unsigned n, char *out, unsigned max, int *status) {
    const struct samd_service *sv = sam_service();
    return sv ? spotify_direct(sv, cmd, n, out, max, status) : -1;
}
/* Voice mode (docs/ROADMAP.md, Joshua 2026-10-07): double-tap Space and hold the second tap; release to send. The two taps
   are swallowed once the hold is confirmed (a quick double tap stays two spaces). While held: "voice: listening" on the
   UART, a mic mark in the menu bar (main.c menubar_mic) and a "listening [####......]" line with a live level bar in the
   prompt row. The samples gather in xhci.c's ring while the key is down; the release hands them to hear_post from
   ask_poll, never from the key handler. HEAR_TEST: the tone stands in for the ring and the level bar moves on its own. */
#define KEY_SPACE 57
#define VM_TAP_TICKS 40      /* the second tap within 400 ms of the first */
#define VM_HOLD_TICKS 25     /* held 250 ms: it is a hold, not a tap */
#define VM_MAX_SECS 10
void usb_mic_arm(int on);                  /* xhci.c */
unsigned usb_mic_take(short *dst, unsigned max);
unsigned usb_mic_peak(void);
void menubar_mic(int on);                  /* main.c */
static int vm_state;                       /* 0 off, 1 one tap seen, 2 second tap down, 3 listening, 4 released: send, 5 her own ears are at it */
static unsigned vm_t, vm_bar_t, vm_level;
static int vm_one;                         /* this hold began on an empty line of her window, with no tap before it */
static int vm_by_key;                      /* this hold is F5 (ask_talk_key), not Space: no typed spaces to take back */
static short vm_pcm[VM_MAX_SECS * HEAR_HZ]; static unsigned vm_got;   /* 30.20.1: not on the heap, which the desktop goes on using while this is sent */
/* 30.20.1: what was said goes to the words service beside the desktop (nettask.h), as her answers do. Until now the whole
   desktop stood still from the release to the words: on the board's Wi-Fi that was the machine "stalled" (Joshua, 2026-12-21). */
static void hear_net(void) {
    unsigned long mark = heap_mark(); char *raw = kmalloc(REPLY_MAX + 2048); int status = 0, n = -1;
    const struct samd_service *sv = sam_service();
    kputs("hear: sending "); kdec(ear_got * 10 / HEAR_HZ); kputs(" tenths of a second\n");
    if (sv && raw) n = hear_direct(sv, vm_pcm, ear_got, raw, &status);
    if (n > ASK_MAX) n = ASK_MAX;
    for (int i = 0; i < n; i++) ear_out[i] = raw[i];
    ear_n = n < 0 ? -1 : n; heap_release(mark); ear_done = 1;
}
static void vm_sending(unsigned now) {     /* the bottom row, while her words are on their way */
    char cue[32]; unsigned k = 0;
    for (const char *p = "sending what you said"; *p; p++) cue[k++] = *p;
    for (unsigned i = 0; i < now / 50 % 4; i++) cue[k++] = '.';
    if (tui_on) con_tui_input("", cue, k); else con_prompt(cue, k);
}
/* Words while Space is still held: every two seconds what has been heard so far goes the way the whole of it will, and the
   listening row shows the words. One pass at a time, on the UART only; the release gives up the one under way. */
static char live[ASK_MAX + 1]; static unsigned live_n, live_t; static int live_out;
static void live_drop(void) { if (live_out && !ear_done) nettask_stop(); live_out = 0; }
static void live_poll(unsigned now) {
    if (live_out) {
        if (!ear_done) return;
        live_out = 0;
        if (ear_n <= 0) return;
        live_n = words_of(ear_out, (unsigned)ear_n, live); tui_log("voice: so far: "); tui_log(live); tui_log("\n");
        return;
    }
    /* a model not yet read from the card would start over at the release, so the first turn after a start shows no words */
    if (now - live_t < 200 || nettask_live() || (stt_have() ? !stt_loaded() : !net_get_gateway())) return;
    unsigned got = vm_got ? vm_got : hear_fake(vm_pcm, VM_MAX_SECS * HEAR_HZ);   /* the test build's tone */
    if (got < HEAR_HZ / 2) return;
    live_t = now; ear_got = got; ear_done = 0; stop_flag = 0;
    void (*out)(const char *) = cmd_out; cmd_out = tui_log;                       /* the task takes this sink with it */
    if (stt_have()) { short *to = stt_sound(); for (unsigned i = 0; i < got; i++) to[i] = vm_pcm[i]; live_out = nettask_local(ear_work); }
    else live_out = nettask_start(hear_net);   /* never in one go: the key's release must still be seen */
    cmd_out = out;
}
static int hear_poll(void) {               /* 0 while it is at it */
    if (!ear_done) {
        if (nettask_doing(hear_net) || nettask_live()) return 0;   /* a page is loading: after it */
        stop_flag = 0; if (!nettask_start(hear_net)) hear_net();   /* no memory for it beside the desktop: in one go, as it was */
        return 0;
    }
    if (!tui_on) term_output(1);
    cmd_out = tui_on ? tui_puts : real_puts;
    prompt_row(ac->line, ac->len);
    if (ear_n >= 0) heard(ear_out, (unsigned)ear_n); else kputs("hear: no words (no service answered)\n");
    cmd_out = real_puts; term_output(0);
    return 1;
}
static void hear_hush(void) {              /* Esc, or a sign-out, while it is being sent */
    if (vm_state != 6) return;
    if (nettask_doing(hear_net)) nettask_stop();
    vm_state = 0; ear_done = 1; kputs("hear: stopped\n"); prompt_row(ac->line, ac->len);
}
int ask_listening(void) { return vm_state == 3; }
static void vm_cue(void) {
    char cue[48 + ASK_MAX]; unsigned k = 0;
    for (const char *p = "listening ["; *p; p++) cue[k++] = *p;
    unsigned bars = vm_level * 10 / 32768; if (vm_level && !bars) bars = 1; if (bars > 10) bars = 10;
    for (unsigned i = 0; i < 10; i++) cue[k++] = i < bars ? '#' : '.';
    for (const char *p = live_n ? "] " : "] release to send"; *p; p++) cue[k++] = *p;
    for (unsigned i = 0; i < live_n; i++) cue[k++] = live[i];                  /* a long one shows its end */
    if (tui_on) con_tui_input("", cue, k); else con_prompt(cue, k);   /* 30.0.1: in the chat view's own row, not under a shell prompt */
    static unsigned last; cue[k] = 0;
    if (bars != last) { last = bars; tui_log("voice: "); tui_log(cue); tui_log("\n"); }   /* the UART sees the bar move, not every repaint */
}
static int vm_key(unsigned code, unsigned value) {   /* from ask_key, before the line editing; 1 when the key was taken */
    if (vm_state >= 5) return 0;
    if (code != KEY_SPACE || ac->pending || sam_state) { if (code != KEY_SPACE && value && vm_state < 3) vm_state = 0; return 0; }
    unsigned now = ticks();
    if (value) {                                                   /* down */
        if (vm_state == 1 && now - vm_t <= VM_TAP_TICKS) { vm_state = 2; vm_one = 0; vm_by_key = 0; vm_t = now; return 0; }   /* the space is typed; swallowed if the hold comes */
        if (vm_state >= 2) return 1;                               /* repeats while held */
        vm_state = 0; return 0;
    }
    if (vm_state == 3) { vm_state = 4; return 1; }                /* released: ask_poll sends */
    if (vm_state == 2 && vm_one) { vm_state = 1; vm_t = now; return 0; }   /* a tap after all: the hold may still follow */
    if (vm_state == 2) { vm_state = 0; return 0; }                /* a quick double tap: two spaces, as typed */
    vm_state = 1; vm_t = now; return 0;
}
/* 30.65.0, for 40: F5 held is the talk key, over whatever is in front. Space only reaches her with her window in front, so
   after "open Notes" a person who cannot type had no way to say "close this". 1: it was only a tap, for whoever has F5. */
int ask_talk_key(int value) {
    static unsigned at; static int down;
    if (value) {
        if (down) return 0;
        down = 1; at = ticks();
        if (!vm_state && !pw_on && !ac->pending && !sam_state) { vm_state = 2; vm_one = 0; vm_by_key = 1; vm_t = at; }
        return 0;
    }
    int tap = down && ticks() - at < VM_HOLD_TICKS;
    down = 0;
    if (vm_by_key && vm_state == 3) vm_state = 4;
    else if (vm_by_key && vm_state == 2) vm_state = 0;
    return tap;
}
#include "listen.h"   /* 30.62.0: an app that writes down what it hears; it and voice mode take turns */
static void vm_poll(void) {
    unsigned now = ticks();
    if (vm_state == 2 && now - vm_t >= VM_HOLD_TICKS) {           /* the hold is real */
        unsigned n = 0; while (!vm_by_key && n < 2 && ac->len && ac->line[ac->len - 1] == ' ') { ac->len--; n++; }   /* the two taps' spaces */
        const char *why = ln.slot ? "voice: another app is using the microphone"
                        : !sam_service() && !stt_have() ? "voice: no speech service in this build"
                        : !hear_fake(0, 0) && !usb_mic_ok() ? "voice: no USB microphone found (plug one into the Pi)"
                        : !stt_have() && !net_get_gateway() ? "voice: she needs Wi-Fi to hear you, until her own hearing is on the card" : 0;
        if (why) { if (tui_on) cmd_out = tui_puts; kputs(why); kputs("\n"); cmd_out = real_puts; if (!term_front()) menubar_notify(why + 7); vm_state = 0;   /* 30.0.1: in her own window too */ prompt_row(ac->line, ac->len); return; }
        live_drop(); vm_got = 0; vm_level = 0; live_n = 0; live_t = now;
        talk_hush();                                              /* talked over */
        vm_state = 3; vm_bar_t = now; vm_t = now;
        usb_mic_arm(1); menubar_mic(1);
        kputs("voice: listening\n"); vm_cue();
        return;
    }
    if (vm_state == 3) {
        vm_got += usb_mic_take(vm_pcm + vm_got, VM_MAX_SECS * HEAR_HZ - vm_got);
        unsigned p = usb_mic_peak();
        if (hear_fake(0, 0)) p = 4000 + ((now - vm_t) % 40) * 600;  /* no microphone on the test build: a bar that moves */
        if (p > vm_level) vm_level = p; else vm_level = vm_level * 7 / 8;
        live_poll(now);
        if (now - vm_bar_t >= 10) { vm_bar_t = now; vm_cue(); }
        if (now - vm_t >= VM_MAX_SECS * 100) vm_state = 4;        /* ten seconds is the most one turn holds */
        return;
    }
    if (vm_state == 4) {
        usb_mic_arm(0); menubar_mic(0);
        live_drop();                                              /* the whole of it is heard next */
        vm_got += usb_mic_take(vm_pcm + vm_got, VM_MAX_SECS * HEAR_HZ - vm_got);
        if (!vm_got) vm_got = hear_fake(vm_pcm, VM_MAX_SECS * HEAR_HZ);
        kputs("voice: released after "); kdec((now - vm_t) / 100); kputs(" s\n");
        prompt_row(ac->line, ac->len);
        ear_got = vm_got; ear_done = 0;
        if (vm_got < HEAR_HZ / 4) {   /* 30.20.1: said where she is, not only in the Console behind her window */
            if (tui_on) cmd_out = tui_puts;
            kputs("hear: heard nothing (hold the key while you talk)\n"); cmd_out = real_puts; if (!term_front()) menubar_notify("Heard nothing"); vm_state = 0; return;
        }
        if (stt_have()) { short *to = stt_sound(); for (unsigned i = 0; i < vm_got; i++) to[i] = vm_pcm[i]; vm_state = 5; return; }
        vm_state = 6; vm_bar_t = now; kputs("voice: sending\n"); vm_sending(now);
        return;
    }
    if (vm_state == 5) { int r = ear_poll(); if (r == 2) { ear_done = 0; vm_state = 6; vm_bar_t = now; kputs("voice: sending\n"); } else if (r) vm_state = 0; }
    else if (vm_state == 6) {
        if (hear_poll()) vm_state = 0;
        else if (now - vm_bar_t >= 50) { vm_bar_t = now; vm_sending(now); }
    }
}

int sam_can(const char *q, unsigned n) { int k, v; return p_able(q, n) == 2 || t_parse(q, n, &k, &v) == 1 || local_math(q, n) > 0; }   /* keys.c, 30.9.0: Spotlight offers to do it */
void sam_command(const char *q, unsigned n) {   /* cmd.c: `sam QUESTION` queues the question and returns; ask_poll sends it */
    while (n && q[0] == ' ') { q++; n--; }
    while (n > 4 && has_word(q, n, "sam ")) { q += 4; n -= 4; while (n && q[0] == ' ') { q++; n--; } }   /* the dock tile typed `sam `, and so did the person */
    if (!n) { if (!tui_on) tui_enter(); return; }   /* `sam` alone opens the chat view */
    if (sam_state) { kputs("sam: still thinking\n"); return; }
    talk_begin();
    if (talk_said(q, n)) return;
    if (local_math(q, n)) return;              /* 20 for 10+10, on the Pi, no network and no busy flag */
    if (n > ASK_MAX) n = ASK_MAX;
    for (unsigned i = 0; i < n; i++) sam_q[i] = q[i];
    sam_qn = n; sam_state = 1;
}
static void say_code(const char *s, unsigned n) {   /* 16.2.0: her words and her code, without the ``` lines around it */
    const char *pre = "sam: "; unsigned a = 0, i = 0;
    while (i < n) {
        unsigned e = i; while (e < n && s[e] != '\n') e++;
        unsigned next = e < n ? e + 1 : n;
        if (e - i >= 3 && s[i] == '`' && s[i + 1] == '`' && s[i + 2] == '`') {
            if (i > a + 1) { say_wrapped(pre, s + a, i - a - 1); pre = ""; }
            a = next;
        }
        i = next;
    }
    if (a < n) say_wrapped(pre, s + a, n - a);
}
static void say_answer(void) {   /* 16.2.0: an app's program is for plankc, so it is not printed; other code is */
    unsigned at = 0, len = 0, a = 0, e = 0;
    while (a < act_n && act_kind[a] != ACT_APP) a++;
    if (a < act_n) len = code_block(said, said_n, &at);
    if (!len) { say_code(said, said_n); return; }
    while (!(said[e] == '`' && said[e + 1] == '`' && said[e + 2] == '`')) e++;   /* code_block found the fence */
    while (e && (said[e - 1] == '\n' || said[e - 1] == ' ')) e--;
    if (e) say_wrapped("sam: ", said, e);
    for (at += len; at < said_n && (said[at] == '`' || said[at] == '\n' || said[at] == ' '); at++) ;
    if (at < said_n) say_wrapped("sam: ", said + at, said_n - at);
}
/* 26.24.0: the wait is beside the desktop (nettask.h). It used to hold the main loop, so a Bluetooth mouse stood still until she
   had answered, and a mouse being called kept Wi-Fi off for as long as she waited for it (Joshua, on the board, 2026-12-14).
   Only the network part runs as the task: sam_begin and sam_next, on the main loop as before, print, run her actions and
   open apps, so nothing of theirs is made in the task's piece of the heap. */
static char turn_reply[REPLY_MAX + 1], *turn_ans;
static const char *turn_prompt; static unsigned turn_plen;
static int turn_got, turn_done;   /* the answer's length; the task has ended */
static void (*task_wait)(void);
static void sam_wait(void) { term_output(poll_depth ? 1 : 0); task_wait(); if (!tui_on) term_output(1); }   /* what the desktop prints meanwhile is not hers */
static void sam_net(void) {
    if (net_idle != ask_service) { task_wait = net_idle; net_idle = sam_wait; if (!tui_on) term_output(1); }
    if (turn_local) turn_got = llm_answer(sam_q, sam_qn, turn_reply, REPLY_MAX, &turn_stat);
    else if (wx_want) wx_fetch(); else turn_got = direct_post(turn_sv, turn_prompt, turn_plen, turn_reply, &turn_ans);
    term_output(poll_depth ? 1 : 0);
    turn_done = 1;
}
static void sam_turn(void) {   /* ask the service turn_prompt */
    kputs("agent: step "); kdec(turn_step); kputs("\n");
    if (turn_step == 1 && wants_app()) kputs("sam: Writing it. Give me a moment.\n");
    turn_due = 1;
}
static int sam_begin(const char *q, unsigned n) {   /* 1 when the network is needed; 0 when it is over */
    t_find = t_tls = t_wait = timed = 0; t_mark = ticks(); wx_want = turn_local = 0;
    extern int mem_gone;                       /* sammem.h: "forget that" takes the conversation that may hold it as well */
    if (mem_gone) { mem_gone = 0; for (unsigned c = 0; c < 2; c++) samd_hist_clear(&contexts[c].hist); know_wipe(); }
    if (only_local) { only_local = 0; if (fallback()) return 1; local_said("", -1); return 0; }
    if (!see_tried && !p_on && p_cut(q, n)) { p_begin(0); return 0; }   /* several things at once: samplan.h runs them, sam_part goes on */
    if (!see_tried && local_answer(q, n)) return turn_due = wx_want != 0;
    if (p_on && p_hers) return 0;              /* a step of her own plan is never a question back to her */
    if (!see_tried && !p_on && l_look(q, n)) { see_hold = 2; see_start(); return 1; }
    k_last[0] = 0;                             /* they have moved on: "forget that" is not the fact any more */
    turn_sv = sam_service();   /* 15.2.0: the card's JT/SAMANTHA.TXT or Turing's hosted Samantha */
    static int was_hosted;                     /* 30.35.0: another provider was picked, and what was said to the last one is not sent to it */
    if (was_hosted != sam_hosted) { was_hosted = sam_hosted; for (unsigned c = 0; c < 2; c++) { samd_hist_clear(&contexts[c].hist); contexts[c].direct_state = 0; } }
    if (card_svc_bad) kputs("samantha: JT/SAMANTHA.TXT is not well formed, not used\n");
    if (!turn_sv) { kputs("samantha: no service\n"); return fallback(); }
    if (!net_get_gateway()) {                  /* no DHCP lease, or no card at all */
#ifdef PI_BUILD
        kputs("samantha: no network, Wi-Fi has not joined yet\n");
#else
        kputs("samantha: no network\n");
#endif
        ac->last_name[0] = 0;                      /* out of reach: the prompt goes back to the default model */
        return fallback();                     /* the service is out of reach: the local model answers */
    }
    turn_prompt = q; turn_plen = n; turn_step = 1; turn_known_n = k_told(turn_known, sizeof turn_known);
    sam_turn();
    return 1;
}
/* The agent loop (docs/GUIDE.md), one answer: one that ends with actions gets them run, and what they printed goes back to
   the service as the next turn, up to AGENT_STEPS times. Esc or "stop" between steps ends it. 1 when she is asked again. */
static int sam_more(void);
static int sam_next(void) {
    if (turn_local) { turn_local = 0; local_said(turn_reply, turn_got); return 0; }
    if (wx_want) { wx_want = 0; l_n = 0; l_weather_say(); return 0; }
    if (turn_got == -1 && turn_step == 1 && !stop_flag) return fallback();   /* nobody answered the question: the local model does */
    if (turn_got < 0) return 0;
    said_here = 0;
    said_n = take_actions(turn_ans, (unsigned)turn_got); said = turn_ans;
    if (turn_step == 1 || act_n || said_n != 5 || !starts(turn_ans, 5, "Done.")) say_answer();   /* the answer first, then what she asked the Pi to do; 16.2.0: no bare "Done." after the thing itself */
    if (!act_n) return 0;
    run_actions();
    if (p_on && !p_doing) return 0;            /* [[plan]]: the steps are next */
    if (see_hold) return 1;                    /* [[screen]]: the app draws its window again first, sam_saw goes on from there */
    return sam_more();
}
static int sam_more(void) {                    /* what the actions printed goes back to her */
    if (turn_step == AGENT_STEPS) { kputs("agent: step limit\n"); return 0; }
    input_drain();
    if (stop_flag) { kputs("agent: stopped\n"); return 0; }
    turn_prompt = result; turn_plen = rlen; turn_step++;
    sam_turn();
    return 1;
}

/* Called from the main loop: runs a line Enter queued, so the keyboard handler never blocks. Also called from ask_service
   while a `sam` request waits on the network, which is why term_output nests and nothing here may touch the network. */
static void run_typed(void) {
    poll_depth++; term_output(1);
    char shown[ASK_MAX + 1];
    int secret = hide_password(ac->question, ac->qlen, shown);
    int pw = pw_on;                                    /* this line answers a password prompt: echo the label alone, not even the stars */
    if (pw) say_wrapped(ask_prompt(), "", 0); else say_wrapped(ask_prompt(), shown, ac->qlen);   /* a password is starred out here and so on the UART */
    void (*saved)(const char *) = cmd_out;
    if (pw) { pw_on = 0; cmd_password(ac->question, ac->qlen, 0); }   /* cmd.c may ask for the next password and set pw_on again */
    else cmd_run(ac->question, ac->qlen, 0);           /* cmd.c: the one command line (help, /model, browse, llm, sam), into the Terminal */
    cmd_out = saved;
    if (secret) { accounts_wipe(ac->question, ASK_MAX); accounts_wipe(ac->line + ac->len, ASK_MAX - ac->len); accounts_wipe(shown, sizeof shown); }
    poll_depth--; term_output(poll_depth ? 1 : 0);
    ac->pending = 0;
    prompt_row(ac->line, ac->len);
}
static void sam_part(int (*part)(void)) {   /* her side of it, on a main loop pass of its own: the queued question, then each answer */
    poll_depth++; if (!tui_on) term_output(1);   /* in the chat view her lines go to its history, not the Terminal's log */
    cmd_out = tui_on ? tui_puts : real_puts;
    void (*idle)(void) = net_idle; net_idle = ask_service;   /* her actions may use the network, and still wait here */
    int more = part();
    if (!more && p_on) { if (p_doing) p_judge(); more = 1; }   /* a step is over: look at what it left, and go on */
    if (!more) timing_line();
    net_idle = idle;
    poll_depth--; term_output(poll_depth ? 1 : 0);
    cmd_out = real_puts;                          /* the shell's next echo must not land in a chat view that is gone */
    if (more) return;
    sam_state = 0;
    if (tui_on && tui_quit) tui_leave();          /* Esc or /quit came while she was thinking */
    else if (tui_on) tui_paint(0);                /* the thinking marker goes */
    prompt_row(ac->line, ac->len);
}
static int sam_first(void) { return sam_begin(sam_q, sam_qn); }
static int plan_step(void) {                   /* the next step, as if it had been typed; the plan's end when there is none */
    if (stop_flag) return p_end("Stopped.");
    if (p_at == p_n) return p_end(0);
    p_doing = 1;
    if (p_again) return 0;                     /* the app or the sound was slow: p_judge looks once more */
    for (sam_qn = 0; p_text[p_at][sam_qn]; sam_qn++) sam_q[sam_qn] = p_text[p_at][sam_qn];
    sam_q[sam_qn] = 0;
    proof_clear(); l_sure = 0; p_bar(": ", sam_q);
    return sam_begin(sam_q, sam_qn);
}
static int sam_saw(void) {                     /* the window has been read: the list for her, or the answer the Pi gives by itself */
    int mine = see_hold == 2; see_hold = 0;
    if (!mine) { see_list(); return sam_more(); }
    if (l_saw()) return 0;
    see_tried = 1; int more = sam_begin(sam_q, sam_qn); see_tried = 0;   /* nothing there by that name: hers to answer */
    return more;
}
int ask_hears(void) { return (sam_service() || stt_have()) && (hear_fake(0, 0) || usb_mic_ok()); }   /* console.c: her window says how to talk to her */
static void sam_drop(void) {   /* a sign-out: the question in flight ends here, so her answer and what it does never reach the next person */
    ln_drop();                                    /* 30.62.0: and nobody is recorded past it */
    if (vm_state == 5) { if (nettask_doing(ear_work)) nettask_stop(); vm_state = 0; }
    hear_hush();
    if (sam_state && nettask_doing(sam_net)) nettask_stop();
    int was = sam_state;                          /* 28.1.0: an answer that is finished is forgotten too, not only one in flight */
    talk_hush(); talk_on = talk_turn = 0; accounts_wipe(talk_text, sizeof talk_text);
    p_on = p_doing = 0; samd_wipe(p_text, sizeof p_text);
    see_hold = 0; sam_state = turn_due = turn_done = wx_want = turn_local = only_local = 0;
    llm_forget();                                 /* the model still knows what it was asked, and the recording is where stt.c read it */
    accounts_wipe(ear_out, sizeof ear_out); accounts_wipe(vm_pcm, sizeof vm_pcm); if (stt_sound() && ear_got) accounts_wipe(stt_sound(), ear_got * 2); ear_got = 0;
    accounts_wipe(sam_q, sizeof sam_q); sam_qn = 0; accounts_wipe(turn_reply, sizeof turn_reply);
    if (was) tui_log("sam: dropped, signed out\n");
}
static void sam_poll(void) {
    if (sam_state == 1) { sam_state = 2; stop_flag = turn_due = turn_done = 0; sam_part(sam_first); }
    else if (p_on && !p_doing) { if (stop_flag || cnt_now() >= p_next) sam_part(plan_step); }
    else if (see_hold) { if (see_ready()) sam_part(sam_saw); }
    else if (turn_due) {
        if (nettask_live()) return;               /* a page is loading: she is asked after it */
        turn_due = 0;
        cmd_out = tui_on ? tui_puts : real_puts;  /* the task keeps this one */
        int began = turn_local ? nettask_local(sam_net) : nettask_start(sam_net);
        if (!began) { net_idle = ask_service; sam_net(); net_idle = 0; }   /* no memory for it: in one go, as it was */
        cmd_out = real_puts;
    } else if (turn_done) { turn_done = 0; sam_part(sam_next); }
}
void ask_poll(void) {
    voice_pump();                              /* the rest of a clip, as the sound ring makes room */
    vm_poll();                                 /* voice mode: the hold, the level bar, the release */
    listen_poll();                             /* 30.62.0: Echo's recording, and the words out of it */
    face_tick();                               /* the chat view's mouth, while she speaks */
    if (ac->pending) run_typed();   /* also while she thinks: the wait is the task's */
    if (sam_state) sam_poll();
    else if (!ac->pending && talk_n) talk_poll();
    else if (!ac->pending && rd_read) read_poll();
    else if (!ac->pending && reader_text[0]) reader_speak();
    else if (!ac->pending) ahead_poll();
    llm_get_poll();                            /* `llm get`, behind all of it */
}
/* net_idle, while `sam` waits: the keys that arrived, and a line Enter completed runs now. Not while an action is
   capturing its output for the next turn (that output must be Samantha's alone): the line waits for the next pass. */
static void ask_service(void) {
    input_drain();
    if (ac->pending && !capturing) run_typed();
}
