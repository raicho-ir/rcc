/* pp.c - the C preprocessor (directives, macros with hide sets, #if) */
#include "rcc.h"
#include <ctype.h>
#include <time.h>

struct Hide { const char *name; Hide *next; };

typedef struct Param_ { const char *name; struct Param_ *next; } MParam;
typedef struct Arg { struct Arg *next; const char *name; Tok *tok; bool is_va; Tok *expanded; } Arg;
typedef Tok *(*BuiltinFn)(Tok *);
typedef struct Macro {
  struct Macro *next;
  const char *name;
  bool is_func, va;
  MParam *params;
  Tok *body;
  BuiltinFn builtin;
  bool deleted;
} Macro;

#define HSIZE 4096
static Macro *mtab[HSIZE];

static unsigned hash(const char *s, int n) {
  unsigned h = 5381;
  while (n--) h = h * 33 + (unsigned char)*s++;
  return h % HSIZE;
}
static Macro *find_macro_n(const char *s, int n) {
  Macro *m;
  for (m = mtab[hash(s, n)]; m; m = m->next)
    if (!m->deleted && (int)strlen(m->name) == n && !memcmp(m->name, s, (size_t)n)) return m;
  return NULL;
}
static Macro *add_macro(const char *name) {
  Macro *m = xmalloc(sizeof *m);
  unsigned h = hash(name, (int)strlen(name));
  m->name = name;
  m->next = mtab[h];
  mtab[h] = m;
  return m;
}
static void undef_macro(const char *name) {
  Macro *m = find_macro_n(name, (int)strlen(name));
  if (m) m->deleted = true;
}

/* -------------------------------------------------------- hide sets */
static Hide *new_hide(const char *name) { Hide *h = xmalloc(sizeof *h); h->name = name; return h; }
static bool hide_has(Hide *h, const char *s, int n) {
  for (; h; h = h->next) if ((int)strlen(h->name) == n && !memcmp(h->name, s, (size_t)n)) return true;
  return false;
}
static Hide *hide_union(Hide *a, Hide *b) {
  Hide head = {0}, *cur = &head;
  for (; a; a = a->next) { cur->next = new_hide(a->name); cur = cur->next; }
  cur->next = b;
  return head.next;
}
static Hide *hide_inter(Hide *a, Hide *b) {
  Hide head = {0}, *cur = &head;
  for (; a; a = a->next)
    if (hide_has(b, a->name, (int)strlen(a->name))) { cur->next = new_hide(a->name); cur = cur->next; }
  return head.next;
}
static Tok *add_hide(Tok *t, Hide *h) {
  Tok head = {0}, *cur = &head;
  for (; t && t->k != T_EOF; t = t->next) {
    Tok *c = xmalloc(sizeof *c);
    *c = *t;
    c->hide = hide_union(t->hide, h);
    cur = cur->next = c;
  }
  cur->next = t;
  return head.next;
}

/* ------------------------------------------------------ token utils */
static Tok *copy_tok(Tok *t) { Tok *c = xmalloc(sizeof *c); *c = *t; c->next = NULL; return c; }
static Tok *new_eof(Tok *like) { Tok *e = xmalloc(sizeof *e); e->k = T_EOF; if (like) e->loc = like->loc; e->bol = true; return e; }
static bool is_id(Tok *t, const char *s) { return t->k == T_ID && (int)strlen(s) == t->len && !memcmp(t->s, s, (size_t)t->len); }
static bool is_p(Tok *t, int p) { return t->k == T_PUNCT && t->p == p; }
static Tok *append(Tok *a, Tok *b) {
  Tok head = {0}, *cur = &head;
  if (!a || a->k == T_EOF) return b;
  for (; a && a->k != T_EOF; a = a->next) cur = cur->next = copy_tok(a);
  cur->next = b;
  return head.next;
}
static Tok *skip_line(Tok *t) {
  while (t->k != T_EOF && !t->bol) t = t->next;
  return t;
}
static Tok *tokenize_str(const char *s, Loc loc) {
  Tok *t = lex_buffer(s, strlen(s), loc.file), *p;
  for (p = t; p; p = p->next) p->loc = loc;
  return t;
}

static char *quote_text(const char *s, int n) {
  /* escape " and \ for stringification */
  char *b = xmalloc((size_t)n * 2 + 3);
  int i, o = 0;
  b[o++] = '"';
  for (i = 0; i < n; i++) {
    if (s[i] == '"' || s[i] == '\\') b[o++] = '\\';
    b[o++] = s[i];
  }
  b[o++] = '"';
  return b;
}
static Tok *stringize(Tok *hash_tok, Tok *arg) {
  size_t cap = 64, len = 0, i;
  char *buf = xmalloc(cap);
  Tok *t;
  Tok *r;
  for (t = arg; t && t->k != T_EOF; t = t->next) {
    char *q = NULL;
    const char *s = t->s;
    int n = t->len;
    if (t->k == T_STR || t->k == T_CHR) { q = quote_text(t->s, t->len); s = q + 1; n = (int)strlen(q) - 2; }
    if (len + (size_t)n + 2 > cap) { size_t nc = (len + (size_t)n + 2) * 2; buf = xrealloc(buf, cap, nc); cap = nc; }
    if (t != arg && t->sp) buf[len++] = ' ';
    for (i = 0; i < (size_t)n; i++) buf[len++] = s[i];
  }
  {
    char *lit = xmalloc(len + 3);
    lit[0] = '"';
    memcpy(lit + 1, buf, len);
    lit[len + 1] = '"';
    r = lex_buffer(lit, len + 2, hash_tok->loc.file);
    r->loc = hash_tok->loc;
    r->next = NULL;
  }
  return r;
}

