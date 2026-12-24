/* decl.c - scopes, declaration specifiers, declarators, aggregates, initializers, top level */
#include "parse.h"
#include <ctype.h>
#include <limits.h>

Tok *tok;
Unit unit;
Obj *cur_fn;
Node *cur_switch;
int scope_depth;

/* ----------------------------------------------------- token helpers */
bool is_p(Tok *t, int p) { return t->k == T_PUNCT && t->p == p; }
bool is_kw(Tok *t, const char *s) { return t->k == T_ID && (int)strlen(s) == t->len && !memcmp(t->s, s, (size_t)t->len); }
bool at_p(int p) { return is_p(tok, p); }
bool at_kw(const char *s) { return is_kw(tok, s); }
bool eat_p(int p) { if (at_p(p)) { adv(); return true; } return false; }
bool eat_kw(const char *s) { if (at_kw(s)) { adv(); return true; } return false; }
Tok *peek(int n) { Tok *t = tok; while (n-- > 0 && t->k != T_EOF) t = t->next; return t; }
static const char *punct_name(int p) {
  static char buf[4];
  switch (p) { case P_ARROW: return "->"; case P_ELLIPSIS: return "..."; default: buf[0] = (char)p; buf[1] = 0; return buf; }
}
void expect_p(int p) {
  if (at_p(p)) { adv(); return; }
  error_at(tok->loc, "expected '%s' before '%.*s'", punct_name(p), tok->k == T_EOF ? 5 : tok->len, tok->k == T_EOF ? "<eof>" : tok->s);
}

static const char *keywords[] = {"auto","break","case","char","const","continue","default","do","double","else","enum","extern",
  "float","for","goto","if","inline","int","long","register","restrict","return","short","signed","sizeof","static","struct",
  "switch","typedef","union","unsigned","void","volatile","while","_Alignas","_Alignof","_Atomic","_Bool","_Complex","_Generic",
  "_Noreturn","_Static_assert","_Thread_local","__attribute__","__asm__","asm","__asm","typeof","__typeof__","__typeof",
  "__extension__","__inline","__inline__","__restrict","__restrict__","__signed__","__const","__volatile__", NULL};
bool is_keyword_str(Tok *t) {
  int i;
  if (t->k != T_ID) return false;
  for (i = 0; keywords[i]; i++) if (is_kw(t, keywords[i])) return true;
  return false;
}

/* -------------------------------------------------------------- scopes */
#define SYMTAB 2048
static Sym *symtab[SYMTAB];
static Vec scope_stack;
static Vec scope_marks;

static unsigned shash(const char *s) { unsigned h = 5381; while (*s) h = h * 33 + (unsigned char)*s++; return h % SYMTAB; }
Sym *find_sym(const char *name, int ns) {
  Sym *s;
  for (s = symtab[shash(name)]; s; s = s->next) if (s->ns == ns && !strcmp(s->name, name)) return s;
  return NULL;
}
Sym *find_sym_cur(const char *name, int ns) {
  Sym *s = find_sym(name, ns);
  return s && s->depth == scope_depth ? s : NULL;
}
Sym *push_sym(const char *name, int ns) {
  Sym *s = xmalloc(sizeof *s);
  unsigned h = shash(name);
  s->name = name; s->ns = ns; s->depth = scope_depth;
  s->next = symtab[h];
  symtab[h] = s;
  VPUSH(scope_stack, s);
  return s;
}
void enter_scope(void) { scope_depth++; VPUSH(scope_marks, (uintptr_t)scope_stack.n); }
void leave_scope(void) {
  int mark = (int)(uintptr_t)scope_marks.d[--scope_marks.n];
  while (scope_stack.n > mark) {
    Sym *s = scope_stack.d[--scope_stack.n], **pp;
    for (pp = &symtab[shash(s->name)]; *pp; pp = &(*pp)->next) if (*pp == s) { *pp = s->next; break; }
  }
  scope_depth--;
}

/* ---------------------------------------------------------- objects */
static int anon_counter;
#define STRTAB 512
static struct StrEnt { struct StrEnt *next; const char *data; int len; Type *ty; Obj *obj; } *strtab[STRTAB];
void decl_reset(void) {
  memset(strtab, 0, sizeof strtab);
  memset(symtab, 0, sizeof symtab);
  scope_stack.n = 0;
  scope_marks.n = 0;
  memset(&unit, 0, sizeof unit);
  cur_fn = NULL; cur_switch = NULL; scope_depth = 0; anon_counter = 0; vla_decls = 0;
}
int new_label_id(void) { return anon_counter++; }

Obj *new_lvar(const char *name, Type *ty, Loc loc) {
  Obj *v = xmalloc(sizeof *v);
  v->name = name; v->ty = ty; v->is_local = true; v->slot = -1; v->gidx = -1; v->loc = loc;
  if (cur_fn) VPUSH(cur_fn->locals, v);
  if (name && name[0]) { Sym *s = push_sym(name, 0); s->var = v; }
  return v;
}

static Obj *new_gvar_obj(const char *name, Type *ty, Loc loc) {
  Obj *v = xmalloc(sizeof *v);
  v->name = name; v->ty = ty; v->gidx = -1; v->slot = -1; v->loc = loc;
  VPUSH(unit.globals, v);
  return v;
}
Obj *new_extern_func(const char *name, Type *fty) {
  Obj *o = new_gvar_obj(name, fty, (Loc){0, 0, 0});
  o->is_func = true; o->is_extern = true;
  return o;
}
Obj *new_extern_data(const char *name) {
  Obj *o = new_gvar_obj(name, array_of(ty_char, 1), (Loc){0, 0, 0});
  o->is_extern = true;
  return o;
}
Obj *new_anon_gvar(Type *ty, Loc loc) {
  Obj *v = new_gvar_obj(xfmt(".L..%d", anon_counter++), ty, loc);
  v->is_static = true; v->is_def = true;
  return v;
}

Obj *new_string_obj(const char *data, int len, Type *ty, Loc loc) {
  unsigned h = 0;
  int i;
  struct StrEnt *e;
  for (i = 0; i < len; i++) h = h * 31 + (unsigned char)data[i];
  h %= STRTAB;
  for (e = strtab[h]; e; e = e->next) if (e->len == len && e->ty->base->size == ty->base->size && !memcmp(e->data, data, (size_t)len)) return e->obj;
  e = xmalloc(sizeof *e);
  e->data = data; e->len = len; e->ty = ty;
  e->obj = new_anon_gvar(ty, loc);
  e->obj->init_data = xmalloc((size_t)len);
  memcpy(e->obj->init_data, data, (size_t)len);
  e->obj->name = xfmt(".LC%d", anon_counter++);
  e->obj->is_static = true;
  e->obj->section = ".rodata";
  e->next = strtab[h];
  strtab[h] = e;
  return e->obj;
}

/* -------------------------------------------------------- attributes */
static void skip_balanced_parens(void) {
  int d = 0;
  if (!at_p('(')) return;
  do {
    if (at_p('(')) d++;
    else if (at_p(')')) d--;
    adv();
  } while (d > 0 && tok->k != T_EOF);
}

void skip_attributes(VarAttr *attr) {
  for (;;) {
    if (at_kw("__attribute__") || at_kw("__attribute")) {
      adv();
      if (!at_p('(')) continue;
      adv();
      if (!at_p('(')) { error_at(tok->loc, "expected '(('"); return; }
      adv();
      while (!at_p(')') && tok->k != T_EOF) {
        if (tok->k == T_ID) {
          const char *n = tok_str(tok);
          size_t l = strlen(n);
          if (l > 4 && n[0] == '_' && n[1] == '_' && n[l - 1] == '_' && n[l - 2] == '_') n = xstrndup(n + 2, l - 4);
          adv();
          if (!strcmp(n, "packed") && attr) attr->packed = true;
          else if (!strcmp(n, "weak") && attr) attr->is_weak = true;
          else if (!strcmp(n, "noreturn") && attr) attr->is_noreturn = true;
          else if ((!strcmp(n, "constructor") || !strcmp(n, "destructor")) && attr) {
            int pr = 65535;
            if (at_p('(')) { adv(); pr = (int)const_expr(); expect_p(')'); }
            if (n[0] == 'c') attr->ctor = pr + 1; else attr->dtor = pr + 1;
            continue;
          } else if (!strcmp(n, "cleanup") && attr) {
            if (at_p('(')) { adv(); if (tok->k == T_ID) { attr->cleanup = tok_str(tok); adv(); } expect_p(')'); }
            continue;
          } else if (!strcmp(n, "alias") && attr) {
            if (at_p('(')) { adv(); if (tok->k == T_STR) { attr->alias = xstrndup(tok->s + 1, (size_t)tok->len - 2); adv(); } expect_p(')'); }
            continue;
          } else if (!strcmp(n, "aligned") && attr) {
            if (at_p('(')) { adv(); attr->align = (int)const_expr(); expect_p(')'); }
            else attr->align = 16;
            continue;
          } else if (!strcmp(n, "visibility") && attr) {
            if (at_p('(')) {
              adv();
              if (tok->k == T_STR) {
                char *s = xstrndup(tok->s + 1, (size_t)tok->len - 2);
                attr->vis = !strcmp(s, "hidden") || !strcmp(s, "internal") ? 1 : !strcmp(s, "protected") ? 2 : 3;
                adv();
              }
              expect_p(')');
            }
            continue;
          } else if (!strcmp(n, "section") && attr) {
            if (at_p('(')) { adv(); if (tok->k == T_STR) { attr->section = xstrndup(tok->s + 1, (size_t)tok->len - 2); adv(); } expect_p(')'); }
            continue;
          }
          if (at_p('(')) skip_balanced_parens();
        } else adv();
        if (at_p(',')) adv();
      }
      expect_p(')');
      expect_p(')');
      continue;
    }
    if (at_kw("__declspec")) { adv(); skip_balanced_parens(); continue; }
    if (at_kw("__extension__")) { adv(); continue; }
    return;
  }
}

