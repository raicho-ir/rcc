# rcc

C99/C11 compiler built on the Raicho IR backend (embedded as a git submodule, `third_party/raicho`).

    git clone --recursive https://github.com/raicho-ir/rcc.git
    make
    build/rcc input.c -o output.exe
    build/rcc -c input.c -o input.o -O2 -target x86_64-linux

Options: `-o -c -S -E -M -I -D -U -include -O0..3 -g -target --kernel -l -L -emit-rchb`.

Status: preprocessor, full expression/declaration parser, codegen for scalars, structs (by address), bit-fields,
designated initializers, switch/goto. Not yet: struct by value across calls, variadic definitions, VLA/alloca,
inline asm, _Complex, __int128.

Tests: `make check` (differential tests against the system C compiler).
