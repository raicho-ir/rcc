/* gen.c - AST -> Raicho IR */
#include "parse.h"
#include "raicho.h"

static rch_module *M;
static rch_func *F;
static rch_builder *B;
static rch_block *BLK;
static Obj *FN;
static bool dbg;
static const char *src_name;
static Loc cur_loc;

typedef struct Loop { rch_block *brk, *cont; } Loop;

/* ----------------------------------------------------------- helpers */
static rch_type rtype(Type *t) {
  t = unqual(t);
  switch (t->k) {
    case TY_VOID: return RCH_VOID;
    case TY_BOOL: case TY_CHAR: return RCH_I8;
    case TY_SHORT: return RCH_I16;
    case TY_INT: case TY_ENUM: return RCH_I32;
    case TY_LONG: return t->size == 8 ? RCH_I64 : RCH_I32;
    case TY_LLONG: return RCH_I64;
    case TY_FLOAT: return RCH_F32;
    case TY_DOUBLE: case TY_LDOUBLE: return RCH_F64;
    default: return RCH_PTR;
  }
}
static bool is_agg_or_arr(Type *t) { t = unqual(t); return is_aggregate(t) || t->k == TY_ARRAY || t->k == TY_FUNC; }
static bool sgn(Type *t) { t = unqual(t); return !(t->is_unsigned || t->k == TY_PTR || t->k == TY_BOOL); }
static unsigned algn(Type *t) { int a = unqual(t)->align; return a > 0 ? (unsigned)a : 1; }
static unsigned tw(rch_type t) { switch (t) { case RCH_I8: return 1; case RCH_I16: return 2; case RCH_I32: case RCH_F32: return 4; default: return 8; } }
static unsigned ca(rch_type t, unsigned a) { unsigned w = tw(t), l = 0; if (a > w || !a) a = a ? w : 1; while ((1u << (l + 1)) <= a) l++; return l; } /* log2 of the access alignment */
static rch_type ity(void) { return RCH_I64; }

static void set_loc(Loc l) {
  if (!dbg || l.line <= 0 || l.file < 0 || l.file >= file_names.n) return;
  if (l.file == cur_loc.file && l.line == cur_loc.line && l.col == cur_loc.col) return;
  cur_loc = l;
  rch_builder_set_loc(B, (const char *)file_names.d[l.file], (uint32_t)l.line, (uint32_t)l.col);
}

static void begin_block(rch_block *b) { BLK = b; B = rch_builder_at(b); cur_loc = (Loc){-1, 0, 0}; }
static rch_block *new_block(size_t nargs, const rch_type *tys) { return rch_block_new(F, nargs, tys); }
static rch_block *new_block0(void) { return new_block(0, NULL); }

static rch_val iconst(rch_type t, int64_t v) { return rch_iconst(B, t, v); }

/* a block that has been terminated; code generated after it goes into a fresh unreachable block */
static void start_dead(void) { begin_block(new_block0()); }
static void jump(rch_block *to) { rch_br(B, to, NULL, 0); start_dead(); }
static void jump_to_and_continue(rch_block *to) { rch_br(B, to, NULL, 0); begin_block(to); }

static rch_val ptr_off(rch_val p, int64_t off) {
  if (!off) return p;
  return rch_ptradd(B, p, iconst(RCH_I64, off));
}

/* stack slots are pooled: block-scoped locals and statement-scoped temporaries give their slot back
 * when they go out of scope, so large functions do not end up with one frame slot per temporary */
typedef struct PSlot { uint32_t slot; uint64_t size; uint32_t align; } PSlot;
static Vec pool_free, tmp_log;
static void pool_reset(void) { pool_free.n = 0; tmp_log.n = 0; }
static uint32_t pool_get(uint64_t size, uint32_t align) {
  int i;
  for (i = 0; i < pool_free.n; i++) {
    PSlot *p = pool_free.d[i];
    if (p->size == size && p->align == align) { uint32_t sl = p->slot; pool_free.d[i] = pool_free.d[--pool_free.n]; return sl; }
  }
  return rch_func_slot_new(F, size, align);
}
static void pool_put(uint32_t slot, uint64_t size, uint32_t align) {
  PSlot *p = xmalloc(sizeof *p);
  p->slot = slot; p->size = size; p->align = align;
  VPUSH(pool_free, p);
}
static void var_dims(Obj *v, uint64_t *size, uint32_t *align) {
  int sz = type_is_vla(v->ty) ? 8 : unqual(v->ty)->size;
  int al = v->user_align > unqual(v->ty)->align ? v->user_align : unqual(v->ty)->align;
  *size = sz > 0 ? (uint64_t)sz : 1; *align = (uint32_t)(al > 0 ? al : 1);
}
/* slots for locals */
static uint32_t slot_of(Obj *v) {
  if (v->slot < 0) {
    uint64_t sz; uint32_t al;
    var_dims(v, &sz, &al);
    v->slot = (int)pool_get(sz, al);
  }
  return (uint32_t)v->slot;
}
static void release_locals(int lo, int hi) {
  int i;
  if (!cur_fn) return;
  for (i = lo; i < hi && i < cur_fn->locals.n; i++) {
    Obj *v = cur_fn->locals.d[i];
    uint64_t sz; uint32_t al;
    if (v->slot < 0 || v->is_param) continue;
    var_dims(v, &sz, &al);
    pool_put((uint32_t)v->slot, sz, al);
    v->slot = -1;
  }
}
static rch_val temp_slot_addr(Type *t) {
  int sz = unqual(t)->size;
  uint32_t s = rch_func_slot_new(F, sz > 0 ? (uint64_t)sz : 1, (uint32_t)unqual(t)->align > 0 ? (uint32_t)unqual(t)->align : 1);
  return rch_slotaddr(B, s);
}

/* ---------------------------------------------------- symbols */
static Vec obj_done;
static rch_sym obj_sym(Obj *o);
static void define_global(Obj *o);

#include "abi.inc"
void gen_reset(void) { pool_reset(); obj_done.n = 0; M = NULL; F = NULL; B = NULL; BLK = NULL; FN = NULL; }
static int sret_slot = -1;
static bool def_extras;
static void va_extras(Type *ft, int *ngp, int *nfp);
static rch_sig make_sig(Type *fty, bool *ok, size_t extra_va, const rch_type *va_types) {
  Type *ft = unqual(fty);
  rch_type pt[256];
  size_t n, nf;
  rch_type ret = ret_rtype(ft->base), ret2 = ret_rtype2(ft->base);
  (void)ok;
  cur_nextra = ret_nextra(ft->base);
  cur_x87 = x87_ld(ft->base);
  n = abi_params(ft, pt, 250, &nf);
  if (extra_va || (ft->variadic && va_types)) {
    size_t i;
    for (i = 0; i < extra_va && n < 250; i++) pt[n++] = va_types[i];
    return mk_sig(ret, ret2, pt, n, nf);
  }
  if (ft->variadic && def_extras) {
    int xg, xf, i;
    va_extras(ft, &xg, &xf);
    for (i = 0; i < xg; i++) pt[n++] = RCH_I64;
    for (i = 0; i < xf; i++) pt[n++] = RCH_F64;
    return mk_sig(ret, ret2, pt, n, (size_t)-1);
  }
  if (ft->variadic) return mk_sig(ret, ret2, pt, n, n);
  return mk_sig(ret, ret2, pt, n, (size_t)-1);
}

static rch_sig def_sig(Obj *o) { rch_sig r; def_extras = o->is_def; r = make_sig(o->ty, NULL, 0, NULL); def_extras = false; return r; }
static const char *sym_name(Obj *o) { return o->asm_name ? o->asm_name : o->name; }

