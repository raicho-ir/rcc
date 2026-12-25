/* main.c - the rcc driver:  rcc input.c -o output.exe */
#include "rcc.h"
#include "x86asm.h"
#include "raicho.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef _WIN32
#include <process.h>
#endif

bool opt_debug, opt_wall, opt_pedantic;
int opt_default_vis;
static const char *opt_std_version = "201112L";
static bool opt_strict_ansi, opt_freestanding;
static int opt_char_signed = -1;
/* dependency file generation (-MD/-MMD/-MF/-MT/-MP) */
static struct { bool on, sys_ok, phony; const char *file, *target; } dep_opt = {false, true, false, NULL, NULL};

static const char *VERSION = "rcc 0.2.0 (Raicho C compiler)";

static void usage(void) {
  fputs("usage: rcc [options] file...\n"
        "  -o FILE        output file (default a.out / a.exe)\n"
        "  -c             compile to an object file\n"
        "  -S             write Raicho IR text (.rcht)\n"
        "  -emit-rchb     write Raicho IR binary (.rchb)\n"
        "  -E             preprocess only\n"
        "  -M / -MD       print dependencies\n"
        "  -I DIR, -isystem DIR, -D N[=V], -U N, -include FILE\n"
        "  -O0..-O3, -Os  optimisation level (maps to Raicho pipelines O0, FAST, FULL, MAX)\n"
        "  -g             debug info (DWARF / CodeView line tables)\n"
        "  -target T      x86_64-linux, x86_64-windows, aarch64-linux, riscv64-linux, x86_64-macos, aarch64-macos\n"
        "  -fPIC, -fno-pic, -w, -Wall, -std=...   accepted\n"
        "  --kernel       freestanding object: no unwind tables, no debug info\n"
        "  -l LIB, -L DIR link through the system C compiler (when the built-in linker is not enough)\n"
        "  --version\n", stderr);
}

static const char *host_target(void) {
#if defined(_WIN32)
  return "x86_64-windows";
#elif defined(__APPLE__) && defined(__aarch64__)
  return "aarch64-macos";
#elif defined(__APPLE__)
  return "x86_64-macos";
#elif defined(__aarch64__)
  return "aarch64-linux";
#elif defined(__riscv)
  return "riscv64-linux";
#else
  return "x86_64-linux";
#endif
}

static void set_target(const char *name) {
  if (!strcmp(name, "x86_64-linux") || !strcmp(name, "x86_64-linux-gnu")) { tgt = (Target){"x86_64-linux", OS_LINUX, ARCH_X64, 8, 4, true}; }
  else if (!strcmp(name, "x86_64-windows") || !strcmp(name, "x86_64-w64-mingw32") || !strcmp(name, "x86_64-windows-msvc")) { tgt = (Target){"x86_64-windows", OS_WINDOWS, ARCH_X64, 4, 2, true}; }
  else if (!strcmp(name, "aarch64-linux") || !strcmp(name, "aarch64-linux-gnu")) { tgt = (Target){"aarch64-linux", OS_LINUX, ARCH_A64, 8, 4, false}; }
  else if (!strcmp(name, "riscv64-linux") || !strcmp(name, "riscv64-linux-gnu")) { tgt = (Target){"riscv64-linux", OS_LINUX, ARCH_RV64, 8, 4, false}; }
  else if (!strcmp(name, "x86_64-macos") || !strcmp(name, "x86_64-apple-darwin")) { tgt = (Target){"x86_64-macos", OS_MACOS, ARCH_X64, 8, 4, true}; }
  else if (!strcmp(name, "aarch64-macos") || !strcmp(name, "arm64-macos") || !strcmp(name, "aarch64-apple-darwin")) { tgt = (Target){"aarch64-macos", OS_MACOS, ARCH_A64, 8, 4, true}; }
  else fatal("unsupported target '%s'", name);
}

static void def(const char *n, const char *v) { pp_define(n, v); }
static void defi(const char *n, long long v) { char b[64]; snprintf(b, sizeof b, "%lld", v); pp_define(n, b); }

