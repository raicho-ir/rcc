/* expr.c - expression parsing, implicit conversions and constant evaluation */
#include "parse.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>

Node *new_node(NodeKind k, Loc loc) { Node *n = xmalloc(sizeof *n); n->k = k; n->loc = loc; return n; }
Node *new_num(int64_t v, Type *ty, Loc loc) { Node *n = new_node(N_NUM, loc); n->ival = v; n->ty = ty; return n; }
Node *new_long(int64_t v, Loc loc) { return new_num(v, ty_long->size == 8 ? ty_long : ty_llong, loc); }

Type *size_t_ty(void) { return tgt.long_size == 8 ? ty_ulong : ty_ullong; }

static int64_t wrap_int(int64_t v, Type *t) {
  t = unqual(t);
  if (t->k == TY_BOOL) return v != 0;
  if (t->k == TY_PTR) return v;
  switch (t->size) {
    case 1: return t->is_unsigned ? (int64_t)(uint8_t)v : (int64_t)(int8_t)v;
    case 2: return t->is_unsigned ? (int64_t)(uint16_t)v : (int64_t)(int16_t)v;
    case 4: return t->is_unsigned ? (int64_t)(uint32_t)v : (int64_t)(int32_t)v;
    default: return v;
  }
}

Node *new_cast(Node *e, Type *to) {
  Node *n;
  Type *from = unqual(e->ty);
  Type *t = unqual(to);
  if ((is_complex(from) || is_complex(t)) && from != t) return cx_cast(e, to);
  if ((is_i128(from) || is_i128(t)) && from != t) return i128_cast(e, to);
  if (from == t || (from->k == t->k && same_type(from, t) && !is_aggregate(t))) { return e; }
  if (e->k == N_NUM && (is_integer(t) || t->k == TY_PTR) && (is_integer(from) || from->k == TY_PTR)) {
    Node *c = new_num(wrap_int(e->ival, t), to, e->loc);
    return c;
  }
  if (e->k == N_NUM && is_flonum(t) && is_integer(from)) {
    n = new_node(N_FNUM, e->loc);
    n->fval = from->is_unsigned ? (double)(uint64_t)e->ival : (double)e->ival;
    if (t->k == TY_FLOAT) n->fval = (double)(float)n->fval;
    n->ty = to;
    return n;
  }
  if (e->k == N_FNUM && is_flonum(t)) {
    n = new_node(N_FNUM, e->loc);
    n->fval = t->k == TY_FLOAT ? (double)(float)e->fval : e->fval;
    n->ty = to;
    return n;
  }
  if (e->k == N_FNUM && is_integer(t) && t->k != TY_BOOL) {
    return new_num(wrap_int(t->is_unsigned ? (int64_t)(uint64_t)e->fval : (int64_t)e->fval, t), to, e->loc);
  }
  n = new_node(N_CAST, e->loc);
  n->lhs = e;
  n->ty = to;
  return n;
}

Node *new_var_node(Obj *v, Loc loc) { Node *n = new_node(N_VAR, loc); n->var = v; n->ty = v->ty; v->is_used = true; return n; }

/* array and function designators decay to pointers */
Node *rvalue(Node *n) {
  Type *t = unqual(n->ty);
  if (t->k == TY_ARRAY) {
    Node *a = new_node(N_ADDR, n->loc);
    a->lhs = n;
    a->ty = pointer_to(t->base);
    return a;
  }
  if (t->k == TY_FUNC) {
    Node *a = new_node(N_ADDR, n->loc);
    a->lhs = n;
    a->ty = pointer_to(n->ty);
    return a;
  }
  return n;
}

bool is_lvalue(Node *n) {
  switch (n->k) {
    case N_VAR: case N_DEREF: case N_STR: return true;
    case N_COMMA: return is_lvalue(n->rhs); /* compound literal */
    case N_MEMBER: return true;
    default: return false;
  }
}
bool is_null_ptr_const(Node *n) {
  return n->k == N_NUM && n->ival == 0 && (is_integer(n->ty));
}

static void need_lvalue(Node *n) { if (!is_lvalue(n)) error_at(n->loc, "expression is not assignable"); }

static Node *convert_arith(Node *l, Node *r, Type **common) {
  Type *t = usual_arith(l->ty, r->ty);
  *common = t;
  return NULL;
}
static void balance(Node **l, Node **r) {
  Type *t;
  convert_arith(*l, *r, &t);
  *l = new_cast(*l, t);
  *r = new_cast(*r, t);
}

Node *new_binary(BinOp op, Node *l, Node *r, Loc loc) {
  Node *n = new_node(N_BIN, loc);
  n->op = op;
  n->lhs = l;
  n->rhs = r;
  n->ty = (op >= B_EQ) ? ty_int : l->ty;
  return n;
}

static Node *arith_bin(BinOp op, Node *l, Node *r, Loc loc) {
  l = rvalue(l); r = rvalue(r);
  if (is_complex(l->ty) || is_complex(r->ty)) return cx_binop(op, l, r, loc);
  if (is_i128(l->ty) || is_i128(r->ty)) return i128_binop(op, l, r, loc);
  if (!is_numeric(unqual(l->ty)) || !is_numeric(unqual(r->ty))) { error_at(loc, "invalid operands to binary operator"); return new_num(0, ty_int, loc); }
  if ((op == B_MOD || op == B_AND || op == B_OR || op == B_XOR) && (is_flonum(l->ty) || is_flonum(r->ty))) {
    error_at(loc, "invalid operands to integer operator");
    return new_num(0, ty_int, loc);
  }
  if (op == B_SHL || op == B_SHR) {
    Type *lt = int_promote(l->ty);
    l = new_cast(l, lt);
    r = new_cast(r, int_promote(r->ty));
    { Node *n = new_binary(op, l, r, loc); n->ty = lt; return n; }
  }
  balance(&l, &r);
  { Node *n = new_binary(op, l, r, loc); n->ty = op >= B_EQ ? ty_int : l->ty; return n; }
}

static int ptr_elem_size(Type *t);
bool type_is_vla(Type *t) {
  Type *u = unqual(t);
  return u->k == TY_ARRAY && (u->vla_len || type_is_vla(u->base));
}
Node *type_size_node(Type *t, Loc loc) {
  Type *u = unqual(t);
  if (u->k == TY_ARRAY && type_is_vla(u)) {
    Node *len = u->vla_len ? new_cast(rvalue(u->vla_len), size_t_ty()) : new_num(u->len, size_t_ty(), loc);
    return new_cast(new_binary(B_MUL, len, type_size_node(u->base, loc), loc), size_t_ty());
  }
  return new_num(u->size, size_t_ty(), loc);
}
Node *parse_cond_expr(void) { return cond_expr(); }
static Node *elem_scale(Type *t, Loc loc) {
  Type *b = unqual(t)->base;
  if (type_is_vla(b)) return new_cast(type_size_node(b, loc), ty_long->size == 8 ? ty_long : ty_llong);
  return new_long(ptr_elem_size(t), loc);
}
static int ptr_elem_size(Type *t) {
  Type *b = unqual(t)->base;
  if (unqual(b)->k == TY_VOID || unqual(b)->k == TY_FUNC) return 1;
  return b->size;
}

