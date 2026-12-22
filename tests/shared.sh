#!/bin/sh
# shared libraries built from rcc objects for every Linux target, loaded with dlopen under qemu-user
[ "$(uname -s)" = Linux ] || { echo "shared: skipped"; exit 0; }
RCC=${RCC:-build/rcc}
T=$(mktemp -d); bad=0; n=0
cat > $T/lib.c <<'EOF'
int counter = 3;
static int hid(int x) { return x * 2; }
extern int puts(const char *);
static const char *msg[] = {"in-lib"};
int *counter_ptr = &counter;
int api(int x) { if (x < 0) puts(msg[0]); return hid(x) + *counter_ptr; }
EOF
cat > $T/host.c <<'EOF'
#include <dlfcn.h>
#include <stdio.h>
int main(int c, char **v) { void *h = dlopen(v[1], RTLD_NOW); int (*f)(int); if (!h) { puts(dlerror()); return 1; } f = (int (*)(int))dlsym(h, "api"); return f(5) == 13 ? 0 : 2; }
EOF
for t in x86_64:cc: aarch64:aarch64-linux-gnu-gcc:qemu-aarch64 riscv64:riscv64-linux-gnu-gcc:qemu-riscv64; do
  a=${t%%:*}; rest=${t#*:}; g=${rest%%:*}; q=${rest#*:}
  command -v $g >/dev/null || continue
  [ -n "$q" ] && ! command -v $q >/dev/null && continue
  n=$((n+1))
  sysroot=""; [ -n "$q" ] && sysroot="-L /usr/${g%-gcc}"
  if $RCC -target $a-linux -c $T/lib.c -o $T/lib.o 2>$T/err && $g -shared $T/lib.o -o $T/lib.so 2>>$T/err && $g $T/host.c -o $T/host -ldl 2>>$T/err; then
    $q $sysroot $T/host $T/lib.so || { echo "FAIL shared $a"; bad=$((bad+1)); }
    # the same library written by the built-in linker, with no system toolchain on PATH
    RCCABS=$(cd "$(dirname "$RCC")" && pwd)/$(basename "$RCC")
    if (PATH=/nonexistent "$RCCABS" -shared -target $a-linux $T/lib.c -o $T/lib2.so 2>>$T/err); then
      $q $sysroot $T/host $T/lib2.so || { echo "FAIL builtin shared $a"; bad=$((bad+1)); }
    else echo "FAIL builtin shared $a: build"; head -3 $T/err; bad=$((bad+1)); fi
  else echo "FAIL shared $a: build"; head -3 $T/err; bad=$((bad+1)); fi
done
rm -rf $T; echo "shared: $n targets, $bad failures"; [ $bad -eq 0 ]
