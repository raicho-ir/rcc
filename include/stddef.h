#ifndef _RCC_STDDEF_H
#define _RCC_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
typedef __WCHAR_TYPE__ wchar_t;
#if defined(__x86_64__) || defined(__aarch64__) || defined(__riscv)
typedef struct { long long __ll __attribute__((aligned(16))); } max_align_t;
#else
typedef struct { long long __ll; double __d; } max_align_t;
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif
#define offsetof(t, m) __builtin_offsetof(t, m)
#endif
