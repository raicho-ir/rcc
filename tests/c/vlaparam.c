#include <stdio.h>
double sum(int n, double a[n]) { double s=0; for(int i=0;i<n;i++) s+=a[i]; return s; }
void fill(int n, int a[static n]) { for (int i=0;i<n;i++) a[i]=i; }
int main(){ double d[3]={1,2,3.5}; int a[4]; fill(4,a); printf("%g %d\n", sum(3,d), a[3]); }