Node *new_add(Node *l, Node *r, Loc loc) {
  l = rvalue(l); r = rvalue(r);
  if ((is_numeric(unqual(l->ty)) || IS_XT(l->ty)) && (is_numeric(unqual(r->ty)) || IS_XT(r->ty))) return arith_bin(B_ADD, l, r, loc);
  if (unqual(l->ty)->k != TY_PTR && unqual(r->ty)->k == TY_PTR) { Node *t = l; l = r; r = t; }
  if (unqual(l->ty)->k == TY_PTR && is_integer(unqual(r->ty))) {
    Node *n;
    if (unqual(unqual(l->ty)->base)->size == 0 && unqual(unqual(l->ty)->base)->k != TY_VOID && unqual(unqual(l->ty)->base)->k != TY_FUNC && !type_is_vla(unqual(l->ty)->base))
      error_at(loc, "arithmetic on pointer to incomplete type");
    r = new_cast(r, ty_long->size == 8 ? ty_long : ty_llong);
    r = arith_bin(B_MUL, r, elem_scale(l->ty, loc), loc);
    n = new_binary(B_ADD, l, r, loc);
    n->ty = l->ty;
    return n;
  }
  error_at(loc, "invalid operands to binary '+'");
  return new_num(0, ty_int, loc);
}

Node *new_sub(Node *l, Node *r, Loc loc) {
  l = rvalue(l); r = rvalue(r);
  if ((is_numeric(unqual(l->ty)) || IS_XT(l->ty)) && (is_numeric(unqual(r->ty)) || IS_XT(r->ty))) return arith_bin(B_SUB, l, r, loc);
  if (unqual(l->ty)->k == TY_PTR && is_integer(unqual(r->ty))) {
    Node *n;
    r = new_cast(r, ty_long->size == 8 ? ty_long : ty_llong);
    r = arith_bin(B_MUL, r, elem_scale(l->ty, loc), loc);
    n = new_binary(B_SUB, l, r, loc);
    n->ty = l->ty;
    return n;
  }
  if (unqual(l->ty)->k == TY_PTR && unqual(r->ty)->k == TY_PTR) {
    Node *n = new_binary(B_SUB, new_cast(l, ty_long->size == 8 ? ty_long : ty_llong), new_cast(r, ty_long->size == 8 ? ty_long : ty_llong), loc);
    n->ty = ty_long->size == 8 ? ty_long : ty_llong;
    return arith_bin(B_DIV, n, elem_scale(l->ty, loc), loc);
  }
  error_at(loc, "invalid operands to binary '-'");
  return new_num(0, ty_int, loc);
}

static Node *new_compare(BinOp op, Node *l, Node *r, Loc loc) {
  l = rvalue(l); r = rvalue(r);
  if (unqual(l->ty)->k == TY_PTR || unqual(r->ty)->k == TY_PTR) {
    Node *n;
    if (unqual(l->ty)->k != TY_PTR && !is_integer(unqual(l->ty))) { error_at(loc, "invalid comparison"); }
    if (unqual(r->ty)->k != TY_PTR && !is_integer(unqual(r->ty))) { error_at(loc, "invalid comparison"); }
    l = new_cast(l, ty_ulong->size == 8 ? ty_ulong : ty_ullong);
    r = new_cast(r, ty_ulong->size == 8 ? ty_ulong : ty_ullong);
    n = new_binary(op, l, r, loc);
    n->ty = ty_int;
    return n;
  }
  return arith_bin(op, l, r, loc);
}

Node *new_assign(Node *l, Node *r, Loc loc) {
  Node *n;
  Type *lt = unqual(l->ty);
  need_lvalue(l);
  if (lt->k == TY_ARRAY) { error_at(loc, "array type is not assignable"); return l; }
  if (IS_XT(lt) && !same_type(lt, unqual(r->ty))) r = xcast(rvalue(r), lt);
  if (is_aggregate(lt)) {
    if (!same_type(lt, unqual(r->ty))) error_at(loc, "incompatible types in assignment (%s from %s)", type_str(lt), type_str(r->ty));
  } else {
    r = rvalue(r);
    if (lt->k == TY_PTR && is_integer(unqual(r->ty)) && !is_null_ptr_const(r) && r->k != N_NUM) { /* int -> ptr: permitted with a warning in C */ }
    if (lt->k == TY_BOOL) {
      Node *z = new_cast(r, ty_bool);
      r = z;
    } else r = new_cast(r, l->ty);
  }
  n = new_node(N_ASSIGN, loc);
  n->lhs = l;
  n->rhs = r;
  n->ty = unqual(l->ty);
  return n;
}

/* ------------------------------------------------------- literals */
static int hexval(int c) { return isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10); }

static void put_utf8(Vec *out, unsigned c) {
  if (c < 0x80) VPUSH(*out, (uintptr_t)c);
  else if (c < 0x800) { VPUSH(*out, (uintptr_t)(0xc0 | (c >> 6))); VPUSH(*out, (uintptr_t)(0x80 | (c & 0x3f))); }
  else if (c < 0x10000) { VPUSH(*out, (uintptr_t)(0xe0 | (c >> 12))); VPUSH(*out, (uintptr_t)(0x80 | ((c >> 6) & 0x3f))); VPUSH(*out, (uintptr_t)(0x80 | (c & 0x3f))); }
  else { VPUSH(*out, (uintptr_t)(0xf0 | (c >> 18))); VPUSH(*out, (uintptr_t)(0x80 | ((c >> 12) & 0x3f))); VPUSH(*out, (uintptr_t)(0x80 | ((c >> 6) & 0x3f))); VPUSH(*out, (uintptr_t)(0x80 | (c & 0x3f))); }
}

/* Decode the body of a string/char literal into code points (or raw bytes for narrow ones). */
static void decode_body(Tok *t, Vec *units, bool wide) {
  const char *s = t->s;
  const char *e = t->s + t->len - 1;
  if (t->enc == '8') s += 2; else if (t->enc) s += 1;
  s++; /* opening quote */
  while (s < e) {
    unsigned c;
    if (*s == '\\') {
      s++;
      switch (*s) {
        case 'n': c = 10; s++; break; case 't': c = 9; s++; break; case 'r': c = 13; s++; break;
        case 'a': c = 7; s++; break; case 'b': c = 8; s++; break; case 'f': c = 12; s++; break;
        case 'v': c = 11; s++; break; case 'e': c = 27; s++; break;
        case '\\': case '\'': case '"': case '?': c = (unsigned char)*s++; break;
        case 'x': { c = 0; s++; while (s < e && isxdigit((unsigned char)*s)) c = c * 16 + (unsigned)hexval(*s++); break; }
        case 'u': case 'U': {
          int n = *s == 'u' ? 4 : 8;
          c = 0; s++;
          while (n-- && s < e && isxdigit((unsigned char)*s)) c = c * 16 + (unsigned)hexval(*s++);
          if (!wide) { put_utf8(units, c); continue; }
          break;
        }
        default:
          if (*s >= '0' && *s <= '7') { c = 0; int n = 3; while (n-- && *s >= '0' && *s <= '7') c = c * 8 + (unsigned)(*s++ - '0'); }
          else { c = (unsigned char)*s++; }
      }
      VPUSH(*units, (uintptr_t)c);
    } else if (wide && (unsigned char)*s >= 0x80) {
      unsigned char b = (unsigned char)*s;
      int n = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
      c = b & (n == 3 ? 0x07 : n == 2 ? 0x0f : n == 1 ? 0x1f : 0xff);
      s++;
      while (n-- && s < e) c = (c << 6) | ((unsigned char)*s++ & 0x3f);
      VPUSH(*units, (uintptr_t)c);
    } else {
      VPUSH(*units, (uintptr_t)(unsigned char)*s++);
    }
  }
}