static rch_vis obj_vis(const Obj *o) {
  int v = o->vis;
  if (!v && opt_default_vis && !o->is_static) v = opt_default_vis;
  if (v == 3) v = 0;
  return v == 1 ? RCH_VIS_HIDDEN : v == 2 ? RCH_VIS_PROTECTED : RCH_VIS_DEFAULT;
}
static rch_sym obj_sym(Obj *o) {
  if (o->alias_obj) return obj_sym(o->alias_obj);
  if (o->gidx < 0) {
    if (o->is_func) {
      rch_func *f = rch_func_new(M, sym_name(o), def_sig(o), x87_ld(unqual(o->ty)->base) ? RCH_CC_SYSV_X87 : RCH_CC_C);
      o->gidx = (int)rch_func_index(f);
      if (!o->is_def) rch_func_set_attrs(f, RCH_VIS_DEFAULT, RCH_LINK_EXTERN_DECL, RCH_DLL_NONE, o->is_weak ? RCH_FN_WEAKREF : 0);
      else rch_func_set_attrs(f, obj_vis(o), o->is_static ? RCH_LINK_INTERNAL : o->is_inline ? RCH_LINK_WEAK : o->is_weak ? RCH_LINK_WEAK : RCH_LINK_EXTERNAL, RCH_DLL_NONE, (o->is_noreturn ? RCH_FN_NOINLINE | RCH_FN_NORETURN : 0) | (o->asm_bytes ? RCH_FN_NAKED | RCH_FN_NOINLINE : 0));
    } else {
      /* data: defined here or external declaration */
      uint32_t g = rch_global_new(M, sym_name(o), (uint64_t)(unqual(o->ty)->size > 0 ? unqual(o->ty)->size : 1), (uint32_t)(o->user_align > unqual(o->ty)->align ? o->user_align : unqual(o->ty)->align));
      o->gidx = (int)g;
      if (!o->is_def) rch_global_set_attrs(M, g, RCH_VIS_DEFAULT, RCH_LINK_EXTERN_DECL, RCH_DLL_NONE, (o->is_tls ? RCH_GF_TLS : 0) | (o->is_weak ? RCH_GF_WEAKREF : 0));
      else define_global(o);
    }
  }
  return o->is_func ? rch_sym_func((uint32_t)o->gidx) : rch_sym_global((uint32_t)o->gidx);
}

static void define_global(Obj *o) {
  uint32_t g = (uint32_t)o->gidx;
  unsigned flags = 0;
  int size = unqual(o->ty)->size;
  bool is_const = unqual(o->ty)->is_const && !o->is_tls && o->init_data;
  Reloc *r;
  if (o->is_tls) flags |= RCH_GF_TLS;
  if (is_const || (o->section && !strcmp(o->section, ".rodata"))) flags |= RCH_GF_CONST;
  rch_global_set_attrs(M, g, obj_vis(o), o->is_static ? RCH_LINK_INTERNAL : o->is_weak ? RCH_LINK_WEAK : RCH_LINK_EXTERNAL, RCH_DLL_NONE, flags);
  if (o->section && strcmp(o->section, ".rodata") != 0) rch_global_set_section(M, g, o->section);
  if (o->init_data) {
    rch_global_set_init(M, g, o->init_data, (uint64_t)size);
    for (r = o->init_rels; r; r = r->next) rch_global_add_reloc(M, g, (uint64_t)r->offset, obj_sym(r->label), r->addend);
  } else if (size) {
    /* zero initialised */
    static uint8_t zeros[1];
    (void)zeros;
  }
}

/* ----------------------------------------------------- expressions */
static rch_val gen_expr(Node *n);
static rch_val gen_addr(Node *n);
static rch_val gen_cond(Node *n);   /* i8 truth value */
static void gen_stmt(Node *n);

static bool has_cf(Node *n) {
  Node *a;
  if (!n) return false;
  switch (n->k) {
    case N_LOGAND: case N_LOGOR: case N_COND: case N_STMTEXPR: return true;
    case N_NUM: case N_FNUM: case N_CXNUM: case N_STR: case N_VAR: return false;
    default: break;
  }
  if (has_cf(n->lhs) || has_cf(n->rhs) || has_cf(n->cond) || has_cf(n->then) || has_cf(n->els)) return true;
  for (a = n->args; a; a = a->next) if (has_cf(a)) return true;
  return false;
}

typedef struct Held { rch_val v; int slot; rch_type t; } Held;
static Held hold(rch_val v, Type *ty) {
  Held h;
  rch_type t = rtype(ty);
  h.v = v; h.slot = -1; h.t = t;
  if (is_agg_or_arr(ty)) t = RCH_PTR;
  h.t = t;
  h.slot = (int)rch_func_slot_new(F, 8, 8);
  rch_store(B, t, rch_slotaddr(B, (uint32_t)h.slot), v, ca(t, 8));
  return h;
}
static rch_val unhold(Held h) { return rch_load(B, h.t, rch_slotaddr(B, (uint32_t)h.slot), ca(h.t, 8)); }

/* evaluate `first` (address or value) before `second`, surviving control flow in `second` */
static rch_val gen_then(rch_val first, Type *fty, Node *second, rch_val *second_out, rch_val (*fn)(Node *)) {
  if (!has_cf(second)) { *second_out = fn(second); return first; }
  {
    Held h = hold(first, fty);
    *second_out = fn(second);
    return unhold(h);
  }
}


/* long double in memory (16 bytes): x87 extended on x86-64, IEEE binary128 elsewhere; values are held as double */
static bool ld_mem(Type *t) { t = unqual(t); return t->k == TY_LDOUBLE && t->size == 16; }
static rch_val u64c(uint64_t v) { return iconst(RCH_I64, (int64_t)v); }
static rch_val sel64(rch_val c, rch_val x, rch_val y) { return rch_select(B, RCH_I64, c, x, y); }
static void ld_store(rch_val addr, rch_val v) {
  rch_val bits = rch_conv(B, RCH_OP_BITCAST, RCH_I64, v);
  rch_val s = rch_lshr(B, RCH_I64, bits, iconst(RCH_I64, 63));
  rch_val e = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, bits, iconst(RCH_I64, 52)), iconst(RCH_I64, 0x7ff));
  rch_val f = rch_and(B, RCH_I64, bits, u64c(0xfffffffffffffULL));
  rch_val zero = iconst(RCH_I64, 0);
  rch_val isz = rch_eq(B, RCH_I64, e, zero), isi = rch_eq(B, RCH_I64, e, iconst(RCH_I64, 0x7ff));
  rch_val e15 = sel64(isi, iconst(RCH_I64, 0x7fff), sel64(isz, zero, rch_add(B, RCH_I64, e, iconst(RCH_I64, 16383 - 1023))));
  rch_val f2 = sel64(isz, zero, f);
  if (tgt.arch == ARCH_X64) {
    rch_val mant = sel64(isz, zero, rch_or(B, RCH_I64, u64c(1ULL << 63), rch_shl(B, RCH_I64, f, iconst(RCH_I64, 11))));
    rch_store(B, RCH_I64, addr, mant, 3);
    rch_store(B, RCH_I64, ptr_off(addr, 8), rch_or(B, RCH_I64, rch_shl(B, RCH_I64, s, iconst(RCH_I64, 15)), e15), 3);
  } else {
    rch_val hi = rch_or(B, RCH_I64, rch_shl(B, RCH_I64, s, iconst(RCH_I64, 63)),
                  rch_or(B, RCH_I64, rch_shl(B, RCH_I64, e15, iconst(RCH_I64, 48)), rch_lshr(B, RCH_I64, f2, iconst(RCH_I64, 4))));
    rch_store(B, RCH_I64, addr, rch_shl(B, RCH_I64, f2, iconst(RCH_I64, 60)), 3);
    rch_store(B, RCH_I64, ptr_off(addr, 8), hi, 3);
  }
}
static rch_val ld_load(rch_val addr) {
  rch_val lo = rch_load(B, RCH_I64, addr, 3), hi = rch_load(B, RCH_I64, ptr_off(addr, 8), 3);
  rch_val s, e15, f52, rnd, zero = iconst(RCH_I64, 0), t, normal, isinf, e, comb;
  if (tgt.arch == ARCH_X64) {
    s = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, hi, iconst(RCH_I64, 15)), iconst(RCH_I64, 1));
    e15 = rch_and(B, RCH_I64, hi, iconst(RCH_I64, 0x7fff));
    f52 = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, lo, iconst(RCH_I64, 11)), u64c(0xfffffffffffffULL));
    rnd = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, lo, iconst(RCH_I64, 10)), iconst(RCH_I64, 1));
  } else {
    s = rch_lshr(B, RCH_I64, hi, iconst(RCH_I64, 63));
    e15 = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, hi, iconst(RCH_I64, 48)), iconst(RCH_I64, 0x7fff));
    f52 = rch_or(B, RCH_I64, rch_shl(B, RCH_I64, rch_and(B, RCH_I64, hi, u64c(0xffffffffffffULL)), iconst(RCH_I64, 4)), rch_lshr(B, RCH_I64, lo, iconst(RCH_I64, 60)));
    rnd = rch_and(B, RCH_I64, rch_lshr(B, RCH_I64, lo, iconst(RCH_I64, 59)), iconst(RCH_I64, 1));
  }
  t = rch_sub(B, RCH_I64, e15, iconst(RCH_I64, 16383 - 1023));
  isinf = rch_or(B, RCH_I8, rch_eq(B, RCH_I64, e15, iconst(RCH_I64, 0x7fff)), rch_sle(B, RCH_I64, iconst(RCH_I64, 0x7ff), t));
  normal = rch_and(B, RCH_I8, rch_slt(B, RCH_I64, zero, t), rch_xor(B, RCH_I8, isinf, iconst(RCH_I8, 1)));
  e = sel64(isinf, iconst(RCH_I64, 0x7ff), sel64(normal, t, zero));
  /* infinity keeps a zero fraction unless the source was a NaN */
  f52 = sel64(rch_eq(B, RCH_I64, e15, iconst(RCH_I64, 0x7fff)), f52, sel64(normal, f52, zero));
  rnd = sel64(normal, rnd, zero);
  comb = rch_add(B, RCH_I64, rch_or(B, RCH_I64, rch_shl(B, RCH_I64, e, iconst(RCH_I64, 52)), f52), rnd);
  return rch_conv(B, RCH_OP_BITCAST, RCH_F64, rch_or(B, RCH_I64, rch_shl(B, RCH_I64, s, iconst(RCH_I64, 63)), comb));
}
static rch_val load_from(rch_val addr, Type *ty) {
  Type *t = unqual(ty);
  if (is_agg_or_arr(t)) return addr;
  if (ld_mem(t)) return ld_load(addr);
  return rch_load(B, rtype(t), addr, ca(rtype(t), algn(t)));
}
static void store_to(rch_val addr, Type *ty, rch_val v) {
  if (ld_mem(ty)) { ld_store(addr, v); return; }
  rch_store(B, rtype(ty), addr, v, ca(rtype(ty), algn(ty)));
}

