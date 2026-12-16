#include <stdio.h>
#include <ctype.h>
#include <string.h>
static int sw(int k) { switch (k) { case -1: return 10; case -128: return 11; case 3: return 12; default: return 0; } }
static int sw2(signed char k) { switch (k) { case -1: return 20; case -128: return 21; default: return 0; } }
static int ce(int x) { return __builtin_constant_p(x) ? 1 : 2; }
extern int my_puts(const char *) __asm__("" "puts");
int main(void) {
  char s[] = "aBc";
  int i, n = 0;
  for (i = 0; s[i]; i++) n += tolower((unsigned char)s[i]) + toupper((unsigned char)s[i]);
  printf("%d %d %d %d %d %d\n", n, sw(-1), sw(-128), sw(3), sw2(-1), sw2(-128));
  printf("%d %d\n", ce(4), __builtin_constant_p(3));
  my_puts("asm label ok");
  return 0;
}
