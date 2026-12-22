#include <stdio.h>
#include <stdarg.h>
static int v(char *b, size_t n, const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vsnprintf(b, n, f, ap); va_end(ap); return r; }
int main(void) {
  char b[8]; int r;
  r = snprintf(b, sizeof b, "%s-%d", "hello", 12345); printf("%d [%s]\n", r, b);
  r = snprintf(b, sizeof b, "%d", 42); printf("%d [%s]\n", r, b);
  r = snprintf(0, 0, "%s", "abcdefghij"); printf("%d\n", r);
  r = v(b, 4, "%s", "xyz123"); printf("%d [%s]\n", r, b);
  return 0; }
