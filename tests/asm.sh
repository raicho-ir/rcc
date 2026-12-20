#!/bin/sh
# the built-in assembler must produce the same bytes as the system assembler (Linux x86_64 hosts with cc and objcopy)
[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] && command -v objcopy >/dev/null || { echo "asmcheck: skipped"; exit 0; }
cc -O1 -w -o /tmp/rcc_asmcheck tests/asmcheck.c src/x86asm.c && /tmp/rcc_asmcheck tests/asm_lines.txt
