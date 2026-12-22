#include <stdio.h>
#include <setjmp.h>
static jmp_buf jb;
static void f(int n) { if (n == 0) longjmp(jb, 7); f(n - 1); }
int main(void) { int r = setjmp(jb); if (r == 0) { puts("first"); f(5); } printf("back %d\n", r); return 0; }
