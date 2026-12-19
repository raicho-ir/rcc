/* util.c - allocation, vectors and diagnostics */
#include "rcc.h"

void *xmalloc(size_t n) {
  void *p = calloc(1, n ? n : 1);
  if (!p) { fprintf(stderr, "rcc: out of memory\n"); exit(1); }
  return p;
}
void *xrealloc(void *p, size_t old, size_t n) {
  void *q = xmalloc(n);
  if (p) memcpy(q, p, old < n ? old : n);
  return q;
}
char *xstrdup(const char *s) { return xstrndup(s, strlen(s)); }
char *xstrndup(const char *s, size_t n) {
  char *p = xmalloc(n + 1);
  memcpy(p, s, n);
  return p;
}
char *xfmt(const char *fmt, ...) {
  va_list ap, ap2;
  int n;
  char *p;
  va_start(ap, fmt);
  va_copy(ap2, ap);
  n = vsnprintf(NULL, 0, fmt, ap);
  va_end(ap);
  p = xmalloc((size_t)n + 1);
  vsnprintf(p, (size_t)n + 1, fmt, ap2);
  va_end(ap2);
  return p;
}

void vec_push(Vec *v, void *x) {
  if (v->n == v->cap) {
    int nc = v->cap ? v->cap * 2 : 8;
    void **nd = xmalloc((size_t)nc * sizeof(void *));
    if (v->n) memcpy(nd, v->d, (size_t)v->n * sizeof(void *));
    v->d = nd;
    v->cap = nc;
  }
  v->d[v->n++] = x;
}

int nerrors, nwarnings;
Vec file_names;

static void report(const char *kind, Loc l, const char *fmt, va_list ap) {
  if (l.file >= 0 && l.file < file_names.n && l.line > 0)
    fprintf(stderr, "%s:%d:%d: %s: ", (char *)file_names.d[l.file], l.line, l.col, kind);
  else
    fprintf(stderr, "rcc: %s: ", kind);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
}
int quiet_errors;
void error_at(Loc l, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  if (!quiet_errors) report("error", l, fmt, ap);
  va_end(ap);
  nerrors++;
  if (nerrors > 50) { fprintf(stderr, "rcc: too many errors\n"); exit(1); }
}
bool opt_werror, opt_nowarn;
void warn_at(Loc l, const char *fmt, ...) {
  va_list ap;
  if (opt_nowarn) return;
  va_start(ap, fmt);
  report(opt_werror ? "error" : "warning", l, fmt, ap);
  va_end(ap);
  if (opt_werror) nerrors++; else nwarnings++;
}
_Noreturn void fatal(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  fprintf(stderr, "rcc: error: ");
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
  exit(1);
}
