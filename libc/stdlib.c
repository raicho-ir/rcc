#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>

int abs(int a) { return a < 0 ? -a : a; }
long labs(long a) { return a < 0 ? -a : a; }
long long llabs(long long a) { return a < 0 ? -a : a; }
div_t div(int a, int b) { div_t r; r.quot = a / b; r.rem = a % b; return r; }
ldiv_t ldiv(long a, long b) { ldiv_t r; r.quot = a / b; r.rem = a % b; return r; }

static unsigned long long conv(const char *s, char **end, int base, int *neg, int *ovf, int *any) {
  unsigned long long v = 0;
  const char *p = s;
  *neg = 0; *ovf = 0; *any = 0;
  while (isspace((unsigned char)*p)) p++;
  if (*p == '-') { *neg = 1; p++; } else if (*p == '+') p++;
  if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2])) { p += 2; base = 16; }
  else if (base == 0 && p[0] == '0') base = 8;
  else if (base == 0) base = 10;
  for (;; p++) {
    int d;
    if (isdigit((unsigned char)*p)) d = *p - '0';
    else if (isalpha((unsigned char)*p)) d = tolower((unsigned char)*p) - 'a' + 10;
    else break;
    if (d >= base) break;
    *any = 1;
    if (v > (~0ull - (unsigned)d) / (unsigned)base) *ovf = 1;
    v = v * (unsigned)base + (unsigned)d;
  }
  if (end) *end = (char *)(*any ? p : s);
  return v;
}
unsigned long long strtoull(const char *s, char **e, int b) {
  int neg, ovf, any;
  unsigned long long v = conv(s, e, b, &neg, &ovf, &any);
  if (ovf) { errno = ERANGE; return ~0ull; }
  return neg ? -v : v;
}
long long strtoll(const char *s, char **e, int b) {
  int neg, ovf, any;
  unsigned long long v = conv(s, e, b, &neg, &ovf, &any);
  if (ovf || (!neg && v > (unsigned long long)LLONG_MAX) || (neg && v > (unsigned long long)LLONG_MAX + 1)) { errno = ERANGE; return neg ? LLONG_MIN : LLONG_MAX; }
  return neg ? (long long)(0 - v) : (long long)v;
}
long strtol(const char *s, char **e, int b) { return (long)strtoll(s, e, b); }
unsigned long strtoul(const char *s, char **e, int b) { return (unsigned long)strtoull(s, e, b); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
long long atoll(const char *s) { return strtoll(s, 0, 10); }

static unsigned long long rnd = 1;
int rand(void) { rnd = rnd * 6364136223846793005ull + 1442695040888963407ull; return (int)(rnd >> 33); }
void srand(unsigned s) { rnd = s; }

static void swap(char *a, char *b, size_t n) { while (n--) { char t = *a; *a++ = *b; *b++ = t; } }
static void qs(char *base, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
  while (n > 1) {
    size_t i, j;
    char *piv;
    if (n < 8) { /* insertion sort */
      for (i = 1; i < n; i++) for (j = i; j > 0 && cmp(base + (j - 1) * sz, base + j * sz) > 0; j--) swap(base + (j - 1) * sz, base + j * sz, sz);
      return;
    }
    swap(base, base + (n / 2) * sz, sz);
    piv = base;
    i = 1; j = n - 1;
    for (;;) {
      while (i <= j && cmp(base + i * sz, piv) < 0) i++;
      while (i <= j && cmp(base + j * sz, piv) > 0) j--;
      if (i >= j) break;
      swap(base + i * sz, base + j * sz, sz);
      i++; j--;
    }
    swap(base, base + j * sz, sz);
    if (j < n - j - 1) { qs(base, j, sz, cmp); base += (j + 1) * sz; n -= j + 1; }
    else { qs(base + (j + 1) * sz, n - j - 1, sz, cmp); n = j; }
  }
}
void qsort(void *b, size_t n, size_t sz, int (*cmp)(const void *, const void *)) { qs(b, n, sz, cmp); }
void *bsearch(const void *k, const void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
  size_t lo = 0, hi = n;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    const char *p = (const char *)base + mid * sz;
    int c = cmp(k, p);
    if (!c) return (void *)p;
    if (c < 0) hi = mid; else lo = mid + 1;
  }
  return 0;
}

extern char **environ;
static int env_owned;
static void env_copy(void) {
  size_t n = 0, i;
  char **ne;
  if (env_owned) return;
  while (environ && environ[n]) n++;
  ne = malloc((n + 2) * sizeof *ne);
  for (i = 0; i < n; i++) ne[i] = environ[i];
  ne[n] = 0;
  environ = ne; env_owned = 1;
}
int setenv(const char *k, const char *v, int ow) {
  size_t kl = strlen(k), n = 0, i;
  char *e;
  if (!kl || strchr(k, '=')) { errno = EINVAL; return -1; }
  env_copy();
  e = malloc(kl + strlen(v) + 2);
  memcpy(e, k, kl); e[kl] = '='; strcpy(e + kl + 1, v);
  for (i = 0; environ[i]; i++) if (!strncmp(environ[i], k, kl) && environ[i][kl] == '=') { if (ow) environ[i] = e; return 0; }
  n = i;
  environ = realloc(environ, (n + 2) * sizeof *environ);
  environ[n] = e; environ[n + 1] = 0;
  return 0;
}
int putenv(char *s) { char *eq = strchr(s, '='); char k[256]; if (!eq || eq - s > 255) return -1; memcpy(k, s, (size_t)(eq - s)); k[eq - s] = 0; return setenv(k, eq + 1, 1); }
int unsetenv(const char *k) {
  size_t kl = strlen(k), i, j = 0;
  env_copy();
  for (i = 0; environ[i]; i++) if (!(!strncmp(environ[i], k, kl) && environ[i][kl] == '=')) environ[j++] = environ[i];
  environ[j] = 0;
  return 0;
}