/* --------------------------------------------------- include search */
typedef struct IncDir { struct IncDir *next; const char *dir; } IncDir;
static IncDir *inc_user, *inc_user_tail, *inc_sys, *inc_sys_tail;
static Vec once_files;
static Vec deps;

void pp_add_include(const char *dir, int system) {
  IncDir *d = xmalloc(sizeof *d);
  d->dir = dir;
  if (system) { if (inc_sys_tail) inc_sys_tail->next = d; else inc_sys = d; inc_sys_tail = d; }
  else { if (inc_user_tail) inc_user_tail->next = d; else inc_user = d; inc_user_tail = d; }
}

static bool file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (f) { fclose(f); return true; } return false; }
static char *read_file(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  char *buf;
  long n;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  buf = xmalloc((size_t)n + 1);
  if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); return NULL; }
  fclose(f);
  *len = (size_t)n;
  return buf;
}

static char *dir_of(const char *path) {
  const char *s = strrchr(path, '/');
  const char *b = strrchr(path, '\\');
  if (b && (!s || b > s)) s = b;
  if (!s) return xstrdup(".");
  return xstrndup(path, (size_t)(s - path));
}

static char *find_include(const char *name, bool quoted, const char *from_dir) {
  IncDir *d;
  char *p;
  if (name[0] == '/' || (name[0] && name[1] == ':')) return file_exists(name) ? xstrdup(name) : NULL;
  if (quoted) {
    p = xfmt("%s/%s", from_dir, name);
    if (file_exists(p)) return p;
  }
  for (d = inc_user; d; d = d->next) { p = xfmt("%s/%s", d->dir, name); if (file_exists(p)) return p; }
  for (d = inc_sys; d; d = d->next) { p = xfmt("%s/%s", d->dir, name); if (file_exists(p)) return p; }
  return NULL;
}

/* #include_next: continue the search after the directory that holds the current file */
static char *find_include_next(const char *name, const char *cur_dir) {
  IncDir *d, *list[2] = {inc_user, inc_sys};
  bool passed = false;
  int li;
  char *p;
  for (li = 0; li < 2; li++)
    for (d = list[li]; d; d = d->next) {
      if (!passed) { if (!strcmp(d->dir, cur_dir)) passed = true; continue; }
      p = xfmt("%s/%s", d->dir, name);
      if (file_exists(p)) return p;
    }
  if (passed) return NULL;
  return find_include(name, false, cur_dir);
}

/* ----------------------------------------------------------- state */
typedef struct Cond { struct Cond *next; Tok *tok; bool taken, in_else, active; } Cond;
static Cond *conds;
static int counter_val;
static int incl_depth;

static Tok *preprocess2(Tok *t);
static bool if_mode; /* expanding an #if line: the operand of a defined coming out of a macro stays unexpanded */
static Tok *expand_only(Tok *t);
static bool expand_macro(Tok **rest, Tok *tok);

/* ---------------------------------------------------------- #if eval */
static bool ev_unsigned;
static Tok *ev_tok;
static int64_t ev_cond(void);

static int64_t char_value(Tok *t) {
  const char *s = t->s + (t->enc ? (t->enc == '8' ? 2 : 1) : 0) + 1;
  int64_t v;
  if (*s == '\\') {
    s++;
    switch (*s) {
      case 'n': return 10; case 't': return 9; case 'r': return 13; case 'a': return 7; case 'b': return 8;
      case 'f': return 12; case 'v': return 11; case 'e': return 27; case '0': case '1': case '2': case '3':
      case '4': case '5': case '6': case '7': { v = 0; while (*s >= '0' && *s <= '7') v = v * 8 + (*s++ - '0'); return v; }
      case 'x': { v = 0; s++; while (isxdigit((unsigned char)*s)) { v = v * 16 + (isdigit((unsigned char)*s) ? *s - '0' : (tolower(*s) - 'a' + 10)); s++; } return v; }
      default: return *s;
    }
  }
  if ((unsigned char)*s >= 0xc0) { /* UTF-8 */
    unsigned char c = (unsigned char)*s;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    v = c & (0x3f >> n);
    while (n--) v = (v << 6) | ((unsigned char)*++s & 0x3f);
    return v;
  }
  return t->enc == 0 ? (int64_t)(signed char)*s : (unsigned char)*s;
}

