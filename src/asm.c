/* asm.c - GNU-style extended inline assembly for x86_64.
 *
 * Every asm statement becomes a small naked helper function whose body is the template, assembled at
 * compile time by the system assembler.  Operands travel through a block of 8-byte cells whose address is
 * the helper's only argument: inputs are loaded into the registers chosen for them, outputs are stored back
 * after the template.  The helper saves the callee-saved registers it touches, so the surrounding code sees
 * an ordinary function call (no register or memory state is assumed to survive besides the ABI's). */
#include "parse.h"
#include <unistd.h>
#include <ctype.h>

enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15 };
static const char *r64[] = {"rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi","r8","r9","r10","r11","r12","r13","r14","r15"};
static const char *r32[] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
static const char *r16[] = {"ax","cx","dx","bx","sp","bp","si","di","r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w"};
static const char *r8l[] = {"al","cl","dl","bl","spl","bpl","sil","dil","r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b"};
static const char *r8h[] = {"ah","ch","dh","bh"};

typedef struct {
  const char *cons;
  Node *e;
  bool out, rw, mem, imm, matched;
  int reg, match;
  int64_t immv;
  int size;
  const char *name;
} AOp;

static int asm_counter;

static int reg_by_name(const char *n) {
  int i;
  for (i = 0; i < 16; i++) if (!strcmp(n, r64[i]) || !strcmp(n, r32[i]) || !strcmp(n, r16[i]) || !strcmp(n, r8l[i])) return i;
  if (!strcmp(n, "ah")) return RAX;
  if (!strcmp(n, "ch")) return RCX;
  if (!strcmp(n, "dh")) return RDX;
  if (!strcmp(n, "bh")) return RBX;
  return -1;
}

static char *str_lit(void) {
  /* one or more adjacent string literals, with escapes decoded */
  size_t cap = 64, n = 0;
  char *out = xmalloc(cap);
  while (tok->k == T_STR) {
    const char *s = tok->s + 1, *e = tok->s + tok->len - 1;
    while (s < e) {
      int c = (unsigned char)*s++;
      if (c == '\\' && s < e) {
        c = (unsigned char)*s++;
        switch (c) { case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break; case '0': c = 0; break; default: break; }
      }
      if (n + 2 > cap) { cap *= 2; out = realloc(out, cap); }
      out[n++] = (char)c;
    }
    adv();
  }
  out[n] = 0;
  return out;
}

static int parse_operands(AOp *ops, int base, bool out) {
  int n = 0;
  if (at_p(':') || at_p(')')) return 0;
  for (;;) {
    AOp *o = &ops[base + n];
    memset(o, 0, sizeof *o);
    if (at_p('[')) { adv(); if (tok->k == T_ID) { o->name = tok_str(tok); adv(); } expect_p(']'); }
    if (tok->k != T_STR) { error_at(tok->loc, "expected constraint string"); return n; }
    o->cons = str_lit();
    o->out = out;
    expect_p('(');
    o->e = assign_expr();
    expect_p(')');
    n++;
    if (at_p(',')) { adv(); continue; }
    break;
  }
  return n;
}

static int fixed_reg(const char *c) {
  for (; *c; c++) switch (*c) { case 'a': return RAX; case 'b': return RBX; case 'c': return RCX; case 'd': return RDX; case 'S': return RSI; case 'D': return RDI; default: break; }
  return -1;
}

static const char *opname(AOp *o, char mod, char *buf) {
  if (o->imm) { if (mod == 'c' || mod == 'P') snprintf(buf, 48, "%lld", (long long)o->immv); else snprintf(buf, 48, "$%lld", (long long)o->immv); return buf; }
  if (o->mem) { snprintf(buf, 48, "(%%%s)", r64[o->reg]); return buf; }
  {
    int sz = o->size;
    if (mod == 'q') sz = 8; else if (mod == 'k') sz = 4; else if (mod == 'w') sz = 2; else if (mod == 'b') sz = 1;
    if (mod == 'h' && o->reg < 4) { snprintf(buf, 48, "%%%s", r8h[o->reg]); return buf; }
    snprintf(buf, 48, "%%%s", sz >= 8 ? r64[o->reg] : sz == 4 ? r32[o->reg] : sz == 2 ? r16[o->reg] : r8l[o->reg]);
  }
  return buf;
}

