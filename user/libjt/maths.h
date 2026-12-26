#ifndef LIBJT_MATHS_H
#define LIBJT_MATHS_H
/* libjt maths (30.43.0): sin, cos, atan, ln, exp and powers as short series on the hardware FPU, no libm. Written for the
   Pi's Calculator (arch/arm64/calc.c) and moved here so Pan can plot with the same numbers. Out of range is NAN_, never a
   trap. ARM64 only: i386's calculator uses the x87's own instructions. */
#define NAN_ (0.0 / 0.0)
#define PI 3.14159265358979323846
#define LN2 0.69314718055994530942
static inline double m_abs(double x) { return x < 0 ? -x : x; }
static inline double m_sqrt(double x) { return x < 0 ? NAN_ : __builtin_sqrt(x); }   /* one fsqrt instruction */
static inline double m_sin(double x) {   /* reduce to [-pi, pi], then the Taylor series */
    if (x != x || m_abs(x) > 1e9) return NAN_;
    x -= 2 * PI * (double)(long long)(x / (2 * PI));
    if (x > PI) x -= 2 * PI; else if (x < -PI) x += 2 * PI;
    double term = x, sum = x;
    for (int n = 1; n < 30; n++) { term *= -x * x / ((2 * n) * (2 * n + 1)); sum += term; }
    return sum;
}
static inline double m_cos(double x) { return m_sin(x + PI / 2); }
static inline double m_atan(double x) {   /* |x| > 1 folds to 1/x, then a half-angle step, then the series */
    if (x != x) return x;
    if (x < 0) return -m_atan(-x);
    if (x > 1) return PI / 2 - m_atan(1 / x);
    if (x > 0.4142135623730950) return PI / 4 + m_atan((x - 1) / (x + 1));
    double term = x, sum = x;
    for (int n = 1; n < 60; n++) { term *= -x * x; sum += term / (2 * n + 1); }
    return sum;
}
static inline double m_atan2(double y, double x) {
    if (x > 0) return m_atan(y / x);
    if (x < 0) return y < 0 ? m_atan(y / x) - PI : m_atan(y / x) + PI;
    return y > 0 ? PI / 2 : y < 0 ? -PI / 2 : 0;
}
static inline double m_ln(double x) {   /* x = m * 2^k with m near 1, then 2 * atanh((m - 1) / (m + 1)) */
    if (!(x > 0) || x > 1.7e308) return NAN_;
    int k = 0;
    while (x > 1.41421356237309505) { x /= 2; k++; }
    while (x < 0.70710678118654752) { x *= 2; k--; }
    double t = (x - 1) / (x + 1), t2 = t * t, term = t, sum = 0;
    for (int n = 0; n < 40; n++) { sum += term / (2 * n + 1); term *= t2; }
    return 2 * sum + k * LN2;
}
static inline double m_exp(double x) {   /* x = k ln2 + r with |r| <= ln2 / 2, e^r by its series, then times 2^k */
    if (x != x) return x;
    if (x > 709.7) return NAN_;   /* past the largest double: an error, not infinity */
    if (x < -745) return 0;
    long long k = (long long)(x / LN2 + (x < 0 ? -0.5 : 0.5));
    double r = x - (double)k * LN2, term = 1, sum = 1;
    for (int n = 1; n < 25; n++) { term *= r / n; sum += term; }
    for (; k > 0; k--) sum *= 2;
    for (; k < 0; k++) sum /= 2;
    return sum;
}
static inline double m_pow(double a, double b) {
    if (b == (double)(long long)b && m_abs(b) <= 4096) {   /* a whole exponent: exact by repeated squaring (2^10 is 1024) */
        long long n = (long long)b; double r = 1, p = a;
        for (long long e = n < 0 ? -n : n; e; e >>= 1) { if (e & 1) r *= p; p *= p; }
        return n < 0 ? (r == 0 ? NAN_ : 1 / r) : r;
    }
    if (a == 0) return b > 0 ? 0 : NAN_;
    if (a < 0) return NAN_;   /* a negative base needs a whole exponent */
    return m_exp(b * m_ln(a));
}
static inline double m_fact(double n) {
    if (n < 0 || n != (double)(int)n || n > 170) return NAN_;
    double r = 1; for (int i = 2; i <= (int)n; i++) r *= i; return r;
}
#endif