static void predefined(void) {
  bool lp64 = tgt.long_size == 8;
  def("__STDC__", "1"); if (opt_std_version) def("__STDC_VERSION__", opt_std_version); def("__STDC_HOSTED__", opt_freestanding ? "0" : "1");
  if (opt_strict_ansi) def("__STRICT_ANSI__", "1");
  def("__STDC_UTF_16__", "1"); def("__STDC_UTF_32__", "1"); def("__STDC_NO_THREADS__", "1");
  def("__STDC_NO_COMPLEX__", "1");
  def("__rcc__", "1"); def("__RCC__", "1"); def("__raicho__", "1");
  def("__CHAR_BIT__", "8");
  def("__BYTE_ORDER__", "__ORDER_LITTLE_ENDIAN__"); def("__ORDER_LITTLE_ENDIAN__", "1234"); def("__ORDER_BIG_ENDIAN__", "4321");
  def("__LITTLE_ENDIAN__", "1");
  def("__SIZEOF_INT__", "4"); def("__SIZEOF_SHORT__", "2"); def("__SIZEOF_LONG_LONG__", "8"); def("__SIZEOF_INT128__", "16");
  def("__SIZEOF_FLOAT__", "4"); def("__SIZEOF_DOUBLE__", "8"); def("__SIZEOF_LONG_DOUBLE__", "8");
  def("__SIZEOF_POINTER__", "8"); def("__SIZEOF_SIZE_T__", "8"); def("__SIZEOF_WCHAR_T__", tgt.wchar_size == 2 ? "2" : "4");
  def("__SIZEOF_PTRDIFF_T__", "8");
  def("__SIZEOF_LONG__", lp64 ? "8" : "4");
  def("__INT_MAX__", "2147483647"); def("__SCHAR_MAX__", "127"); def("__SHRT_MAX__", "32767");
  def("__LONG_LONG_MAX__", "9223372036854775807LL"); def("__LONG_MAX__", lp64 ? "9223372036854775807L" : "2147483647L");
  def("__INT8_TYPE__", "signed char"); def("__INT16_TYPE__", "short"); def("__INT32_TYPE__", "int"); def("__INT64_TYPE__", lp64 ? "long" : "long long");
  def("__UINT8_TYPE__", "unsigned char"); def("__UINT16_TYPE__", "unsigned short"); def("__UINT32_TYPE__", "unsigned int");
  def("__UINT64_TYPE__", lp64 ? "unsigned long" : "unsigned long long");
  def("__INTMAX_TYPE__", lp64 ? "long" : "long long"); def("__UINTMAX_TYPE__", lp64 ? "unsigned long" : "unsigned long long");
  def("__SIZE_TYPE__", lp64 ? "unsigned long" : "unsigned long long");
  def("__PTRDIFF_TYPE__", lp64 ? "long" : "long long");
  def("__INTPTR_TYPE__", lp64 ? "long" : "long long"); def("__UINTPTR_TYPE__", lp64 ? "unsigned long" : "unsigned long long");
  def("__WCHAR_TYPE__", tgt.wchar_size == 2 ? "unsigned short" : "int");
  def("__WINT_TYPE__", tgt.wchar_size == 2 ? "unsigned short" : "unsigned int");
  def("__CHAR16_TYPE__", "unsigned short"); def("__CHAR32_TYPE__", "unsigned int");
  def("__INT_LEAST8_TYPE__", "signed char"); def("__INT_FAST8_TYPE__", "signed char");
  def("__USER_LABEL_PREFIX__", tgt.os == OS_MACOS ? "_" : "");
  def("__GNUC__", "4"); def("__GNUC_MINOR__", "2"); def("__GNUC_PATCHLEVEL__", "1");
  def("__VERSION__", "\"rcc 0.1\"");
  def("__OPTIMIZE__", "1");
  def("__NO_INLINE__", "1");
  def("__FLT_EVAL_METHOD__", "0");
  def("__FLT_MAX__", "3.40282346638528859812e+38F"); def("__FLT_MIN__", "1.17549435082228750797e-38F"); def("__FLT_EPSILON__", "1.19209289550781250000e-7F");
  def("__DBL_MAX__", "1.79769313486231570815e+308"); def("__DBL_MIN__", "2.22507385850720138309e-308"); def("__DBL_EPSILON__", "2.22044604925031308085e-16");
  def("__FLT_DIG__", "6"); def("__DBL_DIG__", "15"); def("__FLT_MANT_DIG__", "24"); def("__DBL_MANT_DIG__", "53");
  def("__LDBL_MAX__", "1.79769313486231570815e+308L"); def("__LDBL_MIN__", "2.22507385850720138309e-308L"); def("__LDBL_EPSILON__", "2.22044604925031308085e-16L");
  def("__LDBL_DIG__", "15"); def("__LDBL_MANT_DIG__", "53");
  def("__FLT_RADIX__", "2"); def("__DBL_MAX_EXP__", "1024"); def("__FLT_MAX_EXP__", "128"); def("__DBL_MIN_EXP__", "(-1021)"); def("__FLT_MIN_EXP__", "(-125)");
  def("__DBL_MAX_10_EXP__", "308"); def("__FLT_MAX_10_EXP__", "38"); def("__DBL_MIN_10_EXP__", "(-307)"); def("__FLT_MIN_10_EXP__", "(-37)");
  def("__DBL_DECIMAL_DIG__", "17"); def("__FLT_DECIMAL_DIG__", "9"); def("__DECIMAL_DIG__", "17");
  def("__LDBL_MAX_EXP__", "1024"); def("__LDBL_MIN_EXP__", "(-1021)"); def("__LDBL_DECIMAL_DIG__", "17");
  if (lp64) { def("__LP64__", "1"); def("_LP64", "1"); }
  if (tgt.arch == ARCH_X64) { def("__x86_64__", "1"); def("__x86_64", "1"); def("__amd64__", "1"); def("__amd64", "1"); }
  if (tgt.arch == ARCH_A64) { def("__aarch64__", "1"); def("__arm64__", "1"); if (tgt.os == OS_MACOS) def("__ARM_64BIT_STATE", "1"); }
  if (tgt.arch == ARCH_RV64) { def("__riscv", "1"); def("__riscv_xlen", "64"); }
  if (tgt.os == OS_LINUX) { def("__linux__", "1"); def("__linux", "1"); def("__gnu_linux__", "1"); def("__unix__", "1"); def("__unix", "1"); def("__ELF__", "1"); }
  if (tgt.os == OS_WINDOWS) { def("_WIN32", "1"); def("_WIN64", "1"); def("__WIN32__", "1"); def("__WIN64__", "1"); def("WIN32", "1"); def("__MINGW32__", "1"); def("__MINGW64__", "1");
    def("__cdecl", ""); def("_cdecl", ""); def("__stdcall", ""); def("_stdcall", ""); def("__fastcall", ""); def("_fastcall", ""); def("__thiscall", ""); def("_thiscall", ""); def("__vectorcall", ""); def("_vectorcall", ""); }
  if (tgt.os == OS_MACOS) { def("__APPLE__", "1"); def("__MACH__", "1"); def("__APPLE_CC__", "1"); def("__unix__", "1"); }
  if (!tgt.char_signed) def("__CHAR_UNSIGNED__", "1");
  defi("__ATOMIC_RELAXED", 0); defi("__ATOMIC_CONSUME", 1); defi("__ATOMIC_ACQUIRE", 2); defi("__ATOMIC_RELEASE", 3);
  defi("__ATOMIC_ACQ_REL", 4); defi("__ATOMIC_SEQ_CST", 5);
  def("__extension__", "");
}

static const char *prelude_src =
  "void *__builtin_memcpy(void *, const void *, __SIZE_TYPE__) __asm__(\"memcpy\");\n"
  "void *__builtin_memmove(void *, const void *, __SIZE_TYPE__) __asm__(\"memmove\");\n"
  "void *__builtin_memset(void *, int, __SIZE_TYPE__) __asm__(\"memset\");\n"
  "int __builtin_memcmp(const void *, const void *, __SIZE_TYPE__) __asm__(\"memcmp\");\n"
  "__SIZE_TYPE__ __builtin_strlen(const char *) __asm__(\"strlen\");\n"
  "int __builtin_strcmp(const char *, const char *) __asm__(\"strcmp\");\n"
  "int __builtin_strncmp(const char *, const char *, __SIZE_TYPE__) __asm__(\"strncmp\");\n"
  "char *__builtin_strcpy(char *, const char *) __asm__(\"strcpy\");\n"
  "char *__builtin_strncpy(char *, const char *, __SIZE_TYPE__) __asm__(\"strncpy\");\n"
  "char *__builtin_strcat(char *, const char *) __asm__(\"strcat\");\n"
  "char *__builtin_strchr(const char *, int) __asm__(\"strchr\");\n"
  "void *__builtin_malloc(__SIZE_TYPE__) __asm__(\"malloc\");\n"
  "void __builtin_free(void *) __asm__(\"free\");\n"
  "void __builtin_abort(void) __attribute__((noreturn)) __asm__(\"abort\");\n"
  "void __builtin_exit(int) __attribute__((noreturn)) __asm__(\"exit\");\n"
  "int __builtin_abs(int) __asm__(\"abs\");\n"
  "long __builtin_labs(long) __asm__(\"labs\");\n"
  "int __builtin_printf(const char *, ...) __asm__(\"printf\");\n"
  "int __builtin_puts(const char *) __asm__(\"puts\");\n"
  "int __builtin_putchar(int) __asm__(\"putchar\");\n"
  "double __builtin_sin(double) __asm__(\"sin\");\n"
  "double __builtin_cos(double) __asm__(\"cos\");\n"
  "double __builtin_pow(double, double) __asm__(\"pow\");\n"
  "double __builtin_exp(double) __asm__(\"exp\");\n"
  "double __builtin_log(double) __asm__(\"log\");\n"
  "double __builtin_fmod(double, double) __asm__(\"fmod\");\n"
  "double __builtin_ceil_(double) __asm__(\"ceil\");\n"
  "#include <__rcc_builtins.h>\n";

