#include <stdio.h>
#include <complex.h>
typedef struct { double complex z; int k; } W;
static double complex id(double complex a){ return a; }
int main(void) {
  double complex z = 3 + 4*I;
  __real__ z = 10;
  printf("%g %g\n", __real__ z, __imag__ z);
  float complex f = 1.5f;
  W w = { z, 2 };
  w.z += 1;
  printf("%g %g %d %zu %zu\n", creal(w.z), cimag(w.z), w.k, sizeof(f), sizeof(w));
  double complex arr[3] = { 1, I, 2+I };
  double s = 0; for (int i = 0; i < 3; i++) s += cabs(arr[i]);
  printf("%.4f\n", s);
  double complex d = id(~z) / (1.0 + I);
  printf("%.4f %.4f\n", creal(d), cimag(d));
  float complex g = (float complex)z; printf("%g\n", crealf(g));
  printf("%d\n", z ? 1 : 0);
  return 0;
}
