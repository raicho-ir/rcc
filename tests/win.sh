#!/bin/sh
# Windows executables built with the built-in linker (no system toolchain), run under Wine when available
RCC=${RCC:-build/rcc}
WINE=$(command -v wine64 || command -v wine)
[ -n "$WINE" ] || { echo "win tests: skipped (no wine)"; exit 0; }
CC=${CC:-cc}
RCCABS=$(cd "$(dirname "$RCC")" && pwd)/$(basename "$RCC")
T=$(mktemp -d)
W="env -i PATH=$PATH HOME=${HOME:-/root} WINEPREFIX=$T/prefix WINEDEBUG=-all"
bad=0; n=0
for src in tests/c/*.c; do
  name=$(basename $src .c)
  case $name in algo|basic1|va) continue;; esac  # these print 64-bit longs: LLP64 differs from the LP64 reference
  grep -q "sys/\|pthread\|<locale\|<wchar\|<threads\|<fenv\|long double\|csqrt\|signal.h\|asm\|__attribute__((alias\|weak\|cleanup\|constructor\|unistd\|setjmp\|%zu\|%zd\|%p\|%a\|time.h\|__int128" $src && continue
  $CC -w -o $T/ref $src -lm 2>/dev/null || continue
  $T/ref > $T/ref.out 2>/dev/null; ref_rc=$?
  n=$((n+1))
  if ! (PATH=/nonexistent "$RCCABS" -target x86_64-windows -o $T/t.exe $src 2>$T/err); then echo "FAIL $name: build"; head -5 $T/err; bad=$((bad+1)); continue; fi
  $W timeout 120 $WINE $T/t.exe > $T/t.out 2>/dev/null; rc=$?
  tr -d '\r' < $T/t.out > $T/t2.out
  if [ $rc -ne $ref_rc ] || ! cmp -s $T/ref.out $T/t2.out; then echo "FAIL $name: output differs (rc $rc vs $ref_rc)"; diff $T/ref.out $T/t2.out | head -4; bad=$((bad+1)); fi
done
rm -rf $T
echo "rcc win tests: $n runs, $bad failures"
[ $bad -eq 0 ]
