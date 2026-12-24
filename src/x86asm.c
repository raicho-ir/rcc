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

typedef struct { char *name; int sec; size_t off; } Label;
typedef struct { int sec; size_t pos; char *name; int dir; int64_t add; } Fix;   /* rel32 branch to a label */
typedef struct { int sec; size_t pos; int size; char *sym, *minus; int64_t add; } DFix;  /* data word holding an expression */
typedef struct { int sec; size_t pos; char *sym; int kind; int64_t addend; bool pcrel; } Rel;
typedef struct { char *name; Buf buf; int kind; unsigned flags; unsigned align; } Sec;
typedef struct { char *name; int bind, type, vis; uint64_t size; bool is_const; int64_t cval; bool tbd_size; } Sym;
typedef struct { char *name; int64_t v; } Cst;

typedef struct {
  Sec *secs; int nsecs, capsecs;
  int cur, prev;
  int stack[16], nstack;
  Buf *cb;
  Label *labels; int nl, capl;
  Fix *fixes; int nf, capf;
  DFix *dfix; int ndf, capdf;
  Rel *rels; int nrels, caprels;
  Sym *syms; int nsyms, capsyms;
  Cst *consts; int ncs, capcs;
  bool obj;
  char *imm_sym; int imm_mod; int64_t imm_add; bool imm_used;
  char err[256];
  bool failed;
} Asm;

enum { M_NONE, M_PLT, M_GOTPCREL, M_TLSGD, M_TLSLD, M_GOTTPOFF, M_TPOFF, M_DTPOFF };
enum { RK_PC32 = 0, RK_CALL = 1, RK_ABS64 = 2, RK_ABS32 = 3, RK_GOTPC32 = 4, RK_TLS_GD = 7, RK_TLS_LD = 8, RK_TLS_IE = 9, RK_TLS_LE = 10, RK_DTPOFF = 11, RK_ABS32S = 19 };

static void fail(Asm *a, const char *fmt, const char *s) { if (!a->failed) { snprintf(a->err, sizeof a->err, fmt, s ? s : ""); a->failed = true; } }

