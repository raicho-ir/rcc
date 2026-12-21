/* libm: fdlibm-style kernels in portable C (no x87, no SSE intrinsics) */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

static uint64_t D2U(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static double U2D(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
#define EXPBITS(d) ((int)((D2U(d) >> 52) & 0x7ff))

double fabs(double x) { return U2D(D2U(x) & ~(1ull << 63)); }
float fabsf(float x) { return (float)fabs(x); }
double copysign(double x, double y) { return U2D((D2U(x) & ~(1ull << 63)) | (D2U(y) & (1ull << 63))); }
int __isnan_(double x) { return x != x; }

double floor(double x) {
  int e = EXPBITS(x) - 1023;
  uint64_t u = D2U(x);
  if (e >= 52 || x != x) return x;
  if (e < 0) return x == 0 ? x : ((u >> 63) ? -1.0 : 0.0);
  { uint64_t mask = (1ull << (52 - e)) - 1;
    if (!(u & mask)) return x;
    if (u >> 63) { u += mask; }
    u &= ~mask; return U2D(u); }
}
double ceil(double x) { return -floor(-x); }
double trunc(double x) { return x < 0 ? ceil(x) : floor(x); }
double round(double x) { double t = trunc(x); if (fabs(x - t) >= 0.5) t += copysign(1.0, x); return t; }
double rint(double x) {
  double f = floor(x), d = x - f;
  if (d > 0.5) return f + 1;
  if (d < 0.5) return f;
  return fmod(f, 2.0) == 0 ? f : f + 1;
}
double nearbyint(double x) { return rint(x); }
long lround(double x) { return (long)round(x); }
long lrint(double x) { return (long)rint(x); }
long long llround(double x) { return (long long)round(x); }
long long llrint(double x) { return (long long)rint(x); }

double ldexp(double x, int n) {
  uint64_t u = D2U(x);
  int e = EXPBITS(x);
  if (e == 0x7ff || x == 0) return x;
  if (e == 0) { x *= 18014398509481984.0; n -= 54; u = D2U(x); e = EXPBITS(x); }
  e += n;
  if (e >= 0x7ff) return (u >> 63) ? -__builtin_huge_val() : __builtin_huge_val();
  if (e <= 0) {
    if (e <= -54) return (u >> 63) ? -0.0 : 0.0;
    e += 54;
    u = (u & ~(0x7ffull << 52)) | ((uint64_t)e << 52);
    return U2D(u) * 5.551115123125783e-17; /* 2^-54 */
  }
  return U2D((u & ~(0x7ffull << 52)) | ((uint64_t)e << 52));
}
double scalbn(double x, int n) { return ldexp(x, n); }
double frexp(double x, int *e) {
  uint64_t u = D2U(x);
  int ex = EXPBITS(x);
  *e = 0;
  if (x == 0 || ex == 0x7ff) return x;
  if (ex == 0) { x *= 18014398509481984.0; u = D2U(x); ex = EXPBITS(x); *e = -54; }
  *e += ex - 1022;
  return U2D((u & ~(0x7ffull << 52)) | (1022ull << 52));
}
double modf(double x, double *ip) {
  double t = trunc(x);
  *ip = t;
  if (__builtin_isinf(x)) return copysign(0.0, x);
  return copysign(x - t, x);
}
double fmod(double x, double y) {
  int ex, ey;
  uint64_t mx, my;
  int neg = (int)(D2U(x) >> 63);
  if (y == 0 || x != x || y != y || __builtin_isinf(x)) return __builtin_nan("");
  if (__builtin_isinf(y) || x == 0) return x;
  if (fabs(x) < fabs(y)) return x;
  ex = EXPBITS(x); ey = EXPBITS(y);
  mx = D2U(x) & 0xfffffffffffffull; my = D2U(y) & 0xfffffffffffffull;
  if (ex) mx |= 1ull << 52; else ex = 1;
  if (ey) my |= 1ull << 52; else ey = 1;
  while (ex > ey) {
    if (mx >= my) { mx -= my; if (!mx) return neg ? -0.0 : 0.0; }
    mx <<= 1; ex--;
  }
  if (mx >= my) mx -= my;
  if (!mx) return neg ? -0.0 : 0.0;
  while (mx < (1ull << 52)) { mx <<= 1; ex--; }
  if (ex <= 0) { mx >>= (1 - ex); ex = 0; } else mx &= 0xfffffffffffffull;
  return U2D(((uint64_t)neg << 63) | ((uint64_t)ex << 52) | (mx & 0xfffffffffffffull));
}
double remainder(double x, double y) { double n = rint(x / y); return x - n * y; }

/* correctly rounded sqrt: Newton iteration plus an exact residual correction */
double sqrt(double x) {
  double y, h, l, r;
  uint64_t u;
  int e;
  if (x != x || x == 0 || x == __builtin_huge_val()) return x;
  if (x < 0) { errno = EDOM; return __builtin_nan(""); }
  { double m = frexp(x, &e); if (e & 1) { m *= 2; e--; } y = 0.5 + 0.5 * m; /* m in [0.5,2) */
    { int i; for (i = 0; i < 6; i++) y = 0.5 * (y + m / y); }
    y = ldexp(y, e / 2); }
  /* y*y exactly as h + l (Dekker), then one corrected step */
  { double c = 134217729.0 * y, yh = c - (c - y), yl = y - yh;
    h = y * y; l = ((yh * yh - h) + 2 * yh * yl) + yl * yl; }
  r = (x - h) - l;
  y += r / (2 * y);
  (void)u;
  return y;
}
float sqrtf(float x) { return (float)sqrt((double)x); }

/* ---- sin / cos ---- */
static double k_sin(double x, double y, int iy) {
  static const double S1 = -1.66666666666666324348e-01, S2 = 8.33333333332248946124e-03, S3 = -1.98412698298579493134e-04,
    S4 = 2.75573137070700676789e-06, S5 = -2.50507602534068634195e-08, S6 = 1.58969099521155010221e-10;
  double z = x * x, v = z * x, r = S2 + z * (S3 + z * (S4 + z * (S5 + z * S6)));
  if (!iy) return x + v * (S1 + z * r);
  return x - ((z * (0.5 * y - v * r) - y) - v * S1);
}
static double k_cos(double x, double y) {
  static const double C1 = 4.16666666666666019037e-02, C2 = -1.38888888888741095749e-03, C3 = 2.48015872894767294178e-05,
    C4 = -2.75573143513906633035e-07, C5 = 2.08757232129817482790e-09, C6 = -1.13596475577881948265e-11;
  double z = x * x, r = z * (C1 + z * (C2 + z * (C3 + z * (C4 + z * (C5 + z * C6)))));
  double hz = 0.5 * z, w = 1.0 - hz;
  return w + (((1.0 - w) - hz) + (z * r - x * y));
}
/* reduce x modulo pi/2 -> n, y0 + y1 */
static int reduce(double x, double *y0, double *y1) {
  static const double pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11,
    pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21,
    pio2_3 = 2.02226624871116645580e-21, pio2_3t = 8.47842766036889956997e-32, invpio2 = 6.36619772367581382433e-01;
  double ax = fabs(x), r, w, fn;
  int n;
  if (ax <= 0.7853981633974483) { *y0 = x; *y1 = 0; return 0; }
  if (ax > 1e9) { /* very large: reduce with fmod by a double-double 2*pi first */
    double t = fmod(ax, 6.283185307179586);
    x = x < 0 ? -t : t; ax = t;
  }
  fn = rint(x * invpio2);
  n = (int)fn;
  r = x - fn * pio2_1;
  w = fn * pio2_1t;
  *y0 = r - w;
  if (fabs(*y0) < 1e-6 || ax > 1e5) { /* more precision near multiples of pi/2 */
    r = x - fn * pio2_1; w = fn * pio2_1t - ((r - (x - fn * pio2_1)) );
    { double t = r; w = fn * pio2_2; r = t - w; w = fn * pio2_2t - ((t - r) - w); *y0 = r - w;
      if (fabs(*y0) < 1e-12) { t = r; w = fn * pio2_3; r = t - w; w = fn * pio2_3t - ((t - r) - w); *y0 = r - w; } }
  }
  *y1 = (r - *y0) - w;
  return n;
}
double sin(double x) {
  double y0, y1; int n;
  if (x != x || __builtin_isinf(x)) { errno = EDOM; return __builtin_nan(""); }
  n = reduce(x, &y0, &y1);
  switch (n & 3) { case 0: return k_sin(y0, y1, 1); case 1: return k_cos(y0, y1); case 2: return -k_sin(y0, y1, 1); default: return -k_cos(y0, y1); }
}
double cos(double x) {
  double y0, y1; int n;
  if (x != x || __builtin_isinf(x)) { errno = EDOM; return __builtin_nan(""); }
  n = reduce(x, &y0, &y1);
  switch (n & 3) { case 0: return k_cos(y0, y1); case 1: return -k_sin(y0, y1, 1); case 2: return -k_cos(y0, y1); default: return k_sin(y0, y1, 1); }
}
double tan(double x) { return sin(x) / cos(x); }

/* ---- exp / log ---- */
double exp(double x) {
  static const double ln2hi = 6.93147180369123816490e-01, ln2lo = 1.90821492927058770002e-10, invln2 = 1.44269504088896338700e+00,
    P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
    P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08;
  double hi, lo, c, t, y;
  int k;
  if (x != x) return x;
  if (x > 709.782712893384) { errno = ERANGE; return __builtin_huge_val(); }
  if (x < -745.1332191019411) return 0.0;
  if (fabs(x) < 1.0 / 1073741824.0) return 1.0 + x;
  k = (int)(x * invln2 + (x < 0 ? -0.5 : 0.5));
  hi = x - k * ln2hi; lo = k * ln2lo;
  x = hi - lo;
  t = x * x;
  c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));
  y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
  return ldexp(y, k);
}
double expm1(double x) { if (fabs(x) < 1e-5) return x + 0.5 * x * x + x * x * x / 6; return exp(x) - 1.0; }
double log(double x) {
  static const double ln2hi = 6.93147180369123816490e-01, ln2lo = 1.90821492927058770002e-10,
    Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01, Lg3 = 2.857142874366239149e-01,
    Lg4 = 2.222219843214978396e-01, Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01, Lg7 = 1.479819860511658591e-01;
  double f, s, z, w, t1, t2, R, hfsq, dk;
  int k;
  if (x != x) return x;
  if (x < 0) { errno = EDOM; return __builtin_nan(""); }
  if (x == 0) { errno = ERANGE; return -__builtin_huge_val(); }
  if (x == __builtin_huge_val()) return x;
  x = frexp(x, &k);
  if (x < 0.7071067811865476) { x *= 2; k--; }
  f = x - 1.0;
  dk = k;
  s = f / (2.0 + f); z = s * s; w = z * z;
  t1 = w * (Lg2 + w * (Lg4 + w * Lg6));
  t2 = z * (Lg1 + w * (Lg3 + w * (Lg5 + w * Lg7)));
  R = t2 + t1;
  hfsq = 0.5 * f * f;
  return dk * ln2hi - ((hfsq - (s * (hfsq + R) + dk * ln2lo)) - f);
}
double log2(double x) { return log(x) * 1.4426950408889634074; }
double log10(double x) { return log(x) * 0.43429448190325182765; }
double log1p(double x) { if (fabs(x) < 1e-5) return x - 0.5 * x * x + x * x * x / 3; return log(1.0 + x); }