static bool extract_text(const char *objpath, uint8_t **out, int *len) {
  FILE *f = fopen(objpath, "rb");
  uint8_t *d;
  long sz;
  uint64_t shoff;
  int shnum, shstr, i;
  bool ok = false, has_rela = false;
  if (!f) return false;
  fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
  d = xmalloc((size_t)sz);
  if (fread(d, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return false; }
  fclose(f);
  if (sz < 64 || memcmp(d, "\177ELF", 4) || d[4] != 2) return false;
  memcpy(&shoff, d + 0x28, 8);
  shnum = d[0x3c] | (d[0x3d] << 8); shstr = d[0x3e] | (d[0x3f] << 8);
  {
    uint64_t stroff;
    memcpy(&stroff, d + shoff + (uint64_t)shstr * 64 + 0x18, 8);
    for (i = 0; i < shnum; i++) {
      uint8_t *sh = d + shoff + (uint64_t)i * 64;
      uint32_t nm; uint64_t off, size;
      memcpy(&nm, sh, 4); memcpy(&off, sh + 0x18, 8); memcpy(&size, sh + 0x20, 8);
      if (!strcmp((char *)d + stroff + nm, ".text")) { *out = xmalloc(size ? size : 1); memcpy(*out, d + off, size); *len = (int)size; ok = true; }
      if (!strcmp((char *)d + stroff + nm, ".rela.text") && size) has_rela = true;
    }
  }
  return ok && !has_rela;
}

static bool assemble_text(const char *text, uint8_t **bytes, int *len) {
  const char *cands[] = {getenv("CC"), "cc", "gcc", "clang", NULL};
  const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  char *s = xfmt("%s/rcc_asm_%d_%d.s", tmp, (int)getpid(), asm_counter);
  char *o = xfmt("%s/rcc_asm_%d_%d.o", tmp, (int)getpid(), asm_counter);
  FILE *f = fopen(s, "w");
  int ci;
  bool ok = false;
  if (!f) return false;
  fputs(text, f);
  fclose(f);
  for (ci = 0; ci < 4 && !ok; ci++) {
    char cmd[2048];
    if (!cands[ci] || !cands[ci][0]) continue;
    snprintf(cmd, sizeof cmd, "%s -c -x assembler '%s' -o '%s' 2>/dev/null", cands[ci], s, o);
    if (system(cmd) == 0 && extract_text(o, bytes, len)) ok = true;
  }
  if (!ok) { /* repeat once, showing the assembler's diagnostics */
    char cmd[2048];
    snprintf(cmd, sizeof cmd, "%s -c -x assembler '%s' -o '%s'", cands[1] ? cands[1] : "cc", s, o);
    if (system(cmd) == 0 && extract_text(o, bytes, len)) ok = true;
  }
  remove(s); remove(o);
  return ok;
}

static Node *lelem(Obj *blk, int i, Loc loc) {
  Node *p = new_add(rvalue(new_var_node(blk, loc)), new_num(i, ty_int, loc), loc);
  Node *d = new_node(N_DEREF, loc);
  d->lhs = p; d->ty = ty_long;
  return d;
}
static Node *stmt_of(Node *e, Loc loc) { Node *n = new_node(N_EXPR, loc); n->lhs = e; return n; }

Node *parse_asm_stmt(Loc loc) {
  /* tok is after the asm keyword */
  AOp ops[32];
  int nout = 0, nin = 0, i, nops;
  char *tmpl;
  Vec clob = {0};
  bool used[16] = {0}, saved_needed[16] = {0};
  int blk_reg = -1;
  const bool win = tgt.os == OS_WINDOWS;
  const int in_reg = win ? RCX : RDI;
  while (at_kw("volatile") || at_kw("__volatile__") || at_kw("__volatile") || at_kw("inline") || at_kw("__inline__") || at_kw("goto")) {
    if (at_kw("goto")) error_at(tok->loc, "asm goto is not supported");
    adv();
  }
  expect_p('(');
  if (tok->k != T_STR) { error_at(tok->loc, "expected assembly template"); return new_node(N_NOP, loc); }
  tmpl = str_lit();
  if (at_p(':')) { adv(); nout = parse_operands(ops, 0, true); }
  if (at_p(':')) { adv(); nin = parse_operands(ops, nout, false); }
  if (at_p(':')) {
    adv();
    while (tok->k == T_STR) { VPUSH(clob, str_lit()); if (at_p(',')) adv(); }
  }
  if (at_p(':')) error_at(tok->loc, "asm goto labels are not supported");
  expect_p(')');
  expect_p(';');
  nops = nout + nin;
  if (!tmpl[0] && !nops) return new_node(N_NOP, loc);
  if (tgt.arch != ARCH_X64) { warn_at(loc, "inline assembly is ignored on this target"); return new_node(N_NOP, loc); }
  if (nops > 30) { error_at(loc, "too many asm operands"); return new_node(N_NOP, loc); }

  /* classify operands */
  for (i = 0; i < nops; i++) {
    AOp *o = &ops[i];
    const char *c = o->cons;
    bool has_r = false, has_m = false, has_i = false;
    const char *p;
    o->reg = -1; o->match = -1;
    for (p = c; *p; p++) {
      if (*p == '+') o->rw = true;
      if (strchr("rqQRgl", *p)) has_r = true;
      if (strchr("moV", *p)) has_m = true;
      if (strchr("inIJKLMNeZEF", *p)) has_i = true;
      if (strchr("xyft", *p)) { error_at(loc, "unsupported asm constraint '%c' (SSE/x87 operands)", *p); return new_node(N_NOP, loc); }
      if (*p == 'g') { has_r = true; }
    }
    o->size = o->e->ty ? unqual(o->e->ty)->size : 8;
    if (o->size > 8 || o->size < 1) o->size = 8;
    if (unqual(o->e->ty)->k == TY_ARRAY || unqual(o->e->ty)->k == TY_FUNC) { o->e = rvalue(o->e); o->size = 8; }
    for (p = c; *p; p++) if (isdigit((unsigned char)*p)) { o->match = *p - '0'; o->matched = true; break; }
    if (o->matched) continue;
    o->reg = fixed_reg(c);
    if (o->reg >= 0) { used[o->reg] = true; continue; }
    if (!o->out && has_i && !(has_r && !is_const_node(o->e))) {
      if (is_const_node(o->e)) { o->imm = true; o->immv = const_eval(rvalue(o->e)); continue; }
      if (!has_r && !has_m) { error_at(loc, "asm operand must be a constant"); return new_node(N_NOP, loc); }
    }
    if (has_m && !has_r) { o->mem = true; continue; }
    if (!has_r && !has_m) { error_at(loc, "unsupported asm constraint '%s'", c); return new_node(N_NOP, loc); }
  }
  for (i = 0; i < clob.n; i++) { int r = reg_by_name(clob.d[i]); if (r >= 0) used[r] = true; }
  /* matching operands share the register of the one they refer to */
  /* pick block register and registers for the free operands */
  {
    static const int pool_free[] = {R11, R10, R9, R8, RSI, RDI, RDX, RCX, RAX};
    static const int pool_saved[] = {RBX, R12, R13, R14, R15, RBP};
    int pi;
    for (i = 0; i < nops; i++) if (ops[i].matched && ops[i].match >= 0 && ops[i].match < nops && ops[ops[i].match].reg >= 0) used[ops[ops[i].match].reg] = true;
    for (pi = 0; pi < 9 && blk_reg < 0; pi++) if (!used[pool_free[pi]]) blk_reg = pool_free[pi];
    if (blk_reg < 0) { error_at(loc, "asm uses too many registers"); return new_node(N_NOP, loc); }
    used[blk_reg] = true;
    for (i = 0; i < nops; i++) {
      AOp *o = &ops[i];
      int k;
      if (o->imm || o->matched || o->reg >= 0) continue;
      for (k = 0; k < 9 && o->reg < 0; k++) if (!used[pool_free[k]] && !(pool_free[k] == in_reg && 0)) { o->reg = pool_free[k]; used[o->reg] = true; }
      for (k = 0; k < 6 && o->reg < 0; k++) if (!used[pool_saved[k]]) { o->reg = pool_saved[k]; used[o->reg] = true; }
      if (o->reg < 0) { error_at(loc, "asm uses too many registers"); return new_node(N_NOP, loc); }
    }
    for (i = 0; i < nops; i++) {
      AOp *o = &ops[i];
      if (o->matched) {
        if (o->match < 0 || o->match >= nops) { error_at(loc, "invalid asm operand number"); return new_node(N_NOP, loc); }
        o->reg = ops[o->match].reg; o->mem = ops[o->match].mem; o->imm = ops[o->match].imm; o->immv = ops[o->match].immv;
      }
    }
  }
  for (i = 0; i < 16; i++) if (used[i] && (i == RBX || i == RBP || i >= R12 || (win && (i == RSI || i == RDI)))) saved_needed[i] = true;

  /* helper text */
  {
    size_t cap = 4096, n = 0;
    char *t = xmalloc(cap), buf[48];
    int k;
#define EMIT(...) do { char _l[512]; int _n = snprintf(_l, sizeof _l, __VA_ARGS__); if (n + (size_t)_n + 1 > cap) { cap = (cap + (size_t)_n) * 2; t = realloc(t, cap); } memcpy(t + n, _l, (size_t)_n); n += (size_t)_n; t[n] = 0; } while (0)
    EMIT(".text\n.globl rcc_asm_helper\nrcc_asm_helper:\n");
    for (k = 0; k < 16; k++) if (saved_needed[k]) EMIT("\tpushq %%%s\n", r64[k]);
    if (blk_reg != in_reg) EMIT("\tmovq %%%s, %%%s\n", r64[in_reg], r64[blk_reg]);
    for (i = 0; i < nops; i++) {
      AOp *o = &ops[i];
      if (o->imm) continue;
      if (o->out && !o->rw && !o->mem) continue;
      EMIT("\tmovq %d(%%%s), %%%s\n", 8 * i, r64[blk_reg], r64[o->reg]);
    }
    /* template */
    {
      const char *p = tmpl;
      int uniq = asm_counter * 100 + 1;
      for (; *p; p++) {
        if (*p == '{') { p++; while (*p && *p != '|' && *p != '}') { char c[2] = {*p, 0}; EMIT("%s", c); p++; } while (*p && *p != '}') p++; if (!*p) break; continue; }
        if (*p != '%') { char c[2] = {*p, 0}; EMIT("%s", c); continue; }
        p++;
        if (*p == '%') { EMIT("%%"); continue; }
        if (*p == '=') { EMIT("%d", uniq); continue; }
        if (*p == '{' || *p == '|' || *p == '}') { char c[2] = {*p, 0}; EMIT("%s", c); continue; }
        {
          char mod = 0;
          int idx = -1;
          if (isalpha((unsigned char)*p) && (isdigit((unsigned char)p[1]) || p[1] == '[')) mod = *p++;
          if (isdigit((unsigned char)*p)) { idx = 0; while (isdigit((unsigned char)*p)) idx = idx * 10 + (*p++ - '0'); p--; }
          else if (*p == '[') {
            char nm[64]; int q = 0;
            p++; while (*p && *p != ']' && q < 63) nm[q++] = *p++;
            nm[q] = 0;
            for (k = 0; k < nops; k++) if (ops[k].name && !strcmp(ops[k].name, nm)) idx = k;
          }
          if (idx < 0 || idx >= nops) { error_at(loc, "invalid asm operand reference"); return new_node(N_NOP, loc); }
          EMIT("%s", opname(&ops[idx], mod, buf));
        }
      }
      EMIT("\n");
    }
    for (i = 0; i < nops; i++) {
      AOp *o = &ops[i];
      if (!o->out || o->mem || o->imm) continue;
      EMIT("\tmovq %%%s, %d(%%%s)\n", r64[o->reg], 8 * i, r64[blk_reg]);
    }
    for (k = 15; k >= 0; k--) if (saved_needed[k]) EMIT("\tpopq %%%s\n", r64[k]);
    EMIT("\tretq\n");
    {
      uint8_t *bytes = NULL;
      int blen = 0;
      Obj *helper, *blk;
      Node *seq_head = NULL, **ap = &seq_head, *blkn;
      Param *pp;
      Type *ft;
      Node *call;
      if (!assemble_text(t, &bytes, &blen)) {
        error_at(loc, "cannot assemble inline assembly (it must be self-contained x86_64 AT&T syntax without symbol references)");
        return new_node(N_NOP, loc);
      }
      pp = xmalloc(sizeof *pp);
      pp->ty = pointer_to(ty_void); pp->name = NULL; pp->next = NULL;
      ft = func_type(ty_void, pp, false, true);
      helper = new_extern_func(xfmt("__rcc_asm_%d", asm_counter), ft);
      helper->is_extern = false; helper->is_static = true; helper->is_def = true; helper->is_used = true;
      helper->asm_bytes = bytes; helper->asm_len = blen;
      asm_counter++;
      blk = new_lvar("<asm>", array_of(ty_long, nops ? nops : 1), loc);
      for (i = 0; i < nops; i++) {
        AOp *o = &ops[i];
        Node *val;
        if (o->imm) continue;
        if (o->out && !o->rw && !o->mem) continue;
        if (o->mem) {
          Node *ad = new_node(N_ADDR, loc);
          ad->lhs = o->e; ad->ty = pointer_to(o->e->ty);
          val = new_cast(ad, ty_long);
        } else val = new_cast(rvalue(o->e), ty_long);
        *ap = stmt_of(new_assign(lelem(blk, i, loc), val, loc), loc);
        ap = &(*ap)->next;
      }
      call = new_node(N_CALL, loc);
      blkn = rvalue(new_var_node(blk, loc));
      blkn->next = NULL;
      call->lhs = rvalue(new_var_node(helper, loc));
      call->args = blkn; call->fn_ty = unqual(helper->ty); call->ty = ty_void;
      *ap = stmt_of(call, loc);
      ap = &(*ap)->next;
      for (i = 0; i < nops; i++) {
        AOp *o = &ops[i];
        if (!o->out || o->mem || o->imm) continue;
        *ap = stmt_of(new_assign(o->e, new_cast(lelem(blk, i, loc), o->e->ty), loc), loc);
        ap = &(*ap)->next;
      }
      {
        Node *b = new_node(N_BLOCK, loc);
        b->body = seq_head;
        b->ival = 1;
        return b;
      }
    }
  }
}
