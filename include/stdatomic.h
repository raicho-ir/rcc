#ifndef _RCC_STDATOMIC_H
#define _RCC_STDATOMIC_H
#include <stddef.h>
#include <stdint.h>
typedef enum { memory_order_relaxed, memory_order_consume, memory_order_acquire, memory_order_release, memory_order_acq_rel, memory_order_seq_cst } memory_order;
#define ATOMIC_VAR_INIT(v) (v)
#define atomic_init(p, v) (*(p) = (v))
#define atomic_load(p) __atomic_load_n((p), 5)
#define atomic_load_explicit(p, mo) __atomic_load_n((p), 5)
#define atomic_store(p, v) __atomic_store_n((p), (v), 5)
#define atomic_store_explicit(p, v, mo) __atomic_store_n((p), (v), 5)
#define atomic_exchange(p, v) __atomic_exchange_n((p), (v), 5)
#define atomic_exchange_explicit(p, v, mo) __atomic_exchange_n((p), (v), 5)
#define atomic_fetch_add(p, v) __atomic_fetch_add((p), (v), 5)
#define atomic_fetch_sub(p, v) __atomic_fetch_sub((p), (v), 5)
#define atomic_fetch_and(p, v) __atomic_fetch_and((p), (v), 5)
#define atomic_fetch_or(p, v) __atomic_fetch_or((p), (v), 5)
#define atomic_fetch_xor(p, v) __atomic_fetch_xor((p), (v), 5)
#define atomic_fetch_add_explicit(p, v, mo) __atomic_fetch_add((p), (v), 5)
#define atomic_fetch_sub_explicit(p, v, mo) __atomic_fetch_sub((p), (v), 5)
#define atomic_compare_exchange_strong(p, e, d) __atomic_compare_exchange_n((p), (e), (d), 0, 5, 5)
#define atomic_compare_exchange_weak(p, e, d) __atomic_compare_exchange_n((p), (e), (d), 1, 5, 5)
#define atomic_compare_exchange_strong_explicit(p, e, d, s, f) __atomic_compare_exchange_n((p), (e), (d), 0, 5, 5)
#define atomic_compare_exchange_weak_explicit(p, e, d, s, f) __atomic_compare_exchange_n((p), (e), (d), 1, 5, 5)
#define atomic_thread_fence(mo) __atomic_thread_fence(5)
#define atomic_signal_fence(mo) __atomic_signal_fence(5)
#define atomic_is_lock_free(p) 1
typedef _Atomic _Bool atomic_bool; typedef _Atomic char atomic_char; typedef _Atomic signed char atomic_schar;
typedef _Atomic unsigned char atomic_uchar; typedef _Atomic short atomic_short; typedef _Atomic unsigned short atomic_ushort;
typedef _Atomic int atomic_int; typedef _Atomic unsigned int atomic_uint; typedef _Atomic long atomic_long;
typedef _Atomic unsigned long atomic_ulong; typedef _Atomic long long atomic_llong; typedef _Atomic unsigned long long atomic_ullong;
typedef _Atomic int8_t atomic_int8_t; typedef _Atomic uint8_t atomic_uint8_t; typedef _Atomic int16_t atomic_int16_t; typedef _Atomic uint16_t atomic_uint16_t;
typedef _Atomic int32_t atomic_int32_t; typedef _Atomic uint32_t atomic_uint32_t; typedef _Atomic int64_t atomic_int64_t; typedef _Atomic uint64_t atomic_uint64_t;
typedef _Atomic size_t atomic_size_t; typedef _Atomic intptr_t atomic_intptr_t; typedef _Atomic uintptr_t atomic_uintptr_t; typedef _Atomic ptrdiff_t atomic_ptrdiff_t;
typedef struct { _Atomic unsigned char _f; } atomic_flag;
#define ATOMIC_FLAG_INIT { 0 }
#define atomic_flag_test_and_set(p) __atomic_test_and_set(&(p)->_f, 5)
#define atomic_flag_clear(p) __atomic_clear(&(p)->_f, 5)
#endif
