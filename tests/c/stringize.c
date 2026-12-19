#define S(x) #x
const char*a=S("a\n" '\\' b);
#include <stdio.h>
int main(){puts(a);return 0;}