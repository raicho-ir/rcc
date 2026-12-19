#!/bin/sh
# driver options must take effect: -shared/-static/-pthread/-Wl,/-MD/-std=/-Werror/-fvisibility/.S inputs
RCC=${RCC:-build/rcc}
T=$(mktemp -d); fail=0
chk() { [ "$2" = "$3" ] || { echo "FAIL $1: got '$2' want '$3'"; fail=1; }; }
cat > $T/lib.c <<'X'
__attribute__((visibility("hidden"))) int hid(int x){ return x+1; }
int api(int x){ return hid(x)*2; }
X
cat > $T/main.c <<'X'
#include <stdio.h>
#include <pthread.h>
int api(int);
static void *th(void *a){ *(int*)a = api(20); return 0; }
int main(void){ pthread_t t; int r=0; pthread_create(&t,0,th,&r); pthread_join(t,0); printf("%d\n", r); return 0; }
X
cat > $T/a.S <<'X'
.text
.globl asm_add
asm_add: lea (%rdi,%rsi),%eax
 ret
X
cat > $T/s.c <<'X'
#include <stdio.h>
int asm_add(int,int);
int main(void){
#if defined(__STRICT_ANSI__) && __STDC_VERSION__ == 199901L
  printf("c99 %d %d\n", asm_add(3,4), (int)(char)200 < 0);
#else
  printf("other\n");
#endif
  return 0; }
X
if [ "$(uname -s)" = Linux ]; then
  $RCC -shared -fPIC $T/lib.c -o $T/libx.so || fail=1
  nm -D $T/libx.so | grep -q " T api" || { echo "FAIL shared: api not exported"; fail=1; }
  nm -D $T/libx.so | grep -q " T hid" && { echo "FAIL hidden symbol exported"; fail=1; }
  $RCC -pthread $T/main.c -L$T -lx -Wl,-rpath,$T -o $T/m || fail=1
  chk dyn "$($T/m)" 42
  $RCC -static -pthread $T/main.c $T/lib.c -o $T/ms || fail=1
  file $T/ms | grep -q "statically linked" || { echo "FAIL -static ignored"; fail=1; }
  chk static "$($T/ms)" 42
  printf '#include <string.h>\n#include <stdio.h>\nint main(int c,char**v){char a[64],b[64];memset(a,c,64);memcpy(b,a,64);printf("%%d\\n",b[63]);return 0;}' > $T/mc.c
  $RCC -static $T/mc.c -o $T/mcs || fail=1
  chk static-memcpy "$($T/mcs)" 1
  $RCC -fvisibility=hidden -c $T/lib.c -o $T/h.o && readelf -s $T/h.o | grep " api" | grep -q HIDDEN || { echo "FAIL -fvisibility"; fail=1; }
  $RCC -MD -MP -MF $T/m.d -c $T/main.c -o $T/m.o && grep -q "^$T/m.o: $T/main.c" $T/m.d && grep -q "^[^ ]*stdio.h:" $T/m.d || { echo "FAIL -MD/-MP"; fail=1; }
  $RCC -std=c99 -funsigned-char $T/s.c $T/a.S -o $T/s || fail=1
  chk std99 "$($T/s)" "c99 7 0"
fi
echo 'int f(void){ int x = 1; return x == 1; } int main(void){ return f() ? 0 : 1; }' > $T/w.c
$RCC -Werror -c $T/w.c -o $T/w.o || { echo "FAIL -Werror on clean code"; fail=1; }
$RCC -m32 -c $T/w.c -o $T/w.o 2>/dev/null && { echo "FAIL -m32 accepted"; fail=1; }
rm -rf $T
[ $fail = 0 ] && echo "driver: ok" || exit 1
