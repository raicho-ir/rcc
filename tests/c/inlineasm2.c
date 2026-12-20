#include <stdio.h>
#ifndef __x86_64__
int main(void){ return 0; }
#else
int main(void){
  int n = 5, r = 0;
  __asm__ volatile("1: addl %1, %0\n\tdecl %1\n\tjnz 1b" : "+r"(r), "+r"(n) :: "cc");
  int a = 3, b = 4, c;
  __asm__("movl %1, %0\n\tcmpl %2, %0\n\tjge 2f\n\tmovl %2, %0\n2:" : "=&r"(c) : "r"(a), "r"(b));
  char buf[8] = "abcdefg"; char out[8] = {0}; void *d = out, *s = buf; long cnt = 7;
  __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(cnt) :: "memory");
  printf("%d %d %s\n", r, c, out);
  return 0; }
#endif