/* ------------------------------------------------------- declspec */
enum { SP_VOID = 1 << 0, SP_BOOL = 1 << 2, SP_CHAR = 1 << 4, SP_SHORT = 1 << 6, SP_INT = 1 << 8, SP_LONG = 1 << 10,
       SP_FLOAT = 1 << 12, SP_DOUBLE = 1 << 14, SP_OTHER = 1 << 16, SP_SIGNED = 1 << 17, SP_UNSIGNED = 1 << 18 };

static Type *struct_union_decl(bool is_struct, VarAttr *attr);
static Type *enum_decl(void);

static Type *declspec_impl(VarAttr *attr, bool allow_storage) {
  Type *ty = ty_int;
  int counter = 0;
  bool c = false, v = false, r = false;
  bool seen_type = false, cplx = false;
  int want128 = 0;
  while (is_typename(tok)) {
    if (at_kw("typedef") || at_kw("static") || at_kw("extern") || at_kw("inline") || at_kw("__inline") || at_kw("__inline__") ||
        at_kw("_Thread_local") || at_kw("__thread") || at_kw("_Noreturn") || at_kw("register") || at_kw("auto")) {
      if (!attr || !allow_storage) { error_at(tok->loc, "storage class specifier is not allowed here"); adv(); continue; }
      if (at_kw("typedef")) attr->is_typedef = true;
      else if (at_kw("static")) attr->is_static = true;
      else if (at_kw("extern")) attr->is_extern = true;
      else if (at_kw("inline") || at_kw("__inline") || at_kw("__inline__")) attr->is_inline = true;
      else if (at_kw("_Noreturn")) attr->is_noreturn = true;
      else if (at_kw("register")) attr->is_register = true;
      else if (at_kw("auto")) {}
      else attr->is_tls = true;
      adv();
      continue;
    }
    if (at_kw("const") || at_kw("__const") || at_kw("__const__")) { c = true; adv(); continue; }
    if (at_kw("volatile") || at_kw("__volatile__") || at_kw("__volatile")) { v = true; adv(); continue; }
    if (at_kw("restrict") || at_kw("__restrict") || at_kw("__restrict__")) { r = true; adv(); continue; }
    if (at_kw("_Atomic")) {
      adv();
      if (at_p('(')) { adv(); ty = type_name(); expect_p(')'); counter += SP_OTHER; seen_type = true; }
      continue;
    }
    if (at_kw("__attribute__") || at_kw("__attribute") || at_kw("__extension__") || at_kw("__declspec")) { skip_attributes(attr); continue; }
    if (at_kw("_Alignas")) {
      int a;
      adv();
      expect_p('(');
      if (is_typename(tok)) a = unqual(type_name())->align; else a = (int)const_expr();
      expect_p(')');
      if (attr) attr->align = a;
      continue;
    }
    if (at_kw("__int128") || at_kw("__int128_t") || at_kw("__uint128_t")) {
      want128 = at_kw("__uint128_t") ? 2 : 1;
      adv(); seen_type = true;
      continue;
    }
    if (at_kw("_Complex") || at_kw("__complex__")) { cplx = true; seen_type = true; adv(); continue; }
    if (at_kw("struct") || at_kw("union") || at_kw("enum") || at_kw("typeof") || at_kw("__typeof__") || at_kw("__typeof") ||
        at_kw("__builtin_va_list") || (find_sym(tok_str(tok), 0) && find_sym(tok_str(tok), 0)->tydef)) {
      if (counter) break;
      if (at_kw("struct")) { adv(); ty = struct_union_decl(true, attr); }
      else if (at_kw("union")) { adv(); ty = struct_union_decl(false, attr); }
      else if (at_kw("enum")) { adv(); ty = enum_decl(); }
      else if (at_kw("__builtin_va_list")) {
        adv();
        {
          Sym *s = find_sym("__builtin_va_list_t", 0);
          ty = s && s->tydef ? s->tydef : pointer_to(ty_void);
        }
      } else if (at_kw("typeof") || at_kw("__typeof__") || at_kw("__typeof")) {
        adv();
        expect_p('(');
        if (is_typename(tok)) ty = type_name();
        else { Node *e = expr(); ty = e->ty; }
        expect_p(')');
      } else { ty = find_sym(tok_str(tok), 0)->tydef; adv(); }
      counter += SP_OTHER;
      seen_type = true;
      continue;
    }
    /* primitive type keywords */
    if (at_kw("void")) counter += SP_VOID;
    else if (at_kw("_Bool")) counter += SP_BOOL;
    else if (at_kw("char")) counter += SP_CHAR;
    else if (at_kw("short")) counter += SP_SHORT;
    else if (at_kw("int")) counter += SP_INT;
    else if (at_kw("long")) counter += SP_LONG;
    else if (at_kw("float")) counter += SP_FLOAT;
    else if (at_kw("double")) counter += SP_DOUBLE;
    else if (at_kw("signed") || at_kw("__signed__") || at_kw("__signed")) counter |= SP_SIGNED;
    else if (at_kw("unsigned")) counter |= SP_UNSIGNED;
    else { break; }
    seen_type = true;
    switch (counter) {
      case SP_VOID: ty = ty_void; break;
      case SP_BOOL: ty = ty_bool; break;
      case SP_CHAR: ty = ty_char; break;
      case SP_SIGNED + SP_CHAR: ty = ty_schar; break;
      case SP_UNSIGNED + SP_CHAR: ty = ty_uchar; break;
      case SP_SHORT: case SP_SHORT + SP_INT: case SP_SIGNED + SP_SHORT: case SP_SIGNED + SP_SHORT + SP_INT: ty = ty_short; break;
      case SP_UNSIGNED + SP_SHORT: case SP_UNSIGNED + SP_SHORT + SP_INT: ty = ty_ushort; break;
      case SP_INT: case SP_SIGNED: case SP_SIGNED + SP_INT: ty = ty_int; break;
      case SP_UNSIGNED: case SP_UNSIGNED + SP_INT: ty = ty_uint; break;
      case SP_LONG: case SP_LONG + SP_INT: case SP_SIGNED + SP_LONG: case SP_SIGNED + SP_LONG + SP_INT: ty = ty_long; break;
      case SP_UNSIGNED + SP_LONG: case SP_UNSIGNED + SP_LONG + SP_INT: ty = ty_ulong; break;
      case SP_LONG + SP_LONG: case SP_LONG + SP_LONG + SP_INT: case SP_SIGNED + SP_LONG + SP_LONG:
      case SP_SIGNED + SP_LONG + SP_LONG + SP_INT: ty = ty_llong; break;
      case SP_UNSIGNED + SP_LONG + SP_LONG: case SP_UNSIGNED + SP_LONG + SP_LONG + SP_INT: ty = ty_ullong; break;
      case SP_FLOAT: ty = ty_float; break;
      case SP_DOUBLE: ty = ty_double; break;
      case SP_LONG + SP_DOUBLE: ty = ty_ldouble; break;
      default: error_at(tok->loc, "invalid combination of type specifiers"); counter = SP_INT; ty = ty_int; break;
    }
    adv();
  }
  (void)seen_type;
  if (want128) ty = int128_type(want128 == 2 || (counter & SP_UNSIGNED));
  if (cplx) ty = complex_of(counter ? ty : ty_double);
  if (c || v || r) ty = qualified(ty, c, v, r);
  return ty;
}
Type *declspec(VarAttr *attr) { return declspec_impl(attr, true); }

/* ------------------------------------------------------ declarators */
static Type *type_suffix(Type *ty);