#include "vararg.inc"
static void copy_agg(rch_val dst, rch_val src, Type *ty) {
  int sz = unqual(ty)->size;
  if (sz) rch_memcpy(B, dst, src, iconst(RCH_I64, sz));
}

static rch_val bf_load(rch_val addr, Member *m) {
  rch_type t = rtype(m->ty);
  int bits = unqual(m->ty)->size * 8;
  rch_val v = rch_load(B, t, addr, 0);
  int left = bits - m->bit_off - m->bit_width;
  if (left) v = rch_shl(B, t, v, iconst(t, left));
  if (unqual(m->ty)->k == TY_BOOL || unqual(m->ty)->is_unsigned) v = rch_lshr(B, t, v, iconst(t, bits - m->bit_width));
  else v = rch_ashr(B, t, v, iconst(t, bits - m->bit_width));
  return v;
}
static void bf_store(rch_val addr, Member *m, rch_val v) {
  rch_type t = rtype(m->ty);
  int bits = unqual(m->ty)->size * 8;
  uint64_t mask = (m->bit_width >= 64 ? ~0ULL : ((1ULL << m->bit_width) - 1));
  rch_val old = rch_load(B, t, addr, 0);
  rch_val keep = iconst(t, (int64_t)~(mask << m->bit_off));
  rch_val nv = rch_and(B, t, v, iconst(t, (int64_t)mask));
  (void)bits;
  if (m->bit_off) nv = rch_shl(B, t, nv, iconst(t, m->bit_off));
  rch_store(B, t, addr, rch_or(B, t, rch_and(B, t, old, keep), nv), 0);
}

static rch_val member_addr(Node *n) {
  rch_val base = gen_addr(n->lhs);
  return ptr_off(base, n->member->offset);
}

/* ---- conversions */
static rch_val gen_convert(rch_val v, Type *from, Type *to) {
  Type *f = unqual(from), *t = unqual(to);
  rch_type rf = rtype(f), rt = rtype(t);
  if (t->k == TY_VOID) return RCH_NOVAL;
  if (t->k == TY_BOOL) {
    if (is_flonum(f)) { rch_val z = rch_fconst(B, rf, 0.0); rch_val eq = rch_binop(B, RCH_OP_FCMP_EQ, rf, v, z); return rch_xor(B, RCH_I8, eq, iconst(RCH_I8, 1)); }
    if (f->k == TY_PTR) { v = rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, v); rf = RCH_I64; }
    if (f->k == TY_BOOL) return v;
    return rch_ne(B, rf, v, iconst(rf, 0));
  }
  if (is_flonum(f) && is_flonum(t)) {
    if (rf == rt) return v;
    return rch_conv(B, rf == RCH_F32 ? RCH_OP_FPEXT : RCH_OP_FPTRUNC, rt, v);
  }
  if (is_flonum(f) && (is_integer(t))) {
    rch_val r;
    if (rt == RCH_I8 || rt == RCH_I16) {
      r = rch_conv(B, RCH_OP_FPTOSI, RCH_I32, v);
      return rch_trunc(B, rt, r);
    }
    if (t->is_unsigned && rt == RCH_I32) { r = rch_conv(B, RCH_OP_FPTOSI, RCH_I64, v); return rch_trunc(B, RCH_I32, r); }
    return rch_conv(B, t->is_unsigned ? RCH_OP_FPTOUI : RCH_OP_FPTOSI, rt, v);
  }
  if (is_integer(f) && is_flonum(t)) {
    if (rf == RCH_I8 || rf == RCH_I16) { v = sgn(f) ? rch_sext(B, RCH_I32, v) : rch_zext(B, RCH_I32, v); rf = RCH_I32; }
    if (!sgn(f) && rf == RCH_I32) { v = rch_zext(B, RCH_I64, v); return rch_conv(B, RCH_OP_SITOFP, rt, v); }
    return rch_conv(B, sgn(f) ? RCH_OP_SITOFP : RCH_OP_UITOFP, rt, v);
  }
  if (f->k == TY_PTR && t->k == TY_PTR) return v;
  if (f->k == TY_PTR) { /* ptr -> int */
    v = rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, v);
    if (rt == RCH_I64) return v;
    return rch_trunc(B, rt, v);
  }
  if (t->k == TY_PTR) { /* int -> ptr */
    if (rf != RCH_I64) v = sgn(f) ? rch_sext(B, RCH_I64, v) : rch_zext(B, RCH_I64, v);
    return rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, v);
  }
  if (is_integer(f) && is_integer(t)) {
    unsigned bf = rf == RCH_I8 ? 8 : rf == RCH_I16 ? 16 : rf == RCH_I32 ? 32 : 64;
    unsigned bt = rt == RCH_I8 ? 8 : rt == RCH_I16 ? 16 : rt == RCH_I32 ? 32 : 64;
    if (bf == bt) return v;
    if (bf > bt) return rch_trunc(B, rt, v);
    return sgn(f) ? rch_sext(B, rt, v) : rch_zext(B, rt, v);
  }
  return v;
}

static rch_val arith(BinOp op, Type *ty, rch_val a, rch_val b) {
  rch_type t = rtype(ty);
  bool fl = is_flonum(unqual(ty));
  bool s = sgn(ty);
  switch (op) {
    case B_ADD: return fl ? rch_fadd(B, t, a, b) : rch_add(B, t, a, b);
    case B_SUB: return fl ? rch_fsub(B, t, a, b) : rch_sub(B, t, a, b);
    case B_MUL: return fl ? rch_fmul(B, t, a, b) : rch_mul(B, t, a, b);
    case B_DIV: return fl ? rch_fdiv(B, t, a, b) : s ? rch_sdiv(B, t, a, b) : rch_udiv(B, t, a, b);
    case B_MOD: return s ? rch_srem(B, t, a, b) : rch_urem(B, t, a, b);
    case B_AND: return rch_and(B, t, a, b);
    case B_OR: return rch_or(B, t, a, b);
    case B_XOR: return rch_xor(B, t, a, b);
    case B_SHL: return rch_shl(B, t, a, b);
    case B_SHR: return s ? rch_ashr(B, t, a, b) : rch_lshr(B, t, a, b);
    default: return a;
  }
}

static rch_val compare(BinOp op, Type *ty, rch_val a, rch_val b) { /* returns i8 */
  rch_type t = rtype(ty);
  bool s = sgn(ty);
  if (is_flonum(unqual(ty))) {
    switch (op) {
      case B_EQ: return rch_binop(B, RCH_OP_FCMP_EQ, t, a, b);
      case B_NE: return rch_xor(B, RCH_I8, rch_binop(B, RCH_OP_FCMP_EQ, t, a, b), iconst(RCH_I8, 1));
      case B_LT: return rch_binop(B, RCH_OP_FCMP_LT, t, a, b);
      default: return rch_binop(B, RCH_OP_FCMP_LE, t, a, b);
    }
  }
  switch (op) {
    case B_EQ: return rch_eq(B, t, a, b);
    case B_NE: return rch_ne(B, t, a, b);
    case B_LT: return s ? rch_slt(B, t, a, b) : rch_ult(B, t, a, b);
    default: return s ? rch_sle(B, t, a, b) : rch_ule(B, t, a, b);
  }
}

