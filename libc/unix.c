/* process start-up, errno, unistd, signals, environment */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include "internal.h"

static int errno_val;
int *__errno_location(void) { return &errno_val; }
long __set_errno(long r) {
  if (r < 0 && r > -4096) { errno_val = (int)-r; return -1; }
  return r;
}

char **environ;
const char *__progname = "a.out";
int main(int, char **, char **);

extern void (*__init_array_start[])(void), (*__init_array_end[])(void);
extern void (*__fini_array_start[])(void), (*__fini_array_end[])(void);
void __libc_start(long argc, char **argv) {
  void (**fp)(void);
  extern void __stdio_init(void);
  environ = argv + argc + 1;
  if (argc > 0 && argv[0]) { const char *sl = strrchr(argv[0], '/'); __progname = sl ? sl + 1 : argv[0]; }
  __stdio_init();
  for (fp = __init_array_start; fp < __init_array_end; fp++) if (*fp) (*fp)();
  exit(main((int)argc, argv, environ));
}

#define MAXATEXIT 64
static void (*atexit_fns[MAXATEXIT])(void);
static int natexit;
int atexit(void (*f)(void)) { if (natexit >= MAXATEXIT) return -1; atexit_fns[natexit++] = f; return 0; }
void __run_atexit(void) { while (natexit > 0) atexit_fns[--natexit](); }

void _exit(int c) { for (;;) SYS1(SYS_exit_group, c); }
void _Exit(int c) { _exit(c); }
void exit(int c) {
  void (**fp)(void);
  __run_atexit();
  for (fp = __fini_array_end; fp > __fini_array_start; ) { fp--; if (*fp) (*fp)(); }
  __stdio_flush_all(); _exit(c); }
void abort(void) {
  signal(SIGABRT, SIG_DFL);
  raise(SIGABRT);
  _exit(134);
}
void __assert_fail(const char *e, const char *f, unsigned l, const char *fn) {
  extern int fprintf(void *, const char *, ...);
  extern void *stderr;
  fprintf(stderr, "%s:%u: %s: Assertion `%s' failed.\n", f, l, fn, e);
  abort();
}

ssize_t read(int fd, void *b, size_t n) { return SYSRET(SYS3(SYS_read, fd, b, n)); }
ssize_t write(int fd, const void *b, size_t n) { return SYSRET(SYS3(SYS_write, fd, b, n)); }
int close(int fd) { return (int)SYSRET(SYS1(SYS_close, fd)); }
int open(const char *p, int fl, ...) {
  va_list ap; int mode = 0;
  va_start(ap, fl); if (fl & 0100) mode = va_arg(ap, int); va_end(ap);
  #ifdef RCC_GENERIC_SYS
  return (int)SYSRET(SYS4(SYS_openat, -100, p, fl, mode));
#else
  return (int)SYSRET(SYS3(SYS_open, p, fl, mode));
#endif
}
long lseek(int fd, long off, int wh) { return SYSRET(SYS3(SYS_lseek, fd, off, wh)); }
int getpid(void) { return (int)SYS1(SYS_getpid, 0); }
int getppid(void) { return (int)SYS1(SYS_getppid, 0); }
#ifdef RCC_GENERIC_SYS
int unlink(const char *p) { return (int)SYSRET(SYS3(SYS_unlinkat, -100, p, 0)); }
static int rmdir_(const char *p) { return (int)SYSRET(SYS3(SYS_unlinkat, -100, p, 0x200)); }
#else
int unlink(const char *p) { return (int)SYSRET(SYS1(SYS_unlink, p)); }
static int rmdir_(const char *p) { return (int)SYSRET(SYS1(SYS_rmdir, p)); }
#endif
int remove(const char *p) { int r = unlink(p); if (r < 0 && errno == 21) r = rmdir_(p); return r; }
#ifdef RCC_GENERIC_SYS
int rename(const char *a, const char *b) { return (int)SYSRET(SYS4(SYS_renameat, -100, a, -100, b)); }
int mkdir(const char *p, unsigned m) { return (int)SYSRET(SYS3(SYS_mkdirat, -100, p, m)); }
int rmdir(const char *p) { return rmdir_(p); }
int access(const char *p, int m) { return (int)SYSRET(SYS4(SYS_faccessat, -100, p, m, 0)); }
int dup2(int a, int b) { if (a == b) return b; return (int)SYSRET(SYS3(SYS_dup3, a, b, 0)); }
int pipe(int fd[2]) { return (int)SYSRET(SYS2(SYS_pipe2, fd, 0)); }
int fork(void) { return (int)SYSRET(SYS6(SYS_clone, 17, 0, 0, 0, 0, 0)); }
#else
int rename(const char *a, const char *b) { return (int)SYSRET(SYS2(SYS_rename, a, b)); }
int mkdir(const char *p, unsigned m) { return (int)SYSRET(SYS2(SYS_mkdir, p, m)); }
int rmdir(const char *p) { return (int)SYSRET(SYS1(SYS_rmdir, p)); }
int access(const char *p, int m) { return (int)SYSRET(SYS2(SYS_access, p, m)); }
int dup2(int a, int b) { return (int)SYSRET(SYS2(SYS_dup2, a, b)); }
int pipe(int fd[2]) { return (int)SYSRET(SYS1(SYS_pipe, fd)); }
int fork(void) { return (int)SYSRET(SYS1(SYS_fork, 0)); }
#endif
int chdir(const char *p) { return (int)SYSRET(SYS1(SYS_chdir, p)); }
char *getcwd(char *b, size_t n) { long r = SYSRET(SYS2(SYS_getcwd, b, n)); return r < 0 ? 0 : b; }
int dup(int fd) { return (int)SYSRET(SYS1(SYS_dup, fd)); }
int isatty(int fd) { long t[8]; return SYS3(SYS_ioctl, fd, 0x5401, t) == 0; }
int execve(const char *p, char *const *a, char *const *e) { return (int)SYSRET(SYS3(SYS_execve, p, a, e)); }
int waitpid(int pid, int *st, int opt) { return (int)SYSRET(SYS4(SYS_wait4, pid, st, opt, 0)); }
int kill(int pid, int sig) { return (int)SYSRET(SYS2(SYS_kill, pid, sig)); }
int raise(int sig) { return (int)SYSRET(SYS3(SYS_tgkill, getpid(), getpid(), sig)); }

