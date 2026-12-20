/* stmt.c - statements */
#include "parse.h"

static Node *brk_target, *cont_target;
static Vec fn_gotos, fn_labels, fn_addr, fn_cgotos;

/* computed goto: the address of a label is a small integer (id + 1); 'goto *p' dispatches over every address-taken label */
int label_addr_id(const char *name) {
  int i;
  Node *st;
  for (i = 0; i < fn_addr.n; i++) { Node *l = fn_addr.d[i]; if (!strcmp(l->str, name)) return l->id; }
  st = new_node(N_LABEL, tok->loc);
  st->str = xstrdup(name);
  st->id = new_label_id();
  VPUSH(fn_addr, st);
  return st->id;
}
static int addr_id_of(const char *name) {
  int i;
  for (i = 0; i < fn_addr.n; i++) { Node *l = fn_addr.d[i]; if (!strcmp(l->str, name)) return l->id; }
  return -1;
}

static Node *stmt(void);

/* statements that leave scopes holding __attribute__((cleanup)) variables run the handlers first */
static Node *with_cleanups(Node *tail, int base, Loc loc) {
  Node *b, head = {0}, *cur = &head;
  int i;
  if (cl_stack.n <= base) return tail;
  b = new_node(N_BLOCK, loc);
  for (i = cl_stack.n - 1; i >= base; i--) {
    Node *e = new_node(N_EXPR, loc);
    e->lhs = cl_stack.d[i];
    cur = cur->next = e;
  }
  cur->next = tail;
  b->body = head.next;
  return b;
}

static Node *expr_stmt_node(Node *e, Loc loc) { Node *n = new_node(N_EXPR, loc); n->lhs = e; return n; }

static Node *cond_of(Loc loc) {
  Node *c;
  expect_p('(');
  c = rvalue(expr());
  if (is_complex(c->ty)) c = cx_cast(c, ty_bool);
  expect_p(')');
  if (!is_scalar(unqual(c->ty))) error_at(loc, "controlling expression must have scalar type");
  return c;
}

Node *compound_stmt(void) {
  Node *n = new_node(N_BLOCK, tok->loc);
  Node head = {0}, **ap = &head.next;
  int cl_base = cl_stack.n;
  int vla_before = vla_decls;
  int lv_lo = cur_fn ? cur_fn->locals.n : 0;
  expect_p('{');
  enter_scope();
  while (!at_p('}') && tok->k != T_EOF) {
    Node *s;
    Tok *start = tok;
    int cl_before = cl_stack.n;
    if (at_kw("_Static_assert")) {
      Loc l = tok->loc;
      int64_t v;
      adv(); expect_p('('); v = const_expr();
      if (at_p(',')) { adv(); if (tok->k == T_STR) adv(); }
      expect_p(')'); expect_p(';');
      if (!v) error_at(l, "static assertion failed");
      continue;
    }
    if (is_typename(tok) && !(tok->next && is_p(tok->next, ':'))) s = declaration_stmt();
    else s = stmt();
    if (tok == start) { error_at(tok->loc, "unexpected '%.*s'", tok->len, tok->s); adv(); }
    *ap = s;
    while (*ap) ap = &(*ap)->next;
    if (cl_stack.n > cl_before) {
      /* the rest of the block runs inside the cleanup scope */
      Node *cn = new_node(N_CLEANUP, s->loc);
      cn->lhs = cl_stack.d[cl_stack.n - 1];
      *ap = cn;
      ap = &cn->body;
    }
  }
  cl_stack.n = cl_base;
  expect_p('}');
  leave_scope();
  n->body = head.next;
  n->vla_scope = vla_decls != vla_before;
  n->lv_lo = lv_lo; n->lv_hi = cur_fn ? cur_fn->locals.n : 0;
  return n;
}

static Node *find_label_node(const char *name) {
  int i;
  for (i = 0; i < fn_labels.n; i++) { Node *l = fn_labels.d[i]; if (!strcmp(l->str, name)) return l; }
  return NULL;
}

void resolve_gotos(void) {
  int i;
  for (i = 0; i < fn_gotos.n; i++) {
    Node *g = fn_gotos.d[i];
    Node *l = find_label_node(g->str);
    if (!l) error_at(g->loc, "use of undeclared label '%s'", g->str);
    g->target = l;
  }
  for (i = 0; i < fn_cgotos.n; i++) {
    Node *g = fn_cgotos.d[i];
    int k;
    for (k = 0; k < fn_addr.n; k++) {
      Node *st = fn_addr.d[k], *l = find_label_node(st->str);
      if (!l) { error_at(g->loc, "use of undeclared label '%s'", st->str); continue; }
      VPUSH(g->cases, l);
    }
  }
  fn_gotos.n = 0;
  fn_labels.n = 0;
  fn_addr.n = 0;
  fn_cgotos.n = 0;
}