static int64_t ev_primary(void) {
  Tok *t = ev_tok;
  if (is_p(t, '(')) {
    int64_t v;
    ev_tok = t->next;
    v = ev_cond();
    if (is_p(ev_tok, ')')) ev_tok = ev_tok->next; else error_at(ev_tok->loc, "expected ')' in #if");
    return v;
  }
  if (t->k == T_NUM) {
    char *s = xstrndup(t->s, (size_t)t->len), *e;
    unsigned long long v = strtoull(s, &e, 0);
    ev_tok = t->next;
    if (*e == 'u' || *e == 'U' || ((*e == 'l' || *e == 'L') && (e[1] == 'u' || e[1] == 'U')) ) ev_unsigned = true;
    if (*e && !strchr("uUlL", *e)) error_at(t->loc, "invalid integer constant in #if");
    return (int64_t)v;
  }
  if (t->k == T_CHR) { ev_tok = t->next; return char_value(t); }
  if (t->k == T_ID) { ev_tok = t->next; return 0; }
  error_at(t->loc, "invalid expression in #if");
  ev_tok = t->next;
  return 0;
}
static int64_t ev_unary(void) {
  Tok *t = ev_tok;
  if (is_p(t, '+')) { ev_tok = t->next; return ev_unary(); }
  if (is_p(t, '-')) { ev_tok = t->next; return -ev_unary(); }
  if (is_p(t, '~')) { ev_tok = t->next; return ~ev_unary(); }
  if (is_p(t, '!')) { ev_tok = t->next; return !ev_unary(); }
  return ev_primary();
}
static int64_t ev_bin(int level);
static int prec_of(Tok *t) {
  if (t->k != T_PUNCT) return -1;
  switch (t->p) {
    case '*': case '/': case '%': return 10;
    case '+': case '-': return 9;
    case P_SHL: case P_SHR: return 8;
    case '<': case '>': case P_LE: case P_GE: return 7;
    case P_EQ: case P_NE: return 6;
    case '&': return 5;
    case '^': return 4;
    case '|': return 3;
    case P_ANDAND: return 2;
    case P_OROR: return 1;
  }
  return -1;
}
static int64_t ev_bin(int level) {
  int64_t l = ev_unary();
  for (;;) {
    Tok *op = ev_tok;
    int pr = prec_of(op);
    int64_t r;
    if (pr < level || pr < 0) return l;
    ev_tok = op->next;
    r = ev_bin(pr + 1);
    switch (op->p) {
      case '*': l = l * r; break;
      case '/': if (!r) { error_at(op->loc, "division by zero in #if"); r = 1; } l = ev_unsigned ? (int64_t)((uint64_t)l / (uint64_t)r) : l / r; break;
      case '%': if (!r) { error_at(op->loc, "division by zero in #if"); r = 1; } l = ev_unsigned ? (int64_t)((uint64_t)l % (uint64_t)r) : l % r; break;
      case '+': l = (int64_t)((uint64_t)l + (uint64_t)r); break;
      case '-': l = (int64_t)((uint64_t)l - (uint64_t)r); break;
      case P_SHL: l = (int64_t)((uint64_t)l << (r & 63)); break;
      case P_SHR: l = ev_unsigned ? (int64_t)((uint64_t)l >> (r & 63)) : l >> (r & 63); break;
      case '<': l = ev_unsigned ? (uint64_t)l < (uint64_t)r : l < r; break;
      case '>': l = ev_unsigned ? (uint64_t)l > (uint64_t)r : l > r; break;
      case P_LE: l = ev_unsigned ? (uint64_t)l <= (uint64_t)r : l <= r; break;
      case P_GE: l = ev_unsigned ? (uint64_t)l >= (uint64_t)r : l >= r; break;
      case P_EQ: l = l == r; break;
      case P_NE: l = l != r; break;
      case '&': l &= r; break;
      case '^': l ^= r; break;
      case '|': l |= r; break;
      case P_ANDAND: l = l && r; break;
      case P_OROR: l = l || r; break;
    }
  }
}
static int64_t ev_cond(void) {
  int64_t c = ev_bin(1);
  if (is_p(ev_tok, '?')) {
    int64_t a, b;
    ev_tok = ev_tok->next;
    a = ev_cond();
    if (is_p(ev_tok, ':')) ev_tok = ev_tok->next; else error_at(ev_tok->loc, "expected ':' in #if");
    b = ev_cond();
    return c ? a : b;
  }
  return c;
}

static bool has_include_check(Tok **rest, Tok *t, const char *from_dir, bool next) {
  /* __has_include ( "x" | <x> ) */
  char *name = NULL;
  bool quoted = false, ok;
  t = t->next;
  if (!is_p(t, '(')) { error_at(t->loc, "expected '('"); *rest = t; return false; }
  t = t->next;
  if (t->k == T_STR) { name = xstrndup(t->s + 1, (size_t)t->len - 2); quoted = true; t = t->next; }
  else if (is_p(t, '<')) {
    size_t cap = 0;
    Tok *s;
    t = t->next;
    for (s = t; !is_p(s, '>') && s->k != T_EOF; s = s->next) cap += (size_t)s->len;
    name = xmalloc(cap + 1);
    for (; !is_p(t, '>') && t->k != T_EOF; t = t->next) strncat(name, t->s, (size_t)t->len);
    t = t->next;
  }
  if (is_p(t, ')')) t = t->next;
  *rest = t;
  ok = name && (next ? find_include_next(name, from_dir) : find_include(name, quoted, from_dir)) != NULL;
  return ok;
}

static Tok *resolve_defined_tokens(Tok *first, Tok *end, Tok *eof_src, const char *from_dir) {
  Tok head = {0}, *cur = &head, *t;
  head.next = NULL;
  for (t = first; t != end && t->k != T_EOF;) {
    if (is_id(t, "defined")) {
      Tok *x = t->next;
      bool paren = is_p(x, '(');
      Tok *num;
      if (paren) x = x->next;
      if (x->k != T_ID) { error_at(x->loc, "macro name expected after defined"); t = x; break; }
      num = tokenize_str(find_macro_n(x->s, x->len) ? "1" : "0", t->loc);
      num->next = NULL;
      x = x->next;
      if (paren) { if (is_p(x, ')')) x = x->next; else error_at(x->loc, "expected ')'"); }
      cur = cur->next = num;
      t = x;
    } else if (is_id(t, "__has_include") || is_id(t, "__has_include_next")) {
      Tok *r2;
      bool ok = has_include_check(&r2, t, from_dir, is_id(t, "__has_include_next"));
      Tok *num = tokenize_str(ok ? "1" : "0", t->loc);
      num->next = NULL;
      cur = cur->next = num;
      t = r2;
    } else if (is_id(t, "__has_builtin") || is_id(t, "__has_attribute") || is_id(t, "__has_feature") ||
               is_id(t, "__has_extension") || is_id(t, "__has_c_attribute")) {
      Tok *x = t->next;
      Tok *num = tokenize_str("0", t->loc);
      num->next = NULL;
      if (is_p(x, '(')) { int d = 0; do { if (is_p(x, '(')) d++; else if (is_p(x, ')')) d--; x = x->next; } while (d && x != end && x->k != T_EOF); }
      cur = cur->next = num;
      t = x;
    } else { cur = cur->next = copy_tok(t); t = t->next; }
  }
  cur->next = new_eof(eof_src);
  return head.next;
}

