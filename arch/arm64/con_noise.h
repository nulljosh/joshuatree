/* arch/arm64/con_noise.h: which console lines go to the UART only (26.17.2: out of main.c so a host check can read the list). */
#ifndef CON_NOISE_H
#define CON_NOISE_H
/* The boot narrative is long, and on the screen it pushed the lines that matter out of the window. These line starts go to
   the UART only (the serial log is unchanged): the self-test chatter, the USB enumeration walk and the Wi-Fi steps that went
   fine. Every FAIL, every odd status and the summary lines still reach the screen. */
static int con_noise(const char *s) {
#ifdef CON_VERBOSE
    (void)s; return 0;   /* the scroll check builds with every line on the screen so there is a long log to scroll */
#else
    static const char *const skip[] = { "tick", "M0 ", "M1 ", "M1a ", "M1b ", "M1c fb ok", "splash ", "M1d dock ", "M3 ", "M3b ", "M3c ", "EL0", "EL1", "booted at ",
        "usb ", "wifi power", "wifi sdio", "wifi f1", "wifi alp", "wifi chip", "wifi cores", "wifi arm", "wifi fw ", "wifi ht ",
        "wifi bus", "wifi radio up", "wifi ver", "wifi mac", "wifi found", "wifi scan", "wifi joining", "wifi handshake", "wifi assoc",
        "Wi-Fi: found", "Wi-Fi: looked", "Wi-Fi: this Pi", "Wi-Fi: chip", "Wi-Fi: connecting", "Wi-Fi: the router", "Wi-Fi: we answered", "Wi-Fi: handshake",
        "dhcp: lease", "net dhcp", "@", "Wi-Fi: connected", "Internet: online", "bt: no radio found",
        /* 15.12.0: Samantha's progress. A question in the Terminal shows her answer; every error line still shows. */
        "agent: step ", "samantha: thinking", "samantha: asking ", "tls: kept connection", "calc open", "calc closed", "clock open", "clock closed", "browser open", "browser closed",
        "browser: shows ", "browser: dns ok", "browser: tcp ok", "browser: tls ok", "browser: http 200", "browser: body ",   /* 16.2.0: a step that went well; one that failed still shows */
        "weather: live reading", "weather: reading still",
        /* 26.17.2: a connection kept, resumed or probed is routine; it printed "tcp: keep-alive answered" in the middle of a
           Terminal `sam` answer on a Pi. Errors say "tls FAIL", "tls error" or "tls timeout", with no colon, and still show. */
        "tcp: keep-alive", "tls: ",
        /* 30.64.0: what the screen reader fetches ahead is nobody's question: it printed into the Terminal every 30 s. */
        "reader-ahead", "voice: kept ", "voice: the kept " };
    for (const char *f = s; *f; f++) if (f[0] == 'F' && f[1] == 'A' && f[2] == 'I' && f[3] == 'L') return 0;   /* 26.17.2: a FAIL always shows ("net dhcp FAIL" matched "net dhcp") */
    for (unsigned i = 0; i < sizeof skip / sizeof skip[0]; i++) {
        const char *a = s, *b = skip[i];
        while (*b && *a == *b) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
#endif
}
#endif
