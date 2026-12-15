#include <stdio.h>
typedef struct { int x, y; } P;
typedef struct { double a, b; } D2;
typedef struct { float a, b; } F2;
typedef struct { char c[3]; } C3;
typedef struct { long a, b, c; } L3;
typedef struct { int a; double d; } M;
typedef struct { char s[40]; int n; } Big;
static P addp(P a, P b) { P r = { a.x + b.x, a.y + b.y }; return r; }
static D2 scale(D2 v, double k) { D2 r = { v.a * k, v.b * k }; return r; }
static F2 f2(F2 v) { F2 r = { v.a + 1, v.b + 2 }; return r; }
static C3 c3(C3 v) { v.c[0]++; v.c[1]++; v.c[2]++; return v; }
static L3 l3(L3 v, int k) { L3 r = { v.a * k, v.b * k, v.c * k }; return r; }
static M mm(M m) { m.a += 1; m.d *= 2; return m; }
static Big big(Big b, int k) { b.n += k; b.s[0] = 'Z'; return b; }
static long sumL(L3 v) { return v.a + v.b + v.c; }
static int mix(int a, P p, double d, L3 l, F2 f, M m, int z) { return a + p.x + p.y + (int)d + (int)l.c + (int)(f.a + f.b) + m.a + (int)m.d + z; }
int main(void) {
  P p = addp((P){1, 2}, (P){10, 20});
  D2 d = scale((D2){1.5, 2.5}, 2);
  F2 f = f2((F2){1, 2});
  C3 c = c3((C3){{1, 2, 3}});
  L3 l = l3((L3){1, 2, 3}, 5);
  M m = mm((M){7, 1.25});
  Big b = {"hello", 5}, b2;
  b2 = big(b, 3);
  printf("%d %d\n", p.x, p.y);
  printf("%g %g\n", d.a, d.b);
  printf("%g %g\n", f.a, f.b);
  printf("%d %d %d\n", c.c[0], c.c[1], c.c[2]);
  printf("%ld %ld %ld\n", l.a, l.b, l.c);
  printf("%d %g\n", m.a, m.d);
  printf("%s %d %s %d\n", b.s, b.n, b2.s, b2.n);
  printf("%ld\n", sumL(l));
  printf("%d\n", mix(1, p, 2.9, l, f, m, 100));
  printf("%d\n", addp(p, p).y + big(b, 1).n);
  return 0;
}
