#!/bin/sh
# several translation units in one process must not share state (string literals, statics)
RCC=${RCC:-build/rcc}
T=$(mktemp -d)
cat > $T/a.c <<'X'
int printf(const char*,...);
int fa(void){ static int z; return printf("%s\n","hi") + ++z; }
X
cat > $T/b.c <<'X'
int printf(const char*,...);
int fa(void);
int main(void){ printf("%s\n","hi"); return fa() == 4 ? 0 : 1; }
X
$RCC -c $T/a.c $T/b.c || { echo "FAIL multi -c"; exit 1; }
$RCC $T/a.c $T/b.c -o $T/x || { echo "FAIL multi link"; exit 1; }
$T/x >/dev/null; rc=$?
rm -rf $T
[ $rc -eq 0 ] && echo "multi: ok" || { echo "FAIL multi run $rc"; exit 1; }
