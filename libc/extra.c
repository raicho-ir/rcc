/* additional portable library functions */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <errno.h>
#include <inttypes.h>
#include <strings.h>
#include <unistd.h>
#include "internal.h"

/* random */
static unsigned long long rstate = 1;
void srandom(unsigned s) { rstate = s ? s : 1; }
long random(void) {
  rstate ^= rstate << 13; rstate ^= rstate >> 7; rstate ^= rstate << 17;
  return (long)((rstate >> 33) & 0x7fffffff);
}

/* stdio */
ssize_t getdelim(char **lp, size_t *np, int delim, FILE *f) {
  size_t n = 0; int c;
  if (!lp || !np) { errno = 22; return -1; }
  if (!*lp || !*np) { *np = 120; *lp = malloc(*np); if (!*lp) return -1; }
  while ((c = fgetc(f)) != EOF) {
    if (n + 2 > *np) { size_t nn = *np * 2; char *p = realloc(*lp, nn); if (!p) return -1; *lp = p; *np = nn; }
    (*lp)[n++] = (char)c;
    if (c == delim) break;
  }
  if (n == 0) return -1;
  (*lp)[n] = 0;
  return (ssize_t)n;
}
ssize_t getline(char **lp, size_t *np, FILE *f) { return getdelim(lp, np, '\n', f); }
int dprintf(int fd, const char *fmt, ...) {
  char buf[2048]; va_list ap; int n;
  va_start(ap, fmt); n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  if (n > (int)sizeof buf - 1) n = (int)sizeof buf - 1;
  if (n > 0) write(fd, buf, (size_t)n);
  return n;
}

/* string */
void *memmem(const void *h, size_t hl, const void *n, size_t nl) {
  const char *p = h;
  size_t i;
  if (!nl) return (void *)h;
  if (hl < nl) return 0;
  for (i = 0; i + nl <= hl; i++) if (p[i] == ((const char *)n)[0] && !memcmp(p + i, n, nl)) return (void *)(p + i);
  return 0;
}
char *strcasestr(const char *h, const char *n) {
  size_t nl = strlen(n);
  if (!nl) return (char *)h;
  for (; *h; h++) if (!strncasecmp(h, n, nl)) return (char *)h;
  return 0;
}
char *stpncpy(char *d, const char *s, size_t n) {
  size_t i = 0;
  for (; i < n && s[i]; i++) d[i] = s[i];
  { char *e = d + i; for (; i < n; i++) d[i] = 0; return e; }
}
int strerror_r(int e, char *buf, size_t n) {
  const char *m = strerror(e);
  if (strlen(m) + 1 > n) { if (n) { memcpy(buf, m, n - 1); buf[n - 1] = 0; } return 34; }
  strcpy(buf, m); return 0;
}
char *strsignal(int s) {
  static char buf[32];
  switch (s) {
    case 1: return "Hangup"; case 2: return "Interrupt"; case 3: return "Quit"; case 4: return "Illegal instruction";
    case 6: return "Aborted"; case 7: return "Bus error"; case 8: return "Floating point exception"; case 9: return "Killed";
    case 10: return "User defined signal 1"; case 11: return "Segmentation fault"; case 12: return "User defined signal 2";
    case 13: return "Broken pipe"; case 14: return "Alarm clock"; case 15: return "Terminated"; case 17: return "Child exited";
  }
  snprintf(buf, sizeof buf, "Unknown signal %d", s);
  return buf;
}
int ffs(int x) { int i; if (!x) return 0; for (i = 1; !(x & 1); i++) x = (int)((unsigned)x >> 1); return i; }
int ffsl(long x) { int i; if (!x) return 0; for (i = 1; !(x & 1); i++) x = (long)((unsigned long)x >> 1); return i; }
int ffsll(long long x) { int i; if (!x) return 0; for (i = 1; !(x & 1); i++) x = (long long)((unsigned long long)x >> 1); return i; }

/* libgen */
char *basename(char *p) {
  size_t l;
  char *s;
  if (!p || !*p) return ".";
  l = strlen(p);
  while (l > 1 && p[l - 1] == '/') p[--l] = 0;
  if (l == 1 && p[0] == '/') return p;
  s = strrchr(p, '/');
  return s ? s + 1 : p;
}
char *dirname(char *p) {
  size_t l;
  if (!p || !*p) return ".";
  l = strlen(p);
  while (l > 1 && p[l - 1] == '/') l--;
  while (l > 0 && p[l - 1] != '/') l--;
  if (l == 0) return ".";
  while (l > 1 && p[l - 1] == '/') l--;
  p[l] = 0;
  return p;
}

/* stdlib */
static void swapb(char *a, char *b, size_t n) { while (n--) { char t = *a; *a++ = *b; *b++ = t; } }
void qsort_r(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *, void *), void *arg) {
  char *b = base;
  size_t gap, i, j;
  for (gap = n / 2; gap > 0; gap /= 2)
    for (i = gap; i < n; i++)
      for (j = i; j >= gap && cmp(b + (j - gap) * sz, b + j * sz, arg) > 0; j -= gap) swapb(b + (j - gap) * sz, b + j * sz, sz);
}
intmax_t imaxabs(intmax_t x) { return x < 0 ? -x : x; }
intmax_t strtoimax(const char *s, char **e, int b) { return strtoll(s, e, b); }
uintmax_t strtoumax(const char *s, char **e, int b) { return strtoull(s, e, b); }
char *realpath(const char *p, char *out) {
  char cwd[4096], *r = out ? out : malloc(4096), *w;
  const char *q;
  if (!r) return 0;
  if (p[0] == '/') { r[0] = 0; } else { if (!getcwd(cwd, sizeof cwd)) { if (!out) free(r); return 0; } strcpy(r, cwd); }
  w = r + strlen(r);
  q = p;
  while (*q) {
    const char *s;
    size_t l;
    while (*q == '/') q++;
    s = q; while (*q && *q != '/') q++;
    l = (size_t)(q - s);
    if (!l || (l == 1 && s[0] == '.')) continue;
    if (l == 2 && s[0] == '.' && s[1] == '.') { while (w > r && *--w != '/') ; *w = 0; continue; }
    *w++ = '/'; memcpy(w, s, l); w += l; *w = 0;
  }
  if (w == r) { *w++ = '/'; *w = 0; }
  if (access(r, 0) < 0) { if (!out) free(r); return 0; }
  return r;
}

