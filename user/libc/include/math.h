#ifndef _JT_MATH_H
#define _JT_MATH_H
/* Double precision, from musl (third_party/musl). */
typedef double double_t;
typedef float float_t;
#define HUGE_VAL __builtin_huge_val()
#define HUGE_VALF __builtin_huge_valf()
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4
#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, x)
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define isfinite(x) __builtin_isfinite(x)
#define isnormal(x) __builtin_isnormal(x)
#define signbit(x) __builtin_signbit(x)
#define M_PI 3.14159265358979323846
double floor(double); double ceil(double); double trunc(double); double round(double); double fabs(double);
double sqrt(double); double fmod(double, double); double modf(double, double *);
double sin(double); double cos(double); double tan(double); double asin(double); double acos(double);
double atan(double); double atan2(double, double); double exp(double); double log(double); double log2(double);
double log10(double); double pow(double, double); double frexp(double, int *); double ldexp(double, int);
double scalbn(double, int); double copysign(double, double);
/* 26.1.0, for QuickJS (musl 1.2.5, third_party/musl) */
double sinh(double); double cosh(double); double tanh(double); double asinh(double); double acosh(double); double atanh(double);
double expm1(double); double log1p(double); double cbrt(double); double hypot(double, double); double fmin(double, double);
double fmax(double, double); long lrint(double);
/* 26.23.0, for user/webgl.c and glsl.c: the first four are one instruction each on arm64 (build with -fno-math-errno) */
#define floorf(x) __builtin_floorf(x)
#define rintf(x) __builtin_rintf(x)
#define fabsf(x) __builtin_fabsf(x)
#define sqrtf(x) __builtin_sqrtf(x)
#define powf(x, y) ((float)pow((double)(x), (double)(y)))
#define log2f(x) ((float)log2((double)(x)))
#endif
