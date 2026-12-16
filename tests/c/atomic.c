#include <stdio.h>
#include <stdint.h>
static int counter;
static uint64_t big;
static unsigned char flag;
int main(void) {
  int old, e = 5;
  __atomic_store_n(&counter, 5, __ATOMIC_SEQ_CST);
  old = __atomic_fetch_add(&counter, 3, __ATOMIC_SEQ_CST);
  printf("%d %d\n", old, __atomic_load_n(&counter, __ATOMIC_SEQ_CST));
  printf("%d\n", __atomic_add_fetch(&counter, 10, __ATOMIC_SEQ_CST));
  old = __sync_fetch_and_sub(&counter, 4); printf("%d %d\n", old, counter);
  printf("%d\n", __atomic_exchange_n(&counter, 99, __ATOMIC_SEQ_CST));
  { int r = __atomic_compare_exchange_n(&counter, &e, 7, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); printf("%d %d\n", r, e); }
  e = 99;
  { int r = __atomic_compare_exchange_n(&counter, &e, 7, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); printf("%d %d %d\n", r, e, counter); }
  { int r = __sync_bool_compare_and_swap(&counter, 7, 11); int q = __sync_val_compare_and_swap(&counter, 11, 12); printf("%d %d\n", r, q); }
  __atomic_fetch_or(&big, 0x100000000ull, __ATOMIC_SEQ_CST);
  __atomic_fetch_add(&big, 5, __ATOMIC_SEQ_CST);
  printf("%llx\n", (unsigned long long)big);
  { int r = __atomic_test_and_set(&flag, __ATOMIC_SEQ_CST); int q = __atomic_test_and_set(&flag, __ATOMIC_SEQ_CST); printf("%d %d\n", r, q); }
  __sync_synchronize();
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  return 0;
}
