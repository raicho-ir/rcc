#include "types.h"
P addp(P a, P b) { P r = { a.x + b.x, a.y + b.y }; return r; }
D2 scale(D2 v, double k) { D2 r = { v.a * k, v.b * k }; return r; }
F3 f3(F3 v) { F3 r = { v.a + 1, v.b + 2, v.c + 3 }; return r; }
F2 f2(F2 v) { F2 r = { v.a + 1, v.b + 2 }; return r; }
LD ld(LD v, int k) { v.a += k; v.d *= k; return v; }
DL dl(DL v, int k) { v.a += k; v.d *= k; return v; }
Mix mix(Mix m) { m.c++; m.s++; m.i++; m.l++; return m; }
L3 l3(L3 v, int k) { L3 r = { v.a * k, v.b * k, v.c * k }; return r; }
C3 c3(C3 v) { v.c[0]++; v.c[1]++; v.c[2]++; return v; }
long mixargs(int a, P p, D2 d, L3 l, F3 f, LD x, int z) { return a + p.x + p.y + (long)d.a + (long)d.b + l.a + l.b + l.c + (long)(f.a + f.b + f.c) + x.a + (long)x.d + z; }