static Node *char_lit(Tok *t) {
  Vec u = {0};
  Node *n;
  int64_t v = 0;
  int i;
  bool wide = t->enc != 0 && t->enc != '8';
  decode_body(t, &u, wide);
  if (u.n == 0) { error_at(t->loc, "empty character constant"); return new_num(0, ty_int, t->loc); }
  if (!wide) {
    /* multi-char constants: big-endian packing as GCC; single char is sign-extended per char signedness */
    if (u.n == 1) v = tgt.char_signed ? (int64_t)(signed char)(uintptr_t)u.d[0] : (int64_t)(uintptr_t)u.d[0];
    else for (i = 0; i < u.n; i++) v = (int)((uint32_t)v << 8 | (unsigned)(uintptr_t)u.d[i]);
    n = new_num(wrap_int(v, ty_int), ty_int, t->loc);
  } else {
    v = (int64_t)(uintptr_t)u.d[0];
    if (t->enc == 'L') n = new_num(wrap_int(v, tgt.wchar_size == 2 ? ty_ushort : ty_int), tgt.wchar_size == 2 ? ty_ushort : ty_int, t->loc);
    else if (t->enc == 'u') n = new_num(v & 0xffff, ty_ushort, t->loc);
    else n = new_num(wrap_int(v, ty_uint), ty_uint, t->loc);
    if (t->enc == 'L' && tgt.wchar_size == 4) n->ty = ty_int;
  }
  return n;
}

static Node *string_lit(void) {
  Tok *first = tok;
  int enc = 0;
  Vec u = {0};
  Tok *t;
  Node *n;
  Type *elem;
  int esize, i, len;
  uint8_t *buf;
  for (t = tok; t->k == T_STR; t = t->next) if (t->enc && t->enc != '8') enc = t->enc;
  for (t = tok; t->k == T_STR; t = t->next) decode_body(t, &u, enc != 0);
  tok = t;
  if (enc == 'L') { elem = tgt.wchar_size == 2 ? ty_ushort : ty_int; esize = tgt.wchar_size; }
  else if (enc == 'u') { elem = ty_ushort; esize = 2; }
  else if (enc == 'U') { elem = ty_uint; esize = 4; }
  else { elem = ty_char; esize = 1; }
  len = u.n;
  buf = xmalloc((size_t)(len + 1) * (size_t)esize);
  for (i = 0; i < len; i++) {
    uint32_t c = (uint32_t)(uintptr_t)u.d[i];
    if (esize == 1) buf[i] = (uint8_t)c;
    else if (esize == 2) { buf[i * 2] = (uint8_t)c; buf[i * 2 + 1] = (uint8_t)(c >> 8); }
    else { buf[i * 4] = (uint8_t)c; buf[i * 4 + 1] = (uint8_t)(c >> 8); buf[i * 4 + 2] = (uint8_t)(c >> 16); buf[i * 4 + 3] = (uint8_t)(c >> 24); }
  }
  n = new_node(N_STR, first->loc);
  n->str = (const char *)buf;
  n->slen = (len + 1) * esize;
  n->ty = array_of(elem, len + 1);
  return n;
}

static Node *num_lit(Tok *t) {
  char *s = xstrndup(t->s, (size_t)t->len), *e;
  bool hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
  bool isfloat = false;
  size_t i;
  Node *n;
  for (i = 0; s[i]; i++) {
    if (s[i] == '.' ) isfloat = true;
    if (!hex && (s[i] == 'e' || s[i] == 'E')) isfloat = true;
    if (hex && (s[i] == 'p' || s[i] == 'P')) isfloat = true;
  }
  /* digit separators and binary literals */
  if (!isfloat) {
    unsigned long long v;
    bool dec = !hex && !(s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) && !(s[0] == '0' && s[1]);
    int u = 0, l = 0;
    char *p;
    errno = 0;
    if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) v = strtoull(s + 2, &e, 2);
    else v = strtoull(s, &e, 0);
    if (errno) error_at(t->loc, "integer constant is too large");
    for (p = e; *p; p++) {
      if (*p == 'u' || *p == 'U') u++;
      else if (*p == 'l' || *p == 'L') l++;
      else { error_at(t->loc, "invalid suffix '%s' on integer constant", e); break; }
    }
    {
      Type *ty;
      bool fits_i = v <= 0x7fffffffULL, fits_u = v <= 0xffffffffULL;
      bool fits_l = tgt.long_size == 8 ? v <= 0x7fffffffffffffffULL : fits_i;
      bool fits_ul = tgt.long_size == 8 ? true : fits_u;
      bool fits_ll = v <= 0x7fffffffffffffffULL;
      if (l == 0 && !u && fits_i) ty = ty_int;
      else if (l == 0 && (u || !dec) && fits_u) ty = ty_uint;
      else if (l <= 1 && !u && fits_l) ty = ty_long;
      else if (l <= 1 && (u || !dec) && fits_ul) ty = ty_ulong;
      else if (!u && fits_ll) ty = ty_llong;
      else ty = ty_ullong;
      if (l == 0 && u && fits_u) ty = ty_uint;
      else if (l == 0 && u && !fits_u) ty = tgt.long_size == 8 ? ty_ulong : ty_ullong;
      if (l == 1 && u) ty = tgt.long_size == 8 || v <= 0xffffffffULL ? ty_ulong : ty_ullong;
      n = new_num(wrap_int((int64_t)v, ty), ty, t->loc);
    }
    return n;
  }
  {
    double d = strtod(s, &e);
    Type *ty = ty_double;
    bool imag = false;
    while (*e && strchr("fFlLiIjJ", *e)) {
      if (*e == 'f' || *e == 'F') ty = ty_float;
      else if (*e == 'l' || *e == 'L') ty = ty_ldouble;
      else imag = true;
      e++;
    }
    if (*e) error_at(t->loc, "invalid suffix '%s' on floating constant", e);
    n = new_node(N_FNUM, t->loc);
    n->fval = ty == ty_float ? (double)(float)d : d;
    n->ty = ty;
    if (imag) {
      Node *zero = new_node(N_FNUM, t->loc);
      zero->fval = 0.0; zero->ty = ty;
      return cx_make(zero, n, t->loc);
    }
    return n;
  }
}

/* ---------------------------------------------------- constant eval */
static bool is_unsigned_ty(Type *t) { t = unqual(t); return t->k == TY_PTR || t->is_unsigned; }

double const_double(Node *n) {
  switch (n->k) {
    case N_FNUM: return n->fval;
    case N_NUM: return is_unsigned_ty(n->ty) ? (double)(uint64_t)n->ival : (double)n->ival;
    case N_CAST: {
      Type *f = unqual(n->lhs->ty);
      if (is_flonum(f)) { double v = const_double(n->lhs); return unqual(n->ty)->k == TY_FLOAT ? (double)(float)v : v; }
      { int64_t v = const_eval(n->lhs); return is_unsigned_ty(f) ? (double)(uint64_t)v : (double)v; }
    }
    case N_BIN: {
      double a = const_double(n->lhs), b = const_double(n->rhs);
      switch (n->op) { case B_ADD: return a + b; case B_SUB: return a - b; case B_MUL: return a * b; case B_DIV: return a / b; default: break; }
      break;
    }
    case N_NEG: return -const_double(n->lhs);
    case N_COND: return const_eval(n->cond) ? const_double(n->then) : const_double(n->els);
    case N_COMMA: return const_double(n->rhs);
    default: break;
  }
  error_at(n->loc, "not a constant expression");
  return 0;
}