static const char *exe_dir(const char *argv0) {
  char *p = xstrdup(argv0);
  char *s = strrchr(p, '/');
#ifdef _WIN32
  char *b = strrchr(p, '\\');
  if (b && (!s || b > s)) s = b;
#endif
  if (!s) return ".";
  *s = 0;
  return p;
}

static bool is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }

static int write_cb(void *ctx, const void *d, size_t n) { return fwrite(d, 1, n, (FILE *)ctx) == n ? 0 : 1; }

static const char *replace_ext(const char *path, const char *ext) {
  const char *slash = strrchr(path, '/');
  const char *dot = strrchr(path, '.');
  const char *base = slash ? slash + 1 : path;
  size_t n;
  if (!dot || dot < base) n = strlen(path); else n = (size_t)(dot - path);
  return xfmt("%.*s%s", (int)n, path, ext);
}
static const char *base_name(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }

static bool ends_with(const char *s, const char *suf) { size_t a = strlen(s), b = strlen(suf); return a >= b && !strcmp(s + a - b, suf); }

static bool nosysinc;
/* the C library headers of the system, found where the platform keeps them */
static void add_system_includes(void) {
  const char *arch = tgt.arch == ARCH_X64 ? "x86_64" : tgt.arch == ARCH_A64 ? "aarch64" : "riscv64";
  const char *host = host_target();
  bool same_arch = !strncmp(host, arch, strlen(arch));
  const char *cand[8];
  int n = 0, k;
  if (tgt.os == OS_WINDOWS) {
    if (is_dir("/usr/share/mingw-w64/include")) cand[n++] = "/usr/share/mingw-w64/include";
    else if (is_dir("/usr/x86_64-w64-mingw32/include")) cand[n++] = "/usr/x86_64-w64-mingw32/include";
  } else if (tgt.os == OS_LINUX) {
    if (same_arch) {
      cand[n++] = "/usr/local/include";
      cand[n++] = xfmt("/usr/include/%s-linux-gnu", arch);
      cand[n++] = "/usr/include";
    } else {
      cand[n++] = xfmt("/usr/%s-linux-gnu/include", arch);
    }
  } else if (tgt.os == OS_MACOS) {
    cand[n++] = "/usr/local/include";
    cand[n++] = "/usr/include";
  }
  for (k = 0; k < n; k++) if (is_dir(cand[k])) pp_add_include(cand[k], 1);
}

static Vec *g_defs;
static int units_compiled;
static void setup_macros(void) {
  int i;
  predefined();
  for (i = 0; i < g_defs->n; i++) {
    const char *d = g_defs->d[i];
    if (d[0] == 'D') {
      char *eq = strchr(d + 1, '=');
      if (eq) { char *name = xstrndup(d + 1, (size_t)(eq - d - 1)); pp_define(name, eq + 1); }
      else pp_define(d + 1, "1");
    } else pp_undef(d + 1);
  }
}

static const char *g_dep_base, *g_dep_target;
static rch_module *compile_c(const char *path, bool dump_pp, FILE *ppout, const char *dep_target, bool deps_only) {
  Tok *t;
  rch_module *m;
  if (units_compiled++) { pp_reset(); decl_reset(); gen_reset(); setup_macros(); nerrors = 0; }
  t = preprocess_file(path);
  if (!t) { fprintf(stderr, "rcc: error: cannot read '%s': %s\n", path, strerror(errno)); return NULL; }
  if (nerrors) return NULL;
  if (deps_only) { pp_dump_deps(stdout, dep_opt.target ? dep_opt.target : dep_target, dep_opt.sys_ok, dep_opt.phony); return NULL; }
  if (dep_opt.on) {
    const char *df = dep_opt.file ? dep_opt.file : replace_ext(g_dep_base ? g_dep_base : base_name(path), ".d");
    FILE *f = fopen(df, "w");
    if (!f) fprintf(stderr, "rcc: warning: cannot write dependency file '%s'\n", df);
    else { pp_dump_deps(f, dep_opt.target ? dep_opt.target : g_dep_target ? g_dep_target : replace_ext(base_name(path), ".o"), dep_opt.sys_ok, dep_opt.phony); fclose(f); }
  }
  if (dump_pp) { pp_output_text(ppout, t); return NULL; }
  parse_unit(t);
  if (nerrors) return NULL;
  m = codegen_unit(path, opt_debug);
  if (nerrors) return NULL;
  return m;
}

static Vec g_tmpfiles;
static const char *shell_quote(const char *a) {
  size_t n = strlen(a), k = 0, i;
  char *r = xmalloc(n * 4 + 3);
  r[k++] = '\'';
  for (i = 0; i < n; i++) { if (a[i] == '\'') { memcpy(r + k, "'\\''", 4); k += 4; } else r[k++] = a[i]; }
  r[k++] = '\'';
  r[k] = 0;
  return r;
}
/* .s/.S files: assembled by the built-in x86_64 assembler; other targets fall back to the system toolchain */
static char *read_text_file(const char *path) {
  FILE *f = fopen(path, "rb");
  char *buf;
  long n;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  buf = xmalloc((size_t)n + 1);
  if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); return NULL; }
  buf[n] = 0;
  fclose(f);
  return buf;
}
/* returns 0 on success, 1 on error, -1 when the built-in assembler does not handle this target */
static int assemble_builtin(const char *src, const char *objpath) {
  char *text;
  XObj xo;
  char err[256];
  rch_obj *o;
  int i, *symmap;
  FILE *of;
  bool cpp = ends_with(src, ".S") || ends_with(src, ".sx");
  if (tgt.arch != ARCH_X64) return -1;
  if (cpp) {
    char *mem = NULL;
    size_t memlen = 0;
    FILE *ms;
    Tok *t;
    if (units_compiled++) { pp_reset(); decl_reset(); gen_reset(); setup_macros(); nerrors = 0; }
    pp_define("__ASSEMBLER__", "1");
    lex_asm_mode = true;
    t = preprocess_file(src);
    lex_asm_mode = false;
    if (!t || nerrors) { fprintf(stderr, "rcc: error: cannot preprocess '%s'\n", src); return 1; }
    ms = open_memstream(&mem, &memlen);
    pp_output_text(ms, t);
    fclose(ms);
    text = mem;
  } else {
    text = read_text_file(src);
    if (!text) { fprintf(stderr, "rcc: error: cannot read '%s'\n", src); return 1; }
  }
  if (!x86_assemble_obj(text, &xo, err, sizeof err)) { fprintf(stderr, "rcc: error: %s: %s\n", src, err); return 1; }
  o = rch_obj_create(0, tgt.os == OS_WINDOWS ? 1 : tgt.os == OS_MACOS ? 2 : 0);
  for (i = 0; i < xo.nsecs; i++) {
    int s = rch_obj_section(o, xo.secs[i].name, xo.secs[i].kind, xo.secs[i].flags, xo.secs[i].align);
    rch_obj_section_data(o, s, xo.secs[i].data, xo.secs[i].len, xo.secs[i].bss);
  }
  if (tgt.os == OS_LINUX) { /* no executable stack requested */
    bool have = false;
    for (i = 0; i < xo.nsecs; i++) if (!strcmp(xo.secs[i].name, ".note.GNU-stack")) have = true;
    if (!have) { int s2 = rch_obj_section(o, ".note.GNU-stack", 7, 0, 1); rch_obj_section_data(o, s2, NULL, 0, 0); }
  }
  symmap = xmalloc(sizeof(int) * ((size_t)xo.nsyms + 1));
  /* locals first (ELF requires them before the globals) */
  { int pass, k = 0;
    for (pass = 0; pass < 2; pass++)
      for (i = 0; i < xo.nsyms; i++)
        if ((xo.syms[i].bind == 0) == (pass == 0)) {
          symmap[i] = rch_obj_symbol(o, xo.syms[i].name, xo.syms[i].sec, xo.syms[i].value, xo.syms[i].size, xo.syms[i].bind, xo.syms[i].type, xo.syms[i].vis);
          k++;
        }
    (void)k; }
  for (i = 0; i < xo.nrels; i++) rch_obj_reloc(o, xo.rels[i].sec, xo.rels[i].off, xo.rels[i].kind, symmap[xo.rels[i].sym], xo.rels[i].addend);
  of = fopen(objpath, "wb");
  if (!of) { fprintf(stderr, "rcc: error: cannot write '%s'\n", objpath); return 1; }
  rch_obj_write(o, write_cb, of);
  fclose(of);
  rch_obj_free(o);
  return 0;
}

