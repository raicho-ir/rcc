#include <stdio.h>
int addtwo(int,int); extern __thread int tv;
int main(){printf("%d %d\n",addtwo(1,2),tv);return 0;}
