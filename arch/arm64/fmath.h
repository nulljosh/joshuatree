/* fmath.h: the sums both of the Pi's models need (llm.c, stt.c), with no maths library: e^v, sine and cosine, and the product
   of two rows of floats, four at a time. Only a file built with floating point can use it (the Makefile's KFFLAGS). */
#ifndef JT_FMATH_H
#define JT_FMATH_H
typedef float f4 __attribute__((vector_size(16), aligned(4)));
static inline double dexp(double v) {          /* e^v: v = n ln2 + r, a series for e^r, 2^n into the exponent */
    if (v > 700) v = 700;
    if (v < -700) return 0;
    double fn = v * 1.4426950408889634; long n = (long)(fn < 0 ? fn - 0.5 : fn + 0.5);
    double r = v - (double)n * 0.6931471805599453, t = 1, s = 1;
    for (int k = 1; k <= 13; k++) { t *= r / k; s += t; }
    union { unsigned long u; double d; } w; w.u = (unsigned long)(n + 1023) << 52;
    return s * w.d;
}
static inline void dsincos(double v, double *sn, double *cs) {
    const double twopi = 6.283185307179586; double k = v / twopi; long n = (long)(k < 0 ? k - 0.5 : k + 0.5);
    double r = v - (double)n * twopi, r2 = r * r, ts = r, tc = 1, s = r, d = 1;
    for (int i = 1; i <= 10; i++) { ts *= -r2 / ((2 * i) * (2 * i + 1)); s += ts; tc *= -r2 / ((2 * i - 1) * (2 * i)); d += tc; }
    *sn = s; *cs = d;
}
static inline float ef(float v) {       /* e^v to about 1 part in 10 million, with no branch, so the compiler does four at once */
    v = v < -87.0f ? -87.0f : v; v = v > 88.0f ? 88.0f : v;
    float fn = v * 1.44269504f; fn += fn < 0 ? -0.5f : 0.5f; int n = (int)fn; fn = (float)n;
    float r = v - fn * 0.693359375f + fn * 2.12194440e-4f;
    float p = 1.9875691500e-4f; p = p * r + 1.3981999507e-3f; p = p * r + 8.3334519073e-3f; p = p * r + 4.1665795894e-2f;
    p = p * r + 1.6666665459e-1f; p = p * r + 5.0000001201e-1f; p = p * r * r + r + 1.0f;
    union { int i; float f; } w; w.i = (n + 127) << 23;
    return p * w.f;
}
static inline float sum4(f4 v) { return v[0] + v[1] + v[2] + v[3]; }
static inline float dotf(const float *p, const float *r, int n) {
    f4 s = {0}, t = {0}; int i = 0;
    for (; i + 8 <= n; i += 8) { s += *(const f4 *)(p + i) * *(const f4 *)(r + i); t += *(const f4 *)(p + i + 4) * *(const f4 *)(r + i + 4); }
    float v = sum4(s + t); for (; i < n; i++) v += p[i] * r[i];
    return v;
}
#endif
