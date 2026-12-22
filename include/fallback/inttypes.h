#ifndef _RCC_INTTYPES_H
#define _RCC_INTTYPES_H
#include <stdint.h>
#ifdef _WIN32
#define PRId64 "I64d"
#define PRIu64 "I64u"
#define PRIx64 "I64x"
#else
#define PRId64 "ld"
#define PRIu64 "lu"
#define PRIx64 "lx"
#endif
#define PRId8 "d"
#define PRId16 "d"
#define PRId32 "d"
#define PRIu8 "u"
#define PRIu16 "u"
#define PRIu32 "u"
#define PRIx8 "x"
#define PRIx16 "x"
#define PRIx32 "x"
#define PRIX32 "X"
#define PRIX64 "lX"
#define PRIdPTR PRId64
#define PRIuPTR PRIu64
#define PRIxPTR PRIx64
#include <stdint.h>
intmax_t imaxabs(intmax_t); intmax_t strtoimax(const char *, char **, int); uintmax_t strtoumax(const char *, char **, int);
#endif
