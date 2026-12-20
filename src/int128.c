/* int128.c - __int128 / unsigned __int128 lowered to operations on a { lo, hi } pair of 64-bit words.
 * The pair has the System V layout and calling convention of the real type, so values can be passed to
 * and returned from functions compiled by other compilers.  Multiplication, division and variable
 * shifts call the libgcc helpers (__multi3, __divti3, ...). */
#include "parse.h"

static Type *i128_cache[2];

bool is_i128(Type *t) { return unqual(t)->k == TY_STRUCT && unqual(t)->is_i128; }

Type *int128_type(bool is_unsigned) {
  Type *st;
  Member *a, *b;
  if (i128_cache[is_unsigned]) return i128_cache[is_unsigned];
  st = new_type(TY_STRUCT, 16, 16);
  a = xmalloc(sizeof *a); b = xmalloc(sizeof *b);
  memset(a, 0, sizeof *a); memset(b, 0, sizeof *b);
  a->ty = ty_ullong; a->name = "__lo"; a->offset = 0; a->next = b;
  b->ty = ty_ullong; b->name = "__hi"; b->offset = 8;
  st->members = a; st->complete = true; st->is_i128 = true; st->is_unsigned = is_unsigned;
  st->tag = is_unsigned ? "unsigned __int128" : "__int128";
  i128_cache[is_unsigned] = st;
  return st;
}

static Node *part(Node *e, int hi, Loc loc) {
  Node *m = new_node(N_MEMBER, loc);
  Member *mem = unqual(e->ty)->members;
  if (hi) mem = mem->next;
  m->lhs = e; m->member = mem; m->ty = mem->ty;
  return m;
}
static Node *comma(Node *a, Node *b, Loc loc) { Node *c = new_node(N_COMMA, loc); c->lhs = a; c->rhs = b; c->ty = b->ty; return c; }
static Node *chain(Node **seq, int ns, Node *last, Loc loc) { int i; for (i = ns - 1; i >= 0; i--) last = comma(seq[i], last, loc); return last; }
static Node *bin(BinOp op, Node *a, Node *b, Type *t, Loc loc) { Node *n = new_binary(op, a, b, loc); n->ty = t; return n; }
static Node *u64(Node *e, Loc loc) { (void)loc; return new_cast(e, ty_ullong); }
static Node *retype(Node *n, Type *t) { Node *c = xmalloc(sizeof *c); *c = *n; c->ty = t; c->next = NULL; return c; }
static Node *unum(uint64_t v, Loc loc) { return new_num((int64_t)v, ty_ullong, loc); }

typedef struct { Obj *tv; } Op;
static Node *lo(Op *o, Loc l) { return part(new_var_node(o->tv, l), 0, l); }
static Node *hi(Op *o, Loc l) { return part(new_var_node(o->tv, l), 1, l); }
static Node *op_init(Op *o, Node *e, Type *T, Loc loc) {
  o->tv = new_lvar("", T, loc);
  return new_assign(new_var_node(o->tv, loc), i128_cast(e, T), loc);
}
static Node *mk(Type *T, Node *l, Node *h, Node **seq, int *ns, Loc loc) {
  Obj *res = new_lvar("", T, loc);
  seq[(*ns)++] = new_assign(part(new_var_node(res, loc), 0, loc), l, loc);
  seq[(*ns)++] = new_assign(part(new_var_node(res, loc), 1, loc), h, loc);
  return new_var_node(res, loc);
}

static Obj *libfn(const char *name, bool shift) {
  static Vec fns;
  int i;
  Param *p1, *p2;
  Obj *o;
  Type *S = int128_type(false);
  for (i = 0; i < fns.n; i++) if (!strcmp(((Obj *)fns.d[i])->name, name)) return fns.d[i];
  p1 = xmalloc(sizeof *p1); p2 = xmalloc(sizeof *p2);
  p1->ty = S; p1->name = NULL; p1->next = p2;
  p2->ty = shift ? ty_int : S; p2->name = NULL; p2->next = NULL;
  o = new_extern_func(name, func_type(S, p1, false, true));
  VPUSH(fns, o);
  return o;
}
static Node *libcall(const char *name, bool shift, Node *a, Node *b, Type *T, Loc loc) {
  Obj *fo = libfn(name, shift);
  Node *call = new_node(N_CALL, loc);
  Type *ft = unqual(fo->ty);
  a->next = b; b->next = NULL;
  call->lhs = rvalue(new_var_node(fo, loc));
  call->args = a; call->fn_ty = ft; call->ty = ft->base;
  return retype(call, T);
}

