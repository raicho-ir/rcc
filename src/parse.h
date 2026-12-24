/* parse.h - parser internals shared by decl.c, expr.c and stmt.c */
#ifndef PARSE_H
#define PARSE_H
#include "rcc.h"

extern Tok *tok;
#define P(c) ((int)(c))

static inline void adv(void) { if (tok->k != T_EOF) tok = tok->next; }
bool is_p(Tok *t, int p);
bool is_kw(Tok *t, const char *s);       /* identifier or keyword spelled s */
bool at_p(int p);                         /* current token is punctuator p */
bool at_kw(const char *s);
bool eat_p(int p);
bool eat_kw(const char *s);
void expect_p(int p);
Tok *peek(int n);
bool is_keyword_str(Tok *t);
_Noreturn void parse_fail(void);

/* nodes */
Node *new_node(NodeKind k, Loc loc);
extern int vla_decls;
extern Vec cl_stack;                 /* active __attribute__((cleanup)) call nodes */
extern int quiet_errors;
Node *new_num(int64_t v, Type *ty, Loc loc);
Node *new_long(int64_t v, Loc loc);
Node *new_cast(Node *e, Type *to);
Node *new_var_node(Obj *v, Loc loc);
Node *rvalue(Node *n);
Node *new_add(Node *l, Node *r, Loc loc);
Node *new_sub(Node *l, Node *r, Loc loc);
Node *new_binary(BinOp op, Node *l, Node *r, Loc loc);
Node *new_assign(Node *l, Node *r, Loc loc);
bool type_is_vla(Type *t);
Node *type_size_node(Type *t, Loc loc);
Node *parse_cond_expr(void);
bool is_lvalue(Node *n);
bool is_null_ptr_const(Node *n);

/* expressions */
Node *expr(void);
Node *assign_expr(void);
Node *cond_expr(void);
Node *cast_expr(void);
Node *unary_expr(void);
int64_t const_expr(void);
Type *type_name(void);
bool is_typename(Tok *t);

/* declarations */
typedef struct VarAttr {
  bool is_typedef, is_static, is_extern, is_inline, is_tls, is_noreturn, is_weak, is_register;
  int align;
  const char *section;
  const char *asm_name;
  bool packed;
  const char *cleanup;
  int ctor, dtor;        /* priority+1, 0 = none */
  const char *alias;
  int vis;               /* 0 default, 1 hidden, 2 protected (internal maps to hidden) */
} VarAttr;
Type *declspec(VarAttr *attr);
Type *declarator(Type *base, const char **name, Loc *nloc);
Type *abstract_declarator(Type *base);
void skip_attributes(VarAttr *attr);
Node *compound_stmt(void);
Obj *new_lvar(const char *name, Type *ty, Loc loc);
Obj *new_anon_gvar(Type *ty, Loc loc);
Obj *new_string_obj(const char *data, int len, Type *ty, Loc loc);

/* scopes */
typedef struct Sym Sym;
struct Sym {
  Sym *next;
  const char *name;
  int ns;                 /* 0 ordinary, 1 tag */
  int depth;
  Obj *var;
  Type *tydef;
  Type *enum_ty;
  int64_t enum_val;
  bool is_enum_const;
  Type *tag_ty;
};
Sym *find_sym(const char *name, int ns);
Sym *find_sym_cur(const char *name, int ns);
Sym *push_sym(const char *name, int ns);
void enter_scope(void);
void leave_scope(void);
extern int scope_depth;

/* initializers */
typedef struct Initializer Initializer;
struct Initializer {
  Type *ty;
  Initializer **children;
  int nchildren;
  Node *expr;
  Member *mem;            /* union: which member is initialised */
  bool flex;
};
Initializer *parse_initializer(Type **tyref, bool is_static);
Node *local_init(Obj *var, Initializer *init, Loc loc);
void global_init(Obj *var, Initializer *init);

extern Obj *cur_fn;
extern Node *cur_switch;
extern Vec labels_used;
int new_label_id(void);
int label_addr_id(const char *name);

Node *parse_builtin(Tok *name_tok);
bool is_atomic_builtin(Tok *t);
Node *parse_atomic_builtin(Tok *t);
bool is_builtin_name(Tok *t);
Node *stmt_expr(Loc loc);
Node *declaration_stmt(void);
Node *primary_string(void);
Node *primary(void);
void resolve_gotos(void);
#endif

/* complex.c */
bool is_complex(Type *t);
Type *complex_of(Type *real);
Type *cx_real_type(Type *t);
Node *cx_part(Node *e, int imag, Loc loc);
Node *cx_binop(BinOp op, Node *l, Node *r, Loc loc);
Node *cx_neg(Node *e, Loc loc);
Node *cx_conj(Node *e, Loc loc);
Node *cx_cast(Node *e, Type *to);
Obj *new_extern_func(const char *name, Type *fty);
Obj *new_extern_data(const char *name);
Node *cx_make(Node *re, Node *im, Loc loc);

/* int128.c */
bool is_i128(Type *t);
Type *int128_type(bool is_unsigned);
Node *i128_binop(BinOp op, Node *l, Node *r, Loc loc);
Node *i128_neg(Node *e, Loc loc);
Node *i128_not(Node *e, Loc loc);
Node *i128_cast(Node *e, Type *to);
#define IS_XT(t) (is_complex(t) || is_i128(t))
static inline Node *xcast(Node *e, Type *t) { return (is_complex(t) || is_complex(e->ty)) ? cx_cast(e, t) : i128_cast(e, t); }
Node *parse_asm_stmt(Loc loc);
bool is_const_node(Node *n);
