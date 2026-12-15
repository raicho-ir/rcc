#!/bin/sh
# interoperability with cross GCC toolchains under qemu-user (skipped when unavailable)
RCC=${RCC:-build/rcc}; D=tests/abi; T=$(mktemp -d); bad=0
for cfg in aarch64-linux-gnu:aarch64-linux:qemu-aarch64 riscv64-linux-gnu:riscv64-linux:qemu-riscv64; do
  pre=${cfg%%:*}; rest=${cfg#*:}; tg=${rest%%:*}; q=${rest#*:}
  command -v $pre-gcc >/dev/null && command -v $q >/dev/null || continue
  $pre-gcc -w -c $D/callee.c -o $T/callee_cc.o; $pre-gcc -w -c $D/caller.c -o $T/caller_cc.o
  $RCC -O2 -target $tg -c $D/callee.c -o $T/callee_rcc.o || bad=$((bad+1)); $RCC -O2 -target $tg -c $D/caller.c -o $T/caller_rcc.o || bad=$((bad+1))
  $pre-gcc -static $T/caller_cc.o $T/callee_cc.o -o $T/ref && $q $T/ref > $T/ref.out
  for pair in "caller_rcc callee_cc" "caller_cc callee_rcc"; do
    set -- $pair
    $pre-gcc -static $T/$1.o $T/$2.o -o $T/t && $q $T/t > $T/t.out 2>&1
    cmp -s $T/ref.out $T/t.out || { echo "FAIL abi $tg $1 + $2"; diff $T/ref.out $T/t.out | head -4; bad=$((bad+1)); }
  done
done
rm -rf $T; echo "rcc cross abi tests: $bad failures"; [ $bad -eq 0 ]
