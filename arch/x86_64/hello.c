/* The first C program on the 64-bit kernel built with libjt (30.40.0): it takes strlen from user/libjt/string.c and
   reaches the kernel through user/jtsys.h's own calls. It writes one line and exits with the pointer size in bits.
   hello.ld links it to run at main.c's USER_VA, and main.c carries the flat binary. One page for code and data, no .bss.
   tools/checks/x86_64-ring3-check.py reads its lines. */
#include "jtsys.h"
#include "libjt/string.h"

__attribute__((section(".text.start"), used))
void _start(void) {
    const char *msg = "hello from libjt, 64-bit\n";
    int n = (int)strlen(msg);
    jt_exit(jt_write(1, msg, (unsigned)n) == n ? (int)sizeof(void *) * 8 : 1);
}
