/* x86asm.c - a small self-contained x86_64 assembler (AT&T syntax) for inline assembly.
 * It produces position-independent machine code for a snippet: integer instructions, local labels
 * (named and numeric 1f/1b), data directives and the common system instructions.  No symbols,
 * relocations, SSE or x87.  Jumps always use rel32. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "x86asm.h"

typedef struct { uint8_t *d; size_t n, cap; } Buf;
static void bput(Buf *b, int c) { if (b->n == b->cap) { b->cap = b->cap ? b->cap * 2 : 256; b->d = realloc(b->d, b->cap); } b->d[b->n++] = (uint8_t)c; }
static void bint(Buf *b, int64_t v, int n) { int i; for (i = 0; i < n; i++) bput(b, (int)((v >> (8 * i)) & 0xff)); }

typedef struct { char *name; size_t off; } Label;
typedef struct { size_t pos; char *name; int dir; /* 0 named, +1 forward, -1 backward */ } Fix;

typedef struct {
  Buf code;
  Label *labels; int nl, capl;
  Fix *fixes; int nf, capf;
  char err[256];
  bool failed;
} Asm;

static void fail(Asm *a, const char *fmt, const char *s) { if (!a->failed) { snprintf(a->err, sizeof a->err, fmt, s ? s : ""); a->failed = true; } }

/* ------------------------------------------------------------------ operands */
enum { O_NONE, O_REG, O_IMM, O_MEM, O_LABEL };
typedef struct {
  int kind;
  int reg, size;         /* register number and size in bytes */
  bool high;             /* ah, ch, dh, bh */
  int64_t imm;
  int base, index, scale; /* -1 = none */
  int64_t disp;
  bool rip;
  int seg;               /* 0 none, else prefix byte */
  bool a32;              /* 32-bit address registers (0x67 prefix) */
  bool star;             /* indirect jump/call operand (*%rax / *(%rax)) */
  char *label; int ldir;
} Opd;

static const char *R64[] = {"rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi","r8","r9","r10","r11","r12","r13","r14","r15"};
static const char *R32[] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
static const char *R16[] = {"ax","cx","dx","bx","sp","bp","si","di","r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w"};
static const char *R8[] = {"al","cl","dl","bl","spl","bpl","sil","dil","r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b"};
static const char *R8H[] = {"ah","ch","dh","bh"};

static bool parse_reg(const char *s, int *reg, int *size, bool *high) {
  int i;
  *high = false;
  for (i = 0; i < 16; i++) {
    if (!strcmp(s, R64[i])) { *reg = i; *size = 8; return true; }
    if (!strcmp(s, R32[i])) { *reg = i; *size = 4; return true; }
    if (!strcmp(s, R16[i])) { *reg = i; *size = 2; return true; }
    if (!strcmp(s, R8[i])) { *reg = i; *size = 1; return true; }
  }
  for (i = 0; i < 4; i++) if (!strcmp(s, R8H[i])) { *reg = i + 4; *size = 1; *high = true; return true; }
  if (!strcmp(s, "r8l")) { *reg = 8; *size = 1; return true; }
  return false;
}

/* constant expressions: numbers, + - * / << >> & | ^ ~ ( ) */
typedef struct { const char *p; bool bad; } Ex;
static int64_t ex_or(Ex *e);
static void ex_ws(Ex *e) { while (*e->p == ' ' || *e->p == '\t') e->p++; }
static int64_t ex_atom(Ex *e) {
  int64_t v = 0;
  ex_ws(e);
  if (*e->p == '(') { e->p++; v = ex_or(e); ex_ws(e); if (*e->p == ')') e->p++; else e->bad = true; return v; }
  if (*e->p == '-') { e->p++; return -ex_atom(e); }
  if (*e->p == '+') { e->p++; return ex_atom(e); }
  if (*e->p == '~') { e->p++; return ~ex_atom(e); }
  if (*e->p == '\'') { e->p++; v = (unsigned char)*e->p++; if (*e->p == '\'') e->p++; return v; }
  if (isdigit((unsigned char)*e->p)) {
    char *end;
    if (e->p[0] == '0' && (e->p[1] == 'b' || e->p[1] == 'B')) v = (int64_t)strtoull(e->p + 2, &end, 2);
    else v = (int64_t)strtoull(e->p, &end, 0);
    e->p = end;
    return v;
  }
  e->bad = true;
  return 0;
}
static int64_t ex_mul(Ex *e) {
  int64_t v = ex_atom(e);
  for (;;) {
    ex_ws(e);
    if (*e->p == '*') { e->p++; v *= ex_atom(e); }
    else if (*e->p == '/') { int64_t d; e->p++; d = ex_atom(e); if (d) v /= d; else e->bad = true; }
    else if (e->p[0] == '<' && e->p[1] == '<') { e->p += 2; v <<= ex_atom(e); }
    else if (e->p[0] == '>' && e->p[1] == '>') { e->p += 2; v >>= ex_atom(e); }
    else return v;
  }
}
static int64_t ex_add(Ex *e) {
  int64_t v = ex_mul(e);
  for (;;) {
    ex_ws(e);
    if (*e->p == '+') { e->p++; v += ex_mul(e); }
    else if (*e->p == '-') { e->p++; v -= ex_mul(e); }
    else return v;
  }
}
static int64_t ex_or(Ex *e) {
  int64_t v = ex_add(e);
  for (;;) {
    ex_ws(e);
    if (*e->p == '&') { e->p++; v &= ex_add(e); }
    else if (*e->p == '|') { e->p++; v |= ex_add(e); }
    else if (*e->p == '^') { e->p++; v ^= ex_add(e); }
    else return v;
  }
}

static char *trim(char *s) {
  char *e;
  while (*s == ' ' || *s == '\t') s++;
  e = s + strlen(s);
  while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
  return s;
}

static bool is_numlabel_ref(const char *s, int *dir) {
  size_t l = strlen(s);
  size_t i;
  if (l < 2) return false;
  for (i = 0; i + 1 < l; i++) if (!isdigit((unsigned char)s[i])) return false;
  if (s[l - 1] == 'f') { *dir = 1; return true; }
  if (s[l - 1] == 'b') { *dir = -1; return true; }
  return false;
}

