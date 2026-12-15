#include <stdio.h>
#include "types.h"
int main(void) {
  P p = addp((P){1, 2}, (P){10, 20});
  D2 d = scale((D2){1.5, 2.5}, 2);
  F3 g = f3((F3){1, 2, 3});
  F2 h = f2((F2){1, 2});
  LD x = ld((LD){5, 1.5}, 3);
  DL y = dl((DL){1.5, 5}, 3);
  Mix m = mix((Mix){1, 2, 3, 4});
  L3 l = l3((L3){1, 2, 3}, 4);
  C3 c = c3((C3){{1, 2, 3}});
  printf("%d %d|%g %g|%g %g %g|%g %g\n", p.x, p.y, d.a, d.b, g.a, g.b, g.c, h.a, h.b);
  printf("%ld %g|%g %ld|%d %d %d %ld|%ld %ld %ld|%d %d %d\n", x.a, x.d, y.d, y.a, m.c, m.s, m.i, m.l, l.a, l.b, l.c, c.c[0], c.c[1], c.c[2]);
  printf("%ld\n", mixargs(1, p, d, l, g, x, 100));
  return 0;
}
