/* mkcrt: writes the start-up / system call / setjmp object of the built-in libc for aarch64 and riscv64 Linux.
 * The routines are tiny, so their machine code is encoded here instead of needing an assembler for those targets. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "raicho.h"

typedef struct { uint32_t w[160]; int n; } code;
static void emit(code *c, uint32_t v) { c->w[c->n++] = v; }

static int wcb(void *ctx, const void *d, size_t n) { return fwrite(d, 1, n, (FILE *)ctx) == n ? 0 : 1; }

/* ---------------- aarch64 ---------------- */
static uint32_t a_mov(int d, int m) { return 0xAA0003E0u | (uint32_t)m << 16 | (uint32_t)d; }
static uint32_t a_stp(int t, int t2, int n, int off) { return 0xA9000000u | (uint32_t)((off / 8) & 0x7f) << 15 | (uint32_t)t2 << 10 | (uint32_t)n << 5 | (uint32_t)t; }
static uint32_t a_ldp(int t, int t2, int n, int off) { return 0xA9400000u | (uint32_t)((off / 8) & 0x7f) << 15 | (uint32_t)t2 << 10 | (uint32_t)n << 5 | (uint32_t)t; }
static uint32_t a_stpd(int t, int t2, int n, int off) { return 0x6D000000u | (uint32_t)((off / 8) & 0x7f) << 15 | (uint32_t)t2 << 10 | (uint32_t)n << 5 | (uint32_t)t; }
static uint32_t a_ldpd(int t, int t2, int n, int off) { return 0x6D400000u | (uint32_t)((off / 8) & 0x7f) << 15 | (uint32_t)t2 << 10 | (uint32_t)n << 5 | (uint32_t)t; }

static void a64(code *c, int *syscall_off, int *start_off, int *setjmp_off, int *longjmp_off, int *bl_off) {
  int i;
  *syscall_off = c->n * 4;
  emit(c, a_mov(8, 0)); for (i = 0; i < 6; i++) emit(c, a_mov(i, i + 1));
  emit(c, 0xD4000001u); emit(c, 0xD65F03C0u);
  *start_off = c->n * 4;
  emit(c, 0xF94003E0u);          /* ldr x0, [sp] */
  emit(c, 0x910023E1u);          /* add x1, sp, #8 */
  emit(c, 0xAA1F03FDu);          /* mov x29, xzr */
  *bl_off = c->n * 4;
  emit(c, 0x94000000u);          /* bl __libc_start (relocated) */
  emit(c, 0xD4200000u);          /* brk #0 */
  *setjmp_off = c->n * 4;
  for (i = 0; i < 6; i++) emit(c, a_stp(19 + 2 * i, 20 + 2 * i, 0, 16 * i));
  emit(c, 0x910003E2u);          /* mov x2, sp */
  emit(c, 0xF9000000u | 12u << 10 | 0u << 5 | 2u); /* str x2, [x0, #96] */
  for (i = 0; i < 4; i++) emit(c, a_stpd(8 + 2 * i, 9 + 2 * i, 0, 104 + 16 * i));
  emit(c, 0x52800000u);          /* mov w0, #0 */
  emit(c, 0xD65F03C0u);
  *longjmp_off = c->n * 4;
  for (i = 0; i < 6; i++) emit(c, a_ldp(19 + 2 * i, 20 + 2 * i, 0, 16 * i));
  for (i = 0; i < 4; i++) emit(c, a_ldpd(8 + 2 * i, 9 + 2 * i, 0, 104 + 16 * i));
  emit(c, 0xF9400000u | 12u << 10 | 0u << 5 | 2u); /* ldr x2, [x0, #96] */
  emit(c, 0x9100005Fu);          /* mov sp, x2 */
  emit(c, 0x2A0103E0u);          /* mov w0, w1 */
  emit(c, 0x35000040u);          /* cbnz w0, .+8 */
  emit(c, 0x52800020u);          /* mov w0, #1 */
  emit(c, 0xD65F03C0u);
}

/* ---------------- riscv64 ---------------- */
static uint32_t r_addi(int rd, int rs, int imm) { return ((uint32_t)imm & 0xfff) << 20 | (uint32_t)rs << 15 | (uint32_t)rd << 7 | 0x13; }
static uint32_t r_ld(int rd, int rs, int imm) { return ((uint32_t)imm & 0xfff) << 20 | (uint32_t)rs << 15 | 3u << 12 | (uint32_t)rd << 7 | 0x03; }
static uint32_t r_sd(int rs2, int rs1, int imm) { return (((uint32_t)imm >> 5) & 0x7f) << 25 | (uint32_t)rs2 << 20 | (uint32_t)rs1 << 15 | 3u << 12 | ((uint32_t)imm & 31) << 7 | 0x23; }
static uint32_t r_fld(int rd, int rs, int imm) { return ((uint32_t)imm & 0xfff) << 20 | (uint32_t)rs << 15 | 3u << 12 | (uint32_t)rd << 7 | 0x07; }
static uint32_t r_fsd(int rs2, int rs1, int imm) { return (((uint32_t)imm >> 5) & 0x7f) << 25 | (uint32_t)rs2 << 20 | (uint32_t)rs1 << 15 | 3u << 12 | ((uint32_t)imm & 31) << 7 | 0x27; }

