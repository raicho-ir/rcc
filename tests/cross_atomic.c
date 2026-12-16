#include <stdatomic.h>
static atomic_int c;
static atomic_ulong u;
int main(void) {
  int r = 0, e;
  atomic_store(&c, 10);
  if (atomic_fetch_add(&c, 5) != 10) r |= 1;
  if (atomic_load(&c) != 15) r |= 2;
  e = 15;
  if (!atomic_compare_exchange_strong(&c, &e, 40)) r |= 4;
  if (atomic_exchange(&c, 1) != 40) r |= 8;
  atomic_fetch_or(&u, 0x100000000ul);
  if (atomic_load(&u) != 0x100000000ul) r |= 16;
  return r;
}