static int param_ctx;
static bool vla_pending(Type *t) {
  for (t = unqual(t); t->k == TY_ARRAY; t = unqual(t->base)) if (t->vla_len && t->len != -2) return true;
  return false;
}
static Type *knr_fty;
static Type *func_params(Type *ret) {
  Param head = {0}, *cur = &head;
  bool variadic = false, has_proto = true;
  /* tok is after '(' */
  if (at_kw("void") && is_p(tok->next, ')')) { adv(); adv(); return func_type(ret, NULL, false, true); }
  if (at_p(')')) { adv(); return func_type(ret, NULL, false, false); }
  if (tok->k == T_ID && !is_typename(tok) && tok->next && (is_p(tok->next, ',') || is_p(tok->next, ')'))) {
    /* K&R identifier list: the types follow the declarator */
    for (;;) {
      Param *p;
      if (tok->k != T_ID) { error_at(tok->loc, "expected parameter name"); break; }
      p = xmalloc(sizeof *p);
      p->ty = ty_int; p->name = tok_str(tok);
      adv();
      cur = cur->next = p;
      if (at_p(',')) { adv(); continue; }
      break;
    }
    expect_p(')');
    knr_fty = func_type(ret, head.next, false, false);
    return knr_fty;
  }
  while (!at_p(')')) {
    Type *t;
    Param *p;
    VarAttr a = {0};
    const char *name = NULL;
    Loc nl = tok->loc;
    if (tok->k == T_EOF) { error_at(tok->loc, "unterminated parameter list"); break; }
    if (cur != &head) expect_p(',');
    if (at_p(P_ELLIPSIS)) { adv(); variadic = true; break; }
    t = declspec_impl(&a, true);
    param_ctx++;
    t = declarator(t, &name, &nl);
    param_ctx--;
    if (unqual(t)->k == TY_ARRAY) t = pointer_to(unqual(t)->base);
    else if (unqual(t)->k == TY_FUNC) t = pointer_to(t);
    p = xmalloc(sizeof *p);
    p->ty = t; p->name = name;
    cur = cur->next = p;
  }
  expect_p(')');
  return func_type(ret, head.next, variadic, has_proto);
}

static Type *array_dims(Type *ty) {
  /* tok is after '[' */
  int len = -1;
  Node *vla = NULL;
  while (at_kw("static") || at_kw("const") || at_kw("restrict") || at_kw("volatile") || at_kw("__restrict")) adv();
  if (at_p(']')) { adv(); ty = type_suffix(ty); return array_of(ty, -1); }
  if (at_p('*') && is_p(tok->next, ']')) { adv(); adv(); ty = type_suffix(ty); return array_of(ty, -1); }
  {
    int psave = nerrors;
    Node *e;
    Tok *bound_start = tok;
    if (param_ctx) quiet_errors++;
    e = cond_expr();
    if (param_ctx) {
      quiet_errors--;
      if (nerrors != psave) {
        /* the bound refers to another parameter: bind it when the function body starts */
        Type *t;
        nerrors = psave;
        expect_p(']');
        ty = type_suffix(ty);
        t = array_of(ty, 0);
        t->vla_tokens = bound_start;
        t->vla_len = new_num(0, size_t_ty(), bound_start->loc);
        return t;
      }
    }
    expect_p(']');
    {
      int saved = nerrors;
      int64_t v = 0;
      /* fold; a non-constant bound makes this a VLA */
      Node *x = e;
      bool ok = true;
      switch (x->k) {
        case N_NUM: v = x->ival; break;
        default: {
          /* try to evaluate quietly */
          FILE *devnull = NULL;
          (void)devnull;
          { int before = nerrors; quiet_errors++; v = const_eval(x); quiet_errors--; if (nerrors != before) { nerrors = saved; ok = false; } }
        }
      }
      if (!ok) { vla = e; v = 0; }
      len = (int)v;
    }
  }
  ty = type_suffix(ty);
  if (vla) {
    Type *t = array_of(ty, 0);
    t->vla_len = vla;
    return t;
  }
  if (len < 0) error_at(tok->loc, "array size is negative");
  if (unqual(ty)->size == 0 && !(unqual(ty)->k == TY_ARRAY) && unqual(ty)->k != TY_VOID && !(is_aggregate(unqual(ty)) && !unqual(ty)->complete))
    error_at(tok->loc, "array of incomplete or zero-sized elements");
  if (unqual(ty)->k == TY_VOID) error_at(tok->loc, "array of void");
  if (is_aggregate(unqual(ty)) && !unqual(ty)->complete) error_at(tok->loc, "array of incomplete struct type");
  return array_of(ty, len);
}

static Type *type_suffix(Type *ty) {
  if (at_p('(')) { adv(); return func_params(ty); }
  if (at_p('[')) { adv(); return array_dims(ty); }
  return ty;
}

static VarAttr pend_attr;
static void skip_decl_attrs(void) { VarAttr a = {0}; skip_attributes(&a); if (a.is_weak) pend_attr.is_weak = true; if (a.section) pend_attr.section = a.section; if (a.vis) pend_attr.vis = a.vis; if (a.align > pend_attr.align) pend_attr.align = a.align; if (a.packed) pend_attr.packed = true; if (a.ctor) pend_attr.ctor = a.ctor; if (a.dtor) pend_attr.dtor = a.dtor; if (a.alias) pend_attr.alias = a.alias; if (a.cleanup) pend_attr.cleanup = a.cleanup; }

static void pointer_quals(bool *c, bool *v, bool *r) {
  for (;;) {
    if (at_kw("const") || at_kw("__const")) { *c = true; adv(); }
    else if (at_kw("volatile") || at_kw("__volatile__")) { *v = true; adv(); }
    else if (at_kw("restrict") || at_kw("__restrict") || at_kw("__restrict__")) { *r = true; adv(); }
    else if (at_kw("_Atomic")) adv();
    else if (at_kw("__attribute__") || at_kw("__extension__") || at_kw("__declspec")) skip_decl_attrs();
    else return;
  }
}

Type *declarator(Type *ty, const char **name, Loc *nloc) {
  while (at_p('*')) {
    bool c = false, v = false, r = false;
    adv();
    ty = pointer_to(ty);
    pointer_quals(&c, &v, &r);
    ty = qualified(ty, c, v, r);
  }
  skip_decl_attrs();
  if (at_p('(') && !(is_typename(tok->next) && !is_keyword_str(tok->next) ? false : false) &&
      !(is_p(tok->next, ')') ) && !is_typename(tok->next) && !is_p(tok->next, P_ELLIPSIS)) {
    Tok *start = tok->next, *end;
    int d = 0;
    /* skip the nested declarator to find the suffix */
    do {
      if (at_p('(')) d++;
      else if (at_p(')')) d--;
      adv();
    } while (d > 0 && tok->k != T_EOF);
    end = tok;
    ty = type_suffix(ty);
    {
      Tok *after = tok;
      tok = start;
      ty = declarator(ty, name, nloc);
      expect_p(')');
      (void)end;
      tok = after;
    }
    return ty;
  }
  if (tok->k == T_ID && !is_keyword_str(tok)) {
    if (name) { *name = tok_str(tok); if (nloc) *nloc = tok->loc; }
    adv();
  } else if (tok->k == T_ID && is_typename(tok) == false && name && !is_keyword_str(tok)) { }
  skip_decl_attrs();
  return type_suffix(ty);
}

Type *abstract_declarator(Type *base) {
  const char *nm = NULL;
  return declarator(base, &nm, NULL);
}

/* ---------------------------------------------------- struct / union */
static int align_to(int n, int a) { return a > 1 ? (n + a - 1) / a * a : n; }

static void layout_struct(Type *t, bool is_struct) {
  Member *m;
  long bits = 0;      /* current bit position (struct) */
  int align = 1;
  long max_end = 0;
  for (m = t->members; m; m = m->next) {
    int mal = m->ty->align;
    int msz = unqual(m->ty)->size;
    if (t->packed) mal = 1;
    else if (t->pack && mal > t->pack) mal = t->pack;
    if (m->ty && unqual(m->ty)->k == TY_ARRAY && unqual(m->ty)->len < 0) { /* flexible array member */
      long off = align_to((int)((bits + 7) / 8), mal);
      m->offset = (int)off;
      t->flexible = true;
      bits = (off) * 8;
      if (mal > align) align = mal;
      continue;
    }
    if (m->bit_width) {
      int unit = msz * 8;
      if (m->bit_width == 0 || !is_struct) {
        m->offset = 0; m->bit_off = 0;
        if (msz > 0 && (long)m->bit_width > max_end * 8) max_end = (m->bit_width + 7) / 8;
        if (mal > align) align = mal;
        continue;
      }
      if (t->packed) {
        long start = bits / 8;
        m->offset = (int)start;
        m->bit_off = (int)(bits - start * 8);
        /* make sure the unit fits */
        while (m->bit_off + m->bit_width > unit) { m->offset++; m->bit_off -= 8; if (m->bit_off < 0) m->bit_off = 0; }
        bits += m->bit_width;
      } else {
        long unit_start = bits / unit * unit;
        if (bits + m->bit_width > unit_start + unit) unit_start += unit;
        m->offset = (int)(unit_start / 8);
        m->bit_off = (int)(bits - unit_start);
        if (bits < unit_start) { m->bit_off = 0; bits = unit_start; }
        bits += m->bit_width;
        if (mal > align) align = mal;
      }
      continue;
    }
    if (!m->ty) continue;
    if (is_struct) {
      long off = align_to((int)((bits + 7) / 8), mal);
      m->offset = (int)off;
      bits = (off + msz) * 8;
    } else {
      m->offset = 0;
      if (msz > max_end) max_end = msz;
    }
    if (mal > align) align = mal;
  }
  if (t->user_align > align) align = t->user_align;
  {
    long size = is_struct ? (bits + 7) / 8 : max_end;
    /* bit-field only unions */
    if (!is_struct) { for (m = t->members; m; m = m->next) if (m->bit_width && (m->bit_width + 7) / 8 > size) size = (m->bit_width + 7) / 8; }
    t->align = align;
    t->size = align_to((int)size, align);
  }
  t->complete = true;
}

