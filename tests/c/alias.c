#include <stdio.h>
int orig(int x) { return x + 1; }
int alias_fn(int) __attribute__((alias("orig")));
int counter = 7;
extern int counter2 __attribute__((alias("counter")));
void vf(const char *f, ...) { printf("%s\n", f); }
void vf_alias(const char *, ...) __attribute__((alias("vf")));
static int sorig(void) { return 5; }
static int salias(void) __attribute__((alias("sorig")));
int main(void) {
  counter2++;
  printf("%d %d %d %d\n", alias_fn(1), counter, counter2, salias());
  vf_alias("va");
  printf("%d\n", (void *)alias_fn == (void *)orig);
  return 0;
}