int system(const char *cmd) {
  int pid, st;
  char *argv[4];
  if (!cmd) return 1;
  pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    argv[0] = "sh"; argv[1] = "-c"; argv[2] = (char *)cmd; argv[3] = 0;
    execve("/bin/sh", argv, environ);
    _exit(127);
  }
  if (waitpid(pid, &st, 0) < 0) return -1;
  return st;
}

char *getenv(const char *n) {
  size_t l = strlen(n);
  char **e;
  if (!environ) return 0;
  for (e = environ; *e; e++) if (!strncmp(*e, n, l) && (*e)[l] == '=') return *e + l + 1;
  return 0;
}

/* time related system calls */
#if defined(__x86_64__)
extern void __restore_rt(void);
#endif
int nanosleep(const struct timespec *a, struct timespec *b) { return (int)SYSRET(SYS2(SYS_nanosleep, a, b)); }
unsigned sleep(unsigned s) { struct timespec t; t.tv_sec = s; t.tv_nsec = 0; nanosleep(&t, 0); return 0; }
int usleep(unsigned us) { struct timespec t; t.tv_sec = us / 1000000; t.tv_nsec = (long)(us % 1000000) * 1000; return nanosleep(&t, 0); }
int clock_gettime(int clk, struct timespec *t) { return (int)SYSRET(SYS2(SYS_clock_gettime, clk, t)); }
int gettimeofday(struct { long s, us; } *tv, void *tz) {
  struct timespec t;
  (void)tz;
  if (clock_gettime(0, &t)) return -1;
  tv->s = t.tv_sec; tv->us = t.tv_nsec / 1000;
  return 0;
}
long time(long *p) { struct timespec t; long r; clock_gettime(0, &t); r = t.tv_sec; if (p) *p = r; return r; }
long clock(void) { struct timespec t; clock_gettime(2, &t); return t.tv_sec * 1000000 + t.tv_nsec / 1000; }
double difftime(long a, long b) { return (double)(a - b); }

/* signals */
struct ksigaction { void (*handler)(int); unsigned long flags; void (*restorer)(void); unsigned long mask; };
void (*signal(int sig, void (*h)(int)))(int) {
  struct ksigaction sa, old;
  memset(&sa, 0, sizeof sa);
  sa.handler = h;
#if defined(__x86_64__)
  sa.flags = 0x04000000 | 0x10000000; /* SA_RESTORER | SA_RESTART */
  sa.restorer = __restore_rt;
#else
  sa.flags = 0x10000000; /* SA_RESTART; the kernel supplies the return trampoline */
#endif
  if (SYSRET(SYS4(SYS_rt_sigaction, sig, &sa, &old, 8)) < 0) return SIG_ERR;
  return old.handler;
}