static bool addr_const(Node *n, Obj **label, const char **strlit, int *slen, int64_t *off);

int64_t const_eval2(Node *n, Obj **label, const char **strlit, int *slen) {
  Type *t = n->ty ? unqual(n->ty) : NULL;
  switch (n->k) {
    case N_NUM: return n->ival;
    case N_FNUM: return t && is_integer(t) ? (int64_t)n->fval : (int64_t)n->fval;
    case N_CAST: {
      Type *from = unqual(n->lhs->ty);
      if (is_flonum(from)) {
        double d = const_double(n->lhs);
        if (t->k == TY_BOOL) return d != 0;
        return wrap_int(t->is_unsigned ? (int64_t)(uint64_t)d : (int64_t)d, t);
      }
      {
        int64_t v = const_eval2(n->lhs, label, strlit, slen);
        if (t->k == TY_PTR || (label && *label) || (strlit && *strlit)) return v;
        return wrap_int(v, t);
      }
    }
    case N_NEG: return wrap_int(-const_eval2(n->lhs, label, strlit, slen), t);
    case N_NOT: return wrap_int(~const_eval(n->lhs), t);
    case N_LNOT: return !const_eval(n->lhs);
    case N_COMMA: const_eval(n->lhs); return const_eval2(n->rhs, label, strlit, slen);
    case N_COND: return const_eval(n->cond) ? const_eval2(n->then, label, strlit, slen) : const_eval2(n->els, label, strlit, slen);
    case N_LOGAND: return const_eval(n->lhs) && const_eval(n->rhs);
    case N_LOGOR: return const_eval(n->lhs) || const_eval(n->rhs);
    case N_ADDR: case N_VAR: case N_STR: {
      int64_t off = 0;
      if (n->k == N_VAR && !(unqual(n->ty)->k == TY_ARRAY || unqual(n->ty)->k == TY_FUNC)) break;
      if (label && addr_const(n->k == N_ADDR ? n->lhs : n, label, strlit, slen, &off)) return off;
      break;
    }
    case N_MEMBER: {
      int64_t off = 0;
      if (unqual(n->ty)->k == TY_ARRAY && label && addr_const(n, label, strlit, slen, &off)) return off;
      break;
    }
    case N_BIN: {
      Type *lt = unqual(n->lhs->ty);
      int64_t l, r;
      bool u = is_unsigned_ty(lt);
      if (is_flonum(lt)) {
        double a = const_double(n->lhs), b = const_double(n->rhs);
        switch (n->op) { case B_EQ: return a == b; case B_NE: return a != b; case B_LT: return a < b; case B_LE: return a <= b; default: break; }
        break;
      }
      if (n->op == B_ADD || n->op == B_SUB) {
        l = const_eval2(n->lhs, label, strlit, slen);
        r = const_eval(n->rhs);
        return wrap_int(n->op == B_ADD ? l + r : l - r, t);
      }
      l = const_eval(n->lhs);
      r = const_eval(n->rhs);
      switch (n->op) {
        case B_MUL: return wrap_int((int64_t)((uint64_t)l * (uint64_t)r), t);
        case B_DIV: if (!r) { error_at(n->loc, "division by zero in constant expression"); return 0; } return wrap_int(u ? (int64_t)((uint64_t)l / (uint64_t)r) : l / r, t);
        case B_MOD: if (!r) { error_at(n->loc, "division by zero in constant expression"); return 0; } return wrap_int(u ? (int64_t)((uint64_t)l % (uint64_t)r) : l % r, t);
        case B_AND: return l & r;
        case B_OR: return l | r;
        case B_XOR: return l ^ r;
        case B_SHL: return wrap_int((int64_t)((uint64_t)l << (r & 63)), t);
        case B_SHR: return u ? (int64_t)((uint64_t)l >> (r & 63)) : l >> (r & 63);
        case B_EQ: return l == r;
        case B_NE: return l != r;
        case B_LT: return u ? (uint64_t)l < (uint64_t)r : l < r;
        case B_LE: return u ? (uint64_t)l <= (uint64_t)r : l <= r;
        default: break;
      }
      break;
    }
    default: break;
  }
  error_at(n->loc, "initializer element is not a constant expression");
  return 0;
}
int64_t const_eval(Node *n) { Obj *l = NULL; const char *s = NULL; int sl = 0; int64_t v = const_eval2(n, &l, &s, &sl); if (l || s) { error_at(n->loc, "expression is not an integer constant"); } return v; }

static bool addr_const(Node *n, Obj **label, const char **strlit, int *slen, int64_t *off) {
  switch (n->k) {
    case N_VAR:
      if (n->var->is_local && !n->var->is_static) return false;
      *label = n->var;
      return true;
    case N_STR:
      *strlit = n->str; *slen = n->slen;
      return true;
    case N_DEREF: { int64_t v = const_eval2(n->lhs, label, strlit, slen); *off += v; return *label || *strlit; }
    case N_MEMBER: {
      if (n->member->bit_width) return false;
      if (!addr_const(n->lhs, label, strlit, slen, off)) return false;
      *off += n->member->offset;
      return true;
    }
    case N_ADDR: return addr_const(n->lhs, label, strlit, slen, off);
    default: return false;
  }
}

bool is_const_expr(Node *n) {
  int saved = nerrors;
  Obj *l = NULL; const char *s = NULL; int sl = 0;
  FILE *save = stderr;
  (void)save;
  /* evaluate without printing: temporarily count errors only */
  {
    Node *x = n;
    switch (x->k) {
      case N_NUM: case N_FNUM: return true;
      default: break;
    }
  }
  (void)l; (void)s; (void)sl;
  nerrors = saved;
  return false;
}

/* a cheap structural test used by sizeof/array bounds/case labels to decide if an expression folds */
static bool foldable(Node *n);
bool is_const_node(Node *n) { return foldable(n); }
static bool foldable(Node *n) {
  switch (n->k) {
    case N_NUM: case N_FNUM: return true;
    case N_CAST: case N_NEG: case N_NOT: case N_LNOT: return foldable(n->lhs);
    case N_BIN: case N_LOGAND: case N_LOGOR: return foldable(n->lhs) && foldable(n->rhs);
    case N_COMMA: return foldable(n->lhs) && foldable(n->rhs);
    case N_COND: return foldable(n->cond) && foldable(n->then) && foldable(n->els);
    default: return false;
  }
}

/* ------------------------------------------------------ expressions */
Type *type_name(void) {
  VarAttr a = {0};
  Type *base = declspec(&a);
  return abstract_declarator(base);
}