static bool parse_opd(Asm *a, char *s, Opd *o) {
  char *p;
  memset(o, 0, sizeof *o);
  o->base = o->index = -1; o->scale = 1;
  s = trim(s);
  if (*s == '*') { o->star = true; s = trim(s + 1); }
  if (!*s) { o->kind = O_NONE; return true; }
  if (*s == '$') {
    Ex e;
    e.p = s + 1; e.bad = false;
    o->imm = ex_or(&e);
    ex_ws(&e);
    if (e.bad || *e.p) { fail(a, "bad immediate '%s'", s); return false; }
    o->kind = O_IMM;
    return true;
  }
  if (*s == '%' && !strchr(s, '(') && !strchr(s, ':')) {
    if (!parse_reg(s + 1, &o->reg, &o->size, &o->high)) { fail(a, "unsupported register '%s'", s); return false; }
    o->kind = O_REG;
    return true;
  }
  { int dir; if (!strchr(s, '(') && is_numlabel_ref(s, &dir)) { o->kind = O_LABEL; o->label = strdup(s); o->label[strlen(s) - 1] = 0; o->ldir = dir; return true; } }
  /* memory: [%seg:] [disp] [(base[,index[,scale]])] */
  if (*s == '%' && s[3] == ':' && (s[1] == 'f' || s[1] == 'g' || s[1] == 'e' || s[1] == 'c' || s[1] == 's' || s[1] == 'd') && s[2] == 's') {
    o->seg = s[1] == 'f' ? 0x64 : s[1] == 'g' ? 0x65 : s[1] == 'e' ? 0x26 : s[1] == 'c' ? 0x2e : s[1] == 's' ? 0x36 : 0x3e;
    s += 4;
  }
  p = strchr(s, '(');
  {
    char *dend = p ? p : s + strlen(s);
    char save = *dend;
    char *ds = trim(s);
    *dend = 0;
    if (*ds) {
      Ex e;
      if (isdigit((unsigned char)*ds) || *ds == '-' || *ds == '+' || *ds == '(' || *ds == '~') {
        e.p = ds; e.bad = false;
        o->disp = ex_or(&e);
        ex_ws(&e);
        if (e.bad || *e.p) { *dend = save; fail(a, "bad displacement '%s'", s); return false; }
      } else {
        /* a symbol: only valid as a jump/call target (local label) */
        size_t l = strlen(ds);
        if (!p) {
          o->kind = O_LABEL;
          o->label = strdup(ds);
          o->ldir = 0;
          if (l >= 2 && isdigit((unsigned char)ds[0]) == 0) {}
          *dend = save;
          return true;
        }
        *dend = save;
        fail(a, "symbol references are not supported in inline assembly ('%s')", ds);
        return false;
      }
    }
    *dend = save;
  }
  if (p) {
    char *q = strchr(p, ')'), *r1, *r2, *r3;
    char buf[64];
    int bs, bz; bool bh;
    if (!q) { fail(a, "unterminated memory operand '%s'", s); return false; }
    snprintf(buf, sizeof buf, "%.*s", (int)(q - p - 1), p + 1);
    r1 = buf;
    r2 = strchr(r1, ','); if (r2) *r2++ = 0;
    r3 = r2 ? strchr(r2, ',') : NULL; if (r3) *r3++ = 0;
    r1 = trim(r1);
    if (*r1) {
      if (!strcmp(r1, "%rip")) o->rip = true;
      else if (r1[0] == '%' && parse_reg(r1 + 1, &o->base, &bs, &bh) && (bs == 8 || bs == 4)) { if (bs == 4) o->a32 = true; }
      else { fail(a, "bad base register '%s'", r1); return false; }
    }
    if (r2 && *trim(r2)) {
      r2 = trim(r2);
      if (r2[0] == '%' && parse_reg(r2 + 1, &o->index, &bs, &bh) && (bs == 8 || bs == 4)) { if (bs == 4) o->a32 = true; }
      else { fail(a, "bad index register '%s'", r2); return false; }
      if (o->index == 4) { fail(a, "rsp cannot be an index register", NULL); return false; }
    }
    if (r3) { o->scale = atoi(trim(r3)); if (o->scale != 1 && o->scale != 2 && o->scale != 4 && o->scale != 8) { fail(a, "bad scale", NULL); return false; } }
    (void)bz;
  }
  o->kind = O_MEM;
  return true;
}

/* ------------------------------------------------------------------ encoding */
static bool fits8(int64_t v) { return v >= -128 && v <= 127; }
static bool fits32(int64_t v) { return v >= INT32_MIN && v <= INT32_MAX; }

/* emit [prefixes][REX][opcode][modrm...] with `regf` in the ModRM reg field and `rm` as register or memory */
static void emit_rm(Asm *a, int opsz, const uint8_t *opc, int nopc, int regf, bool regf_is_reg, bool regf_byte_rex, const Opd *rm, int pfx, bool force_rex)
{
  uint8_t rex = 0;
  bool need = force_rex;
  int mod, rmv;
  Buf *b = &a->code;
  if (opsz == 8) { rex |= 8; need = true; }
  if (regf_is_reg && regf >= 8) { rex |= 4; need = true; }
  if (regf_is_reg && regf_byte_rex && regf >= 4 && regf < 8) need = true;
  if (rm->kind == O_REG) {
    if (rm->reg >= 8) { rex |= 1; need = true; }
    if (rm->size == 1 && !rm->high && rm->reg >= 4 && rm->reg < 8 && opsz == 1) need = true;
  } else {
    if (rm->base >= 8) { rex |= 1; need = true; }
    if (rm->index >= 8) { rex |= 2; need = true; }
  }
  if (rm->seg) bput(b, rm->seg);
  if (rm->kind == O_MEM && rm->a32) bput(b, 0x67);
  if (pfx) bput(b, pfx);
  if (opsz == 2) bput(b, 0x66);
  if (need) bput(b, 0x40 | rex);
  { int i; for (i = 0; i < nopc; i++) bput(b, opc[i]); }
  if (rm->kind == O_REG) { bput(b, 0xc0 | ((regf & 7) << 3) | (rm->reg & 7)); return; }
  if (rm->rip) { bput(b, ((regf & 7) << 3) | 5); bint(b, rm->disp, 4); return; }
  if (rm->base < 0 && rm->index < 0) { bput(b, ((regf & 7) << 3) | 4); bput(b, 0x25); bint(b, rm->disp, 4); return; }
  mod = rm->disp == 0 && (rm->base & 7) != 5 ? 0 : fits8(rm->disp) ? 1 : 2;
  if (rm->base < 0) mod = 0;
  rmv = (rm->index >= 0 || (rm->base >= 0 && (rm->base & 7) == 4)) ? 4 : (rm->base & 7);
  bput(b, (mod << 6) | ((regf & 7) << 3) | rmv);
  if (rmv == 4) {
    int sc = rm->scale == 8 ? 3 : rm->scale == 4 ? 2 : rm->scale == 2 ? 1 : 0;
    int idx = rm->index >= 0 ? (rm->index & 7) : 4;
    int bs = rm->base >= 0 ? (rm->base & 7) : 5;
    bput(b, (sc << 6) | (idx << 3) | bs);
  }
  if (rm->base < 0) bint(b, rm->disp, 4);
  else if (mod == 1) bint(b, rm->disp, 1);
  else if (mod == 2) bint(b, rm->disp, 4);
}

