/* util.c - allocation, vectors and diagnostics */
#include "rcc.h"

/* Arena allocator: nothing allocated through x* is ever freed individually
 * (a compiler run is short-lived), so carve small blocks out of big chunks.
 * This removes the per-block malloc header and the calloc zeroing cost. */
#define ARENA_CHUNK (1u << 20)
#define ARENA_BIG (64u << 10)
static char *ar_cur, *ar_end, *ar_last;
static size_t ar_lastsz;

void *xmalloc(size_t n) {
  void *p;
  if (!n) n = 1;
  n = (n + 7) & ~(size_t)7;
  if (n >= ARENA_BIG) {
    p = calloc(1, n);
    if (!p) { fprintf(stderr, "rcc: out of memory\n"); exit(1); }
    return p;
  }
  if ((size_t)(ar_end - ar_cur) < n) {
    ar_cur = calloc(1, ARENA_CHUNK);
    if (!ar_cur) { fprintf(stderr, "rcc: out of memory\n"); exit(1); }
    ar_end = ar_cur + ARENA_CHUNK;
  }
  p = ar_cur;
  ar_cur += n;
  ar_last = p;
  ar_lastsz = n;
  return p;
}
void *xrealloc(void *p, size_t old, size_t n) {
  void *q;
  if (p && (char *)p == ar_last && n > old) {      /* grow the newest block in place */
    size_t nn = (n + 7) & ~(size_t)7;
    if (nn <= ar_lastsz) return p;
    if ((size_t)(ar_end - (char *)p) >= nn) {
      ar_cur = (char *)p + nn;
      ar_lastsz = nn;
      return p;
    }
  }
  q = xmalloc(n);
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
    void **nd = xrealloc(v->d, (size_t)v->n * sizeof(void *), (size_t)nc * sizeof(void *));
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
