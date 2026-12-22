#ifndef _RCC_ERR_H
#define _RCC_ERR_H
void warn(const char *, ...); void warnx(const char *, ...);
void err(int, const char *, ...) __attribute__((noreturn)); void errx(int, const char *, ...) __attribute__((noreturn));
#endif