static bool eval_cond_line(Tok *start, Tok **rest) {
  Tok head = {0}, *cur = &head, *t;
  Tok *end = skip_line(start->next);
  Tok *line;
  int64_t v;
  const char *from_dir = dir_of((char *)file_names.d[start->loc.file]);
  /* detach the line */
  for (t = start->next; t != end; t = t->next) cur = cur->next = copy_tok(t);
  cur->next = new_eof(start);
  *rest = end;
  head.next = resolve_defined_tokens(start->next, end, start, from_dir);
  if_mode = true;
  line = expand_only(head.next);
  if_mode = false;
  /* 'defined' may also come out of a macro expansion (mingw-w64's __INTRINSIC_PROLOG) */
  line = resolve_defined_tokens(line, NULL, start, from_dir);
  /* remaining identifiers are 0 (done by primary) */
  ev_tok = line;
  ev_unsigned = false;
  if (line->k == T_EOF) { error_at(start->loc, "#if with no expression"); return false; }
  v = ev_cond();
  if (ev_tok->k != T_EOF) error_at(ev_tok->loc, "extra tokens in #if expression");
  return v != 0;
}

/* ------------------------------------------------ macro definitions */
static void read_macro_def(Tok **rest, Tok *t) {
  Macro *m;
  const char *name;
  Tok head = {0}, *cur = &head;
  if (t->k != T_ID) { error_at(t->loc, "macro name must be an identifier"); *rest = skip_line(t); return; }
  name = tok_str(t);
  t = t->next;
  undef_macro(name);
  m = add_macro(name);
  if (is_p(t, '(') && !t->sp) {
    MParam head2 = {0}, *pc = &head2;
    m->is_func = true;
    t = t->next;
    while (!is_p(t, ')')) {
      MParam *p;
      if (t->k == T_EOF || t->bol) { error_at(t->loc, "unterminated macro parameter list"); break; }
      if (pc != &head2) { if (!is_p(t, ',')) { error_at(t->loc, "expected ','"); break; } t = t->next; }
      if (is_p(t, P_ELLIPSIS)) { m->va = true; p = xmalloc(sizeof *p); p->name = "__VA_ARGS__"; pc = pc->next = p; t = t->next; break; }
      if (t->k != T_ID) { error_at(t->loc, "expected parameter name"); break; }
      p = xmalloc(sizeof *p);
      p->name = tok_str(t);
      pc = pc->next = p;
      t = t->next;
      if (is_p(t, P_ELLIPSIS)) { /* GNU named variadic: name... */ m->va = true; t = t->next; break; }
    }
    if (is_p(t, ')')) t = t->next;
    m->params = head2.next;
  }
  for (; t->k != T_EOF && !t->bol; t = t->next) cur = cur->next = copy_tok(t);
  cur->next = new_eof(t);
  m->body = head.next;
  *rest = t;
}

void pp_define(const char *name, const char *value) {
  Macro *m;
  Loc l = {0, 0, 0};
  undef_macro(name);
  m = add_macro(xstrdup(name));
  m->body = tokenize_str(value, l);
}
void pp_undef(const char *name) { undef_macro(name); }

/* --------------------------------------------------- macro expansion */
static Arg *find_arg(Arg *args, Tok *t) {
  Arg *a;
  for (a = args; a; a = a->next) if ((int)strlen(a->name) == t->len && !memcmp(a->name, t->s, (size_t)t->len)) return a;
  return NULL;
}

static Tok *read_one_arg(Tok **rest, Tok *t, bool va) {
  Tok head = {0}, *cur = &head;
  int depth = 0;
  while (true) {
    if (t->k == T_EOF) { error_at(t->loc, "unterminated macro call"); break; }
    if (depth == 0 && is_p(t, ')')) break;
    if (depth == 0 && !va && is_p(t, ',')) break;
    if (is_p(t, '(')) depth++;
    if (is_p(t, ')')) depth--;
    cur = cur->next = copy_tok(t);
    t = t->next;
  }
  cur->next = new_eof(t);
  *rest = t;
  return head.next;
}

static Arg *read_args(Tok **rest, Tok *t, Macro *m) {
  Arg head = {0}, *cur = &head;
  MParam *p = m->params;
  /* t is at the token after '(' */
  for (; p; p = p->next) {
    Arg *a = xmalloc(sizeof *a);
    if (cur != &head) { if (is_p(t, ',')) t = t->next; }
    a->name = p->name;
    a->is_va = m->va && !p->next;
    a->tok = read_one_arg(&t, t, a->is_va);
    cur = cur->next = a;
    if (is_p(t, ')') && p->next) {
      /* too few arguments: remaining are empty */
      MParam *q;
      for (q = p->next; q; q = q->next) {
        Arg *b = xmalloc(sizeof *b);
        b->name = q->name;
        b->is_va = m->va && !q->next;
        b->tok = new_eof(t);
        cur = cur->next = b;
      }
      break;
    }
  }
  if (!is_p(t, ')')) {
    /* extra arguments */
    if (m->params == NULL && t->k != T_EOF && !is_p(t, ')')) { error_at(t->loc, "too many arguments to macro '%s'", m->name); }
    else if (m->params && !m->va) { error_at(t->loc, "too many arguments to macro '%s'", m->name); }
    while (t->k != T_EOF && !is_p(t, ')')) t = t->next;
  }
  *rest = t;
  return head.next;
}

