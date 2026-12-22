#include <stdio.h>
#include <string.h>
struct S{char c; long double x;};
long double g=1.5L, gz=-0.0L; long double arr[3]={0.1L,2.5L,-3e10L};
static long double mul(long double a,long double b){return a*b;}
int main(){long double a=3.25L,b=a*2; double d=(double)b; long double c=mul(a,b);
 printf("%zu %zu %zu\n",sizeof(long double),_Alignof(long double),sizeof(struct S));
 unsigned char *p=(unsigned char*)&g; for(int i=0;i<16;i++)printf("%02x",p[i]); puts("");
 long double inf=1e300L*1e300L; printf("%d\n",inf>1e308L); return 0;}
