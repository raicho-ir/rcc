#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <float.h>

#define MAX(a, b) ({ __typeof__(a) _a = (a), _b = (b); _a > _b ? _a : _b; })
#define KIND(x) _Generic((x), int: "int", long: "long", double: "double", char *: "str", default: "other")
#define STR(x) #x
#define CAT(a, b) a##b

typedef struct { int x, y; } Pt;
typedef struct { Pt tl, br; const char *name; int tags[3]; } Rect;
static Rect mk(int a, int b, int c, int d, const char *n) { return (Rect){ .tl = {a, b}, .br = {c, d}, .name = n, .tags = {1, 2, [2] = 9} }; }
static int area(Rect r) { return (r.br.x - r.tl.x) * (r.br.y - r.tl.y); }
static Pt (*pickfn(int w))(Pt) ;
static Pt dbl(Pt p) { return (Pt){p.x * 2, p.y * 2}; }
static Pt neg(Pt p) { return (Pt){-p.x, -p.y}; }
static Pt (*pickfn(int w))(Pt) { return w ? dbl : neg; }

static char *fmt(const char *f, ...) {
  static char buf[256];
  va_list ap;
  va_start(ap, f);
  vsnprintf(buf, sizeof buf, f, ap);
  va_end(ap);
  return buf;
}
static int counter(void) { static int c; return ++c; }
static uint64_t fib(int n) { return n < 2 ? (uint64_t)n : fib(n - 1) + fib(n - 2); }
static int collatz(unsigned long n) { int s = 0; while (n != 1) { n = (n & 1) ? 3 * n + 1 : n / 2; s++; } return s; }
struct Flex { int n; char data[]; };

int main(void) {
  Rect r = mk(1, 2, 11, 7, "box");
  printf("%d %s %d %d %d\n", area(r), r.name, r.tags[0], r.tags[1], r.tags[2]);
  Pt p = pickfn(1)((Pt){3, 4}), q = pickfn(0)(p);
  printf("%d %d %d %d\n", p.x, p.y, q.x, q.y);
  printf("%d %s %s %s %s\n", MAX(3, 9), KIND(1), KIND(1L), KIND(2.0), KIND("s"));
  printf("%s %d\n", STR(a + b), CAT(12, 34));
  printf("%s\n", fmt("%d-%s-%5.2f-%c-%lld", 7, "xyz", 2.71828, 'q', 1234567890123LL));
  { int c1 = counter(), c2 = counter(), c3 = counter(); printf("%d %d %d\n", c1, c2, c3); }
  printf("%llu %d\n", (unsigned long long)fib(30), collatz(27));
  { struct Flex *f = malloc(sizeof *f + 8); f->n = 8; memcpy(f->data, "abcdefg", 8); printf("%zu %s\n", sizeof *f, f->data); free(f); }
  { int i = 0, s = 0; loop: s += i; if (++i < 10) goto loop; printf("%d\n", s); }
  { char *s = strdup("a,b,,c"); char *t; int n = 0; for (t = strtok(s, ","); t; t = strtok(NULL, ",")) n++; printf("%d\n", n); free(s); }
  { printf("%d %u %ld %lu %d\n", INT_MIN, UINT_MAX, LONG_MIN, ULONG_MAX, CHAR_BIT); printf("%.3e %.3e %d\n", DBL_MAX, DBL_EPSILON, FLT_DIG); }
  { bool b = 5 > 3; int x = b + true; unsigned u = -1; printf("%d %d %u %d\n", b, x, u >> 28, (int)(u > 0)); }
  { int a = 7, b = 2; double d = (double)a / b; printf("%.2f %d %d %d %d\n", d, a / b, a % b, a << b, a >> 1); }
  { const char *names[] = {"zero", "one", "two"}; int i; for (i = 0; i < 3; i++) printf("%s%c", names[i], i < 2 ? ',' : '\n'); }
  { int8_t i8 = -128; uint16_t u16 = 65535; int64_t i64 = INT64_MIN; printf("%d %u %lld %d\n", i8, u16, (long long)i64, (int8_t)(i8 - 1)); }
  { long double ld = 1.5L; printf("%.2f %zu\n", (double)(ld * 2), sizeof(char[3][5])); }
  { volatile int v = 3; int z = v ? (v > 2 ? 100 : 200) : 300; printf("%d\n", z); }
  { unsigned x = 0xdeadbeef; printf("%x %x %x %d\n", x >> 16, x & 0xffff, (x << 8) | (x >> 24), __builtin_popcount(x)); }
  return 0;
}
