#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdarg.h>
long double sq(long double x) { return x * x; }
long double mix(int a, long double x, double y, long double z, int b) { return a + x * y - z + b; }
static double vs(int n, ...) { va_list ap; va_start(ap, n); double s = 0; while (n--) s += (double)va_arg(ap, long double); va_end(ap); return s; }
int main(void) {
  long double a = 2.5L, b;
  printf("%Lf %Lg %.3Le\n", a, a * 3, a);
  printf("%g %g\n", (double)sq(1.5L), (double)mix(1, 2.0L, 3.0, 4.0L, 5));
  printf("%g\n", vs(3, 1.0L, 2.5L, 3.25L));
  sscanf("7.75 8.5", "%Lf %lf", &b, &(double){0}); printf("%Lf\n", b);
  printf("%Lf %Lf\n", sqrtl(2.0L), powl(2.0L, 10.0L));
  printf("%Lf\n", strtold("1.25", NULL));
  { long double arr[3] = {1.0L, 2.0L, 3.0L}; long double *p = arr + 2; printf("%Lf %d\n", *p - arr[0], (int)(p - arr)); }
  return 0; }
