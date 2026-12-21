/* first-fit allocator on mmap'd regions with coalescing; large blocks get their own mapping */
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "internal.h"

typedef struct blk { size_t size; struct blk *prev; unsigned long flags; } blk; /* 24 bytes, payload 16-aligned after +8 pad */
#define HDR 32
#define FREE 1ul
#define BIG 2ul
#define LAST 4ul
#define CHUNK (1u << 20)
#define BIGMIN (128u << 10)

typedef struct fnode { struct fnode *next, *prev; } fnode;
static fnode *freelist;

static blk *B(void *p) { return (blk *)((char *)p - HDR); }
static void *payload(blk *b) { return (char *)b + HDR; }
static blk *next_blk(blk *b) { return (b->flags & LAST) ? 0 : (blk *)((char *)b + HDR + b->size); }

static void fl_add(blk *b) {
  fnode *n = (fnode *)payload(b);
  n->prev = 0; n->next = freelist;
  if (freelist) freelist->prev = n;
  freelist = n;
  b->flags |= FREE;
}
static void fl_del(blk *b) {
  fnode *n = (fnode *)payload(b);
  if (n->prev) n->prev->next = n->next; else freelist = n->next;
  if (n->next) n->next->prev = n->prev;
  b->flags &= ~FREE;
}
static void *map(size_t n) {
  long r = SYS6(SYS_mmap, 0, n, 3, 0x22, -1, 0);
  if (r < 0 && r > -4096) return 0;
  return (void *)r;
}

static blk *grow(size_t need) {
  size_t n = need + HDR > CHUNK ? need + HDR : CHUNK;
  blk *b;
  n = (n + 4095) & ~(size_t)4095;
  b = map(n);
  if (!b) return 0;
  b->size = n - HDR; b->prev = 0; b->flags = LAST;
  return b;
}

void *malloc(size_t n) {
  fnode *f;
  blk *b;
  if (!n) n = 1;
  n = (n + 15) & ~(size_t)15;
  if (n < 32) n = 32;
  if (n + HDR > ((size_t)-1) / 2) { errno = ENOMEM; return 0; }
  if (n >= BIGMIN) {
    size_t tot = (n + HDR + 4095) & ~(size_t)4095;
    b = map(tot);
    if (!b) { errno = ENOMEM; return 0; }
    b->size = tot - HDR; b->prev = 0; b->flags = BIG | LAST;
    return payload(b);
  }
  for (f = freelist; f; f = f->next) {
    b = B(f);
    if (b->size >= n) goto found;
  }
  b = grow(n);
  if (!b) { errno = ENOMEM; return 0; }
  fl_add(b);
found:
  fl_del(b);
  if (b->size >= n + HDR + 32) { /* split */
    blk *r = (blk *)((char *)b + HDR + n);
    blk *nx = next_blk(b);
    r->size = b->size - n - HDR; r->prev = b;
    r->flags = b->flags & LAST;
    b->size = n; b->flags &= ~LAST;
    if (nx) nx->prev = r;
    fl_add(r);
  }
  return payload(b);
}

void free(void *p) {
  blk *b, *nx;
  if (!p) return;
  b = B(p);
  if (b->flags & BIG) { SYS2(SYS_munmap, b, b->size + HDR); return; }
  nx = next_blk(b);
  if (nx && (nx->flags & FREE)) { /* merge with next */
    fl_del(nx);
    b->size += HDR + nx->size;
    b->flags |= nx->flags & LAST;
    { blk *nn = next_blk(b); if (nn) nn->prev = b; }
  }
  if (b->prev && (b->prev->flags & FREE)) { /* merge with previous */
    blk *pv = b->prev;
    fl_del(pv);
    pv->size += HDR + b->size;
    pv->flags |= b->flags & LAST;
    b = pv;
    { blk *nn = next_blk(b); if (nn) nn->prev = b; }
  }
  fl_add(b);
}

void *calloc(size_t a, size_t b) {
  size_t n;
  void *p;
  if (b && a > ((size_t)-1) / b) { errno = ENOMEM; return 0; }
  n = a * b;
  p = malloc(n);
  if (p) memset(p, 0, n); /* fresh mappings are zero, but recycled blocks are not */
  return p;
}

void *realloc(void *p, size_t n) {
  blk *b;
  void *q;
  size_t old;
  if (!p) return malloc(n);
  if (!n) { free(p); return 0; }
  b = B(p);
  old = b->size;
  if (!(b->flags & BIG) && old >= n) return p;
  q = malloc(n);
  if (!q) return 0;
  memcpy(q, p, old < n ? old : n);
  free(p);
  return q;
}

void *aligned_alloc(size_t al, size_t n) {
  char *p;
  size_t off;
  if (al <= 16) return malloc(n);
  p = malloc(n + al + HDR);
  if (!p) return 0;
  /* over-aligned blocks are carved from a larger one and never freed individually */
  off = (al - ((size_t)p & (al - 1))) & (al - 1);
  return p + off;
}
int posix_memalign(void **out, size_t al, size_t n) { void *p = aligned_alloc(al, n); if (!p) return ENOMEM; *out = p; return 0; }