static rch_val to_i8_truth(rch_val v, Type *ty) {
  Type *t = unqual(ty);
  rch_type r = rtype(t);
  if (t->k == TY_BOOL) return v;
  if (is_flonum(t)) { rch_val z = rch_fconst(B, r, 0.0); return rch_xor(B, RCH_I8, rch_binop(B, RCH_OP_FCMP_EQ, r, v, z), iconst(RCH_I8, 1)); }
  if (t->k == TY_PTR || t->k == TY_ARRAY || t->k == TY_FUNC) { v = rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, v); r = RCH_I64; }
  return rch_ne(B, r, v, iconst(r, 0));
}

static rch_val gen_cond(Node *n) {
  switch (n->k) {
    case N_BIN:
      if (n->op >= B_EQ) {
        rch_val a, b;
        a = gen_expr(n->lhs);
        a = gen_then(a, n->lhs->ty, n->rhs, &b, gen_expr);
        return compare(n->op, n->lhs->ty, a, b);
      }
      break;
    case N_LNOT: return rch_xor(B, RCH_I8, gen_cond(n->lhs), iconst(RCH_I8, 1));
    case N_LOGAND: case N_LOGOR: {
      rch_type t8 = RCH_I8;
      rch_block *rhs = new_block0(), *join = new_block(1, &t8);
      rch_val c1 = gen_cond(n->lhs);
      rch_val shortv = iconst(RCH_I8, n->k == N_LOGAND ? 0 : 1);
      if (n->k == N_LOGAND) rch_brif(B, c1, rhs, NULL, 0, join, &shortv, 1);
      else rch_brif(B, c1, join, &shortv, 1, rhs, NULL, 0);
      begin_block(rhs);
      { rch_val c2 = gen_cond(n->rhs); rch_br(B, join, &c2, 1); }
      begin_block(join);
      return rch_block_arg(join, 0);
    }
    case N_NUM: return iconst(RCH_I8, n->ival != 0);
    default: break;
  }
  return to_i8_truth(gen_expr(n), n->ty);
}

static rch_val gen_call(Node *n);
static void gen_call_args(Node *call, rch_val *vals, int *nvals);

static rch_val gen_builtin(Node *n);
#define VALOP(e) (isp ? rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, gen_expr(e)) : gen_expr(e))
static rch_val gen_atomic_i(Node *n) {
  bool isp = n->builtin_ty && unqual(n->builtin_ty)->k == TY_PTR;
  int op = (int)n->ival, via_ptr = (int)(n->ival2 & 2), post = (int)(n->ival2 & 1);
  Node *a[8] = {0};
  int na = 0, i;
  Node *x;
  rch_type rt;
  rch_val p, v;
  for (x = n->args; x && na < 8; x = x->next) a[na++] = x;
  if (op == AT_FENCE) { rch_fence(B); return RCH_NOVAL; }
  if (op == AT_LOCKFREE) return iconst(RCH_I8, 1);
  rt = rtype(n->builtin_ty);
  if (rt == RCH_PTR) rt = RCH_I64;
  p = gen_expr(a[0]);
  (void)i;
  switch (op) {
    case AT_LOAD:
      v = rch_aload(B, rt, p);
      if (via_ptr) { rch_store(B, rt, gen_expr(a[1]), v, ca(rt, 8)); return RCH_NOVAL; }
      return v;
    case AT_STORE:
      v = via_ptr ? rch_load(B, rt, gen_expr(a[1]), ca(rt, 8)) : VALOP(a[1]);
      rch_astore(B, rt, p, v);
      return RCH_NOVAL;
    case AT_CLEAR: rch_astore(B, rt, p, iconst(rt, 0)); return RCH_NOVAL;
    case AT_XCHG: case AT_TAS: {
      rch_val old;
      v = op == AT_TAS ? iconst(rt, 1) : via_ptr ? rch_load(B, rt, gen_expr(a[1]), ca(rt, 8)) : VALOP(a[1]);
      old = rch_armw(B, RCH_OP_ARMW_XCHG, rt, p, v);
      if (via_ptr) { rch_store(B, rt, gen_expr(a[2]), old, ca(rt, 8)); return RCH_NOVAL; }
      if (op == AT_TAS) return rch_ne(B, rt, old, iconst(rt, 0));
      return old;
    }
    case AT_CAS_BOOL: case AT_CAS_VAL: {
      rch_val exp, des, old, ok;
      if (op == AT_CAS_BOOL && (n->ival2 >> 8) >= 4) { /* __atomic_compare_exchange: expected through a pointer */
        rch_val ep = gen_expr(a[1]);
        exp = rch_load(B, rt, ep, ca(rt, 8));
        des = via_ptr ? rch_load(B, rt, gen_expr(a[2]), ca(rt, 8)) : VALOP(a[2]);
        old = rch_acas(B, rt, p, exp, des);
        ok = rch_eq(B, rt, old, exp);
        {
          rch_block *fail = new_block0(), *join = new_block0();
          rch_brif(B, ok, join, NULL, 0, fail, NULL, 0);
          begin_block(fail);
          rch_store(B, rt, ep, old, ca(rt, 8));
          rch_br(B, join, NULL, 0);
          begin_block(join);
        }
        return ok;
      }
      exp = VALOP(a[1]);
      des = VALOP(a[2]);
      old = rch_acas(B, rt, p, exp, des);
      return op == AT_CAS_BOOL ? rch_eq(B, rt, old, exp) : old;
    }
    default: break;
  }
  v = VALOP(a[1]);
  {
    rch_op o = op == AT_ADD ? RCH_OP_ARMW_ADD : op == AT_SUB ? RCH_OP_ARMW_SUB : op == AT_AND ? RCH_OP_ARMW_AND : op == AT_OR ? RCH_OP_ARMW_OR : RCH_OP_ARMW_XOR;
    rch_val old = rch_armw(B, o, rt, p, v);
    if (!post) return old;
    return op == AT_ADD ? rch_add(B, rt, old, v) : op == AT_SUB ? rch_sub(B, rt, old, v) : op == AT_AND ? rch_and(B, rt, old, v) : op == AT_OR ? rch_or(B, rt, old, v) : rch_xor(B, rt, old, v);
  }
}
#undef VALOP
static rch_val gen_atomic(Node *n) {
  int op = (int)n->ival;
  rch_val r = gen_atomic_i(n);
  if (n->builtin_ty && unqual(n->builtin_ty)->k == TY_PTR && r != RCH_NOVAL &&
      op != AT_CAS_BOOL && op != AT_TAS && op != AT_LOCKFREE && !((n->ival2 & 2) && (op == AT_LOAD || op == AT_XCHG)))
    r = rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, r);
  return r;
}