static Node *dbl_of_parts(Node *l, Node *h, bool uns, Loc loc) {
  /* (double)hi * 2^64 + (double)lo, with hi signed unless the value is unsigned */
  Node *hd = new_cast(uns ? h : new_cast(h, ty_llong), ty_double);
  Node *two64 = new_node(N_FNUM, loc);
  two64->fval = 18446744073709551616.0; two64->ty = ty_double;
  return bin(B_ADD, bin(B_MUL, hd, two64, ty_double, loc), new_cast(l, ty_double), ty_double, loc);
}

Node *i128_binop(BinOp op, Node *l, Node *r, Loc loc) {
  Node *seq[24], *rv;
  int ns = 0;
  Type *T;
  bool uns;
  Op a, b;
  l = rvalue(l); r = rvalue(r);
  if (is_flonum(unqual(l->ty)) || is_flonum(unqual(r->ty))) {
    /* mixed with floating point: convert the 128-bit operand and do the operation in floating point */
    Type *ft = is_flonum(unqual(l->ty)) ? unqual(l->ty) : unqual(r->ty);
    if (is_i128(l->ty)) l = new_cast(l, ft);
    if (is_i128(r->ty)) r = new_cast(r, ft);
    { Node *n = new_binary(op, l, r, loc); n->ty = op >= B_EQ ? ty_int : ft; return n; }
  }
  if (op == B_SHL || op == B_SHR) {
    T = is_i128(l->ty) ? unqual(l->ty) : int128_type(false);
    uns = T->is_unsigned;
    seq[ns++] = op_init(&a, l, T, loc);
    rv = libcall(op == B_SHL ? "__ashlti3" : uns ? "__lshrti3" : "__ashrti3", true, retype(new_var_node(a.tv, loc), int128_type(false)),
                 new_cast(r, ty_int), T, loc);
    { Obj *res = new_lvar("", T, loc); seq[ns++] = new_assign(new_var_node(res, loc), rv, loc); return chain(seq, ns, new_var_node(res, loc), loc); }
  }
  {
    bool lu = is_i128(l->ty) && unqual(l->ty)->is_unsigned, ru = is_i128(r->ty) && unqual(r->ty)->is_unsigned;
    uns = lu || ru;
    /* 64-bit unsigned operand with a signed 128-bit operand stays signed (128-bit can represent it) */
    T = int128_type(uns);
  }
  seq[ns++] = op_init(&a, l, T, loc);
  seq[ns++] = op_init(&b, r, T, loc);
#define LL lo(&a, loc)
#define LH hi(&a, loc)
#define RL lo(&b, loc)
#define RH hi(&b, loc)
  switch (op) {
    case B_AND: case B_OR: case B_XOR:
      rv = mk(T, bin(op, LL, RL, ty_ullong, loc), bin(op, LH, RH, ty_ullong, loc), seq, &ns, loc);
      return chain(seq, ns, rv, loc);
    case B_ADD: {
      Obj *t = new_lvar("", ty_ullong, loc);
      Node *sum = bin(B_ADD, LL, RL, ty_ullong, loc);
      Node *carry, *h;
      seq[ns++] = new_assign(new_var_node(t, loc), sum, loc);
      carry = bin(B_LT, new_var_node(t, loc), LL, ty_int, loc);
      h = bin(B_ADD, bin(B_ADD, LH, RH, ty_ullong, loc), new_cast(carry, ty_ullong), ty_ullong, loc);
      rv = mk(T, new_var_node(t, loc), h, seq, &ns, loc);
      return chain(seq, ns, rv, loc);
    }
    case B_SUB: {
      Node *borrow = bin(B_LT, LL, RL, ty_int, loc);
      Node *h = bin(B_SUB, bin(B_SUB, LH, RH, ty_ullong, loc), new_cast(borrow, ty_ullong), ty_ullong, loc);
      rv = mk(T, bin(B_SUB, LL, RL, ty_ullong, loc), h, seq, &ns, loc);
      return chain(seq, ns, rv, loc);
    }
    case B_MUL: case B_DIV: case B_MOD: {
      const char *nm = op == B_MUL ? "__multi3" : op == B_DIV ? (uns ? "__udivti3" : "__divti3") : (uns ? "__umodti3" : "__modti3");
      Obj *res = new_lvar("", T, loc);
      seq[ns++] = new_assign(new_var_node(res, loc), libcall(nm, false, retype(new_var_node(a.tv, loc), int128_type(false)), retype(new_var_node(b.tv, loc), int128_type(false)), T, loc), loc);
      return chain(seq, ns, new_var_node(res, loc), loc);
    }
    case B_EQ: case B_NE: {
      Node *x = new_node(op == B_EQ ? N_LOGAND : N_LOGOR, loc);
      Node *e1 = bin(op, LL, RL, ty_int, loc), *e2 = bin(op, LH, RH, ty_int, loc);
      x->lhs = e1; x->rhs = e2; x->ty = ty_int;
      return chain(seq, ns, x, loc);
    }
    case B_LT: case B_LE: {
      /* a < b  ==  hi< || (hi== && lo<) ;  a <= b  ==  hi< || (hi== && lo<=) */
      Node *hl = uns ? LH : new_cast(LH, ty_llong), *hr = uns ? RH : new_cast(RH, ty_llong);
      Node *hl2 = uns ? LH : new_cast(LH, ty_llong), *hr2 = uns ? RH : new_cast(RH, ty_llong);
      Node *c1 = bin(B_LT, hl, hr, ty_int, loc), *c2 = bin(B_EQ, hl2, hr2, ty_int, loc), *c3 = bin(op, LL, RL, ty_int, loc);
      Node *and_ = new_node(N_LOGAND, loc), *or_ = new_node(N_LOGOR, loc);
      and_->lhs = c2; and_->rhs = c3; and_->ty = ty_int;
      or_->lhs = c1; or_->rhs = and_; or_->ty = ty_int;
      return chain(seq, ns, or_, loc);
    }
    default: break;
  }
  error_at(loc, "invalid operands to binary operator on __int128");
  return new_num(0, ty_int, loc);
}

