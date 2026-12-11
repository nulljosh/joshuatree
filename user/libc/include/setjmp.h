#ifndef _JT_SETJMP_H
#define _JT_SETJMP_H
typedef unsigned long jmp_buf[22];   /* x19-x30, sp, d8-d15 (setjmp.S) */
int setjmp(jmp_buf env);
_Noreturn void longjmp(jmp_buf env, int v);
#define _setjmp setjmp
#define _longjmp longjmp
#endif