static rch_val gen_expr(Node *n) {
  Type *ty = n->ty ? unqual(n->ty) : NULL;
  set_loc(n->loc);
  switch (n->k) {
    case N_NUM: {
      rch_type t = rtype(ty);
      if (t == RCH_PTR) return rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, iconst(RCH_I64, n->ival));
      if (t == RCH_VOID) return RCH_NOVAL;
      return iconst(t, n->ival);
    }
    case N_FNUM: return rch_fconst(B, rtype(ty), n->fval);
    case N_CXNUM: {
      Type *ct = unqual(n->ty);
      rch_val tmp = temp_agg_slot(ct->size);
      if (ct->is_complex) {
        Type *rt = unqual(ct->members->ty);
        rch_type t = rtype(rt);
        rch_store(B, t, tmp, rch_fconst(B, t, n->fval), ca(t, 8));
        rch_store(B, t, ptr_off(tmp, rt->size), rch_fconst(B, t, n->fval2), ca(t, 8));
      } else {
        rch_store(B, RCH_I64, tmp, iconst(RCH_I64, n->ival), 3);
        rch_store(B, RCH_I64, ptr_off(tmp, 8), iconst(RCH_I64, n->ival_hi), 3);
      }
      return tmp;
    }
    case N_STR: return rch_globaladdr(B, obj_sym(new_string_obj(n->str, n->slen, n->ty, n->loc)));
    case N_VAR: {
      rch_val a = gen_addr(n);
      return load_from(a, n->ty);
    }
    case N_ADDR: {
      if (unqual(n->lhs->ty)->k == TY_FUNC) return gen_addr(n->lhs);
      return gen_addr(n->lhs);
    }
    case N_DEREF: {
      rch_val a = gen_expr(n->lhs);
      return load_from(a, n->ty);
    }
    case N_MEMBER: {
      if (n->member->bit_width) return bf_load(member_addr(n), n->member);
      return load_from(member_addr(n), n->ty);
    }
    case N_CAST: {
      rch_val v = gen_expr(n->lhs);
      if (ty->k == TY_VOID) return RCH_NOVAL;
      return gen_convert(v, n->lhs->ty, n->ty);
    }
    case N_NEG: {
      rch_val v = gen_expr(n->lhs);
      return is_flonum(ty) ? rch_fneg(B, rtype(ty), v) : rch_neg(B, rtype(ty), v);
    }
    case N_NOT: return rch_not(B, rtype(ty), gen_expr(n->lhs));
    case N_LNOT: case N_LOGAND: case N_LOGOR: return rch_zext(B, RCH_I32, gen_cond(n));
    case N_BIN: {
      rch_val a, b;
      a = gen_expr(n->lhs);
      a = gen_then(a, n->lhs->ty, n->rhs, &b, gen_expr);
      if (n->op >= B_EQ) return rch_zext(B, RCH_I32, compare(n->op, n->lhs->ty, a, b));
      if (ty->k == TY_PTR) { /* pointer +/- scaled integer */
        if (n->op == B_SUB) b = rch_neg(B, RCH_I64, b);
        return rch_ptradd(B, a, b);
      }
      if (n->op == B_SHL || n->op == B_SHR) b = gen_convert(b, n->rhs->ty, n->ty);
      return arith(n->op, n->ty, a, b);
    }
    case N_COMMA: gen_expr(n->lhs); return gen_expr(n->rhs);
    case N_COND: {
      rch_block *tb = new_block0(), *eb = new_block0(), *join;
      rch_type jt = is_agg_or_arr(ty) ? RCH_PTR : rtype(ty);
      rch_val c = gen_cond(n->cond), tv, ev;
      if (jt == RCH_VOID) join = new_block0(); else join = new_block(1, &jt);
      rch_brif(B, c, tb, NULL, 0, eb, NULL, 0);
      begin_block(tb);
      tv = gen_expr(n->then);
      if (jt == RCH_VOID) rch_br(B, join, NULL, 0); else rch_br(B, join, &tv, 1);
      begin_block(eb);
      ev = gen_expr(n->els);
      if (jt == RCH_VOID) rch_br(B, join, NULL, 0); else rch_br(B, join, &ev, 1);
      begin_block(join);
      return jt == RCH_VOID ? RCH_NOVAL : rch_block_arg(join, 0);
    }
    case N_ASSIGN: {
      rch_val addr, v;
      Type *lt = unqual(n->lhs->ty);
      addr = gen_addr(n->lhs);
      addr = gen_then(addr, pointer_to(ty_char), n->rhs, &v, gen_expr);
      if (is_aggregate(lt)) { copy_agg(addr, v, lt); return addr; }
      if (n->lhs->k == N_MEMBER && n->lhs->member->bit_width) {
        bf_store(addr, n->lhs->member, v);
        return v;
      }
      store_to(addr, lt, v);
      return v;
    }
    case N_OPASSIGN: {
      rch_val addr, rv, old, nv;
      Type *lt = unqual(n->lhs->ty);
      bool bf = n->lhs->k == N_MEMBER && n->lhs->member->bit_width;
      addr = gen_addr(n->lhs);
      addr = gen_then(addr, pointer_to(ty_char), n->rhs, &rv, gen_expr);
      old = bf ? bf_load(addr, n->lhs->member) : load_from(addr, lt);
      if (lt->k == TY_PTR) {
        rch_val off = n->op == B_SUB ? rch_neg(B, RCH_I64, rv) : rv;
        nv = rch_ptradd(B, old, off);
      } else {
        rch_val c = gen_convert(old, lt, n->fn_ty);
        if (n->op == B_SHL || n->op == B_SHR) rv = gen_convert(rv, n->rhs->ty, n->fn_ty);
        c = arith(n->op, n->fn_ty, c, rv);
        nv = gen_convert(c, n->fn_ty, lt);
      }
      if (bf) bf_store(addr, n->lhs->member, nv); else store_to(addr, lt, nv);
      return nv;
    }
    case N_PREINC: case N_POSTINC: {
      rch_val addr = gen_addr(n->lhs), old, nv;
      Type *lt = unqual(n->lhs->ty);
      bool bf = n->lhs->k == N_MEMBER && n->lhs->member->bit_width;
      rch_type t = rtype(lt);
      old = bf ? bf_load(addr, n->lhs->member) : load_from(addr, lt);
      if (lt->k == TY_PTR) nv = rch_ptradd(B, old, iconst(RCH_I64, n->ival));
      else if (is_flonum(lt)) nv = rch_fadd(B, t, old, rch_fconst(B, t, (double)n->ival));
      else if (lt->k == TY_BOOL) nv = iconst(RCH_I8, n->ival > 0);
      else nv = rch_add(B, t, old, iconst(t, n->ival));
      if (bf) bf_store(addr, n->lhs->member, nv); else store_to(addr, lt, nv);
      return n->k == N_PREINC ? nv : old;
    }
    case N_CALL: return gen_call(n);
    case N_STMTEXPR: {
      Node *s;
      rch_val result = RCH_NOVAL;
      for (s = n->body->body; s; s = s->next) {
        if (!s->next && s->k == N_EXPR && ty->k != TY_VOID) result = gen_expr(s->lhs);
        else gen_stmt(s);
      }
      return result;
    }
    case N_BUILTIN: return gen_builtin(n);
    case N_ALLOCA: return rch_salloc(B, gen_expr(n->lhs));
    case N_VASTART: return gen_vastart(n);
    case N_VAARG: return gen_vaarg(n);
    case N_VACOPY: return gen_vacopy(n);
    case N_VAEND: (void)gen_expr(n->lhs); return RCH_NOVAL;
    default:
      error_at(n->loc, "unsupported expression in code generation (kind %d)", (int)n->k);
      return RCH_NOVAL;
  }
}

static rch_val gen_addr(Node *n) {
  switch (n->k) {
    case N_VAR: {
      Obj *v = n->var;
      if (v->is_local && !v->is_static) {
        if (type_is_vla(v->ty)) return rch_load(B, RCH_PTR, rch_slotaddr(B, slot_of(v)), 3);
        return rch_slotaddr(B, slot_of(v));
      }
      return rch_globaladdr(B, obj_sym(v));
    }
    case N_DEREF: return gen_expr(n->lhs);
    case N_MEMBER: return member_addr(n);
    case N_STR: return gen_expr(n);
    case N_COMMA: gen_expr(n->lhs); return gen_addr(n->rhs);
    default:
      if (is_agg_or_arr(n->ty)) return gen_expr(n);
      error_at(n->loc, "cannot take the address of this expression");
      return RCH_NOVAL;
  }
}

/* -------------------------------------------------------- calls */
static rch_val gen_call(Node *n);

static rch_val gen_builtin(Node *n) {
  Type *ty = unqual(n->ty);
  switch (n->builtin) {
    case BI_ATOMIC: return gen_atomic(n);
    case BI_UNREACHABLE: rch_unreachable(B); start_dead(); return RCH_NOVAL;
    case BI_TRAP: rch_trap(B, 1); start_dead(); return RCH_NOVAL;
    case BI_BSWAP16: case BI_BSWAP32: case BI_BSWAP64: return rch_bswap(B, rtype(ty), gen_expr(n->args));
    case BI_CLZ: case BI_CTZ: case BI_POPCOUNT: {
      Type *at = unqual(n->args->ty);
      rch_val v = gen_expr(n->args), r;
      rch_type t = rtype(at);
      r = n->builtin == BI_CLZ ? rch_clz(B, t, v) : n->builtin == BI_CTZ ? rch_ctz(B, t, v) : rch_ctpop(B, t, v);
      if (t == RCH_I64) r = rch_trunc(B, RCH_I32, r);
      return r;
    }
    case BI_FFS: {
      Type *at = unqual(n->args->ty);
      rch_type t = rtype(at);
      rch_val v = gen_expr(n->args), r, zero = iconst(t, 0), isz;
      r = rch_ctz(B, t, v);
      if (t == RCH_I64) r = rch_trunc(B, RCH_I32, r);
      r = rch_add(B, RCH_I32, r, iconst(RCH_I32, 1));
      isz = rch_eq(B, t, v, zero);
      return rch_select(B, RCH_I32, isz, iconst(RCH_I32, 0), r);
    }
    case BI_FABS: return rch_fabs(B, rtype(ty), gen_expr(n->args));
    case BI_SQRT: return rch_fsqrt(B, rtype(ty), gen_expr(n->args));
    case BI_FLOOR: return rch_ffloor(B, rtype(ty), gen_expr(n->args));
    case BI_CEIL: return rch_fceil(B, rtype(ty), gen_expr(n->args));
    case BI_TRUNC: return rch_ftrunc(B, rtype(ty), gen_expr(n->args));
    case BI_ADD_OVF: case BI_SUB_OVF: case BI_MUL_OVF: {
      rch_val a = gen_expr(n->lhs), b, res, ovf, dst;
      Type *ct = unqual(n->lhs->ty);
      rch_type t = rtype(ct);
      bool s = sgn(ct);
      rch_op op;
      a = gen_then(a, ct, n->rhs, &b, gen_expr);
      dst = gen_expr(n->args);
      res = n->builtin == BI_ADD_OVF ? rch_add(B, t, a, b) : n->builtin == BI_SUB_OVF ? rch_sub(B, t, a, b) : rch_mul(B, t, a, b);
      op = n->builtin == BI_ADD_OVF ? (s ? RCH_OP_SADD_OVF : RCH_OP_UADD_OVF) : n->builtin == BI_SUB_OVF ? (s ? RCH_OP_SSUB_OVF : RCH_OP_USUB_OVF) : (s ? RCH_OP_SMUL_OVF : RCH_OP_UMUL_OVF);
      ovf = rch_ovf(B, op, t, a, b);
      {
        Type *rt = unqual(n->fn_ty);
        rch_val cv = gen_convert(res, ct, rt);
        store_to(dst, rt, cv);
        if (unqual(rt)->size < ct->size || ((unqual(rt)->is_unsigned != ct->is_unsigned) && unqual(rt)->size == ct->size)) {
          rch_val back = gen_convert(cv, rt, ct);
          rch_val ne = rch_ne(B, t, back, res);
          ovf = rch_or(B, RCH_I8, ovf, ne);
        }
      }
      return ovf;
    }
    default: error_at(n->loc, "unsupported builtin in code generation"); return RCH_NOVAL;
  }
}