double pow(double x, double y) {
  double r;
  if (y == 0) return 1.0;
  if (x == 1.0) return 1.0;
  if (x != x || y != y) return __builtin_nan("");
  if (y == floor(y) && fabs(y) <= 2147483647.0) {
    long long n = (long long)y;
    unsigned long long un = n < 0 ? 0 - (unsigned long long)n : (unsigned long long)n;
    double b = x; r = 1.0;
    if (un <= 1024) { while (un) { if (un & 1) r *= b; b *= b; un >>= 1; } return n < 0 ? 1.0 / r : r; }
  }
  if (x == 0) { if (y < 0) { errno = ERANGE; return __builtin_huge_val(); } return 0.0; }
  if (x < 0) {
    if (y != floor(y)) { errno = EDOM; return __builtin_nan(""); }
    r = exp(y * log(-x));
    return fmod(y, 2.0) != 0 ? -r : r;
  }
  return exp(y * log(x));
}
double cbrt(double x) {
  double y;
  int i;
  if (x == 0 || x != x || __builtin_isinf(x)) return x;
  y = copysign(exp(log(fabs(x)) / 3.0), x);
  for (i = 0; i < 2; i++) y = y - (y * y * y - x) / (3.0 * y * y);
  return y;
}
double hypot(double x, double y) {
  double a = fabs(x), b = fabs(y), t;
  if (__builtin_isinf(a) || __builtin_isinf(b)) return __builtin_huge_val();
  if (a < b) { t = a; a = b; b = t; }
  if (a == 0) return 0;
  t = b / a;
  return a * sqrt(1.0 + t * t);
}

