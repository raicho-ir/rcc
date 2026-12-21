#!/bin/sh
# built-in libc + built-in linker: no system compiler, assembler or linker on PATH (x86_64 Linux only)
RCC=${RCC:-build/rcc}
[ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ] || { echo "libc tests: skipped (needs x86_64 Linux)"; exit 0; }
CC=${CC:-cc}
RCCABS=$(cd "$(dirname "$RCC")" && pwd)/$(basename "$RCC")
T=$(mktemp -d)
bad=0; n=0
for ARCH in x86_64 aarch64 riscv64; do
  RUN=""
  if [ $ARCH != x86_64 ]; then command -v qemu-$ARCH >/dev/null 2>&1 || { echo "libc tests: $ARCH skipped (no qemu)"; continue; }; RUN=qemu-$ARCH; fi
  for src in tests/c/*.c; do
    name=$(basename $src .c)
    grep -q "sys/\|pthread\|<locale\|<wchar\|<threads\|<fenv\|long double\|csqrt" $src && continue
    if [ $ARCH != x86_64 ]; then case $name in inlineasm|inlineasm2|vla|regress1) continue;; knr_vaarg_line) [ $ARCH = aarch64 ] && continue;; esac; fi  # x86-only asm; plain char is unsigned there; struct va_arg is SysV-only on aarch64
  n=$((n+1))
    $CC -w -o $T/ref $src -lm 2>/dev/null || continue
    $T/ref > $T/ref.out 2>/dev/null; ref_rc=$?
    if ! (PATH=/nonexistent "$RCCABS" -target $ARCH-linux -frcc-libc -o $T/t $src 2>$T/err); then echo "FAIL $name: build"; head -5 $T/err; bad=$((bad+1)); continue; fi
    $RUN $T/t > $T/t.out 2>/dev/null; rc=$?
    if [ $rc -ne $ref_rc ] || ! cmp -s $T/ref.out $T/t.out; then echo "FAIL $name: output differs (rc $rc vs $ref_rc)"; diff $T/ref.out $T/t.out | head -5; bad=$((bad+1)); fi
  done
done
rm -rf $T
echo "rcc libc tests: $n runs, $bad failures"
[ $bad -eq 0 ]
