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
`long double` is 16 bytes in memory (x87 extended on x86-64, binary128 on AArch64 and RISC-V Linux) but is computed in double precision. On x86-64 System V it follows the platform ABI (memory-class arguments, result in st0, `va_arg`), so it interoperates with gcc-built code; on AArch64 and RISC-V it is passed like a double.

## Built-in linker and C library (no system toolchain)

* The built-in linker (Raicho `rch_link_inputs`) reads ELF64 relocatable objects and `ar` archives (members are pulled in on demand, `.init_array`/`.fini_array` are gathered) and writes a static executable. It is used for Linux targets whenever the command line only contains objects, archives and `-l`/`-L` flags it understands (`-static`, `-nostdlib`, `-s`, `-pthread` are accepted); `-shared`, `-Wl,...` and shared libraries still go to the system `cc`.
* `libc/` is a C library written for rcc (x86_64 Linux, raw system calls): string, stdlib, malloc, stdio, printf/scanf, libm, time, unistd, signal, setjmp, `__int128`/complex support routines. `make` builds it as `build/libc.a` (next to `rcc`).
* `-frcc-libc` selects it: the system headers are not searched (the headers in `include/fallback` are used) and `libc.a` is linked in. It is enabled automatically when the host has no `/usr/include/stdio.h` and a `libc.a` sits next to `rcc`. `-fno-rcc-libc` turns that off.
* With that, `rcc hello.c -o hello` needs no compiler, assembler, linker or C library on the machine. Limits: Linux on x86_64, aarch64 and riscv64 (`libc-aarch64.a`, `libc-riscv64.a`; their start-up code is encoded by `tools/mkcrt`), Windows through msvcrt; `localtime` is UTC; sockets, stat, directories, mmap and sigaction are available on Linux; no threads, no wide characters,.

### Windows (x86_64) without a system toolchain

`rcc -target x86_64-windows prog.c -o prog.exe` links with the built-in linker (COFF objects are read, `.pdata` is kept) and needs only `build/crt_win.o` next to `rcc`. The C runtime is imported from `msvcrt.dll` (C99 math and conversion functions from `ucrtbase.dll`); undefined symbols that are not C library names are imported from `kernel32.dll`, and `"lib.dll!name"` imports any other DLL function. Wine runs the test programs (`tests/win.sh`); real Windows has not been tried. Note `snprintf` maps to `_snprintf`, and `long` is 32 bits as on every Windows ABI.

### Shared libraries (`-shared`)

On Linux targets (x86_64, aarch64, riscv64) `rcc -shared lib.c -o lib.so` writes the ELF shared object itself (Raicho `rch_obj_write_so`): dynamic symbol table with a SysV hash, RELATIVE and symbol relocations, GOT slots and call stubs for imported functions, `DT_INIT_ARRAY`/`DT_FINI_ARRAY`, section headers (so GNU ld can link against it). Undefined symbols are resolved by the dynamic linker at load time, so the built-in libc is not linked into a shared library. Not supported there: thread-local storage and 32-bit absolute relocations; `-Wl,...` options (e.g. `-soname`) hand the link to the system `cc`.