bool is_typename(Tok *t) {
  static const char *names[] = {"void", "_Bool", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
    "struct", "union", "enum", "typedef", "static", "extern", "inline", "const", "volatile", "restrict", "__restrict",
    "__restrict__", "_Alignas", "_Thread_local", "__thread", "typeof", "__typeof__", "__typeof", "_Noreturn", "__inline",
    "__inline__", "register", "auto", "__attribute__", "__extension__", "__signed__", "__signed", "__const", "__volatile__",
    "__volatile", "_Complex", "__complex__", "__int128", "__int128_t", "__uint128_t", "__declspec", "__attribute", "__alignas", "__thread", "_Atomic", "__builtin_va_list", "__const__", NULL};
  int i;
  Sym *s;
  if (t->k != T_ID) return false;
  for (i = 0; names[i]; i++) if (is_kw(t, names[i])) return true;
  s = find_sym(tok_str(t), 0);
  return s && s->tydef;
}

Node *expr(void) {
  Node *n = assign_expr();
  while (at_p(',')) {
    Node *c = new_node(N_COMMA, tok->loc);
    adv();
    c->lhs = n;
    c->rhs = assign_expr();
    c->ty = c->rhs->ty;
    if (unqual(c->ty)->k == TY_ARRAY || unqual(c->ty)->k == TY_FUNC) { c->rhs = rvalue(c->rhs); c->ty = c->rhs->ty; }
    n = c;
  }
  return n;
}

static Node *to_opassign(BinOp op, Node *l, Node *r, Loc loc) {
  Node *n;
  Type *lt = unqual(l->ty);
  need_lvalue(l);
  r = rvalue(r);
  if (IS_XT(lt) || IS_XT(r->ty)) {
    /* tmp = &l; *tmp = *tmp op r */
    Obj *p = new_lvar("", pointer_to(l->ty), loc);
    Node *ad = new_node(N_ADDR, loc), *d1 = new_node(N_DEREF, loc), *d2 = new_node(N_DEREF, loc), *c = new_node(N_COMMA, loc), *val;
    ad->lhs = l; ad->ty = pointer_to(l->ty);
    d1->lhs = new_var_node(p, loc); d1->ty = l->ty;
    d2->lhs = new_var_node(p, loc); d2->ty = l->ty;
    val = arith_bin(op, d2, r, loc);
    c->lhs = new_assign(new_var_node(p, loc), ad, loc);
    c->rhs = new_assign(d1, val, loc);
    c->ty = c->rhs->ty;
    return c;
  }
  n = new_node(N_OPASSIGN, loc);
  n->op = op;
  n->lhs = l;
  n->ty = lt;
  if (lt->k == TY_PTR && (op == B_ADD || op == B_SUB)) {
    r = new_cast(r, ty_long->size == 8 ? ty_long : ty_llong);
    r = arith_bin(B_MUL, r, elem_scale(lt, loc), loc);
    n->fn_ty = lt;
  } else if (op == B_SHL || op == B_SHR) {
    n->fn_ty = int_promote(lt);
    r = new_cast(r, int_promote(r->ty));
  } else {
    if (!is_numeric(lt) || !is_numeric(unqual(r->ty))) error_at(loc, "invalid operands to compound assignment");
    else n->fn_ty = usual_arith(lt, r->ty);
    if (n->fn_ty) r = new_cast(r, n->fn_ty);
  }
  n->rhs = r;
  if (!n->fn_ty) n->fn_ty = ty_int;
  return n;
}

Node *assign_expr(void) {
  Node *n = cond_expr();
  Loc loc = tok->loc;
  if (at_p('=')) { adv(); return new_assign(n, assign_expr(), loc); }
  if (at_p(P_ADDEQ)) { adv(); if (unqual(n->ty)->k == TY_PTR) return to_opassign(B_ADD, n, assign_expr(), loc); return to_opassign(B_ADD, n, assign_expr(), loc); }
  if (at_p(P_SUBEQ)) { adv(); return to_opassign(B_SUB, n, assign_expr(), loc); }
  if (at_p(P_MULEQ)) { adv(); return to_opassign(B_MUL, n, assign_expr(), loc); }
  if (at_p(P_DIVEQ)) { adv(); return to_opassign(B_DIV, n, assign_expr(), loc); }
  if (at_p(P_MODEQ)) { adv(); return to_opassign(B_MOD, n, assign_expr(), loc); }
  if (at_p(P_ANDEQ)) { adv(); return to_opassign(B_AND, n, assign_expr(), loc); }
  if (at_p(P_OREQ)) { adv(); return to_opassign(B_OR, n, assign_expr(), loc); }
  if (at_p(P_XOREQ)) { adv(); return to_opassign(B_XOR, n, assign_expr(), loc); }
  if (at_p(P_SHLEQ)) { adv(); return to_opassign(B_SHL, n, assign_expr(), loc); }
  if (at_p(P_SHREQ)) { adv(); return to_opassign(B_SHR, n, assign_expr(), loc); }
  return n;
}

static Node *log_or(void);
static Node *truth(Node *e) { e = rvalue(e); return IS_XT(e->ty) ? xcast(e, ty_bool) : e; }
Node *cond_expr(void) {
  Node *c = log_or(), *n, *a, *b;
  Loc loc = tok->loc;
  Type *ta, *tb;
  if (!at_p('?')) return c;
  adv();
  if (at_p(':')) { /* GNU a ?: b */
    Node *t;
    adv();
    n = new_node(N_COND, loc);
    t = rvalue(c);
    n->cond = t; n->then = t; n->els = rvalue(cond_expr());
    a = n->then; b = n->els;
  } else {
    a = rvalue(expr());
    if (!at_p(':')) error_at(tok->loc, "expected ':' in conditional expression"); else adv();
    b = rvalue(cond_expr());
    n = new_node(N_COND, loc);
    n->cond = truth(c);
  }
  if (is_complex(a->ty) != is_complex(b->ty) && (is_complex(a->ty) || is_complex(b->ty)) && (is_numeric(unqual(a->ty)) || is_numeric(unqual(b->ty)))) {
    Type *ct = is_complex(a->ty) ? a->ty : b->ty;
    a = cx_cast(a, ct); b = cx_cast(b, ct);
  }
  ta = unqual(a->ty); tb = unqual(b->ty);
  if (is_numeric(ta) && is_numeric(tb)) {
    Type *t = usual_arith(ta, tb);
    n->then = new_cast(a, t); n->els = new_cast(b, t); n->ty = t;
  } else if (ta->k == TY_PTR && tb->k == TY_PTR) {
    Type *t = ta;
    if (unqual(ta->base)->k == TY_VOID) t = tb;
    if (unqual(tb->base)->k == TY_VOID) t = ta;
    n->then = a; n->els = b; n->ty = t;
  } else if (ta->k == TY_PTR && is_integer(tb)) { n->then = a; n->els = new_cast(b, ta); n->ty = ta; }
  else if (tb->k == TY_PTR && is_integer(ta)) { n->then = new_cast(a, tb); n->els = b; n->ty = tb; }
  else if (ta->k == TY_VOID || tb->k == TY_VOID) { n->then = a; n->els = b; n->ty = ty_void; }
  else if (is_aggregate(ta) && same_type(ta, tb)) { n->then = a; n->els = b; n->ty = ta; }
  else { error_at(loc, "incompatible operand types in conditional expression (%s and %s)", type_str(ta), type_str(tb)); n->then = a; n->els = b; n->ty = ty_int; }
  return n;
}