static Tok *expand_arg(Arg *a) {
  if (!a->expanded) a->expanded = expand_only(a->tok);
  return a->expanded;
}

static Tok *subst(Macro *m, Arg *args, Tok *call) {
  Tok head = {0}, *cur = &head;
  Tok *t = m->body;
  while (t && t->k != T_EOF) {
    Arg *a;
    /* # param */
    if (is_p(t, '#') && m->is_func) {
      Arg *a2 = t->next ? find_arg(args, t->next) : NULL;
      if (a2) { cur = cur->next = stringize(t, a2->tok); cur->sp = t->sp; t = t->next->next; continue; }
    }
    /* , ## __VA_ARGS__ (GNU comma elision) */
    if (is_p(t, ',') && t->next && is_p(t->next, P_HASHHASH) && t->next->next && m->is_func) {
      Arg *a2 = find_arg(args, t->next->next);
      if (a2 && a2->is_va) {
        if (a2->tok->k == T_EOF) { t = t->next->next->next; continue; }
        cur = cur->next = copy_tok(t);
        {
          Tok *x;
          for (x = a2->tok; x->k != T_EOF; x = x->next) cur = cur->next = copy_tok(x);
        }
        t = t->next->next->next;
        continue;
      }
    }
    if (is_p(t, P_HASHHASH)) {
      /* paste: join the previous output token with the next operand */
      Tok *rhs = t->next, *lhs = cur;
      if (!rhs || rhs->k == T_EOF || lhs == &head) { error_at(t->loc, "'##' cannot appear at either end of a macro expansion"); t = t->next; continue; }
      a = m->is_func ? find_arg(args, rhs) : NULL;
      {
        Tok *rt = rhs, *rest_after = rhs->next;
        Tok *first;
        if (a) { rt = a->tok; if (rt->k == T_EOF) { t = rhs->next; continue; } }
        first = rt;
        {
          char *buf = xfmt("%.*s%.*s", lhs->len, lhs->s, first->len, first->s);
          Tok *pasted = lex_buffer(buf, strlen(buf), lhs->loc.file);
          Tok *pt = pasted;
          if (pt->k == T_EOF || (pt->next && pt->next->k != T_EOF)) {
            error_at(t->loc, "pasting \"%.*s\" and \"%.*s\" does not give a valid preprocessing token", lhs->len, lhs->s, first->len, first->s);
          } else {
            pt->loc = lhs->loc; pt->sp = lhs->sp; pt->bol = false; pt->next = NULL; pt->hide = lhs->hide;
            /* replace lhs in the output list */
            { Tok *p2 = &head; while (p2->next != lhs) p2 = p2->next; p2->next = pt; cur = pt; }
          }
        }
        if (a) { Tok *x; for (x = a->tok->next; x->k != T_EOF; x = x->next) cur = cur->next = copy_tok(x); }
        t = rest_after;
      }
      continue;
    }
    a = m->is_func ? find_arg(args, t) : NULL;
    if (a) {
      Tok *x;
      Tok *src = (t->next && is_p(t->next, P_HASHHASH)) ? a->tok : expand_arg(a);
      bool first = true;
      for (x = src; x->k != T_EOF; x = x->next) {
        cur = cur->next = copy_tok(x);
        if (first) { cur->sp = t->sp; first = false; }
      }
      t = t->next;
      continue;
    }
    cur = cur->next = copy_tok(t);
    t = t->next;
  }
  cur->next = new_eof(call);
  return head.next;
}

