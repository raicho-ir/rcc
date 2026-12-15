# rcc

C99/C11 compiler built on the Raicho IR backend (embedded as a git submodule, `third_party/raicho`).

    git clone --recursive https://github.com/raicho-ir/rcc.git
    make
    build/rcc input.c -o output.exe
    build/rcc -c input.c -o input.o -O2 -target x86_64-linux

Options: `-o -c -S -E -M -I -D -U -include -O0..3 -g -target --kernel -l -L -emit-rchb`.

Status: full C99/C11 front end (preprocessor, declarations, expressions, VLAs, alloca), struct/union by value with the platform ABIs (SysV x86-64, Win64, AArch64, RISC-V), variadic definitions.

Tests: `make check` (differential tests against the system C compiler).

Not yet: inline asm, _Complex, __int128, true 80-bit long double, atomics builtins, computed goto, K&R definitions.
