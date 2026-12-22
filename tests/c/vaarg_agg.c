#include <stdio.h>
#include <stdarg.h>
struct H{float a,b,c;}; struct D{double x,y;}; struct B{long a,b,c;}; struct M{char c;int i;}; struct Q{long a; long b;} ;
static double f(int n,...){va_list ap;va_start(ap,n);double s=0;
 struct H h=va_arg(ap,struct H); s+=h.a+h.b+h.c;
 struct D d=va_arg(ap,struct D); s+=d.x*d.y;
 struct B b=va_arg(ap,struct B); s+=b.a+b.b+b.c;
 struct M m=va_arg(ap,struct M); s+=m.c+m.i;
 struct Q q=va_arg(ap,struct Q); s+=q.a-q.b;
 struct B b2=va_arg(ap,struct B); s+=b2.c;
 struct D d2=va_arg(ap,struct D); s+=d2.y;
 int k=va_arg(ap,int); s+=k; va_end(ap);return s;}
int main(){struct H h={1,2,3};struct D d={2,3};struct B b={1,2,3};struct M m={4,5};struct Q q={9,2};struct B b2={0,0,7};struct D d2={1,10};
 printf("%g\n",f(0,h,d,b,m,q,b2,d2,100));return 0;}
