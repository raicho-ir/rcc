#!/bin/sh
# Differential test: every tests/c/*.c is built with the system C compiler and with rcc; stdout and exit code must agree.
RCC=${RCC:-build/rcc}
CC=${CC:-cc}
T=$(mktemp -d)
bad=0; n=0
for src in tests/c/*.c; do
  name=$(basename $src .c)
  for O in -O0 -O2; do
    n=$((n+1))
    $CC -w -o $T/ref $src -lm 2>$T/err || { echo "SKIP $name: reference compiler failed"; continue; }
    $T/ref > $T/ref.out 2>/dev/null; ref_rc=$?
    if ! $RCC $O -c -o $T/t.o $src 2>$T/err; then echo "FAIL $name $O: rcc"; head -5 $T/err; bad=$((bad+1)); continue; fi
    if ! $CC -o $T/t $T/t.o -lm 2>$T/err; then echo "FAIL $name $O: link"; head -3 $T/err; bad=$((bad+1)); continue; fi
    $T/t > $T/t.out 2>/dev/null; rc=$?
    if [ $rc -ne $ref_rc ] || ! cmp -s $T/ref.out $T/t.out; then echo "FAIL $name $O: output differs (rc $rc vs $ref_rc)"; diff $T/ref.out $T/t.out | head -5; bad=$((bad+1)); fi
  done
done
rm -rf $T
echo "rcc c tests: $n runs, $bad failures"
[ $bad -eq 0 ]