static Node *log_and(void);
static Node *log_or(void) {
  Node *n = log_and();
  while (at_p(P_OROR)) {
    Node *x = new_node(N_LOGOR, tok->loc);
    adv();
    x->lhs = truth(n); x->rhs = truth(log_and());
    x->ty = ty_int;
    n = x;
  }
  return n;
}
static Node *bit_or(void);
static Node *log_and(void) {
  Node *n = bit_or();
  while (at_p(P_ANDAND)) {
    Node *x = new_node(N_LOGAND, tok->loc);
    adv();
    x->lhs = truth(n); x->rhs = truth(bit_or());
    x->ty = ty_int;
    n = x;
  }
  return n;
}
static Node *bit_xor(void);
static Node *bit_or(void) {
  Node *n = bit_xor();
  while (at_p('|')) { Loc l = tok->loc; adv(); n = arith_bin(B_OR, n, bit_xor(), l); }
  return n;
}
static Node *bit_and(void);
static Node *bit_xor(void) {
  Node *n = bit_and();
  while (at_p('^')) { Loc l = tok->loc; adv(); n = arith_bin(B_XOR, n, bit_and(), l); }
  return n;
}
static Node *equality(void);
static Node *bit_and(void) {
  Node *n = equality();
  while (at_p('&')) { Loc l = tok->loc; adv(); n = arith_bin(B_AND, n, equality(), l); }
  return n;
}
static Node *relational(void);
static Node *equality(void) {
  Node *n = relational();
  for (;;) {
    Loc l = tok->loc;
    if (at_p(P_EQ)) { adv(); n = new_compare(B_EQ, n, relational(), l); }
    else if (at_p(P_NE)) { adv(); n = new_compare(B_NE, n, relational(), l); }
    else return n;
  }
}
static Node *shift(void);
static Node *relational(void) {
  Node *n = shift();
  for (;;) {
    Loc l = tok->loc;
    if (at_p('<')) { adv(); n = new_compare(B_LT, n, shift(), l); }
    else if (at_p(P_LE)) { adv(); n = new_compare(B_LE, n, shift(), l); }
    else if (at_p('>')) { adv(); Node *r = shift(); n = new_compare(B_LT, r, n, l); }
    else if (at_p(P_GE)) { adv(); Node *r = shift(); n = new_compare(B_LE, r, n, l); }
    else return n;
  }
}
static Node *additive(void);
static Node *shift(void) {
  Node *n = additive();
  for (;;) {
    Loc l = tok->loc;
    if (at_p(P_SHL)) { adv(); n = arith_bin(B_SHL, n, additive(), l); }
    else if (at_p(P_SHR)) { adv(); n = arith_bin(B_SHR, n, additive(), l); }
    else return n;
  }
}
static Node *multiplicative(void);
static Node *additive(void) {
  Node *n = multiplicative();
  for (;;) {
    Loc l = tok->loc;
    if (at_p('+')) { adv(); n = new_add(n, multiplicative(), l); }
    else if (at_p('-')) { adv(); n = new_sub(n, multiplicative(), l); }
    else return n;
  }
}
static Node *multiplicative(void) {
  Node *n = cast_expr();
  for (;;) {
    Loc l = tok->loc;
    if (at_p('*')) { adv(); n = arith_bin(B_MUL, n, cast_expr(), l); }
    else if (at_p('/')) { adv(); n = arith_bin(B_DIV, n, cast_expr(), l); }
    else if (at_p('%')) { adv(); n = arith_bin(B_MOD, n, cast_expr(), l); }
    else return n;
  }
}

static Node *compound_literal(Type *ty, Loc loc);

Node *cast_expr(void) {
  if (at_p('(') && is_typename(tok->next)) {
    Tok *start = tok;
    Loc loc = tok->loc;
    Type *ty;
    adv();
    ty = type_name();
    expect_p(')');
    if (at_p('{')) { tok = start; return unary_expr(); }
    {
      Node *e = cast_expr();
      Type *t = unqual(ty);
      if (t->k == TY_VOID) { Node *n = new_node(N_CAST, loc); n->lhs = e; n->ty = ty_void; return n; }
      if (IS_XT(t) && !same_type(t, e->ty)) return xcast(rvalue(e), ty);
      if (is_aggregate(t)) { if (!same_type(t, e->ty)) error_at(loc, "cannot cast to aggregate type"); return e; }
      e = rvalue(e);
      if (IS_XT(e->ty) && !IS_XT(t)) return xcast(e, ty);
      if (!is_scalar(unqual(e->ty))) error_at(loc, "invalid cast operand");
      if (t->k == TY_BOOL) return new_cast(e, ty_bool);
      if (t->k == TY_PTR && is_flonum(unqual(e->ty))) error_at(loc, "cannot cast a floating-point value to a pointer");
      return new_cast(e, ty);
    }
  }
  return unary_expr();
}

static Node *new_incdec(Node *l, int step, bool post, Loc loc) {
  Node *n = new_node(post ? N_POSTINC : N_PREINC, loc);
  Type *t = unqual(l->ty);
  need_lvalue(l);
  if (is_i128(t)) {
    Node *one = new_num(1, ty_int, loc), *as = to_opassign(step > 0 ? B_ADD : B_SUB, l, one, loc);
    if (!post) return as;
    /* post: (as, as - 1) re-evaluates the new value and undoes the step */
    return step > 0 ? new_sub(as, new_num(1, ty_int, loc), loc) : new_add(as, new_num(1, ty_int, loc), loc);
  }
  if (!is_scalar(t)) error_at(loc, "invalid operand to increment/decrement");
  if (t->k == TY_PTR && type_is_vla(t->base)) { /* runtime element size: lower to p += 1 */
    Node *one = new_num(1, ty_int, loc), *as = to_opassign(step > 0 ? B_ADD : B_SUB, l, one, loc);
    if (!post) return as;
    return step > 0 ? new_sub(as, new_num(1, ty_int, loc), loc) : new_add(as, new_num(1, ty_int, loc), loc);
  }
  n->lhs = l;
  n->ty = t;
  n->ival = t->k == TY_PTR ? (int64_t)step * ptr_elem_size(t) : step;
  return n;
}

