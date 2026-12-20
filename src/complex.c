/* complex.c - C99 _Complex arithmetic, lowered to operations on a { re, im } struct.
 * A complex type is a two-member struct of its real type, so it already has the System V
 * calling convention of _Complex float / _Complex double. */
#include "parse.h"

static Type *cx_cache[4];

bool is_complex(Type *t) { return unqual(t)->k == TY_STRUCT && unqual(t)->is_complex; }

Type *complex_of(Type *real) {
  int idx = unqual(real)->k == TY_FLOAT ? 0 : unqual(real)->k == TY_DOUBLE ? 1 : 2;
  Type *st;
  Member *a, *b;
  if (cx_cache[idx]) return cx_cache[idx];
  real = idx == 0 ? ty_float : idx == 1 ? ty_double : ty_ldouble;
  st = new_type(TY_STRUCT, real->size * 2, real->align);
  a = xmalloc(sizeof *a); b = xmalloc(sizeof *b);
  memset(a, 0, sizeof *a); memset(b, 0, sizeof *b);
  a->ty = real; a->name = "__re"; a->offset = 0; a->next = b;
  b->ty = real; b->name = "__im"; b->offset = real->size;
  st->members = a; st->complete = true; st->is_complex = true;
  st->tag = idx == 0 ? "_Complex float" : idx == 1 ? "_Complex double" : "_Complex long double";
  cx_cache[idx] = st;
  return st;
}
Type *cx_real_type(Type *t) { return unqual(t)->members->ty; }

Node *cx_part(Node *e, int imag, Loc loc) {
  Node *m = new_node(N_MEMBER, loc);
  Member *mem = unqual(e->ty)->members;
  if (imag) mem = mem->next;
  m->lhs = e; m->member = mem; m->ty = mem->ty;
  return m;
}

static Node *comma(Node *a, Node *b, Loc loc) {
  Node *c = new_node(N_COMMA, loc);
  c->lhs = a; c->rhs = b; c->ty = b->ty;
  return c;
}
static Node *fzero(Type *t, Loc loc) { Node *f = new_node(N_FNUM, loc); f->fval = 0.0; f->ty = t; return f; }

typedef struct { Obj *tv; Type *rt; bool cplx; } Opnd;

/* constant operands (folded at parse time so that static initialisers work) */
static bool cx_isconst(Node *e, double *re, double *im) {
  if (e->k == N_CXNUM && unqual(e->ty)->is_complex) { *re = e->fval; *im = e->fval2; return true; }
  if (e->k == N_FNUM) { *re = e->fval; *im = 0; return true; }
  if (e->k == N_NUM) { *re = unqual(e->ty)->is_unsigned ? (double)(uint64_t)e->ival : (double)e->ival; *im = 0; return true; }
  return false;
}
static Node *cx_const(Type *R, double re, double im, Loc loc) {
  Node *n = new_node(N_CXNUM, loc);
  if (unqual(R)->k == TY_FLOAT) { re = (double)(float)re; im = (double)(float)im; }
  n->fval = re; n->fval2 = im; n->ty = complex_of(R);
  return n;
}

static int frank(Type *t) { t = unqual(t); return t->k == TY_LDOUBLE ? 3 : t->k == TY_DOUBLE ? 2 : t->k == TY_FLOAT ? 1 : 0; }

static Node *rpart(Opnd *o, int imag, Loc loc) {
  if (o->cplx) return cx_part(new_var_node(o->tv, loc), imag, loc);
  return imag ? fzero(o->rt, loc) : new_var_node(o->tv, loc);
}
static Node *opnd_init(Opnd *o, Node *e, Type *R, Loc loc) {
  Node *as;
  o->cplx = is_complex(e->ty);
  o->rt = R;
  o->tv = new_lvar("", o->cplx ? complex_of(R) : R, loc);
  as = new_assign(new_var_node(o->tv, loc), o->cplx ? cx_cast(e, complex_of(R)) : new_cast(e, R), loc);
  return as;
}

static Node *make_result(Type *R, Node *re, Node *im, Node **seq, int *ns, Loc loc) {
  Obj *res = new_lvar("", complex_of(R), loc);
  seq[(*ns)++] = new_assign(cx_part(new_var_node(res, loc), 0, loc), re, loc);
  seq[(*ns)++] = new_assign(cx_part(new_var_node(res, loc), 1, loc), im, loc);
  return new_var_node(res, loc);
}
static Node *chain(Node **seq, int ns, Node *last, Loc loc) {
  int i;
  for (i = ns - 1; i >= 0; i--) last = comma(seq[i], last, loc);
  return last;
}

