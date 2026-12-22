/* type.c - the C type system */
#include "rcc.h"

Target tgt = {"x86_64-linux", OS_LINUX, ARCH_X64, 8, 4, true};

Type *ty_void, *ty_bool, *ty_char, *ty_schar, *ty_uchar, *ty_short, *ty_ushort, *ty_int, *ty_uint, *ty_long,
    *ty_ulong, *ty_llong, *ty_ullong, *ty_float, *ty_double, *ty_ldouble;
static int type_ids;

Type *new_type(int k, int size, int align) {
  Type *t = xmalloc(sizeof *t);
  t->k = k;
  t->size = size;
  t->align = align;
  t->id = ++type_ids;
  return t;
}
static Type *mk(int k, int size, bool u) { Type *t = new_type(k, size, size); t->is_unsigned = u; return t; }

void types_init(void) {
  ty_void = new_type(TY_VOID, 1, 1);
  ty_bool = mk(TY_BOOL, 1, true);
  ty_char = mk(TY_CHAR, 1, !tgt.char_signed);
  ty_schar = mk(TY_CHAR, 1, false);
  ty_uchar = mk(TY_CHAR, 1, true);
  ty_short = mk(TY_SHORT, 2, false);
  ty_ushort = mk(TY_SHORT, 2, true);
  ty_int = mk(TY_INT, 4, false);
  ty_uint = mk(TY_INT, 4, true);
  ty_long = mk(TY_LONG, tgt.long_size, false);
  ty_ulong = mk(TY_LONG, tgt.long_size, true);
  ty_llong = mk(TY_LLONG, 8, false);
  ty_ullong = mk(TY_LLONG, 8, true);
  ty_float = mk(TY_FLOAT, 4, false);
  ty_double = mk(TY_DOUBLE, 8, false);
  /* long double: 16-byte x87 extended (x86-64) or binary128 (AArch64/RISC-V) in memory, evaluated as double;
     plain double on Windows and macOS targets */
  ty_ldouble = mk(TY_LDOUBLE, 8, false);
  ty_ldouble->align = 8;
  if (tgt.os != OS_WINDOWS && tgt.os != OS_MACOS) { ty_ldouble->size = 16; ty_ldouble->align = 16; }
}

Type *unqual(Type *t) { return t->origin ? t->origin : t; }
Type *qualified(Type *t, bool c, bool v, bool r) {
  Type *q;
  if (!c && !v && !r) return t;
  if ((c || !t->is_const) && t->is_const == c && t->is_volatile == v && t->is_restrict == r) return t;
  q = xmalloc(sizeof *q);
  *q = *unqual(t);
  q->origin = unqual(t);
  q->is_const = c || t->is_const;
  q->is_volatile = v || t->is_volatile;
  q->is_restrict = r || t->is_restrict;
  return q;
}

Type *pointer_to(Type *base) {
  Type *t = new_type(TY_PTR, 8, 8);
  t->base = base;
  t->is_unsigned = true;
  return t;
}
Type *array_of(Type *base, int len) {
  Type *t = new_type(TY_ARRAY, len < 0 ? 0 : base->size * len, base->align);
  t->base = base;
  t->len = len;
  return t;
}
Type *func_type(Type *ret, Param *params, bool variadic, bool has_proto) {
  Type *t = new_type(TY_FUNC, 1, 1);
  t->base = ret;
  t->params = params;
  t->variadic = variadic;
  t->has_proto = has_proto;
  return t;
}

bool is_integer(Type *t) { return t->k >= TY_BOOL && t->k <= TY_LLONG ? true : t->k == TY_ENUM; }
bool is_flonum(Type *t) { return t->k == TY_FLOAT || t->k == TY_DOUBLE || t->k == TY_LDOUBLE; }
bool is_numeric(Type *t) { return is_integer(t) || is_flonum(t); }
bool is_ptr(Type *t) { return t->k == TY_PTR || t->k == TY_ARRAY; }
bool is_scalar(Type *t) { return is_numeric(t) || t->k == TY_PTR; }
bool is_aggregate(Type *t) { return t->k == TY_STRUCT || t->k == TY_UNION; }

Type *array_decay(Type *t) {
  if (t->k == TY_ARRAY) return pointer_to(t->base);
  if (t->k == TY_FUNC) return pointer_to(t);
  return t;
}

