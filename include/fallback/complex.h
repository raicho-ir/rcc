#ifndef _RCC_COMPLEX_H
#define _RCC_COMPLEX_H
#include <math.h>
#define complex _Complex
#define _Complex_I (1.0fi)
#define I _Complex_I
#define creal(z) ((double)__real__(z))
#define cimag(z) ((double)__imag__(z))
#define crealf(z) ((float)__real__(z))
#define cimagf(z) ((float)__imag__(z))
#define conj(z) ((double _Complex)(creal(z) - cimag(z) * I))
#define conjf(z) ((float _Complex)(crealf(z) - cimagf(z) * I))
#define cabs(z) hypot(creal(z), cimag(z))
#define cabsf(z) ((float)hypot(crealf(z), cimagf(z)))
#define carg(z) atan2(cimag(z), creal(z))
#endif