Node *i128_neg(Node *e, Loc loc) {
  Node *zero = new_cast(new_num(0, ty_int, loc), unqual(e->ty));
  return i128_binop(B_SUB, zero, e, loc);
}
Node *i128_not(Node *e, Loc loc) {
  Node *seq[8], *rv, *nl, *nh;
  int ns = 0;
  Op a;
  Type *T = unqual(e->ty);
  seq[ns++] = op_init(&a, e, T, loc);
  nl = new_node(N_NOT, loc); nl->lhs = LL; nl->ty = ty_ullong;
  nh = new_node(N_NOT, loc); nh->lhs = LH; nh->ty = ty_ullong;
  rv = mk(T, nl, nh, seq, &ns, loc);
  return chain(seq, ns, rv, loc);
}

Node *i128_cast(Node *e, Type *to) {
  Loc loc = e->loc;
  Node *seq[8], *rv;
  int ns = 0;
  Op a;
  Type *src = unqual(e->ty), *dst = unqual(to);
  if (is_i128(dst)) {
    if (is_i128(src)) {
      if (src == dst) return e;
      return retype(e, to);   /* same representation */
    }
    if (is_flonum(src)) {
      Obj *fo;
      Node *call;
      static Vec fns;
      const char *nm = dst->is_unsigned ? "__fixunsdfti" : "__fixdfti";
      int i;
      Param *p = xmalloc(sizeof *p);
      Type *ft;
      fo = NULL;
      for (i = 0; i < fns.n; i++) if (!strcmp(((Obj *)fns.d[i])->name, nm)) fo = fns.d[i];
      p->ty = ty_double; p->name = NULL; p->next = NULL;
      if (!fo) { fo = new_extern_func(nm, func_type(int128_type(false), p, false, true)); VPUSH(fns, fo); }
      ft = unqual(fo->ty);
      call = new_node(N_CALL, loc);
      e = new_cast(e, ty_double); e->next = NULL;
      call->lhs = rvalue(new_var_node(fo, loc)); call->args = e; call->fn_ty = ft; call->ty = ft->base;
      return retype(call, to);
    }
    if (!is_integer(src) && src->k != TY_PTR && src->k != TY_BOOL) { error_at(loc, "invalid conversion to __int128"); return e; }
    {
      Obj *res = new_lvar("", to, loc), *t = new_lvar("", ty_llong, loc);
      bool sgn = !(src->is_unsigned || src->k == TY_PTR || src->k == TY_BOOL);
      Node *h;
      seq[ns++] = new_assign(new_var_node(t, loc), new_cast(e, sgn ? ty_llong : ty_ullong), loc);
      if (sgn) h = bin(B_SHR, new_var_node(t, loc), new_num(63, ty_int, loc), ty_llong, loc);
      else h = unum(0, loc);
      seq[ns++] = new_assign(part(new_var_node(res, loc), 0, loc), u64(new_var_node(t, loc), loc), loc);
      seq[ns++] = new_assign(part(new_var_node(res, loc), 1, loc), u64(h, loc), loc);
      return chain(seq, ns, new_var_node(res, loc), loc);
    }
  }
  /* 128-bit -> something else */
  seq[ns++] = op_init(&a, e, src, loc);
  if (dst->k == TY_BOOL) {
    Node *x = new_node(N_LOGOR, loc);
    x->lhs = bin(B_NE, LL, unum(0, loc), ty_int, loc); x->rhs = bin(B_NE, LH, unum(0, loc), ty_int, loc); x->ty = ty_int;
    rv = new_cast(x, to);
  } else if (is_flonum(dst)) rv = new_cast(dbl_of_parts(LL, LH, src->is_unsigned, loc), to);
  else rv = new_cast(LL, to);
  return chain(seq, ns, rv, loc);
}