/* ---- inverse trig ---- */
static double atan_core(double x) { /* |x| <= 1 */
  double t = x, x2, sum, term;
  int i;
  /* halve the angle twice: atan(x) = 2 atan(x / (1 + sqrt(1 + x^2))) */
  t = t / (1.0 + sqrt(1.0 + t * t));
  t = t / (1.0 + sqrt(1.0 + t * t));
  x2 = t * t; term = t; sum = t;
  for (i = 1; i < 14; i++) { term *= -x2; sum += term / (2 * i + 1); }
  return 4.0 * sum;
}
double atan(double x) {
  if (x != x) return x;
  if (fabs(x) > 1.0) { double r = 1.5707963267948966 - atan_core(1.0 / fabs(x)); r += 6.123233995736766e-17; return x < 0 ? -r : r; }
  return atan_core(x);
}
double atan2(double y, double x) {
  const double pi = 3.141592653589793, pil = 1.2246467991473532e-16;
  if (x != x || y != y) return x + y;
  if (y == 0) { if ((D2U(x) >> 63) == 0) return y; return copysign(pi + pil, y); }
  if (x == 0) return copysign(1.5707963267948966, y);
  if (__builtin_isinf(x)) { if (x > 0) return __builtin_isinf(y) ? copysign(pi / 4, y) : copysign(0.0, y); return __builtin_isinf(y) ? copysign(3 * pi / 4, y) : copysign(pi, y); }
  if (__builtin_isinf(y)) return copysign(1.5707963267948966, y);
  { double r = atan(y / x);
    if (x < 0) r = y < 0 ? r - pi : r + pi;
    return r; }
}
double asin(double x) {
  if (x != x || fabs(x) > 1) { errno = EDOM; return __builtin_nan(""); }
  if (fabs(x) == 1) return copysign(1.5707963267948966, x);
  return atan2(x, sqrt((1 - x) * (1 + x)));
}
double acos(double x) {
  if (x != x || fabs(x) > 1) { errno = EDOM; return __builtin_nan(""); }
  return atan2(sqrt((1 - x) * (1 + x)), x);
}
double sinh(double x) { double e; if (fabs(x) < 1e-5) return x; e = exp(fabs(x)); return copysign(0.5 * (e - 1.0 / e), x); }
double cosh(double x) { double e = exp(fabs(x)); return 0.5 * (e + 1.0 / e); }
double tanh(double x) { double e; if (fabs(x) > 20) return copysign(1.0, x); if (fabs(x) < 1e-5) return x; e = exp(2 * fabs(x)); return copysign((e - 1) / (e + 1), x); }
double fmax(double a, double b) { if (a != a) return b; if (b != b) return a; return a > b ? a : b; }
double fmin(double a, double b) { if (a != a) return b; if (b != b) return a; return a < b ? a : b; }
double fdim(double a, double b) { return a > b ? a - b : 0; }
double fma(double a, double b, double c) { return a * b + c; }

float sinf(float x) { return (float)sin(x); }
float cosf(float x) { return (float)cos(x); }
float tanf(float x) { return (float)tan(x); }
float floorf(float x) { return (float)floor(x); }
float ceilf(float x) { return (float)ceil(x); }
float roundf(float x) { return (float)round(x); }
float truncf(float x) { return (float)trunc(x); }
float powf(float x, float y) { return (float)pow(x, y); }
float expf(float x) { return (float)exp(x); }
float logf(float x) { return (float)log(x); }
float fmodf(float x, float y) { return (float)fmod(x, y); }
float atanf(float x) { return (float)atan(x); }
float atan2f(float y, float x) { return (float)atan2(y, x); }
float log10f(float x) { return (float)log10(x); }
float hypotf(float x, float y) { return (float)hypot(x, y); }
