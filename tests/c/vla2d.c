#include <stdio.h>
#include <string.h>
static double tr(int n, int m, double a[n][m]) { double s=0; for(int i=0;i<n;i++) for(int j=0;j<m;j++) s+=a[i][j]*(i+1); return s; }
static void fill(int n, int m, int a[n][m]) { for(int i=0;i<n;i++) for(int j=0;j<m;j++) a[i][j]=i*10+j; }
int main(int argc, char **argv) {
  int n = argc + 2, m = argc + 3;
  int a[n][m]; double d[n][m];
  fill(n, m, a);
  for (int i=0;i<n;i++) for (int j=0;j<m;j++) d[i][j] = a[i][j] * 0.5;
  int (*p)[m] = a; p++;
  printf("%d %d %zu %zu %g\n", a[n-1][m-1], (*p)[2], sizeof a, sizeof a[0], tr(n, m, d));
  int b[3][m]; memset(b, 0, sizeof b); b[2][m-1] = 7; printf("%d %zu\n", b[2][m-1], sizeof b);
  int (*q)[m] = &b[1]; printf("%ld\n", (long)(&b[2] - q));
  return 0; }
