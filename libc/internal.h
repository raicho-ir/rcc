/* rcc libc - shared internals */
#ifndef _RCC_LIBC_INTERNAL_H
#define _RCC_LIBC_INTERNAL_H
#include <stddef.h>
#include <stdarg.h>
long __syscall(long n, long a, long b, long c, long d, long e, long f);
#define SYS1(n, a) __syscall(n, (long)(a), 0, 0, 0, 0, 0)
#define SYS2(n, a, b) __syscall(n, (long)(a), (long)(b), 0, 0, 0, 0)
#define SYS3(n, a, b, c) __syscall(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define SYS4(n, a, b, c, d) __syscall(n, (long)(a), (long)(b), (long)(c), (long)(d), 0, 0)
#define SYS6(n, a, b, c, d, e, f) __syscall(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))
#if defined(__aarch64__) || defined(__riscv)
/* generic Linux system call table */
#define RCC_GENERIC_SYS 1
#define SYS_read 63
#define SYS_write 64
#define SYS_openat 56
#define SYS_close 57
#define SYS_lseek 62
#define SYS_mmap 222
#define SYS_munmap 215
#define SYS_rt_sigaction 134
#define SYS_ioctl 29
#define SYS_faccessat 48
#define SYS_pipe2 59
#define SYS_dup 23
#define SYS_dup3 24
#define SYS_nanosleep 101
#define SYS_getpid 172
#define SYS_getppid 173
#define SYS_clone 220
#define SYS_execve 221
#define SYS_exit 93
#define SYS_wait4 260
#define SYS_kill 129
#define SYS_getcwd 17
#define SYS_chdir 49
#define SYS_renameat 38
#define SYS_mkdirat 34
#define SYS_unlinkat 35
#define SYS_clock_gettime 113
#define SYS_exit_group 94
#define SYS_tgkill 131
#define SYS_getuid 174
#define SYS_geteuid 175
#define SYS_getgid 176
#define SYS_getegid 177
#define SYS_fstat 80
#define SYS_newfstatat 79
#define SYS_getdents64 61
#define SYS_fcntl 25
#define SYS_mprotect 226
#define SYS_setitimer 103
#define SYS_uname 160
#define SYS_rt_sigprocmask 135
#define SYS_socket 198
#define SYS_bind 200
#define SYS_listen 201
#define SYS_accept 202
#define SYS_connect 203
#define SYS_getsockname 204
#define SYS_sendto 206
#define SYS_recvfrom 207
#define SYS_setsockopt 208
#define SYS_getsockopt 209
#define SYS_shutdown 210
#else
#define SYS_read 0
#define SYS_write 1
#define SYS_open 2
#define SYS_close 3
#define SYS_lseek 8
#define SYS_mmap 9
#define SYS_munmap 11
#define SYS_rt_sigaction 13
#define SYS_ioctl 16
#define SYS_access 21
#define SYS_pipe 22
#define SYS_dup 32
#define SYS_dup2 33
#define SYS_nanosleep 35
#define SYS_getpid 39
#define SYS_fork 57
#define SYS_execve 59
#define SYS_exit 60
#define SYS_wait4 61
#define SYS_kill 62
#define SYS_getcwd 79
#define SYS_chdir 80
#define SYS_rename 82
#define SYS_mkdir 83
#define SYS_rmdir 84
#define SYS_unlink 87
#define SYS_getppid 110
#define SYS_clock_gettime 228
#define SYS_exit_group 231
#define SYS_tgkill 234
#define SYS_getuid 102
#define SYS_geteuid 107
#define SYS_getgid 104
#define SYS_getegid 108
#define SYS_stat 4
#define SYS_fstat 5
#define SYS_lstat 6
#define SYS_getdents64 217
#define SYS_fcntl 72
#define SYS_mprotect 10
#define SYS_setitimer 38
#define SYS_uname 63
#define SYS_rt_sigprocmask 14
#define SYS_socket 41
#define SYS_connect 42
#define SYS_accept 43
#define SYS_sendto 44
#define SYS_recvfrom 45
#define SYS_shutdown 48
#define SYS_bind 49
#define SYS_listen 50
#define SYS_getsockname 51
#define SYS_setsockopt 54
#define SYS_getsockopt 55
#endif
long __set_errno(long r); /* maps -errno results to errno, returns -1 */
#define SYSRET(x) __set_errno(x)
extern char **environ;
void __stdio_flush_all(void);
void __run_atexit(void);
#endif