static Member *struct_members(Type *t, bool is_struct, VarAttr *tattr) {
  Member head = {0}, *cur = &head;
  (void)tattr;
  while (!at_p('}')) {
    VarAttr a = {0};
    Type *base;
    bool first = true;
    if (tok->k == T_EOF) { error_at(tok->loc, "unterminated struct/union"); break; }
    if (at_kw("_Static_assert")) {
      int64_t v;
      adv(); expect_p('('); v = const_expr();
      if (at_p(',')) { adv(); if (tok->k == T_STR) adv(); }
      expect_p(')'); expect_p(';');
      if (!v) error_at(tok->loc, "static assertion failed");
      continue;
    }
    base = declspec_impl(&a, false);
    if (a.packed) t->packed = true;
    if (at_p(';') && is_aggregate(unqual(base)) && !unqual(base)->tag) {
      Member *m = xmalloc(sizeof *m);
      m->ty = base; m->loc = tok->loc;
      cur = cur->next = m;
      adv();
      continue;
    }
    while (!at_p(';')) {
      Member *m = xmalloc(sizeof *m);
      const char *name = NULL;
      Loc nl = tok->loc;
      if (tok->k == T_EOF) break;
      if (!first) expect_p(',');
      first = false;
      memset(&pend_attr, 0, sizeof pend_attr);
      if (at_p(':')) { m->ty = base; }
      else m->ty = declarator(base, &name, &nl);
      m->name = name;
      m->loc = nl;
      if (at_p(':')) {
        adv();
        m->bit_width = (int)const_expr();
        if (m->bit_width == 0) { m->bit_width = -1; }
        if (!is_integer(unqual(m->ty))) error_at(nl, "bit-field has non-integer type");
        if (m->bit_width > unqual(m->ty)->size * 8) { error_at(nl, "width of bit-field exceeds its type"); m->bit_width = 1; }
      }
      skip_decl_attrs();
      if (pend_attr.align > a.align) a.align = pend_attr.align;
      if (a.packed || pend_attr.packed) t->packed = true;
      if (a.align && a.align > m->ty->align) { Type *c = xmalloc(sizeof *c); *c = *m->ty; c->align = a.align; m->ty = c; }
      if (unqual(m->ty)->k == TY_FUNC) error_at(nl, "field '%s' declared as a function", name ? name : "");
      if (is_aggregate(unqual(m->ty)) && !unqual(m->ty)->complete) error_at(nl, "field has incomplete type");
      cur = cur->next = m;
    }
    expect_p(';');
  }
  /* zero-width bit-fields only force alignment: encode as bit_width 0 with unit marker */
  {
    Member *m;
    for (m = head.next; m; m = m->next) if (m->bit_width < 0) m->bit_width = 0;
  }
  (void)is_struct;
  return head.next;
}

static Type *struct_union_decl(bool is_struct, VarAttr *outer) {
  VarAttr attr = {0};
  const char *tag = NULL;
  Type *ty;
  Sym *s;
  Loc loc = tok->loc;
  skip_attributes(&attr);
  if (tok->k == T_ID && !is_keyword_str(tok)) { tag = tok_str(tok); adv(); }
  skip_attributes(&attr);
  if (!at_p('{')) {
    if (!tag) { error_at(loc, "expected struct/union tag or body"); return ty_int; }
    s = find_sym(tag, 1);
    if (s && s->tag_ty) return s->tag_ty;
    ty = new_type(is_struct ? TY_STRUCT : TY_UNION, 0, 1);
    ty->tag = tag;
    ty->len = -1;
    s = push_sym(tag, 1);
    s->tag_ty = ty;
    return ty;
  }
  adv();
  if (tag) {
    s = find_sym_cur(tag, 1);
    if (s && s->tag_ty && !s->tag_ty->complete && s->tag_ty->k == (is_struct ? TY_STRUCT : TY_UNION)) ty = s->tag_ty;
    else {
      ty = new_type(is_struct ? TY_STRUCT : TY_UNION, 0, 1);
      ty->tag = tag;
      s = push_sym(tag, 1);
      s->tag_ty = ty;
    }
  } else { ty = new_type(is_struct ? TY_STRUCT : TY_UNION, 0, 1); }
  if (attr.packed) ty->packed = true;
  ty->pack = tok->pack;
  ty->members = struct_members(ty, is_struct, &attr);
  expect_p('}');
  {
    VarAttr post = {0};
    skip_attributes(&post);
    if (post.packed) ty->packed = true;
    if (post.align) ty->user_align = post.align;
    if (attr.align) ty->user_align = attr.align;
  }
  layout_struct(ty, is_struct);
  (void)outer;
  return ty;
}

static Type *enum_decl(void) {
  Type *ty = new_type(TY_ENUM, 4, 4);
  const char *tag = NULL;
  int64_t val = 0;
  Sym *s;
  VarAttr a = {0};
  skip_attributes(&a);
  if (tok->k == T_ID && !is_keyword_str(tok)) { tag = tok_str(tok); adv(); }
  if (tag && !at_p('{')) {
    s = find_sym(tag, 1);
    if (s && s->tag_ty) return s->tag_ty;
    ty->tag = tag;
    s = push_sym(tag, 1);
    s->tag_ty = ty;
    return ty;
  }
  expect_p('{');
  ty->tag = tag;
  ty->complete = true;
  if (tag) {
    s = find_sym_cur(tag, 1);
    if (s && s->tag_ty && s->tag_ty->k == TY_ENUM) ty = s->tag_ty; else { s = push_sym(tag, 1); s->tag_ty = ty; }
  }
  while (!at_p('}')) {
    const char *name;
    Sym *e;
    Loc l = tok->loc;
    if (tok->k != T_ID) { error_at(tok->loc, "expected enumerator name"); break; }
    name = tok_str(tok);
    adv();
    if (at_p('=')) { adv(); val = const_expr(); }
    e = push_sym(name, 0);
    e->is_enum_const = true;
    e->enum_val = val;
    e->enum_ty = ty_int;
    if (val > INT_MAX || val < INT_MIN) e->enum_ty = ty_long->size == 8 ? ty_long : ty_llong;
    (void)l;
    val++;
    if (!at_p('}')) { if (!eat_p(',')) { error_at(tok->loc, "expected ',' or '}' in enum"); break; } }
  }
  expect_p('}');
  skip_decl_attrs();
  return ty;
}

/* --------------------------------------------------------- initializers */
static Initializer *new_init(Type *ty, bool flex) {
  Initializer *in = xmalloc(sizeof *in);
  Type *t = unqual(ty);
  in->ty = ty;
  if (t->k == TY_ARRAY) {
    int i;
    if (flex && t->len < 0) { in->flex = true; return in; }
    in->nchildren = t->len < 0 ? 0 : t->len;
    in->children = xmalloc((size_t)(in->nchildren + 1) * sizeof(Initializer *));
    for (i = 0; i < in->nchildren; i++) in->children[i] = new_init(t->base, false);
    return in;
  }
  if (is_aggregate(t)) {
    Member *m;
    int n = 0, i = 0;
    for (m = t->members; m; m = m->next) n++;
    in->nchildren = n;
    in->children = xmalloc((size_t)(n + 1) * sizeof(Initializer *));
    for (m = t->members; m; m = m->next, i++) {
      if (flex && !m->next && unqual(m->ty)->k == TY_ARRAY && unqual(m->ty)->len < 0) { in->children[i] = xmalloc(sizeof(Initializer)); in->children[i]->ty = m->ty; in->children[i]->flex = true; }
      else in->children[i] = new_init(m->ty, false);
    }
    return in;
  }
  return in;
}

static bool consume_end(void) {
  if (at_p('}')) { adv(); return true; }
  if (at_p(',') && is_p(tok->next, '}')) { adv(); adv(); return true; }
  return false;
}
static bool is_end(void) { return at_p('}') || (at_p(',') && is_p(tok->next, '}')); }

static void skip_excess(void) {
  if (at_p('{')) { int d = 0; do { if (at_p('{')) d++; else if (at_p('}')) d--; adv(); } while (d > 0 && tok->k != T_EOF); return; }
  assign_expr();
}

static void init2(Initializer *in);
static void designation(Initializer *in);
static void array_init2(Initializer *in, int i, bool first);
static void struct_init2(Initializer *in, Member *mem, int midx, bool first);

static void grow_array(Initializer *in, int n) {
  if (in->nchildren >= n) return;
  {
    Type *t = unqual(in->ty);
    Initializer **nc = xmalloc((size_t)(n + 1) * sizeof(Initializer *));
    int i;
    for (i = 0; i < in->nchildren; i++) nc[i] = in->children[i];
    for (; i < n; i++) nc[i] = new_init(t->base, false);
    in->children = nc;
    in->nchildren = n;
  }
}

