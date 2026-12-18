#include <stdio.h>
extern void maybe_hook(int) __attribute__((weak));
extern int maybe_var __attribute__((weak));
int main(void) {
  printf("%d %d\n", maybe_hook != 0, &maybe_var != 0);
  if (maybe_hook) maybe_hook(1);
  _Pragma("GCC diagnostic ignored \"-Wunused\"")
  __asm__ __volatile__("" ::: "memory");
  return 0;
}