static Node *stmt(void) {
  Loc loc = tok->loc;
  Node *n;
  if (at_kw("__attribute__") || at_kw("__attribute")) {
    skip_attributes(NULL);
    if (at_p(';')) { adv(); return new_node(N_BLOCK, loc); }
    return stmt();
  }
  if (at_kw("return")) {
    adv();
    n = new_node(N_RETURN, loc);
    if (at_p(';')) { adv(); if (cur_fn && unqual(unqual(cur_fn->ty)->base)->k != TY_VOID) warn_at(loc, "non-void function should return a value"); return with_cleanups(n, 0, loc); }
    {
      Node *e = expr();
      Type *rt = cur_fn ? unqual(cur_fn->ty)->base : ty_int;
      expect_p(';');
      if (unqual(rt)->k == TY_VOID) { n->lhs = e; return with_cleanups(n, 0, loc); }
      if (is_complex(rt) && !same_type(unqual(rt), unqual(e->ty))) e = cx_cast(rvalue(e), rt);
      if (is_aggregate(unqual(rt))) {
        if (!same_type(unqual(rt), unqual(e->ty))) error_at(loc, "incompatible return type");
        n->lhs = e;
      } else {
        e = rvalue(e);
        if (unqual(rt)->k == TY_BOOL) n->lhs = new_cast(e, ty_bool);
        else n->lhs = new_cast(e, rt);
      }
      if (cl_stack.n) {
        Obj *tmp = new_lvar("<retval>", rt, loc);
        Node *as = new_node(N_EXPR, loc), *blk;
        as->lhs = new_assign(new_var_node(tmp, loc), n->lhs, loc);
        n->lhs = new_var_node(tmp, loc);
        blk = with_cleanups(n, 0, loc);
        as->next = blk->body;
        blk->body = as;
        return blk;
      }
      return n;
    }
  }
  if (at_kw("if")) {
    adv();
    n = new_node(N_IF, loc);
    n->cond = cond_of(loc);
    n->then = stmt();
    if (eat_kw("else")) n->els = stmt();
    return n;
  }
  if (at_kw("switch")) {
    Node *sv = cur_switch, *sb = brk_target;
    Node *c;
    adv();
    n = new_node(N_SWITCH, loc);
    expect_p('(');
    c = rvalue(expr());
    expect_p(')');
    if (!is_integer(unqual(c->ty))) error_at(loc, "switch quantity is not an integer");
    n->cond = new_cast(c, is_integer(unqual(c->ty)) ? int_promote(c->ty) : ty_int);
    n->ty = n->cond->ty;
    n->cl_base = cl_stack.n;
    cur_switch = n;
    brk_target = n;
    n->then = stmt();
    cur_switch = sv;
    brk_target = sb;
    return n;
  }
  if (at_kw("case")) {
    Node *c = new_node(N_CASE, loc);
    adv();
    c->ival = const_expr();
    c->ival2 = c->ival;
    if (at_p(P_ELLIPSIS)) { adv(); c->ival2 = (long)const_expr(); }
    expect_p(':');
    if (!cur_switch) { error_at(loc, "'case' outside of a switch"); }
    else {
      int i;
      {
        bool range = c->ival2 != c->ival;
        if (cur_switch->ty && unqual(cur_switch->ty)->size == 4) {
          bool u = unqual(cur_switch->ty)->is_unsigned;
          c->ival = u ? (int64_t)(uint32_t)c->ival : (int64_t)(int32_t)c->ival;
          c->ival2 = range ? (u ? (int64_t)(uint32_t)c->ival2 : (int64_t)(int32_t)c->ival2) : c->ival;
        } else if (!range) c->ival2 = c->ival;
      }
      for (i = 0; i < cur_switch->cases.n; i++) { Node *o = cur_switch->cases.d[i]; if (o->ival == c->ival && o->ival2 == c->ival2) error_at(loc, "duplicate case value"); }
      c->id = new_label_id();
      VPUSH(cur_switch->cases, c);
    }
    c->lhs = stmt();
    return c;
  }
  if (at_kw("default")) {
    Node *c = new_node(N_DEFAULT, loc);
    adv();
    expect_p(':');
    if (!cur_switch) error_at(loc, "'default' outside of a switch");
    else { if (cur_switch->default_case) error_at(loc, "multiple default labels"); c->id = new_label_id(); cur_switch->default_case = c; }
    c->lhs = stmt();
    return c;
  }
  if (at_kw("for")) {
    Node *sb = brk_target, *sc = cont_target;
    adv();
    n = new_node(N_FOR, loc);
    expect_p('(');
    enter_scope();
    n->cl_base = cl_stack.n;
    brk_target = cont_target = n;
    if (is_typename(tok)) n->init = declaration_stmt();
    else { if (!at_p(';')) n->init = expr_stmt_node(expr(), loc); expect_p(';'); }
    if (!at_p(';')) { n->cond = rvalue(expr()); }
    expect_p(';');
    if (!at_p(')')) n->inc = expr();
    expect_p(')');
    n->then = stmt();
    leave_scope();
    brk_target = sb; cont_target = sc;
    return n;
  }
  if (at_kw("while")) {
    Node *sb = brk_target, *sc = cont_target;
    adv();
    n = new_node(N_FOR, loc);
    n->cond = cond_of(loc);
    n->cl_base = cl_stack.n;
    brk_target = cont_target = n;
    n->then = stmt();
    brk_target = sb; cont_target = sc;
    return n;
  }
  if (at_kw("do")) {
    Node *sb = brk_target, *sc = cont_target;
    adv();
    n = new_node(N_DO, loc);
    n->cl_base = cl_stack.n;
    brk_target = cont_target = n;
    n->then = stmt();
    brk_target = sb; cont_target = sc;
    if (!eat_kw("while")) error_at(tok->loc, "expected 'while' after do body");
    n->cond = cond_of(loc);
    expect_p(';');
    return n;
  }
  if (at_kw("break")) {
    adv(); expect_p(';');
    n = new_node(N_BREAK, loc);
    if (!brk_target) error_at(loc, "'break' outside of a loop or switch");
    n->target = brk_target;
    return with_cleanups(n, brk_target ? brk_target->cl_base : 0, loc);
  }
  if (at_kw("continue")) {
    adv(); expect_p(';');
    n = new_node(N_CONT, loc);
    if (!cont_target) error_at(loc, "'continue' outside of a loop");
    n->target = cont_target;
    return with_cleanups(n, cont_target ? cont_target->cl_base : 0, loc);
  }
  if (at_kw("goto")) {
    adv();
    n = new_node(N_GOTO, loc);
    if (at_p('*')) {
      adv();
      n->lhs = rvalue(expr());
      expect_p(';');
      VPUSH(fn_cgotos, n);
      return n;
    }
    if (tok->k != T_ID) { error_at(tok->loc, "expected label name"); expect_p(';'); return n; }
    n->str = tok_str(tok);
    adv();
    expect_p(';');
    VPUSH(fn_gotos, n);
    return n;
  }
  if (tok->k == T_ID && !is_keyword_str(tok) && tok->next && is_p(tok->next, ':') && !(tok->next->next && is_p(tok->next->next, ':'))) {
    n = new_node(N_LABEL, loc);
    n->str = tok_str(tok);
    adv(); adv();
    if (find_label_node(n->str)) error_at(loc, "redefinition of label '%s'", n->str);
    n->id = addr_id_of(n->str) >= 0 ? addr_id_of(n->str) : new_label_id();
    VPUSH(fn_labels, n);
    if (at_p('}')) { n->lhs = new_node(N_NOP, loc); return n; }
    n->lhs = stmt();
    return n;
  }
  if (at_p('{')) return compound_stmt();
  if (at_p(';')) { adv(); return new_node(N_NOP, loc); }
  if (at_kw("__asm__") || at_kw("asm") || at_kw("__asm")) {
    /* inline assembly is not supported in C source yet: skip the statement */
    int d = 0;
    adv();
    while (at_kw("volatile") || at_kw("__volatile__") || at_kw("goto") || at_kw("inline")) adv();
    if (!(at_p('(') && tok->next && tok->next->k == T_STR && tok->next->len == 2))
      warn_at(loc, "inline assembly is ignored");
    while (at_kw("volatile") || at_kw("__volatile__") || at_kw("goto") || at_kw("inline")) adv();
    do { if (at_p('(')) d++; else if (at_p(')')) d--; adv(); } while (d > 0 && tok->k != T_EOF);
    expect_p(';');
    return new_node(N_NOP, loc);
  }
  {
    Node *e = expr();
    expect_p(';');
    return expr_stmt_node(e, loc);
  }
}
