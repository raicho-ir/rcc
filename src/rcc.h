/* rcc.h - shared declarations of the rcc C compiler (C99/C11 -> Raicho IR) */
#ifndef RCC_H
#define RCC_H
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- util */
void *xmalloc(size_t n);               /* zeroed, never freed (arena-like) */
void *xrealloc(void *p, size_t old, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
char *xfmt(const char *fmt, ...);

typedef struct Vec { void **d; int n, cap; } Vec;
void vec_push(Vec *v, void *x);

#define VPUSH(v, x) vec_push(&(v), (void *)(x))

/* ------------------------------------------------------------ target */
typedef struct Target {
  const char *name;      /* raicho target name, e.g. x86_64-linux */
  int os;                /* 0 linux, 1 windows, 2 macos */
  int arch;              /* 0 x86_64, 1 aarch64, 2 riscv64 */
  int long_size;         /* 8 (LP64) or 4 (LLP64) */
  int wchar_size;        /* 4 or 2 */
  bool char_signed;
} Target;
extern Target tgt;
#define OS_LINUX 0
#define OS_WINDOWS 1
#define OS_MACOS 2
#define ARCH_X64 0
#define ARCH_A64 1
#define ARCH_RV64 2

/* ------------------------------------------------------------ errors */
typedef struct Loc { int file, line, col; } Loc;
extern int nerrors, nwarnings;
extern Vec file_names;
void error_at(Loc l, const char *fmt, ...);
void warn_at(Loc l, const char *fmt, ...);
_Noreturn void fatal(const char *fmt, ...);

/* ------------------------------------------------------------- lexer */
enum {
  T_EOF = 0, T_ID, T_NUM, T_STR, T_CHR, T_PUNCT, T_KW, T_PACKMARK,
  /* multi-character punctuators (single ones use their character) */
  P_ARROW = 256, P_INC, P_DEC, P_SHL, P_SHR, P_LE, P_GE, P_EQ, P_NE, P_ANDAND, P_OROR, P_ELLIPSIS,
  P_ADDEQ, P_SUBEQ, P_MULEQ, P_DIVEQ, P_MODEQ, P_ANDEQ, P_OREQ, P_XOREQ, P_SHLEQ, P_SHREQ, P_HASHHASH
};

typedef struct Hide Hide;
typedef struct Tok Tok;
struct Tok {
  const char *s;         /* spelling (ids, numbers, strings incl. quotes) */
  Hide *hide;            /* macros this token must not expand again */
  Tok *next;
  Loc loc;
  int len;
  unsigned char k;       /* T_* */
  bool bol, sp;          /* first on line / preceded by white space */
  unsigned char enc;     /* string/char prefix: 0 none, 'L', 'u' (u16), 'U' (u32), '8' (u8) */
  unsigned short p;      /* punctuator code */
  unsigned short kw;     /* keyword id for T_KW */
  int pack;              /* #pragma pack value in effect (0 = default) */
};

Tok *lex_buffer(const char *src, size_t len, int file);
extern const char *kw_names[];
const char *tok_str(Tok *t);   /* spelling as a C string */

/* ------------------------------------------------------ preprocessor */
void pp_init(void);
void pp_reset(void);
void decl_reset(void);
void gen_reset(void);
void pp_add_include(const char *dir, int system);
void pp_define(const char *name, const char *value);
void pp_undef(const char *name);
extern const char *pp_prelude;
Tok *preprocess_file(const char *path);        /* returns token list ending in T_EOF; NULL if unreadable */
void pp_output_text(FILE *out, Tok *t);        /* -E */
void pp_dump_deps(FILE *out, const char *target, bool sys_ok, bool phony);

/* ------------------------------------------------------------- types */
enum {
  TY_VOID, TY_BOOL, TY_CHAR, TY_SHORT, TY_INT, TY_LONG, TY_LLONG,
  TY_FLOAT, TY_DOUBLE, TY_LDOUBLE, TY_ENUM, TY_PTR, TY_ARRAY, TY_FUNC, TY_STRUCT, TY_UNION
};

typedef struct Type Type;
typedef struct Member Member;
typedef struct Obj Obj;
typedef struct Node Node;

struct Member {
  Member *next;
  Type *ty;
  const char *name;
  int offset;
  int bit_width;         /* 0 = not a bit-field */
  int bit_off;           /* bit offset within the storage unit at `offset` */
  Loc loc;
};

typedef struct Param { Type *ty; const char *name; struct Param *next; } Param;

struct Type {
  int k;
  int size, align;
  bool is_unsigned;
  bool is_const, is_volatile, is_restrict;
  Type *base;            /* pointer target, array element, function return */
  int len;               /* array length (-1 = incomplete) */
  Node *vla_len;         /* variable length array: length expression */
  struct Tok *vla_tokens; /* parameter VLA bound parsed once its parameters are in scope */
  Param *params;         /* function */
  bool variadic, oldstyle, has_proto;
  Member *members;       /* struct/union */
  bool complete;
  bool flexible;         /* last member is a flexible array */
  bool packed;
  bool is_complex, is_i128;
  int pack;
  int user_align;
  const char *tag;
  Type *origin;          /* qualified copies point at the unqualified type */
  int id;
};

extern Type *ty_void, *ty_bool, *ty_char, *ty_schar, *ty_uchar, *ty_short, *ty_ushort, *ty_int, *ty_uint,
    *ty_long, *ty_ulong, *ty_llong, *ty_ullong, *ty_float, *ty_double, *ty_ldouble;
void types_init(void);
Type *new_type(int k, int size, int align);
Type *size_t_ty(void);
Type *pointer_to(Type *base);
Type *array_of(Type *base, int len);
Type *func_type(Type *ret, Param *params, bool variadic, bool has_proto);
Type *qualified(Type *t, bool c, bool v, bool r);
Type *unqual(Type *t);
bool is_integer(Type *t);
bool is_flonum(Type *t);
bool is_numeric(Type *t);
bool is_scalar(Type *t);
bool is_ptr(Type *t);          /* pointer or array (decays) */
bool is_aggregate(Type *t);    /* struct or union */
bool same_type(Type *a, Type *b);
bool compatible(Type *a, Type *b);
Type *array_decay(Type *t);
Type *int_promote(Type *t);
Type *usual_arith(Type *a, Type *b);
Member *find_member(Type *t, const char *name, int *offset_out, Member **path_out);
Type *unsigned_of(Type *t);
const char *type_str(Type *t);

/* --------------------------------------------------------------- AST */
typedef enum {
  N_NUM, N_FNUM, N_CXNUM, N_STR, N_VAR, N_ADDR, N_DEREF, N_MEMBER, N_CALL, N_NEG, N_NOT, N_LNOT, N_BIN,
  N_ASSIGN, N_OPASSIGN, N_PREINC, N_POSTINC, N_COND, N_COMMA, N_LOGAND, N_LOGOR, N_CAST, N_STMTEXPR,
  N_VASTART, N_VAARG, N_VAEND, N_VACOPY, N_ALLOCA, N_BUILTIN,
  N_BLOCK, N_IF, N_FOR, N_DO, N_SWITCH, N_CASE, N_DEFAULT, N_BREAK, N_CONT, N_GOTO, N_LABEL, N_CLEANUP, N_RETURN,
  N_EXPR, N_NOP, N_INITVAR, N_ZERO, N_COPY_AGG, N_VLADECL
} NodeKind;

typedef enum {
  B_ADD, B_SUB, B_MUL, B_DIV, B_MOD, B_AND, B_OR, B_XOR, B_SHL, B_SHR, B_EQ, B_NE, B_LT, B_LE
} BinOp;

struct Node {
  NodeKind k;
  Type *ty;
  Loc loc;
  Node *lhs, *rhs, *cond, *then, *els, *init, *inc, *body;
  Node *next;            /* statement list / argument list */
  Node *args;            /* call arguments */
  BinOp op;
  int64_t ival;
  double fval, fval2;     /* N_FNUM value; N_CXNUM: real and imaginary part */
  int64_t ival_hi;          /* N_CXNUM of __int128 type: high word */
  const char *str;       /* string literal bytes (with trailing NUL), label name */
  int slen;
  Obj *var;
  Member *member;
  Vec cases;             /* switch: N_CASE nodes */
  Node *default_case;
  Node *target;          /* goto: label node; case/break: owner */
  int id;                /* label id used by codegen */
  int cl_base;           /* loops/switch: cleanup stack height at entry */
  int lv_lo, lv_hi;      /* block: range of cur_fn->locals declared inside it */
  long ival2;            /* case range upper bound */
  bool vla_scope;        /* block declares variable length arrays: stack is restored at its end */
  bool has_cf;           /* expression contains control flow (needs spilling of siblings) */
  Type *fn_ty;           /* call: callee function type */
  int builtin;
  Type *builtin_ty;      /* atomics: operand type */
  void *cg;              /* codegen scratch */
};

/* An object: variable or function. */
struct Obj {
  const char *name;
  Type *ty;
  bool is_local, is_func, is_static, is_extern, is_inline, is_def, is_tls, is_weak, is_noreturn;
  bool is_tentative;
  int vis;
  bool is_param;
  bool is_used;
  Loc loc;
  /* local */
  int slot;              /* codegen slot id, -1 = none */
  /* global data */
  uint8_t *init_data;
  void *init_rels;       /* relocation list */
  /* function */
  Obj *params;           /* linked via next_param */
  Obj *next_param;
  Node *body;
  Vec locals;
  Vec labels;
  bool has_va;           /* uses va_start */
  Obj *va_area;
  int gidx;              /* raicho function/global index, -1 = unassigned */
  const char *asm_name;
  const char *section;
  int user_align;
  uint8_t *asm_bytes;     /* inline-asm helper: machine code of its body */
  int asm_len;
  struct AsmRel { int off, kind; Obj *target; long long addend; } *asm_rels;  /* symbol references inside the body */
  int n_asm_rels;
  const char *alias_target;
  Obj *alias_obj;
  bool special_done;
  Obj *next;
};

typedef struct Reloc { struct Reloc *next; int offset; Obj *label; const char *strlit; int slen; int64_t addend; } Reloc;

typedef struct Unit {
  Vec globals;           /* all Obj in definition order (functions and data) */
} Unit;
extern Unit unit;

/* parser */
void parse_unit(Tok *tokens);
int64_t const_eval(Node *n);
int64_t const_eval2(Node *n, Obj **label, const char **strlit, int *slen);
double const_double(Node *n);
bool is_const_expr(Node *n);

/* builtin function ids (N_BUILTIN) */
enum { BI_UNREACHABLE = 1, BI_TRAP, BI_BSWAP16, BI_BSWAP32, BI_BSWAP64, BI_CLZ, BI_CTZ, BI_POPCOUNT, BI_FFS,
       BI_FABS, BI_SQRT, BI_FLOOR, BI_CEIL, BI_TRUNC, BI_ADD_OVF, BI_SUB_OVF, BI_MUL_OVF, BI_PREFETCH,
       BI_RINT, BI_COPYSIGN, BI_ATOMIC };
/* BI_ATOMIC sub-operations (Node.ival) */
enum { AT_LOAD = 1, AT_STORE, AT_XCHG, AT_CAS_BOOL, AT_CAS_VAL, AT_ADD, AT_SUB, AT_AND, AT_OR, AT_XOR, AT_NAND, AT_FENCE, AT_TAS, AT_CLEAR, AT_LOCKFREE };

/* codegen */
typedef struct rch_module rch_module;
rch_module *codegen_unit(const char *src_name, bool debug);

/* options shared with the driver */
extern bool opt_debug;
extern int opt_default_vis;     /* -fvisibility= */
extern bool opt_werror, opt_nowarn;
extern bool opt_wall;
extern bool opt_pedantic;
extern bool lex_asm_mode;
#endif