static void emit_imm(Asm *a, int64_t v, int size) { bint(&a->code, v, size); }

static const char *CC[] = {"o","no","b","ae","e","ne","be","a","s","ns","p","np","l","ge","le","g"};
static int cc_of(const char *s) {
  int i;
  static const struct { const char *n; int c; } alias[] = {
    {"c",2},{"nae",2},{"nb",3},{"nc",3},{"z",4},{"nz",5},{"na",6},{"nbe",7},{"pe",10},{"po",11},{"nge",12},{"nl",13},{"ng",14},{"nle",15}, {NULL,0}};
  for (i = 0; i < 16; i++) if (!strcmp(s, CC[i])) return i;
  for (i = 0; alias[i].n; i++) if (!strcmp(s, alias[i].n)) return alias[i].c;
  return -1;
}

static int sfx_size(char c) { return c == 'b' ? 1 : c == 'w' ? 2 : c == 'l' ? 4 : c == 'q' ? 8 : 0; }

typedef struct { const char *n; int nb; uint8_t b[3]; } Simple;
static const Simple SIMPLE[] = {
  {"nop",1,{0x90}},{"pause",2,{0xf3,0x90}},{"ret",1,{0xc3}},{"retq",1,{0xc3}},{"leave",1,{0xc9}},{"leaveq",1,{0xc9}},{"hlt",1,{0xf4}},
  {"ud2",2,{0x0f,0x0b}},{"int3",1,{0xcc}},{"cpuid",2,{0x0f,0xa2}},{"rdtsc",2,{0x0f,0x31}},{"rdtscp",3,{0x0f,0x01,0xf9}},
  {"syscall",2,{0x0f,0x05}},{"sysenter",2,{0x0f,0x34}},{"xgetbv",3,{0x0f,0x01,0xd0}},{"mfence",3,{0x0f,0xae,0xf0}},{"lfence",3,{0x0f,0xae,0xe8}},
  {"sfence",3,{0x0f,0xae,0xf8}},{"cld",1,{0xfc}},{"std",1,{0xfd}},{"cli",1,{0xfa}},{"sti",1,{0xfb}},{"clc",1,{0xf8}},{"stc",1,{0xf9}},{"cmc",1,{0xf5}},
  {"cwtl",1,{0x98}},{"cwtd",2,{0x66,0x99}},{"cltd",1,{0x99}},{"lahf",1,{0x9f}},{"sahf",1,{0x9e}},{"pushf",1,{0x9c}},{"pushfq",1,{0x9c}},{"popf",1,{0x9d}},
  {"popfq",1,{0x9d}},{"rdpmc",2,{0x0f,0x33}},{"rdmsr",2,{0x0f,0x32}},{"wrmsr",2,{0x0f,0x30}},{"swapgs",3,{0x0f,0x01,0xf8}},{"sysretq",3,{0x48,0x0f,0x07}},
  {"iretq",2,{0x48,0xcf}},{"wbinvd",2,{0x0f,0x09}},{"invd",2,{0x0f,0x08}},{"ud0",2,{0x0f,0xff}},{"xend",3,{0x0f,0x01,0xd5}},{"monitor",3,{0x0f,0x01,0xc8}},{"mwait",3,{0x0f,0x01,0xc9}},
  {"fwait",1,{0x9b}},{"emms",2,{0x0f,0x77}},{"vzeroupper",3,{0xc5,0xf8,0x77}},{"clts",2,{0x0f,0x06}},{"lfence_",0,{0}},
  {NULL,0,{0}}};

static void add_fix(Asm *a, size_t pos, const char *name, int dir) {
  Fix f;
  if (a->nf == a->capf) { a->capf = a->capf ? a->capf * 2 : 16; a->fixes = realloc(a->fixes, (size_t)a->capf * sizeof f); }
  f.pos = pos; f.name = strdup(name); f.dir = dir;
  a->fixes[a->nf++] = f;
}

static void need_size(Asm *a, int sz) { if (!sz) fail(a, "ambiguous operand size (add a b/w/l/q suffix)", NULL); }

static int opsize_of(Opd *ops, int n, int sfx) {
  int i;
  if (sfx) return sfx;
  for (i = 0; i < n; i++) if (ops[i].kind == O_REG) return ops[i].size;
  return 0;
}

static void do_insn(Asm *a, char *mn, Opd *ops, int n, int pfx);

/* parse a whole line into mnemonic + operands */
static void do_line(Asm *a, char *line);

static int find_alu(const char *m) {
  static const char *names[] = {"add","or","adc","sbb","and","sub","xor","cmp"};
  int i;
  for (i = 0; i < 8; i++) if (!strcmp(m, names[i])) return i;
  return -1;
}
static int find_shift(const char *m) {
  static const char *names[] = {"rol","ror","rcl","rcr","shl","shr","sal","sar"};
  int i;
  for (i = 0; i < 8; i++) if (!strcmp(m, names[i])) return i == 6 ? 4 : i;
  return -1;
}

/* does `m` (without size suffix) name an instruction taking operands? */
static bool known_base(const char *m) {
  static const char *names[] = {"mov","lea","push","pop","test","inc","dec","neg","not","mul","imul","div","idiv","xchg","cmpxchg","xadd","bswap",
    "bt","bts","btr","btc","bsf","bsr","popcnt","lzcnt","tzcnt","call","jmp","movabs","movnti","cmpxchg8b","cmpxchg16b","prefetch","clflush","int","stos","lods","movs","scas","cmps","sub",NULL};
  int i;
  if (find_alu(m) >= 0 || find_shift(m) >= 0) return true;
  for (i = 0; names[i]; i++) if (!strcmp(m, names[i])) return true;
  return false;
}

