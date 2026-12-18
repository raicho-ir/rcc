/* builtin.c - __builtin_* functions handled by the compiler itself */
#include "parse.h"
#include <math.h>
#include <string.h>

static const struct { const char *name; int id; int nargs; } simple[] = {
  {"__builtin_unreachable", BI_UNREACHABLE, 0}, {"__builtin_trap", BI_TRAP, 0},
  {"__builtin_bswap16", BI_BSWAP16, 1}, {"__builtin_bswap32", BI_BSWAP32, 1}, {"__builtin_bswap64", BI_BSWAP64, 1},
  {"__builtin_clz", BI_CLZ, 1}, {"__builtin_clzl", BI_CLZ, 1}, {"__builtin_clzll", BI_CLZ, 1},
  {"__builtin_ctz", BI_CTZ, 1}, {"__builtin_ctzl", BI_CTZ, 1}, {"__builtin_ctzll", BI_CTZ, 1},
  {"__builtin_popcount", BI_POPCOUNT, 1}, {"__builtin_popcountl", BI_POPCOUNT, 1}, {"__builtin_popcountll", BI_POPCOUNT, 1},
  {"__builtin_ffs", BI_FFS, 1}, {"__builtin_ffsl", BI_FFS, 1}, {"__builtin_ffsll", BI_FFS, 1},
  {"__builtin_fabs", BI_FABS, 1}, {"__builtin_fabsf", BI_FABS, 1}, {"__builtin_sqrt", BI_SQRT, 1}, {"__builtin_sqrtf", BI_SQRT, 1},
  {"__builtin_floor", BI_FLOOR, 1}, {"__builtin_floorf", BI_FLOOR, 1}, {"__builtin_ceil", BI_CEIL, 1}, {"__builtin_ceilf", BI_CEIL, 1},
  {"__builtin_trunc", BI_TRUNC, 1}, {"__builtin_truncf", BI_TRUNC, 1},
  {"__builtin_add_overflow", BI_ADD_OVF, 3}, {"__builtin_sub_overflow", BI_SUB_OVF, 3}, {"__builtin_mul_overflow", BI_MUL_OVF, 3},
  {"__builtin_sadd_overflow", BI_ADD_OVF, 3}, {"__builtin_saddl_overflow", BI_ADD_OVF, 3}, {"__builtin_saddll_overflow", BI_ADD_OVF, 3},
  {"__builtin_uadd_overflow", BI_ADD_OVF, 3}, {"__builtin_uaddl_overflow", BI_ADD_OVF, 3}, {"__builtin_uaddll_overflow", BI_ADD_OVF, 3},
  {"__builtin_ssub_overflow", BI_SUB_OVF, 3}, {"__builtin_ssubl_overflow", BI_SUB_OVF, 3}, {"__builtin_ssubll_overflow", BI_SUB_OVF, 3},
  {"__builtin_usub_overflow", BI_SUB_OVF, 3}, {"__builtin_usubl_overflow", BI_SUB_OVF, 3}, {"__builtin_usubll_overflow", BI_SUB_OVF, 3},
  {"__builtin_smul_overflow", BI_MUL_OVF, 3}, {"__builtin_smull_overflow", BI_MUL_OVF, 3}, {"__builtin_smulll_overflow", BI_MUL_OVF, 3},
  {"__builtin_umul_overflow", BI_MUL_OVF, 3}, {"__builtin_umull_overflow", BI_MUL_OVF, 3}, {"__builtin_umulll_overflow", BI_MUL_OVF, 3},
  {NULL, 0, 0}};

static const char *others[] = {"__builtin_va_start", "__builtin_va_arg", "__builtin_va_end", "__builtin_va_copy", "__builtin_offsetof",
  "__builtin_expect", "__builtin_expect_with_probability", "__builtin_constant_p", "__builtin_types_compatible_p",
  "__builtin_choose_expr", "__builtin_inf", "__builtin_inff", "__builtin_huge_val", "__builtin_huge_valf", "__builtin_nan",
  "__builtin_nanf", "__builtin_prefetch", "__builtin_assume", "__builtin_alloca", "__builtin_assume_aligned", "__builtin_unpredictable",
  "__builtin_object_size", "__builtin_isnan", "__builtin_isinf", "__builtin_va_arg_pack", "__builtin_frame_address", "__builtin_return_address", NULL};

