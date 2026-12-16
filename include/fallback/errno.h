#ifndef _RCC_ERRNO_H
#define _RCC_ERRNO_H
#ifdef _WIN32
int *_errno(void);
#define errno (*_errno())
#elif defined(__APPLE__)
int *__error(void);
#define errno (*__error())
#else
int *__errno_location(void);
#define errno (*__errno_location())
#endif
#define EPERM 1
#define ENOENT 2
#define EINTR 4
#define EIO 5
#define EBADF 9
#define EAGAIN 11
#define ENOMEM 12
#define EACCES 13
#define EEXIST 17
#define EINVAL 22
#define ERANGE 34
#define EDOM 33
#endif