static void do_insn(Asm *a, char *mn, Opd *ops, int n, int pfx)
{
  Buf *b = &a->code;
  int sfx = 0, sz;
  char base[32];
  size_t ml = strlen(mn);
  int i, k;
  uint8_t opc[3];
  if (pfx == 0xf0 && 0) {}
  /* simple, operand-less instructions */
  for (i = 0; SIMPLE[i].n; i++) if (!strcmp(mn, SIMPLE[i].n)) {
    if (pfx) bput(b, pfx);
    for (k = 0; k < SIMPLE[i].nb; k++) bput(b, SIMPLE[i].b[k]);
    return;
  }
  if (!strcmp(mn, "cltq")) { bput(b, 0x48); bput(b, 0x98); return; }
  if (!strcmp(mn, "cqto")) { bput(b, 0x48); bput(b, 0x99); return; }
  if (!strcmp(mn, "int") && n == 1 && ops[0].kind == O_IMM) { bput(b, 0xcd); bput(b, (int)ops[0].imm); return; }
  /* movzx / movsx family */
  if ((!strncmp(mn, "movz", 4) || !strncmp(mn, "movs", 4)) && ml == 6 && (mn[4] == 'b' || mn[4] == 'w' || mn[4] == 'l') && sfx_size(mn[5]) && n == 2) {
    int ssz = sfx_size(mn[4]), dsz = sfx_size(mn[5]);
    bool zx = mn[3] == 'z';
    if (!zx && mn[4] == 'l' && mn[5] == 'q') { opc[0] = 0x63; emit_rm(a, 8, opc, 1, ops[1].reg, true, false, &ops[0], pfx, false); return; }
    if (mn[4] == 'l') { fail(a, "unsupported instruction '%s'", mn); return; }
    if (ops[1].kind != O_REG || dsz <= ssz) { fail(a, "bad operands for '%s'", mn); return; }
    opc[0] = 0x0f; opc[1] = zx ? (ssz == 1 ? 0xb6 : 0xb7) : (ssz == 1 ? 0xbe : 0xbf);
    if (ops[0].kind == O_REG && ops[0].size != ssz) { fail(a, "operand size mismatch for '%s'", mn); return; }
    emit_rm(a, dsz, opc, 2, ops[1].reg, true, false, &ops[0], pfx, ssz == 1 && ops[0].kind == O_REG && !ops[0].high && ops[0].reg >= 4 && ops[0].reg < 8);
    return;
  }
  /* condition-code families */
  if (mn[0] == 'j' && strcmp(mn, "jmp") && (k = cc_of(mn + 1)) >= 0 && n == 1 && ops[0].kind == O_LABEL) {
    bput(b, 0x0f); bput(b, 0x80 + k); add_fix(a, b->n, ops[0].label, ops[0].ldir); bint(b, 0, 4); return;
  }
  if (!strncmp(mn, "set", 3) && (k = cc_of(mn + 3)) >= 0 && n == 1) {
    opc[0] = 0x0f; opc[1] = (uint8_t)(0x90 + k);
    emit_rm(a, 1, opc, 2, 0, false, false, &ops[0], pfx, ops[0].kind == O_REG && !ops[0].high && ops[0].reg >= 4 && ops[0].reg < 8);
    return;
  }
  if (!strncmp(mn, "cmov", 4) && n == 2) {
    const char *cs = mn + 4;
    char tmp[16];
    int csz = 0;
    k = cc_of(cs);
    if (k < 0 && strlen(cs) > 1 && sfx_size(cs[strlen(cs) - 1])) { snprintf(tmp, sizeof tmp, "%.*s", (int)strlen(cs) - 1, cs); k = cc_of(tmp); csz = sfx_size(cs[strlen(cs) - 1]); }
    if (k >= 0) {
      sz = csz ? csz : ops[1].size;
      if (ops[1].kind != O_REG) { fail(a, "bad operands for '%s'", mn); return; }
      opc[0] = 0x0f; opc[1] = (uint8_t)(0x40 + k);
      emit_rm(a, sz, opc, 2, ops[1].reg, true, false, &ops[0], pfx, false);
      return;
    }
  }
  /* split a size suffix off */
  snprintf(base, sizeof base, "%s", mn);
  if (!known_base(base) && ml > 1 && sfx_size(mn[ml - 1])) {
    snprintf(base, sizeof base, "%.*s", (int)ml - 1, mn);
    if (known_base(base)) sfx = sfx_size(mn[ml - 1]); else snprintf(base, sizeof base, "%s", mn);
  }
  if (!known_base(base)) { fail(a, "unsupported instruction '%s'", mn); return; }
  /* ALU group */
  if ((k = find_alu(base)) >= 0) {
    if (n != 2) { fail(a, "'%s' needs two operands", mn); return; }
    sz = opsize_of(ops, 2, sfx);
    if (ops[1].kind == O_IMM || ops[1].kind == O_NONE || ops[1].kind == O_LABEL) { fail(a, "bad destination for '%s'", mn); return; }
    need_size(a, sz); if (a->failed) return;
    if (ops[0].kind == O_IMM) {
      int64_t v = ops[0].imm;
      bool acc = ops[1].kind == O_REG && ops[1].reg == 0 && !ops[1].high;
      if (sz == 1) {
        if (acc) { if (pfx) bput(b, pfx); bput(b, k * 8 + 4); emit_imm(a, v, 1); return; }
        opc[0] = 0x80; emit_rm(a, 1, opc, 1, k, false, false, &ops[1], pfx, ops[1].kind == O_REG && !ops[1].high && ops[1].reg >= 4 && ops[1].reg < 8); emit_imm(a, v, 1); return;
      }
      if (sz != 2 && !fits32(v) && !(sz == 4 && v >= 0 && v <= 0xffffffffLL)) { fail(a, "immediate out of range for '%s'", mn); return; }
      if (sz == 2 ? (v >= -128 && v <= 127) : fits8(v)) { opc[0] = 0x83; emit_rm(a, sz, opc, 1, k, false, false, &ops[1], pfx, false); emit_imm(a, v, 1); return; }
      if (acc) { if (pfx) bput(b, pfx); if (sz == 2) bput(b, 0x66); if (sz == 8) bput(b, 0x48); bput(b, k * 8 + 5); emit_imm(a, v, sz == 2 ? 2 : 4); return; }
      opc[0] = 0x81; emit_rm(a, sz, opc, 1, k, false, false, &ops[1], pfx, false); emit_imm(a, v, sz == 2 ? 2 : 4); return;
    }
    if (ops[0].kind == O_REG) {
      opc[0] = (uint8_t)(k * 8 + (sz == 1 ? 0 : 1));
      emit_rm(a, sz, opc, 1, ops[0].reg, true, sz == 1 && !ops[0].high, &ops[1], pfx, ops[0].size == 1 && ops[0].high && false);
      return;
    }
    if (ops[0].kind == O_MEM && ops[1].kind == O_REG) {
      opc[0] = (uint8_t)(k * 8 + (sz == 1 ? 2 : 3));
      emit_rm(a, sz, opc, 1, ops[1].reg, true, sz == 1 && !ops[1].high, &ops[0], pfx, false);
      return;
    }
    fail(a, "bad operands for '%s'", mn); return;
  }
  /* shifts and rotates */
  if ((k = find_shift(base)) >= 0) {
    Opd *dst;
    if (n == 1) { dst = &ops[0]; }
    else if (n == 2) dst = &ops[1];
    else { fail(a, "bad operands for '%s'", mn); return; }
    sz = opsize_of(dst, 1, sfx); need_size(a, sz); if (a->failed) return;
    if (n == 1 || (ops[0].kind == O_IMM && ops[0].imm == 1)) { opc[0] = (uint8_t)(sz == 1 ? 0xd0 : 0xd1); emit_rm(a, sz, opc, 1, k, false, false, dst, pfx, false); return; }
    if (ops[0].kind == O_IMM) { opc[0] = (uint8_t)(sz == 1 ? 0xc0 : 0xc1); emit_rm(a, sz, opc, 1, k, false, false, dst, pfx, false); emit_imm(a, ops[0].imm, 1); return; }
    if (ops[0].kind == O_REG && ops[0].reg == 1 && ops[0].size == 1) { opc[0] = (uint8_t)(sz == 1 ? 0xd2 : 0xd3); emit_rm(a, sz, opc, 1, k, false, false, dst, pfx, false); return; }
    fail(a, "bad shift count for '%s'", mn); return;
  }
  if (!strcmp(base, "mov") || !strcmp(base, "movabs")) {
    if (n != 2) { fail(a, "'%s' needs two operands", mn); return; }
    sz = opsize_of(ops, 2, sfx); need_size(a, sz); if (a->failed) return;
    if (ops[0].kind == O_IMM) {
      int64_t v = ops[0].imm;
      if (ops[1].kind == O_REG) {
        int r = ops[1].reg;
        if (sz == 8 && !fits32(v)) { if (pfx) bput(b, pfx); bput(b, 0x48 | (r >= 8 ? 1 : 0)); bput(b, 0xb8 + (r & 7)); emit_imm(a, v, 8); return; }
        if (sz == 8) { opc[0] = 0xc7; emit_rm(a, 8, opc, 1, 0, false, false, &ops[1], pfx, false); emit_imm(a, v, 4); return; }
        if (pfx) bput(b, pfx);
        if (sz == 2) bput(b, 0x66);
        if (r >= 8 || (sz == 1 && !ops[1].high && r >= 4 && r < 8)) bput(b, 0x40 | (r >= 8 ? 1 : 0));
        if (sz == 1) { bput(b, 0xb0 + (r & 7)); emit_imm(a, v, 1); }
        else { bput(b, 0xb8 + (r & 7)); emit_imm(a, v, sz); }
        return;
      }
      opc[0] = (uint8_t)(sz == 1 ? 0xc6 : 0xc7);
      emit_rm(a, sz, opc, 1, 0, false, false, &ops[1], pfx, false);
      emit_imm(a, v, sz == 1 ? 1 : sz == 2 ? 2 : 4);
      return;
    }
    if (ops[0].kind == O_REG) {
      opc[0] = (uint8_t)(sz == 1 ? 0x88 : 0x89);
      emit_rm(a, sz, opc, 1, ops[0].reg, true, sz == 1 && !ops[0].high, &ops[1], pfx, false);
      return;
    }
    if (ops[0].kind == O_MEM && ops[1].kind == O_REG) {
      opc[0] = (uint8_t)(sz == 1 ? 0x8a : 0x8b);
      emit_rm(a, sz, opc, 1, ops[1].reg, true, sz == 1 && !ops[1].high, &ops[0], pfx, false);
      return;
    }
    fail(a, "bad operands for '%s'", mn); return;
  }
  if (!strcmp(base, "lea")) {
    if (n != 2 || ops[0].kind != O_MEM || ops[1].kind != O_REG) { fail(a, "bad operands for 'lea'", NULL); return; }
    opc[0] = 0x8d; emit_rm(a, ops[1].size, opc, 1, ops[1].reg, true, false, &ops[0], pfx, false); return;
  }
  if (!strcmp(base, "push") || !strcmp(base, "pop")) {
    bool push = base[1] == 'u';
    if (n != 1) { fail(a, "bad operands for '%s'", mn); return; }
    if (ops[0].kind == O_REG) {
      if (ops[0].size != 8 && ops[0].size != 2) { fail(a, "push/pop need a 64-bit register", NULL); return; }
      if (pfx) bput(b, pfx);
      if (ops[0].size == 2) bput(b, 0x66);
      if (ops[0].reg >= 8) bput(b, 0x41);
      bput(b, (push ? 0x50 : 0x58) + (ops[0].reg & 7));
      return;
    }
    if (push && ops[0].kind == O_IMM) {
      if (pfx) bput(b, pfx);
      if (fits8(ops[0].imm)) { bput(b, 0x6a); emit_imm(a, ops[0].imm, 1); } else { bput(b, 0x68); emit_imm(a, ops[0].imm, 4); }
      return;
    }
    if (ops[0].kind == O_MEM) { opc[0] = push ? 0xff : 0x8f; emit_rm(a, 4, opc, 1, push ? 6 : 0, false, false, &ops[0], pfx, false); /* operand size 64 by default */
      return; }
    fail(a, "bad operands for '%s'", mn); return;
  }
  if (!strcmp(base, "inc") || !strcmp(base, "dec") || !strcmp(base, "neg") || !strcmp(base, "not") || !strcmp(base, "mul") || !strcmp(base, "div") || !strcmp(base, "idiv") || (!strcmp(base, "imul") && n == 1)) {
    int ext = !strcmp(base, "inc") ? 0 : !strcmp(base, "dec") ? 1 : !strcmp(base, "not") ? 2 : !strcmp(base, "neg") ? 3 : !strcmp(base, "mul") ? 4 : !strcmp(base, "imul") ? 5 : !strcmp(base, "div") ? 6 : 7;
    bool incdec = ext < 2;
    if (n != 1) { fail(a, "bad operands for '%s'", mn); return; }
    sz = opsize_of(ops, 1, sfx); need_size(a, sz); if (a->failed) return;
    opc[0] = (uint8_t)(incdec ? (sz == 1 ? 0xfe : 0xff) : (sz == 1 ? 0xf6 : 0xf7));
    emit_rm(a, sz, opc, 1, ext, false, false, &ops[0], pfx, ops[0].kind == O_REG && sz == 1 && !ops[0].high && ops[0].reg >= 4 && ops[0].reg < 8);
    return;
  }
  if (!strcmp(base, "imul")) {
    if (n == 2 && ops[1].kind == O_REG) { sz = ops[1].size; opc[0] = 0x0f; opc[1] = 0xaf; emit_rm(a, sz, opc, 2, ops[1].reg, true, false, &ops[0], pfx, false); return; }
    if (n == 3 && ops[0].kind == O_IMM && ops[2].kind == O_REG) {
      sz = ops[2].size;
      if (fits8(ops[0].imm)) { opc[0] = 0x6b; emit_rm(a, sz, opc, 1, ops[2].reg, true, false, &ops[1], pfx, false); emit_imm(a, ops[0].imm, 1); }
      else { opc[0] = 0x69; emit_rm(a, sz, opc, 1, ops[2].reg, true, false, &ops[1], pfx, false); emit_imm(a, ops[0].imm, sz == 2 ? 2 : 4); }
      return;
    }
    fail(a, "bad operands for 'imul'", NULL); return;
  }
  if (!strcmp(base, "test")) {
    if (n != 2) { fail(a, "bad operands for 'test'", NULL); return; }
    sz = opsize_of(ops, 2, sfx); need_size(a, sz); if (a->failed) return;
    if (ops[0].kind == O_IMM) {
      bool acc = ops[1].kind == O_REG && ops[1].reg == 0 && !ops[1].high;
      if (acc) { if (pfx) bput(b, pfx); if (sz == 2) bput(b, 0x66); if (sz == 8) bput(b, 0x48); bput(b, sz == 1 ? 0xa8 : 0xa9); emit_imm(a, ops[0].imm, sz == 1 ? 1 : sz == 2 ? 2 : 4); return; }
      opc[0] = (uint8_t)(sz == 1 ? 0xf6 : 0xf7);
      emit_rm(a, sz, opc, 1, 0, false, false, &ops[1], pfx, ops[1].kind == O_REG && sz == 1 && !ops[1].high && ops[1].reg >= 4 && ops[1].reg < 8);
      emit_imm(a, ops[0].imm, sz == 1 ? 1 : sz == 2 ? 2 : 4); return;
    }
    if (ops[0].kind == O_REG) { opc[0] = (uint8_t)(sz == 1 ? 0x84 : 0x85); emit_rm(a, sz, opc, 1, ops[0].reg, true, sz == 1 && !ops[0].high, &ops[1], pfx, false); return; }
    if (ops[1].kind == O_REG) { opc[0] = (uint8_t)(sz == 1 ? 0x84 : 0x85); emit_rm(a, sz, opc, 1, ops[1].reg, true, sz == 1 && !ops[1].high, &ops[0], pfx, false); return; }
    fail(a, "bad operands for 'test'", NULL); return;
  }
  if (!strcmp(base, "xchg")) {
    if (n != 2) { fail(a, "bad operands for 'xchg'", NULL); return; }
    sz = opsize_of(ops, 2, sfx); need_size(a, sz); if (a->failed) return;
    if (ops[0].kind == O_REG && ops[1].kind == O_REG && sz > 1 && (ops[0].reg == 0 || ops[1].reg == 0) && !(ops[0].reg == 0 && ops[1].reg == 0 && sz == 4)) {
      int r = ops[0].reg == 0 ? ops[1].reg : ops[0].reg;
      if (pfx) bput(b, pfx);
      if (sz == 2) bput(b, 0x66);
      if (sz == 8 || r >= 8) bput(b, 0x40 | (sz == 8 ? 8 : 0) | (r >= 8 ? 1 : 0));
      bput(b, 0x90 + (r & 7));
      return;
    }
    {
      Opd *rg = ops[0].kind == O_REG ? &ops[0] : &ops[1], *rmo = ops[0].kind == O_REG ? &ops[1] : &ops[0];
      if (rg->kind != O_REG) { fail(a, "bad operands for 'xchg'", NULL); return; }
      opc[0] = (uint8_t)(sz == 1 ? 0x86 : 0x87);
      emit_rm(a, sz, opc, 1, rg->reg, true, sz == 1 && !rg->high, rmo, pfx, false);
    }
    return;
  }
  if (!strcmp(base, "cmpxchg") || !strcmp(base, "xadd")) {
    if (n != 2 || ops[0].kind != O_REG) { fail(a, "bad operands for '%s'", mn); return; }
    sz = opsize_of(ops, 1, sfx); opc[0] = 0x0f;
    if (!strcmp(base, "cmpxchg")) opc[1] = (uint8_t)(sz == 1 ? 0xb0 : 0xb1); else opc[1] = (uint8_t)(sz == 1 ? 0xc0 : 0xc1);
    emit_rm(a, sz, opc, 2, ops[0].reg, true, sz == 1 && !ops[0].high, &ops[1], pfx, false);
    return;
  }
  if (!strcmp(base, "cmpxchg8b") || !strcmp(base, "cmpxchg16b")) {
    opc[0] = 0x0f; opc[1] = 0xc7;
    emit_rm(a, base[7] == '1' ? 8 : 4, opc, 2, 1, false, false, &ops[0], pfx, false);
    return;
  }
  if (!strcmp(base, "bswap")) {
    int r = ops[0].reg;
    if (n != 1 || ops[0].kind != O_REG || ops[0].size < 4) { fail(a, "bad operands for 'bswap'", NULL); return; }
    if (pfx) bput(b, pfx);
    if (ops[0].size == 8 || r >= 8) bput(b, 0x40 | (ops[0].size == 8 ? 8 : 0) | (r >= 8 ? 1 : 0));
    bput(b, 0x0f); bput(b, 0xc8 + (r & 7));
    return;
  }
  if (!strcmp(base, "bt") || !strcmp(base, "bts") || !strcmp(base, "btr") || !strcmp(base, "btc")) {
    int ext = base[2] == 0 ? 4 : base[2] == 's' ? 5 : base[2] == 'r' ? 6 : 7;
    if (n != 2) { fail(a, "bad operands for '%s'", mn); return; }
    sz = opsize_of(ops, 2, sfx); need_size(a, sz); if (a->failed) return;
    if (ops[0].kind == O_IMM) { opc[0] = 0x0f; opc[1] = 0xba; emit_rm(a, sz, opc, 2, ext, false, false, &ops[1], pfx, false); emit_imm(a, ops[0].imm, 1); return; }
    if (ops[0].kind == O_REG) { opc[0] = 0x0f; opc[1] = (uint8_t)(ext == 4 ? 0xa3 : ext == 5 ? 0xab : ext == 6 ? 0xb3 : 0xbb); emit_rm(a, sz, opc, 2, ops[0].reg, true, false, &ops[1], pfx, false); return; }
    fail(a, "bad operands for '%s'", mn); return;
  }
  if (!strcmp(base, "bsf") || !strcmp(base, "bsr") || !strcmp(base, "popcnt") || !strcmp(base, "lzcnt") || !strcmp(base, "tzcnt")) {
    int pf = 0, op2;
    if (n != 2 || ops[1].kind != O_REG) { fail(a, "bad operands for '%s'", mn); return; }
    if (!strcmp(base, "bsf")) op2 = 0xbc; else if (!strcmp(base, "bsr")) op2 = 0xbd;
    else if (!strcmp(base, "popcnt")) { pf = 0xf3; op2 = 0xb8; } else if (!strcmp(base, "lzcnt")) { pf = 0xf3; op2 = 0xbd; } else { pf = 0xf3; op2 = 0xbc; }
    opc[0] = 0x0f; opc[1] = (uint8_t)op2;
    if (ops[1].size == 2 && pf) { bput(b, 0x66); bput(b, pf); emit_rm(a, 0, opc, 2, ops[1].reg, true, false, &ops[0], pfx, false); return; }
    emit_rm(a, ops[1].size, opc, 2, ops[1].reg, true, false, &ops[0], pf ? pf : pfx, false);
    return;
  }
  if (!strcmp(base, "movnti")) { if (n != 2 || ops[0].kind != O_REG) { fail(a, "bad operands", NULL); return; } opc[0] = 0x0f; opc[1] = 0xc3; emit_rm(a, ops[0].size, opc, 2, ops[0].reg, true, false, &ops[1], pfx, false); return; }
  if (!strcmp(base, "clflush")) { opc[0] = 0x0f; opc[1] = 0xae; emit_rm(a, 4, opc, 2, 7, false, false, &ops[0], pfx, false); return; }
  if (!strcmp(base, "call") || !strcmp(base, "jmp")) {
    bool call = base[0] == 'c';
    if (n != 1) { fail(a, "bad operands for '%s'", mn); return; }
    if (ops[0].kind == O_LABEL && !ops[0].star) { if (pfx) bput(b, pfx); bput(b, call ? 0xe8 : 0xe9); add_fix(a, b->n, ops[0].label, ops[0].ldir); bint(b, 0, 4); return; }
    if (ops[0].kind == O_REG || ops[0].kind == O_MEM) {
      Opd t = ops[0];
      opc[0] = 0xff;
      emit_rm(a, 4, opc, 1, call ? 2 : 4, false, false, &t, pfx, false);
      /* default operand size 64: undo the REX.W we did not want (opsz 4 emits none) */
      return;
    }
    fail(a, "bad operands for '%s'", mn); return;
  }
  if (!strcmp(base, "stos") || !strcmp(base, "lods") || !strcmp(base, "movs") || !strcmp(base, "scas") || !strcmp(base, "cmps")) {
    int op = !strcmp(base, "movs") ? 0xa4 : !strcmp(base, "cmps") ? 0xa6 : !strcmp(base, "stos") ? 0xaa : !strcmp(base, "lods") ? 0xac : 0xae;
    if (!sfx) { fail(a, "string instruction needs a size suffix", NULL); return; }
    if (pfx) bput(b, pfx);
    if (sfx == 2) bput(b, 0x66);
    if (sfx == 8) bput(b, 0x48);
    bput(b, op + (sfx == 1 ? 0 : 1));
    return;
  }
  if (!strcmp(base, "prefetch")) { fail(a, "unsupported instruction '%s'", mn); return; }
  fail(a, "unsupported instruction '%s'", mn);
  (void)n;
}