static int count_array_elements(Type *ty) {
  Initializer *dummy = new_init(unqual(ty)->base, true);
  Tok *save = tok;
  int saved_err = nerrors, i = 0, max = 0;
  bool first = true;
  while (!consume_end()) {
    if (!first) expect_p(',');
    first = false;
    if (at_p('[')) {
      adv();
      i = (int)const_expr();
      if (at_p(P_ELLIPSIS)) { adv(); i = (int)const_expr(); }
      expect_p(']');
      designation(dummy);
    } else init2(dummy);
    i++;
    if (i > max) max = i;
  }
  tok = save;
  nerrors = saved_err;
  return max;
}

static void string_init(Initializer *in, Node *s) {
  Type *at = unqual(in->ty);
  int esz = (int)unqual(unqual(s->ty)->base)->size, n = s->slen / esz, i;
  if (in->flex || at->len < 0) {
    Type *nt = array_of(at->base, n);
    in->ty = nt;
    in->flex = false;
    in->nchildren = n;
    in->children = xmalloc((size_t)(n + 1) * sizeof(Initializer *));
    for (i = 0; i < n; i++) in->children[i] = new_init(at->base, false);
    at = nt;
  }
  {
    int len = at->len < n ? at->len : n;
    if (at->len < n - 1) warn_at(s->loc, "initializer-string for array is too long");
    for (i = 0; i < len; i++) {
      int64_t v = 0;
      int b;
      for (b = 0; b < esz; b++) v |= (int64_t)(uint8_t)s->str[i * esz + b] << (8 * b);
      in->children[i]->expr = new_num(esz == 1 ? (int64_t)(signed char)v * 0 + v : v, at->base, s->loc);
      if (esz == 1 && !unqual(at->base)->is_unsigned) in->children[i]->expr->ival = (int8_t)v;
    }
  }
}

static void array_init1(Initializer *in) {
  int i;
  expect_p('{');
  if (in->flex) {
    int len = count_array_elements(in->ty);
    Initializer *n = new_init(array_of(unqual(in->ty)->base, len), false);
    *in = *n;
  }
  for (i = 0; !consume_end(); i++) {
    if (i > 0) expect_p(',');
    if (is_end()) { adv(); if (at_p('}')) adv(); break; }
    if (at_p('[')) {
      int begin, end, j;
      Tok *after = NULL;
      adv();
      begin = (int)const_expr();
      end = begin;
      if (at_p(P_ELLIPSIS)) { adv(); end = (int)const_expr(); }
      expect_p(']');
      if (end >= in->nchildren && unqual(in->ty)->len < 0) grow_array(in, end + 1);
      if (begin < 0 || end >= in->nchildren) { error_at(tok->loc, "array designator index out of range"); skip_excess(); continue; }
      {
        Tok *start = tok;
        for (j = begin; j <= end; j++) { tok = start; designation(in->children[j]); after = tok; }
        tok = after ? after : tok;
      }
      i = end;
      continue;
    }
    if (i < in->nchildren) init2(in->children[i]);
    else skip_excess();
  }
}
static void array_init2(Initializer *in, int i, bool first) {
  if (in->flex) {
    int len = count_array_elements(in->ty);
    Initializer *n = new_init(array_of(unqual(in->ty)->base, len), false);
    *in = *n;
  }
  for (; i < in->nchildren && !is_end(); i++) {
    Tok *start = tok;
    if (!first) expect_p(',');
    first = false;
    if (at_p('[') || at_p('.')) { tok = start; return; }
    init2(in->children[i]);
  }
}

static Member *struct_designator(Type *ty, int *idx) {
  Member *m;
  int i = 0;
  const char *name;
  Tok *start = tok;
  adv();
  if (tok->k != T_ID) { error_at(tok->loc, "expected member name in designator"); return NULL; }
  name = tok_str(tok);
  for (m = unqual(ty)->members; m; m = m->next, i++) {
    if (m->name && !strcmp(m->name, name)) { adv(); *idx = i; return m; }
    if (!m->name && is_aggregate(m->ty) && find_member(m->ty, name, NULL, NULL)) { tok = start; *idx = i; return m; }
  }
  error_at(tok->loc, "no member named '%s' in %s", name, type_str(ty));
  adv();
  return NULL;
}

static void struct_init1(Initializer *in) {
  Member *m = unqual(in->ty)->members;
  int i = 0;
  expect_p('{');
  while (!consume_end()) {
    if (m != unqual(in->ty)->members || i > 0) { expect_p(','); }
    if (is_end()) { adv(); if (at_p('}')) adv(); break; }
    if (at_p('.')) {
      int idx;
      Member *mem = struct_designator(in->ty, &idx);
      if (!mem) { skip_excess(); continue; }
      designation(in->children[idx]);
      m = mem->next;
      i = idx + 1;
      continue;
    }
    if (m) {
      if (m->bit_width == 0 && m->name == NULL && !is_aggregate(m->ty)) { m = m->next; i++; if (!m) { skip_excess(); continue; } }
      init2(in->children[i]);
      m = m->next; i++;
    } else skip_excess();
  }
}

static void struct_init2(Initializer *in, Member *mem, int midx, bool first) {
  Member *m;
  int i = midx;
  for (m = mem; m && !is_end(); m = m->next, i++) {
    Tok *start = tok;
    if (!first) expect_p(',');
    first = false;
    if (at_p('[') || at_p('.')) { tok = start; return; }
    if (m->bit_width == 0 && !m->name && !is_aggregate(m->ty)) continue;
    init2(in->children[i]);
  }
}

static void union_init(Initializer *in) {
  Type *t = unqual(in->ty);
  if (at_p('{') && is_p(tok->next, '.')) {
    int idx;
    Member *mem;
    adv();
    mem = struct_designator(in->ty, &idx);
    if (mem) { in->mem = mem; designation(in->children[idx]); }
    if (at_p(',')) adv();
    expect_p('}');
    return;
  }
  if (at_p('{')) {
    adv();
    if (t->members) { in->mem = t->members; init2(in->children[0]); }
    if (at_p(',')) adv();
    expect_p('}');
    return;
  }
  if (t->members) { in->mem = t->members; init2(in->children[0]); }
}

static void designation(Initializer *in) {
  Type *t = unqual(in->ty);
  if (at_p('[')) {
    int i;
    if (t->k != TY_ARRAY) { error_at(tok->loc, "array designator on a non-array"); skip_excess(); return; }
    adv();
    i = (int)const_expr();
    if (at_p(P_ELLIPSIS)) { adv(); const_expr(); }
    expect_p(']');
    if (in->flex || (t->len < 0)) { grow_array(in, i + 1); }
    if (i < 0 || i >= in->nchildren) { error_at(tok->loc, "array designator index out of range"); skip_excess(); return; }
    designation(in->children[i]);
    array_init2(in, i + 1, false);
    return;
  }
  if (at_p('.') && t->k == TY_STRUCT) {
    int idx;
    Member *mem = struct_designator(in->ty, &idx);
    if (!mem) { skip_excess(); return; }
    designation(in->children[idx]);
    in->expr = NULL;
    struct_init2(in, mem->next, idx + 1, false);
    return;
  }
  if (at_p('.') && t->k == TY_UNION) {
    int idx;
    Member *mem = struct_designator(in->ty, &idx);
    if (!mem) { skip_excess(); return; }
    in->mem = mem;
    designation(in->children[idx]);
    return;
  }
  if (at_p('.')) { error_at(tok->loc, "field designator on a non-aggregate"); skip_excess(); return; }
  if (at_p('=')) adv();
  init2(in);
}

static void init2(Initializer *in) {
  Type *t = unqual(in->ty);
  if (t->k == TY_ARRAY) {
    if (tok->k == T_STR && unqual(t->base)->k != TY_PTR && is_integer(unqual(t->base)) && unqual(t->base)->size >= 1) {
      Node *s = primary_string();
      string_init(in, s);
      return;
    }
    if (at_p('{') && is_p(tok->next, T_STR) == false && tok->next->k == T_STR && is_integer(unqual(t->base)) && is_p(tok->next->next, '}')) {
      /* char s[] = {"abc"} */
      Node *s;
      adv();
      s = primary_string();
      if (at_p(',')) adv();
      expect_p('}');
      string_init(in, s);
      return;
    }
    if (at_p('{')) array_init1(in); else array_init2(in, 0, true);
    return;
  }
  if (t->k == TY_STRUCT) {
    if (at_p('{')) { struct_init1(in); return; }
    {
      Tok *save = tok;
      Node *e = assign_expr();
      if (is_i128(t) && is_integer(unqual(e->ty)) && is_const_node(e)) {
        Node *c = new_node(N_CXNUM, e->loc);
        int64_t v = const_eval(e);
        c->ty = t; c->ival = v; c->ival_hi = (!unqual(e->ty)->is_unsigned && v < 0) ? -1 : 0;
        in->expr = c; return;
      }
      if (IS_XT(t) && (IS_XT(e->ty) || is_numeric(unqual(rvalue(e)->ty)))) e = xcast(rvalue(e), t);
      if (is_aggregate(unqual(e->ty)) && same_type(unqual(e->ty), t)) { in->expr = e; return; }
      tok = save;
    }
    struct_init2(in, t->members, 0, true);
    return;
  }
  if (t->k == TY_UNION) {
    if (!at_p('{')) {
      Tok *save = tok;
      Node *e = assign_expr();
      if (is_aggregate(unqual(e->ty)) && same_type(unqual(e->ty), t)) { in->expr = e; return; }
      tok = save;
    }
    union_init(in);
    return;
  }
  if (at_p('{')) {
    adv();
    init2(in);
    if (at_p(',')) adv();
    expect_p('}');
    return;
  }
  in->expr = assign_expr();
}

