#include <stdio.h>
#include <complex.h>
#include <math.h>
double complex f(double complex a, double complex b) { return a * b + a / b - b; }
float complex g(float complex a) { return -a + 2.0f; }
int main(void) {
  double complex z = 1.0 + 2.0 * I, w = 3.0 - 1.0 * I;
  double complex r = f(z, w);
  printf("%g %g\n", creal(r), cimag(r));
  float complex q = g(1.0f + 1.0f * I);
  printf("%g %g\n", crealf(q), cimagf(q));
  printf("%g %g\n", cabs(3.0 + 4.0 * I), carg(I));
  z += w; z *= 2.0; z = conj(z);
  printf("%g %g %d %d\n", creal(z), cimag(z), z == z, z != w);
  double complex c = csqrt(-4.0);
  printf("%g %g\n", creal(c), cimag(c));
  double x = z; (void)x;
  return 0;
}