static void add_label(Asm *a, const char *name) {
  Label l;
  if (a->nl == a->capl) { a->capl = a->capl ? a->capl * 2 : 16; a->labels = realloc(a->labels, (size_t)a->capl * sizeof l); }
  l.name = strdup(name); l.off = a->code.n;
  a->labels[a->nl++] = l;
}

static void directive(Asm *a, char *d, char *args) {
  Buf *b = &a->code;
  args = trim(args);
  if (!strcmp(d, ".text") || !strcmp(d, ".data") || !strcmp(d, ".globl") || !strcmp(d, ".global") || !strcmp(d, ".type") || !strcmp(d, ".size") ||
      !strcmp(d, ".section") || !strcmp(d, ".file") || !strcmp(d, ".att_syntax") || !strcmp(d, ".code64") || !strcmp(d, ".ident") || !strcmp(d, ".cfi_startproc") || !strcmp(d, ".cfi_endproc") || !strcmp(d, ".local")) return;
  if (!strcmp(d, ".byte") || !strcmp(d, ".word") || !strcmp(d, ".short") || !strcmp(d, ".value") || !strcmp(d, ".long") || !strcmp(d, ".int") || !strcmp(d, ".quad")) {
    int w = !strcmp(d, ".byte") ? 1 : (!strcmp(d, ".word") || !strcmp(d, ".short") || !strcmp(d, ".value")) ? 2 : (!strcmp(d, ".long") || !strcmp(d, ".int")) ? 4 : 8;
    char *p = args;
    while (*p) {
      char *c = p, *e;
      int depth = 0;
      Ex ex;
      for (e = p; *e && !(*e == ',' && !depth); e++) { if (*e == '(') depth++; else if (*e == ')') depth--; }
      { char save = *e; *e = 0; ex.p = trim(c); ex.bad = false; { int64_t v = ex_or(&ex); if (ex.bad) fail(a, "bad data expression '%s'", c); bint(b, v, w); } *e = save; }
      p = *e ? e + 1 : e;
    }
    return;
  }
  if (!strcmp(d, ".zero") || !strcmp(d, ".skip") || !strcmp(d, ".space")) { Ex ex; int64_t n, i; ex.p = args; ex.bad = false; n = ex_or(&ex); for (i = 0; i < n; i++) bput(b, 0); return; }
  if (!strcmp(d, ".ascii") || !strcmp(d, ".asciz") || !strcmp(d, ".string")) {
    char *p = strchr(args, '"');
    if (!p) { fail(a, "bad string directive", NULL); return; }
    for (p++; *p && *p != '"'; p++) {
      int c = (unsigned char)*p;
      if (c == '\\' && p[1]) { p++; c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == '0' ? 0 : (unsigned char)*p; }
      bput(b, c);
    }
    if (strcmp(d, ".ascii")) bput(b, 0);
    return;
  }
  if (!strcmp(d, ".align") || !strcmp(d, ".balign") || !strcmp(d, ".p2align")) {
    Ex ex; int64_t n, al;
    ex.p = args; ex.bad = false; n = ex_or(&ex);
    al = !strcmp(d, ".p2align") ? (1LL << n) : n;
    if (al <= 0 || al > 4096) { fail(a, "bad alignment", NULL); return; }
    while (b->n % (size_t)al) bput(b, 0x90);
    return;
  }
  fail(a, "unsupported directive '%s'", d);
}

