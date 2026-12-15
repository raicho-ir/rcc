#include <stdio.h>
#include <string.h>
#include <alloca.h>
static int fill(int n) {
  int a[n];
  int i, s = 0;
  for (i = 0; i < n; i++) a[i] = i * 3;
  for (i = 0; i < n; i++) s += a[i];
  return s + (int)(sizeof a / sizeof a[0]);
}
static int loop(int n) {
  int t = 0, k;
  for (k = 1; k <= n; k++) {
    char buf[k * 100];
    memset(buf, k, sizeof buf);
    t += buf[k * 100 - 1] + (int)sizeof buf;
  }
  return t;
}
static int al(int n) {
  char *p = alloca(n);
  int i, s = 0;
  for (i = 0; i < n; i++) p[i] = (char)i;
  for (i = 0; i < n; i++) s += p[i];
  return s;
}
int main(void) {
  printf("%d %d %d\n", fill(10), fill(100), loop(2000));
  printf("%d\n", al(50));
  return 0;
}
