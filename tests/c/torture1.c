#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <setjmp.h>
#include <ctype.h>

typedef struct Node { int key; struct Node *l, *r; } Node;
static Node *ins(Node *t, int k) {
  if (!t) { t = calloc(1, sizeof *t); t->key = k; return t; }
  if (k < t->key) t->l = ins(t->l, k); else t->r = ins(t->r, k);
  return t;
}
static int height(Node *t) { int a, b; if (!t) return 0; a = height(t->l); b = height(t->r); return 1 + (a > b ? a : b); }
static void inorder(Node *t, int *out, int *n) { if (!t) return; inorder(t->l, out, n); out[(*n)++] = t->key; inorder(t->r, out, n); }

static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }

enum Color { RED, GREEN = 5, BLUE };
union U { uint32_t u; float f; unsigned char b[4]; };
struct Bits { unsigned a : 3, b : 5; int c : 7; unsigned long long d : 40; };

static unsigned long hash(const char *s) { unsigned long h = 5381; int c; while ((c = (unsigned char)*s++)) h = h * 33 + c; return h; }

static jmp_buf jb;
static void thrower(int n) { if (n == 0) longjmp(jb, 42); thrower(n - 1); }

static int sw(int x) {
  int r = 0;
  switch (x) {
    case 0: r += 1;
    case 1: r += 10; break;
    case 2: case 3: r += 100; break;
    case 10 ... 20: r += 1000; break;
    default: r = -1;
  }
  return r;
}
static double poly(double x, const double *c, int n) { double r = 0; while (n--) r = r * x + c[n]; return r; }
static int (*ops[3])(int, int);
static int add(int a, int b) { return a + b; }
static int mul(int a, int b) { return a * b; }
static int sub_(int a, int b) { return a - b; }

int main(void) {
  Node *t = NULL;
  int keys[] = {50, 30, 70, 20, 40, 60, 80, 35, 45, 65}, i, n = 0, out[32];
  for (i = 0; i < 10; i++) t = ins(t, keys[i]);
  inorder(t, out, &n);
  for (i = 0; i < n; i++) printf("%d ", out[i]);
  printf("| h=%d\n", height(t));
  qsort(keys, 10, sizeof keys[0], cmp_int);
  for (i = 0; i < 10; i++) printf("%d ", keys[i]);
  printf("\n%d %d %d\n", RED, GREEN, BLUE);
  { union U u; u.f = 1.5f; printf("%08x %u\n", u.u, u.b[3]); }
  { struct Bits b = {5, 17, -3, 0x123456789ull}; printf("%u %u %d %llx %zu\n", b.a, b.b, b.c, (unsigned long long)b.d, sizeof b); }
  printf("%lu\n", hash("hello world") % 1000003);
  if (setjmp(jb) == 0) thrower(5); else printf("caught\n");
  printf("%d %d %d %d %d %d\n", sw(0), sw(1), sw(3), sw(15), sw(99), sw(2));
  { double c[] = {1, 2, 3, 4}; printf("%.4f %.4f\n", poly(1.5, c, 4), sqrt(poly(2.0, c, 4))); }
  ops[0] = add; ops[1] = mul; ops[2] = sub_;
  for (i = 0; i < 3; i++) printf("%d ", ops[i](7, 3));
  printf("\n");
  { char buf[64]; const char *s = "The Quick Brown Fox"; int j; for (j = 0; s[j]; j++) buf[j] = isupper((unsigned char)s[j]) ? tolower((unsigned char)s[j]) : toupper((unsigned char)s[j]); buf[j] = 0; printf("%s %zu\n", buf, strlen(buf)); }
  { long long x = 1; int k; for (k = 0; k < 62; k++) x *= 2; printf("%lld %llu %d\n", x, (unsigned long long)x * 3, (int)(x >> 40)); }
  { float f = 3.14159f; double d = f; printf("%.6f %.6f %d %d\n", f, d, (int)f, (int)(d * 100)); }
  { unsigned char c = 250; c += 10; signed char s = 127; s++; printf("%d %d %d\n", c, s, -7 / 2 + (-7 % 3)); }
  { int a[3][4], r, c2, sum = 0; for (r = 0; r < 3; r++) for (c2 = 0; c2 < 4; c2++) a[r][c2] = r * c2; for (r = 0; r < 3; r++) for (c2 = 0; c2 < 4; c2++) sum += a[r][c2]; printf("%d %zu\n", sum, sizeof a); }
  return 0;
}