/* .s/.S files are assembled by the system toolchain (non-x86_64 targets) */
static int assemble_file(const char *src, const char *obj, Vec *ipaths, Vec *defs) {
  const char *cands[] = {getenv("CC"), "cc", "gcc", "clang", NULL};
  int ci, k;
  for (ci = 0; ci < 4; ci++) {
    char cmd[4096];
    size_t l;
    if (!cands[ci] || !cands[ci][0]) continue;
    snprintf(cmd, sizeof cmd, "%s -c -x assembler-with-cpp %s -o %s", cands[ci], shell_quote(src), shell_quote(obj));
    for (k = 0; k < ipaths->n; k++) { l = strlen(cmd); snprintf(cmd + l, sizeof cmd - l, " -I%s", shell_quote(ipaths->d[k])); }
    for (k = 0; k < defs->n; k++) { l = strlen(cmd); snprintf(cmd + l, sizeof cmd - l, " -%c%s", ((char *)defs->d[k])[0], shell_quote((char *)defs->d[k] + 1)); }
    if (system(cmd) == 0) return 0;
  }
  return 1;
}


/* ---- built-in static linking (ELF targets): no system linker involved ---- */
static const char *g_libdir_hint;
static bool g_rcc_libc, g_nostdlib;
static const char *g_exedir;
static char g_link_err[512];
static unsigned char *slurp(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  unsigned char *b;
  long n;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = xmalloc((size_t)n + 1);
  if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); return NULL; }
  fclose(f);
  *len = (size_t)n;
  return b;
}
static bool file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (f) { fclose(f); return true; } return false; }

/* returns 0 on success, 1 on a link error (message printed), -1 when the built-in linker cannot take this command line */
static int builtin_link(rch_obj *obj, const char *outpath, Vec *ldflags, bool quiet) {
  Vec libdirs = {0}, names = {0};
  rch_link_input *in;
  int i, nin = 0, ret = 1;
  char err[512] = "";
  rch_obj *merged = NULL;
  FILE *f;
  struct memb { char *buf; size_t len; } mb = {0};
  bool shared = false;
  if (tgt.os != OS_LINUX && !(tgt.os == OS_WINDOWS && tgt.arch == ARCH_X64)) return -1;
  if (tgt.os == OS_LINUX) { const char *e = tgt.arch == ARCH_X64 ? "x86_64" : tgt.arch == ARCH_A64 ? "aarch64" : "riscv64"; (void)e; }
  in = xmalloc(sizeof *in * (size_t)(ldflags->n + 8));
  for (i = 0; i < ldflags->n; i++) {
    const char *a = ldflags->d[i];
    if (!strncmp(a, "-L", 2)) { VPUSH(libdirs, a + 2); continue; }
  }
  if (g_exedir) VPUSH(libdirs, g_exedir);
  if (g_libdir_hint) VPUSH(libdirs, g_libdir_hint);
  if (obj) {
    FILE *ms = open_memstream(&mb.buf, &mb.len);
    rch_obj_write(obj, write_cb, ms);
    fclose(ms);
    in[nin].name = "<rcc>"; in[nin].data = (const unsigned char *)mb.buf; in[nin].len = mb.len; nin++;
  }
  for (i = 0; i < ldflags->n; i++) {
    const char *a = ldflags->d[i];
    if (!strncmp(a, "-L", 2)) continue;
    if (!strcmp(a, "-shared")) { if (tgt.os != OS_LINUX) { ret = -1; goto done; } shared = true; continue; }
    if (!strcmp(a, "-static") || !strcmp(a, "-no-pie") || !strcmp(a, "-pie") || !strcmp(a, "-s") || !strcmp(a, "-nostdlib") ||
        !strcmp(a, "-nostartfiles") || !strcmp(a, "-nodefaultlibs") || !strcmp(a, "-static-libgcc") || !strcmp(a, "-pthread") ||
        !strcmp(a, "-Bstatic") || !strcmp(a, "-rdynamic")) continue;
    if (!strncmp(a, "-l", 2)) {
      const char *lib = a[2] ? a + 2 : NULL;
      int k, found = 0;
      if (!lib) { quiet = true; ret = -1; goto done; }
      for (k = 0; k < libdirs.n && !found; k++) {
        const char *p = xfmt("%s/lib%s.a", (char *)libdirs.d[k], lib);
        size_t n;
        unsigned char *b = file_exists(p) ? slurp(p, &n) : NULL;
        if (b) { in[nin].name = xstrdup(p); in[nin].data = b; in[nin].len = n; nin++; found = 1; }
      }
      if (!found && tgt.os == OS_WINDOWS) continue;
      if (!found && (!strcmp(lib, "m") || !strcmp(lib, "c") || !strcmp(lib, "pthread") || !strcmp(lib, "dl") || !strcmp(lib, "rt") || !strcmp(lib, "gcc"))) continue;
      if (!found) { ret = -1; goto done; }
      continue;
    }
    if (a[0] == '-') { ret = -1; goto done; } /* -shared, -Wl,..., -z, ...: needs the system linker */
    if (ends_with(a, ".so") || ends_with(a, ".dll") || ends_with(a, ".dylib") || ends_with(a, ".lib")) { ret = -1; goto done; }
    {
      size_t n;
      unsigned char *b = slurp(a, &n);
      if (!b) { fprintf(stderr, "rcc: error: cannot read '%s'\n", a); ret = 1; goto done; }
      in[nin].name = a; in[nin].data = b; in[nin].len = n; nin++;
    }
  }
  if (g_rcc_libc && !g_nostdlib && !shared) {
    int k;
    for (k = 0; k < libdirs.n; k++) {
      const char *p = xfmt(tgt.os == OS_WINDOWS ? "%s/crt_win.o" : tgt.arch == ARCH_A64 ? "%s/libc-aarch64.a" : tgt.arch == ARCH_RV64 ? "%s/libc-riscv64.a" : "%s/libc.a", (char *)libdirs.d[k]);
      size_t n;
      unsigned char *b = file_exists(p) ? slurp(p, &n) : NULL;
      if (b) { in[nin].name = xstrdup(p); in[nin].data = b; in[nin].len = n; nin++; break; }
    }
  }
  if (rch_link_inputs(in, (size_t)nin, &merged, err, sizeof err) != RCH_OK || !merged) {
    if (!g_rcc_libc) { snprintf(g_link_err, sizeof g_link_err, "%s", err[0] ? err : "built-in linker failed"); ret = -1; goto done; }
    if (!quiet) fprintf(stderr, "rcc: link error: %s\n", err[0] ? err : "built-in linker failed");
    ret = 1; goto done;
  }
  f = fopen(outpath, "wb");
  if (!f) { fprintf(stderr, "rcc: error: cannot write '%s'\n", outpath); goto done; }
  err[0] = 0;
  if ((shared ? rch_obj_write_so(merged, NULL, write_cb, f, err, sizeof err) : rch_obj_write_exe(merged, tgt.os == OS_WINDOWS ? RCH_EXE_PE : RCH_EXE_ELF, NULL, write_cb, f, err, sizeof err)) != RCH_OK) {
    fclose(f); remove(outpath);
    if (!g_rcc_libc) { snprintf(g_link_err, sizeof g_link_err, "%s", err[0] ? err : "built-in linker failed"); ret = -1; goto done; }
    if (!quiet) fprintf(stderr, "rcc: link error: %s\n", err[0] ? err : "built-in linker failed");
    ret = 1; goto done;
  }
  fclose(f);
#ifndef _WIN32
  chmod(outpath, 0755);
#endif
  ret = 0;
done:
  if (merged) rch_obj_free(merged);
  return ret;
}

