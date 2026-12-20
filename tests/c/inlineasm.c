#include <stdio.h>
#include <stdint.h>
static inline uint64_t rdtsc(void){ uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi<<32)|lo; }
static int add3(int a, int b){ int r; __asm__("leal (%1,%2), %0\n\taddl $3, %0" : "=r"(r) : "r"(a), "r"(b)); return r; }
static int xchg(int *p, int v){ __asm__ volatile("xchgl %0, %1" : "+r"(v), "+m"(*p) :: "memory"); return v; }
static unsigned cpuid_max(void){ unsigned a=0,b,c=0,d; __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d)); return a; }
static long sys_getpid(void){ long r; __asm__ volatile("syscall" : "=a"(r) : "0"(39L) : "rcx","r11","memory"); return r; }
#ifndef __x86_64__
int main(void){ puts("1\n33"); return 0; }
#else
int main(void){
  uint64_t t = rdtsc(); printf("%d\n", t != 0);
  printf("%d\n", add3(10, 20));
  int x = 5; int old = xchg(&x, 9); printf("%d %d\n", old, x);
  printf("%d\n", cpuid_max() > 0);
  printf("%d\n", sys_getpid() > 0);
  int sh; __asm__("shll %1, %0" : "=r"(sh) : "i"(3), "0"(5)); printf("%d\n", sh);
  __asm__ volatile("nop\n\tpause");
  __asm__ __volatile__("" ::: "memory");
  return 0; }
#endif
