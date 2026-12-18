#ifndef _MM_MALLOC_H_INCLUDED
#define _MM_MALLOC_H_INCLUDED
#include <stdlib.h>
static inline void *_mm_malloc(size_t size, size_t align) {
#ifdef _WIN32
  return _aligned_malloc(size, align);
#else
  void *p;
  if (align == 1) return malloc(size);
  if (align == 2 || (sizeof(void *) == 8 && align == 4)) align = sizeof(void *);
  if (posix_memalign(&p, align, size)) p = 0;
  return p;
#endif
}
static inline void _mm_free(void *p) {
#ifdef _WIN32
  _aligned_free(p);
#else
  free(p);
#endif
}
#endif