static Obj *libgcc_fn(const char *name, Type *R) {
  static Vec fns;
  int i;
  Param *p = NULL, *q;
  Obj *o;
  for (i = 0; i < fns.n; i++) if (!strcmp(((Obj *)fns.d[i])->name, name)) return fns.d[i];
  for (i = 0; i < 4; i++) { q = xmalloc(sizeof *q); q->ty = R; q->name = NULL; q->next = p; p = q; }
  o = new_extern_func(name, func_type(complex_of(R), p, false, true));
  VPUSH(fns, o);
  return o;
}

static Node *bin_r(BinOp op, Node *a, Node *b, Type *R, Loc loc) { Node *n = new_binary(op, a, b, loc); n->ty = R; return n; }

Node *cx_binop(BinOp op, Node *l, Node *r, Loc loc) {
  Node *seq[16];
  int ns = 0;
  Type *R;
  Opnd a, b;
  l = rvalue(l); r = rvalue(r);
  if ((!is_complex(l->ty) && !is_numeric(unqual(l->ty))) || (!is_complex(r->ty) && !is_numeric(unqual(r->ty)))) {
    error_at(loc, "invalid operands to complex operator");
    return new_num(0, ty_int, loc);
  }
  {
    Type *lr = is_complex(l->ty) ? cx_real_type(l->ty) : is_flonum(unqual(l->ty)) ? unqual(l->ty) : NULL;
    Type *rr = is_complex(r->ty) ? cx_real_type(r->ty) : is_flonum(unqual(r->ty)) ? unqual(r->ty) : NULL;
    if (is_complex(l->ty) && !is_complex(r->ty)) R = !rr || frank(lr) >= frank(rr) ? lr : rr;
    else if (is_complex(r->ty) && !is_complex(l->ty)) R = !lr || frank(rr) >= frank(lr) ? rr : lr;
    else R = !rr || (lr && frank(lr) >= frank(rr)) ? lr : rr;
    if (!R) R = ty_double;
  }
  {
    double lre, lim, rre, rim;
    if (cx_isconst(l, &lre, &lim) && cx_isconst(r, &rre, &rim) && (op == B_ADD || op == B_SUB || op == B_MUL || op == B_DIV)) {
      double d;
      switch (op) {
        case B_ADD: return cx_const(R, lre + rre, lim + rim, loc);
        case B_SUB: return cx_const(R, lre - rre, lim - rim, loc);
        case B_MUL: return cx_const(R, lre * rre - lim * rim, lre * rim + lim * rre, loc);
        default: d = rre * rre + rim * rim; return cx_const(R, (lre * rre + lim * rim) / d, (lim * rre - lre * rim) / d, loc);
      }
    }
  }
  seq[ns++] = opnd_init(&a, l, R, loc);
  seq[ns++] = opnd_init(&b, r, R, loc);
#define LRE rpart(&a, 0, loc)
#define LIM rpart(&a, 1, loc)
#define RRE rpart(&b, 0, loc)
#define RIM rpart(&b, 1, loc)
  switch (op) {
    case B_ADD: case B_SUB: {
      Node *rv = make_result(R, bin_r(op, LRE, RRE, R, loc), bin_r(op, LIM, RIM, R, loc), seq, &ns, loc);
      return chain(seq, ns, rv, loc);
    }
    case B_MUL: {
      Node *rv;
      if (!a.cplx || !b.cplx) {
        Node *re = a.cplx ? LRE : bin_r(B_MUL, LRE, RRE, R, loc);
        (void)re;
        if (a.cplx) rv = make_result(R, bin_r(B_MUL, LRE, RRE, R, loc), bin_r(B_MUL, LIM, RRE, R, loc), seq, &ns, loc);
        else rv = make_result(R, bin_r(B_MUL, LRE, RRE, R, loc), bin_r(B_MUL, LRE, RIM, R, loc), seq, &ns, loc);
      } else {
        Node *re = bin_r(B_SUB, bin_r(B_MUL, LRE, RRE, R, loc), bin_r(B_MUL, LIM, RIM, R, loc), R, loc);
        Node *im = bin_r(B_ADD, bin_r(B_MUL, LRE, RIM, R, loc), bin_r(B_MUL, LIM, RRE, R, loc), R, loc);
        rv = make_result(R, re, im, seq, &ns, loc);
      }
      return chain(seq, ns, rv, loc);
    }
    case B_DIV: {
      Node *rv;
      if (!b.cplx) rv = make_result(R, bin_r(B_DIV, LRE, RRE, R, loc), bin_r(B_DIV, LIM, RRE, R, loc), seq, &ns, loc);
      else {
        Type *RC = frank(R) == 1 ? ty_float : ty_double;
        Obj *fo = libgcc_fn(RC == ty_float ? "__divsc3" : "__divdc3", RC);
        Node *call = new_node(N_CALL, loc), *args[4], *cr;
        Obj *res = new_lvar("", complex_of(RC), loc);
        Type *ft = unqual(fo->ty);
        int k;
        args[0] = new_cast(LRE, RC); args[1] = new_cast(LIM, RC); args[2] = new_cast(RRE, RC); args[3] = new_cast(RIM, RC);
        for (k = 0; k < 3; k++) args[k]->next = args[k + 1];
        args[3]->next = NULL;
        call->lhs = rvalue(new_var_node(fo, loc));
        call->args = args[0]; call->fn_ty = ft; call->ty = ft->base;
        seq[ns++] = new_assign(new_var_node(res, loc), call, loc);
        cr = new_var_node(res, loc);
        rv = RC == R ? cr : cx_cast(cr, complex_of(R));
      }
      return chain(seq, ns, rv, loc);
    }
    case B_EQ: case B_NE: {
      Node *x = new_node(op == B_EQ ? N_LOGAND : N_LOGOR, loc);
      Node *e1 = new_binary(op, LRE, RRE, loc), *e2 = new_binary(op, LIM, RIM, loc);
      e1->ty = ty_int; e2->ty = ty_int;
      x->lhs = e1; x->rhs = e2; x->ty = ty_int;
      return chain(seq, ns, x, loc);
    }
    default: break;
  }
  error_at(loc, "invalid operands to binary operator on complex type");
  return new_num(0, ty_int, loc);
}

