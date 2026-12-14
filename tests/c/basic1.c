#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct Node { int val; struct Node *next; } Node;
union U { int i; float f; unsigned char b[4]; };
enum Color { RED, GREEN = 5, BLUE };
struct Bits { unsigned a : 3; int b : 5; unsigned c : 1; };
static int counter;
static int next_id(void) { static int id = 100; return id++; }
int table[5] = { 1, 2, 3, 4, 5 };
const char *names[] = { "alpha", "beta", "gamma" };
struct Pt { int x, y; } pts[3] = { {1, 2}, {3, 4}, {.y = 9, .x = 8} };
int *gptr = &table[2];

static int apply(int (*f)(int), int v) { return f(v); }
static int dbl(int x) { return x * 2; }
static int sq(int x) { return x * x; }

int main(void) {
  Node n3 = { 3, 0 }, n2 = { 2, &n3 }, n1 = { 1, &n2 };
  int sum = 0;
  for (Node *p = &n1; p; p = p->next) sum += p->val;
  printf("sum=%d\n", sum);
  union U u; u.f = 1.0f;
  printf("u=%08x %d\n", u.i, u.b[3]);
  printf("enum %d %d %d\n", RED, GREEN, BLUE);
  struct Bits b = { 5, -3, 1 };
  b.a += 4; b.b -= 10;
  printf("bits %u %d %u size=%d\n", b.a, b.b, b.c, (int)sizeof b);
  { int i1 = next_id(), i2 = next_id(), i3 = next_id(); printf("ids %d %d %d\n", i1, i2, i3); }
  printf("table %d %d %d\n", table[0], table[4], *gptr);
  for (int i = 0; i < 3; i++) printf("%s ", names[i]);
  printf("\n");
  printf("pts %d,%d %d,%d %d,%d\n", pts[0].x, pts[0].y, pts[1].x, pts[1].y, pts[2].x, pts[2].y);
  printf("apply %d %d\n", apply(dbl, 21), apply(sq, 9));
  int m[3][4];
  for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) m[i][j] = i * 10 + j;
  printf("m %d %d %d\n", m[0][0], m[1][2], m[2][3]);
  char buf[32];
  strcpy(buf, "hello");
  strcat(buf, ", world");
  printf("%s %d\n", buf, (int)strlen(buf));
  long long big = 1LL << 40;
  unsigned long ul = 0xffffffffffffffffUL;
  printf("big %lld %lu %d\n", big, ul, (int)(ul >> 63));
  double d = 3.14159;
  float f = (float)d;
  printf("dbl %.3f %.3f %d\n", d, f, (int)(d * 100));
  int x = 7;
  x <<= 2; x |= 3; x ^= 0xf0; x %= 100;
  printf("x=%d %d %d\n", x, x > 10 && x < 100, !x);
  goto done;
  printf("skipped\n");
done:
  printf("neg %d %u %d\n", -7 / 2, (unsigned)-7 >> 28, -7 % 3);
  bool flag = 5;
  printf("bool %d %d\n", flag, (bool)0.5);
  int8_t i8 = 127; i8++;
  uint16_t u16 = 65535; u16++;
  printf("wrap %d %d\n", i8, u16);
  struct Pt cl = (struct Pt){ 40, 2 };
  printf("cl %d\n", cl.x + cl.y);
  printf("%d\n", (int)(sizeof(long) + sizeof(void *)));
  char c = 'A';
  printf("%c %d %c\n", c + 1, 'z' - 'a', "xyz"[1]);
  counter = 3;
  counter += counter++ + 1;
  printf("counter %d\n", counter);
  return 0;
}
