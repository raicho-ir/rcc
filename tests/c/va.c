#include <stdio.h>
#include <stdarg.h>
static int sum(int n, ...) {
  va_list ap; int s = 0, i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, int);
  va_end(ap);
  return s;
}
static double dsum(int n, ...) {
  va_list ap; double s = 0; int i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, double);
  va_end(ap);
  return s;
}
static void mix(const char *fmt, ...) {
  va_list ap, ap2; char buf[200];
  va_start(ap, fmt);
  va_copy(ap2, ap);
  vsnprintf(buf, sizeof buf, fmt, ap);
  printf("%s|", buf);
  vsnprintf(buf, sizeof buf, fmt, ap2);
  printf("%s\n", buf);
  va_end(ap); va_end(ap2);
}
static long lsum(long a, long b, long c, long d, long e, long f, long g, long h, int n, ...) {
  va_list ap; long s = a+b+c+d+e+f+g+h; int i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, long);
  va_end(ap);
  return s;
}
int main(void) {
  printf("%d\n", sum(3, 1, 2, 3));
  printf("%d\n", sum(12, 1,2,3,4,5,6,7,8,9,10,11,12));
  printf("%g\n", dsum(10, 1.0,2.0,3.0,4.0,5.0,6.0,7.0,8.0,9.0,10.5));
  mix("%d %s %.2f %c %ld", 42, "hi", 3.14159, 'x', 123456789012L);
  printf("%ld\n", lsum(1,2,3,4,5,6,7,8, 4, 10L,20L,30L,40L));
  return 0;
}
