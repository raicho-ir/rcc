#ifndef _RCC_UNISTD_H
#define _RCC_UNISTD_H
#include <stddef.h>
typedef long ssize_t;
ssize_t read(int, void *, size_t); ssize_t write(int, const void *, size_t); int close(int);
int getpid(void); unsigned sleep(unsigned); int usleep(unsigned);
#endif