/* __atomic_* and __sync_* builtins */
static const struct { const char *name; int op; bool post; bool sync; } atomics[] = {
  {"__atomic_load_n", AT_LOAD, 0, 0}, {"__atomic_load", AT_LOAD, 0, 0}, {"__atomic_store_n", AT_STORE, 0, 0}, {"__atomic_store", AT_STORE, 0, 0},
  {"__atomic_exchange_n", AT_XCHG, 0, 0}, {"__atomic_exchange", AT_XCHG, 0, 0}, {"__atomic_compare_exchange_n", AT_CAS_BOOL, 0, 0}, {"__atomic_compare_exchange", AT_CAS_BOOL, 0, 0},
  {"__atomic_fetch_add", AT_ADD, 0, 0}, {"__atomic_fetch_sub", AT_SUB, 0, 0}, {"__atomic_fetch_and", AT_AND, 0, 0}, {"__atomic_fetch_or", AT_OR, 0, 0}, {"__atomic_fetch_xor", AT_XOR, 0, 0},
  {"__atomic_add_fetch", AT_ADD, 1, 0}, {"__atomic_sub_fetch", AT_SUB, 1, 0}, {"__atomic_and_fetch", AT_AND, 1, 0}, {"__atomic_or_fetch", AT_OR, 1, 0}, {"__atomic_xor_fetch", AT_XOR, 1, 0},
  {"__atomic_thread_fence", AT_FENCE, 0, 0}, {"__atomic_signal_fence", AT_FENCE, 0, 0}, {"__atomic_test_and_set", AT_TAS, 0, 0}, {"__atomic_clear", AT_CLEAR, 0, 0},
  {"__atomic_always_lock_free", AT_LOCKFREE, 0, 0}, {"__atomic_is_lock_free", AT_LOCKFREE, 0, 0},
  {"__sync_fetch_and_add", AT_ADD, 0, 1}, {"__sync_fetch_and_sub", AT_SUB, 0, 1}, {"__sync_fetch_and_and", AT_AND, 0, 1}, {"__sync_fetch_and_or", AT_OR, 0, 1}, {"__sync_fetch_and_xor", AT_XOR, 0, 1},
  {"__sync_add_and_fetch", AT_ADD, 1, 1}, {"__sync_sub_and_fetch", AT_SUB, 1, 1}, {"__sync_and_and_fetch", AT_AND, 1, 1}, {"__sync_or_and_fetch", AT_OR, 1, 1}, {"__sync_xor_and_fetch", AT_XOR, 1, 1},
  {"__sync_bool_compare_and_swap", AT_CAS_BOOL, 0, 1}, {"__sync_val_compare_and_swap", AT_CAS_VAL, 0, 1}, {"__sync_lock_test_and_set", AT_XCHG, 0, 1},
  {"__sync_lock_release", AT_CLEAR, 0, 1}, {"__sync_synchronize", AT_FENCE, 0, 1}, {NULL, 0, 0, 0}};

static int atomic_index(Tok *t) {
  int i;
  if (t->k != T_ID || t->len < 8 || (memcmp(t->s, "__atomic_", 9) != 0 && memcmp(t->s, "__sync_", 7) != 0)) return -1;
  for (i = 0; atomics[i].name; i++) if (is_kw(t, atomics[i].name)) return i;
  return -1;
}

