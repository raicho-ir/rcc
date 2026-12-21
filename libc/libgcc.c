/* compiler support routines that rcc emits calls to (128-bit integers, complex division) */
#include <stdint.h>
#include <math.h>
typedef struct { uint64_t lo, hi; } u128;

static u128 mk(uint64_t lo, uint64_t hi) { u128 r; r.lo = lo; r.hi = hi; return r; }
static u128 mul64(uint64_t a, uint64_t b) {
  uint64_t a0 = a & 0xffffffffu, a1 = a >> 32, b0 = b & 0xffffffffu, b1 = b >> 32;
  uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
  uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffu) + (p10 & 0xffffffffu);
  return mk((p00 & 0xffffffffu) | (mid << 32), p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32));
}
u128 __multi3(u128 a, u128 b) {
  u128 r = mul64(a.lo, b.lo);
  r.hi += a.lo * b.hi + a.hi * b.lo;
  return r;
}
u128 __ashlti3(u128 a, int n) {
  n &= 127;
  if (!n) return a;
  if (n >= 64) return mk(0, a.lo << (n - 64));
  return mk(a.lo << n, (a.hi << n) | (a.lo >> (64 - n)));
}
u128 __lshrti3(u128 a, int n) {
  n &= 127;
  if (!n) return a;
  if (n >= 64) return mk(a.hi >> (n - 64), 0);
  return mk((a.lo >> n) | (a.hi << (64 - n)), a.hi >> n);
}
u128 __ashrti3(u128 a, int n) {
  int64_t h = (int64_t)a.hi;
  n &= 127;
  if (!n) return a;
  if (n >= 64) return mk((uint64_t)(h >> (n - 64)), (uint64_t)(h >> 63));
  return mk((a.lo >> n) | (a.hi << (64 - n)), (uint64_t)(h >> n));
}
static int ge(u128 a, u128 b) { return a.hi != b.hi ? a.hi > b.hi : a.lo >= b.lo; }
static u128 sub(u128 a, u128 b) { u128 r; r.lo = a.lo - b.lo; r.hi = a.hi - b.hi - (a.lo < b.lo); return r; }
static u128 udivmod(u128 n, u128 d, u128 *rem) {
  u128 q = mk(0, 0), r = mk(0, 0);
  int i;
  for (i = 127; i >= 0; i--) {
    r = __ashlti3(r, 1);
    r.lo |= i >= 64 ? (n.hi >> (i - 64)) & 1 : (n.lo >> i) & 1;
    if (ge(r, d)) { r = sub(r, d); if (i >= 64) q.hi |= 1ull << (i - 64); else q.lo |= 1ull << i; }
  }
  if (rem) *rem = r;
  return q;
}
u128 __udivti3(u128 a, u128 b) { return udivmod(a, b, 0); }
u128 __umodti3(u128 a, u128 b) { u128 r; udivmod(a, b, &r); return r; }
static u128 neg(u128 a) { u128 r; r.lo = ~a.lo + 1; r.hi = ~a.hi + (r.lo == 0); return r; }
u128 __divti3(u128 a, u128 b) {
  int na = (int64_t)a.hi < 0, nb = (int64_t)b.hi < 0;
  u128 q = udivmod(na ? neg(a) : a, nb ? neg(b) : b, 0);
  return na != nb ? neg(q) : q;
}
u128 __modti3(u128 a, u128 b) {
  int na = (int64_t)a.hi < 0, nb = (int64_t)b.hi < 0;
  u128 r;
  udivmod(na ? neg(a) : a, nb ? neg(b) : b, &r);
  return na ? neg(r) : r;
}
u128 __fixunsdfti(double d) {
  if (d < 1.0) return mk(0, 0);
  if (d >= 340282366920938463463374607431768211456.0) return mk(~0ull, ~0ull);
  { int e; double m = frexp(d, &e); /* d = m * 2^e, m in [0.5,1) */
    uint64_t mant = (uint64_t)ldexp(m, 53);
    u128 r = mk(mant, 0);
    e -= 53;
    return e >= 0 ? __ashlti3(r, e) : __lshrti3(r, -e); }
}
u128 __fixdfti(double d) { return d < 0 ? neg(__fixunsdfti(-d)) : __fixunsdfti(d); }
double __floatuntidf(u128 a) { return ldexp((double)a.hi, 64) + (double)a.lo; }
double __floattidf(u128 a) { return (int64_t)a.hi < 0 ? -__floatuntidf(neg(a)) : __floatuntidf(a); }

typedef struct { double re, im; } dc;
typedef struct { float re, im; } fc;
dc __divdc3(double a, double b, double c, double d) {
  dc r;
  double den, t;
  if (fabs(c) >= fabs(d)) { t = d / c; den = c + d * t; r.re = (a + b * t) / den; r.im = (b - a * t) / den; }
  else { t = c / d; den = c * t + d; r.re = (a * t + b) / den; r.im = (b * t - a) / den; }
  return r;
}
fc __divsc3(float a, float b, float c, float d) {
  dc q = __divdc3(a, b, c, d);
  fc r; r.re = (float)q.re; r.im = (float)q.im;
  return r;
}