static void do_line(Asm *a, char *line) {
  char *s = trim(line), *p;
  int pfx = 0;
  /* labels */
  for (;;) {
    char *c;
    s = trim(s);
    if (!*s) return;
    c = s;
    while (isalnum((unsigned char)*c) || *c == '_' || *c == '.' || *c == '$') c++;
    if (c > s && *c == ':') { *c = 0; add_label(a, s); s = c + 1; continue; }
    break;
  }
  if (*s == '.') {
    char *sp = s;
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    if (*sp) *sp++ = 0;
    directive(a, s, sp);
    return;
  }
  /* prefixes */
  for (;;) {
    char *sp = s;
    char save;
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    save = *sp; *sp = 0;
    if (!strcmp(s, "lock")) pfx = 0xf0;
    else if (!strcmp(s, "rep") || !strcmp(s, "repe") || !strcmp(s, "repz")) pfx = 0xf3;
    else if (!strcmp(s, "repne") || !strcmp(s, "repnz")) pfx = 0xf2;
    else { *sp = save; break; }
    if (!save) return;
    s = trim(sp + 1);
    if (!*s) return;
  }
  {
    char *sp = s;
    Opd ops[4];
    int n = 0;
    char mn[48];
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    snprintf(mn, sizeof mn, "%.*s", (int)(sp - s), s);
    p = trim(sp);
    memset(ops, 0, sizeof ops);
    if (*p) {
      /* split operands on commas outside parentheses */
      int depth = 0;
      char *st = p, *e;
      for (e = p;; e++) {
        if (*e == '(') depth++;
        else if (*e == ')') depth--;
        if ((*e == ',' && !depth) || !*e) {
          char save = *e;
          *e = 0;
          if (n >= 4) { fail(a, "too many operands", NULL); return; }
          if (!parse_opd(a, st, &ops[n])) return;
          n++;
          if (!save) break;
          st = e + 1;
        }
      }
    }
    /* resolve numeric label references */
    do_insn(a, mn, ops, n, pfx);
  }
}

