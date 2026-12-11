/* 26.1.0: gettimeofday, for QuickJS's Date.now (libc.c, from the box's clock). */
#ifndef _JT_SYS_TIME_H
#define _JT_SYS_TIME_H
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
struct timezone { int tz_minuteswest, tz_dsttime; };
int gettimeofday(struct timeval *tv, void *tz);
#endif