Node *cx_neg(Node *e, Loc loc) {
  Node *seq[8], *rv, *re, *im;
  if (e->k == N_CXNUM) return cx_const(cx_real_type(e->ty), -e->fval, -e->fval2, loc);
  int ns = 0;
  Opnd a;
  Type *R = cx_real_type(e->ty);
  seq[ns++] = opnd_init(&a, e, R, loc);
  re = new_node(N_NEG, loc); re->lhs = LRE; re->ty = R;
  im = new_node(N_NEG, loc); im->lhs = LIM; im->ty = R;
  rv = make_result(R, re, im, seq, &ns, loc);
  return chain(seq, ns, rv, loc);
}

Node *cx_conj(Node *e, Loc loc) {
  Node *seq[8], *rv, *im;
  if (e->k == N_CXNUM) return cx_const(cx_real_type(e->ty), e->fval, -e->fval2, loc);
  int ns = 0;
  Opnd a;
  Type *R = cx_real_type(e->ty);
  seq[ns++] = opnd_init(&a, e, R, loc);
  im = new_node(N_NEG, loc); im->lhs = LIM; im->ty = R;
  rv = make_result(R, LRE, im, seq, &ns, loc);
  return chain(seq, ns, rv, loc);
}

/* conversions between real, complex and bool types */
Node *cx_cast(Node *e, Type *to) {
  Loc loc = e->loc;
  Node *seq[8], *rv;
  int ns = 0;
  Opnd a;
  if (is_complex(to)) {
    Type *R = cx_real_type(to);
    { double re, im; if (cx_isconst(e, &re, &im)) return cx_const(R, re, im, loc); }
    if (is_complex(e->ty)) {
      if (unqual(cx_real_type(e->ty)) == unqual(R)) return e;
      seq[ns++] = opnd_init(&a, e, cx_real_type(e->ty), loc);
      rv = make_result(R, new_cast(LRE, R), new_cast(LIM, R), seq, &ns, loc);
    } else {
      Node *ev = rvalue(e);
      seq[ns++] = opnd_init(&a, ev, R, loc);
      rv = make_result(R, LRE, fzero(R, loc), seq, &ns, loc);
    }
    return chain(seq, ns, rv, loc);
  }
  /* complex -> real / bool / integer */
  {
    Type *R = cx_real_type(e->ty);
    seq[ns++] = opnd_init(&a, e, R, loc);
    if (unqual(to)->k == TY_BOOL) {
      Node *x = new_node(N_LOGOR, loc);
      Node *e1 = new_binary(B_NE, LRE, fzero(R, loc), loc), *e2 = new_binary(B_NE, LIM, fzero(R, loc), loc);
      e1->ty = ty_int; e2->ty = ty_int;
      x->lhs = e1; x->rhs = e2; x->ty = ty_int;
      rv = new_cast(x, to);
    } else rv = new_cast(LRE, to);
    return chain(seq, ns, rv, loc);
  }
}

Node *cx_make(Node *re, Node *im, Loc loc) {
  Node *seq[4], *rv;
  if (re->k == N_FNUM && im->k == N_FNUM) return cx_const(unqual(re->ty), re->fval, im->fval, loc);
  int ns = 0;
  Type *R = unqual(re->ty);
  rv = make_result(R, re, new_cast(im, R), seq, &ns, loc);
  return chain(seq, ns, rv, loc);
}
