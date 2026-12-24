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
if command -v as >/dev/null 2>&1 && command -v objdump >/dev/null 2>&1; then
  PATH=/nonexistent "$RCCABS" -c sys.S -o "$T/sys_r.o"
  as --64 -o "$T/sys_g.o" sys.S 2>/dev/null || { cc -c -x assembler-with-cpp sys.S -o "$T/sys_g.o"; }
  for k in r g; do objdump -d --no-show-raw-insn "$T/sys_$k.o" | sed -e 's/^ *[0-9a-f]*:\s*//' -e 's/#.*//' -e 's/[ \t]*$//' -e 's/^\(j[a-z]*\) .*/\1/' -e '/^$/d' -e '/^[0-9a-f]* </d' -e '/file format/d' > "$T/sys_$k.txt"; done
  cmp -s "$T/sys_r.txt" "$T/sys_g.txt" || { diff "$T/sys_r.txt" "$T/sys_g.txt" | head; echo "asmfile: sys.S differs from the system assembler"; exit 1; }
fi
rm -rf "$T"
echo "asmfile: ok"
