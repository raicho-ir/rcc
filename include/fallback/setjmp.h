#ifndef _RCC_SETJMP_H
#define _RCC_SETJMP_H
typedef long jmp_buf[32];
int setjmp(jmp_buf); void longjmp(jmp_buf, int) __attribute__((noreturn));
typedef jmp_buf sigjmp_buf;
#define sigsetjmp(e, m) setjmp(e)
#define siglongjmp(e, v) longjmp(e, v)
#endif
