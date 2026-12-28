/* 26.17.2: arch/arm64/con_noise.h on the host. Routine connection lines stay off the screen (a Pi's Terminal showed
   "tcp: keep-alive answered" in the middle of a `sam` answer); every failure line still reaches it. */
#include <stdio.h>
#include "../../arch/arm64/con_noise.h"
int main(void) {
    static const char *const quiet[] = { "tcp: keep-alive answered\n", "tcp: keep-alive unanswered\n", "tls: kept connection reused\n",
        "tls: kept connection gone, a new one\n", "tls: session resumed for api.example\n", "tls: api.example speaks TLS 1.2\n",
        "dhcp: lease 10.0.0.5", "samantha: thinking", "agent: step 1",
        "reader-ahead", "reader-ahead: asking api.example\n", "voice: kept as ", "voice: the kept lines were full, and start again\n" };
    static const char *const shown[] = { "tls FAIL -110\n", "tls error 62 (not trusted)\n", "tls timeout\n", "tls connection closed\n",
        "sam: 19\n", "reader on\n", "voice", "voice: asking api.example\n", "voice: not kept as ", "net dhcp FAIL\n", "Wi-Fi: failed\n", "browser: tls failed\n", "samantha: no answer\n" };
    int fails = 0;
    for (unsigned i = 0; i < sizeof quiet / sizeof *quiet; i++) if (!con_noise(quiet[i])) { printf("FAIL: \"%s\" reaches the screen\n", quiet[i]); fails++; }
    for (unsigned i = 0; i < sizeof shown / sizeof *shown; i++) if (con_noise(shown[i])) { printf("FAIL: \"%s\" is kept off the screen\n", shown[i]); fails++; }
    if (fails) return 1;
    puts("PASS: connection chatter (tcp keep-alive, tls: lines) stays on the UART; tls FAIL, error and timeout, sam's answer and every failure still reach the screen");
    return 0;
}