Node *unary_expr(void) {
  Loc loc = tok->loc;
  if (at_p('+')) { Node *e; adv(); e = rvalue(cast_expr()); if (IS_XT(e->ty)) return e; if (!is_numeric(unqual(e->ty))) error_at(loc, "invalid operand to unary +"); return new_cast(e, is_integer(e->ty) ? int_promote(e->ty) : e->ty); }
  if (at_p('-')) {
    Node *e, *n;
    adv();
    e = rvalue(cast_expr());
    if (is_complex(e->ty)) return cx_neg(e, loc);
    if (is_i128(e->ty)) return i128_neg(e, loc);
    if (!is_numeric(unqual(e->ty))) { error_at(loc, "invalid operand to unary -"); return e; }
    e = new_cast(e, is_integer(e->ty) ? int_promote(e->ty) : e->ty);
    if (e->k == N_NUM) return new_num(wrap_int(-e->ival, e->ty), e->ty, loc);
    if (e->k == N_FNUM) { Node *f = new_node(N_FNUM, loc); f->fval = -e->fval; f->ty = e->ty; return f; }
    n = new_node(N_NEG, loc); n->lhs = e; n->ty = e->ty;
    return n;
  }
  if (at_p('&')) {
    Node *e, *n;
    adv();
    e = cast_expr();
    if (unqual(e->ty)->k != TY_FUNC && !is_lvalue(e)) { error_at(loc, "cannot take the address of an rvalue"); return e; }
    if (e->k == N_MEMBER && e->member->bit_width) error_at(loc, "cannot take the address of a bit-field");
    n = new_node(N_ADDR, loc);
    n->lhs = e;
    n->ty = pointer_to(e->ty);
    return n;
  }
  if (at_p('*')) {
    Node *e, *n;
    adv();
    e = rvalue(cast_expr());
    if (unqual(e->ty)->k != TY_PTR) { error_at(loc, "indirection requires pointer operand (have %s)", type_str(e->ty)); return e; }
    if (unqual(unqual(e->ty)->base)->k == TY_VOID) error_at(loc, "dereferencing a void pointer");
    n = new_node(N_DEREF, loc);
    n->lhs = e;
    n->ty = unqual(e->ty)->base;
    if (unqual(n->ty)->k == TY_FUNC) return rvalue(n) , n; /* *fp is the function designator */
    return n;
  }
  if (at_p('!')) { Node *e, *n; adv(); e = truth(cast_expr()); if (!is_scalar(unqual(e->ty))) error_at(loc, "invalid operand to '!'"); n = new_node(N_LNOT, loc); n->lhs = e; n->ty = ty_int; return n; }
  if (tok->k == T_ID && (!strcmp(tok_str(tok), "__real__") || !strcmp(tok_str(tok), "__imag__"))) {
    bool im = tok_str(tok)[2] == 'i';
    Node *e;
    adv();
    e = cast_expr();
    if (is_complex(e->ty)) return cx_part(e, im, loc);
    e = rvalue(e);
    if (!im) return e;
    return new_cast(new_num(0, ty_int, loc), e->ty);
  }
  if (tok->k == T_ID && !strcmp(tok_str(tok), "__builtin_complex")) {
    Node *a, *b;
    adv(); expect_p('(');
    a = rvalue(assign_expr()); expect_p(','); b = rvalue(assign_expr()); expect_p(')');
    return cx_make(a, b, loc);
  }
  if (at_p('~')) {
    Node *e, *n;
    adv();
    e = rvalue(cast_expr());
    if (is_complex(e->ty)) return cx_conj(e, loc);
    if (is_i128(e->ty)) return i128_not(e, loc);
    if (!is_integer(unqual(e->ty))) { error_at(loc, "invalid operand to '~'"); return e; }
    e = new_cast(e, int_promote(e->ty));
    if (e->k == N_NUM) return new_num(wrap_int(~e->ival, e->ty), e->ty, loc);
    n = new_node(N_NOT, loc); n->lhs = e; n->ty = e->ty;
    return n;
  }
  if (at_p(P_INC)) { adv(); return new_incdec(cast_expr(), 1, false, loc); }
  if (at_p(P_DEC)) { adv(); return new_incdec(cast_expr(), -1, false, loc); }
  if (at_p(P_ANDAND)) {
    int id;
    adv();
    if (tok->k != T_ID) { error_at(tok->loc, "expected label name"); return new_num(0, ty_int, loc); }
    id = label_addr_id(tok_str(tok));
    adv();
    { Node *n = new_num(id + 1, pointer_to(ty_void), loc); return n; }
  }
  if (at_kw("sizeof") || at_kw("__sizeof__")) {
    Type *t;
    adv();
    if (at_p('(') && is_typename(tok->next)) {
      adv();
      t = type_name();
      expect_p(')');
      if (at_p('{')) { /* sizeof (T){...} */
        Node *cl = compound_literal(t, loc);
        t = cl->ty;
        (void)cl;
      }
    } else {
      Node *e = unary_expr();
      t = e->ty;
    }
    if (unqual(t)->k == TY_FUNC) return new_num(1, size_t_ty(), loc);
    if (unqual(t)->k == TY_VOID) return new_num(1, size_t_ty(), loc);
    if (type_is_vla(t)) return type_size_node(t, loc);
    if (unqual(t)->size == 0 && is_aggregate(unqual(t)) && !unqual(t)->complete) error_at(loc, "invalid application of 'sizeof' to incomplete type");
    return new_num(unqual(t)->size, size_t_ty(), loc);
  }
  if (at_kw("_Alignof") || at_kw("__alignof__") || at_kw("__alignof")) {
    Type *t;
    adv();
    expect_p('(');
    t = type_name();
    expect_p(')');
    return new_num(unqual(t)->align, size_t_ty(), loc);
  }
  /* postfix */
  {
    Node *n;
    if (at_p('(') && is_typename(tok->next)) {
      Type *ty;
      adv();
      ty = type_name();
      expect_p(')');
      if (at_p('{')) n = compound_literal(ty, loc);
      else { error_at(loc, "expected '{' after compound literal type"); n = new_num(0, ty_int, loc); }
    } else {
      extern Node *primary(void);
      n = primary();
    }
    for (;;) {
      Loc l = tok->loc;
      if (at_p('[')) {
        Node *idx, *s, *d;
        adv();
        idx = expr();
        expect_p(']');
        s = new_add(n, idx, l);
        if (unqual(s->ty)->k != TY_PTR) { error_at(l, "subscripted value is not an array or pointer"); return n; }
        d = new_node(N_DEREF, l);
        d->lhs = s;
        d->ty = unqual(s->ty)->base;
        n = d;
        continue;
      }
      if (at_p('(')) {
        Node *call = new_node(N_CALL, l);
        Node head = {0}, *cur = &head;
        Type *ft;
        Param *p;
        bool unproto;
        Node *callee = rvalue(n);
        adv();
        ft = unqual(callee->ty);
        if (ft->k == TY_PTR && unqual(ft->base)->k == TY_FUNC) ft = unqual(ft->base);
        else { error_at(l, "called object is not a function (type %s)", type_str(callee->ty)); ft = func_type(ty_int, NULL, false, false); }
        p = ft->params;
        unproto = !ft->has_proto;
        while (!at_p(')')) {
          Node *a;
          if (tok->k == T_EOF) { error_at(tok->loc, "unterminated argument list"); break; }
          if (cur != &head) { expect_p(','); }
          a = assign_expr();
          if (p && IS_XT(p->ty) && !same_type(p->ty, a->ty)) a = xcast(rvalue(a), p->ty);
          if (is_aggregate(unqual(a->ty))) {
            if (p && !same_type(p->ty, a->ty)) error_at(a->loc, "incompatible argument type");
          } else {
            a = rvalue(a);
            if (p) {
              if (unqual(p->ty)->k == TY_BOOL) a = new_cast(a, ty_bool);
              else a = new_cast(a, p->ty);
            } else {
              Type *at = unqual(a->ty);
              if (at->k == TY_FLOAT) a = new_cast(a, ty_double);
              else if (is_integer(at)) a = new_cast(a, int_promote(at));
              if (!p && ft->has_proto && !ft->variadic) error_at(a->loc, "too many arguments to function call");
            }
          }
          cur = cur->next = a;
          if (p) p = p->next;
        }
        if (p && ft->has_proto) error_at(l, "too few arguments to function call");
        (void)unproto;
        expect_p(')');
        call->lhs = callee;
        call->args = head.next;
        call->fn_ty = ft;
        call->ty = ft->base;
        n = call;
        continue;
      }
      if (at_p('.') || at_p(P_ARROW)) {
        bool arrow = at_p(P_ARROW);
        Node *m;
        Type *st;
        int off = 0;
        Member *mem;
        const char *name;
        adv();
        if (tok->k != T_ID) { error_at(tok->loc, "expected member name"); return n; }
        name = tok_str(tok);
        adv();
        if (arrow) {
          n = rvalue(n);
          if (unqual(n->ty)->k != TY_PTR) { error_at(l, "member reference base type is not a pointer"); return n; }
          { Node *d = new_node(N_DEREF, l); d->lhs = n; d->ty = unqual(n->ty)->base; n = d; }
        }
        st = unqual(n->ty);
        if (!is_aggregate(st)) { error_at(l, "member reference base type '%s' is not a structure or union", type_str(st)); return n; }
        mem = find_member(st, name, &off, NULL);
        if (!mem) { error_at(l, "no member named '%s' in %s", name, type_str(st)); return n; }
        /* anonymous struct paths: wrap intermediate members so offsets accumulate */
        if (off != mem->offset) {
          Member *path = st->members;
          /* descend explicitly to keep types right */
          for (path = st->members; path; path = path->next) {
            if (!path->name && is_aggregate(path->ty)) {
              int o2 = 0;
              if (find_member(path->ty, name, &o2, NULL)) {
                Node *mm = new_node(N_MEMBER, l);
                mm->lhs = n; mm->member = path; mm->ty = path->ty;
                n = mm;
                st = unqual(path->ty);
                mem = find_member(st, name, &o2, NULL);
                /* continue the search inside the anonymous member */
                while (!mem || (mem->name == NULL)) break;
                break;
              }
            }
          }
          /* the recursive search may need more than one level */
          for (;;) {
            Member *q;
            mem = NULL;
            for (q = st->members; q; q = q->next) if (q->name && !strcmp(q->name, name)) { mem = q; break; }
            if (mem) break;
            for (q = st->members; q; q = q->next) {
              if (!q->name && is_aggregate(q->ty) && find_member(q->ty, name, NULL, NULL)) {
                Node *mm = new_node(N_MEMBER, l);
                mm->lhs = n; mm->member = q; mm->ty = q->ty;
                n = mm;
                st = unqual(q->ty);
                break;
              }
            }
            if (!q) break;
          }
        }
        m = new_node(N_MEMBER, l);
        m->lhs = n;
        m->member = mem;
        m->ty = mem->ty;
        n = m;
        continue;
      }
      if (at_p(P_INC)) { adv(); n = new_incdec(n, 1, true, l); continue; }
      if (at_p(P_DEC)) { adv(); n = new_incdec(n, -1, true, l); continue; }
      return n;
    }
  }
}

