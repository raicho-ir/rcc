#ifndef _RCC_SETJMP_H
#define _RCC_SETJMP_H
#ifdef _WIN32
/* msvcrt's x64 _JUMP_BUFFER is 256 bytes; a null frame argument makes longjmp restore without SEH unwinding */
typedef struct { _Alignas(16) char __b[256]; } jmp_buf[1];
int _setjmp(jmp_buf, void *); void longjmp(jmp_buf, int) __attribute__((noreturn));
#define setjmp(e) _setjmp(e, (void *)0)
#else
typedef long jmp_buf[32];
int setjmp(jmp_buf); void longjmp(jmp_buf, int) __attribute__((noreturn));
#endif
typedef jmp_buf sigjmp_buf;
#define sigsetjmp(e, m) setjmp(e)
#define siglongjmp(e, v) longjmp(e, v)
#endif
