/* arch/arm64/samvoice.h: included once, from ask.c. Voice mode (30.19.0), Joshua: "she responds with voice". A question asked out
   loud is answered out loud; `/voice on`, or "turn on voice mode", has her say the typed ones too, until the person signs out. The
   answer is kept as it is written (say_wrapped's "sam: "), and when the turn is over it goes to the service as one clip, beside the
   desktop (nettask.h): the service allows four clips a minute, so an answer is never cut into several. Her lips wait for the clip.
   With no network, or a service that says no, she mouths it in silence as before. Talking to her again, Esc or "stop" hushes her. */
static char talk_text[VOICE_TEXT_MAX]; static unsigned talk_n;   /* what she is about to say; 0 once the clip is here or was refused */
static int talk_on, talk_heard, talk_turn;                       /* every answer; this question was heard; this turn is said out loud */
static void talk_net(void) { voice_fetch(talk_text, talk_n); talk_n = 0; }
static void talk_hush(void) {
    if (nettask_doing(talk_net)) nettask_stop();
    talk_n = 0;
    if (voice_len && (voice_pos < voice_len * 2 || audio_voice_turn())) { audio_voice_stop(); kputs("voice: hushed\n"); mime_n = 0; }
    voice_len = voice_pos = 0;
}
static void talk_begin(void) { talk_hush(); talk_turn = talk_on || talk_heard; talk_heard = 0; }   /* a new question */
void ask_closed(void) { if (voice_len || nettask_doing(talk_net)) talk_hush(); }   /* pointer.c: her window went. What an action closed it for is still to be said */
static void talk_hear(const char *s, unsigned n) {               /* a part of her answer, as it is written */
    if (!talk_turn || nettask_doing(talk_net)) return;
    if (talk_n && talk_n < sizeof talk_text) talk_text[talk_n++] = ' ';
    for (unsigned i = 0; i < n && talk_n < sizeof talk_text; i++) if (s[i] != '*' && s[i] != '`' && s[i] != '#') talk_text[talk_n++] = s[i] == '\n' ? ' ' : s[i];
    if (talk_n < sizeof talk_text) return;
    unsigned e = talk_n; while (e && talk_text[e - 1] != '.' && talk_text[e - 1] != '!' && talk_text[e - 1] != '?') e--;   /* too long for one clip: up to its last whole sentence */
    if (e) talk_n = e;
}
static void talk_poll(void) {                                    /* ask_poll, with no question in flight */
    if (!talk_n || nettask_live()) return;
    if (!sam_service() || !net_get_gateway()) { kputs("voice: no network, so she only mouths it\n"); talk_n = 0; return; }
    if (!nettask_start(talk_net)) talk_net();                    /* no memory for it beside the desktop: in one go */
}
static void talk_set(int on) { talk_on = talk_turn = on; say_wrapped("sam: ", on ? "I'll answer out loud." : "I'll keep it to writing.", on ? 21 : 24); }
static int talk_said(const char *q, unsigned n) {                /* the whole sentence, or it is a question like any other */
    static const char *const on[] = {"voice mode", "voice mode on", "voice on", "turn on voice mode", "turn voice mode on", "turn on your voice", "answer out loud", "talk to me", "speak to me"};
    static const char *const off[] = {"voice mode off", "voice off", "turn off voice mode", "turn voice mode off", "turn off your voice", "stop talking", "be quiet"};
    while (n && (q[n - 1] == '.' || q[n - 1] == '!' || q[n - 1] == ' ')) n--;
    for (unsigned k = 0; k < sizeof on / sizeof *on; k++) if (l_starts(q, n, on[k]) == n) { talk_set(1); return 1; }
    for (unsigned k = 0; k < sizeof off / sizeof *off; k++) if (l_starts(q, n, off[k]) == n) { talk_set(0); return 1; }
    return 0;
}
