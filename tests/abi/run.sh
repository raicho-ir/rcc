#!/bin/sh
# interoperability with the system C compiler: caller and callee compiled by different compilers must agree
RCC=${RCC:-build/rcc}; CC=${CC:-cc}; D=tests/abi; T=$(mktemp -d); bad=0
$CC -w -c $D/callee.c -o $T/callee_cc.o; $CC -w -c $D/caller.c -o $T/caller_cc.o
$RCC -O2 -c $D/callee.c -o $T/callee_rcc.o || bad=1; $RCC -O2 -c $D/caller.c -o $T/caller_rcc.o || bad=1
$CC $T/caller_cc.o $T/callee_cc.o -o $T/ref && $T/ref > $T/ref.out
for pair in "caller_rcc callee_cc" "caller_cc callee_rcc" "caller_rcc callee_rcc"; do
  set -- $pair
  $CC $T/$1.o $T/$2.o -o $T/t && $T/t > $T/t.out
  if cmp -s $T/ref.out $T/t.out; then :; else echo "FAIL abi $1 + $2"; diff $T/ref.out $T/t.out | head -6; bad=$((bad+1)); fi
done
rm -rf $T; echo "rcc abi tests: $bad failures"; [ $bad -eq 0 ]
