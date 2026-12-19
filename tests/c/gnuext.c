#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <limits.h>
#include <float.h>
#include <inttypes.h>
#define MAX(a,b) ({ __typeof__(a) _a=(a); __typeof__(b) _b=(b); _a>_b?_a:_b; })
struct bf { unsigned a:3, b:5; signed c:4; };
typedef struct { int n; char d[]; } flex;
static int cmp(const void*a,const void*b){return *(const int*)a-*(const int*)b;}
int main(int argc,char**argv){
  int x = MAX(3,7); struct bf f={5,17,-3};
  int vla[argc+4]; for(int i=0;i<argc+4;i++) vla[i]=i*i;
  flex *fl = malloc(sizeof(flex)+4); strcpy(fl->d,"abc");
  int arr[]={5,2,9,1}; qsort(arr,4,sizeof(int),cmp);
  printf("%d %d %d %d %d %s %d%d%d%d\n", x,f.a,f.b,f.c,vla[argc+3],fl->d,arr[0],arr[1],arr[2],arr[3]);
  printf("%d %d %d\n", __builtin_clz(16), __builtin_popcountll(255), __builtin_ctz(8));
  printf("%" PRIu64 " %" PRId32 " %zu %lld\n", (uint64_t)1<<40, INT_MIN, sizeof(long), LLONG_MAX);
  printf("%.17g %g %g\n", DBL_EPSILON, FLT_MAX, (double)(float)0.1);
  char *p = (char[]){"compound"}; printf("%s %d\n", p, (int)sizeof((int[3]){0}));
  switch(x){ case 1 ... 5: puts("low"); break; case 6 ... 9: puts("hi"); break; }
  void *lbl = &&done; goto *lbl; puts("skipped"); done: puts("done");
  unsigned __int128_t_dummy = 0; (void)__int128_t_dummy;
  union { float f; uint32_t u; } u = {1.0f}; printf("%08x\n", u.u);
  return 0; }