bool x86_assemble(const char *text, uint8_t **out, int *len, char *err, size_t errn) {
  Asm a;
  char *copy = strdup(text), *line, *save = NULL;
  int i, j;
  memset(&a, 0, sizeof a);
  for (line = copy; line; line = save) {
    char *nl = strchr(line, '\n');
    char *c;
    if (nl) { *nl = 0; save = nl + 1; } else save = NULL;
    /* comments and ';' separators */
    c = strchr(line, '#'); if (c) *c = 0;
    c = line;
    for (;;) {
      char *semi = strchr(c, ';');
      if (semi) *semi = 0;
      do_line(&a, c);
      if (a.failed) goto done;
      if (!semi) break;
      c = semi + 1;
    }
  }
  /* resolve label fixups */
  for (i = 0; i < a.nf; i++) {
    Fix *f = &a.fixes[i];
    long target = -1;
    if (f->dir == 0) { for (j = 0; j < a.nl; j++) if (!strcmp(a.labels[j].name, f->name)) target = (long)a.labels[j].off; }
    else if (f->dir > 0) { for (j = 0; j < a.nl; j++) if (!strcmp(a.labels[j].name, f->name) && a.labels[j].off >= f->pos) { target = (long)a.labels[j].off; break; } }
    else { for (j = a.nl - 1; j >= 0; j--) if (!strcmp(a.labels[j].name, f->name) && a.labels[j].off <= f->pos) { target = (long)a.labels[j].off; break; } }
    if (target < 0) { fail(&a, "undefined label '%s' (symbol references are not supported)", f->name); goto done; }
    { int32_t rel = (int32_t)(target - (long)(f->pos + 4)); memcpy(a.code.d + f->pos, &rel, 4); }
  }
done:
  free(copy);
  if (a.failed) { snprintf(err, errn, "%s", a.err); return false; }
  *out = a.code.d ? a.code.d : malloc(1);
  *len = (int)a.code.n;
  return true;
}
