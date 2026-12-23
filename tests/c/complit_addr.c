#include <stdio.h>
struct P { int a, b; };
int main(void) { double *p = &(double){1.5}; int *q = &(int){7}; struct P *s = &(struct P){3, 4}; int *r = (int[]){1,2,3};
 printf("%g %d %d %d %d\n", *p, *q, s->a + s->b, r[2], (&(struct P){5,6})->b); return 0; }
