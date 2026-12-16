#ifndef _RCC_ASSERT_H
#define _RCC_ASSERT_H
void abort(void);
int fprintf(void *, const char *, ...);
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
extern void __assert_fail(const char *, const char *, unsigned, const char *);
#define assert(e) ((e) ? (void)0 : __assert_fail(#e, __FILE__, __LINE__, __func__))
#endif
#define static_assert _Static_assert
#endif