/* link through the system C compiler: write an object and let cc finish the job */
static int system_link(rch_obj *obj, const char *o, Vec *ldflags) {
  const char *tmpo = xfmt("%s.rcc.o", o);
  const char *cands[] = {getenv("CC"), "cc", "gcc", "clang", NULL};
  FILE *of = obj ? fopen(tmpo, "wb") : NULL;
  int ci, k;
  if (obj) {
    if (!of) fatal("cannot write '%s'", tmpo);
    rch_obj_write(obj, write_cb, of);
    fclose(of);
  }
  for (ci = 0; ci < 4; ci++) {
    char cmd[4096];
    int r;
    if (!cands[ci] || !cands[ci][0]) continue;
    snprintf(cmd, sizeof cmd, "%s %s%s%s -o '%s'", cands[ci], obj ? "'" : "", obj ? tmpo : "", obj ? "'" : "", o);
    for (k = 0; k < ldflags->n; k++) { size_t l = strlen(cmd); snprintf(cmd + l, sizeof cmd - l, " '%s'", (char *)ldflags->d[k]); }
    { size_t l = strlen(cmd); snprintf(cmd + l, sizeof cmd - l, " -lm%s", cands[ci + 1] ? " 2>/dev/null" : ""); }
    r = system(cmd);
    if (r == 0) { if (obj) remove(tmpo); return 0; }
  }
  if (obj) remove(tmpo);
  return 1;
}

