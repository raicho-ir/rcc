#include <stdio.h>
#include <stdarg.h>
int add(a, b) int a; long b; { return a + (int)b; }
double mul(x, y) double x, y; { return x * y; }
struct P { long a, b; };
struct S { double d; int i; };
static long sumP(int n, ...) { va_list ap; va_start(ap, n); long s = 0; while (n--) { struct P p = va_arg(ap, struct P); s += p.a * 10 + p.b; } va_end(ap); return s; }
static double sumS(int n, ...) { va_list ap; va_start(ap, n); double s = 0; while (n--) { struct S p = va_arg(ap, struct S); s += p.d + p.i; } va_end(ap); return s; }
#line 100 "fake.c"
int main(void) {
  struct P p1 = {1,2}, p2 = {3,4}; struct S s1 = {1.5, 2}, s2 = {2.5, 3};
  printf("%d %g\n", add(2, 3L), mul(1.5, 2.0));
  printf("%ld %g\n", sumP(2, p1, p2), sumS(2, s1, s2));
  printf("%d %s\n", __LINE__, __FILE__);
  return 0; }