static Node *parse_atomic(Tok *name_tok, int idx) {
  Loc loc = name_tok->loc;
  Node *n = new_node(N_BUILTIN, loc), *args[8];
  int na = 0, op = atomics[idx].op, k;
  bool sync = atomics[idx].sync;
  Type *vt = ty_int;
  adv();
  expect_p('(');
  while (!at_p(')') && tok->k != T_EOF && na < 8) {
    args[na++] = rvalue(assign_expr());
    if (!eat_p(',')) break;
  }
  expect_p(')');
  n->k = N_BUILTIN; n->builtin = BI_ATOMIC; n->ival = op; n->ival2 = atomics[idx].post;
  if (op == AT_FENCE) { n->ty = ty_void; return n; }
  if (op == AT_LOCKFREE) { n->ty = ty_bool; return n; }
  if (na < 1 || unqual(args[0]->ty)->k != TY_PTR) { error_at(loc, "atomic operation needs a pointer operand"); n->ty = ty_int; return n; }
  vt = unqual(args[0]->ty)->base;
  if (unqual(vt)->k == TY_STRUCT || unqual(vt)->k == TY_UNION || unqual(vt)->size > 8 || unqual(vt)->size == 0) { error_at(loc, "unsupported operand type for an atomic operation"); n->ty = ty_int; return n; }
  /* __atomic_xxx (non _n) variants pass values through pointers: only the _n and sync forms are lowered directly */
  {
    bool via_ptr = (!sync && (!strcmp(atomics[idx].name, "__atomic_load") || !strcmp(atomics[idx].name, "__atomic_store") || !strcmp(atomics[idx].name, "__atomic_exchange") || !strcmp(atomics[idx].name, "__atomic_compare_exchange")));
    n->ival2 |= via_ptr ? 2 : 0;
  }
  n->builtin_ty = vt;
  for (k = 1; k < na; k++) {
    bool is_value = false;
    switch (op) {
      case AT_STORE: case AT_XCHG: case AT_ADD: case AT_SUB: case AT_AND: case AT_OR: case AT_XOR: is_value = k == 1; break;
      case AT_CAS_BOOL: case AT_CAS_VAL: is_value = sync ? k <= 2 : k == 2; break;
      default: break;
    }
    if (n->ival2 & 2) is_value = false;
    if (is_value) args[k] = new_cast(args[k], vt);
  }
  for (k = 0; k < na - 1; k++) args[k]->next = args[k + 1];
  args[na - 1]->next = NULL;
  n->args = args[0];
  n->ival2 |= (long)na << 8;
  switch (op) {
    case AT_STORE: case AT_CLEAR: n->ty = ty_void; break;
    case AT_CAS_BOOL: case AT_TAS: n->ty = ty_bool; break;
    default: n->ty = vt; break;
  }
  if ((n->ival2 & 2) && (op == AT_LOAD || op == AT_STORE || op == AT_XCHG)) n->ty = ty_void;
  return n;
}

bool is_atomic_builtin(Tok *t) { return atomic_index(t) >= 0; }
Node *parse_atomic_builtin(Tok *t) { return parse_atomic(t, atomic_index(t)); }

bool is_builtin_name(Tok *t) {
  int i;
  if (t->k != T_ID || t->len < 9 || memcmp(t->s, "__builtin_", 10) != 0) return false;
  for (i = 0; simple[i].name; i++) if (is_kw(t, simple[i].name)) return true;
  for (i = 0; others[i]; i++) if (is_kw(t, others[i])) return true;
  return false;
}

static Node *mk_builtin(int id, Type *ty, Loc loc) { Node *n = new_node(N_BUILTIN, loc); n->builtin = id; n->ty = ty; return n; }

static int64_t offsetof_desig(Type *ty) {
  /* member-designator: a.b[3].c */
  int64_t off = 0;
  Type *t = unqual(ty);
  bool first = true;
  for (;;) {
    if (first || at_p('.')) {
      const char *name;
      Member *m;
      int o = 0;
      if (!first) adv();
      first = false;
      if (tok->k != T_ID) { error_at(tok->loc, "expected member name"); return 0; }
      name = tok_str(tok);
      adv();
      if (!is_aggregate(t)) { error_at(tok->loc, "offsetof of a non-aggregate"); return 0; }
      m = find_member(t, name, &o, NULL);
      if (!m) { error_at(tok->loc, "no member '%s'", name); return 0; }
      off += o;
      t = unqual(m->ty);
    } else if (at_p('[')) {
      int64_t i;
      adv();
      i = const_expr();
      expect_p(']');
      if (t->k != TY_ARRAY) { error_at(tok->loc, "subscript of a non-array in offsetof"); return off; }
      off += i * unqual(t->base)->size;
      t = unqual(t->base);
    } else break;
  }
  return off;
}

