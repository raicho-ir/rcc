#include <stdio.h>
static int run(const unsigned char *code) {
  static const void *tab[] = { &&op_inc, &&op_dbl, &&op_end };
  int acc = 1; 
  #define NEXT goto *tab[*code++]
  NEXT;
  op_inc: acc += 3; NEXT;
  op_dbl: acc *= 2; NEXT;
  op_end: return acc;
}
int main(void){ unsigned char p[]={0,1,0,1,2}; int r=run(p); printf("%d\n", r); void *x=&&L; goto *x; puts("no"); L: puts("yes"); return r==18?0:1; }
