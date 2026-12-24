#include <stdio.h>
extern void handler(void);
extern int counter;
int bump(int n) { int r; __asm__ volatile("movl counter(%%rip), %0; addl %1, %0; movl %0, counter(%%rip)" : "=&r"(r) : "r"(n) : "memory"); return r; }
void call_it(void) { __asm__ volatile("call handler" ::: "memory"); }
void *addr(void) { void *p; __asm__("lea handler(%%rip), %0" : "=r"(p)); return p; }
int counter = 5;
void handler(void) { counter += 100; }
int main(void) { call_it(); printf("%d %d\n", bump(2), addr() == (void *)handler); return 0; }