static int rcc_main_impl(int argc, char **argv) {
  const char *out = NULL;
  Vec inputs = {0}, objs = {0}, libdirs = {0}, libs = {0}, forced = {0}, ldflags = {0};
  bool c_only = false, emit_ir = false, emit_rchb = false, pp_only = false, mdeps = false, kernel = false, no_unwind = false;
  int olevel = 1, i;
  const char *target = NULL;
  const char *incdir = NULL;
  Vec ipaths = {0}, spaths = {0}, defs = {0};
  bool nostdinc = false;
  int lang = 0, n_linkobjs = 0;
  Vec asm_inputs = {0};
  bool no_auto_libc = false;
  (void)libdirs; (void)libs; (void)objs;

  for (i = 1; i < argc; i++) {
    const char *a = argv[i];
    if (!strcmp(a, "--version") || !strcmp(a, "-v") ) { puts(VERSION); if (argc == 2) return 0; continue; }
    if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
    if (!strcmp(a, "-dumpmachine")) { set_target(target ? target : host_target()); puts(tgt.os == OS_WINDOWS ? "x86_64-w64-mingw32" : tgt.os == OS_MACOS ? (tgt.arch == ARCH_A64 ? "arm64-apple-darwin" : "x86_64-apple-darwin") : tgt.arch == ARCH_A64 ? "aarch64-linux-gnu" : tgt.arch == ARCH_RV64 ? "riscv64-linux-gnu" : "x86_64-linux-gnu"); return 0; }
    if (!strcmp(a, "-dumpversion")) { puts("4.2.1"); return 0; }
    if (!strcmp(a, "-o") && i + 1 < argc) { out = argv[++i]; continue; }
    if (!strncmp(a, "-o", 2) && a[2]) { out = a + 2; continue; }
    if (!strcmp(a, "-c")) { c_only = true; continue; }
    if (!strcmp(a, "-S")) { emit_ir = true; continue; }
    if (!strcmp(a, "-emit-rchb")) { emit_rchb = true; continue; }
    if (!strcmp(a, "-E")) { pp_only = true; continue; }
    if (!strcmp(a, "-M") || !strcmp(a, "-MM")) { mdeps = true; dep_opt.sys_ok = !strcmp(a, "-M"); continue; }
    if (!strcmp(a, "-MD") || !strcmp(a, "-MMD")) { dep_opt.on = true; dep_opt.sys_ok = !strcmp(a, "-MD"); continue; }
    if (!strcmp(a, "-MP")) { dep_opt.phony = true; continue; }
    if (!strcmp(a, "-MG")) continue;
    if (!strcmp(a, "-MF") && i + 1 < argc) { dep_opt.file = argv[++i]; continue; }
    if (!strncmp(a, "-MF", 3) && a[3]) { dep_opt.file = a + 3; continue; }
    if ((!strcmp(a, "-MT") || !strcmp(a, "-MQ")) && i + 1 < argc) { dep_opt.target = argv[++i]; continue; }
    if (!strncmp(a, "-I", 2)) { VPUSH(ipaths, a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "")); continue; }
    if (!strcmp(a, "-isystem") || !strcmp(a, "-idirafter") || !strcmp(a, "-iquote")) { if (i + 1 < argc) VPUSH(spaths, argv[++i]); continue; }
    if (!strncmp(a, "-D", 2)) { VPUSH(defs, xfmt("D%s", a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : ""))); continue; }
    if (!strncmp(a, "-U", 2)) { VPUSH(defs, xfmt("U%s", a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : ""))); continue; }
    if (!strcmp(a, "-include") && i + 1 < argc) { VPUSH(forced, argv[++i]); continue; }
    if (!strcmp(a, "-nostdlibinc")) { nosysinc = true; continue; }
    if (!strcmp(a, "-frcc-libc")) { g_rcc_libc = true; continue; }
    if (!strcmp(a, "-fno-rcc-libc")) { g_rcc_libc = false; no_auto_libc = true; continue; }
    if (!strcmp(a, "-nostdinc")) { nostdinc = true; continue; }
    if (!strcmp(a, "-g") || !strcmp(a, "-g1") || !strcmp(a, "-g2") || !strcmp(a, "-g3") || !strcmp(a, "-ggdb")) { opt_debug = true; continue; }
    if (!strcmp(a, "-g0")) { opt_debug = false; continue; }
    if (a[0] == '-' && a[1] == 'O') { olevel = a[2] == '0' ? 0 : a[2] == '1' ? 1 : a[2] == '2' ? 2 : a[2] == '3' ? 3 : a[2] == 's' || a[2] == 'z' ? 2 : a[2] == 0 ? 1 : 1; continue; }
    if (!strcmp(a, "-target") || !strcmp(a, "--target")) { if (i + 1 < argc) target = argv[++i]; continue; }
    if (!strncmp(a, "--target=", 9)) { target = a + 9; continue; }
    if (!strcmp(a, "--kernel")) { kernel = true; continue; }
    if (!strcmp(a, "-ffreestanding")) { opt_freestanding = true; continue; }
    if (!strcmp(a, "-fhosted")) { opt_freestanding = false; continue; }
    if (!strcmp(a, "-fno-asynchronous-unwind-tables") || !strcmp(a, "-fno-unwind-tables") || !strcmp(a, "--no-unwind")) { no_unwind = true; continue; }
    if (!strcmp(a, "-fsigned-char")) { opt_char_signed = 1; continue; }
    if (!strcmp(a, "-funsigned-char")) { opt_char_signed = 0; continue; }
    if (!strcmp(a, "-fvisibility=hidden") || !strcmp(a, "-fvisibility=internal")) { opt_default_vis = 1; continue; }
    if (!strcmp(a, "-fvisibility=default")) { opt_default_vis = 0; continue; }
    if (!strcmp(a, "-fvisibility=protected")) { opt_default_vis = 2; continue; }
    if (!strncmp(a, "-fopenmp", 8) || !strncmp(a, "-fsanitize", 10)) { fprintf(stderr, "rcc: warning: '%s' is not supported and has no effect\n", a); continue; }
    if (!strcmp(a, "-w")) { opt_nowarn = true; continue; }
    if (!strcmp(a, "-Werror")) { opt_werror = true; continue; }
    if (!strcmp(a, "-Wno-error")) { opt_werror = false; continue; }
    if (!strcmp(a, "-pedantic-errors")) { opt_werror = true; continue; }
    if (!strcmp(a, "-ansi")) { opt_std_version = NULL; opt_strict_ansi = true; continue; }
    if (!strncmp(a, "-std=", 5)) {
      const char *v = a + 5;
      bool gnu = !strncmp(v, "gnu", 3);
      const char *n = gnu ? v + 3 : !strncmp(v, "iso9899:", 8) ? v + 8 : !strncmp(v, "c", 1) ? v + 1 : v;
      opt_strict_ansi = !gnu;
      if (!strcmp(n, "89") || !strcmp(n, "90") || !strcmp(n, "1990")) opt_std_version = NULL;
      else if (!strcmp(n, "99") || !strcmp(n, "9x") || !strcmp(n, "1999")) opt_std_version = "199901L";
      else if (!strcmp(n, "11") || !strcmp(n, "1x") || !strcmp(n, "2011")) opt_std_version = "201112L";
      else if (!strcmp(n, "17") || !strcmp(n, "18") || !strcmp(n, "2017") || !strcmp(n, "2018")) opt_std_version = "201710L";
      else if (!strcmp(n, "2x") || !strcmp(n, "23") || !strcmp(n, "2y")) opt_std_version = "202311L";
      else if (!strcmp(n, "199409")) opt_std_version = "199409L";
      else if (!strncmp(v, "c++", 3) || !strncmp(v, "gnu++", 5)) fatal("C++ is not supported (option '%s')", a);
      else fprintf(stderr, "rcc: warning: unknown language standard '%s' ignored\n", v);
      continue;
    }
    if (!strcmp(a, "-m32") || !strcmp(a, "-mx32") || !strcmp(a, "-m16")) fatal("option '%s': 32-bit and 16-bit code generation is not supported", a);
    if (!strcmp(a, "-pthread")) { VPUSH(defs, "D_REENTRANT"); VPUSH(ldflags, a); continue; }
    if (!strcmp(a, "-nostdlib") || !strcmp(a, "-nodefaultlibs")) g_nostdlib = true;
    if (!strcmp(a, "-static") || !strcmp(a, "-shared") || !strcmp(a, "-static-pie") || !strcmp(a, "-pie") || !strcmp(a, "-no-pie") ||
        !strcmp(a, "-rdynamic") || !strcmp(a, "-nostdlib") || !strcmp(a, "-nostartfiles") || !strcmp(a, "-nodefaultlibs") ||
        !strcmp(a, "-s") || !strcmp(a, "-static-libgcc") || !strcmp(a, "-Bstatic") || !strcmp(a, "-Bdynamic") || !strcmp(a, "-symbolic") ||
        !strncmp(a, "-Wl,", 4) || !strncmp(a, "-fuse-ld=", 9) || !strncmp(a, "--sysroot=", 10)) {
      VPUSH(ldflags, a);
      continue;
    }
    if ((!strcmp(a, "--entry") || !strcmp(a, "-e")) && i + 1 < argc) { VPUSH(ldflags, xfmt("-Wl,-e,%s", argv[++i])); continue; }
    if (!strncmp(a, "--entry=", 8)) { VPUSH(ldflags, xfmt("-Wl,-e,%s", a + 8)); continue; }
    if (!strcmp(a, "-Xlinker") || !strcmp(a, "-z") || !strcmp(a, "-T") || !strcmp(a, "-u") || !strcmp(a, "-framework") || !strcmp(a, "-rpath") || !strcmp(a, "-arch")) {
      VPUSH(ldflags, a);
      if (i + 1 < argc) VPUSH(ldflags, argv[++i]);
      continue;
    }
    if (!strcmp(a, "-x") && i + 1 < argc) { const char *l = argv[++i]; lang = !strcmp(l, "none") ? 0 : !strncmp(l, "assembler", 9) ? 2 : !strcmp(l, "c") || !strcmp(l, "c-header") ? 1 : -1; if (lang < 0) fatal("language '%s' is not supported", l); continue; }
    if (!strncmp(a, "-x", 2) && a[2]) { lang = !strcmp(a + 2, "c") ? 1 : !strncmp(a + 2, "assembler", 9) ? 2 : 0; continue; }
    if (!strncmp(a, "-W", 2) || !strncmp(a, "-f", 2) || !strncmp(a, "-m", 2) || !strcmp(a, "-pipe") || !strcmp(a, "-pedantic") || !strcmp(a, "-undef") || !strcmp(a, "-P") || !strcmp(a, "-C")) {
      continue;
    }
    if (!strcmp(a, "-isysroot") || !strcmp(a, "-imacros") || !strcmp(a, "-iprefix") || !strcmp(a, "-iwithprefix")) { if (i + 1 < argc) i++; continue; }
    if (!strncmp(a, "-l", 2)) { VPUSH(ldflags, a); continue; }
    if (!strncmp(a, "-L", 2)) { VPUSH(ldflags, a); continue; }
    if (a[0] == '-' && a[1]) { fprintf(stderr, "rcc: warning: unknown option '%s' ignored\n", a); continue; }
    if (ends_with(a, ".o") || ends_with(a, ".obj") || ends_with(a, ".a") || ends_with(a, ".lib") || ends_with(a, ".so") || ends_with(a, ".dll") || ends_with(a, ".dylib")) { VPUSH(ldflags, a); n_linkobjs++; continue; }
    if (lang == 2 || ends_with(a, ".s") || ends_with(a, ".S") || ends_with(a, ".sx") || ends_with(a, ".asm")) { VPUSH(asm_inputs, a); continue; }
    VPUSH(inputs, a);
  }
  g_exedir = exe_dir(argv[0]);
  g_libdir_hint = xfmt("%s/../lib", g_exedir);
  set_target(target ? target : host_target());
  if (!no_auto_libc && !g_rcc_libc && tgt.os == OS_LINUX && (strcmp(tgt.name, host_target()) != 0 || !file_exists("/usr/include/stdio.h"))) {
    const char *lf = tgt.arch == ARCH_X64 ? "libc.a" : tgt.arch == ARCH_A64 ? "libc-aarch64.a" : "libc-riscv64.a";
    if (file_exists(xfmt("%s/%s", g_exedir, lf)) || file_exists(xfmt("%s/%s", g_libdir_hint, lf))) g_rcc_libc = true;
  }
  if (!no_auto_libc && !g_rcc_libc && tgt.os == OS_WINDOWS && tgt.arch == ARCH_X64 &&
      (file_exists(xfmt("%s/crt_win.o", g_exedir)) || file_exists(xfmt("%s/crt_win.o", g_libdir_hint)))) g_rcc_libc = true;
  if (asm_inputs.n) {
    int ak;
    for (ak = 0; ak < asm_inputs.n; ak++) {
      const char *src = asm_inputs.d[ak];
      const char *obj = c_only ? ((asm_inputs.n == 1 && !inputs.n && out) ? out : replace_ext(base_name(src), ".o"))
                               : xfmt("%s.%d.asm.rcc.o", out ? out : "a.out", ak);
      { int br = assemble_builtin(src, obj);
        if (br > 0) return 1;
        if (br < 0 && assemble_file(src, obj, &ipaths, &defs)) { fprintf(stderr, "rcc: error: assembling '%s' failed\n", src); return 1; } }
      if (!c_only) { VPUSH(ldflags, obj); VPUSH(g_tmpfiles, obj); n_linkobjs++; }
    }
    if (c_only && !inputs.n) return 0;
  }
  if (!inputs.n && ldflags.n && !c_only) {
    /* only objects/libraries: hand the link to the system toolchain */
    int has_obj = n_linkobjs > 0;
    if (has_obj) {
      int br = builtin_link(NULL, out ? out : "a.out", &ldflags, false);
      if (br >= 0) return br;
      if (system_link(NULL, out ? out : "a.out", &ldflags)) { if (g_link_err[0]) fprintf(stderr, "rcc: link error: %s\n", g_link_err); return 1; }
      return 0;
    }
  }
  if (!inputs.n) { usage(); return 1; }
  if (c_only && inputs.n > 1) {
    /* one object per source file */
    int rc = 0;
    for (i = 0; i < inputs.n; i++) {
      char **av = xmalloc(sizeof(char *) * (size_t)(argc + 1));
      int k, n = 0, j;
      for (k = 0; k < argc; k++) {
        bool is_input = false;
        for (j = 0; j < inputs.n; j++) if (argv[k] == inputs.d[j]) is_input = true;
        for (j = 0; j < asm_inputs.n; j++) if (argv[k] == asm_inputs.d[j]) is_input = true;
        if (is_input && argv[k] != inputs.d[i]) continue;
        if (out && !strcmp(argv[k], "-o")) { k++; continue; }
        av[n++] = argv[k];
      }
      av[n] = NULL;
      rc |= rcc_main_impl(n, av);
    }
    return rc;
  }

  set_target(target ? target : host_target());
  if (opt_char_signed >= 0) tgt.char_signed = opt_char_signed != 0;
  types_init();
  g_defs = &defs;
  pp_init();
  setup_macros();
  /* include directories */
  for (i = 0; i < ipaths.n; i++) pp_add_include(ipaths.d[i], 0);
  for (i = 0; i < spaths.n; i++) pp_add_include(spaths.d[i], 1);
  g_libdir_hint = xfmt("%s/../lib", exe_dir(argv[0]));
  if (!no_auto_libc && !g_rcc_libc && tgt.os == OS_LINUX && tgt.arch == ARCH_X64 && !file_exists("/usr/include/stdio.h") &&
      (file_exists(xfmt("%s/libc.a", exe_dir(argv[0]))) || file_exists(xfmt("%s/libc.a", g_libdir_hint)))) g_rcc_libc = true;
  if (g_rcc_libc) {
    if (!(tgt.os == OS_LINUX || (tgt.os == OS_WINDOWS && tgt.arch == ARCH_X64))) { fprintf(stderr, "rcc: warning: the built-in runtime exists for Linux and x86_64 Windows only; ignoring -frcc-libc\n"); g_rcc_libc = false; }
    else nosysinc = true;
  }
  if (!nostdinc) {
#ifdef RCC_INCDIR
    incdir = RCC_INCDIR;
#endif
    {
      const char *ed = exe_dir(argv[0]);
      const char *cand = xfmt("%s/../include", ed);
      const char *cand2 = xfmt("%s/include", ed);
      if (is_dir(cand) && is_dir(xfmt("%s/../include/rcc", ed)) == false && !incdir) incdir = cand;
      if (!incdir || !is_dir(incdir)) incdir = is_dir(cand2) ? cand2 : cand;
    }
    if (incdir && is_dir(incdir)) pp_add_include(incdir, 1);
    if (!nosysinc) add_system_includes();
    if (incdir && is_dir(incdir)) pp_add_include(xfmt("%s/fallback", incdir), 1); /* declarations for hosts without a C library */
  }
  g_exedir = exe_dir(argv[0]);
  pp_prelude = prelude_src;
  if (dep_opt.on && c_only && out) { g_dep_base = out; g_dep_target = out; }

  if (pp_only || mdeps) {
    for (i = 0; i < inputs.n; i++) {
      FILE *f = out && !mdeps ? fopen(out, "w") : stdout;
      compile_c(inputs.d[i], true, f, replace_ext(base_name(inputs.d[i]), ".o"), mdeps);
      if (f != stdout) fclose(f);
    }
    return nerrors ? 1 : 0;
  }

  /* compile every input to a Raicho module */
  {
    Vec mods = {0};
    rch_module *m;
    int rc = 0;
    for (i = 0; i < inputs.n; i++) {
      const char *in = inputs.d[i];
      if (ends_with(in, ".rcht") || ends_with(in, ".rchb")) {
        FILE *f = fopen(in, "rb");
        long n;
        char *buf;
        rch_diag_list *dl = NULL;
        if (!f) { fprintf(stderr, "rcc: error: cannot read '%s'\n", in); return 1; }
        fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
        buf = xmalloc((size_t)n + 1);
        if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); return 1; }
        fclose(f);
        m = ends_with(in, ".rchb") ? rch_module_load_ex(NULL, buf, (size_t)n, &dl) : rch_text_parse(NULL, buf, (size_t)n, &dl);
        if (!m) { fprintf(stderr, "rcc: error: cannot parse '%s'\n", in); return 1; }
      } else {
        m = compile_c(in, false, NULL, NULL, false);
        if (!m) return 1;
      }
      VPUSH(mods, m);
    }
    if (mods.n == 1) m = mods.d[0];
    else {
      rch_diag_list *dl = NULL;
      m = NULL;
      if (rch_link_modules((rch_module *const *)mods.d, (size_t)mods.n, &m, &dl) != RCH_OK || !m) {
        size_t k;
        for (k = 0; dl && k < rch_diag_count(dl); k++) fprintf(stderr, "rcc: link: %s\n", rch_diag_message(dl, k));
        return 1;
      }
    }
    /* verify */
    {
      rch_diag_list *dl = NULL;
      if (rch_verify(m, 0, &dl) != RCH_OK) {
        size_t k;
        fprintf(stderr, "rcc: internal error: generated IR does not verify\n");
        for (k = 0; dl && k < rch_diag_count(dl); k++) if (rch_diag_severity(dl, k) == RCH_SEV_ERROR) fprintf(stderr, "  %s: %s (func %d block %d inst %d)\n", rch_diag_code(dl, k), rch_diag_message(dl, k), rch_diag_func(dl, k), rch_diag_block(dl, k), rch_diag_inst(dl, k));
        if (getenv("RCC_DUMP_IR")) rch_text_print(m, write_cb, stderr);
        return 1;
      }
    }
    if (emit_ir || emit_rchb) {
      const char *o = out ? out : replace_ext(base_name(inputs.d[0]), emit_rchb ? ".rchb" : ".rcht");
      FILE *f = !strcmp(o, "-") ? stdout : fopen(o, "wb");
      if (!f) fatal("cannot write '%s'", o);
      if (emit_rchb) rch_module_write(m, write_cb, f); else rch_text_print(m, write_cb, f);
      if (f != stdout) fclose(f);
      return 0;
    }
    /* optimise and compile */
    {
      const char *preset = olevel == 0 ? "O0" : olevel == 1 ? "FAST" : olevel == 2 ? "FULL" : "MAX";
      rch_pipeline *p = rch_pipeline_parse(preset);
      rch_target *t = rch_target_get(tgt.name);
      rch_obj *obj = NULL;
      rch_diag_list *dl = NULL;
      unsigned copts = RCH_OPT_PIC | RCH_OPT_CONSUME;
      rch_status st;
      if (!t || !p) fatal("raicho does not support target '%s'", tgt.name);
      if (kernel) copts |= RCH_OPT_KERNEL;
      if (no_unwind) copts |= RCH_OPT_NO_UNWIND;
      if (!opt_debug) copts |= RCH_OPT_NO_DEBUG;
      st = rch_compile_ex(m, t, p, RCH_RA_FAST, copts, &obj, &dl);
      if (st != RCH_OK) {
        size_t k;
        for (k = 0; dl && k < rch_diag_count(dl); k++) fprintf(stderr, "rcc: %s: %s\n", rch_diag_code(dl, k), rch_diag_message(dl, k));
        fprintf(stderr, "rcc: error: Raicho could not compile the module (status %d)\n", (int)st);
        return 1;
      }
      if (c_only) {
        const char *o = out ? out : replace_ext(base_name(inputs.d[0]), tgt.os == OS_WINDOWS ? ".obj" : ".o");
        FILE *f = fopen(o, "wb");
        if (!f) fatal("cannot write '%s'", o);
        rch_obj_write(obj, write_cb, f);
        fclose(f);
        return rc;
      }
      /* executable */
      {
        const char *o = out ? out : (tgt.os == OS_WINDOWS ? "a.exe" : "a.out");
        int fmt = tgt.os == OS_WINDOWS ? RCH_EXE_PE : tgt.os == OS_MACOS ? RCH_EXE_MACHO : RCH_EXE_ELF;
        char err[512] = "";
        FILE *f;
        struct { char *buf; size_t len, cap; } mem = {0};
        (void)mem;
        if (ldflags.n || g_rcc_libc) {
          int br = builtin_link(obj, o, &ldflags, false);
          if (br >= 0) return br;
          { int sr = system_link(obj, o, &ldflags); if (sr && g_link_err[0]) fprintf(stderr, "rcc: link error: %s\n", g_link_err); return sr; }
        }
        f = fopen(o, "wb");
        if (!f) fatal("cannot write '%s'", o);
        st = rch_obj_write_exe(obj, fmt, NULL, write_cb, f, err, sizeof err);
        fclose(f);
        if (st != RCH_OK) {
          remove(o);
          if (!target) { /* undefined symbols (libc, ...): finish with the system toolchain */
            Vec none = {0};
            int r = system_link(obj, o, &none);
            if (r == 0) return 0;
          }
          fprintf(stderr, "rcc: link error: %s\n", err[0] ? err : "built-in linker failed");
          fprintf(stderr, "rcc: hint: use -c and link the object with your system linker\n");
          return 1;
        }
#ifndef _WIN32
        if (fmt != RCH_EXE_PE) chmod(o, 0755);
#endif
      }
    }
  }
  return nerrors ? 1 : 0;
}

int rcc_main(int argc, char **argv) {
  int rc = rcc_main_impl(argc, argv), i;
  for (i = 0; i < g_tmpfiles.n; i++) remove((char *)g_tmpfiles.d[i]);
  g_tmpfiles.n = 0;
  return rc;
}