/* ------------------------------------------------------------------ operands */
enum { O_NONE, O_REG, O_IMM, O_MEM, O_LABEL };
typedef struct {
  int kind;
  int reg, size;         /* register number and size in bytes */
  bool high;             /* ah, ch, dh, bh */
  int spec;              /* 1 segment register, 2 control, 3 debug, 4 port (%dx) */
  int64_t imm;
  int base, index, scale; /* -1 = none */
  int64_t disp;
  bool rip;
  int seg;               /* 0 none, else prefix byte */
  bool a32;              /* 32-bit address registers (0x67 prefix) */
  bool star;             /* indirect jump/call operand (*%rax / *(%rax)) */
  char *label; int ldir;
  char *sym; int mod;     /* symbol reference (memory/immediate/branch) and its @modifier */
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

static void add_fix(Asm *a, size_t pos, const char *name, int dir, int64_t add);
static bool is_numlabel_ref(const char *s, int *dir) {
  size_t l = strlen(s);
  size_t i;
  if (l < 2) return false;
  for (i = 0; i + 1 < l; i++) if (!isdigit((unsigned char)s[i])) return false;
  if (s[l - 1] == 'f') { *dir = 1; return true; }
  if (s[l - 1] == 'b') { *dir = -1; return true; }
  return false;
}


static int find_const(Asm *a, const char *n, int64_t *v) {
  int i;
  for (i = 0; i < a->ncs; i++) if (!strcmp(a->consts[i].name, n)) { *v = a->consts[i].v; return 1; }
  return 0;
}
static Sym *sym_get(Asm *a, const char *name, bool create) {
  int i;
  for (i = 0; i < a->nsyms; i++) if (!strcmp(a->syms[i].name, name)) return &a->syms[i];
  if (!create) return NULL;
  if (a->nsyms == a->capsyms) { a->capsyms = a->capsyms ? a->capsyms * 2 : 32; a->syms = realloc(a->syms, (size_t)a->capsyms * sizeof(Sym)); }
  memset(&a->syms[a->nsyms], 0, sizeof(Sym));
  a->syms[a->nsyms].name = strdup(name);
  a->syms[a->nsyms].bind = 0;
  return &a->syms[a->nsyms++];
}
static void add_rel(Asm *a, size_t pos, const char *sym, int kind, int64_t addend, bool pcrel) {
  Rel r;
  if (a->nrels == a->caprels) { a->caprels = a->caprels ? a->caprels * 2 : 32; a->rels = realloc(a->rels, (size_t)a->caprels * sizeof r); }
  r.sec = a->cur; r.pos = pos; r.sym = strdup(sym); r.kind = kind; r.addend = addend; r.pcrel = pcrel;
  a->rels[a->nrels++] = r;
}
static bool is_sym_start(int c) { return isalpha(c) || c == '_' || c == '.' || c == '$'; }
static int parse_mod(const char *m) {
  if (!strcasecmp(m, "PLT")) return M_PLT;
  if (!strcasecmp(m, "GOTPCREL") || !strcasecmp(m, "GOTPCRELX") || !strcasecmp(m, "REX_GOTPCRELX")) return M_GOTPCREL;
  if (!strcasecmp(m, "TLSGD")) return M_TLSGD;
  if (!strcasecmp(m, "TLSLD")) return M_TLSLD;
  if (!strcasecmp(m, "GOTTPOFF")) return M_GOTTPOFF;
  if (!strcasecmp(m, "TPOFF")) return M_TPOFF;
  if (!strcasecmp(m, "DTPOFF")) return M_DTPOFF;
  return -1;
}
/* "name[@MOD][+-expr]"  ->  symbol, addend, modifier.  Names that are .set constants fold into the addend. */
static bool split_sym(Asm *a, const char *s, char **sym, int64_t *add, int *mod) {
  const char *p = s;
  char name[256];
  size_t n = 0;
  Ex e;
  int64_t cv;
  *sym = NULL; *add = 0; *mod = M_NONE;
  while (*p == ' ' || *p == '\t') p++;
  if (!is_sym_start((unsigned char)*p)) return false;
  while ((isalnum((unsigned char)*p) || *p == '_' || *p == '.' || *p == '$') && n < sizeof name - 1) name[n++] = *p++;
  name[n] = 0;
  if (*p == '@') {
    char m[32]; size_t k = 0;
    p++;
    while (isalnum((unsigned char)*p) || *p == '_') { if (k < sizeof m - 1) m[k++] = *p; p++; }
    m[k] = 0;
    *mod = parse_mod(m);
    if (*mod < 0) { fail(a, "unsupported relocation modifier '@%s'", m); return false; }
  }
  while (*p == ' ' || *p == '\t') p++;
  if (*p) {
    e.p = p; e.bad = false;
    *add = ex_or(&e);
    ex_ws(&e);
    if (e.bad || *e.p) { fail(a, "bad symbol expression '%s'", s); return false; }
  }
  if (find_const(a, name, &cv)) { *add += cv; return true; }
  *sym = strdup(name);
  return true;
}

static bool parse_opd(Asm *a, char *s, Opd *o) {
  char *p;
  memset(o, 0, sizeof *o);
  o->base = o->index = -1; o->scale = 1;
  s = trim(s);
  if (*s == '*') { o->star = true; s = trim(s + 1); }
  if (!*s) { o->kind = O_NONE; return true; }
  if (*s == '$' && is_sym_start((unsigned char)s[1])) {
    char *sy; int64_t ad; int md;
    if (!split_sym(a, s + 1, &sy, &ad, &md)) return false;
    o->kind = O_IMM; o->imm = ad; o->sym = sy; o->mod = md;
    if (sy) o->imm = 0x7ffffff0;   /* never fits an 8-bit immediate; the real addend travels in disp */
    o->disp = ad;
    return true;
  }
  if (*s == '$') {
    Ex e;
    e.p = s + 1; e.bad = false;
    o->imm = ex_or(&e);
    ex_ws(&e);
    if (e.bad || *e.p) { fail(a, "bad immediate '%s'", s); return false; }
    o->kind = O_IMM;
    return true;
  }
  if (!strcmp(s, "(%dx)")) { o->kind = O_REG; o->reg = 2; o->size = 2; o->spec = 4; return true; }
  if (*s == '%' && !strchr(s, '(') && !strchr(s, ':')) {
    static const char *const SEG[] = {"es", "cs", "ss", "ds", "fs", "gs", NULL};
    int si;
    o->spec = 0;
    for (si = 0; SEG[si]; si++) if (!strcmp(s + 1, SEG[si])) { o->kind = O_REG; o->reg = si; o->size = 2; o->spec = 1; return true; }
    if ((s[1] == 'c' || s[1] == 'd') && s[2] == 'r' && isdigit((unsigned char)s[3]) && strlen(s) <= 5) {
      o->kind = O_REG; o->reg = atoi(s + 3); o->size = 8; o->spec = s[1] == 'c' ? 2 : 3; return true;
    }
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
      int ndir;
      if (p && is_numlabel_ref(ds, &ndir)) { /* 1f(%rip): reference to a local numeric label */
        o->label = strdup(ds); o->label[strlen(ds) - 1] = 0; o->ldir = ndir; o->disp = 0;
        goto after_disp;
      }
      if (isdigit((unsigned char)*ds) || *ds == '-' || *ds == '+' || *ds == '(' || *ds == '~') {
        e.p = ds; e.bad = false;
        o->disp = ex_or(&e);
        ex_ws(&e);
        if (e.bad || *e.p) { *dend = save; fail(a, "bad displacement '%s'", s); return false; }
      } else {
        /* symbolic displacement or (without parentheses) a branch target / absolute address */
        char *sy; int64_t ad; int md;
        *dend = save;
        { char tmp = *dend; *dend = 0; if (!split_sym(a, ds, &sy, &ad, &md)) { *dend = tmp; return false; } *dend = tmp; }
        if (!sy) { o->disp = ad; goto after_disp; }
        o->sym = sy; o->mod = md; o->disp = ad;
        if (!p) { o->kind = O_LABEL; o->label = sy; o->ldir = 0; return true; }
        goto after_disp;
      }
    }
    after_disp:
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

static void disp32(Asm *a, const Opd *rm) {
  Buf *b = a->cb;
  if (rm->sym) {
    int kind = rm->mod == M_TPOFF ? RK_TLS_LE : rm->mod == M_DTPOFF ? RK_DTPOFF : RK_ABS32S;
    add_rel(a, b->n, rm->sym, kind, rm->disp, false);
    bint(b, 0, 4);
  } else bint(b, rm->disp, 4);
}

/* emit [prefixes][REX][opcode][modrm...] with `regf` in the ModRM reg field and `rm` as register or memory */
static void emit_rm(Asm *a, int opsz, const uint8_t *opc, int nopc, int regf, bool regf_is_reg, bool regf_byte_rex, const Opd *rm, int pfx, bool force_rex)
{
  uint8_t rex = 0;
  bool need = force_rex;
  int mod, rmv;
  Buf *b = a->cb;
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
  if (rm->rip) {
    bput(b, ((regf & 7) << 3) | 5);
    if (rm->label) { add_fix(a, b->n, rm->label, rm->ldir, rm->disp); bint(b, 0, 4); return; }
    if (rm->sym) {
      int kind = rm->mod == M_GOTPCREL ? RK_GOTPC32 : rm->mod == M_TLSGD ? RK_TLS_GD : rm->mod == M_TLSLD ? RK_TLS_LD : rm->mod == M_GOTTPOFF ? RK_TLS_IE : RK_PC32;
      add_rel(a, b->n, rm->sym, kind, rm->disp, true);
      bint(b, 0, 4);
    } else bint(b, rm->disp, 4);
    return;
  }
  if (rm->base < 0 && rm->index < 0) { bput(b, ((regf & 7) << 3) | 4); bput(b, 0x25); disp32(a, rm); return; }
  mod = !rm->sym && rm->disp == 0 && (rm->base & 7) != 5 ? 0 : !rm->sym && fits8(rm->disp) ? 1 : 2;
  if (rm->base < 0) mod = 0;
  rmv = (rm->index >= 0 || (rm->base >= 0 && (rm->base & 7) == 4)) ? 4 : (rm->base & 7);
  bput(b, (mod << 6) | ((regf & 7) << 3) | rmv);
  if (rmv == 4) {
    int sc = rm->scale == 8 ? 3 : rm->scale == 4 ? 2 : rm->scale == 2 ? 1 : 0;
    int idx = rm->index >= 0 ? (rm->index & 7) : 4;
    int bs = rm->base >= 0 ? (rm->base & 7) : 5;
    bput(b, (sc << 6) | (idx << 3) | bs);
  }
  if (rm->base < 0) disp32(a, rm);
  else if (rm->sym) disp32(a, rm);
  else if (mod == 1) bint(b, rm->disp, 1);
  else if (mod == 2) bint(b, rm->disp, 4);
}

static void emit_imm(Asm *a, int64_t v, int size) {
  if (a->imm_sym && !a->imm_used) {
    a->imm_used = true;
    add_rel(a, a->cb->n, a->imm_sym, size == 8 ? RK_ABS64 : size == 4 ? (a->imm_mod == M_NONE ? RK_ABS32S : RK_ABS32S) : RK_ABS32, a->imm_add, false);
    if (size != 4 && size != 8) fail(a, "symbolic immediate needs a 32-bit operand", NULL);
    bint(a->cb, 0, size);
    return;
  }
  bint(a->cb, v, size);
}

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

static void add_fix(Asm *a, size_t pos, const char *name, int dir, int64_t add) {
  Fix f;
  if (a->nf == a->capf) { a->capf = a->capf ? a->capf * 2 : 16; a->fixes = realloc(a->fixes, (size_t)a->capf * sizeof f); }
  f.sec = a->cur; f.pos = pos; f.name = strdup(name); f.dir = dir; f.add = add;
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

static void do_insn(Asm *a, char *mn, Opd *ops, int n, int pfx);

/* system, segment, control-register and port instructions */
static bool do_sys(Asm *a, const char *mn, Opd *ops, int n)
{
  Buf *b = a->cb;
  uint8_t opc[3];
  static const struct { const char *n; int nb; uint8_t b[4]; } fixed[] = {
    {"swapgs",3,{0x0f,0x01,0xf8}},{"sysretq",3,{0x48,0x0f,0x07}},{"sysretl",2,{0x0f,0x07}},{"sysret",2,{0x0f,0x07}},{"rdmsr",2,{0x0f,0x32}},{"wrmsr",2,{0x0f,0x30}},
    {"rdpmc",2,{0x0f,0x33}},{"xsetbv",3,{0x0f,0x01,0xd1}},{"lretq",2,{0x48,0xcb}},{"lret",1,{0xcb}},{"lretl",1,{0xcb}},{"iret",1,{0xcf}},{"iretl",1,{0xcf}},
    {"iretw",2,{0x66,0xcf}},{"pushf",1,{0x9c}},{"pushfq",1,{0x9c}},{"popf",1,{0x9d}},{"popfq",1,{0x9d}},{"lahf",1,{0x9f}},{"sahf",1,{0x9e}},
    {"cwtl",1,{0x98}},{"cltd",1,{0x99}},{"cwtd",2,{0x66,0x99}},{"cbtw",2,{0x66,0x98}},{"fninit",2,{0xdb,0xe3}},{"fnclex",2,{0xdb,0xe2}},
    {"insb",1,{0x6c}},{"insl",1,{0x6d}},{"outsb",1,{0x6e}},{"outsl",1,{0x6f}},{"insw",2,{0x66,0x6d}},{"outsw",2,{0x66,0x6f}},{"ud1",2,{0x0f,0xb9}},
    {"rdpid",0,{0}},{"serialize",3,{0x0f,0x01,0xe8}},{"xtest",3,{0x0f,0x01,0xd6}},{"stac",3,{0x0f,0x01,0xcb}},{"clac",3,{0x0f,0x01,0xca}},{"lock",0,{0}},
    {"vmcall",3,{0x0f,0x01,0xc1}},{"vmlaunch",3,{0x0f,0x01,0xc2}},{"vmresume",3,{0x0f,0x01,0xc3}},{"vmxoff",3,{0x0f,0x01,0xc4}},{"tpause",0,{0}},
    {"fnop",2,{0xd9,0xd0}},{"fchs",2,{0xd9,0xe0}},{"fabs",2,{0xd9,0xe1}},{"fld1",2,{0xd9,0xe8}},{"fldz",2,{0xd9,0xee}},
    {NULL,0,{0}}};
  /* group 0F 01 / 0F 00 / 0F AE / 0F C7 with a memory or register operand and an opcode extension */
  static const struct { const char *n; uint8_t o1, o2; int nb, ext; bool memonly; int sz; } grp[] = {
    {"lgdt",0x0f,0x01,2,2,true,0},{"lgdtq",0x0f,0x01,2,2,true,0},{"lidt",0x0f,0x01,2,3,true,0},{"lidtq",0x0f,0x01,2,3,true,0},
    {"sgdt",0x0f,0x01,2,0,true,0},{"sidt",0x0f,0x01,2,1,true,0},{"lmsw",0x0f,0x01,2,6,false,2},{"smsw",0x0f,0x01,2,4,false,2},{"invlpg",0x0f,0x01,2,7,true,0},
    {"lldt",0x0f,0x00,2,2,false,2},{"ltr",0x0f,0x00,2,3,false,2},{"sldt",0x0f,0x00,2,0,false,2},{"str",0x0f,0x00,2,1,false,2},
    {"verr",0x0f,0x00,2,4,false,2},{"verw",0x0f,0x00,2,5,false,2},
    {"fxsave",0x0f,0xae,2,0,true,0},{"fxrstor",0x0f,0xae,2,1,true,0},{"ldmxcsr",0x0f,0xae,2,2,true,0},{"stmxcsr",0x0f,0xae,2,3,true,0},
    {"xsave",0x0f,0xae,2,4,true,0},{"xrstor",0x0f,0xae,2,5,true,0},{"xsaveopt",0x0f,0xae,2,6,true,0},
    {"fxsave64",0x0f,0xae,2,0,true,8},{"fxrstor64",0x0f,0xae,2,1,true,8},{"xsave64",0x0f,0xae,2,4,true,8},{"xrstor64",0x0f,0xae,2,5,true,8},
    {"xsavec",0x0f,0xc7,2,4,true,0},{"xsaves",0x0f,0xc7,2,5,true,0},{"xsavec64",0x0f,0xc7,2,4,true,8},
    {"fldcw",0xd9,0,1,5,true,0},{"fnstcw",0xd9,0,1,7,true,0},{"fnstsw",0xdd,0,1,7,true,0},
    {NULL,0,0,0,0,false,0}};
  int i, k;
  for (i = 0; fixed[i].n; i++) if (!strcmp(mn, fixed[i].n) && fixed[i].nb && n == 0) {
    for (k = 0; k < fixed[i].nb; k++) bput(b, fixed[i].b[k]);
    return true;
  }
  if (!strcmp(mn, "lret") && n == 1 && ops[0].kind == O_IMM) { bput(b, 0xca); bint(b, ops[0].imm, 2); return true; }
  for (i = 0; grp[i].n; i++) if (!strcmp(mn, grp[i].n) && n == 1) {
    if (grp[i].memonly && ops[0].kind == O_REG) { fail(a, "'%s' needs a memory operand", mn); return true; }
    opc[0] = grp[i].o1; opc[1] = grp[i].o2;
    emit_rm(a, grp[i].sz == 8 ? 8 : 4, opc, grp[i].nb, grp[i].ext, false, false, &ops[0], 0, false);
    return true;
  }
  /* rdfsbase & co: F3 REX.W 0F AE /0../3 */
  { static const char *const fs[] = {"rdfsbase", "rdgsbase", "wrfsbase", "wrgsbase", NULL};
    for (i = 0; fs[i]; i++) if (!strcmp(mn, fs[i]) && n == 1 && ops[0].kind == O_REG) {
      opc[0] = 0x0f; opc[1] = 0xae;
      emit_rm(a, ops[0].size == 8 ? 8 : 4, opc, 2, i, false, false, &ops[0], 0xf3, false);
      return true;
    }
  }
  if ((!strcmp(mn, "rdrand") || !strcmp(mn, "rdseed")) && n == 1 && ops[0].kind == O_REG) {
    opc[0] = 0x0f; opc[1] = 0xc7;
    emit_rm(a, ops[0].size, opc, 2, mn[2] == 'r' ? 6 : 7, false, false, &ops[0], 0, false);
    return true;
  }
  /* mov with segment / control / debug registers */
  if ((!strcmp(mn, "mov") || !strcmp(mn, "movl") || !strcmp(mn, "movw") || !strcmp(mn, "movq")) && n == 2 && (ops[0].spec == 1 || ops[1].spec == 1 || ops[0].spec == 2 || ops[1].spec == 2 || ops[0].spec == 3 || ops[1].spec == 3)) {
    if (ops[0].spec == 1 && ops[1].spec == 0) { /* mov %sreg, r/m */
      opc[0] = 0x8c;
      emit_rm(a, ops[1].kind == O_REG ? (ops[1].size == 8 ? 8 : ops[1].size == 2 ? 2 : 4) : 4, opc, 1, ops[0].reg, false, false, &ops[1], 0, false);
      return true;
    }
    if (ops[1].spec == 1 && ops[0].spec == 0) { /* mov r/m, %sreg */
      Opd src = ops[0];
      if (src.kind == O_REG) src.size = 4;
      opc[0] = 0x8e;
      emit_rm(a, 4, opc, 1, ops[1].reg, false, false, &src, 0, false);
      return true;
    }
    if (ops[0].spec >= 2 && ops[0].spec <= 3 && ops[1].spec == 0 && ops[1].kind == O_REG) { /* mov %crN, r64 */
      opc[0] = 0x0f; opc[1] = ops[0].spec == 2 ? 0x20 : 0x21;
      emit_rm(a, 4, opc, 2, ops[0].reg, true, false, &ops[1], 0, false);
      return true;
    }
    if (ops[1].spec >= 2 && ops[1].spec <= 3 && ops[0].spec == 0 && ops[0].kind == O_REG) { /* mov r64, %crN */
      opc[0] = 0x0f; opc[1] = ops[1].spec == 2 ? 0x22 : 0x23;
      emit_rm(a, 4, opc, 2, ops[1].reg, true, false, &ops[0], 0, false);
      return true;
    }
    fail(a, "bad operands for '%s'", mn);
    return true;
  }
  if ((!strcmp(mn, "push") || !strcmp(mn, "pushq") || !strcmp(mn, "pop") || !strcmp(mn, "popq")) && n == 1 && ops[0].spec == 1 && ops[0].reg >= 4) {
    bool push = mn[1] == 'u';
    bput(b, 0x0f); bput(b, (ops[0].reg == 4 ? 0xa0 : 0xa8) + (push ? 0 : 1));
    return true;
  }
  /* port I/O */
  {
    char base[8];
    int sz = 0;
    size_t l = strlen(mn);
    bool in = !strncmp(mn, "in", 2) && (l == 2 || (l == 3 && strchr("bwl", mn[2])));
    bool out = !strncmp(mn, "out", 3) && (l == 3 || (l == 4 && strchr("bwl", mn[3])));
    (void)base;
    if ((in || out) && n == 2) {
      Opd *r = in ? &ops[1] : &ops[0], *p = in ? &ops[0] : &ops[1];
      bool dx = p->kind == O_REG && p->spec == 4 ? true : (p->kind == O_REG && p->reg == 2 && p->size == 2);
      if (r->kind != O_REG) { fail(a, "bad operands for '%s'", mn); return true; }
      sz = r->size;
      if (sz == 2) bput(b, 0x66);
      if (dx) bput(b, (sz == 1 ? 0xec : 0xed) + (out ? 2 : 0));
      else if (p->kind == O_IMM) { bput(b, (sz == 1 ? 0xe4 : 0xe5) + (out ? 2 : 0)); bput(b, (int)p->imm); }
      else { fail(a, "bad port operand for '%s'", mn); return true; }
      return true;
    }
  }
  return false;
}

static void do_insn(Asm *a, char *mn, Opd *ops, int n, int pfx)
{
  Buf *b = a->cb;
  int sfx = 0, sz;
  char base[32];
  size_t ml = strlen(mn);
  int i, k;
  uint8_t opc[3];
  if (pfx == 0xf0 && 0) {}
  if (do_sys(a, mn, ops, n)) return;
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
    bput(b, 0x0f); bput(b, 0x80 + k); add_fix(a, b->n, ops[0].label, ops[0].ldir, ops[0].disp); bint(b, 0, 4); return;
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
    if (ops[0].kind == O_LABEL && !ops[0].star) { if (pfx) bput(b, pfx); bput(b, call ? 0xe8 : 0xe9); add_fix(a, b->n, ops[0].label, ops[0].ldir, ops[0].disp); bint(b, 0, 4); return; }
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
  l.name = strdup(name); l.sec = a->cur; l.off = a->cb->n;
  a->labels[a->nl++] = l;
}

/* ---------------------------------------------------------------- sections */
static int sec_index(Asm *a, const char *name, int kind, unsigned flags) {
  int i;
  for (i = 0; i < a->nsecs; i++) if (!strcmp(a->secs[i].name, name)) return i;
  if (a->nsecs == a->capsecs) { a->capsecs = a->capsecs ? a->capsecs * 2 : 8; a->secs = realloc(a->secs, (size_t)a->capsecs * sizeof(Sec)); }
  memset(&a->secs[a->nsecs], 0, sizeof(Sec));
  a->secs[a->nsecs].name = strdup(name);
  a->secs[a->nsecs].kind = kind;
  a->secs[a->nsecs].flags = flags;
  a->secs[a->nsecs].align = 1;
  return a->nsecs++;
}
static void use_sec(Asm *a, int idx) { a->prev = a->cur; a->cur = idx; a->cb = &a->secs[idx].buf; }
static void switch_named(Asm *a, const char *name, const char *fl, const char *type) {
  int kind = 8;
  unsigned flags = 9;
  if (!strcmp(name, ".text")) { kind = 0; flags = 13; }
  else if (!strcmp(name, ".data")) { kind = 2; flags = 11; }
  else if (!strcmp(name, ".bss")) { kind = 3; flags = 11; }
  else if (!strcmp(name, ".rodata")) { kind = 1; flags = 9; }
  else if (!strcmp(name, ".tdata")) { kind = 4; flags = 11; }
  else if (!strcmp(name, ".tbss")) { kind = 5; flags = 11; }
  else if (!strcmp(name, ".note.GNU-stack")) { kind = 7; flags = 0; }
  else {
    if (fl) {
      const char *p;
      flags = 0;
      for (p = fl; *p; p++) { if (*p == 'a') flags |= 8; if (*p == 'w') flags |= 2; if (*p == 'x') flags |= 4; }
      flags |= 1;
    }
    if (type && !strcmp(type, "nobits")) kind = 3;
  }
  use_sec(a, sec_index(a, name, kind, flags));
}

/* ------------------------------------------------------------ expressions */
typedef struct { char *sym, *minus; int64_t add; } SExp;

static bool parse_sexp(Asm *a, const char *s, SExp *x) {
  const char *p = s;
  int sign = 1;
  memset(x, 0, sizeof *x);
  for (;;) {
    char term[256];
    int depth = 0;
    size_t n = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '-') { sign = -sign; p++; continue; }
    if (*p == '+') { p++; continue; }
    while (*p && !((*p == '+' || *p == '-') && !depth && n > 0 && !(term[n - 1] == '<' || term[n - 1] == '>' || term[n - 1] == '*' || term[n - 1] == '/' || term[n - 1] == '&' || term[n - 1] == '|' || term[n - 1] == '^' || term[n - 1] == '(' || term[n - 1] == 'e' && 0)) && n < sizeof term - 1) {
      if (*p == '(') depth++; else if (*p == ')') depth--;
      term[n++] = *p++;
    }
    term[n] = 0;
    {
      char *t = trim(term);
      if (!*t) { fail(a, "bad expression '%s'", s); return false; }
      if (is_sym_start((unsigned char)*t)) {
        int64_t cv;
        if (find_const(a, t, &cv)) x->add += sign * cv;
        else if (sign > 0 && !x->sym) x->sym = strdup(t);
        else if (sign < 0 && !x->minus) x->minus = strdup(t);
        else if (sign > 0 && x->minus && !x->sym) { x->sym = strdup(t); }
        else { fail(a, "unsupported symbol expression '%s'", s); return false; }
      } else {
        Ex e;
        e.p = t; e.bad = false;
        { int64_t v = ex_or(&e); ex_ws(&e); if (e.bad || *e.p) { fail(a, "bad expression '%s'", s); return false; } x->add += sign * v; }
      }
    }
    if (!*p) break;
    sign = *p == '-' ? -1 : 1;
    p++;
  }
  return true;
}

static void emit_data(Asm *a, int size, const SExp *x) {
  if (!x->sym && !x->minus) { bint(a->cb, x->add, size); return; }
  {
    DFix d;
    if (a->ndf == a->capdf) { a->capdf = a->capdf ? a->capdf * 2 : 16; a->dfix = realloc(a->dfix, (size_t)a->capdf * sizeof d); }
    d.sec = a->cur; d.pos = a->cb->n; d.size = size; d.sym = x->sym; d.minus = x->minus; d.add = x->add;
    a->dfix[a->ndf++] = d;
  }
  bint(a->cb, 0, size);
}

static void pad_to(Asm *a, size_t al, int fill) {
  while (a->cb->n % al) bput(a->cb, fill);
  if (al > a->secs[a->cur].align) a->secs[a->cur].align = (unsigned)al;
}

static int sym_attr_bind(Asm *a, const char *name, int bind) { Sym *s = sym_get(a, name, true); if (bind > s->bind || bind == 0) s->bind = bind; return 0; }

static void split_args(char *args, char **out, int max, int *n) {
  char *p = args;
  *n = 0;
  while (*p && *n < max) {
    char *st = p;
    int depth = 0; bool q = false;
    for (; *p; p++) { if (*p == '"') q = !q; if (!q) { if (*p == '(') depth++; else if (*p == ')') depth--; else if (*p == ',' && !depth) break; } }
    if (*p) *p++ = 0;
    out[(*n)++] = trim(st);
  }
}

static int ifdepth_skip(Asm *a);

static void directive(Asm *a, char *d, char *args) {
  Buf *b;
  char *av[16];
  int nav;
  args = trim(args);
  if (!strncmp(d, ".cfi_", 5) || !strcmp(d, ".file") || !strcmp(d, ".att_syntax") || !strcmp(d, ".code64") || !strcmp(d, ".ident") || !strcmp(d, ".loc") ||
      !strcmp(d, ".addrsig") || !strcmp(d, ".addrsig_sym") || !strcmp(d, ".arch") || !strcmp(d, ".machine") || !strcmp(d, ".option") || !strcmp(d, ".subsections_via_symbols")) return;
  if (!strcmp(d, ".intel_syntax")) { fail(a, "Intel syntax is not supported (use AT&T syntax)", NULL); return; }
  split_args(args, av, 16, &nav);
  if (!strcmp(d, ".text") || !strcmp(d, ".data") || !strcmp(d, ".bss") || !strcmp(d, ".rodata")) { switch_named(a, d, NULL, NULL); return; }
  if (!strcmp(d, ".section") || !strcmp(d, ".pushsection")) {
    const char *fl = NULL, *type = NULL;
    char *nm = nav > 0 ? av[0] : NULL;
    if (!nm) { fail(a, ".section needs a name", NULL); return; }
    if (nav > 1 && av[1][0] == '"') { av[1]++; { char *e = strchr(av[1], '"'); if (e) *e = 0; } fl = av[1]; }
    if (nav > 2 && (av[2][0] == '@' || av[2][0] == '%')) type = av[2] + 1;
    if (nm[0] == '"') { nm++; { char *e = strchr(nm, '"'); if (e) *e = 0; } }
    if (!strcmp(d, ".pushsection") && a->nstack < 16) a->stack[a->nstack++] = a->cur;
    switch_named(a, nm, fl, type);
    if (!strcmp(d, ".pushsection")) a->prev = a->stack[a->nstack - 1];
    return;
  }
  if (!strcmp(d, ".popsection")) { if (a->nstack > 0) use_sec(a, a->stack[--a->nstack]); return; }
  if (!strcmp(d, ".previous")) { use_sec(a, a->prev); return; }
  b = a->cb;
  if (!strcmp(d, ".globl") || !strcmp(d, ".global")) { int i; for (i = 0; i < nav; i++) sym_attr_bind(a, av[i], 1); return; }
  if (!strcmp(d, ".weak")) { int i; for (i = 0; i < nav; i++) sym_attr_bind(a, av[i], 2); return; }
  if (!strcmp(d, ".local")) { int i; for (i = 0; i < nav; i++) sym_get(a, av[i], true); return; }
  if (!strcmp(d, ".hidden") || !strcmp(d, ".protected") || !strcmp(d, ".internal")) {
    int i;
    for (i = 0; i < nav; i++) sym_get(a, av[i], true)->vis = d[1] == 'h' || d[1] == 'i' ? 1 : 2;
    return;
  }
  if (!strcmp(d, ".type")) {
    if (nav >= 2) {
      const char *t = av[1] + (av[1][0] == '@' || av[1][0] == '%' ? 1 : 0);
      sym_get(a, av[0], true)->type = !strcmp(t, "function") || !strcmp(t, "gnu_indirect_function") ? 1 : !strcmp(t, "object") ? 2 : !strcmp(t, "tls_object") ? 3 : 0;
    }
    return;
  }
  if (!strcmp(d, ".size")) {
    if (nav >= 2) {
      Sym *s = sym_get(a, av[0], true);
      char *e = av[1];
      if (e[0] == '.' && (e[1] == '-' || e[1] == ' ')) {
        int i;
        for (i = a->nl - 1; i >= 0; i--) if (!strcmp(a->labels[i].name, av[0])) { s->size = a->cb->n - a->labels[i].off; break; }
      } else { Ex x; x.p = e; x.bad = false; s->size = (uint64_t)ex_or(&x); }
    }
    return;
  }
  if (!strcmp(d, ".set") || !strcmp(d, ".equ") || !strcmp(d, ".equiv")) {
    if (nav >= 2) {
      Ex x; Cst c;
      x.p = av[1]; x.bad = false;
      c.v = ex_or(&x);
      if (x.bad) { fail(a, "only constant .set expressions are supported ('%s')", av[1]); return; }
      c.name = strdup(av[0]);
      if (a->ncs == a->capcs) { a->capcs = a->capcs ? a->capcs * 2 : 16; a->consts = realloc(a->consts, (size_t)a->capcs * sizeof c); }
      a->consts[a->ncs++] = c;
    }
    return;
  }
  if (!strcmp(d, ".comm") || !strcmp(d, ".lcomm") || !strcmp(d, ".tcomm")) {
    if (nav >= 2) {
      Ex x; int64_t sz, al = 1;
      int save_cur = a->cur, bssi;
      x.p = av[1]; x.bad = false; sz = ex_or(&x);
      if (nav >= 3) { x.p = av[2]; al = ex_or(&x); }
      bssi = sec_index(a, ".bss", 3, 11);
      use_sec(a, bssi);
      pad_to(a, (size_t)(al > 0 ? al : 1), 0);
      add_label(a, av[0]);
      { Sym *s = sym_get(a, av[0], true); s->size = (uint64_t)sz; s->type = 2; if (d[1] == 'c') s->bind = 2; }
      { int64_t i; for (i = 0; i < sz; i++) bput(a->cb, 0); }
      use_sec(a, save_cur);
    }
    return;
  }
  if (!strcmp(d, ".byte") || !strcmp(d, ".word") || !strcmp(d, ".short") || !strcmp(d, ".value") || !strcmp(d, ".2byte") || !strcmp(d, ".hword") ||
      !strcmp(d, ".long") || !strcmp(d, ".int") || !strcmp(d, ".4byte") || !strcmp(d, ".quad") || !strcmp(d, ".8byte")) {
    int w = !strcmp(d, ".byte") ? 1 : (!strcmp(d, ".word") || !strcmp(d, ".short") || !strcmp(d, ".value") || !strcmp(d, ".2byte") || !strcmp(d, ".hword")) ? 2 :
            (!strcmp(d, ".long") || !strcmp(d, ".int") || !strcmp(d, ".4byte")) ? 4 : 8;
    int i;
    for (i = 0; i < nav; i++) {
      SExp x;
      if (!av[i][0]) continue;
      if (!parse_sexp(a, av[i], &x)) return;
      if ((x.sym || x.minus) && w < 4) { fail(a, "symbolic value needs a 4 or 8 byte directive", NULL); return; }
      emit_data(a, w, &x);
    }
    return;
  }
  if (!strcmp(d, ".zero") || !strcmp(d, ".skip") || !strcmp(d, ".space")) {
    Ex ex; int64_t n, i, fill = 0;
    ex.p = nav > 0 ? av[0] : "0"; ex.bad = false; n = ex_or(&ex);
    if (nav > 1) { ex.p = av[1]; fill = ex_or(&ex); }
    for (i = 0; i < n; i++) bput(b, (int)fill);
    return;
  }
  if (!strcmp(d, ".fill")) {
    Ex ex; int64_t rep, sz = 1, val = 0, i;
    ex.p = av[0]; ex.bad = false; rep = ex_or(&ex);
    if (nav > 1) { ex.p = av[1]; sz = ex_or(&ex); }
    if (nav > 2) { ex.p = av[2]; val = ex_or(&ex); }
    for (i = 0; i < rep; i++) bint(b, val, (int)(sz > 8 ? 8 : sz));
    return;
  }
  if (!strcmp(d, ".ascii") || !strcmp(d, ".asciz") || !strcmp(d, ".string")) {
    char *p = strchr(args, '"');
    while (p) {
      for (p++; *p && *p != '"'; p++) {
        int c = (unsigned char)*p;
        if (c == '\\' && p[1]) {
          p++;
          switch (*p) {
            case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break; case 'b': c = 8; break; case 'f': c = 12; break;
            case 'v': c = 11; break; case 'a': c = 7; break; case '"': c = '"'; break; case '\\': c = '\\'; break;
            case 'x': { int v = 0, k = 0; while (k < 2 && isxdigit((unsigned char)p[1])) { v = v * 16 + (isdigit((unsigned char)p[1]) ? p[1] - '0' : (tolower((unsigned char)p[1]) - 'a' + 10)); p++; k++; } c = v; break; }
            default:
              if (*p >= '0' && *p <= '7') { int v = *p - '0', k = 1; while (k < 3 && p[1] >= '0' && p[1] <= '7') { v = v * 8 + (p[1] - '0'); p++; k++; } c = v; }
              else c = (unsigned char)*p;
          }
        }
        bput(b, c);
      }
      if (strcmp(d, ".ascii")) bput(b, 0);
      if (*p) p++;
      p = strchr(p, '"');
    }
    return;
  }
  if (!strcmp(d, ".align") || !strcmp(d, ".balign") || !strcmp(d, ".p2align")) {
    Ex ex; int64_t n, al;
    ex.p = nav > 0 ? av[0] : "0"; ex.bad = false; n = ex_or(&ex);
    al = !strcmp(d, ".p2align") ? (1LL << n) : n;
    if (al <= 0 || al > 65536 || (al & (al - 1))) { fail(a, "bad alignment", NULL); return; }
    { int fill = a->secs[a->cur].kind == 0 || (a->secs[a->cur].flags & 4) ? 0x90 : 0; if (nav > 1 && av[1][0]) { ex.p = av[1]; fill = (int)ex_or(&ex); } pad_to(a, (size_t)al, fill); }
    return;
  }
  fail(a, "unsupported directive '%s'", d);
}

/* ------------------------------------------------------------------ lines */
static bool is_branch_name(const char *mn) {
  int k;
  if (!strcmp(mn, "jmp") || !strcmp(mn, "call") || !strcmp(mn, "jmpq") || !strcmp(mn, "callq")) return true;
  return mn[0] == 'j' && (k = cc_of(mn + 1)) >= 0;
}

static void run_insn(Asm *a, char *mn, Opd *ops, int n, int pfx) {
  size_t start = a->cb->n, end;
  int rel0 = a->nrels, i;
  /* a symbolic immediate */
  a->imm_sym = NULL; a->imm_used = false;
  for (i = 0; i < n; i++) if (ops[i].kind == O_IMM && ops[i].sym) { a->imm_sym = ops[i].sym; a->imm_mod = ops[i].mod; a->imm_add = ops[i].disp; }
  /* bare symbols outside branches are absolute memory operands */
  if (!is_branch_name(mn)) for (i = 0; i < n; i++) if (ops[i].kind == O_LABEL && ops[i].sym) { ops[i].kind = O_MEM; }
  if (!strcmp(mn, "jmpq")) mn = "jmp";
  if (!strcmp(mn, "callq")) mn = "call";
  do_insn(a, mn, ops, n, pfx);
  end = a->cb->n;
  for (i = rel0; i < a->nrels; i++) {
    Rel *r = &a->rels[i];
    if (r->pcrel) r->addend -= (int64_t)(end - r->pos);
  }
  /* 32-bit symbolic immediates: R_X86_64_32S for 64-bit operations and push, R_X86_64_32 otherwise */
  if (a->imm_sym && a->imm_used) {
    size_t p = start;
    bool w = false;
    while (p < end && (a->cb->d[p] == 0x66 || a->cb->d[p] == 0x67 || a->cb->d[p] == 0xf0 || a->cb->d[p] == 0xf2 || a->cb->d[p] == 0xf3 || a->cb->d[p] == 0x64 || a->cb->d[p] == 0x65)) p++;
    if (p < end && (a->cb->d[p] & 0xf0) == 0x40) { w = (a->cb->d[p] & 8) != 0; p++; }
    if (p < end && a->cb->d[p] == 0x68) w = true;
    for (i = rel0; i < a->nrels; i++) if (a->rels[i].kind == RK_ABS32S && !a->rels[i].pcrel && !w) a->rels[i].kind = RK_ABS32;
  }
  a->imm_sym = NULL;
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
  if (*s == '.' && !(isdigit((unsigned char)s[1]))) {
    char *sp = s;
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    if (*sp) *sp++ = 0;
    directive(a, s, sp);
    return;
  }
  /* "name = expr" */
  {
    char *eq = strchr(s, '=');
    if (eq && eq > s) {
      char *c = s;
      while (isalnum((unsigned char)*c) || *c == '_' || *c == '.' || *c == '$') c++;
      if (trim(c) == eq) { char nm[128]; snprintf(nm, sizeof nm, "%.*s", (int)(c - s), s); { char buf[512]; snprintf(buf, sizeof buf, "%s,%s", nm, eq + 1); directive(a, ".set", buf); } return; }
    }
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
    run_insn(a, mn, ops, n, pfx);
  }
}

/* conditional assembly and .rept */
typedef struct { bool taking, taken, parent_skip; } Cond;
static Cond conds[32];
static int ncond;
static bool skipping(void) { return ncond && !conds[ncond - 1].taking; }

static void process_text(Asm *a, const char *text);

static void process_line(Asm *a, char *line, const char **rest_lines_unused) {
  char *c = trim(line);
  (void)rest_lines_unused;
  if (!strncmp(c, ".if", 3) || !strcmp(c, ".else") || !strncmp(c, ".elseif", 7) || !strcmp(c, ".endif")) {
    if (!strncmp(c, ".ifdef", 6) || !strncmp(c, ".ifndef", 7) || (!strncmp(c, ".if", 3) && (c[3] == ' ' || c[3] == '\t'))) {
      bool v = false;
      bool par = skipping();
      if (!par) {
        if (c[3] == 'd') { int64_t cv; char *nm = trim(c + 6); v = find_const(a, nm, &cv) || sym_get(a, nm, false) != NULL; }
        else if (c[3] == 'n') { int64_t cv; char *nm = trim(c + 7); v = !(find_const(a, nm, &cv) || sym_get(a, nm, false) != NULL); }
        else { Ex e; e.p = trim(c + 3); e.bad = false; v = ex_or(&e) != 0; }
      }
      if (ncond < 32) { conds[ncond].parent_skip = par; conds[ncond].taking = !par && v; conds[ncond].taken = !par && v; ncond++; }
      return;
    }
    if (!strcmp(c, ".else")) { if (ncond) { conds[ncond - 1].taking = !conds[ncond - 1].parent_skip && !conds[ncond - 1].taken; conds[ncond - 1].taken = true; } return; }
    if (!strcmp(c, ".endif")) { if (ncond) ncond--; return; }
  }
  if (skipping()) return;
  do_line(a, c);
}


/* .macro / .endm */
typedef struct { char *name; int nargs; char *argn[16]; char *argdef[16]; char *body; } Macro;
static Macro macros[128];
static int nmacros;
static int macro_counter;
static Macro *find_macro(const char *w, size_t l) {
  int i;
  for (i = 0; i < nmacros; i++) if (strlen(macros[i].name) == l && !strncmp(macros[i].name, w, l)) return &macros[i];
  return NULL;
}
static char *macro_expand(Macro *m, char **args, int nargs_given) {
  size_t cap = strlen(m->body) * 2 + 256, n = 0;
  char *out = malloc(cap), *p;
  char num[16];
  (void)nargs_given;
  snprintf(num, sizeof num, "%d", macro_counter++);
  for (p = m->body; *p; ) {
    if (*p == '\\') {
      int i, hit = -1;
      size_t l = 0;
      const char *rep = NULL;
      if (p[1] == '@') { rep = num; l = 2; }
      else if (p[1] == '(' && p[2] == ')') { rep = ""; l = 3; }
      else {
        for (i = 0; i < m->nargs; i++) {
          size_t nl = strlen(m->argn[i]);
          if (!strncmp(p + 1, m->argn[i], nl) && !isalnum((unsigned char)p[1 + nl]) && p[1 + nl] != '_' && (hit < 0 || nl > strlen(m->argn[hit]))) hit = i;
        }
        if (hit >= 0) { rep = args[hit] ? args[hit] : ""; l = 1 + strlen(m->argn[hit]); }
      }
      if (rep) {
        size_t rl = strlen(rep);
        if (n + rl + 2 > cap) { cap = (n + rl + 2) * 2; out = realloc(out, cap); }
        memcpy(out + n, rep, rl); n += rl; p += l;
        if (*p == '\\' && p[1] == '(' && p[2] == ')') p += 3; /* \arg\() glue */
        continue;
      }
    }
    if (n + 2 > cap) { cap *= 2; out = realloc(out, cap); }
    out[n++] = *p++;
  }
  out[n] = 0;
  return out;
}
/* try to handle `line` as a macro definition start (consumes following lines) or invocation */
static bool macro_line(Asm *a, char *line, char **save)
{
  char *t = trim(line);
  size_t wl = 0;
  if (!strncmp(t, ".macro", 6) && isspace((unsigned char)t[6])) {
    Macro *m;
    char *hdr = trim(t + 6), *tok;
    size_t cap = 256, n = 0;
    char *body = malloc(cap);
    int depth = 1;
    if (nmacros >= 128) { fail(a, "too many macros", NULL); free(body); return true; }
    m = &macros[nmacros];
    memset(m, 0, sizeof *m);
    for (tok = hdr; *tok && !isspace((unsigned char)*tok) && *tok != ','; tok++) ;
    m->name = strndup(hdr, (size_t)(tok - hdr));
    hdr = tok;
    while (*hdr) {
      char *e, *eq;
      while (*hdr == ' ' || *hdr == '\t' || *hdr == ',') hdr++;
      if (!*hdr) break;
      for (e = hdr; *e && *e != ',' && !isspace((unsigned char)*e); e++) ;
      eq = memchr(hdr, '=', (size_t)(e - hdr));
      if (m->nargs < 16) {
        m->argn[m->nargs] = strndup(hdr, (size_t)((eq ? eq : e) - hdr));
        m->argdef[m->nargs] = eq ? strndup(eq + 1, (size_t)(e - eq - 1)) : NULL;
        { char *col = strchr(m->argn[m->nargs], ':'); if (col) *col = 0; }
        m->nargs++;
      }
      hdr = e;
    }
    body[0] = 0;
    while (*save && depth) {
      char *l2 = *save, *nl2 = strchr(*save, '\n'), *tt;
      if (nl2) { *nl2 = 0; *save = nl2 + 1; } else *save = NULL;
      tt = trim(l2);
      if (!strncmp(tt, ".macro", 6) && isspace((unsigned char)tt[6])) depth++;
      else if (!strcmp(tt, ".endm")) { if (--depth == 0) break; }
      { size_t l = strlen(l2); if (n + l + 2 > cap) { cap = (n + l + 2) * 2; body = realloc(body, cap); } memcpy(body + n, l2, l); n += l; body[n++] = '\n'; body[n] = 0; }
    }
    m->body = body;
    nmacros++;
    return true;
  }
  while (t[wl] && !isspace((unsigned char)t[wl]) && t[wl] != ':' && t[wl] != ';') wl++;
  if (wl && nmacros) {
    Macro *m = find_macro(t, wl);
    if (m) {
      char *args[16] = {0}, *rest = trim(t + wl), *copy, *p, *exp;
      int na = 0, i;
      copy = strdup(rest);
      for (p = copy; *p && na < 16; ) {
        char *e, *eq;
        bool q = false;
        while (*p == ' ' || *p == '\t') p++;
        for (e = p; *e && (q || (*e != ',' && !(isspace((unsigned char)*e) && 0))); e++) if (*e == '"') q = !q;
        { char sv = *e; *e = 0; eq = NULL;
          for (i = 0; i < m->nargs; i++) { size_t nl = strlen(m->argn[i]); if (!strncmp(p, m->argn[i], nl) && p[nl] == '=') { eq = p + nl + 1; args[i] = trim(eq); break; } }
          if (!eq) { while (na < 16 && args[na]) na++; if (na < 16) args[na++] = trim(p); }
          if (!sv) break; p = e + 1; }
      }
      for (i = 0; i < m->nargs; i++) if (!args[i] || !*args[i]) args[i] = m->argdef[i];
      exp = macro_expand(m, args, na);
      process_text(a, exp);
      free(exp); free(copy);
      return true;
    }
  }
  return false;
}

static void process_text(Asm *a, const char *text) {
  char *copy = strdup(text), *line, *save = NULL;
  for (line = copy; line && !a->failed; line = save) {
    char *nl = strchr(line, '\n');
    char *c, *out;
    if (nl) { *nl = 0; save = nl + 1; } else save = NULL;
    if (!skipping() && macro_line(a, line, &save)) continue;
    /* .irp sym,v1,v2,... / .irpc sym,string ... .endr */
    if ((!strncmp(trim(line), ".irp ", 5) || !strncmp(trim(line), ".irpc ", 6)) && !skipping()) {
      char *hdr = trim(line), *vals, *var, *cp;
      bool chars = hdr[4] == 'c';
      size_t cap = 256, n = 0;
      char *body = malloc(cap);
      int depth = 1;
      Macro tmp;
      hdr += chars ? 6 : 5;
      hdr = trim(hdr);
      cp = strdup(hdr);
      vals = strchr(cp, ',');
      if (vals) *vals++ = 0;
      var = trim(cp);
      body[0] = 0;
      while (save && depth) {
        char *l2 = save, *nl2 = strchr(save, '\n'), *t;
        if (nl2) { *nl2 = 0; save = nl2 + 1; } else save = NULL;
        t = trim(l2);
        if (!strncmp(t, ".rept", 5) || !strncmp(t, ".irp", 4)) depth++;
        else if (!strcmp(t, ".endr")) { if (--depth == 0) break; }
        { size_t l = strlen(l2); if (n + l + 2 > cap) { cap = (n + l + 2) * 2; body = realloc(body, cap); } memcpy(body + n, l2, l); n += l; body[n++] = '\n'; body[n] = 0; }
      }
      memset(&tmp, 0, sizeof tmp);
      tmp.name = "irp"; tmp.nargs = 1; tmp.argn[0] = var; tmp.body = body;
      if (vals) {
        char *p2 = trim(vals);
        if (chars) {
          for (; *p2 && !a->failed; p2++) { char one[2] = {*p2, 0}; char *av[1] = {one}; char *ex = macro_expand(&tmp, av, 1); process_text(a, ex); free(ex); }
        } else {
          while (!a->failed) {
            char *e = strchr(p2, ','), *av[1];
            if (e) *e = 0;
            av[0] = trim(p2);
            { char *ex = macro_expand(&tmp, av, 1); process_text(a, ex); free(ex); }
            if (!e) break;
            p2 = e + 1;
          }
        }
      }
      free(cp); free(body);
      continue;
    }
    /* .rept N ... .endr */
    if (!strncmp(trim(line), ".rept", 5) && (isspace((unsigned char)trim(line)[5]))) {
      Ex e; int64_t cnt, i;
      size_t cap = 256, n = 0;
      char *body = malloc(cap);
      int depth = 1;
      e.p = trim(trim(line) + 5); e.bad = false; cnt = ex_or(&e);
      body[0] = 0;
      while (save && depth) {
        char *l2 = save, *nl2 = strchr(save, '\n');
        char *t;
        if (nl2) { *nl2 = 0; save = nl2 + 1; } else save = NULL;
        t = trim(l2);
        if (!strncmp(t, ".rept", 5) || !strncmp(t, ".irp", 4)) depth++;
        else if (!strcmp(t, ".endr")) { if (--depth == 0) break; }
        { size_t l = strlen(l2); if (n + l + 2 > cap) { cap = (n + l + 2) * 2; body = realloc(body, cap); } memcpy(body + n, l2, l); n += l; body[n++] = '\n'; body[n] = 0; }
      }
      if (!skipping()) for (i = 0; i < cnt && !a->failed; i++) process_text(a, body);
      free(body);
      continue;
    }
    /* strip comments and split at ';' outside of strings */
    out = line;
    for (c = line;; ) {
      bool q = false;
      char *seg = c, *e;
      for (e = c; *e; e++) {
        if (*e == '"' && (e == c || e[-1] != '\\')) q = !q;
        if (!q && *e == '#') { *e = 0; break; }
        if (!q && *e == ';') { *e = 0; process_line(a, seg, NULL); if (a->failed) break; seg = e + 1; c = seg; }
      }
      if (a->failed) break;
      process_line(a, seg, NULL);
      break;
    }
    (void)out;
  }
  free(copy);
}

/* ------------------------------------------------------------- resolution */
static int find_label(Asm *a, const char *name, int dir, int sec, size_t pos) {
  int j;
  if (dir == 0) { for (j = 0; j < a->nl; j++) if (!strcmp(a->labels[j].name, name)) return j; return -1; }
  if (dir > 0) { for (j = 0; j < a->nl; j++) if (a->labels[j].sec == sec && !strcmp(a->labels[j].name, name) && a->labels[j].off >= pos) return j; return -1; }
  for (j = a->nl - 1; j >= 0; j--) if (a->labels[j].sec == sec && !strcmp(a->labels[j].name, name) && a->labels[j].off <= pos) return j;
  return -1;
}

static bool is_local_name(const char *n) { return n[0] == '.' && n[1] == 'L'; }

/* symbol table output */
static int xsym_for(Asm *a, XObj *o, const char *name, int *capsyms, int *secsym) {
  int i;
  for (i = 0; i < o->nsyms; i++) if (!strcmp(o->syms[i].name, name)) return i;
  (void)a; (void)capsyms; (void)secsym;
  return -1;
}

static int xsym_add(XObj *o, int *cap, const char *name, int sec, uint64_t value, uint64_t size, int bind, int type, int vis) {
  XSym s;
  if (o->nsyms == *cap) { *cap = *cap ? *cap * 2 : 64; o->syms = realloc(o->syms, (size_t)*cap * sizeof s); }
  s.name = strdup(name); s.sec = sec; s.value = value; s.size = size; s.bind = bind; s.type = type; s.vis = vis;
  o->syms[o->nsyms] = s;
  return o->nsyms++;
}

static bool finish(Asm *a, XObj *o) {
  int i, capsyms = 0, capr = 0;
  int *secsym = calloc((size_t)a->nsecs + 1, sizeof(int));
  for (i = 0; i < a->nsecs; i++) secsym[i] = -1;
  memset(o, 0, sizeof *o);
  /* sections */
  o->nsecs = a->nsecs;
  o->secs = calloc((size_t)a->nsecs + 1, sizeof(XSec));
  for (i = 0; i < a->nsecs; i++) {
    XSec *x = &o->secs[i];
    Sec *s = &a->secs[i];
    x->name = s->name; x->kind = s->kind; x->flags = s->flags; x->align = s->align;
    if (s->kind == 3 || s->kind == 5) { x->bss = s->buf.n; x->data = NULL; x->len = 0; }
    else { x->data = s->buf.d; x->len = s->buf.n; }
  }
  /* defined symbols (named labels) first, locals included, except .L temporaries */
  for (i = 0; i < a->nl; i++) {
    Label *l = &a->labels[i];
    Sym *s;
    if (isdigit((unsigned char)l->name[0]) || is_local_name(l->name)) continue;
    if (xsym_for(a, o, l->name, &capsyms, secsym) >= 0) { a->failed = true; snprintf(a->err, sizeof a->err, "symbol '%s' is defined twice", l->name); return false; }
    s = sym_get(a, l->name, true);
    { int ty = s->type; if (!ty && l->sec >= 0 && (a->secs[l->sec].kind == 4 || a->secs[l->sec].kind == 5)) ty = 3;
      xsym_add(o, &capsyms, l->name, l->sec, l->off, s->size, s->bind, ty, s->vis); }
  }
  /* section helper */
  #define SECSYM(sec) (secsym[sec] >= 0 ? secsym[sec] : (secsym[sec] = xsym_add(o, &capsyms, a->secs[sec].name, sec, 0, 0, 0, 4, 0)))
  /* branches to labels */
  for (i = 0; i < a->nf; i++) {
    Fix *f = &a->fixes[i];
    int j = find_label(a, f->name, f->dir, f->sec, f->pos);
    bool local_ok = false;
    if (j >= 0 && a->labels[j].sec == f->sec) {
      Sym *s = sym_get(a, a->labels[j].name, false);
      local_ok = !a->obj || is_local_name(f->name) || isdigit((unsigned char)f->name[0]) || !s || s->bind == 0;
      if (local_ok) {
        int32_t rel = (int32_t)((long)a->labels[j].off + (long)f->add - (long)(f->pos + 4));
        memcpy(a->secs[f->sec].buf.d + f->pos, &rel, 4);
        continue;
      }
    }
    if (!a->obj) { fail(a, "undefined label '%s' (symbol references are not supported)", f->name); return false; }
    if (f->dir != 0) { fail(a, "undefined numeric label '%s'", f->name); return false; }
    {
      Rel r;
      r.sec = f->sec; r.pos = f->pos; r.sym = f->name; r.kind = RK_CALL; r.addend = f->add - 4; r.pcrel = false;
      if (a->nrels == a->caprels) { a->caprels = a->caprels ? a->caprels * 2 : 32; a->rels = realloc(a->rels, (size_t)a->caprels * sizeof r); }
      a->rels[a->nrels++] = r;
    }
  }
  /* data expressions */
  for (i = 0; i < a->ndf; i++) {
    DFix *d = &a->dfix[i];
    uint8_t *dst = a->secs[d->sec].buf.d + d->pos;
    if (d->minus) {
      int ja = -2, jb;
      int64_t va, vb;
      if (d->sym) { if (!strcmp(d->sym, ".")) { va = (int64_t)d->pos; ja = d->sec; } else { int j = find_label(a, d->sym, 0, 0, 0); if (j >= 0) { va = (int64_t)a->labels[j].off; ja = a->labels[j].sec; } } }
      if (!strcmp(d->minus, ".")) { vb = (int64_t)d->pos; jb = d->sec; }
      else { int j = find_label(a, d->minus, 0, 0, 0); if (j >= 0) { vb = (int64_t)a->labels[j].off; jb = a->labels[j].sec; } else jb = -2; }
      if (d->sym && ja >= 0 && jb == ja) { int64_t v = va - vb + d->add; memcpy(dst, &v, (size_t)d->size); continue; }
      if (d->sym && a->obj && !strcmp(d->minus, ".") && d->size == 4) { Rel r; r.sec = d->sec; r.pos = d->pos; r.sym = d->sym; r.kind = RK_PC32; r.addend = d->add; r.pcrel = false; if (a->nrels == a->caprels) { a->caprels = a->caprels ? a->caprels * 2 : 32; a->rels = realloc(a->rels, (size_t)a->caprels * sizeof r); } a->rels[a->nrels++] = r; continue; }
      fail(a, "unsupported symbol difference '%s'", d->minus); return false;
    }
    if (!a->obj) { fail(a, "symbol references are not supported in inline assembly ('%s')", d->sym); return false; }
    { Rel r; r.sec = d->sec; r.pos = d->pos; r.sym = d->sym; r.kind = d->size == 8 ? RK_ABS64 : RK_ABS32; r.addend = d->add; r.pcrel = false;
      if (d->size != 4 && d->size != 8) { fail(a, "bad relocation size", NULL); return false; }
      if (a->nrels == a->caprels) { a->caprels = a->caprels ? a->caprels * 2 : 32; a->rels = realloc(a->rels, (size_t)a->caprels * sizeof r); }
      a->rels[a->nrels++] = r; }
  }
  if (!a->obj) {
    if (a->nrels) { fail(a, "symbol references are not supported in inline assembly ('%s')", a->rels[0].sym); return false; }
    return true;
  }
  /* relocations */
  o->rels = calloc((size_t)a->nrels + 1, sizeof(XRel));
  (void)capr;
  for (i = 0; i < a->nrels; i++) {
    Rel *r = &a->rels[i];
    XRel *x = &o->rels[o->nrels++];
    int sym, j;
    int64_t add = r->addend;
    j = find_label(a, r->sym, 0, 0, 0);
    if (j >= 0 && is_local_name(r->sym)) { sym = SECSYM(a->labels[j].sec); add += (int64_t)a->labels[j].off; }
    else {
      sym = xsym_for(a, o, r->sym, &capsyms, secsym);
      if (sym < 0) {
        Sym *s = sym_get(a, r->sym, false);
        sym = xsym_add(o, &capsyms, r->sym, -1, 0, 0, s && s->bind == 2 ? 2 : 1, s ? s->type : 0, s ? s->vis : 0);
      }
    }
    x->sec = r->sec; x->off = r->pos; x->kind = r->kind; x->sym = sym; x->addend = add;
  }
  /* symbols that were declared (.globl/.weak/.type) but never defined or referenced still need entries when global */
  for (i = 0; i < a->nsyms; i++) {
    Sym *s = &a->syms[i];
    if (xsym_for(a, o, s->name, &capsyms, secsym) < 0 && s->bind) xsym_add(o, &capsyms, s->name, -1, 0, 0, s->bind, s->type, s->vis);
  }
  free(secsym);
  return true;
}

static void init_asm(Asm *a, bool obj) {
  memset(a, 0, sizeof *a);
  a->obj = obj;
  a->cur = sec_index(a, ".text", 0, 13);
  a->prev = a->cur;
  a->cb = &a->secs[a->cur].buf;
  ncond = 0;
}

bool x86_assemble(const char *text, uint8_t **out, int *len, char *err, size_t errn) {
  Asm a;
  XObj o;
  init_asm(&a, false);
  process_text(&a, text);
  if (!a.failed) finish(&a, &o);
  if (a.failed) { snprintf(err, errn, "%s", a.err); return false; }
  *out = a.secs[0].buf.d ? a.secs[0].buf.d : malloc(1);
  *len = (int)a.secs[0].buf.n;
  return true;
}

bool x86_assemble_obj(const char *text, XObj *out, char *err, size_t errn) {
  Asm a;
  init_asm(&a, true);
  process_text(&a, text);
  if (!a.failed) finish(&a, out);
  if (a.failed) { snprintf(err, errn, "%s", a.err); return false; }
  return true;
}