Node *primary_string(void) { extern Node *primary(void); return primary(); }

Initializer *parse_initializer(Type **tyref, bool is_static) {
  Initializer *in = new_init(*tyref, true);
  (void)is_static;
  init2(in);
  *tyref = in->ty;
  /* flexible array member initialised: grow the struct type size is not tracked (only for statics) */
  return in;
}

/* ---- local initialisation */
typedef struct Desg { struct Desg *next; int idx; Member *member; Obj *var; } Desg;

static Node *desg_expr(Desg *d, Loc loc) {
  Node *n;
  if (d->var) return new_var_node(d->var, loc);
  if (d->member) {
    n = new_node(N_MEMBER, loc);
    n->lhs = desg_expr(d->next, loc);
    n->member = d->member;
    n->ty = d->member->ty;
    return n;
  }
  {
    Node *l = desg_expr(d->next, loc);
    Node *s = new_add(l, new_long(d->idx, loc), loc);
    n = new_node(N_DEREF, loc);
    n->lhs = s;
    n->ty = unqual(s->ty)->base;
    return n;
  }
}

static Node *chain(Node *a, Node *b) {
  Node *p;
  if (!a) return b;
  if (!b) return a;
  for (p = a; p->next; p = p->next) {}
  p->next = b;
  return a;
}

static Node *expr_stmt(Node *e) { Node *n = new_node(N_EXPR, e->loc); n->lhs = e; return n; }

static Node *init_stmts(Initializer *in, Type *ty, Desg *d, Loc loc) {
  Type *t = unqual(ty);
  if (t->k == TY_ARRAY) {
    Node *h = NULL;
    int i;
    for (i = 0; i < t->len; i++) {
      Desg n = {d, i, NULL, NULL};
      if (i < in->nchildren) h = chain(h, init_stmts(in->children[i], t->base, &n, loc));
    }
    return h;
  }
  if (is_aggregate(t) && !in->expr) {
    Node *h = NULL;
    Member *m;
    int i = 0;
    if (t->k == TY_UNION) {
      for (m = t->members; m; m = m->next, i++) {
        if (in->mem == m) { Desg n = {d, 0, m, NULL}; return init_stmts(in->children[i], m->ty, &n, loc); }
      }
      return NULL;
    }
    for (m = t->members; m; m = m->next, i++) {
      Desg n = {d, 0, m, NULL};
      if (i < in->nchildren) h = chain(h, init_stmts(in->children[i], m->ty, &n, loc));
    }
    return h;
  }
  if (!in->expr) return NULL;
  {
    Node *lhs = desg_expr(d, loc);
    Node *a = new_assign(lhs, in->expr, loc);
    return expr_stmt(a);
  }
}

Node *local_init(Obj *var, Initializer *init, Loc loc) {
  Node *blk = new_node(N_BLOCK, loc);
  Node *z = new_node(N_ZERO, loc);
  Desg d = {NULL, 0, NULL, var};
  Node *stmts;
  z->var = var;
  z->ty = var->ty;
  stmts = init_stmts(init, var->ty, &d, loc);
  if (is_aggregate(unqual(var->ty)) || unqual(var->ty)->k == TY_ARRAY) { z->next = stmts; blk->body = z; }
  else blk->body = stmts;
  /* a statement-expression-like block that yields void */
  {
    Node *se = new_node(N_STMTEXPR, loc);
    se->body = blk;
    se->ty = ty_void;
    return se;
  }
}

/* ---- global initialisation */
static void put_bytes(uint8_t *buf, int off, uint64_t v, int size) {
  int i;
  for (i = 0; i < size; i++) buf[off + i] = (uint8_t)(v >> (8 * i));
}

static void add_reloc(Obj *var, int offset, Obj *label, int64_t addend) {
  Reloc *r = xmalloc(sizeof *r);
  r->offset = offset; r->label = label; r->addend = addend;
  r->next = var->init_rels;
  var->init_rels = r;
}

static void write_gvar(Obj *var, Initializer *in, Type *ty, int off, uint8_t *buf) {
  Type *t = unqual(ty);
  int i;
  if (t->k == TY_ARRAY) {
    int esz = unqual(t->base)->size;
    for (i = 0; i < t->len && i < in->nchildren; i++) write_gvar(var, in->children[i], t->base, off + esz * i, buf);
    return;
  }
  if (is_aggregate(t) && !in->expr) {
    Member *m;
    i = 0;
    if (t->k == TY_UNION) {
      for (m = t->members; m; m = m->next, i++)
        if (in->mem == m) { write_gvar(var, in->children[i], m->ty, off + m->offset, buf); return; }
      return;
    }
    for (m = t->members; m; m = m->next, i++) {
      if (i >= in->nchildren) break;
      if (m->bit_width) {
        Initializer *c = in->children[i];
        int64_t v;
        uint64_t cur = 0, mask;
        int size = unqual(m->ty)->size, b;
        if (!c->expr) continue;
        v = const_eval(c->expr);
        for (b = 0; b < size; b++) cur |= (uint64_t)buf[off + m->offset + b] << (8 * b);
        mask = (m->bit_width >= 64 ? ~0ULL : ((1ULL << m->bit_width) - 1)) << m->bit_off;
        cur = (cur & ~mask) | (((uint64_t)v << m->bit_off) & mask);
        put_bytes(buf, off + m->offset, cur, size);
      } else write_gvar(var, in->children[i], m->ty, off + m->offset, buf);
    }
    return;
  }
  if (in->expr == NULL) return;
  if (in->expr->k == N_CXNUM) {
    if (t->is_complex) {
      Type *rt = unqual(t->members->ty);
      int k;
      for (k = 0; k < 2; k++) {
        double d = k ? in->expr->fval2 : in->expr->fval;
        if (rt->k == TY_FLOAT) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4); put_bytes(buf, off + k * 4, u, 4); }
        else { uint64_t u; memcpy(&u, &d, 8); put_bytes(buf, off + k * 8, u, 8); }
      }
    } else { put_bytes(buf, off, (uint64_t)in->expr->ival, 8); put_bytes(buf, off + 8, (uint64_t)in->expr->ival_hi, 8); }
    return;
  }
  if (is_aggregate(t)) { error_at(in->expr->loc, "initializer element is not constant"); return; }
  if (is_flonum(t)) {
    double d = const_double(in->expr);
    if (t->k == TY_FLOAT) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4); put_bytes(buf, off, u, 4); }
    else if (t->k == TY_LDOUBLE && t->size == 16) {
      uint64_t u, s, e, f, lo, hi, e15;
      memcpy(&u, &d, 8); s = u >> 63; e = (u >> 52) & 0x7ff; f = u & 0xfffffffffffffULL;
      e15 = e == 0x7ff ? 0x7fff : e == 0 ? 0 : e + 16383 - 1023;
      if (e == 0) f = 0;
      if (tgt.arch == ARCH_X64) { lo = e ? (1ULL << 63) | (f << 11) : 0; hi = (s << 15) | e15; }
      else { lo = f << 60; hi = (s << 63) | (e15 << 48) | (f >> 4); }
      put_bytes(buf, off, lo, 8); put_bytes(buf, off + 8, hi, 8);
    }
    else { uint64_t u; memcpy(&u, &d, 8); put_bytes(buf, off, u, 8); }
    return;
  }
  {
    Obj *label = NULL;
    const char *sl = NULL;
    int slen = 0;
    Node *e = in->expr;
    int64_t v;
    if (t->k == TY_BOOL) { put_bytes(buf, off, const_eval2(e, &label, &sl, &slen) != 0 || label || sl, 1); return; }
    e = is_flonum(unqual(e->ty)) ? e : rvalue(e);
    if (unqual(e->ty)->k == TY_ARRAY || unqual(e->ty)->k == TY_FUNC) e = rvalue(e);
    v = const_eval2(e, &label, &sl, &slen);
    if (sl) label = new_string_obj(sl, slen, array_of(ty_char, slen), e->loc);
    if (label) {
      if (t->size != 8) error_at(e->loc, "address constant needs an 8-byte target");
      add_reloc(var, off, label, v);
      return;
    }
    put_bytes(buf, off, (uint64_t)v, t->size);
  }
}

