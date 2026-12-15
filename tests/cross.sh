#!/bin/sh
# freestanding programs built for each Linux target and run under qemu-user; exit code 0 means all checks passed
RCC=${RCC:-build/rcc}
T=$(mktemp -d); bad=0; n=0
for src in tests/cross_*.c; do
  for t in x86_64-linux:"" aarch64-linux:qemu-aarch64 riscv64-linux:qemu-riscv64; do
    tg=${t%%:*}; q=${t#*:}
    [ -n "$q" ] && ! command -v $q >/dev/null && continue
    for O in -O0 -O2; do
      n=$((n+1))
      if ! $RCC $O -target $tg $src -o $T/x 2>$T/err; then echo "FAIL $src $tg $O: rcc"; head -3 $T/err; bad=$((bad+1)); continue; fi
      $q $T/x; rc=$?
      [ $rc -eq 0 ] || { echo "FAIL $src $tg $O: exit $rc"; bad=$((bad+1)); }
    done
  done
done
rm -rf $T; echo "rcc cross tests: $n runs, $bad failures"; [ $bad -eq 0 ]
