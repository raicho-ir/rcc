#include <stdarg.h>
static int sum(int n, ...) { va_list ap; int s=0,i; va_start(ap,n); for(i=0;i<n;i++) s+=va_arg(ap,int); va_end(ap); return s; }
static double ds(int n, ...) { va_list ap; double s=0; int i; va_start(ap,n); for(i=0;i<n;i++) s+=va_arg(ap,double); va_end(ap); return s; }
static long ls(long a,long b,long c,long d,long e,long f,long g,long h,int n,...){ va_list ap; long s=a+b+c+d+e+f+g+h; int i; va_start(ap,n); for(i=0;i<n;i++) s+=va_arg(ap,long); va_end(ap); return s;}
int main(void){
  int r = 0;
  if (sum(3,1,2,3)!=6) r|=1;
  if (sum(12,1,2,3,4,5,6,7,8,9,10,11,12)!=78) r|=2;
  if (ds(10,1.0,2.0,3.0,4.0,5.0,6.0,7.0,8.0,9.0,10.5)!=55.5) r|=4;
  if (ls(1,2,3,4,5,6,7,8,4,10L,20L,30L,40L)!=136) r|=8;
  return r;
}