Node *parse_builtin(Tok *name_tok) {
  Loc loc = name_tok->loc;
  const char *name = tok_str(name_tok);
  int i;
  adv();
  if (!strcmp(name, "__builtin_va_start") || !strcmp(name, "__builtin_va_end") || !strcmp(name, "__builtin_va_copy") || !strcmp(name, "__builtin_va_arg")) {
    Node *n, *a;
    expect_p('(');
    a = assign_expr();
    if (!strcmp(name, "__builtin_va_arg")) {
      Type *t;
      expect_p(',');
      t = type_name();
      expect_p(')');
      n = new_node(N_VAARG, loc);
      n->lhs = a; n->ty = t;
      return n;
    }
    if (!strcmp(name, "__builtin_va_copy")) {
      expect_p(',');
      n = new_node(N_VACOPY, loc);
      n->lhs = a; n->rhs = assign_expr();
      n->ty = ty_void;
      expect_p(')');
      return n;
    }
    if (!strcmp(name, "__builtin_va_start")) {
      n = new_node(N_VASTART, loc);
      n->lhs = a;
      if (at_p(',')) { adv(); assign_expr(); }
      if (cur_fn) cur_fn->has_va = true;
      if (!cur_fn || !unqual(cur_fn->ty)->variadic) error_at(loc, "va_start used in a function that is not variadic");
    } else n = new_node(N_VAEND, loc), n->lhs = a;
    n->ty = ty_void;
    expect_p(')');
    return n;
  }
  if (!strcmp(name, "__builtin_offsetof")) {
    Type *t;
    int64_t off;
    expect_p('(');
    t = type_name();
    expect_p(',');
    off = offsetof_desig(t);
    expect_p(')');
    return new_num(off, tgt.long_size == 8 ? ty_ulong : ty_ullong, loc);
  }
  if (!strcmp(name, "__builtin_expect") || !strcmp(name, "__builtin_expect_with_probability") || !strcmp(name, "__builtin_assume_aligned") || !strcmp(name, "__builtin_unpredictable")) {
    Node *e;
    expect_p('(');
    e = assign_expr();
    while (at_p(',')) { adv(); assign_expr(); }
    expect_p(')');
    return rvalue(e);
  }
  if (!strcmp(name, "__builtin_constant_p")) {
    Node *e;
    int saved = nerrors;
    int64_t v = 0;
    bool ok;
    expect_p('(');
    e = assign_expr();
    expect_p(')');
    e = rvalue(e);
    { int before = nerrors; Obj *l = NULL; const char *s = NULL; int sl = 0; quiet_errors++; v = const_eval2(e, &l, &s, &sl); quiet_errors--; ok = nerrors == before && !l && !s; nerrors = saved; }
    (void)v;
    return new_num(ok ? 1 : 0, ty_int, loc);
  }
  if (!strcmp(name, "__builtin_types_compatible_p")) {
    Type *a, *b;
    expect_p('(');
    a = type_name();
    expect_p(',');
    b = type_name();
    expect_p(')');
    return new_num(same_type(unqual(a), unqual(b)) ? 1 : 0, ty_int, loc);
  }
  if (!strcmp(name, "__builtin_choose_expr")) {
    int64_t c;
    Node *a, *b;
    expect_p('(');
    c = const_expr();
    expect_p(',');
    a = assign_expr();
    expect_p(',');
    b = assign_expr();
    expect_p(')');
    return c ? a : b;
  }
  if (!strcmp(name, "__builtin_inf") || !strcmp(name, "__builtin_huge_val") || !strcmp(name, "__builtin_inff") || !strcmp(name, "__builtin_huge_valf")) {
    Node *n = new_node(N_FNUM, loc);
    expect_p('('); expect_p(')');
    n->fval = INFINITY;
    n->ty = (name[strlen(name) - 1] == 'f') ? ty_float : ty_double;
    return n;
  }
  if (!strcmp(name, "__builtin_nan") || !strcmp(name, "__builtin_nanf")) {
    Node *n = new_node(N_FNUM, loc);
    expect_p('('); assign_expr(); expect_p(')');
    n->fval = NAN;
    n->ty = (name[strlen(name) - 1] == 'f') ? ty_float : ty_double;
    return n;
  }
  if (!strcmp(name, "__builtin_prefetch") || !strcmp(name, "__builtin_assume")) {
    expect_p('(');
    while (!at_p(')') && tok->k != T_EOF) { assign_expr(); if (!eat_p(',')) break; }
    expect_p(')');
    return new_num(0, ty_void, loc);
  }
  if (!strcmp(name, "__builtin_object_size")) {
    expect_p('('); assign_expr(); expect_p(','); assign_expr(); expect_p(')');
    return new_num(-1, tgt.long_size == 8 ? ty_ulong : ty_ullong, loc);
  }
  if (!strcmp(name, "__builtin_frame_address") || !strcmp(name, "__builtin_return_address")) {
    /* approximated by the current stack pointer (adequate for stack-limit checks) */
    Node *n = new_node(N_ALLOCA, loc);
    expect_p('('); assign_expr(); expect_p(')');
    n->lhs = new_num(0, tgt.long_size == 8 ? ty_ulong : ty_ullong, loc);
    n->ty = pointer_to(ty_void);
    return n;
  }
  if (!strcmp(name, "__builtin_alloca")) {
    Node *n = new_node(N_ALLOCA, loc);
    expect_p('(');
    n->lhs = new_cast(rvalue(assign_expr()), tgt.long_size == 8 ? ty_ulong : ty_ullong);
    expect_p(')');
    n->ty = pointer_to(ty_void);
    return n;
  }
  if (!strcmp(name, "__builtin_isnan") || !strcmp(name, "__builtin_isinf")) {
    Node *e, *n;
    expect_p('(');
    e = rvalue(assign_expr());
    expect_p(')');
    e = new_cast(e, ty_double);
    if (!strcmp(name, "__builtin_isnan")) { n = new_binary(B_NE, e, e, loc); n->ty = ty_int; return n; }
    { /* |x| == inf */
      Node *a = new_node(N_BUILTIN, loc), *inf = new_node(N_FNUM, loc);
      a->builtin = BI_FABS; a->args = e; a->ty = ty_double;
      inf->fval = INFINITY; inf->ty = ty_double;
      n = new_binary(B_EQ, a, inf, loc);
      n->ty = ty_int;
      return n;
    }
  }
  for (i = 0; simple[i].name; i++) {
    if (!strcmp(name, simple[i].name)) {
      Node *n;
      Node head = {0}, *cur = &head;
      int a;
      expect_p('(');
      for (a = 0; a < simple[i].nargs; a++) {
        Node *e;
        if (a) expect_p(',');
        e = assign_expr();
        if (!(simple[i].id == BI_ADD_OVF || simple[i].id == BI_SUB_OVF || simple[i].id == BI_MUL_OVF) || a < 2) e = rvalue(e); else e = rvalue(e);
        cur = cur->next = e;
      }
      expect_p(')');
      switch (simple[i].id) {
        case BI_UNREACHABLE: case BI_TRAP: n = mk_builtin(simple[i].id, ty_void, loc); break;
        case BI_BSWAP16: n = mk_builtin(BI_BSWAP16, ty_ushort, loc); head.next = new_cast(head.next, ty_ushort); break;
        case BI_BSWAP32: n = mk_builtin(BI_BSWAP32, ty_uint, loc); head.next = new_cast(head.next, ty_uint); break;
        case BI_BSWAP64: n = mk_builtin(BI_BSWAP64, ty_ullong, loc); head.next = new_cast(head.next, ty_ullong); break;
        case BI_CLZ: case BI_CTZ: case BI_POPCOUNT: case BI_FFS: {
          size_t l = strlen(name);
          bool ll = l >= 2 && name[l - 2] == 'l' && name[l - 1] == 'l';
          bool lg = !ll && name[l - 1] == 'l';
          Type *at = ll ? ty_ullong : lg ? (tgt.long_size == 8 ? ty_ulong : ty_uint) : ty_uint;
          if (simple[i].id == BI_FFS) at = ll ? ty_llong : lg ? ty_long : ty_int;
          n = mk_builtin(simple[i].id, ty_int, loc);
          head.next = new_cast(head.next, at);
          break;
        }
        case BI_FABS: case BI_SQRT: case BI_FLOOR: case BI_CEIL: case BI_TRUNC: {
          bool f = name[strlen(name) - 1] == 'f';
          n = mk_builtin(simple[i].id, f ? ty_float : ty_double, loc);
          head.next = new_cast(head.next, n->ty);
          break;
        }
        default: {
          Node *a0 = head.next, *a1 = a0->next, *a2 = a1->next;
          Type *rt;
          n = mk_builtin(simple[i].id, ty_bool, loc);
          if (unqual(a2->ty)->k != TY_PTR) error_at(loc, "last argument of an overflow builtin must be a pointer");
          rt = unqual(a2->ty)->k == TY_PTR ? unqual(a2->ty)->base : ty_int;
          n->fn_ty = rt;
          if (strchr(name, '_') && name[10] != 'a' && name[10] != 's' && name[10] != 'm') {}
          { Type *ct = usual_arith(a0->ty, a1->ty); if (unqual(rt)->size > unqual(ct)->size || (unqual(rt)->size == unqual(ct)->size && unqual(rt)->is_unsigned)) ct = rt; n->ival = unqual(ct)->size; a0 = new_cast(a0, ct); a1 = new_cast(a1, ct); n->lhs = a0; n->rhs = a1; n->args = a2; n->ty = ty_bool; n->body = NULL; }
          return n;
        }
      }
      n->args = head.next;
      return n;
    }
  }
  error_at(loc, "unsupported builtin '%s'", name);
  return new_num(0, ty_int, loc);
}
