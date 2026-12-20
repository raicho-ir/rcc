# rcc

C99/C11 compiler built on the Raicho IR backend (embedded as a git submodule, `third_party/raicho`).
The only dependency is C itself: Raicho provides the optimiser, register allocation, object writers and linkers.

    git clone --recursive https://github.com/raicho-ir/rcc.git
    make
    build/rcc input.c -o output.exe
    build/rcc -c input.c -o input.o -O2 -target x86_64-linux

Options: `-o -c -S -E -M -MD -I -isystem -D -U -include -O0..3 -g -target --kernel -l -L -nostdlibinc -emit-rchb`.
Inputs may be several `.c` files and `.o/.a/.lib/.so` files; when the built-in linker cannot resolve
everything (libc, libm, ...) the link is finished by the system `cc`.

Libraries: `make libs` builds `build/librcc.a` and `build/libraicho.a` (`rcc.lib`, `raicho.lib` with `WINLIB=1`).
`api/rcc.h` exposes `rcc_main(argc, argv)` and `rcc_compile(...)` for embedding (for example from Zevic).

Headers: compiler headers in `include/`, then the system's libc headers (glibc, mingw-w64, macOS SDK),
then `include/fallback/` (mini libc declarations used when no C library is installed).

Status:
- full C99/C11 front end: preprocessor (`#include_next`, `__has_include`), VLAs, alloca, `_Generic`, designated initialisers, statement expressions, computed goto, atomics (`__atomic_*`, `__sync_*`, `<stdatomic.h>`)
- struct/union by value with the platform ABIs (SysV x86-64, Win64, AArch64, RISC-V), variadic definitions and calls
- targets: x86_64/aarch64/riscv64 Linux, x86_64 Windows (PE), x86_64/aarch64 macOS (Mach-O)
- verified on real code: Lua 5.5, zlib, QuickJS

Tests: `make check` (differential tests against the system C compiler, cross targets under qemu-user, ABI interop with gcc).

Supported: C99 `_Complex`, `__int128`, GNU `__attribute__` (constructor, destructor, cleanup, alias, visibility, packed, aligned, weak, section), `#pragma pack`, x86_64 extended inline assembly (built-in assembler, no external tools; AT&T syntax, integer instructions, local labels, no symbol references), K&R definitions, `#line`, `_Pragma` (ignored), weak references, struct `va_arg` on SysV, computed goto.

`.s` / `.S` input files on x86_64 are assembled by the same built-in assembler (sections, symbols, relocations, TLS, `.S` goes through the rcc preprocessor); other targets still use the system `cc`.
Not yet: true 80-bit `long double` (it is `double`).