void global_init(Obj *var, Initializer *init) {
  uint8_t *buf;
  var->ty = init->ty && unqual(var->ty)->k == TY_ARRAY ? init->ty : var->ty;
  buf = xmalloc((size_t)unqual(var->ty)->size + 16);
  write_gvar(var, init, var->ty, 0, buf);
  var->init_data = buf;
  var->is_def = true;
  var->is_tentative = false;
}

/* ------------------------------------------------------- declarations */
static bool is_function_decl(Type *t) { return unqual(t)->k == TY_FUNC; }

static void parse_asm_label(VarAttr *a) {
  for (;;) {
    skip_attributes(a);
    if (!(at_kw("__asm__") || at_kw("asm") || at_kw("__asm"))) break;
    adv();
    expect_p('(');
    if (tok->k == T_STR) {
      char *nm = xstrdup("");
      while (tok->k == T_STR) { char *part = xstrndup(tok->s + 1, (size_t)tok->len - 2); nm = xfmt("%s%s", nm, part); adv(); }
      a->asm_name = nm;
    }
    while (tok->k == T_STR) adv();
    expect_p(')');
  }
}

static Obj *declare_global(const char *name, Type *ty, VarAttr *a, Loc loc) {
  Sym *s = find_sym(name, 0);
  Obj *v = NULL;
  if (s && s->var && !s->var->is_local && s->depth <= 1) v = s->var;
  else if (s && s->var && !s->var->is_local) v = s->var;
  if (v) {
    /* redeclaration: merge */
    if (unqual(v->ty)->k == TY_ARRAY && unqual(v->ty)->len < 0 && unqual(ty)->k == TY_ARRAY) v->ty = ty;
    else if (is_function_decl(v->ty) && is_function_decl(ty)) {
      if (!unqual(v->ty)->has_proto && unqual(ty)->has_proto) v->ty = ty;
      else if (!same_type(v->ty, ty) && unqual(v->ty)->has_proto && unqual(ty)->has_proto) error_at(loc, "conflicting types for '%s'", name);
    } else if (!same_type(v->ty, ty) && !(unqual(v->ty)->k == TY_ARRAY && unqual(ty)->k == TY_ARRAY)) error_at(loc, "conflicting types for '%s'", name);
    if (a->is_static && !v->is_static && v->is_def) error_at(loc, "static declaration of '%s' follows non-static declaration", name);
    if (a->is_inline) v->is_inline = true;
    if (a->is_weak) v->is_weak = true;
    if (a->is_noreturn) v->is_noreturn = true;
    if (a->asm_name) v->asm_name = a->asm_name;
    if (a->section) v->section = a->section;
    if (a->vis) v->vis = a->vis;
    return v;
  }
  v = new_gvar_obj(name, ty, loc);
  v->is_func = is_function_decl(ty);
  v->is_static = a->is_static;
  v->is_extern = a->is_extern || v->is_func;
  v->is_inline = a->is_inline;
  v->is_tls = a->is_tls;
  v->is_weak = a->is_weak;
  v->vis = a->vis;
  v->is_noreturn = a->is_noreturn;
  v->asm_name = a->asm_name;
  v->section = a->section;
  v->user_align = a->align;
  {
    Sym *ns = push_sym(name, 0);
    ns->var = v;
  }
  return v;
}

static Node *function_def(Obj *fn, Type *fty, Loc loc);

static void add_array_entry(Obj *fn, int prio, bool fini) {
  Type *pt = pointer_to(ty_void);
  Obj *g = new_gvar_obj(xfmt("__rcc_%s_%d", fini ? "dtor" : "ctor", anon_counter++), pt, fn->loc);
  Reloc *r = xmalloc(sizeof *r);
  g->is_static = true; g->is_def = true;
  g->init_data = xmalloc(8);
  memset(g->init_data, 0, 8);
  memset(r, 0, sizeof *r);
  r->label = fn; r->next = NULL;
  g->init_rels = r;
  g->section = prio == 65535 ? (fini ? ".fini_array" : ".init_array") : xfmt("%s.%05d", fini ? ".fini_array" : ".init_array", prio);
  fn->is_used = true;
}
static void apply_special(Obj *v, VarAttr *a) {
  if (a->alias && !v->alias_target) v->alias_target = a->alias;
  if (v->special_done) return;
  if (a->ctor) { add_array_entry(v, a->ctor - 1, false); v->special_done = true; }
  if (a->dtor) { add_array_entry(v, a->dtor - 1, true); v->special_done = true; }
}

int vla_decls;
Vec cl_stack;
static Node *block_declaration(Type *base, VarAttr *attr) {
  Node head = {0}, *cur = &head;
  bool first = true;
  while (!at_p(';')) {
    Type *ty;
    const char *name = NULL;
    Loc nl = tok->loc;
    VarAttr da = *attr;
    if (tok->k == T_EOF) break;
    if (!first) expect_p(',');
    first = false;
    memset(&pend_attr, 0, sizeof pend_attr);
    ty = declarator(base, &name, &nl);
    if (pend_attr.cleanup) da.cleanup = pend_attr.cleanup;
    parse_asm_label(&da);
    if (!name) { error_at(nl, "declaration does not declare anything"); break; }
    if (attr->is_typedef) {
      Sym *s = push_sym(name, 0);
      s->tydef = ty;
      continue;
    }
    if (is_function_decl(ty)) {
      Obj *f;
      /* a block-scope function declaration refers to the file-scope function */
      int sd = scope_depth;
      Sym *prev = find_sym(name, 0);
      if (prev && prev->var && !prev->var->is_local) f = prev->var;
      else {
        f = new_gvar_obj(name, ty, nl);
        f->is_func = true; f->is_extern = true; f->asm_name = da.asm_name;
      }
      (void)sd;
      if (!prev || prev->var != f) { Sym *s = push_sym(name, 0); s->var = f; }
      continue;
    }
    if (da.is_extern) {
      Sym *prev = find_sym(name, 0);
      Obj *v;
      if (prev && prev->var && !prev->var->is_local) v = prev->var;
      else { v = new_gvar_obj(name, ty, nl); v->is_extern = true; v->asm_name = da.asm_name; }
      { Sym *s = push_sym(name, 0); s->var = v; }
      continue;
    }
    if (da.is_static) {
      Obj *v = new_gvar_obj(xfmt("%s.%s.%d", cur_fn ? cur_fn->name : "", name, anon_counter++), ty, nl);
      Sym *s = push_sym(name, 0);
      v->is_static = true; v->is_tls = da.is_tls; v->is_def = true; v->user_align = da.align; v->section = da.section;
      s->var = v;
      if (at_p('=')) {
        Initializer *in;
        adv();
        in = parse_initializer(&v->ty, true);
        global_init(v, in);
      }
      continue;
    }
    if (unqual(ty)->k == TY_VOID) { error_at(nl, "variable '%s' has void type", name); continue; }
    if (is_aggregate(unqual(ty)) && !unqual(ty)->complete && !at_p('=')) { error_at(nl, "variable '%s' has incomplete type", name); }
    if (type_is_vla(ty) && vla_pending(ty)) {
      Obj *v = new_lvar(name, ty, nl);
      Node *st;
      Type *lv;
      if (at_p('=')) error_at(nl, "variable length array may not be initialized");
      /* snapshot every variable dimension into a hidden variable */
      for (lv = unqual(ty); lv->k == TY_ARRAY; lv = unqual(lv->base)) {
        if (lv->vla_len && lv->len != -2) {
          Obj *lenv = new_lvar("<vla-len>", size_t_ty(), nl);
          Node *as = new_node(N_EXPR, nl);
          as->lhs = new_assign(new_var_node(lenv, nl), new_cast(rvalue(lv->vla_len), size_t_ty()), nl);
          cur = cur->next = as;
          lv->vla_len = new_var_node(lenv, nl);
          lv->len = -2;
        }
      }
      st = new_node(N_VLADECL, nl);
      st->var = v;
      st->lhs = type_size_node(ty, nl);
      vla_decls++;
      cur = cur->next = st;
    } else {
      Obj *v = new_lvar(name, ty, nl);
      if (da.align) v->user_align = da.align;
      if (at_p('=')) {
        Initializer *in;
        Node *st;
        adv();
        in = parse_initializer(&v->ty, false);
        if (unqual(v->ty)->k == TY_ARRAY && unqual(v->ty)->len < 0) error_at(nl, "array size is unknown");
        st = new_node(N_EXPR, nl);
        st->lhs = local_init(v, in, nl);
        cur = cur->next = st;
      } else if (unqual(v->ty)->k == TY_ARRAY && unqual(v->ty)->len < 0) error_at(nl, "array '%s' has incomplete type", name);
      if (da.cleanup) {
        /* build the call fn(&var) by parsing synthesized tokens */
        Tok *save = tok, *tmp = lex_buffer(xfmt("%s(&%s)", da.cleanup, name), strlen(da.cleanup) + strlen(name) + 4, nl.file);
        Node *call;
        Tok *t2;
        for (t2 = tmp; t2 && t2->k != T_EOF; t2 = t2->next) t2->loc = nl;
        tok = tmp;
        call = expr();
        tok = save;
        VPUSH(cl_stack, call);
      }
    }
  }
  expect_p(';');
  {
    Node *b = new_node(N_BLOCK, tok->loc);
    b->body = head.next;
    b->ival = 1; /* declaration block: shares the enclosing scope */
    return b;
  }
}

