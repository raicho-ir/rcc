#include <stdio.h>
#pragma pack(push, 1)
struct P { char a; int b; };
#pragma pack(pop)
struct Q { char a; int b; } __attribute__((packed));
static void ctor(void) __attribute__((constructor));
static void dtor(void) __attribute__((destructor));
static void ctor(void) { puts("ctor"); }
static void dtor(void) { puts("dtor"); }
static void cl(int *p) { printf("cleanup %d\n", *p); }
int orig(int x) { return x + 1; }
int alias_fn(int) __attribute__((alias("orig")));
__attribute__((always_inline)) static inline int ai(int x) { return x * 2; }
__attribute__((noinline)) int ni(int x) { return x * 3; }
__attribute__((format(printf, 1, 2))) void logf_(const char *f, ...);
void logf_(const char *f, ...) { (void)f; }
__attribute__((deprecated)) int old(void) { return 1; }
__attribute__((used)) static int keep = 5;
int main(void) {
  int x __attribute__((cleanup(cl))) = 42;
  printf("%zu %zu %d %d %d\n", sizeof(struct P), sizeof(struct Q), alias_fn(1), ai(4), ni(2));
  switch (x) { case 42: __attribute__((fallthrough)); default: break; }
  puts("main");
  return keep - 5; }