static rch_val gen_call(Node *n) {
  Node *callee = n->lhs, *a;
  Type *ft = unqual(n->fn_ty);
  rch_val vals[256], fnv = 0;
  Held held[256];
  int nargs = 0, i;
  bool direct = false;
  Obj *fo = NULL;
  rch_type tys[256];
  Type *atys[256];
  set_loc(n->loc);
  if (callee->k == N_ADDR && callee->lhs->k == N_VAR && callee->lhs->var->is_func) { direct = true; fo = callee->lhs->var; }
  /* evaluate arguments left to right, holding earlier values across control flow */
  {
    int later_cf[257];
    int cnt = 0;
    for (a = n->args; a; a = a->next) cnt++;
    if (cnt > 250) { error_at(n->loc, "too many arguments"); return RCH_NOVAL; }
    {
      int k = 0;
      later_cf[cnt] = direct ? 0 : 0;
      for (a = n->args; a; a = a->next) k++;
      {
        Node *arr[256];
        int j = 0;
        for (a = n->args; a; a = a->next) arr[j++] = a;
        later_cf[cnt] = 0;
        for (j = cnt - 1; j >= 0; j--) later_cf[j] = later_cf[j + 1] || has_cf(arr[j]);
        if (!direct) { bool anycf = later_cf[0]; if (anycf || has_cf(callee)) {} }
        if (!direct) {
          fnv = gen_expr(callee);
          if (later_cf[0]) { held[255] = hold(fnv, pointer_to(ty_char)); }
        }
        for (j = 0; j < cnt; j++) {
          Node *an = arr[j];
          rch_val v = gen_expr(an);
          atys[nargs] = an->ty;
          tys[nargs] = rtype(an->ty);
          if (is_agg_or_arr(an->ty)) tys[nargs] = RCH_PTR;
          vals[nargs] = v;
          if (j + 1 < cnt && later_cf[j + 1]) held[nargs] = hold(v, an->ty);
          else held[nargs].slot = -1;
          nargs++;
        }
        for (i = 0; i < nargs; i++) if (held[i].slot >= 0) vals[i] = unhold(held[i]);
        if (!direct && later_cf[0]) fnv = unhold(held[255]);
      }
    }
  }
  {
    rch_val r, retslot = RCH_NOVAL;
    int nfixed = 0, nfx_abi = 0, k;
    Param *p;
    rch_val evals[256];
    rch_type etys[256];
    int ne = 0;
    Type *rbt = unqual(ft->base);
    bool agg_ret = is_aggregate(rbt), sret = agg_ret && ret_sret(rbt);
    for (p = ft->params; p; p = p->next) nfixed++;
    if (sret) { retslot = temp_agg_slot(rbt->size); evals[ne] = retslot; etys[ne++] = (rch_type)(RCH_PTR | RCH_PARAM_SRET); }
    for (k = 0; k < nargs; k++) {
      if (k == nfixed) nfx_abi = ne;
      if (is_aggregate(unqual(atys[k]))) {
        Type *at = unqual(atys[k]);
        AggAbi ab = agg_abi(at);
        rch_val tmp = temp_agg_slot(at->size);
        rch_memcpy(B, tmp, vals[k], iconst(RCH_I64, at->size));
        if (ab.kind == 0) { evals[ne] = tmp; etys[ne++] = RCH_PTR; }
        else if (ab.kind == 2) { int q; for (q = 0; q < ab.n && ne < 240; q++) { evals[ne] = rch_load(B, RCH_I64, ptr_off(tmp, 8 * q), 3); etys[ne++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK); } }
        else { int q; for (q = 0; q < ab.n; q++) { evals[ne] = rch_load(B, ab.t[q], ptr_off(tmp, ab.off[q]), ca(ab.t[q], 8)); etys[ne++] = ab.t[q]; } }
      } else if (x87_ld(atys[k])) {
        rch_val tmp = temp_agg_slot(16);
        if (stack_words(etys, (size_t)ne) & 1) { evals[ne] = iconst(RCH_I32, 0); etys[ne++] = LD_PAD; }
        ld_store(tmp, vals[k]);
        evals[ne] = rch_load(B, RCH_I64, tmp, 3); etys[ne++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK);
        evals[ne] = rch_load(B, RCH_I64, ptr_off(tmp, 8), 3); etys[ne++] = (rch_type)(RCH_I64 | RCH_PARAM_STACK);
      } else { evals[ne] = vals[k]; etys[ne++] = tys[k]; }
      if (ne > 240) { error_at(n->loc, "too many arguments"); return RCH_NOVAL; }
    }
    if (nargs <= nfixed) nfx_abi = ne;
    {
      rch_type rty = ret_rtype(ft->base), rty2 = ret_rtype2(ft->base);
      cur_nextra = ret_nextra(ft->base);
      cur_x87 = x87_ld(ft->base);
      if (ft->variadic || !ft->has_proto) {
        rch_sig sg = mk_sig(rty, rty2, etys, (size_t)ne, (size_t)(ft->has_proto ? nfx_abi : ne));
        if (!ft->has_proto) sg = mk_sig(rty, rty2, etys, (size_t)ne, (size_t)-1);
        if (direct) fnv = rch_globaladdr(B, obj_sym(fo));
        r = rch_call_indirect(B, fnv, sg, evals, (size_t)ne);
      } else if (direct) {
        r = rch_call(B, (uint32_t)(obj_sym(fo) & 0x7fffffffu), evals, (size_t)ne);
      } else {
        rch_sig sg = mk_sig(rty, rty2, etys, (size_t)ne, (size_t)-1);
        r = rch_call_indirect(B, fnv, sg, evals, (size_t)ne);
      }
      if (agg_ret) {
        if (!sret) {
          AggAbi rab = agg_abi(rbt);
          rch_val r2v[3];
          int q;
          for (q = 1; q < rab.n; q++) r2v[q - 1] = rch_getret2(B, rab.t[q]);
          retslot = temp_agg_slot(rbt->size);
          rch_store(B, rty, ptr_off(retslot, rab.off[0]), r, ca(rty, 8));
          for (q = 1; q < rab.n; q++) rch_store(B, rab.t[q], ptr_off(retslot, rab.off[q]), r2v[q - 1], ca(rab.t[q], 8));
        }
        r = retslot;
      }
    }
    if (ft->base && unqual(ft->base)->k == TY_BOOL) { /* normalise */ }
    if (fo && fo->is_noreturn) { rch_unreachable(B); start_dead(); }
    return r;
  }
}

/* ----------------------------------------------------- statements */
static Vec fn_label_blocks;

static rch_block *label_block(Node *l) {
  if (!l->cg) l->cg = new_block0();
  return l->cg;
}

static void gen_stmt_inner(Node *n);
static void gen_stmt(Node *n) {
  int mark = tmp_log.n, i;
  if (!n) return;
  gen_stmt_inner(n);
  for (i = mark; i < tmp_log.n; i++) VPUSH(pool_free, tmp_log.d[i]);
  tmp_log.n = mark;
}

