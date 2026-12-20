#include <stdio.h>
typedef unsigned __int128 u128; typedef __int128 i128;
static void pr(u128 v){ char b[48]; int n=0; if(!v){puts("0");return;} while(v){ b[n++]='0'+(int)(v%10); v/=10;} while(n) putchar(b[--n]); putchar('\n'); }
static u128 fact(int n){ u128 r=1; for(int i=2;i<=n;i++) r*=i; return r; }
int main(void){
  pr(fact(30));
  u128 a = ((u128)1<<100) + 12345, b = 987654321987ULL;
  pr(a+b); pr(a-b); pr(a/b); pr(a%b); pr(a*3); pr(a>>37); pr(a<<20);
  i128 x = -5, y = 3;
  printf("%d %d %d %d\n", (int)(x*y), (int)(x/y), (int)(x%y), x<y);
  printf("%d %d\n", a>b, a==a);
  i128 neg = -(i128)1<<70; printf("%lld %d\n", (long long)(neg>>70), neg<0);
  u128 m = ~(u128)0; pr(m); printf("%llx %llx\n", (unsigned long long)(m>>64), (unsigned long long)m);
  double d = (double)a; printf("%.6g\n", d); i128 f = (i128)1e20; pr((u128)f);
  u128 c = 5; c++; c += 10; c <<= 2; pr(c); printf("%zu\n", sizeof(c));
  if (a) puts("nz");
  return 0; }