static void rv64(code *c, int *syscall_off, int *start_off, int *setjmp_off, int *longjmp_off, int *bl_off) {
  static const int sregs[] = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27}; /* s0..s11 */
  static const int fregs[] = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27}; /* fs0..fs11 */
  int i;
  *syscall_off = c->n * 4;
  emit(c, r_addi(17, 10, 0));    /* a7 = a0 */
  for (i = 0; i < 6; i++) emit(c, r_addi(10 + i, 11 + i, 0));
  emit(c, 0x00000073u); emit(c, 0x00008067u);
  *start_off = c->n * 4;
  emit(c, r_ld(10, 2, 0));       /* a0 = argc */
  emit(c, r_addi(11, 2, 8));     /* a1 = argv */
  *bl_off = c->n * 4;
  emit(c, 0x00000097u);          /* auipc ra, 0 */
  emit(c, 0x000080E7u);          /* jalr ra, 0(ra) */
  emit(c, 0x00100073u);          /* ebreak */
  *setjmp_off = c->n * 4;
  emit(c, r_sd(1, 10, 0)); emit(c, r_sd(2, 10, 8));
  for (i = 0; i < 12; i++) emit(c, r_sd(sregs[i], 10, 16 + 8 * i));
  for (i = 0; i < 12; i++) emit(c, r_fsd(fregs[i], 10, 112 + 8 * i));
  emit(c, r_addi(10, 0, 0));
  emit(c, 0x00008067u);
  *longjmp_off = c->n * 4;
  emit(c, r_ld(1, 10, 0)); emit(c, r_ld(2, 10, 8));
  for (i = 0; i < 12; i++) emit(c, r_ld(sregs[i], 10, 16 + 8 * i));
  for (i = 0; i < 12; i++) emit(c, r_fld(fregs[i], 10, 112 + 8 * i));
  emit(c, r_addi(10, 11, 0));    /* a0 = value */
  emit(c, 0x00051463u);          /* bnez a0, .+8 */
  emit(c, r_addi(10, 0, 1));
  emit(c, 0x00008067u);
}

int main(int argc, char **argv) {
  int arch, so, st, sj, lj, bl, sec, s_sys, s_start, s_set, s_long, s_ls;
  code c;
  rch_obj *o;
  FILE *f;
  if (argc != 3) { fprintf(stderr, "usage: mkcrt aarch64|riscv64 out.o\n"); return 2; }
  arch = !strcmp(argv[1], "aarch64") ? 1 : !strcmp(argv[1], "riscv64") ? 2 : -1;
  if (arch < 0) return 2;
  memset(&c, 0, sizeof c);
  if (arch == 1) a64(&c, &so, &st, &sj, &lj, &bl); else rv64(&c, &so, &st, &sj, &lj, &bl);
  o = rch_obj_create(arch, 0);
  sec = rch_obj_section(o, ".text", 0, 1 | 4 | 8, 4);
  { uint8_t *b = malloc((size_t)c.n * 4); int i; for (i = 0; i < c.n; i++) { b[i * 4] = (uint8_t)c.w[i]; b[i * 4 + 1] = (uint8_t)(c.w[i] >> 8); b[i * 4 + 2] = (uint8_t)(c.w[i] >> 16); b[i * 4 + 3] = (uint8_t)(c.w[i] >> 24); }
    rch_obj_section_data(o, sec, b, (size_t)c.n * 4, 0); }
  s_sys = rch_obj_symbol(o, "__syscall", sec, (uint64_t)so, 0, 1, 1, 0);
  s_start = rch_obj_symbol(o, "_start", sec, (uint64_t)st, 0, 1, 1, 0);
  s_set = rch_obj_symbol(o, "setjmp", sec, (uint64_t)sj, 0, 1, 1, 0);
  rch_obj_symbol(o, "_setjmp", sec, (uint64_t)sj, 0, 1, 1, 0);
  rch_obj_symbol(o, "__sigsetjmp", sec, (uint64_t)sj, 0, 1, 1, 0);
  s_long = rch_obj_symbol(o, "longjmp", sec, (uint64_t)lj, 0, 1, 1, 0);
  rch_obj_symbol(o, "_longjmp", sec, (uint64_t)lj, 0, 1, 1, 0);
  s_ls = rch_obj_symbol(o, "__libc_start", -1, 0, 0, 1, 1, 0);
  (void)s_sys; (void)s_start; (void)s_set; (void)s_long;
  rch_obj_reloc(o, sec, (uint64_t)bl, 1, s_ls, 0);
  f = fopen(argv[2], "wb");
  if (!f || rch_obj_write(o, wcb, f) != RCH_OK) { fprintf(stderr, "mkcrt: cannot write %s\n", argv[2]); return 1; }
  fclose(f);
  return 0;
}