static void gen_stmt_inner(Node *n) {
  if (!n) return;
  set_loc(n->loc);
  switch (n->k) {
    case N_NOP: return;
    case N_BLOCK: {
      Node *s;
      rch_val save = RCH_NOVAL;
      int sslot = -1;
      if (n->vla_scope) { sslot = (int)rch_func_slot_new(F, 8, 8); save = rch_ssave(B); rch_store(B, RCH_PTR, rch_slotaddr(B, (uint32_t)sslot), save, 3); }
      for (s = n->body; s; s = s->next) gen_stmt(s);
      release_locals(n->lv_lo, n->lv_hi);
      if (sslot >= 0) rch_srestore(B, rch_load(B, RCH_PTR, rch_slotaddr(B, (uint32_t)sslot), 3));
      return;
    }
    case N_CLEANUP: {
      Node *s;
      for (s = n->body; s; s = s->next) gen_stmt(s);
      if (n->lhs->k == N_CALL) gen_call(n->lhs); else gen_expr(n->lhs);
      return;
    }
    case N_VLADECL: {
      Obj *v = n->var;
      rch_val sz = gen_expr(n->lhs), p;
      p = rch_salloc(B, sz);
      rch_store(B, RCH_PTR, rch_slotaddr(B, slot_of(v)), p, 3);
      return;
    }
    case N_EXPR: if (n->lhs->k == N_CALL) gen_call(n->lhs); else gen_expr(n->lhs); return;
    case N_ZERO: {
      Obj *v = n->var;
      int sz = unqual(v->ty)->size;
      if (sz) rch_memset(B, rch_slotaddr(B, slot_of(v)), iconst(RCH_I8, 0), iconst(RCH_I64, sz));
      return;
    }
    case N_RETURN: {
      if (!n->lhs) rch_ret(B, RCH_NOVAL);
      else if (unqual(FN->ty)->base && unqual(unqual(FN->ty)->base)->k == TY_VOID) { gen_expr(n->lhs); rch_ret(B, RCH_NOVAL); }
      else {
        Type *rt = unqual(unqual(FN->ty)->base);
        rch_val v = n->lhs->k == N_CALL ? gen_call(n->lhs) : gen_expr(n->lhs);
        if (is_aggregate(rt)) {
          if (sret_slot >= 0) { rch_val d = rch_load(B, RCH_PTR, rch_slotaddr(B, (uint32_t)sret_slot), 3); rch_memcpy(B, d, v, iconst(RCH_I64, rt->size)); rch_ret(B, RCH_NOVAL); }
          else {
            rch_val tmp = temp_agg_slot(rt->size);
            AggAbi ab = agg_abi(rt);
            rch_memcpy(B, tmp, v, iconst(RCH_I64, rt->size));
            {
              rch_val r0 = rch_load(B, ab.t[0], ptr_off(tmp, ab.off[0]), ca(ab.t[0], 8)), rx[3];
              int q;
              for (q = 1; q < ab.n; q++) rx[q - 1] = rch_load(B, ab.t[q], ptr_off(tmp, ab.off[q]), ca(ab.t[q], 8));
              for (q = 1; q < ab.n; q++) rch_setret2(B, ab.t[q], rx[q - 1]);
              rch_ret(B, r0);
            }
          }
        } else rch_ret(B, v);
      }
      start_dead();
      return;
    }
    case N_IF: {
      rch_block *tb = new_block0(), *eb = n->els ? new_block0() : NULL, *end = new_block0();
      rch_val c = gen_cond(n->cond);
      rch_brif(B, c, tb, NULL, 0, eb ? eb : end, NULL, 0);
      begin_block(tb);
      gen_stmt(n->then);
      rch_br(B, end, NULL, 0);
      if (eb) { begin_block(eb); gen_stmt(n->els); rch_br(B, end, NULL, 0); }
      begin_block(end);
      return;
    }
    case N_FOR: {
      rch_block *cond = new_block0(), *body = new_block0(), *inc = new_block0(), *end = new_block0();
      Loop *lp = xmalloc(sizeof *lp);
      lp->brk = end; lp->cont = inc;
      n->cg = lp;
      if (n->init) gen_stmt(n->init);
      jump_to_and_continue(cond);
      if (n->cond) { rch_val c = gen_cond(n->cond); rch_brif(B, c, body, NULL, 0, end, NULL, 0); }
      else rch_br(B, body, NULL, 0);
      begin_block(body);
      gen_stmt(n->then);
      jump_to_and_continue(inc);
      if (n->inc) gen_expr(n->inc);
      rch_br(B, cond, NULL, 0);
      begin_block(end);
      return;
    }
    case N_DO: {
      rch_block *body = new_block0(), *cond = new_block0(), *end = new_block0();
      Loop *lp = xmalloc(sizeof *lp);
      lp->brk = end; lp->cont = cond;
      n->cg = lp;
      jump_to_and_continue(body);
      gen_stmt(n->then);
      jump_to_and_continue(cond);
      { rch_val c = gen_cond(n->cond); rch_brif(B, c, body, NULL, 0, end, NULL, 0); }
      begin_block(end);
      return;
    }
    case N_BREAK: {
      Node *t = n->target;
      if (t) { Loop *lp = t->cg; rch_br(B, lp->brk, NULL, 0); }
      start_dead();
      return;
    }
    case N_CONT: {
      Node *t = n->target;
      if (t) { Loop *lp = t->cg; rch_br(B, lp->cont, NULL, 0); }
      start_dead();
      return;
    }
    case N_SWITCH: {
      int i, nc = n->cases.n, total = 0, k = 0;
      uint64_t *vals;
      rch_block **tg;
      rch_block *dflt, *end = new_block0();
      Loop *lp = xmalloc(sizeof *lp);
      rch_val c = gen_expr(n->cond);
      const rch_val **cargs;
      size_t *ncargs;
      rch_type ct = rtype(n->cond->ty);
      uint64_t tmask = unqual(n->cond->ty)->size >= 8 ? ~0ull : ((1ull << (8 * unqual(n->cond->ty)->size)) - 1);
      for (i = 0; i < nc; i++) { Node *cn = n->cases.d[i]; long span = cn->ival2 - cn->ival + 1; if (span < 1 || span > 4096) { error_at(cn->loc, "case range too large"); span = 1; } total += (int)span; }
      vals = xmalloc((size_t)(total + 1) * 8);
      tg = xmalloc((size_t)(total + 1) * sizeof *tg);
      cargs = xmalloc((size_t)(total + 1) * sizeof *cargs);
      ncargs = xmalloc((size_t)(total + 1) * sizeof *ncargs);
      lp->brk = end; lp->cont = NULL;
      n->cg = lp;
      for (i = 0; i < nc; i++) {
        Node *cn = n->cases.d[i];
        long v;
        cn->cg = new_block0();
        for (v = cn->ival; v <= cn->ival2 && v - cn->ival < 4096; v++) { vals[k] = (uint64_t)v & tmask; tg[k] = cn->cg; k++; }
      }
      if (n->default_case) { n->default_case->cg = new_block0(); dflt = n->default_case->cg; } else dflt = end;
      rch_switch(B, ct, c, dflt, NULL, 0, (size_t)k, vals, tg, cargs, ncargs);
      start_dead();
      gen_stmt(n->then);
      rch_br(B, end, NULL, 0);
      begin_block(end);
      return;
    }
    case N_CASE: case N_DEFAULT: {
      rch_block *b = n->cg;
      if (b) jump_to_and_continue(b);
      gen_stmt(n->lhs);
      return;
    }
    case N_LABEL: {
      rch_block *b = label_block(n);
      jump_to_and_continue(b);
      gen_stmt(n->lhs);
      return;
    }
    case N_GOTO: {
      if (n->lhs) {
        int i, nl = n->cases.n;
        uint64_t *vals = xmalloc((size_t)(nl + 1) * 8);
        rch_block **tg = xmalloc((size_t)(nl + 1) * sizeof *tg), *bad = new_block0();
        const rch_val **cargs = xmalloc((size_t)(nl + 1) * sizeof *cargs);
        size_t *ncargs = xmalloc((size_t)(nl + 1) * sizeof *ncargs);
        rch_val c = rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, gen_expr(n->lhs));
        for (i = 0; i < nl; i++) { Node *l = n->cases.d[i]; vals[i] = (uint64_t)l->id + 1; tg[i] = label_block(l); cargs[i] = NULL; ncargs[i] = 0; }
        rch_switch(B, RCH_I64, c, bad, NULL, 0, (size_t)nl, vals, tg, cargs, ncargs);
        begin_block(bad);
        rch_unreachable(B);
        start_dead();
        return;
      }
      if (n->target) rch_br(B, label_block(n->target), NULL, 0); else rch_unreachable(B);
      start_dead();
      return;
    }
    default:
      error_at(n->loc, "unsupported statement in code generation (kind %d)", (int)n->k);
  }
}

