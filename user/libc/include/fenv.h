/* 26.1.0: rounding modes, for QuickJS (it only ever asks for round to nearest). */
#ifndef _JT_FENV_H
#define _JT_FENV_H
#define FE_TONEAREST 0
#define FE_DOWNWARD 0x800000
#define FE_UPWARD 0x400000
#define FE_TOWARDZERO 0xc00000
int fegetround(void);
int fesetround(int r);
#endif