bool same_type(Type *a, Type *b) {
  Param *pa, *pb;
  a = unqual(a); b = unqual(b);
  if (a == b) return true;
  if (a->k != b->k) return false;
  switch (a->k) {
    case TY_CHAR: case TY_SHORT: case TY_INT: case TY_LONG: case TY_LLONG: return a->is_unsigned == b->is_unsigned;
    case TY_BOOL: case TY_VOID: case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: return true;
    case TY_PTR: return same_type(a->base, b->base);
    case TY_ARRAY: return same_type(a->base, b->base) && (a->len == b->len || a->len < 0 || b->len < 0);
    case TY_FUNC:
      if (!same_type(a->base, b->base) || a->variadic != b->variadic) return false;
      if (!a->has_proto || !b->has_proto) return true;
      for (pa = a->params, pb = b->params; pa && pb; pa = pa->next, pb = pb->next)
        if (!same_type(pa->ty, pb->ty)) return false;
      return !pa && !pb;
    default: return false;
  }
}
bool compatible(Type *a, Type *b) { return same_type(a, b); }

Type *unsigned_of(Type *t) {
  switch (unqual(t)->k) {
    case TY_CHAR: return ty_uchar; case TY_SHORT: return ty_ushort; case TY_INT: return ty_uint;
    case TY_LONG: return ty_ulong; case TY_LLONG: return ty_ullong; default: return t;
  }
}

Type *int_promote(Type *t) {
  t = unqual(t);
  if (t->k == TY_ENUM) return t->is_unsigned ? ty_uint : ty_int;
  if (t->k == TY_BOOL || t->k == TY_CHAR || t->k == TY_SHORT) return ty_int;
  return t;
}

static int rank(Type *t) {
  switch (t->k) { case TY_INT: return 1; case TY_LONG: return 2; case TY_LLONG: return 3; default: return 0; }
}

Type *usual_arith(Type *a, Type *b) {
  a = unqual(a); b = unqual(b);
  if (a->k == TY_LDOUBLE || b->k == TY_LDOUBLE) return ty_ldouble;
  if (a->k == TY_DOUBLE || b->k == TY_DOUBLE) return ty_double;
  if (a->k == TY_FLOAT || b->k == TY_FLOAT) return ty_float;
  a = int_promote(a); b = int_promote(b);
  if (a->size != b->size) return a->size < b->size ? b : a;
  if (rank(a) != rank(b)) {
    Type *hi = rank(a) > rank(b) ? a : b;
    Type *lo = hi == a ? b : a;
    (void)lo;
    /* same size, different rank (long vs long long on LLP64 is 4 vs 8 so not here): pick the higher rank */
    return hi->is_unsigned || a->is_unsigned == b->is_unsigned ? hi : (a->is_unsigned || b->is_unsigned ? unsigned_of(hi) : hi);
  }
  if (b->is_unsigned) return b;
  return a;
}

/* Find a member, descending into anonymous structs/unions. offset_out accumulates the byte offset. */
Member *find_member(Type *t, const char *name, int *offset_out, Member **path_out) {
  Member *m;
  t = unqual(t);
  for (m = t->members; m; m = m->next) {
    if (m->name && !strcmp(m->name, name)) { if (offset_out) *offset_out += m->offset; return m; }
    if (!m->name && is_aggregate(m->ty)) {
      int off = 0;
      Member *r = find_member(m->ty, name, &off, NULL);
      if (r) { if (offset_out) *offset_out += m->offset + off; (void)path_out; return r; }
    }
  }
  return NULL;
}

const char *type_str(Type *t) {
  const char *q = "";
  if (!t) return "?";
  switch (unqual(t)->k) {
    case TY_VOID: return "void";
    case TY_BOOL: return "_Bool";
    case TY_CHAR: return t->is_unsigned ? (t == ty_uchar ? "unsigned char" : "char") : (t == ty_schar ? "signed char" : "char");
    case TY_SHORT: return t->is_unsigned ? "unsigned short" : "short";
    case TY_INT: return t->is_unsigned ? "unsigned int" : "int";
    case TY_LONG: return t->is_unsigned ? "unsigned long" : "long";
    case TY_LLONG: return t->is_unsigned ? "unsigned long long" : "long long";
    case TY_FLOAT: return "float";
    case TY_DOUBLE: return "double";
    case TY_LDOUBLE: return "long double";
    case TY_ENUM: return xfmt("enum %s", unqual(t)->tag ? unqual(t)->tag : "<anon>");
    case TY_PTR: return xfmt("%s *%s", type_str(unqual(t)->base), q);
    case TY_ARRAY: return xfmt("%s[%d]", type_str(unqual(t)->base), unqual(t)->len);
    case TY_FUNC: return xfmt("%s (...)", type_str(unqual(t)->base));
    case TY_STRUCT: return xfmt("struct %s", unqual(t)->tag ? unqual(t)->tag : "<anon>");
    case TY_UNION: return xfmt("union %s", unqual(t)->tag ? unqual(t)->tag : "<anon>");
  }
  return "?";
}
