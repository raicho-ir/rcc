#include <stdio.h>
#include <complex.h>
static double complex z = 1.0 + 2.0 * I;
static float complex arr[2] = { 3, I * 2 };
static const double complex k = -(1 + I) * (2 - I) / 2;
static unsigned __int128 big = 123456789ULL;
static __int128 neg = -7;
int main(void) {
  printf("%g %g %g %g %g %g\n", creal(z), cimag(z), crealf(arr[1]), cimagf(arr[1]), creal(k), cimag(k));
  printf("%llu %lld %lld\n", (unsigned long long)big, (long long)neg, (long long)(neg >> 64));
  double complex w = z * k + (3 + 4*I); printf("%g %g\n", creal(w), cimag(w));
  return 0;
}