Node *declaration_stmt(void) {
  VarAttr attr = {0};
  Type *base = declspec(&attr);
  if (at_p(';')) { adv(); return new_node(N_NOP, tok->loc); }
  return block_declaration(base, &attr);
}

/* ---- top level */
static void global_declaration(Type *base, VarAttr *attr) {
  bool first = true;
  while (!at_p(';')) {
    Type *ty;
    const char *name = NULL;
    Loc nl = tok->loc;
    VarAttr da = *attr;
    Obj *v;
    if (tok->k == T_EOF) { error_at(tok->loc, "unexpected end of input"); return; }
    if (!first) expect_p(',');
    first = false;
    memset(&pend_attr, 0, sizeof pend_attr);
    ty = declarator(base, &name, &nl);
    if (pend_attr.is_weak) da.is_weak = true;
    if (pend_attr.section) da.section = pend_attr.section;
    if (pend_attr.vis) da.vis = pend_attr.vis;
    if (pend_attr.ctor) da.ctor = pend_attr.ctor;
    if (pend_attr.dtor) da.dtor = pend_attr.dtor;
    if (pend_attr.alias) da.alias = pend_attr.alias;
    parse_asm_label(&da);
    if (!name) { error_at(nl, "declaration does not declare a name"); return; }
    if (attr->is_typedef) {
      Sym *s = find_sym_cur(name, 0);
      if (s && s->tydef && !same_type(s->tydef, ty)) error_at(nl, "conflicting typedef '%s'", name);
      s = push_sym(name, 0);
      s->tydef = ty;
      continue;
    }
    if (is_function_decl(ty)) {
      if (ty == knr_fty && !at_p('{') && !at_p(';') && !at_p(',')) {
        /* K&R parameter declarations */
        while (!at_p('{') && tok->k != T_EOF) {
          VarAttr pa = {0};
          Type *pb = declspec_impl(&pa, true);
          bool pf = true;
          while (!at_p(';')) {
            const char *pn = NULL; Loc pl = tok->loc; Type *pt; Param *q;
            if (!pf) expect_p(',');
            pf = false;
            pt = declarator(pb, &pn, &pl);
            if (unqual(pt)->k == TY_ARRAY) pt = pointer_to(unqual(pt)->base);
            else if (unqual(pt)->k == TY_FUNC) pt = pointer_to(pt);
            for (q = unqual(ty)->params; q; q = q->next) if (pn && !strcmp(q->name, pn)) break;
            if (!q) error_at(pl, "declaration for parameter '%s' but no such parameter", pn ? pn : "?");
            else q->ty = pt;
            if (tok->k == T_EOF) break;
          }
          expect_p(';');
        }
      }
      v = declare_global(name, ty, &da, nl);
      apply_special(v, &da);
      if (at_p('{')) { function_def(v, ty, nl); return; }
      continue;
    }
    v = declare_global(name, ty, &da, nl);
    apply_special(v, &da);
    v->is_extern = da.is_extern && !at_p('=');
    if (at_p('=')) {
      Initializer *in;
      adv();
      if (v->is_def && !v->is_tentative) error_at(nl, "redefinition of '%s'", name);
      in = parse_initializer(&v->ty, true);
      global_init(v, in);
      v->is_extern = false;
    } else if (!da.is_extern) {
      if (!v->is_def) { v->is_tentative = true; }
      if (unqual(v->ty)->k == TY_VOID) error_at(nl, "variable has void type");
    }
  }
  expect_p(';');
}

static void bind_param_vla(Type *ty) {
  Type *u = unqual(ty);
  if (u->k != TY_PTR && u->k != TY_ARRAY) return;
  bind_param_vla(u->base);
  if (u->k == TY_ARRAY && u->vla_tokens) {
    Tok *save = tok;
    Node *e;
    tok = u->vla_tokens;
    u->vla_tokens = NULL;
    e = parse_cond_expr();
    tok = save;
    *u->vla_len = *e;
  }
}

static Node *function_def(Obj *fn, Type *fty, Loc loc) {
  Param *p;
  Obj *savefn = cur_fn;
  Type *t = unqual(fty);
  Obj *last = NULL;
  if (fn->is_def && fn->body) error_at(loc, "redefinition of '%s'", fn->name);
  fn->is_def = true;
  fn->is_extern = false;
  fn->ty = fty;
  cur_fn = fn;
  fn->locals.n = 0;
  enter_scope();
  for (p = t->params; p; p = p->next) {
    Obj *v;
    if (!p->name) { error_at(loc, "parameter name omitted"); p->name = "<anon>"; }
    v = new_lvar(p->name, p->ty, loc);
    v->is_param = true;
    if (last) last->next_param = v; else fn->params = v;
    last = v;
  }
  if (t->variadic) fn->has_va = true;
  /* parameter array bounds that mention other parameters (double a[n][m]) are bound now */
  for (p = t->params; p; p = p->next) bind_param_vla(p->ty);
  /* old-style parameter lists are not supported; the body follows */
  fn->body = compound_stmt();
  resolve_gotos();
  leave_scope();
  cur_fn = savefn;
  return fn->body;
}

static void prelude_types(void) {
  /* __builtin_va_list: SysV x86-64 uses a 24-byte record, the others a plain pointer or a 32-byte record */
  Type *t;
  Sym *s;
  if (tgt.arch == ARCH_X64 && tgt.os != OS_WINDOWS) {
    Type *st = new_type(TY_STRUCT, 24, 8);
    Member *a = xmalloc(sizeof *a), *b = xmalloc(sizeof *b), *c = xmalloc(sizeof *c), *d = xmalloc(sizeof *d);
    a->ty = ty_uint; a->name = "gp_offset"; a->offset = 0; a->next = b;
    b->ty = ty_uint; b->name = "fp_offset"; b->offset = 4; b->next = c;
    c->ty = pointer_to(ty_void); c->name = "overflow_arg_area"; c->offset = 8; c->next = d;
    d->ty = pointer_to(ty_void); d->name = "reg_save_area"; d->offset = 16;
    st->members = a; st->complete = true; st->tag = "__va_list_tag";
    t = array_of(st, 1);
  } else if (tgt.arch == ARCH_A64 && tgt.os == OS_LINUX) {
    Type *st = new_type(TY_STRUCT, 32, 8);
    Member *a = xmalloc(sizeof *a), *b = xmalloc(sizeof *b), *c = xmalloc(sizeof *c), *d = xmalloc(sizeof *d), *e = xmalloc(sizeof *e), *f = xmalloc(sizeof *f);
    a->ty = pointer_to(ty_void); a->name = "__stack"; a->offset = 0; a->next = b;
    b->ty = pointer_to(ty_void); b->name = "__gr_top"; b->offset = 8; b->next = c;
    c->ty = pointer_to(ty_void); c->name = "__vr_top"; c->offset = 16; c->next = d;
    d->ty = ty_int; d->name = "__gr_offs"; d->offset = 24; d->next = e;
    e->ty = ty_int; e->name = "__vr_offs"; e->offset = 28; e->next = f;
    f = NULL;
    st->members = a; st->complete = true; st->tag = "__va_list";
    t = array_of(st, 1);
  } else if (tgt.arch == ARCH_RV64 && tgt.os == OS_LINUX) t = pointer_to(ty_void);
  else t = pointer_to(ty_char);
  s = push_sym("__builtin_va_list_t", 0);
  s->tydef = t;
}

void parse_unit(Tok *tokens) {
  Tok *t;
  /* identifiers that are keywords stay T_ID; the parser compares spellings */
  tok = tokens;
  enter_scope();
  prelude_types();
  (void)t;
  while (tok->k != T_EOF) {
    VarAttr attr = {0};
    Type *base;
    if (at_p(';')) { adv(); continue; }
    if (at_kw("_Static_assert")) {
      int64_t v;
      Loc l = tok->loc;
      const char *msg = "";
      adv(); expect_p('('); v = const_expr();
      if (at_p(',')) { adv(); if (tok->k == T_STR) { msg = tok_str(tok); adv(); } }
      expect_p(')'); expect_p(';');
      if (!v) error_at(l, "static assertion failed: %s", msg);
      continue;
    }
    if (at_kw("__asm__") || at_kw("asm")) { adv(); skip_balanced_parens(); expect_p(';'); continue; }
    base = declspec(&attr);
    if (at_p(';')) { adv(); continue; }
    {
      int before = (int)(tok - tok); (void)before;
    }
    global_declaration(base, &attr);
    if (nerrors > 0 && tok->k != T_EOF) {
      /* error recovery: resync at the next ';' or '}' at top level */
    }
  }
  /* tentative definitions become zero-initialised data */
  {
    int i;
    for (i = 0; i < unit.globals.n; i++) {
      Obj *o = unit.globals.d[i];
      if (!o->is_func && o->is_tentative && !o->is_def && !o->is_extern) o->is_def = true;
    }
  }
}
