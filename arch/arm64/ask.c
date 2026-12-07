/* Claude in the Terminal. The bottom row of the Terminal window (its dock tile, or F1) is a one-line editor behind a zsh style prompt, `joshua@tree % ` (`NAME@tree % ` once someone is signed in):
   typed keys land there, Backspace takes one back, Enter runs the line. `browse`, `open N` and `llm` are commands, and so is
   `sam QUESTION`: since 14.1 the Pi asks the AI service itself over its own HTTPS (direct_post, samdirect.h: the card's
   JT/SAMANTHA.TXT, else Turing's hosted Samantha), with no Mac in the way. The Claude relay on the Mac
   (tools/claude-relay/relay.py) is only a fallback on a dev card when the service does not answer, and the only path in
   a QEMU build that names no service: one POST through the shared IP stack, HTTPS on the Pi, loopback HTTP in QEMU. Everything a command prints goes into the Terminal, above the prompt, wrapped to 53 columns (the house
   rule, so a photo of the Pi screen and the UART log read the same); the Console only keeps logs (docs/GUIDE.md).
   No app, no ring 3: the kernel asks.

   Where the relay is and the token it wants come from claude_cfg.h, generated at build time by claude_cfg.sh from the
   environment and a file outside the repo; the token is sent only in the Authorization header of this one request and
   is never printed. Enter hands the line to cmd.c's cmd_run; this file answers what is not a browser command. Every outcome is one short honest line: `claude: thinking`, `claude: no token`, `claude: no
   network` (no DHCP lease: on a Pi that means Wi-Fi has not joined yet), `claude: error -401` for a relay refusal,
   `claude: timeout`. The Pi keeps the conversation for the service (the relay keeps its own session), so a follow-up
   question knows what came before.
   An answer may end with actions for the Pi ([[note TEXT]], [[browse URL]] and the rest: see take_actions); the Pi
   runs them and sends what they printed back as the next turn, up to AGENT_STEPS times (docs/GUIDE.md).

   `sam` never blocks the prompt. The command only queues the question; ask_poll starts it on the next pass of the main
   loop, and while it waits on the network (drivers/net.c calls net_idle once a pass in every client wait loop) ask_service
   polls the keyboard and runs any line typed meanwhile at once, so the answer lands on a fresh line above the prompt
   whenever it arrives. Only one request flies at a time. Commands that need the one TCP connection or the heap (browse,
   open, llm, ...) are refused with a short line until she answers (cmd.c).

   `sam` with no question opens the chat view (docs/GUIDE.md): the Terminal window becomes a header, a scrolling history
   of your lines and hers, and an input row. Each line goes through the same sam_command as `sam QUESTION`, so sums, the
   slash commands and the relay behave alike; her output is captured into the history instead of the Terminal's log. Esc or
   /quit goes back to the shell (after her answer, when one is in flight). Every drawn line is also written to the UART as
   `tui| ...` so a headless check reads the screen. */
#include "lang.h"
#include "../../drivers/net.h"
#include "../../drivers/http.h"
#include "tls.h"
#include "claude_cfg.h"
#include "emmc.h"
#include "accounts.h"
#include "login.h"
#include "home.h"
#include "snap.h"
int sudo_may_write(void);   /* sudo.c: no accounts, or the signed-in user is an admin */
#include "../../drivers/fat.h"
#ifdef CLAUDE_RELEASE        /* a Pi release image: no token, so the Console says `claude: no token` (the Makefile sets it) */
#undef CLAUDE_TOKEN_LEN
#define CLAUDE_TOKEN_LEN 0
#endif

/* 13.19.0: the relay key on the card. JT/RELAYKEY.TXT (and the relay CA in JT/RELAYTA.BIN, handed to tls.c) win over the
   ones built into the kernel, so a signed release image, built with neither, still reaches the Mac after `update
   install`. tools/flash-pi.sh writes both (tools/gen/card-keys.py). Read once the card is up; never printed. */
#include "cardkeys.h"
#include "samdirect.h"
static char card_tok[64]; static unsigned card_tok_n; static int card_keys_read, card_wifi;
static struct samd_service card_svc; static int card_svc_ok, card_svc_bad;   /* 15.2.0: JT/SAMANTHA.TXT, where `sam` asks (samdirect.h); bad: there but not well formed */
static void tok_load(void) {
    if (card_keys_read || !sd_ready()) return;
    card_keys_read = 1;
    static char b[2048];
    if (!sd_enter_jt(0)) return;
    int r = fat_read_file("RELAYKEY.TXT", b, 128);
    if (r > 0) card_tok_n = cardkey_token(b, (unsigned)r, card_tok);
    r = fat_read_file("SAMANTHA.TXT", b, 512);
    if (r > 0) { card_svc_ok = r < 512 && samd_parse(b, (unsigned)r, &card_svc); card_svc_bad = !card_svc_ok; }
    r = fat_read_file("RELAYTA.BIN", b, sizeof b);
    if (r > 0 && r <= (int)sizeof b) tls_card_anchor((const unsigned char *)b, (unsigned)r);
    card_wifi = fat_read_file("WIFI.TXT", b, 8) > 0;
    for (int i = 0; i < (int)sizeof b; i++) ((volatile char *)b)[i] = 0;
    fat_chdir("..");
}
static const struct samd_service *sam_service(void);   /* below: where `sam` asks, the card's SAMANTHA.TXT or the hosted default */
static const struct samd_service *sam_first(void);     /* below: the service, asked before the relay, else 0 */
static unsigned tok_len(void) { tok_load(); return card_tok_n ? card_tok_n : (unsigned)CLAUDE_TOKEN_LEN; }
static void tok_copy(char *token) {   /* token holds 64 */
    tok_load();
    unsigned n = card_tok_n ? card_tok_n : (unsigned)CLAUDE_TOKEN_LEN;
    if (n > 63) n = 63;
    for (unsigned i = 0; i < n; i++) token[i] = card_tok_n ? card_tok[i] : (char)claude_token[i];
    token[n] = 0;
}
/* update.c: 1 when replacing this kernel with a release image would lose a key only the kernel holds (a built-in token
   or Wi-Fi network with no copy on the card). */
