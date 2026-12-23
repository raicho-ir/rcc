/* calling convention lowering for aggregates: scalar pieces in registers, or a pointer to a copy */
typedef struct { rch_type t; int off; } Leaf;
typedef struct { int kind; int n; rch_type t[4]; int off[4]; } AggAbi;  /* kind 0: pointer to a copy; kind 1: register pieces */

static void flatten(Type *t, int base, Leaf *out, int *n) {
  t = unqual(t);
  if (*n > 16) return;
  if (t->k == TY_STRUCT || t->k == TY_UNION) {
    Member *m;
    for (m = t->members; m; m = m->next) {
      if (m->bit_width) { if (*n <= 16) { out[*n].t = RCH_I32; out[*n].off = base + m->offset; (*n)++; } }
      else flatten(m->ty, base + m->offset, out, n);
    }
  } else if (t->k == TY_ARRAY) {
    int i, sz = unqual(t->base)->size;
    for (i = 0; i < t->len && *n <= 16; i++) flatten(t->base, base + i * sz, out, n);
  } else if (*n <= 16) { out[*n].t = rtype(t); out[*n].off = base; (*n)++; }
}

static AggAbi agg_abi(Type *t) {
  AggAbi a;
  Leaf lf[20];
  int nl = 0, i, sz;
  t = unqual(t);
  sz = t->size;
  memset(&a, 0, sizeof a);
  if (tgt.arch == ARCH_X64 && tgt.os == OS_WINDOWS) {
    if (sz == 1 || sz == 2 || sz == 4 || sz == 8) { a.kind = 1; a.n = 1; a.t[0] = sz == 1 ? RCH_I8 : sz == 2 ? RCH_I16 : sz == 4 ? RCH_I32 : RCH_I64; }
    return a;
  }
  if (sz > 16 && tgt.arch == ARCH_X64) { a.kind = 2; a.n = (sz + 7) / 8; return a; } /* SysV memory class: copied into the stack argument area */
  if (sz > 16 || sz == 0) return a;
  flatten(t, 0, lf, &nl);
  if (nl > 16) return a;
  a.kind = 1;
  if (tgt.arch == ARCH_X64) {
    int eb;
    for (eb = 0; eb * 8 < sz; eb++) {
      bool sse = true, any = false;
      int nf = 0;
      rch_type ft = RCH_F64;
      for (i = 0; i < nl; i++) if (lf[i].off / 8 == eb) {
        any = true;
        if (lf[i].t != RCH_F32 && lf[i].t != RCH_F64) sse = false;
        nf++; ft = lf[i].t;
      }
      if (!any) sse = false;
      a.off[a.n] = eb * 8;
      a.t[a.n++] = sse ? ((nf == 1 && ft == RCH_F32) ? RCH_F32 : RCH_F64) : RCH_I64;
    }
    return a;
  }
  if (tgt.arch == ARCH_A64) {
    bool hfa = nl >= 1 && nl <= 4 && (lf[0].t == RCH_F32 || lf[0].t == RCH_F64);
    for (i = 0; hfa && i < nl; i++) if (lf[i].t != lf[0].t) hfa = false;
    if (hfa) { for (i = 0; i < nl; i++) { a.t[i] = lf[i].t; a.off[i] = lf[i].off; } a.n = nl; return a; }
    a.n = sz > 8 ? 2 : 1; a.t[0] = a.t[1] = RCH_I64; a.off[1] = 8;
    return a;
  }
  /* RISC-V LP64D */
  if (nl == 1 && (lf[0].t == RCH_F32 || lf[0].t == RCH_F64)) { a.n = 1; a.t[0] = lf[0].t; return a; }
  if (nl == 2) {
    bool f0 = lf[0].t == RCH_F32 || lf[0].t == RCH_F64, f1 = lf[1].t == RCH_F32 || lf[1].t == RCH_F64;
    if ((f0 || f1) && lf[0].t != RCH_PTR + 100) {
      a.n = 2;
      a.t[0] = f0 ? lf[0].t : RCH_I64; a.off[0] = lf[0].off;
      a.t[1] = f1 ? lf[1].t : RCH_I64; a.off[1] = lf[1].off;
      return a;
    }
  }
  a.n = sz > 8 ? 2 : 1; a.t[0] = a.t[1] = RCH_I64; a.off[1] = 8;
  return a;
}

