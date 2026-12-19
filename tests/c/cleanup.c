#include <stdio.h>
#include <stdlib.h>
static void fr(char **p){ printf("free %s\n",*p); free(*p);} 
static void cl(int *p){ printf("cl %d\n",*p);} 
struct S{long a,b,c;};
static struct S mk(void){ int z __attribute__((cleanup(cl))) = 9; struct S s={1,2,3}; return s; }
static int f(int k){
  int a __attribute__((cleanup(cl))) = 1;
  for(int i=0;i<3;i++){
    int b __attribute__((cleanup(cl))) = 10+i;
    if(i==0) continue;
    if(i==2) break;
    printf("body %d\n",i);
  }
  if(k){ int c __attribute__((cleanup(cl))) = 100; return c+k; }
  { char *m __attribute__((cleanup(fr))) = malloc(4); m[0]='h';m[1]=0; }
  return 0;
}
int main(void){ printf("r=%d\n",f(5)); printf("r=%d\n",f(0)); struct S s=mk(); printf("%ld\n",s.c); return 0;}
