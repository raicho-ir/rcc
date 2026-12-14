#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SQ(x) ((x) * (x))
#define STR(x) #x
#define CAT(a, b) a##b
#define LOG(fmt, ...) printf("[log] " fmt "\n", __VA_ARGS__)
#define MAXOF(a, b) ({ int _a = (a), _b = (b); _a > _b ? _a : _b; })

typedef int (*cmp_fn)(const void *, const void *);
static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }
static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

struct Shape { int kind; union { struct { double w, h; }; struct { double r; }; }; };
static double area(const struct Shape *s) { return s->kind ? 3.14159 * s->r * s->r : s->w * s->h; }

struct Flex { int n; int data[]; };

static void hanoi(int n, int a, int b, int c, int *moves) { if (!n) return; hanoi(n - 1, a, c, b, moves); (*moves)++; hanoi(n - 1, c, b, a, moves); }
static int gcd(int a, int b) { return b ? gcd(b, a % b) : a; }
static unsigned popcnt(unsigned long v) { unsigned c = 0; while (v) { c += v & 1; v >>= 1; } return c; }

int main(void) {
  int arr[] = { 5, 2, 9, 1, 7, 3, 8 };
  int n = sizeof arr / sizeof arr[0];
  qsort(arr, n, sizeof(int), cmp_int);
  for (int i = 0; i < n; i++) printf("%d ", arr[i]);
  printf("\n");
  char *words[] = { "pear", "apple", "fig", "banana" };
  qsort(words, 4, sizeof(char *), cmp_str);
  for (int i = 0; i < 4; i++) printf("%s ", words[i]);
  printf("\n");
  struct Shape s1 = { .kind = 0, .w = 3, .h = 4 }, s2 = { .kind = 1, .r = 2 };
  printf("areas %.2f %.2f\n", area(&s1), area(&s2));
  struct Flex *fl = malloc(sizeof *fl + 5 * sizeof(int));
  fl->n = 5;
  for (int i = 0; i < 5; i++) fl->data[i] = i * 3;
  printf("flex %d %d\n", fl->n, fl->data[4]);
  free(fl);
  int moves = 0;
  hanoi(10, 1, 2, 3, &moves);
  printf("hanoi %d gcd %d pop %u\n", moves, gcd(48, 18), popcnt(0xf0f0f0f0f0f0UL));
  printf("sq %d str %s cat %d\n", SQ(1 + 2), STR(hello world), CAT(1, 2) + 1);
  LOG("%d-%s", 42, "x");
  printf("max %d\n", MAXOF(3, 9));
  /* sieve */
  char sieve[100];
  memset(sieve, 1, sizeof sieve);
  int primes = 0;
  for (int i = 2; i < 100; i++) if (sieve[i]) { primes++; for (int j = i * i; j < 100; j += i) sieve[j] = 0; }
  printf("primes %d\n", primes);
  /* matrix */
  double A[3][3] = { {1, 2, 3}, {4, 5, 6}, {7, 8, 9} }, C[3][3];
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { C[i][j] = 0; for (int k = 0; k < 3; k++) C[i][j] += A[i][k] * A[k][j]; }
  printf("C %.0f %.0f %.0f\n", C[0][0], C[1][1], C[2][2]);
  printf("math %.4f %.4f %.4f\n", sqrt(2.0), sin(1.0), pow(2, 10));
  /* switch with fallthrough */
  int total = 0;
  for (int i = 0; i < 6; i++) {
    switch (i) { case 0: total += 1; case 1: total += 10; break; case 2: case 3: total += 100; break; default: total += 1000; }
  }
  printf("total %d\n", total);
  int k = 0;
  do { k += 3; } while (k < 10);
  printf("k %d %d\n", k, k > 5 ? k > 11 ? 2 : 1 : 0);
  int *p = &arr[1], *q = &arr[5];
  printf("pd %ld %d %d\n", (long)(q - p), *(p + 2), p[3]);
  const char *s = "pointer walk";
  int vowels = 0;
  for (; *s; s++) if (strchr("aeiou", *s)) vowels++;
  printf("vowels %d\n", vowels);
  printf("gen %d %d\n", _Generic(1.5, int: 1, double: 2, default: 3), _Generic('a', char: 10, int: 20));
  _Static_assert(sizeof(int) == 4, "int size");
  int ia[4] = { [2] = 7, [0] = 1 };
  printf("ia %d %d %d %d\n", ia[0], ia[1], ia[2], ia[3]);
  int *cl = (int[]){ 4, 5, 6 };
  printf("cl %d\n", cl[0] + cl[1] + cl[2]);
  long l = -1; unsigned int ui = 3000000000u;
  printf("conv %ld %lu %d %f\n", (long)ui, (unsigned long)l, (int)3.99, (double)ui);
  printf("div %d %d %d %d\n", 7 / -2, 7 % -2, -7 / 2, -7 % 2);
  int side = 0;
  if (0 && side++) {}
  if (1 || side++) {}
  printf("side %d\n", side);
  return 0;
}