/* wire N_CALL into gen_expr */
static rch_val gen_expr_wrap(Node *n) {
  if (n->k == N_CALL) return gen_call(n);
  return gen_expr(n);
}

static void gen_function(Obj *fo) {
  pool_reset();
  Type *ft = unqual(fo->ty);
  Obj *v;
  size_t np = 0, i, nfixed_p;
  int xg = 0, xf = 0;
  rch_type pt[256];
  rch_func *f;
  rch_block *entry;
  FN = fo;
  (void)obj_sym(fo);
  f = rch_func_at(M, (size_t)fo->gidx);
  F = f;
  np = abi_params(ft, pt, 250, &nfixed_p);
  if (ft->variadic) { va_extras(ft, &xg, &xf); for (i = 0; i < (size_t)xg; i++) pt[np++] = RCH_I64; for (i = 0; i < (size_t)xf; i++) pt[np++] = RCH_F64; }
  { rch_type bt[256]; size_t bi_; for (bi_ = 0; bi_ < np; bi_++) bt[bi_] = (rch_type)(pt[bi_] & 0x0f); entry = rch_block_new(f, np, bt); }
  begin_block(entry);
  cur_loc = (Loc){-1, 0, 0};
  {
    size_t ai = 0;
    sret_slot = -1;
    if (ret_sret(ft->base)) {
      sret_slot = (int)rch_func_slot_new(F, 8, 8);
      rch_store(B, RCH_PTR, rch_slotaddr(B, (uint32_t)sret_slot), rch_block_arg(entry, ai++), 3);
    }
    for (v = fo->params; v; v = v->next_param) {
      Type *vt = unqual(v->ty);
      if (x87_ld(vt)) {
        rch_val tmp = temp_agg_slot(16);
        if (pt[ai] == LD_PAD) ai++;
        rch_store(B, RCH_I64, tmp, rch_block_arg(entry, ai++), 3);
        rch_store(B, RCH_I64, ptr_off(tmp, 8), rch_block_arg(entry, ai++), 3);
        store_to(rch_slotaddr(B, slot_of(v)), v->ty, ld_load(tmp));
        continue;
      }
      if (is_aggregate(vt)) {
        AggAbi ab = agg_abi(vt);
        rch_val dst = rch_slotaddr(B, slot_of(v));
        if (ab.kind == 0) rch_memcpy(B, dst, rch_block_arg(entry, ai++), iconst(RCH_I64, vt->size));
        else if (ab.kind == 2) {
          rch_val tmp = temp_agg_slot(vt->size);
          int k;
          for (k = 0; k < ab.n; k++) rch_store(B, RCH_I64, ptr_off(tmp, 8 * k), rch_block_arg(entry, ai++), 3);
          rch_memcpy(B, dst, tmp, iconst(RCH_I64, vt->size));
        } else {
          rch_val tmp = temp_agg_slot(vt->size);
          int k;
          for (k = 0; k < ab.n; k++) rch_store(B, ab.t[k], ptr_off(tmp, ab.off[k]), rch_block_arg(entry, ai++), ca(ab.t[k], 8));
          rch_memcpy(B, dst, tmp, iconst(RCH_I64, vt->size));
        }
      } else {
        rch_val a = rch_block_arg(entry, ai++);
        rch_type t = rtype(vt);
        store_to(rch_slotaddr(B, slot_of(v)), v->ty, a);
        if (v->name) rch_value_set_name(f, a, v->name);
      }
    }
  }
  if (ft->variadic) va_prologue(entry, nfixed_p, xg, xf);
  set_loc(fo->loc);
  gen_stmt(fo->body);
  /* fall off the end */
  {
    Type *rt = unqual(ft->base);
    if (rt->k == TY_VOID) rch_ret(B, RCH_NOVAL);
    else if (is_aggregate(rt)) {
      if (ret_rtype(rt) == RCH_VOID) rch_ret(B, RCH_NOVAL);
      else {
        rch_val tmp = temp_agg_slot(rt->size);
        rch_val r0 = rch_load(B, ret_rtype(rt), tmp, ca(ret_rtype(rt), 8)), rx[3];
        unsigned q, nx = ret_nextra(rt);
        for (q = 0; q < nx; q++) rx[q] = rch_load(B, ret_rtype2(rt), tmp, ca(ret_rtype2(rt), 8));
        for (q = 0; q < nx; q++) rch_setret2(B, ret_rtype2(rt), rx[q]);
        rch_ret(B, r0);
      }
    }
    else if (is_flonum(rt)) rch_ret(B, rch_fconst(B, rtype(rt), 0.0));
    else if (rt->k == TY_PTR) rch_ret(B, rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, iconst(RCH_I64, 0)));
    else rch_ret(B, iconst(rtype(rt), 0));
  }
  F = NULL;
}

static int asm_gcount;
static void gen_asm_helper(Obj *o) {
  rch_func *f;
  rch_block *entry;
  rch_type pt[1] = {RCH_PTR};
  uint32_t g;
  pool_reset();
  FN = o;
  (void)obj_sym(o);
  f = rch_func_at(M, (size_t)o->gidx);
  F = f;
  g = rch_global_new(M, xfmt(".Lasmcode%d", asm_gcount++), (uint64_t)o->asm_len, 1);
  rch_global_set_attrs(M, g, RCH_VIS_DEFAULT, RCH_LINK_INTERNAL, RCH_DLL_NONE, RCH_GF_CONST);
  rch_global_set_init(M, g, o->asm_bytes, (uint64_t)o->asm_len);
  { int i;
    for (i = 0; i < o->n_asm_rels; i++) {
      struct AsmRel *r = &o->asm_rels[i];
      int kind = r->kind == 0 ? RCH_GREL_PC32 : r->kind == 1 ? RCH_GREL_CALL : r->kind == 2 ? RCH_GREL_ABS64 : r->kind == 3 ? RCH_GREL_ABS32 : r->kind == 4 ? RCH_GREL_GOTPC32 : RCH_GREL_ABS32S;
      if (r->kind > 4) kind = RCH_GREL_ABS32S;
      rch_global_add_reloc_kind(M, g, (uint64_t)r->off, obj_sym(r->target), r->addend, kind);
    }
  }
  entry = rch_block_new(f, 1, pt);
  begin_block(entry);
  rch_rawcode(B, g);
  rch_ret(B, RCH_NOVAL);
  F = NULL;
}

rch_module *codegen_unit(const char *name, bool debug) {
  int i;
  src_name = name;
  dbg = debug;
  M = rch_module_new(NULL);
  (void)ity;
  (void)gen_expr_wrap;
  for (i = 0; i < unit.globals.n; i++) {
    Obj *o = unit.globals.d[i];
    if (o->alias_target && !o->is_def) {
      int j;
      for (j = 0; j < unit.globals.n; j++) {
        Obj *t = unit.globals.d[j];
        if (t != o && t->is_def && t->is_func == o->is_func && !strcmp(t->name, o->alias_target)) { o->alias_obj = t; break; }
      }
      if (!o->alias_obj) warn_at(o->loc, "alias target '%s' not defined in this unit", o->alias_target);
    }
  }
  /* functions first (they may create string and static objects), then data */
  for (i = 0; i < unit.globals.n; i++) {
    Obj *o = unit.globals.d[i];
    if (o->alias_obj) continue;
    if (o->is_func && o->asm_bytes) { gen_asm_helper(o); continue; }
    if (o->is_func && o->is_def && o->body) {
      if (o->is_static && o->is_inline && !o->is_used) continue;
      gen_function(o);
    }
  }
  for (i = 0; i < unit.globals.n; i++) {
    Obj *o = unit.globals.d[i];
    if (o->is_func) continue;
    if (!o->is_def) continue;
    if (o->is_static && o->name[0] == '.' && o->gidx < 0 && o->name[1] == 'L') { /* anonymous: only if referenced */ continue; }
    if (o->is_static && o->gidx < 0 && !o->is_used && o->init_data == NULL && 0) continue;
    (void)obj_sym(o);
  }
  for (i = 0; i < unit.globals.n; i++) {
    Obj *o = unit.globals.d[i];
    if (o->alias_obj && !o->is_local) rch_module_add_alias(M, sym_name(o), obj_sym(o->alias_obj), o->is_static ? RCH_LINK_INTERNAL : o->is_weak ? RCH_LINK_WEAK : RCH_LINK_EXTERNAL, obj_vis(o));
  }
  (void)obj_done;
  (void)fn_label_blocks;
  return M;
}