int wifi_built_in(void);   /* wifi.c */
int ask_keys_only_in_kernel(void) {
    tok_load();
    return (CLAUDE_TOKEN_LEN && !card_tok_n) || (wifi_built_in() && !card_wifi);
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
void http_post_set_bearer(const char *token);
void led_blink(unsigned times);      /* main.c, Pi only: the green light, through the firmware mailbox */

static void ask_service(void);
extern void (*net_idle)(void);   /* drivers/net.c */
#define ASK_MAX 200          /* one question; the relay takes up to 4 KB, this keeps the JSON body small */
#define ASK_WIDTH 53         /* the Pi console rule: every printed line fits a 53-column row */
#define ASK_TICKS 3000       /* 30 s at 100 Hz: no answer by then and `sam` stops waiting (the board once took 2 to 3 minutes) */
#define ASK_SECS 30
#define REPLY_MAX 8192       /* the relay caps its answer at 8191 bytes */

#define MODEL_MAX 32
struct ask_context {
    char line[ASK_MAX + 1], question[ASK_MAX + 1], session[37], last_name[MODEL_MAX + 1];
    unsigned len, qlen, steps_total;
    int pending, model_i, effort_i, relay_state, direct_state;   /* direct_state: the service, 0 not tried, 1 answered last time, 2 did not */
    struct samd_hist hist;   /* 15.2.0: the conversation with the service, which keeps none (samdirect.h) */
};
static struct ask_context contexts[2] = {{.effort_i = 1}, {.effort_i = 1}};
static struct ask_context *ac = &contexts[0];
static int shift;
static const char *const models[] = {"auto", "haiku", "sonnet", "opus"};
static const char *const efforts[] = {"low", "medium", "high"};
/* A request keeps its session and output target until it finishes or is stopped. */
static int sam_state;        /* 0 idle, 1 queued by `sam`, 2 waiting on the relay */
static int tui_on, tui_quit;         /* the chat view has the window; leave it when the question in flight ends */
static unsigned tui_n, tui_up;       /* history lines held; how many lines the view is scrolled back from the newest */
void sam_command(const char *q, unsigned n);
static void voice_fetch(const char *t, unsigned k);   /* [[say]]: her voice from the relay */
static int vm_key(unsigned code, unsigned value);
static void vm_poll(void);
unsigned hear_fake(short *pcm, unsigned max);   /* main.c */
static void tui_enter(void);
static void tui_paint(int full);
static void tui_escape(void);
static void tui_submit(void);
static void tui_move(int up);
static void prompt_row(const char *s, unsigned n);   /* the bottom row: the shell prompt, or the chat view's */
void tui_log(const char *s);       /* main.c: a line to the UART only */
int con_rows_total(void);          /* main.c: text rows in the Terminal window, 0 when there is no window to draw in */
void con_tui_begin(void);
void con_tui_rows(const char *const *rows, unsigned n);
void con_tui_input(const char *p, const char *s, unsigned n);
void con_tui_end(void);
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
   prompt (Samantha is a command now, not the shell). tools/checks/relay-api-check.py keeps ASK_DEFAULT_MODEL in step
   with relay.py's TURING_NAME. */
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
void ask_forget(void) {   /* main.c's login_show: a sign-out takes any half-typed password, the lines being typed and the chat history with it */
    pw_on = 0; cmd_password_cancel();
    for (unsigned c = 0; c < 2; c++) {
        accounts_wipe(contexts[c].line, sizeof contexts[c].line); contexts[c].len = 0;
        accounts_wipe(contexts[c].question, sizeof contexts[c].question);
        contexts[c].session[0] = 0; contexts[c].last_name[0] = 0; contexts[c].steps_total = 0; contexts[c].relay_state = 0; contexts[c].direct_state = 0;   /* the next user's `sam` starts a new conversation */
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
/* The relay's "M <name>" line is network data: only "Samantha" (Turing) or a short printable name that starts
   "Claude" is used. */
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
void ask_prefill(const char *s) {   /* main.c: the Samantha tile types `sam ` on an empty line, so the next word is the question */
    if (ac->len || ac->pending || sam_state || pw_on) return;
    while (*s && ac->len < ASK_MAX) ac->line[ac->len++] = *s++;
    ac->line[ac->len] = 0;
}
void ask_redraw(void) { if (tui_on) tui_paint(1); else prompt_row(ac->line, ac->len); }   /* prompt_row stars out a password */   /* main.c: the Terminal was reopened, put the line being typed back */

/* One key event from any keyboard. 1 when it is the editor's (the caller then keeps its echo line off the screen). */
/* One key event, while the Terminal is in front (Shift always). 1 when it is the editor's. */
static int stop_flag;        /* the kill switch: Esc, or "stop" and Enter, while the agent loop runs */
static int is_stop(const char *s, unsigned n) { return n == 4 && s[0] == 's' && s[1] == 't' && s[2] == 'o' && s[3] == 'p'; }
static char reader_text[192];   /* 10.0.0 audit: the reader's line waits here for ask_poll, never fetched from inside desk.c's tick */
int ask_pending(void) { return ac->pending || sam_state || tui_on || pw_on; }
int reader_waiting(void) { return reader_text[0] != 0; }   /* boot.c's idle: a line to speak, so no long sleep first */   /* main.c: a question is running, so Esc is the kill switch and not "back to the desktop" */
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
    if (code == KEY_ESC) { if (value && (ac->pending || sam_state)) stop_flag = 1; return 0; }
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

/* The agent loop's result buffer: what an action printed, sent back to the relay as the next turn (docs/GUIDE.md).
   Only filled while `capturing` is set, by say_wrapped and the action runner; cut at RESULT_MAX, never more. */
#define RESULT_MAX 1200      /* escaped twice over it still fits the relay's 4 KB body */
#define AGENT_STEPS 5
static char result[RESULT_MAX + 1];
static unsigned rlen, capturing;
static void result_add(const char *s, unsigned n) { if (capturing) for (unsigned i = 0; i < n && rlen < RESULT_MAX; i++) result[rlen++] = s[i]; }
static void result_puts(const char *s) { unsigned n = 0; while (s[n]) n++; result_add(s, n); }

/* Prints text as lines of at most `width` columns, breaking at a space where it can, and makes it plain ASCII. */
void say_wrapped(const char *prefix, const char *s, unsigned n) {   /* browser.c prints its pages through it too */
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
#define ACT_LEN 80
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
static const struct plugin plugins[] = {
    { "nimble", "QUESTION", "web answer with sources", nimble_say },
    { "shortcut", "NAME = CMD; CMD", "save a shortcut", shortcut_act },
};
#define PLUGIN_N ((unsigned)(sizeof plugins / sizeof plugins[0]))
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
            for (unsigned i = 0; kind == ACT_UNKNOWN && i < PLUGIN_N; i++) kind = act_word(p, m, plugins[i].name, ACT_PLUGIN + (int)i, &skip);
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

static int is_session(const char *s, unsigned n) {
    if (n != 36) return 0;
    for (unsigned i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '-')) return 0;
    }
    return 1;
}

static unsigned put_dec(char *o, unsigned long v) {   /* decimal digits of v at o, returns how many */
    char t[20]; unsigned n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) o[k++] = t[--n];
    return k;
}
/* The local model (llm.c): `llm PROMPT` at the Terminal's prompt, and Samantha's answer when the relay cannot be reached. */
int llm_generate(const char *prompt, unsigned n, char *out, unsigned cap, unsigned *npos, unsigned *tps10);
static void local(const char *q, unsigned n) {
    static char out[2048];
    unsigned npos, tps10;
    kputs("llm: thinking\n");
    int got = llm_generate(q, n, out, sizeof out, &npos, &tps10);
    if (got == -1) { kputs("llm: no model in this build\n"); return; }
    if (got == -2) { kputs("llm: out of memory\n"); return; }
    if (got == -3) { kputs("llm: the model files are bad\n"); return; }
    if (got == -4) { kputs("llm: prompt too long\n"); return; }
    say_wrapped("", out, (unsigned)got);
    kputs("llm: "); kdec(npos); kputs(" tokens, "); kdec(tps10 / 10); kputs("."); kdec(tps10 % 10); kputs(" tok/s\n");
}
int llm_present(void);

static const char *said; static unsigned said_n;   /* the answer she says out loud (voice mode) */
static void fallback(const char *q, unsigned n) { if (llm_present()) local(q, n); }   /* neither the service nor the relay answered */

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
static void choices(const char *label, const char *const *list, unsigned count, unsigned cur) {
    kputs(label); kputs(":");
    for (unsigned i = 0; i < count; i++) { kputs(i == cur ? " [" : " "); kputs(list[i]); if (i == cur) kputs("]"); }
    kputs("\n");
}
void con_clear(void);   /* main.c: empties the Console window, keeps the log */
static int slash(const char *q, unsigned n) {
    if (!n || q[0] != '/') return 0;
    unsigned c = 1; while (c < n && q[c] != ' ') c++;      /* the command word is q[1..c) */
    const char *a = q + c; unsigned an = n - c;            /* its argument, trimmed */
    while (an && *a == ' ') { a++; an--; }
    while (an && a[an - 1] == ' ') an--;
    const char *w = q + 1; unsigned wn = c - 1;
    if (word_is(w, wn, "model") || word_is(w, wn, "effort")) {
        int is_model = w[0] == 'm';
        const char *const *list = is_model ? models : efforts; unsigned count = is_model ? 4 : 3, i;
        if (!an) { choices(is_model ? "model" : "effort", list, count, is_model ? (unsigned)ac->model_i : (unsigned)ac->effort_i); return 1; }
        for (i = 0; i < count; i++) if (word_is(a, an, list[i])) break;
        if (i == count) { kputs(is_model ? "model: not one of auto, haiku, sonnet, opus\n" : "effort: not one of low, medium, high\n"); return 1; }
        if (is_model) { ac->model_i = (int)i; ac->last_name[0] = 0; } else ac->effort_i = (int)i;
        kputs(is_model ? "model: " : "effort: "); kputs(list[i]); kputs("\n");
        if (sam_first()) kputs(is_model ? "model: the relay's only; the service picks its own\n" : "effort: the relay's only; the service picks its own\n");
        ask_redraw();                                      /* the prompt shows it */
    } else if (word_is(w, wn, "status")) {
        kputs("status: model "); kputs(models[ac->model_i]); kputs(", effort "); kputs(efforts[ac->effort_i]); kputs(sam_first() ? " (relay only)\n" : "\n");
        kputs("status: last answer "); kputs(ac->last_name[0] ? ac->last_name : ASK_DEFAULT_MODEL); kputs("\n");
        { const struct samd_service *sv = sam_service();   /* 15.2.0: where `sam` asks first */
          kputs("status: service "); kputs(card_svc_bad ? "JT/SAMANTHA.TXT not well formed" : sv ? sv->host : "none");
          if (sv) kputs(!net_get_gateway() ? ", no network" : ac->direct_state == 1 ? ", answered last time" : ac->direct_state == 2 ? ", did not answer last time" : ", not tried yet");
          kputs("\n"); }
        kputs("status: relay ");
        kputs(!tok_len() ? "no token" : !net_get_gateway() ? "no network" : ac->relay_state == 1 ? "answered last time"
              : ac->relay_state == 2 ? "did not answer last time" : "not tried yet");
        kputs("\nstatus: steps used "); kdec(ac->steps_total); kputs("\n");
    } else if (word_is(w, wn, "clear")) {
        ac->session[0] = 0; ac->last_name[0] = 0; ac->steps_total = 0; ac->relay_state = 0; ac->direct_state = 0; samd_hist_clear(&ac->hist);
        if (tui_on) { tui_n = 0; tui_up = 0; }
        con_clear(); kputs("clear: new conversation\n"); ask_redraw();
    } else if (word_is(w, wn, "help")) {
        kputs("/model [auto|haiku|sonnet|opus]  pick the model\n/effort [low|medium|high]  how hard it thinks\n"
              "/status  model, effort, relay, steps\n/clear  new conversation\n");
    } else kputs("unknown command, try /help\n");
    return 1;
}

/* Where one question's time went, in ticks (100 a second): finding the relay (name lookup, the LAN probe), the TLS connect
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

#if defined(PI_BUILD) || CLAUDE_TLS
/* The Pi never sends its bearer over HTTP. QEMU retains its existing HTTP path unless TLS is requested.
   Finding the relay (2.46): the Mac's LAN address can change under the card, so the address does not matter. The relay's
   certificate names RELAY_NAME and chains to our private CA (TLS_TA), and that is what is checked, whatever the IP.
   The Pi tries the address that answered last, else the baked CLAUDE_HOST; if that will not connect or will not prove
   itself, it broadcasts one probe on the LAN (relay.py answers on its own port) and tries the address the reply came
   from. The reply is untrusted and carries nothing secret: it only says where to try. The token goes out only after
   a verified handshake, and nothing is retried once the request has been sent, so Claude never runs twice. */
#define RELAY_NAME "jt-relay"
#define RELAY_PROBE_SRC 53101        /* our side of the probe */
#define RELAY_PROBE_TICKS 150        /* 1.5 s for an answer from the LAN */
#define RELAY_CONNECT_TICKS 300      /* 3 s for a SYN-ACK: the relay is on the LAN, a dead address should fail fast */
static unsigned relay_ip;            /* the relay that last proved itself, 0 until one has */
static unsigned short relay_port;

/* The card remembers it too: JT/RELAY.TXT holds "a.b.c.d:port" and nothing else (no token), so the first question after
   a reboot goes straight to the relay. It is only a hint; the TLS handshake still has to prove the name jt-relay. */
#define RELAY_FILE "RELAY.TXT"
#define RELAY_CACHED_TICKS 200       /* 2 s for a SYN-ACK from the relay that worked last time; failing it falls back to the probe */
static unsigned card_ip; static unsigned short card_port; static int card_loaded;
static void card_load(void) {
    char b[32]; unsigned got, ip = 0, i = 0, port = 0;
    card_loaded = 1;
    if (!sd_ready() || !sd_enter_jt(0)) return;
    int r = fat_read_file(RELAY_FILE, b, sizeof b - 1);
    fat_chdir("..");
    if (r < 7) return;
    got = (unsigned)r;
    for (int o = 0; o < 4; o++) {
        unsigned v = 0, d = 0;
        while (i < got && b[i] >= '0' && b[i] <= '9' && v < 1000) { v = v * 10 + (unsigned)(b[i++] - '0'); d++; }
        if (!d || v > 255 || i >= got || b[i] != (o < 3 ? '.' : ':')) return;
        ip = ip << 8 | v; i++;
    }
    while (i < got && b[i] >= '0' && b[i] <= '9' && port <= 65535) port = port * 10 + (unsigned)(b[i++] - '0');
    if (port < 1 || port > 65535) return;
    card_ip = ip; card_port = (unsigned short)port;
}
static void card_save(unsigned ip, unsigned short port) {   /* only when the address changed: a write a question would be wasteful */
    char b[24]; unsigned n = 0;
    if (card_loaded && ip == card_ip && port == card_port) return;
    if (!sd_ready()) return;
    for (int s = 24; s >= 0; s -= 8) { n += put_dec(b + n, (ip >> s) & 255); b[n++] = s ? '.' : ':'; }
    n += put_dec(b + n, port); b[n++] = '\n';
    if (sd_write(RELAY_FILE, b, n) == 1) { card_ip = ip; card_port = port; card_loaded = 1; }
}

static void put_ip(unsigned ip) {
    for (int s = 24; s >= 0; s -= 8) { kdec((ip >> s) & 255); if (s) kputs("."); }
}

/* "JT-RELAY? <8 hex>" padded to 32 bytes; the answer "JT-RELAY <port> <same 8 hex>" is never longer than the probe. */
static int relay_discover(unsigned *ip, unsigned short *port) {
    static unsigned salt;
    char probe[32], nonce[8], rep[48];
    unsigned v = ticks() ^ (++salt * 2654435761u) ^ (unsigned)net_get_ip();
    for (int i = 0; i < 8; i++) nonce[i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
    unsigned n = 0;
    for (const char *p = "JT-RELAY? "; *p; p++) probe[n++] = *p;
    for (int i = 0; i < 8; i++) probe[n++] = nonce[i];
    while (n < sizeof probe) probe[n++] = ' ';
    for (int attempt = 0; attempt < 2; attempt++) {
        unsigned from = 0;
        int got = udp_broadcast_ask(CLAUDE_PORT ? CLAUDE_PORT : 8765, RELAY_PROBE_SRC, probe, n, rep, sizeof rep, &from, RELAY_PROBE_TICKS);
        if (got < 0) continue;
        unsigned i = 0, p = 0;
        for (const char *m = "JT-RELAY "; *m; m++, i++) if (i >= (unsigned)got || rep[i] != *m) goto bad;
        while (i < (unsigned)got && rep[i] >= '0' && rep[i] <= '9' && p <= 65535) p = p * 10 + (unsigned)(rep[i++] - '0');
        if (p < 1 || p > 65535 || i >= (unsigned)got || rep[i++] != ' ' || (unsigned)got - i < 8) goto bad;
        for (int k = 0; k < 8; k++) if (rep[i + k] != nonce[k]) goto bad;
        unsigned mask = net_get_netmask() ? net_get_netmask() : 0xFFFFFF00u, me = net_get_ip();
        if (((from ^ me) & mask) || from == me || !(from & ~mask) || (from & ~mask) == ~mask) goto bad;   /* a LAN host, not us or a broadcast */
        *ip = from; *port = (unsigned short)p;
        return 1;
    bad:;
    }
    return 0;
}

/* A verified TLS connection to the relay, ready for the request: 0, or -1 with tls_last_error set. `wait` is the SYN-ACK wait. */
static int relay_try(unsigned ip, unsigned short port, unsigned wait) {
    unsigned saved = net_connect_wait_ticks, t0 = ticks();
    net_connect_wait_ticks = wait;
    int r = tls_connect_private(ip, port, RELAY_NAME) < 0 || tls_handshake() < 0 ? -1 : 0;
    net_connect_wait_ticks = saved;
    t_tls += ticks() - t0;
    if (!r) { relay_ip = ip; relay_port = port; card_save(ip, port); }
    return r;
}
static int relay_open(void) {
    unsigned f0 = ticks(), tls0 = t_tls, ret;
    unsigned ip = relay_ip, wait = RELAY_CACHED_TICKS; unsigned short port = relay_port;
    if (!ip && !card_loaded) card_load();
    if (!ip && card_ip) { ip = card_ip; port = card_port; }      /* the card's last good relay */
    if (!ip) {                                                    /* never found one: the baked address, at the full wait */
        port = CLAUDE_PORT; wait = RELAY_CONNECT_TICKS;
        if (CLAUDE_HOST[0] && !http_resolve_host(CLAUDE_HOST, &ip)) ip = 0;
    }
    if (ip && relay_try(ip, port, wait) == 0) { ret = 0; goto done; }
    relay_ip = 0; ret = (unsigned)-1;
    if (ip && tls_last_error() == TLS_ERR_ENTROPY) goto done;     /* no randomness: another address would not help */
    unsigned found; unsigned short fport;
    if (!relay_discover(&found, &fport)) { kputs("samantha: no relay answered on the LAN\n"); goto done; }
    if ((found == ip && fport == port) || relay_try(found, fport, RELAY_CONNECT_TICKS) < 0) goto done;
    kputs("samantha: relay found at "); put_ip(found); kputs("\n");
    ret = 0;
done:
    t_find += (ticks() - f0) - (t_tls - tls0);                    /* everything but the TLS tries is finding */
    return (int)ret;
}

static unsigned relay_ticks = ASK_TICKS;   /* 6.59.0: an app build waits longer than an answer */
static int relay_post_tls_to(const char *path, const char *body, unsigned body_len, const char *token, char *reply, unsigned reply_max, int *status) {
    static char req_s[2 * RESULT_MAX + 640 + sizeof(RELAY_NAME)];   /* +128 for the plugin rows in the pi field */
    char *req = req_s;   /* a backup's body is bigger: the caller's heap mark gives this back */
    if (body_len + 512 + sizeof(RELAY_NAME) > sizeof req_s && !(req = kmalloc(body_len + 512 + sizeof(RELAY_NAME)))) return -1;
    char digits[10]; unsigned n = 0, dn = 0, v = body_len;
    *status = 0;
    if (relay_open() < 0) return -1;          /* nothing sent: the token stays home */
    do { digits[dn++] = (char)('0' + v % 10); v /= 10; } while (v);
    const char *parts[] = {"POST ", path, " HTTP/1.0\r\nHost: ", RELAY_NAME, "\r\nAuthorization: Bearer ", token,
                          "\r\nContent-Type: application/json\r\nContent-Length: "};
    for (unsigned i = 0; i < 7; i++) for (const char *p = parts[i]; *p; p++) req[n++] = *p;
    while (dn) req[n++] = digits[--dn];
    for (const char *p = "\r\nConnection: close\r\n\r\n"; *p; p++) req[n++] = *p;
    for (unsigned i = 0; i < body_len; i++) req[n++] = body[i];
    char *raw = kmalloc(reply_max + 2048);
    request_sent = 1;
    int got = raw ? tls_exchange_timeout(req, n, raw, reply_max + 2048, relay_ticks) : -1;
    if (!raw) tcp_close();
    for (unsigned i = 0; i < n; i++) ((volatile char *)req)[i] = 0;
    *status = got > 0 ? http_status_of(raw, (unsigned)got) : 0;
    if (got <= 0) return -1;
    int start = http_body_start(raw, (unsigned)got);
    if (start < 0 || (unsigned)(got - start) > reply_max) return -1;
    got -= start;
    for (int i = 0; i < got; i++) reply[i] = raw[start + i];
    return got;
}
static int relay_post_tls(const char *body, unsigned body_len, const char *token, char *reply, int *status) {
    return relay_post_tls_to("/api/claude", body, body_len, token, reply, REPLY_MAX, status);
}
#endif

/* backup (5.2.0): the signed-in person's home folder, packed by snap.c into one container, sent to the relay's /api/backup in one
   request with the bearer token. The relay keeps it on the Mac only when it was started with --backup-dir, and answers in one
   line ("N files, M bytes in FOLDER") or says why not. */
static void user_path(char *path, const char *base) {   /* base then the signed-in name; path holds 64 */
    unsigned p = 0;
    for (; base[p]; p++) path[p] = base[p];
    for (unsigned k = 0; current_user[k] && k < ACC_NAME_MAX && p + 1 < 64; k++) path[p++] = current_user[k];
    path[p] = 0;
}
static int mac_post(const char *path, const char *body, unsigned len, char *reply, unsigned max, int *status) {   /* with the token, wiped after */
    static char token[64];
    tok_copy(token);
#if defined(PI_BUILD) || CLAUDE_TLS
    int got = relay_post_tls_to(path, body, len, token, reply, max, status);
#else
    http_post_set_bearer(token);
    int got = http_post_timeout(CLAUDE_HOST, path, CLAUDE_PORT, body, len, reply, max, ASK_TICKS);
    http_post_set_bearer(0);
    *status = http_last_status();
#endif
    for (int i = 0; i < 64; i++) token[i] = 0;
    return got;
}
void backup_command(void) {
    if (!tok_len()) { kputs("backup: this card has no relay token, so there is no Mac to send to\n"); return; }
    if (!net_get_gateway()) { kputs("backup: no network\n"); return; }
    unsigned long mark = heap_mark();
    unsigned char *box = kmalloc(BACKUP_MAX);
    char *reply = kmalloc(512);
    unsigned len = 0, files = 0, skipped = 0;
    int r = box && reply ? snap_pack(box, BACKUP_MAX, &len, &files, &skipped) : -9;
    if (r <= 0) {
        kputs(r == -9 ? "backup: out of memory\n" : r == -1 ? "backup: no SD card\n" : r == -2 ? "backup: nobody is signed in, so there is no home folder\n" : "backup: the card would not read\n");
        heap_release(mark); return;
    }
    char path[64];
    user_path(path, "/api/backup?user=");
    kputs("backup: sending "); kdec(files); kputs(files == 1 ? " file to the Mac\n" : " files to the Mac\n");
    int status, got = mac_post(path, (const char *)box, len, reply, 400, &status);
    char line[420]; unsigned o = 0;
    for (int i = 0; got > 0 && i < got && o + 1 < sizeof line; i++) line[o++] = reply[i] == '\n' ? ' ' : reply[i];
    while (o && line[o - 1] == ' ') o--;
    line[o] = 0;
    heap_release(mark);
    if (got < 0) kputs("backup: the relay on the Mac did not answer\n");
    else if (status == 200) { kputs("backup: "); kputs(line); kputs("\n"); }
    else if (status == 404) kputs("backup: the relay on the Mac does not keep backups; start it with --backup-dir FOLDER\n");
    else if (status == 401) kputs("backup: the relay refused this card's token\n");
    else { kputs("backup: the relay said no: "); kputs(line); kputs("\n"); }
    if (status == 200 && skipped) { kputs("backup: "); kdec(skipped); kputs(" left out (over 32 KB, too deep, or past the 512 KB total)\n"); }
}

/* restore from the Mac (5.3.0): the relay's /api/backup/latest sends the newest backup it keeps for this name, packed the
   same way; snap.c checks all of it, takes a snapshot, then writes it into the home folder. */
void restore_mac_command(void) {
    if (!tok_len()) { kputs("restore mac: this card has no relay token, so there is no Mac to ask\n"); return; }
    if (!net_get_gateway()) { kputs("restore mac: no network\n"); return; }
    if (!current_user[0]) { kputs("restore mac: nobody is signed in, so there is no home folder\n"); return; }
    unsigned long mark = heap_mark();
    unsigned char *box = kmalloc(BACKUP_MAX);
    if (!box) { kputs("restore mac: out of memory\n"); heap_release(mark); return; }
    char path[64];
    user_path(path, "/api/backup/latest?user=");
    kputs("restore mac: asking the Mac for your newest backup\n");
    int status, got = mac_post(path, "", 0, (char *)box, BACKUP_MAX, &status);
    if (got < 0) kputs("restore mac: the relay on the Mac did not answer\n");
    else if (status != 200) {
        char line[200]; unsigned o = 0;
        for (int i = 0; i < got && o + 1 < sizeof line; i++) line[o++] = box[i] == '\n' ? ' ' : (char)box[i];
        line[o] = 0;
        kputs(status == 401 ? "restore mac: the relay refused this card's token\n" : "restore mac: ");
        if (status != 401) { kputs(line); kputs("\n"); }
    } else {
        unsigned id = 0, files = 0, skipped = 0;
        int r = snap_unpack(box, (unsigned)got, &id, &files, &skipped);
        if (r == -4) kputs("restore mac: that is not a good backup, nothing was written\n");
        else if (r < 0) kputs(r == -1 ? "restore mac: no SD card\n" : "restore mac: nobody is signed in\n");
        else if (r == 0) {
            kputs("restore mac: the card would not take it");
            if (id) { kputs("; restore "); kdec(id); kputs(" yes puts back what was there"); }
            kputs("\n");
        } else {
            kputs("restore mac: "); kdec(files); kputs(files == 1 ? " file back from the Mac" : " files back from the Mac");
            kputs(", snapshot "); kdec(id); kputs(" taken first\n");
            if (skipped) { kputs("restore mac: "); kdec(skipped); kputs(" left alone (a folder, or a file the snapshot could not hold, in the way)\n"); }
        }
    }
    heap_release(mark);
}

static void no_answer(void) {   /* "sam: no answer in 30s (relay at a.b.c.d)": the prompt comes back, the busy flag clears in sam_run */
    kputs("sam: no answer in "); kdec(ASK_SECS); kputs("s (relay at ");
#if defined(PI_BUILD) || CLAUDE_TLS
    if (relay_ip) put_ip(relay_ip); else
#endif
    kputs(CLAUDE_HOST);
    kputs(")\n");
}

/* One POST to the relay. Returns the answer's length with *ans pointing into reply, -1 when the relay never answered
   (the caller may fall back to the local model) and -2 for a refusal it already printed. */
static int post(const char *q, unsigned n, char *reply, char **ans) {
    static char body[2 * RESULT_MAX + 384];   /* +128 over the pi status for the plugin rows */
    unsigned b = 0;                            /* {"prompt":"...","session":"...","pi":"..."}: " and \ escaped, newlines as \n, other controls as spaces */
    for (const char *p = "{\"prompt\":\""; *p; p++) body[b++] = *p;
    for (unsigned i = 0; i < n; i++) {
        char c = q[i];
        if (c == '"' || c == '\\') { body[b++] = '\\'; body[b++] = c; }
        else if (c == '\n') { body[b++] = '\\'; body[b++] = 'n'; }
        else body[b++] = (unsigned char)c < 32 ? ' ' : c;
    }
    for (const char *p = "\",\"session\":\""; *p; p++) body[b++] = *p;
    for (const char *p = ac->session; *p; p++) body[b++] = *p;
    if (ac->model_i) { for (const char *p = "\",\"model\":\""; *p; p++) body[b++] = *p; for (const char *p = models[ac->model_i]; *p; p++) body[b++] = *p; }
    if (ac->effort_i != 1) { for (const char *p = "\",\"effort\":\""; *p; p++) body[b++] = *p; for (const char *p = efforts[ac->effort_i]; *p; p++) body[b++] = *p; }
    for (const char *p = "\",\"pi\":\""; *p; p++) body[b++] = *p;
    unsigned pi0 = b;
    b += pi_status(body + b);                  /* the Pi's live status, so the answer can be about this machine */
    /* The relay puts this field in Samantha's system text (never changes the question), 240 characters at most. It is the one
       place the Pi can ask for a short answer without touching relay.py, and the persona lines stay the relay's own. */
    for (const char *p = ". Reply in one or two sentences unless asked for detail."; *p; p++) body[b++] = *p;
    if (lang_cur) {   /* 9.2.0: the language picked in Settings, so she answers in it */
        for (const char *p = " Answer in "; *p; p++) body[b++] = *p;
        for (const char *p = lang_english(lang_cur); *p; p++) body[b++] = *p;
        body[b++] = '.';
    }
    for (unsigned i = 0; i < PLUGIN_N; i++) {   /* then "; [[nimble QUESTION]] web answer with sources": the relay passes 240 characters of this field to the model, so a row that would not fit whole is left out */
        const char *parts[] = {"; [[", plugins[i].name, " ", plugins[i].arg, "]] ", plugins[i].help};
        unsigned len = 0;
        for (unsigned k = 0; k < 6; k++) for (const char *c = parts[k]; *c; c++) len++;
        if (b - pi0 + len > 239) break;
        for (unsigned k = 0; k < 6; k++) for (const char *c = parts[k]; *c; c++) body[b++] = *c;
    }
    body[b++] = '"'; body[b++] = '}';
    kputs("samantha: thinking\n");
    timed = 1; request_sent = 0;
    unsigned p0 = ticks(), find0 = t_find, tls0 = t_tls;
    static char token[64];
    tok_copy(token);
    unsigned long mark = heap_mark();          /* http.c borrows two buffers from the bump heap; give them back */
    int status;
#if defined(PI_BUILD) || CLAUDE_TLS
    int got = relay_post_tls(body, b, token, reply, &status);
#else
    http_post_set_bearer(token);
    int got = http_post_timeout(CLAUDE_HOST, "/api/claude", CLAUDE_PORT, body, b, reply, REPLY_MAX, ASK_TICKS);
    http_post_set_bearer(0);
    status = http_last_status();
#endif
    heap_release(mark);
    for (int i = 0; i < 64; i++) token[i] = 0;
    t_wait += (ticks() - p0) - (t_find - find0) - (t_tls - tls0);   /* the rest of this call: send, the relay thinking, the reply */
    ac->steps_total++;
    if (got < 0) {
        ac->relay_state = 2; ac->last_name[0] = 0;     /* out of reach: the prompt goes back to the default model */
        int e = net_last_error();
#if defined(PI_BUILD) || CLAUDE_TLS
        if (request_sent && (tls_last_error() == TLS_ERR_TIMEOUT || e == NET_ERR_REPLY_TIMEOUT)) { no_answer(); return -2; }
        if (tls_last_error() == TLS_ERR_ENTROPY) { kputs("samantha: hardware randomness unavailable\n"); return -1; }
        kputs("samantha: TLS failed, no HTTP fallback\n");
#else
        if (e == NET_ERR_REPLY_TIMEOUT) { no_answer(); return -2; }
#endif
        if (e == NET_ERR_CONNECT_TIMEOUT || e == NET_ERR_REPLY_TIMEOUT) kputs("samantha: timeout\n");
        else { kputs("samantha: error "); kputs(e == NET_ERR_NONE ? "busy" : net_error_name(e)); kputs("\n"); }
        return -1;
    }
    reply[got] = 0;
    ac->relay_state = status == 200 ? 1 : 2;
    if (status != 200) {                       /* the relay's own one-line reason follows its code */
        if (!status) { kputs("samantha: error bad reply\n"); return -2; }
        kputs("samantha: error -"); kdec((unsigned)status); kputs("\n");
        say_wrapped("", reply, (unsigned)got);
        return -2;
    }
    unsigned start = 0;                        /* "S <session uuid>\nM <model>\n<answer>" */
    if (got >= 2 && reply[0] == 'S' && reply[1] == ' ') {
        unsigned e = 2; while (e < (unsigned)got && reply[e] != '\n') e++;
        if (e - 2 >= 36 && is_session(reply + 2, 36)) {
            for (unsigned i = 0; i < 36; i++) ac->session[i] = reply[2 + i];
            ac->session[36] = 0;
        }
        start = e < (unsigned)got ? e + 1 : e;
    }
    if (start + 2 <= (unsigned)got && reply[start] == 'M' && reply[start + 1] == ' ') {   /* "M <model>": the one that answered, for the prompt */
        unsigned e = start + 2; while (e < (unsigned)got && reply[e] != '\n') e++;
        take_model(reply + start + 2, e - start - 2);
        start = e < (unsigned)got ? e + 1 : e;
    }
    *ans = reply + start;
    return got - (int)start;
}

/* 14.1, Samantha with no Mac (docs/ROADMAP.md, "Delete the Mac relay"): the Pi asks the AI service itself, over its own
   HTTPS with the public roots, in the chat shape samdirect.h describes. The service is the card's JT/SAMANTHA.TXT, else
   Turing's hosted Samantha (turing.jaybulb.com /api/chat; QEMU only when a check names SAM_HOSTED_HOST). The Pi keeps the
   conversation itself (ac->hist) and carries Samantha's system text below, the persona relay.py used to add, so her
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
    "under 80 characters, at most 4 per answer. [[note TEXT]] prints TEXT on the Pi's console. [[say TEXT]] shows "
    "TEXT as a spoken caption. [[led blink]] blinks the Pi's green light once. [[open APP]] opens an app by name "
    "(Calculator or Clock). [[browse URL]] fetches an http or https page as text. [[calc EXPR]] works out a sum "
    "on the Pi. [[status]] reports the Pi's address, clock and Wi-Fi. [[list]] lists the files in JT/ on the Pi's "
    "SD card and [[read NAME]] reads one of them (an 8.3 name). [[save NAME]] saves the first ``` code block of "
    "your answer to JT/NAME on the Pi's SD card (an 8.3 name like HELLO.C); it only runs when the person's own "
    "question named that file. [[app NAME]] builds the first ``` block, a program in Plank, into an app called "
    "NAME (1 to 8 of a-z, 0-9, - and _) and opens it; only when the person asked for an app. Plank: fn main() { "
    "}, let and var, if and while, for i in 0..n, lists [1, 2], \"text \\(x)\", print(x), and, or, not; no top-level "
    "let, no ?: (use if { } else { } as a value), no hex. A window: declare what you use, e.g. extern fn "
    "jtw_open() -> int, jtw_width() -> int, jtw_height() -> int, jtw_fill(x: int, y: int, w: int, h: int, rgb: "
    "int) -> int, jtw_text(x: int, y: int, s: str, rgb: int, bold: int) -> int, jtw_present() -> int, jtw_wait() "
    "-> int (1 key, 2 click, 4 resized, -1 closed), jtw_key() -> int (Esc 259, arrows 256 up 257 down 261 left "
    "262 right), jtw_x() -> int, jtw_y() -> int. Colours are decimal 0xRRGGBB, background 16447732. If it does "
    "not build, the error comes back to you: fix the code and send [[app NAME]] again. These are the only "
    "actions; never invent others. After the Pi runs them it sends you what they printed as the next message; use "
    "that to finish the task, up to 5 rounds. Use an action only when it helps: browse when you need a live page, "
    "calc for arithmetic, status when asked about the Pi, save when asked to write code or a file under a name. "
    "Nothing else you can do changes a file; if a task would need to, ask first and explain what would change.";
static struct samd_service svc;      /* sam_service's answer */
static const struct samd_service *sam_service(void) {   /* where `sam` asks, or 0 when there is no service (a plain QEMU build) */
    tok_load();
    if (card_svc_ok) return &card_svc;
    if (card_svc_bad) return 0;          /* the card named a service it got wrong: the conversation never goes to the default */
    const char *h = HOSTED_HOST; unsigned k = 0;
    if (!h[0]) return 0;
    for (; h[k] && k < SAMD_HOST_MAX - 1; k++) svc.host[k] = h[k];
    svc.host[k] = 0;
    k = 0; for (const char *p = SAMD_DEFAULT_PATH; *p; p++) svc.path[k++] = *p;
    svc.path[k] = 0;
    svc.port = SAM_HOSTED_PORT; svc.token_n = 0; svc.token[0] = 0;
    return &svc;
}
static int sam_named(void) { tok_load(); return card_svc_ok || SAM_HOSTED_HOST[0]; }   /* the service was chosen, not the default */
static const struct samd_service *sam_first(void) {
    const struct samd_service *sv = sam_service();
    return samd_service_first(sv != 0, sam_named(), tok_len() != 0) ? sv : 0;
}

/* One turn to the service: the question (or an action's results) joins the history and the whole conversation goes out.
   The same contract as post(): the answer's length with *ans in reply, -1 when the service never answered (the caller
   tries the relay, then the local model) and -2 for a failure it already printed. */
static int direct_post(const struct samd_service *sv, const char *q, unsigned n, char *reply, char **ans) {
    static char sys[sizeof SAM_SYSTEM + 512];
    static char req[SAMD_HIST_MAX + 2 * sizeof SAM_SYSTEM + 2048];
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
    for (unsigned i = 0; i < PLUGIN_N; i++) {   /* the plugin actions, as the relay's pi field carried them */
        const char *parts[] = {" [[", plugins[i].name, " ", plugins[i].arg, "]] ", plugins[i].help, "."};
        for (unsigned j = 0; j < 7; j++) for (const char *c = parts[j]; *c && sn < sizeof sys - 1; c++) sys[sn++] = *c;
    }
    samd_hist_add(&ac->hist, "user", q, n);
    /* the body goes in after room for the head, then the head is written in front of it: the body's length is only
       known once it is built */
    char head[SAMD_PATH_MAX + SAMD_HOST_MAX + SAMD_TOKEN_MAX + 160]; unsigned hn = 0;
    unsigned bl = samd_body(req + sizeof head, sizeof req - sizeof head, sys, sn, &ac->hist);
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
        got = tls_ask(ip, (unsigned short)sv->port, sv->host, req, k, raw, REPLY_MAX + 2047, ASK_TICKS, &hs);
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
            kputs("sam: no answer in "); kdec(ASK_SECS); kputs("s ("); kputs(sv->host); kputs(")\n");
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

/* 6.59.0, [[app NAME]]: the answer's first ``` block, a Plank program, goes to the relay's /api/build; the Mac builds it with
   tools/plankapp.sh and sends the image back, or the compiler's words, which go back to Samantha as the next turn so she can
   fix her own code. Only when the person asked for an app, and only an admin's (or a Pi with no accounts): it writes JT/APPS.
   The app is never signed, so card_find runs it only for an admin; it opens at once when it may. */
#define APP_BUILD_MAX 0x40000
#define APP_BUILD_TICKS 18000      /* 3 minutes: the Mac compiles Plank, its runtime and the C library under it */
int store_put(const char *low, unsigned n, const char *img, unsigned il);   /* store.c */
int app_dock_card(const char *name);                                         /* appwin.c */
/* 6.94.0: plankc on the card builds it here, with no Mac: her code goes to JT/NAME.PK, then `plankc img NAME.PK
   PLANKC/RT.PK APPS/NAME.APP` runs to its end. When it cannot build it, plankc leaves its reason in JT/APPS/NAME.ERR, which
   goes back to her as the next turn, as the relay's compiler words do. 0 when the card has no plankc or no runtime, so the
   relay builds it exactly as before. */
#define APP_HERE_SECS 120          /* plankc compiles her program and its runtime; a few seconds on the board */
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);   /* main.c */
static int app_build_here(const char *name, unsigned k, const char *src, unsigned len) {
    char up[9], file[16], words[64]; unsigned f = 0, w = 0; char probe[1];
    for (unsigned i = 0; i < k; i++) up[i] = (name[i] >= 'a' && name[i] <= 'z') ? (char)(name[i] - 32) : name[i];
    up[k] = 0;
    if (!sd_ready() || !sd_enter_jt(0)) return 0;
    int has_rt = fat_chdir("PLANKC") && fat_read_file("RT.PK", probe, 1) > 0;
    fat_cwd_set(0);
    if (!has_rt || !sd_enter_jt(0)) return 0;
    int has_pc = fat_chdir("APPS") && fat_read_file("PLANKC.APP", probe, 1) > 0;
    if (has_pc) { for (unsigned i = 0; i < k; i++) file[f++] = up[i]; for (const char *p = ".ERR"; *p; p++) file[f++] = *p; file[f] = 0; fat_delete(file); }
    fat_cwd_set(0);
    if (!has_pc) return 0;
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
    if (r == -1) return 0;   /* plankc went between the look and the run: the relay, as before */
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
    if (!named_in(sam_q, sam_qn, "app")) { kputs("app: you did not ask for an app, not built\n"); result_puts("refused, the person did not ask for an app\n"); return; }
    if (!sudo_may_write()) { kputs("app: only an admin adds an app\n"); result_puts("refused, not an admin\n"); return; }
    if (!len) { kputs("app: no code block to build\n"); result_puts("no code block\n"); return; }
    if (app_build_here(name, k, said + at, len)) return;
    if (!tok_len() || !net_get_gateway()) { kputs("app: no relay to build it\n"); result_puts("no relay\n"); return; }
    unsigned long mark = heap_mark();
    char *body = kmalloc(len * 2 + 32), *reply = kmalloc(APP_BUILD_MAX + 1);
    if (!body || !reply) { kputs("app: out of memory\n"); result_puts("out of memory\n"); heap_release(mark); return; }
    unsigned b = 0;
    for (const char *p = "{\"source\":\""; *p; p++) body[b++] = *p;
    for (unsigned i = 0; i < len; i++) {
        char c = said[at + i];
        if (c == '"' || c == '\\') { body[b++] = '\\'; body[b++] = c; }
        else if (c == '\n') { body[b++] = '\\'; body[b++] = 'n'; }
        else if (c == '\t') { body[b++] = '\\'; body[b++] = 't'; }
        else body[b++] = (unsigned char)c < 32 ? ' ' : c;
    }
    body[b++] = '"'; body[b++] = '}';
    char path[32]; unsigned o = 0;
    for (const char *p = "/api/build?name="; *p; p++) path[o++] = *p;
    for (unsigned i = 0; i < k; i++) path[o++] = name[i];
    path[o] = 0;
    static char token[64];
    tok_copy(token);
    kputs("app: building "); kputs(name); kputs(" on the Mac\n");
    int status = 0, got;
#if defined(PI_BUILD) || CLAUDE_TLS
    relay_ticks = APP_BUILD_TICKS;
    got = relay_post_tls_to(path, body, b, token, reply, APP_BUILD_MAX, &status);
    relay_ticks = ASK_TICKS;
#else
    http_post_set_bearer(token);
    got = http_post_timeout(CLAUDE_HOST, path, CLAUDE_PORT, body, b, reply, APP_BUILD_MAX, APP_BUILD_TICKS);
    http_post_set_bearer(0);
    status = http_last_status();
#endif
    for (int i = 0; i < 64; i++) token[i] = 0;
    if (status == 200 && got > 32) {
        if (store_put(name, k, reply, (unsigned)got)) {
            int opened = app_dock_card(name);
            kputs("app: built "); kputs(name); kputs(opened ? ", opened it\n" : ", in JT/APPS: sudo userrun "); if (!opened) { kputs(name); kputs("\n"); }
            result_puts(opened ? "built and opened\n" : "built; not signed, so an admin opens it with sudo userrun\n");
        } else { kputs("app: the card did not take it\n"); result_puts("built, but the card did not take it\n"); }
    } else {
        if (got < 0) got = 0;
        if (got > 500) got = 500;
        reply[got] = 0;
        kputs("app: it did not build ("); kdec((unsigned)status); kputs(")\n");
        say_wrapped("app: ", reply, (unsigned)got);   /* the compiler's words, into the result for her next turn */
        if (!got) result_puts("no answer from the relay\n");
    }
    heap_release(mark);
}

/* Runs the recorded actions, printing each outcome, and writes the same outcomes into `result` for the next turn. */
static unsigned rlen_before; static void (*saved_out)(const char *);
static void tee(const char *s) { real_puts(s); result_puts(s); }   /* a command's line to the Terminal and into the result */   /* the answer whose actions run, for [[save]] */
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
        case ACT_NOTE: say_wrapped("pi: ", t, k); break;
        case ACT_SAY: say_wrapped("say: ", t, k); voice_fetch(t, k); break;   /* the caption, then her voice from the relay */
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
        else kputs("agent: nothing running\n");
        return 1;
    }
    return slash(q, n);
}
void ask_claude(const char *q, unsigned n) {   /* cmd.c: `llm PROMPT` */
    if (n > 4 && q[0] == 'l' && q[1] == 'l' && q[2] == 'm' && q[3] == ' ') local(q + 4, n - 4);
}
int ask_busy(void) { return sam_state != 0; }   /* cmd.c: `sam` is waiting on the relay, so the network and the heap are taken */
/* Plain arithmetic is answered on the Pi at once and never sent: digits, spaces, . + - * / ^ and parentheses, with an
   optional "what is" in front, quotes around it and a ? or = behind. The evaluator is the Calculator's (calc.c), so there
   is one parser. A sum it cannot do (1/0, an unbalanced bracket) goes to the relay like any question. */