/* math */
double nan(const char *s) { (void)s; return __builtin_nan(""); }
double exp2(double x) { return pow(2.0, x); }
static double erf_series(double x) { /* |x| < 2.5 */
  double sum = x, term = x, x2 = x * x;
  int n;
  for (n = 1; n < 100; n++) { term *= -x2 / n; sum += term / (2 * n + 1); if (fabs(term) < 1e-18 * fabs(sum)) break; }
  return 2.0 / sqrt(M_PI) * sum;
}
static double erfc_cf(double x) { /* x >= 2.5: continued fraction */
  double f = 0.0;
  int k;
  for (k = 60; k >= 1; k--) f = k / 2.0 / (x + f);
  return exp(-x * x) / sqrt(M_PI) / (x + f);
}
double erf(double x) {
  double a = fabs(x), r;
  if (isnan(x)) return x;
  if (a < 2.5) return erf_series(x);
  r = a > 6 ? 1.0 : 1.0 - erfc_cf(a);
  return x < 0 ? -r : r;
}
double erfc(double x) {
  if (isnan(x)) return x;
  if (x < 2.5) return 1.0 - erf(x);
  return x > 27 ? 0.0 : erfc_cf(x);
}
double lgamma(double x) {
  static const double c[9] = {0.99999999999980993, 676.5203681218851, -1259.1392167224028, 771.32342877765313,
    -176.61502916214059, 12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7};
  double a, t, s;
  int i;
  if (isnan(x)) return x;
  if (x < 0.5) { double sn = sin(M_PI * x); if (sn == 0) return HUGE_VAL; return log(M_PI / fabs(sn)) - lgamma(1 - x); }
  if (x == 1.0 || x == 2.0) return 0.0;
  x -= 1;
  a = c[0]; t = x + 7.5;
  for (i = 1; i < 9; i++) a += c[i] / (x + i);
  s = 0.5 * log(2 * M_PI) + (x + 0.5) * log(t) - t + log(a);
  return s;
}
double tgamma(double x) {
  if (isnan(x)) return x;
  if (x == floor(x)) {
    if (x <= 0) return x == 0 ? HUGE_VAL : __builtin_nan("");
    if (x <= 25) { double r = 1; double i; for (i = 2; i < x; i++) r *= i; return r; }
  }
  if (x < 0.5) return M_PI / (sin(M_PI * x) * tgamma(1 - x));
  return exp(lgamma(x));
}

/* long double math: evaluated in double precision */
long double sqrtl(long double x) { return sqrt(x); }
long double fabsl(long double x) { return fabs(x); }
long double floorl(long double x) { return floor(x); }
long double ceill(long double x) { return ceil(x); }
long double truncl(long double x) { return trunc(x); }
long double roundl(long double x) { return round(x); }
long double expl(long double x) { return exp(x); }
long double logl(long double x) { return log(x); }
long double log2l(long double x) { return log2(x); }
long double log10l(long double x) { return log10(x); }
long double sinl(long double x) { return sin(x); }
long double cosl(long double x) { return cos(x); }
long double tanl(long double x) { return tan(x); }
long double asinl(long double x) { return asin(x); }
long double acosl(long double x) { return acos(x); }
long double atanl(long double x) { return atan(x); }
long double sinhl(long double x) { return sinh(x); }
long double coshl(long double x) { return cosh(x); }
long double tanhl(long double x) { return tanh(x); }
long double cbrtl(long double x) { return cbrt(x); }
long double rintl(long double x) { return rint(x); }
long double nearbyintl(long double x) { return nearbyint(x); }
long double expm1l(long double x) { return expm1(x); }
long double log1pl(long double x) { return log1p(x); }
long double exp2l(long double x) { return exp2(x); }
long double erfl(long double x) { return erf(x); }
long double erfcl(long double x) { return erfc(x); }
long double lgammal(long double x) { return lgamma(x); }
long double tgammal(long double x) { return tgamma(x); }
long double powl(long double x, long double y) { return pow(x, y); }
long double atan2l(long double x, long double y) { return atan2(x, y); }
long double fmodl(long double x, long double y) { return fmod(x, y); }
long double hypotl(long double x, long double y) { return hypot(x, y); }
long double fmaxl(long double x, long double y) { return fmax(x, y); }
long double fminl(long double x, long double y) { return fmin(x, y); }
long double copysignl(long double x, long double y) { return copysign(x, y); }
long double remainderl(long double x, long double y) { return remainder(x, y); }
long double fdiml(long double x, long double y) { return fdim(x, y); }
long double ldexpl(long double x, int e) { return ldexp(x, e); }
long double frexpl(long double x, int *e) { return frexp(x, e); }
long double modfl(long double x, long double *ip) { double i; double f = modf(x, &i); *ip = i; return f; }
long long llroundl(long double x) { return (long long)round(x); }
long lroundl(long double x) { return (long)round(x); }
long double strtold(const char *s, char **e) { return strtod(s, e); }