/* a struct result is returned in registers only when it travels in a single piece */
static bool ret_sret(Type *t) {
  AggAbi a;
  t = unqual(t);
  if (!is_aggregate(t)) return false;
  a = agg_abi(t);
  return !(a.kind == 1 && a.n <= 4);
}
static rch_type ret_rtype(Type *t) {
  t = unqual(t);
  if (is_aggregate(t)) { AggAbi a = agg_abi(t); if (a.kind == 1 && a.n <= 4) return a.t[0]; return RCH_VOID; }
  return rtype(t);
}
static rch_type ret_rtype2(Type *t) {
  t = unqual(t);
  if (is_aggregate(t)) { AggAbi a = agg_abi(t); if (a.kind == 1 && a.n >= 2) return a.t[1]; }
  return RCH_VOID;
}
/* signature helper: two-register returns use sig_new2; nfixed == (size_t)-1 means not variadic */
static unsigned ret_nextra(Type *t) { t = unqual(t); if (is_aggregate(t)) { AggAbi a = agg_abi(t); if (a.kind == 1 && a.n >= 2 && a.n <= 4) return (unsigned)a.n - 1; } return 0; }
static unsigned cur_nextra;
static bool cur_x87;
/* long double (x86-64 System V): 16-byte memory class argument, result in st0 */
static bool x87_ld(Type *t) { t = unqual(t); return t->k == TY_LDOUBLE && t->size == 16 && tgt.arch == ARCH_X64; }
#define LD_PAD ((rch_type)(RCH_I32 | RCH_PARAM_STACK))
/* number of 8-byte stack words the register-or-stack parameter list already uses */
static int stack_words(const rch_type *l, size_t n) {
  int ng = 0, nx = 0, ns = 0;
  size_t i;
  for (i = 0; i < n; i++) {
    bool fl = (l[i] & 0x0f) == RCH_F32 || (l[i] & 0x0f) == RCH_F64;
    if (l[i] & RCH_PARAM_STACK) ns++;
    else if (fl) { if (nx < 8) nx++; else ns++; }
    else { if (ng < 6) ng++; else ns++; }
  }
  return ns;
}
static size_t ld_append_params(rch_type *out, size_t n) {
  if (stack_words(out, n) & 1) out[n++] = LD_PAD;
  out[n++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK);
  out[n++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK);
  return n;
}
static rch_sig mk_sig(rch_type ret, rch_type ret2, const rch_type *pt, size_t n, size_t nfixed) {
  if (cur_x87) return rch_sig_new_x87(M, pt, n, nfixed);
  if (ret2 != RCH_VOID) return rch_sig_new2(M, ret, ret2, cur_nextra, pt, n, nfixed);
  if (nfixed != (size_t)-1) return rch_sig_new_va(M, ret, pt, n, nfixed);
  return rch_sig_new(M, ret, pt, n);
}
/* register type list of the declared parameters (sret pointer first); returns the count */
static size_t abi_params(Type *ft, rch_type *out, size_t cap, size_t *nfixed_out) {
  size_t n = 0;
  Param *p;
  if (ret_sret(ft->base)) out[n++] = (rch_type)(RCH_PTR | RCH_PARAM_SRET);
  for (p = ft->params; p && n + 4 < cap; p = p->next) {
    if (n + 70 >= cap) break;
    Type *pt = unqual(p->ty);
    if (is_aggregate(pt)) {
      AggAbi a = agg_abi(pt);
      if (a.kind == 0) out[n++] = RCH_PTR;
      else if (a.kind == 2) { int i; for (i = 0; i < a.n && n < cap; i++) out[n++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK); }
      else { int i; for (i = 0; i < a.n; i++) out[n++] = a.t[i]; }
    } else if (x87_ld(pt)) n = ld_append_params(out, n);
    else out[n++] = rtype(pt);
  }
  if (nfixed_out) *nfixed_out = n;
  return n;
}
static rch_val temp_agg_slot(int size) {
  uint64_t sz = (uint64_t)((size + 15) / 16 * 16 + 16);
  uint32_t s = pool_get(sz, 16);
  PSlot *p = xmalloc(sizeof *p);
  p->slot = s; p->size = sz; p->align = 16;
  VPUSH(tmp_log, p);
  return rch_slotaddr(B, s);
}