static Tok *builtin_file(Tok *t) {
  Tok *e = t;
  char *f = (char *)file_names.d[t->loc.file];
  char *q = quote_text(f, (int)strlen(f));
  Tok *r = tokenize_str(q, t->loc);
  (void)e;
  return r;
}
static Tok *builtin_line(Tok *t) { return tokenize_str(xfmt("%d", t->loc.line), t->loc); }
static Tok *builtin_counter(Tok *t) { return tokenize_str(xfmt("%d", counter_val++), t->loc); }
static Tok *builtin_date(Tok *t) {
  time_t tt = time(NULL);
  struct tm *tm = localtime(&tt);
  static const char *mon[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
  return tokenize_str(xfmt("\"%s %2d %d\"", mon[tm->tm_mon], tm->tm_mday, tm->tm_year + 1900), t->loc);
}
static Tok *builtin_time(Tok *t) {
  time_t tt = time(NULL);
  struct tm *tm = localtime(&tt);
  return tokenize_str(xfmt("\"%02d:%02d:%02d\"", tm->tm_hour, tm->tm_min, tm->tm_sec), t->loc);
}
static Tok *builtin_level(Tok *t) { return tokenize_str(xfmt("%d", incl_depth > 0 ? incl_depth - 1 : 0), t->loc); }

static bool expand_macro(Tok **rest, Tok *tok) {
  Macro *m;
  if (tok->k != T_ID) return false;
  if (hide_has(tok->hide, tok->s, tok->len)) return false;
  if (tok->len == 7 && !memcmp(tok->s, "_Pragma", 7) && tok->next && is_p(tok->next, '(') && tok->next->next &&
      tok->next->next->k == T_STR && tok->next->next->next && is_p(tok->next->next->next, ')')) {
    /* _Pragma("...") is accepted and ignored */
    *rest = tok->next->next->next->next;
    return true;
  }
  m = find_macro_n(tok->s, tok->len);
  if (!m) return false;
  if (m->builtin) {
    Tok *r = m->builtin(tok);
    r->next->bol = false;
    r->bol = tok->bol;
    r->sp = tok->sp;
    r->next = tok->next;
    *rest = r;
    return true;
  }
  if (!m->is_func) {
    Hide *hs = hide_union(tok->hide, new_hide(m->name));
    Tok *body = add_hide(m->body, hs);
    Tok *b = append(body, tok->next), *x;
    if (body->k != T_EOF) { b->bol = tok->bol; b->sp = tok->sp; }
    for (x = b; x != tok->next && x; x = x->next) if (x->loc.line == 0 || x == b) x->loc = tok->loc;
    *rest = b;
    return true;
  }
  if (!tok->next || !is_p(tok->next, '(')) return false;
  {
    Tok *rparen, *body, *b;
    Arg *args = read_args(&rparen, tok->next->next, m);
    Hide *hs;
    if (rparen->k == T_EOF) { error_at(tok->loc, "unterminated call to macro '%s'", m->name); *rest = rparen; return true; }
    hs = hide_inter(tok->hide, rparen->hide);
    hs = hide_union(hs, new_hide(m->name));
    body = subst(m, args, tok);
    body = add_hide(body, hs);
    b = append(body, rparen->next);
    if (body->k != T_EOF) { b->bol = tok->bol; b->sp = tok->sp; }
    {
      Tok *x;
      for (x = b; x && x != rparen->next; x = x->next) x->loc = tok->loc;
    }
    *rest = b;
    return true;
  }
}


static Tok *expand_only(Tok *t) {
  Tok head = {0}, *cur = &head;
  while (t->k != T_EOF) {
    if (if_mode && is_id(t, "defined")) {
      Tok *x = t->next;
      cur = cur->next = t;
      t = x;
      if (is_p(t, '(')) { cur = cur->next = t; t = t->next; }
      if (t->k == T_ID) { cur = cur->next = t; t = t->next; }
      continue;
    }
    if (expand_macro(&t, t)) continue;
    cur = cur->next = t;
    t = t->next;
  }
  cur->next = t;
  return head.next;
}

/* ------------------------------------------------------- directives */
static Cond *push_cond(Tok *t, bool active) {
  Cond *c = xmalloc(sizeof *c);
  c->next = conds;
  c->tok = t;
  c->active = active;
  c->taken = active;
  conds = c;
  return c;
}

static Tok *skip_cond_block(Tok *t) {
  /* skip to the matching #elif/#else/#endif at this nesting level */
  while (t->k != T_EOF) {
    if (t->bol && is_p(t, '#')) {
      Tok *d = t->next;
      if (d->k == T_ID && !d->bol) {
        if (is_id(d, "if") || is_id(d, "ifdef") || is_id(d, "ifndef")) {
          /* skip the whole nested conditional, up to and including its #endif */
          t = skip_line(d);
          for (;;) {
            Tok *e;
            t = skip_cond_block(t);
            if (t->k == T_EOF) break;
            e = t->next;
            t = skip_line(e);
            if (is_id(e, "endif")) break;
          }
          continue;
        }
        if (is_id(d, "elif") || is_id(d, "else") || is_id(d, "endif")) return t;
      }
    }
    t = t->next;
  }
  return t;
}

static char *include_name(Tok **rest, Tok *t, bool *quoted) {
  char *name;
  if (t->k == T_STR) { *quoted = true; name = xstrndup(t->s + 1, (size_t)t->len - 2); *rest = skip_line(t->next); return name; }
  if (is_p(t, '<')) {
    size_t cap = 1;
    Tok *s;
    for (s = t->next; !is_p(s, '>') && s->k != T_EOF && !s->bol; s = s->next) cap += (size_t)s->len + 1;
    name = xmalloc(cap);
    for (s = t->next; !is_p(s, '>') && s->k != T_EOF && !s->bol; s = s->next) strncat(name, s->s, (size_t)s->len);
    *quoted = false;
    *rest = skip_line(s);
    return name;
  }
  /* macro-expanded form */
  {
    Tok head = {0}, *cur = &head, *p, *line;
    Tok *end = skip_line(t);
    for (p = t; p != end; p = p->next) cur = cur->next = copy_tok(p);
    cur->next = new_eof(t);
    line = expand_only(head.next);
    *rest = end;
    if (line->k == T_STR) { *quoted = true; return xstrndup(line->s + 1, (size_t)line->len - 2); }
    if (is_p(line, '<')) {
      size_t cap = 1;
      Tok *s;
      for (s = line->next; !is_p(s, '>') && s->k != T_EOF; s = s->next) cap += (size_t)s->len + 1;
      name = xmalloc(cap);
      for (s = line->next; !is_p(s, '>') && s->k != T_EOF; s = s->next) strncat(name, s->s, (size_t)s->len);
      *quoted = false;
      return name;
    }
  }
  error_at(t->loc, "expected \"FILENAME\" or <FILENAME>");
  *rest = skip_line(t);
  return NULL;
}

static Tok *include_file(Tok *rest, const char *path, Tok *hashtok) {
  size_t len;
  char *src;
  Tok *inc, *e;
  int fid, i;
  for (i = 0; i < once_files.n; i++) if (!strcmp(once_files.d[i], path)) return rest;
  src = read_file(path, &len);
  if (!src) { error_at(hashtok->loc, "cannot read '%s'", path); return rest; }
  fid = file_names.n;
  VPUSH(file_names, xstrdup(path));
  VPUSH(deps, xstrdup(path));
  inc = lex_buffer(src, len, fid);
  for (e = inc; e->next && e->next->k != T_EOF; e = e->next) {}
  if (inc->k == T_EOF) return rest;
  e->next = rest;
  incl_depth++;
  return inc;
}

static bool is_once_pragma(Tok *t) { return is_id(t, "once"); }

static Tok *preprocess2(Tok *t) {
  Tok head = {0}, *cur = &head;
  while (t->k != T_EOF) {
    Tok *start;
    if (expand_macro(&t, t)) continue;
    if (!(t->bol && is_p(t, '#'))) { cur = cur->next = t; t = t->next; continue; }
    start = t;
    t = t->next;
    if (t->bol || t->k == T_EOF) continue; /* null directive */
    if (is_id(t, "include") || is_id(t, "include_next")) {
      bool quoted = false;
      Tok *rest;
      char *name = include_name(&rest, t->next, &quoted);
      char *path;
      if (name) {
        if (is_id(t, "include_next")) path = find_include_next(name, dir_of((char *)file_names.d[start->loc.file]));
        else path = find_include(name, quoted, dir_of((char *)file_names.d[start->loc.file]));
        if (!path) { error_at(start->loc, "'%s' file not found", name); t = rest; }
        else t = include_file(rest, path, start);
      } else t = rest;
      continue;
    }
    if (is_id(t, "define")) { read_macro_def(&t, t->next); continue; }
    if (is_id(t, "undef")) {
      Tok *n = t->next;
      if (n->k == T_ID) undef_macro(tok_str(n)); else error_at(n->loc, "macro name must be an identifier");
      t = skip_line(n->next);
      continue;
    }
    if (is_id(t, "if")) {
      Tok *rest;
      bool v = eval_cond_line(t, &rest);
      push_cond(start, v);
      t = rest;
      if (!v) t = skip_cond_block(t);
      continue;
    }
    if (is_id(t, "ifdef") || is_id(t, "ifndef")) {
      bool def = t->next->k == T_ID && find_macro_n(t->next->s, t->next->len);
      bool v = is_id(t, "ifdef") ? def : !def;
      push_cond(start, v);
      t = skip_line(t->next->next);
      if (!v) t = skip_cond_block(t);
      continue;
    }
    if (is_id(t, "elif")) {
      if (!conds || conds->in_else) { error_at(t->loc, "stray #elif"); t = skip_line(t); continue; }
      if (conds->taken) { t = skip_cond_block(skip_line(t)); continue; }
      {
        Tok *rest;
        bool v = eval_cond_line(t, &rest);
        t = rest;
        if (v) { conds->taken = true; conds->active = true; } else t = skip_cond_block(t);
      }
      continue;
    }
    if (is_id(t, "else")) {
      if (!conds || conds->in_else) { error_at(t->loc, "stray #else"); t = skip_line(t); continue; }
      conds->in_else = true;
      t = skip_line(t->next);
      if (conds->taken) t = skip_cond_block(t);
      else { conds->taken = true; conds->active = true; }
      continue;
    }
    if (is_id(t, "endif")) {
      if (!conds) error_at(t->loc, "stray #endif"); else conds = conds->next;
      t = skip_line(t->next);
      continue;
    }
    if (is_id(t, "error")) {
      Tok *n = t->next;
      char msg[256] = "";
      for (; n->k != T_EOF && !n->bol; n = n->next) { if (strlen(msg) + (size_t)n->len + 2 < sizeof msg) { if (n->sp) strcat(msg, " "); strncat(msg, n->s, (size_t)n->len); } }
      error_at(t->loc, "#error%s", msg);
      t = skip_line(t);
      continue;
    }
    if (is_id(t, "warning")) {
      Tok *n = t->next;
      char msg[256] = "";
      for (; n->k != T_EOF && !n->bol; n = n->next) { if (strlen(msg) + (size_t)n->len + 2 < sizeof msg) { if (n->sp) strcat(msg, " "); strncat(msg, n->s, (size_t)n->len); } }
      warn_at(t->loc, "#warning%s", msg);
      t = skip_line(t);
      continue;
    }
    if (is_id(t, "pragma")) {
      Tok *n = t->next;
      if (n->k == T_ID && is_once_pragma(n) && !n->bol) VPUSH(once_files, xstrdup((char *)file_names.d[start->loc.file]));
      else if (n->k == T_ID && !n->bol && n->len == 4 && !strncmp(n->s, "pack", 4)) {
        static int stk[64], sn;
        static int curp;
        Tok *a = n->next;
        bool ok = a && is_p(a, '(') && !a->bol;
        if (ok) {
          a = a->next;
          if (a->k == T_ID && !a->bol && (is_id(a, "push") || is_id(a, "pop"))) {
            bool push = is_id(a, "push");
            a = a->next;
            if (push) { if (sn < 64) stk[sn++] = curp; }
            else if (sn > 0) curp = stk[--sn];
            if (a->k == T_PUNCT && is_p(a, ',') && !a->bol) {
              a = a->next;
              if (a->k == T_NUM && !a->bol) curp = (int)strtol(tok_str(a), NULL, 10);
              else if (a->k == T_ID && !a->bol && sn > 0 && !push) {}
            }
          } else if (a->k == T_NUM && !a->bol) curp = (int)strtol(tok_str(a), NULL, 10);
          else curp = 0;
          if (curp < 0 || curp > 16) curp = 0;
        }
        {
          Tok *m = xmalloc(sizeof *m);
          memset(m, 0, sizeof *m);
          m->k = T_PACKMARK; m->p = curp; m->loc = t->loc;
          cur = cur->next = m;
        }
      } else {
        /* keep other pragmas for the output of -E, drop them otherwise */
      }
      t = skip_line(t->next);
      continue;
    }
    if (is_id(t, "line")) {
      Tok *n = t->next, *nx;
      int oldfile = t->loc.file, newfile = oldfile;
      long ln = 0;
      bool ok = n->k == T_NUM && !n->bol;
      if (ok) ln = strtol(tok_str(n), NULL, 10);
      if (ok && n->next && n->next->k == T_STR && !n->next->bol && n->next->len >= 2 && n->next->enc == 0) {
        char *nm = xstrndup(n->next->s + 1, (size_t)n->next->len - 2);
        newfile = (int)file_names.n;
        VPUSH(file_names, nm);
      }
      nx = skip_line(n);
      if (ok && nx->k != T_EOF) {
        long delta = ln - nx->loc.line;
        Tok *q;
        for (q = nx; q && q->k != T_EOF; q = q->next)
          if (q->loc.file == oldfile) { q->loc.line += (int)delta; q->loc.file = newfile; }
      }
      t = nx;
      continue;
    }
    if (t->k == T_NUM) { t = skip_line(t); continue; } /* # 123 "file" from other preprocessors */
    error_at(t->loc, "invalid preprocessor directive '#%.*s'", t->len, t->s);
    t = skip_line(t);
  }
  cur->next = t;
  {
    Tok *pr = &head, *q;
    int pk = 0;
    for (q = head.next; q; q = q->next) {
      if (q->k == T_PACKMARK) { pk = q->p; pr->next = q->next; continue; }
      q->pack = pk;
      pr = q;
    }
  }
  if (conds) { error_at(conds->tok->loc, "unterminated conditional directive"); conds = NULL; }
  return head.next;
}

void pp_init(void) {
  Macro *m;
  m = add_macro("__FILE__"); m->builtin = builtin_file;
  m = add_macro("__LINE__"); m->builtin = builtin_line;
  m = add_macro("__COUNTER__"); m->builtin = builtin_counter;
  m = add_macro("__DATE__"); m->builtin = builtin_date;
  m = add_macro("__TIME__"); m->builtin = builtin_time;
  m = add_macro("__INCLUDE_LEVEL__"); m->builtin = builtin_level;
}

const char *pp_prelude;

/* forget macros and per-unit state; include directories stay */
void pp_reset(void) {
  memset(mtab, 0, sizeof mtab);
  once_files.n = 0;
  deps.n = 0;
  conds = NULL;
  counter_val = 0;
  incl_depth = 0;
  pp_init();
}

Tok *preprocess_file(const char *path) {
  size_t len;
  char *src = read_file(path, &len);
  int fid;
  Tok *t;
  if (!src) return NULL;
  fid = file_names.n;
  VPUSH(file_names, xstrdup(path));
  VPUSH(deps, xstrdup(path));
  t = lex_buffer(src, len, fid);
  if (pp_prelude) {
    int pf = file_names.n;
    Tok *pt, *e;
    VPUSH(file_names, xstrdup("<builtin>"));
    pt = lex_buffer(pp_prelude, strlen(pp_prelude), pf);
    for (e = pt; e->next && e->next->k != T_EOF; e = e->next) {}
    if (pt->k != T_EOF) { e->next = t; t = pt; }
  }
  return preprocess2(t);
}

/* Preprocess a string of predefined macro definitions / forced includes. */
static bool dep_is_system(const char *path) {
  IncDir *d;
  for (d = inc_sys; d; d = d->next) {
    size_t n = strlen(d->dir);
    if (n && !strncmp(path, d->dir, n) && (path[n] == '/' || path[n] == '\\')) return true;
  }
  return false;
}
static void dep_put(FILE *out, const char *s) {
  for (; *s; s++) { if (*s == ' ' || *s == '#') fputc('\\', out); if (*s == '$') fputc('$', out); fputc(*s, out); }
}
void pp_dump_deps(FILE *out, const char *target, bool sys_ok, bool phony) {
  int i, first = 1;
  dep_put(out, target);
  fputc(':', out);
  for (i = 0; i < deps.n; i++) {
    const char *dp = deps.d[i];
    if ((!sys_ok && dep_is_system(dp)) || strstr(dp, "__rcc_builtins.h")) continue;
    fputs(first ? " " : " \\\n  ", out);
    first = 0;
    dep_put(out, dp);
  }
  fputc('\n', out);
  if (phony)
    for (i = 1; i < deps.n; i++) {
      const char *dp = deps.d[i];
      if (!sys_ok && dep_is_system(dp)) continue;
      fputc('\n', out); dep_put(out, dp); fputs(":\n", out);
    }
}

void pp_output_text(FILE *out, Tok *t) {
  int line = 0, file = -1;
  for (; t && t->k != T_EOF; t = t->next) {
    { const char *fn = (const char *)file_names.d[t->loc.file]; if (!strcmp(fn, "<builtin>") || strstr(fn, "__rcc_builtins.h")) continue; }
    if (t->bol || t->loc.file != file) {
      if (t->loc.file != file || t->loc.line > line + 8 || t->loc.line < line) {
        fprintf(out, "\n# %d \"%s\"\n", t->loc.line, (char *)file_names.d[t->loc.file]);
      } else {
        while (line < t->loc.line) { fputc('\n', out); line++; }
      }
      file = t->loc.file;
      line = t->loc.line;
    } else if (t->sp) fputc(' ', out);
    fwrite(t->s, 1, (size_t)t->len, out);
  }
  fputc('\n', out);
}