static Node *compound_literal(Type *ty, Loc loc) {
  Initializer *init;
  Obj *var;
  Node *init_node, *c;
  if (scope_depth == 0 || (cur_fn == NULL)) {
    var = new_anon_gvar(ty, loc);
    var->is_static = true;
    init = parse_initializer(&ty, true);
    var->ty = ty;
    global_init(var, init);
    return new_var_node(var, loc);
  }
  var = new_lvar("", ty, loc);
  init = parse_initializer(&ty, false);
  var->ty = ty;
  init_node = local_init(var, init, loc);
  c = new_node(N_COMMA, loc);
  c->lhs = init_node;
  c->rhs = new_var_node(var, loc);
  c->ty = ty;
  return c;
}

Node *stmt_expr(Loc loc) {
  /* tok is just after '(' and at '{' */
  Node *n = new_node(N_STMTEXPR, loc);
  Node *b = compound_stmt();
  Node *last = NULL, *p;
  n->body = b;
  for (p = b->body; p; p = p->next) last = p;
  if (last && last->k == N_EXPR && last->lhs) {
    last->lhs = rvalue(last->lhs);
    n->ty = last->lhs->ty;
    if (unqual(n->ty)->k == TY_ARRAY) n->ty = pointer_to(unqual(n->ty)->base);
  } else n->ty = ty_void;
  return n;
}

static Node *generic_sel(Loc loc) {
  Node *ctrl, *result = NULL, *dflt = NULL;
  Type *ct;
  expect_p('(');
  ctrl = assign_expr();
  ct = unqual(rvalue(ctrl)->ty);
  if (unqual(ctrl->ty)->k == TY_ARRAY) ct = pointer_to(unqual(ctrl->ty)->base);
  expect_p(',');
  for (;;) {
    if (at_kw("default")) { adv(); expect_p(':'); dflt = assign_expr(); }
    else {
      Type *t = type_name();
      Node *e;
      expect_p(':');
      e = assign_expr();
      if (!result && same_type(unqual(t), ct)) result = e;
    }
    if (!eat_p(',')) break;
  }
  expect_p(')');
  if (!result) result = dflt;
  if (!result) { error_at(loc, "no matching _Generic association"); return new_num(0, ty_int, loc); }
  return result;
}

Node *primary(void) {
  Loc loc = tok->loc;
  Tok *t = tok;
  if (at_p('(')) {
    if (tok->next && tok->next->k == T_PUNCT && tok->next->p == '{') {
      Node *n;
      adv();
      n = stmt_expr(loc);
      expect_p(')');
      return n;
    }
    {
      Node *n;
      adv();
      n = expr();
      expect_p(')');
      return n;
    }
  }
  if (t->k == T_NUM) { adv(); return num_lit(t); }
  if (t->k == T_CHR) { adv(); return char_lit(t); }
  if (t->k == T_STR) return string_lit();
  if (is_kw(t, "_Generic")) { adv(); return generic_sel(loc); }
  if (t->k == T_ID) {
    const char *name = tok_str(t);
    Sym *s;
    if (is_builtin_name(t)) return parse_builtin(t);
    if (is_atomic_builtin(t)) return parse_atomic_builtin(t);
    s = find_sym(name, 0);
    if (!s) {
      if (!strcmp(name, "__func__") || !strcmp(name, "__FUNCTION__") || !strcmp(name, "__PRETTY_FUNCTION__")) {
        const char *fname = cur_fn ? cur_fn->name : "";
        Node *n = new_node(N_STR, loc);
        adv();
        n->str = xstrdup(fname);
        n->slen = (int)strlen(fname) + 1;
        n->ty = array_of(ty_char, n->slen);
        return n;
      }
      if (t->next && is_p(t->next, '(')) {
        /* implicit function declaration (C89 style) */
        Obj *f = xmalloc(sizeof *f);
        adv();
        f->name = name;
        f->ty = func_type(ty_int, NULL, false, false);
        f->is_func = true;
        f->is_extern = true;
        f->gidx = -1;
        f->loc = loc;
        VPUSH(unit.globals, f);
        { Sym *g = push_sym(name, 0); g->var = f; /* declared at file scope in spirit */ }
        warn_at(loc, "implicit declaration of function '%s'", name);
        return new_var_node(f, loc);
      }
      error_at(loc, "undeclared identifier '%s'", name);
      adv();
      return new_num(0, ty_int, loc);
    }
    adv();
    if (s->is_enum_const) return new_num(s->enum_val, s->enum_ty ? s->enum_ty : ty_int, loc);
    if (s->var) return new_var_node(s->var, loc);
    error_at(loc, "'%s' is a type name, not an expression", name);
    return new_num(0, ty_int, loc);
  }
  error_at(loc, "expected expression");
  if (tok->k != T_EOF) adv();
  return new_num(0, ty_int, loc);
}

int64_t const_expr(void) { Node *n = cond_expr(); return const_eval(n); }