static int has_word(const char *q, unsigned n, const char *w) { unsigned i = 0; for (; w[i]; i++) if (i >= n || q[i] != w[i]) return 0; return 1; }
static int local_math(const char *q, unsigned n) {
    static const char *const lead[] = {"what is ", "what's ", "whats ", "calculate ", "calc "};
    char e[ASK_MAX + 1]; unsigned m = 0, digit = 0, op = 0;
    while (n && (q[0] == ' ' || q[0] == '"' || q[0] == '\'')) { q++; n--; }
    while (n && (q[n - 1] == ' ' || q[n - 1] == '"' || q[n - 1] == '\'' || q[n - 1] == '?' || q[n - 1] == '=')) n--;
    for (unsigned k = 0; k < sizeof lead / sizeof *lead; k++) {
        unsigned w = 0; while (lead[k][w]) w++;
        if (has_word(q, n, lead[k])) { q += w; n -= w; break; }
    }
    for (unsigned i = 0; i < n; i++) {
        char c = q[i];
        if (has_word(q + i, n - i, "% of ")) { for (const char *p = "/100*"; *p; p++) e[m++] = *p; op = 1; i += 4; continue; }   /* 15.12.0: 17% of 240 */
        if (c >= '0' && c <= '9') digit = 1;
        else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') op = 1;
        else if (c != ' ' && c != '.' && c != '(' && c != ')') return 0;
        e[m++] = c;
    }
    if (!digit || !op) return 0;
    e[m] = 0;
    char out[32];
    if (calc_eval_str(e, 0, out)) return 0;
    kputs("sam: "); kputs(out); kputs("\n");
    return 1;
}
/* ---- The chat view. Lines are kept as plain text, already wrapped; the window shows the newest ones above the input row. */
#define TUI_LINES 160
#define TUI_W 64
static char tui_h[TUI_LINES][TUI_W];
static void tui_forget(void) {
    accounts_wipe(tui_h, sizeof tui_h);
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
static unsigned tui_relay(void) {   /* the relay the header names: the one in memory, else the card's, else none (local only) */
#if defined(PI_BUILD) || CLAUDE_TLS
    if (!relay_ip && !card_loaded) card_load();
    return relay_ip ? relay_ip : card_ip;
#else
    return 0;
#endif
}
static unsigned tui_body(void) { unsigned r = (unsigned)con_rows_total(); return r > 2 ? r - 2 : r ? 1 : 20; }   /* history rows: the window less the header and its rule */
static unsigned tui_total(void) { return tui_n + (sam_state ? 1 : 0); }                                           /* the thinking marker is a row too */
static void tui_paint(int full) {
    static char head[TUI_W + 8], rule[TUI_W + 8], think[TUI_W + 8];
    static const char *rows[96];
    unsigned R = (unsigned)con_rows_total(), w = tui_width(), body = tui_body(), total = tui_total(), ip = tui_relay();
    const struct samd_service *sv = sam_first();   /* 15.2.0: the service, when she is asked through it first */
    char right[24]; unsigned rn = 0;
    if (sv) { for (const char *p = sv->host; *p && rn < 22; p++) right[rn++] = *p; }
    else if (ip) {
        for (const char *p = "relay "; *p; p++) right[rn++] = *p;
        for (int sh = 24; sh >= 0; sh -= 8) { rn += put_dec(right + rn, (ip >> sh) & 255); if (sh) right[rn++] = '.'; }
    } else for (const char *p = "local only"; *p; p++) right[rn++] = *p;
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
    rows[0] = head; rows[1] = rule;
    for (unsigned r = 2; r < R && r < 96; r++) rows[r] = 0;
    for (unsigned i = start; i < end && 2 + (i - start) < 96; i++) rows[2 + (i - start)] = i < tui_n ? tui_h[i] : think;
    if (full) con_tui_begin();
    con_tui_rows(rows, R < 96 ? R : 96);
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
static void tui_commit(const char *l) {
    if (tui_n == TUI_LINES) { for (unsigned i = 1; i < TUI_LINES; i++) for (unsigned k = 0; k < TUI_W; k++) tui_h[i - 1][k] = tui_h[i][k]; tui_n--; }
    unsigned k = 0; for (; l[k] && k < TUI_W - 1; k++) tui_h[tui_n][k] = l[k];
    tui_h[tui_n++][k] = 0;
    tlog("line ", l);
}
static int tui_chatter(const char *l) {   /* progress lines that belong to the UART log, not the conversation */
    unsigned n = 0; while (l[n]) n++;
    if (starts(l, n, "agent: step ") || starts(l, n, "samantha: thinking") || starts(l, n, "samantha: relay found")
        || starts(l, n, "samantha: asking ") || starts(l, n, "tls: ")) return 1;   /* 15.8.2: the service path's and tls_ask's too */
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
    tui_on = 1; tui_quit = 0; tui_up = 0; tui_cn = 0; ac->len = 0;
    tui_head_last[0] = 0;
    tui_relay();                                  /* reads the card's hint now, from the main loop */
    tui_log("tui| open\n");
    if (!tui_n) tui_commit("Type a question and press Enter. Esc leaves.");
    tui_paint(1);
}
static void tui_leave(void) {
    tui_on = 0; tui_quit = 0; ac->len = 0;
    tui_log("tui| closed\n");
    con_tui_end();                                 /* the Terminal's text and the shell prompt */
}
static void tui_escape(void) {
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
    say_wrapped("you: ", q + a, b - a);
    if (!ask_command(q + a, b - a)) sam_command(q + a, b - a);   /* "stop", the slash commands, else a question */
    cmd_out = saved;
    tui_paint(0);
}
/* Her voice on the Pi: [[say TEXT]] posts the text to the relay's /api/tts and 22050 Hz 16-bit mono PCM comes back. It is
   boxed to the app sound path's 8-bit unsigned mono (audio.c, DMA on the Pi) and queued a piece at a time from ask_poll,
   so the desktop never waits on the speaker. A clip is capped at VOICE_MAX samples (8 seconds). The relay's 413 and 429
   (text or day cap) and a missing key (503) print as "voice: no audio (N)" and the caption stands on its own. */
#define VOICE_RATE 22050
#define VOICE_MAX (VOICE_RATE * 8)
#define VOICE_TEXT_MAX 400                                       /* relay.py --tts-max-chars */
#define SPEAK_RATE 16000                                         /* 15.6.0: the service's pcm8 (hear.h) */
static unsigned voice_rate = VOICE_RATE;                        /* this clip's rate */
int audio_app_queue(const unsigned char *pcm, unsigned len, unsigned rate, int end);   /* audio.c: bytes taken */
static unsigned char voice_pcm[VOICE_MAX];
static unsigned voice_len, voice_pos;
static void voice_pump(void) {
    if (voice_pos >= voice_len) return;
    int took = audio_app_queue(voice_pcm + voice_pos, voice_len - voice_pos, voice_rate, 1);
    if (took > 0) voice_pos += (unsigned)took;
    if (voice_pos >= voice_len) { kputs("voice: queued "); kdec(voice_len); kputs(" samples\n"); }
}
void audio_app_status(unsigned st[7]);     /* audio.c */
void con_tui_mouth(int mouth);             /* main.c: the chat view's face */
int voice_level(void) {   /* 0 to 100, how open her mouth is right now: the loudness of the clip at the point the sound path has reached */
    if (!voice_len) return 0;
    unsigned st[7]; audio_app_status(st);
    if (!st[2]) return 0;
    unsigned at = st[6], win = voice_rate / 25;
    if (at >= voice_len) return 0;
    if (at + win > voice_len) win = voice_len - at;
    unsigned sum = 0;
    for (unsigned i = 0; i < win; i++) { int d = (int)voice_pcm[at + i] - 128; sum += (unsigned)(d < 0 ? -d : d); }
    unsigned m = win ? sum * 100 / (win * 24) : 0;   /* 24 of 127 is a loud vowel: a wide-open mouth */
    return m > 100 ? 100 : (int)m;
}
static void face_tick(void) {   /* ask_poll: the mouth follows the voice, 25 times a second, while the chat view is up */
    static unsigned t; static int last = -1;
    if (!tui_on || !voice_len) return;
    unsigned now = ticks();
    if (now - t < 4) return;
    t = now;
    int m = voice_level();
    con_tui_mouth(m);
    if (m / 25 != last) { last = m / 25; kputs("face: mouth="); kdec((unsigned)m); kputs("\n"); }
}
void reader_say(const char *t) { unsigned k = 0; while (t[k] && k + 1 < sizeof reader_text) { reader_text[k] = t[k]; k++; } reader_text[k] = 0; }   /* the newest line wins */
static void reader_speak(void) {   /* ask_poll, while Samantha is not mid-turn: one TLS round trip to the relay's voice */
    char t[sizeof reader_text]; unsigned k = 0;
    for (; reader_text[k]; k++) t[k] = reader_text[k];
    t[k] = 0; reader_text[0] = 0;
    voice_fetch(t, k);   /* ponytail: blocks the loop for that one round trip, as [[say]] does; async TLS if it ever stutters */
}
static int speak_direct(const struct samd_service *sv, char *body, unsigned b);   /* hear.h */
static void voice_fetch(const char *t, unsigned k) {
    const struct samd_service *sv = sam_service();
    if ((!sv && !tok_len()) || !net_get_gateway()) return;   /* no service and no relay: the caption is all there is */
    static char body[VOICE_TEXT_MAX * 2 + 40];
    unsigned b = 0;
    for (const char *p = "{\"text\":\""; *p; p++) body[b++] = *p;
    if (k > VOICE_TEXT_MAX) k = VOICE_TEXT_MAX;
    for (unsigned i = 0; i < k; i++) {
        char c = t[i];
        if (c == '"' || c == '\\') { body[b++] = '\\'; body[b++] = c; }
        else body[b++] = (unsigned char)c < 32 ? ' ' : c;
    }
    body[b++] = '"'; body[b++] = '}';
    if (sv && speak_direct(sv, body, b)) return;       /* 15.6.0, v16 step 3: the service first, the relay only after it */
    if (!tok_len()) return;
    body[b - 1] = '}';                                  /* speak_direct may have written past it: the relay gets the plain body */
    static char token[64];
    tok_copy(token);
    unsigned long mark = heap_mark();
    char *raw = kmalloc(VOICE_MAX * 2);
    int status = 0, got = -1;
    if (raw) {
#if defined(PI_BUILD) || CLAUDE_TLS
        got = relay_post_tls_to("/api/tts", body, b, token, raw, VOICE_MAX * 2, &status);
#else
        http_post_set_bearer(token);
        got = http_post_timeout(CLAUDE_HOST, "/api/tts", CLAUDE_PORT, body, b, raw, VOICE_MAX * 2, ASK_TICKS);
        http_post_set_bearer(0);
        status = http_last_status();
#endif
    }
    for (int i = 0; i < 64; i++) token[i] = 0;
    if (got <= 1 || status != 200) { kputs("voice: no audio ("); kdec((unsigned)status); kputs(")\n"); heap_release(mark); return; }
    unsigned n = (unsigned)got / 2;
    if (n > VOICE_MAX) n = VOICE_MAX;
    for (unsigned i = 0; i < n; i++) {
        int v = (short)((unsigned char)raw[2 * i] | (unsigned char)raw[2 * i + 1] << 8);
        voice_pcm[i] = (unsigned char)((v >> 8) + 128);
    }
    heap_release(mark);
    voice_len = n; voice_pos = 0; voice_rate = VOICE_RATE;
    kputs("voice: "); kdec(n); kputs(" samples at 22050 Hz\n");
    voice_pump();
}

/* Speech into Samantha: voice mode (below) records while Space is held, then hear_post sends the samples to the Mac's
   words service (tools/claude-relay/stt.py, the relay's port plus one, the same token and on the Pi the same TLS name),
   prints the words as "you: ..." and hands them to `sam`. HEAR_TEST (QEMU virt, which has no microphone) sends half a
   second of a 440 Hz tone instead. 4.19.0: the typed `hear` command is gone, the Space hold is the one way in. */
int usb_mic_ok(void);                                             /* xhci.c */
#define HEAR_HZ 16000
#include "hear.h"   /* 15.5.0: hear_direct, the samples to the service before the relay */
static void hear_post(const short *pcm, unsigned got, char *raw) {   /* the samples to the words service, the words to sam; raw: REPLY_MAX + 2048 */
    static char token[64];
    kputs("hear: sending "); kdec(got * 10 / HEAR_HZ); kputs(" tenths of a second\n");
    int status = 0, n;
    const struct samd_service *sv = sam_service();
    if (sv && (n = hear_direct(sv, pcm, got, raw, &status)) >= 0) goto words;
    if (sv && !tok_len()) { kputs("hear: no words (no service answered)\n"); return; }
    if (sv) kputs("hear: trying the relay\n");
    tok_copy(token);
#if defined(PI_BUILD) || CLAUDE_TLS
    /* one request buffer: the header, then the samples; the words service sits beside the relay, one port up */
    if (!relay_ip && relay_open() < 0) { kputs("hear: no relay\n"); return; }
    if (relay_ip) tcp_close();
    char *req = kmalloc(got * 2 + 512);
    if (!req) { kputs("hear: out of memory\n"); return; }
    unsigned k = 0; char digits[10]; unsigned dn = 0, v = got * 2;
    do { digits[dn++] = (char)('0' + v % 10); v /= 10; } while (v);
    const char *parts[] = {"POST /api/stt HTTP/1.0\r\nHost: ", RELAY_NAME, "\r\nAuthorization: Bearer ", token,
                          "\r\nContent-Type: application/octet-stream\r\nContent-Length: "};
    for (unsigned i = 0; i < 5; i++) for (const char *p = parts[i]; *p; p++) req[k++] = *p;
    while (dn) req[k++] = digits[--dn];
    for (const char *p = "\r\nConnection: close\r\n\r\n"; *p; p++) req[k++] = *p;
    for (unsigned i = 0; i < got * 2; i++) req[k++] = ((const char *)pcm)[i];
    n = tls_connect_private(relay_ip, (unsigned short)(relay_port + 1), RELAY_NAME) < 0 || tls_handshake() < 0 ? -1
        : tls_exchange_timeout(req, k, raw, REPLY_MAX + 2048, ASK_TICKS);
    for (unsigned i = 0; i < k; i++) ((volatile char *)req)[i] = 0;
    if (n > 0) {
        status = http_status_of(raw, (unsigned)n);
        int start = http_body_start(raw, (unsigned)n);
        n = start < 0 ? -1 : n - start;
        for (int i = 0; i < n; i++) raw[i] = raw[start + i];
    }
#else
    http_post_set_bearer(token);
    n = http_post_timeout(CLAUDE_HOST, "/api/stt", (unsigned short)(CLAUDE_PORT + 1), (const char *)pcm, got * 2, raw, REPLY_MAX, ASK_TICKS);
    http_post_set_bearer(0);
    status = http_last_status();
#endif
    for (int i = 0; i < 64; i++) token[i] = 0;
    if (n < 0 || status != 200) { kputs("hear: no words ("); kdec((unsigned)status); kputs(")\n"); return; }
words:
    unsigned len = 0;
    while (len < (unsigned)n && len < ASK_MAX && raw[len] >= 32 && raw[len] < 127) len++;
    while (len && raw[len - 1] == ' ') len--;
    if (!len) { kputs("you: (nothing)\n"); return; }
    static char said[ASK_MAX + 1];
    for (unsigned i = 0; i < len; i++) said[i] = raw[i];
    said[len] = 0;
    kputs("you: "); kputs(said); kputs("\n");
    sam_command(said, len);
}
/* 6.9.0, YouTube in Blackcomb: a watch page is JavaScript, so browser.c asks the Mac's video service instead
   (tools/claude-relay/yt.py, the relay's port plus two, the same token and on the Pi the same TLS name). yt_post sends one
   POST there: the body comes back in out, *status is the HTTP status, the result its length or -1 with no answer.
   /api/yt/page is a plain page about the video (6.9.0); /api/yt/avi the video itself as a Movies clip (6.10.0). */
static int yt_post(const char *path, const char *body, unsigned blen, char *out, unsigned max, int *status, unsigned ticks, unsigned off) {   /* off: the relay's port plus off (yt.py 2, spotify.py 3) */
    static char token[64], req[320];
    tok_copy(token);
    int n; unsigned k = 0; *status = 0;
    char digits[10]; unsigned dn = 0, v = blen;
    do { digits[dn++] = (char)('0' + v % 10); v /= 10; } while (v);
    /* one request, sent as it is and read back into out, so a clip of several MiB is held once (http_post keeps a second copy) */
    const char *parts[] = {"POST ", path, " HTTP/1.0\r\nHost: jt-relay\r\nAuthorization: Bearer ", token, "\r\nContent-Type: text/plain\r\nContent-Length: "};   /* jt-relay: RELAY_NAME, the name the relay's certificate carries */
    for (unsigned i = 0; i < 5; i++) for (const char *p = parts[i]; *p && k < sizeof req - 64; p++) req[k++] = *p;
    while (dn) req[k++] = digits[--dn];
    for (const char *p = "\r\nConnection: close\r\n\r\n"; *p; p++) req[k++] = *p;
    for (unsigned i = 0; i < blen && k < sizeof req; i++) req[k++] = body[i];
    for (int i = 0; i < 64; i++) token[i] = 0;
#if defined(PI_BUILD) || CLAUDE_TLS
    if (!relay_ip && relay_open() < 0) n = -1;
    else {
        if (relay_ip) tcp_close();
        n = tls_connect_private(relay_ip, (unsigned short)(relay_port + off), RELAY_NAME) < 0 || tls_handshake() < 0 ? -1
            : tls_exchange_timeout(req, k, out, max - 1, ticks);
    }
#else
    unsigned ip;
    n = http_resolve_host(CLAUDE_HOST, &ip) ? tcp_get_timeout(ip, (unsigned short)(CLAUDE_PORT + off), req, k, out, max - 1, ticks) : -1;
#endif
    for (unsigned i = 0; i < k; i++) ((volatile char *)req)[i] = 0;
    if (n > 0) {
        *status = http_status_of(out, (unsigned)n);
        int start = http_body_start(out, (unsigned)n);
        n = start < 0 ? -1 : n - start;
        for (int i = 0; i < n; i++) out[i] = out[start + i];
    }
    return n;
}
int yt_page(const char *vid, char *out, unsigned max, int *status) { return yt_post("/api/yt/page", vid, 11, out, max, status, ASK_TICKS, 2); }
/* 13.3.1: Spotify in Blackcomb. A spotify: address is one command for tools/claude-relay/spotify.py (port plus three):
   now, play [URI], pause, next, prev or search WORDS; the reply is the remote as a page. */
static int spotify_direct(const struct samd_service *sv, const char *cmd, unsigned n, char *out, unsigned max, int *status);   /* hear.h, 15.7.0 */
int spotify_page(const char *cmd, unsigned n, char *out, unsigned max, int *status) {
    const struct samd_service *sv = sam_service();
    int got = sv ? spotify_direct(sv, cmd, n, out, max, status) : -1;
    if (got >= 0 || !tok_len()) return got;     /* the service answered, or there is no relay to try */
    return yt_post("/api/spotify/page", cmd, n, out, max, status, ASK_TICKS, 3);
}
int yt_avi(const char *vid, unsigned cap, char *out, int *status) {   /* the clip, made to fit cap bytes; up to two minutes for yt-dlp and ffmpeg */
    char body[24]; unsigned k = 0, dn = 0, max = cap; char d[10];
    for (int i = 0; i < 11; i++) body[k++] = vid[i];
    body[k++] = ' ';
    do { d[dn++] = (char)('0' + cap % 10); cap /= 10; } while (cap);
    while (dn) body[k++] = d[--dn];
    return yt_post("/api/yt/avi", body, k, out, max + 1, status, 12000, 2);   /* 120 s at 100 ticks a second */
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
static int vm_state;                       /* 0 off, 1 one tap seen, 2 second tap down, 3 listening, 4 released: send */
static unsigned vm_t, vm_bar_t, vm_level;
static short *vm_pcm; static unsigned vm_got; static unsigned long vm_mark;
int ask_listening(void) { return vm_state == 3; }
static void vm_cue(void) {
    char cue[48]; unsigned k = 0;
    for (const char *p = "listening ["; *p; p++) cue[k++] = *p;
    unsigned bars = vm_level * 10 / 32768; if (vm_level && !bars) bars = 1; if (bars > 10) bars = 10;
    for (unsigned i = 0; i < 10; i++) cue[k++] = i < bars ? '#' : '.';
    for (const char *p = "] release to send"; *p; p++) cue[k++] = *p;
    con_prompt(cue, k);
    static unsigned last; cue[k] = 0;
    if (bars != last) { last = bars; kputs("voice: "); kputs(cue); kputs("\n"); }   /* the UART sees the bar move, not every repaint */
}
static int vm_key(unsigned code, unsigned value) {   /* from ask_key, before the line editing; 1 when the key was taken */
    if (code != KEY_SPACE || ac->pending || sam_state) { if (code != KEY_SPACE && value && vm_state < 3) vm_state = 0; return 0; }
    unsigned now = ticks();
    if (value) {                                                   /* down */
        if (vm_state == 1 && now - vm_t <= VM_TAP_TICKS) { vm_state = 2; vm_t = now; return 0; }   /* the space is typed; swallowed if the hold comes */
        if (vm_state >= 2) return 1;                               /* repeats while held */
        vm_state = 0; return 0;
    }
    if (vm_state == 3) { vm_state = 4; return 1; }                /* released: ask_poll sends */
    if (vm_state == 2) { vm_state = 0; return 0; }                /* a quick double tap: two spaces, as typed */
    vm_state = 1; vm_t = now; return 0;
}
static void vm_poll(void) {
    unsigned now = ticks();
    if (vm_state == 2 && now - vm_t >= VM_HOLD_TICKS) {           /* the hold is real */
        unsigned n = 0; while (n < 2 && ac->len && ac->line[ac->len - 1] == ' ') { ac->len--; n++; }   /* the two taps' spaces */
        const char *why = !tok_len() ? "voice: no relay token in this build\n"
                        : !hear_fake(0, 0) && !usb_mic_ok() ? "voice: no USB microphone found (plug it into a Pi port, then wait a second)\n" : 0;
        if (why) { kputs(why); vm_state = 0; prompt_row(ac->line, ac->len); return; }
        vm_mark = heap_mark(); vm_pcm = kmalloc(VM_MAX_SECS * HEAR_HZ * 2); vm_got = 0; vm_level = 0;
        if (!vm_pcm) { heap_release(vm_mark); vm_state = 0; prompt_row(ac->line, ac->len); return; }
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
        if (now - vm_bar_t >= 10) { vm_bar_t = now; vm_cue(); }
        if (now - vm_t >= VM_MAX_SECS * 100) vm_state = 4;        /* ten seconds is the most one turn holds */
        return;
    }
    if (vm_state == 4) {
        usb_mic_arm(0); menubar_mic(0);
        vm_got += usb_mic_take(vm_pcm + vm_got, VM_MAX_SECS * HEAR_HZ - vm_got);
        if (!vm_got) vm_got = hear_fake(vm_pcm, VM_MAX_SECS * HEAR_HZ);
        kputs("voice: released after "); kdec((now - vm_t) / 100); kputs(" s\n");
        prompt_row(ac->line, ac->len);
        char *raw = kmalloc(REPLY_MAX + 2048);
        if (vm_got < HEAR_HZ / 4 || !raw) kputs("hear: heard nothing\n");
        else {   /* 15.12.0: what she heard shows where the answer will, not in the Console */
            if (!tui_on) term_output(1);
            cmd_out = tui_on ? tui_puts : real_puts;
            hear_post(vm_pcm, vm_got, raw);
            cmd_out = real_puts; term_output(0);
        }
        heap_release(vm_mark); vm_pcm = 0; vm_state = 0;
    }
}

void sam_command(const char *q, unsigned n) {   /* cmd.c: `sam QUESTION` queues the question and returns; ask_poll sends it */
    while (n && q[0] == ' ') { q++; n--; }
    while (n > 4 && has_word(q, n, "sam ")) { q += 4; n -= 4; while (n && q[0] == ' ') { q++; n--; } }   /* the dock tile typed `sam `, and so did the person */
    if (!n) { if (!tui_on) tui_enter(); return; }   /* `sam` alone opens the chat view */
    if (sam_state) { kputs("sam: still thinking\n"); return; }
    if (local_math(q, n)) return;              /* 20 for 10+10, on the Pi, no relay and no busy flag */
    if (n > ASK_MAX) n = ASK_MAX;
    for (unsigned i = 0; i < n; i++) sam_q[i] = q[i];
    sam_qn = n; sam_state = 1;
}
static void ask_relay_steps(const char *q, unsigned n) {   /* the whole exchange for one question, run from ask_relay */
    static char reply[REPLY_MAX + 1];
    const struct samd_service *sv = sam_service();   /* 15.2.0: the service and the relay, one first, the other if it never answered */
    int direct = sam_first() != 0;
    if (card_svc_bad) kputs("samantha: JT/SAMANTHA.TXT is not well formed, not used\n");
    if (!sv && !tok_len()) { kputs("samantha: no token\n"); fallback(q, n); return; }
    if (!net_get_gateway()) {                  /* no DHCP lease, or no card at all */
#ifdef PI_BUILD
        kputs("samantha: no network, Wi-Fi has not joined yet\n");
#else
        kputs("samantha: no network\n");
#endif
        ac->last_name[0] = 0;                      /* out of reach: the prompt goes back to the default model */
        fallback(q, n);                        /* the relay is out of reach: the local model answers */
        return;
    }
    /* The agent loop (docs/GUIDE.md): an answer that ends with actions gets them run, and what they printed goes back
       to the service as the next turn, up to AGENT_STEPS times. Esc or "stop" between steps ends it. */
    stop_flag = 0;
    const char *prompt = q; unsigned plen = n;
    for (unsigned step = 1; step <= AGENT_STEPS; step++) {
        char *ans;
        kputs("agent: step "); kdec(step); kputs("\n");
        int got = direct ? direct_post(sv, prompt, plen, reply, &ans) : post(prompt, plen, reply, &ans);
        if (got == -1 && step == 1 && direct && tok_len()) {   /* a dev card's relay, only when the service never answered */
            kputs("samantha: trying the relay\n");
            direct = 0; ac->steps_total--; got = post(prompt, plen, reply, &ans);   /* still one step */
        } else if (got == -1 && step == 1 && !direct && sv) {   /* the default service, only when the relay never answered */
            kputs("samantha: trying "); kputs(sv->host); kputs("\n");
            direct = 1; ac->steps_total--; got = direct_post(sv, prompt, plen, reply, &ans);
        }
        if (got == -1 && step == 1) fallback(q, n);   /* nobody answered the question: the local model does */
        if (got < 0) return;
        said_n = take_actions(ans, (unsigned)got); said = ans;
        say_wrapped("sam: ", ans, said_n);   /* the answer first, then what she asked the Pi to do */
        if (!act_n) return;
        run_actions();
        if (step == AGENT_STEPS) { kputs("agent: step limit\n"); return; }
        input_drain();
        if (stop_flag) { kputs("agent: stopped\n"); return; }
        prompt = result; plen = rlen;
    }
}

#include "samlocal.h"   /* 15.12.0: weather, time, date and "open X", answered here */
static void ask_relay(const char *q, unsigned n) {   /* one question, then the line that says where the time went */
    if (local_answer(q, n)) return;
    t_find = t_tls = t_wait = timed = 0; t_mark = ticks();
    ask_relay_steps(q, n);
    timing_line();
}

/* Called from the main loop: runs a line Enter queued, so the keyboard handler never blocks. Also called from ask_service
   while a `sam` request waits on the network, which is why term_output nests and nothing here may touch the network. */
static unsigned poll_depth;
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
static void sam_run(void) {   /* the queued question, on a main loop pass of its own */
    poll_depth++; if (!tui_on) term_output(1);   /* in the chat view her lines go to its history, not the Terminal's log */
    cmd_out = tui_on ? tui_puts : real_puts;
    sam_state = 2; stop_flag = 0;
    net_idle = ask_service;
    ask_relay(sam_q, sam_qn);
    net_idle = 0;
    sam_state = 0;
    poll_depth--; term_output(poll_depth ? 1 : 0);
    cmd_out = real_puts;                          /* the shell's next echo must not land in a chat view that is gone */
    if (tui_on && tui_quit) tui_leave();          /* Esc or /quit came while she was thinking */
    else if (tui_on) tui_paint(0);                /* the thinking marker goes */
    prompt_row(ac->line, ac->len);
}
/* 13.16.0, the bench: `bench` lets the Mac run Terminal commands here, so a board test needs no second keyboard. While
   it is on, the Pi asks the relay's /api/bench "what next?" every two seconds (at once after a command), sending what
   the last command printed; a line that comes back runs as if typed, its output shown here and kept for the next ask.
   Off at every boot, on only when someone at this keyboard types `bench`, and only toward the relay this card was
   built for, with its token (TLS on a Pi). A relay that does not answer is asked less and less often, up to a minute;
   one that says no (401, 404) turns the bench off. Keys still work while it asks (ask_service). */
unsigned long cnt_now(void); unsigned long cnt_hz(void);
static int bench_on; static unsigned long bench_next; static unsigned bench_gap = 2, bench_n;
static char bench_out[3000];   /* the relay takes a 4 KB body */
static void bench_tee(const char *s) { real_puts(s); for (; *s && bench_n < sizeof bench_out; s++) bench_out[bench_n++] = *s; }
void bench_command(void) {
    if (!tok_len()) { kputs("bench: this card has no relay token, so there is no Mac to listen to\n"); return; }
    bench_on = !bench_on; bench_next = 0; bench_gap = 2; bench_n = 0;
    kputs(bench_on ? "bench: on, the Mac can run commands here until you type bench again or restart\n" : "bench: off\n");
}
/* 13.17.0, the bench's hands and eyes. A line from the Mac that starts with one of these words is not a Terminal
   command: it becomes input events, played one a pass with real gaps between them so the desktop sees a person, or a
   picture of the screen sent back.
     key CODE [CODE ...]   Linux key codes, pressed in order and let go in reverse (125 25 is Cmd+P)
     type TEXT             the keys that type TEXT on a US layout
     move X Y, click X Y   the pointer, in screen pixels; click presses and lets go the left button there
     drag X1 Y1 X2 Y2      press at the first point, eight steps to the second, let go
     shot [N]              the screen at one Nth of its size (4 unless said, 1 to 8), as RGB, to the relay's /api/bench/shot
   The next ask waits until every event has been played, so what a command after them prints is about the new state. */
void kinput(unsigned type, unsigned code, int value);   /* boot.c: one Linux input event */
extern unsigned int *fb; extern unsigned fb_w, fb_h, fb_pitch; extern int fb_swap;
#define BQ_MAX 1024
#define BQ_PAUSE 255
static struct { unsigned char type; unsigned short code; int value; } bq[BQ_MAX];
static unsigned bq_n, bq_i; static unsigned long bq_until;
static void bq_add(unsigned type, unsigned code, int value) { if (bq_n < BQ_MAX) { bq[bq_n].type = (unsigned char)type; bq[bq_n].code = (unsigned short)code; bq[bq_n].value = value; bq_n++; } }
static void bq_key(unsigned code, int down) { bq_add(1, code, down); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 30); }
static void bq_at(unsigned x, unsigned y) {   /* boot.c turns 0..32767 back into pixels by v * fb_w / 32768: round up so it lands on x */
    if (x >= fb_w) x = fb_w - 1;
    if (y >= fb_h) y = fb_h - 1;
    bq_add(3, 0, (int)((x * 32768u + fb_w - 1) / fb_w)); bq_add(3, 1, (int)((y * 32768u + fb_h - 1) / fb_h)); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 40);
}
static int bq_play(void) {   /* 1 while events are still owed */
    if (bq_i >= bq_n) { bq_i = bq_n = 0; return 0; }
    if (bq_until) { if (cnt_now() < bq_until) return 1; bq_until = 0; }
    while (bq_i < bq_n) {
        if (bq[bq_i].type == BQ_PAUSE) { bq_until = cnt_now() + cnt_hz() / 1000 * (unsigned long)bq[bq_i].value; bq_i++; return 1; }
        kinput(bq[bq_i].type, bq[bq_i].code, bq[bq_i].value); bq_i++;
    }
    return 1;
}
static int bench_num(const char **p, unsigned *v) {   /* the next decimal on the line, up to 5 digits */
    const char *q = *p; unsigned n = 0, d = 0;
    while (*q == ' ') q++;
    while (*q >= '0' && *q <= '9' && d < 5) { n = n * 10 + (unsigned)(*q++ - '0'); d++; }
    if (!d || (*q && *q != ' ')) return 0;
    *p = q; *v = n; return 1;
}
static int bench_word(const char *l, const char *w, const char **rest) {
    unsigned k = 0;
    for (; w[k]; k++) if (l[k] != w[k]) return 0;
    if (l[k] && l[k] != ' ') return 0;
    *rest = l + k; return 1;
}
static void bench_dec(unsigned v) { char t[12]; int k = 11; t[k] = 0; do t[--k] = (char)('0' + v % 10); while ((v /= 10) && k); bench_tee(t + k); }
static int mac_post(const char *path, const char *body, unsigned len, char *reply, unsigned max, int *status);
static void bench_shot(unsigned div) {
    if (!fb || !fb_w || !fb_h) { bench_tee("bench: no screen\n"); return; }
    unsigned w = fb_w / div, h = fb_h / div, n = 0;
    unsigned char *b = kmalloc(32 + w * h * 3);
    char reply[64]; int status = 0;
    if (!b) { bench_tee("bench: not enough memory for a picture that size, try shot 8\n"); return; }
    const char *hd = "JTSHOT "; while (*hd) b[n++] = (unsigned char)*hd++;
    for (int part = 0; part < 2; part++) { unsigned v = part ? h : w; char t[8]; int k = 0; do t[k++] = (char)('0' + v % 10); while (v /= 10); while (k) b[n++] = (unsigned char)t[--k]; b[n++] = part ? '\n' : ' '; }
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
        unsigned c = fb[y * div * fb_pitch + x * div], r = (c >> 16) & 255, g = (c >> 8) & 255, bl = c & 255;
        if (fb_swap) { unsigned t = r; r = bl; bl = t; }
        b[n++] = (unsigned char)r; b[n++] = (unsigned char)g; b[n++] = (unsigned char)bl;
    }
    poll_depth++; int got = mac_post("/api/bench/shot", (const char *)b, n, reply, sizeof reply - 1, &status); poll_depth--;
    if (got < 0 || status != 200) { bench_tee("bench: the picture did not reach the Mac\n"); return; }
    bench_tee("bench: shot "); bench_dec(w); bench_tee("x"); bench_dec(h); bench_tee(" sent\n");
}
static int bench_special(const char *l) {   /* 1 when the line was one of the bench's own words */
    const char *r; unsigned a, b, c, d;
    if (bench_word(l, "key", &r)) {
        unsigned codes[8], k = 0;
        while (k < 8 && bench_num(&r, &a) && a && a < 768) codes[k++] = a;
        while (*r == ' ') r++;
        if (!k || *r) { bench_tee("bench: key CODE [CODE ...], Linux key codes, eight at most\n"); return 1; }
        for (unsigned i = 0; i < k; i++) bq_key(codes[i], 1);
        for (unsigned i = k; i--;) bq_key(codes[i], 0);
        bench_tee("bench: keys sent\n"); return 1;
    }
    if (bench_word(l, "type", &r)) {
        if (*r == ' ') r++;
        unsigned typed = 0;
        for (; *r; r++) {
            unsigned code = 0; int sh = 0;
            for (unsigned k = 1; k < 58 && !code; k++) { if (plain[k] == *r) code = k; else if (shifted[k] == *r) { code = k; sh = 1; } }
            if (!code) continue;   /* a character this keyboard has no key for */
            if (sh) bq_key(42, 1);
            bq_key(code, 1); bq_key(code, 0);
            if (sh) bq_key(42, 0);
            typed++;
        }
        bench_tee("bench: typed "); bench_dec(typed); bench_tee(" keys\n"); return 1;
    }
    int mv = bench_word(l, "move", &r), ck = !mv && bench_word(l, "click", &r);
    if (mv || ck) {
        if (!bench_num(&r, &a) || !bench_num(&r, &b)) { bench_tee("bench: move X Y or click X Y, in pixels\n"); return 1; }
        bq_at(a, b);
        if (ck) { bq_add(1, 272, 1); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 60); bq_add(1, 272, 0); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 60); }
        bench_tee(ck ? "bench: clicked\n" : "bench: moved\n"); return 1;
    }
    if (bench_word(l, "drag", &r)) {
        if (!bench_num(&r, &a) || !bench_num(&r, &b) || !bench_num(&r, &c) || !bench_num(&r, &d)) { bench_tee("bench: drag X1 Y1 X2 Y2, in pixels\n"); return 1; }
        bq_at(a, b); bq_add(1, 272, 1); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 60);
        for (int i = 1; i <= 8; i++) bq_at((unsigned)((int)a + ((int)c - (int)a) * i / 8), (unsigned)((int)b + ((int)d - (int)b) * i / 8));
        bq_add(1, 272, 0); bq_add(0, 0, 0); bq_add(BQ_PAUSE, 0, 60);
        bench_tee("bench: dragged\n"); return 1;
    }
    if (bench_word(l, "shot", &r)) {
        a = 4;
        while (*r == ' ') r++;
        if (*r && (!bench_num(&r, &a) || a < 1 || a > 8)) { bench_tee("bench: shot [N], N from 1 to 8\n"); return 1; }
        bench_shot(a); return 1;
    }
    return 0;
}
static void bench_tick(void) {
    if (bench_on && bq_play()) return;      /* the Mac's keys and clicks first, one step a pass */
    if (!bench_on || sam_state || ac->pending || poll_depth || !net_get_gateway()) return;
    if (bench_next && cnt_now() < bench_next) return;
    unsigned long mark = heap_mark();
    char *line = kmalloc(ASK_MAX + 1);
    int status = 0, got = -1;
    if (line) {
        void (*idle0)(void) = net_idle;
        net_idle = ask_service;
        poll_depth++;                       /* a line typed while this waits runs through ask_service, not a second ask */
        got = mac_post("/api/bench", bench_out, bench_n, line, ASK_MAX, &status);
        poll_depth--;
        net_idle = idle0;
    }
    if (got < 0 || status != 200) {
        if (status == 401 || status == 404) { bench_on = 0; real_puts(status == 401 ? "bench: the Mac refused this card's token; off\n" : "bench: the Mac's relay runs no bench (start it with --bench-dir); off\n"); }
        else if (bench_gap < 60) bench_gap *= 2;
        bench_next = cnt_now() + cnt_hz() * bench_gap;
        heap_release(mark); return;
    }
    bench_gap = 2; bench_n = 0;             /* the output is delivered */
    unsigned n = (unsigned)got;
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) n--;
    for (unsigned i = 0; i < n; i++) if (line[i] < 32 || line[i] > 126) n = 0;   /* one printable line or nothing */
    if (!n || !bench_on) { bench_next = cnt_now() + cnt_hz() * bench_gap; heap_release(mark); return; }
    line[n] = 0;
    poll_depth++; term_output(1);
    void (*saved)(const char *) = cmd_out;
    real_puts("bench % "); real_puts(line); real_puts("\n");
    if (!bench_special(line)) cmd_run(line, n, bench_tee);
    cmd_out = saved;
    poll_depth--; term_output(poll_depth ? 1 : 0);
    if (!bench_n) bench_tee("(nothing printed)\n");   /* so the Mac sees the command ran */
    prompt_row(ac->line, ac->len);
    bench_next = 0;                         /* ask again at once: the output goes back now */
    if (!bench_on && bench_n) {             /* the line was `bench`: it is off, so its last words go back now or never */
        poll_depth++; mac_post("/api/bench", bench_out, bench_n, line, ASK_MAX, &status); poll_depth--;
        bench_n = 0;
    }
    heap_release(mark);
}
void ask_poll(void) {
    bench_tick();
    voice_pump();                              /* the rest of a clip, as the sound ring makes room */
    vm_poll();                                 /* voice mode: the hold, the level bar, the release */
    face_tick();                               /* the chat view's mouth, while she speaks */
    if (ac->pending) run_typed();
    else if (sam_state == 1) sam_run();
    else if (reader_text[0]) reader_speak();
}
/* net_idle, while `sam` waits: the keys that arrived, and a line Enter completed runs now. Not while an action is
   capturing its output for the next turn (that output must be Samantha's alone): the line waits for the next pass. */
static void ask_service(void) {
    input_drain();
    if (ac->pending && !capturing) run_typed();
}
