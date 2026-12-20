#include <stdio.h>
#include <complex.h>
int main(void){ double complex z = 1+2*I; double d = (double)z; int b = (_Bool)z; printf("%g %d\n", d, b); return 0; }
