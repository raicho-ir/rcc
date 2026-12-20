#!/bin/sh
# built-in assembling of .s/.S files (x86_64), no system assembler on PATH
set -e
cd "$(dirname "$0")/asmfile"
RCC=${RCC:-../../build/rcc}
T=$(mktemp -d)
RCCABS=$(cd "$(dirname "$RCC")" && pwd)/$(basename "$RCC")
PATH=/nonexistent "$RCCABS" -c t.s -o "$T/t.o"
PATH=/nonexistent "$RCCABS" -c u.S -I. -o "$T/u.o"
"$RCCABS" "$T/t.o" -o "$T/t"
[ "$("$T/t")" = "hello from asm" ] || { echo "asmfile: t.s failed"; exit 1; }
"$RCCABS" m.c "$T/u.o" -o "$T/m"
[ "$("$T/m")" = "103 7" ] || { echo "asmfile: u.S failed"; exit 1; }
"$RCCABS" -static m.c u.S -I. -o "$T/ms"
[ "$("$T/ms")" = "103 7" ] || { echo "asmfile: static failed"; exit 1; }
rm -rf "$T"
echo "asmfile: ok"
