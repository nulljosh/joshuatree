/* user/libc: every symbol a port declares or defines is hidden, so a PIE image takes function addresses directly (no GOT,
   which user_c.ld refuses). arch/arm64/Makefile passes this with -include. */
#pragma GCC visibility push(hidden)
